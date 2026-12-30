#include "media/ProxyService.h"

#include "core/Log.h"
#include "media/FrameConvert.h"
#include "media/VideoDecoder.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <algorithm>

namespace fw {
namespace {

constexpr int kLongSide = 1280;
constexpr int kKeepDays = 30; ///< since it was used last

QString folder() { return dataDirectory() + QStringLiteral("/proxies"); }

/// Marks the file as used today.
void touch(const QString& path)
{
    QFile f(path);
    if (f.open(QIODevice::ReadWrite)) f.setFileTime(QDateTime::currentDateTime(), QFileDevice::FileModificationTime);
}

} // namespace

ProxyService::ProxyService(QObject* parent) : QObject(parent)
{
    m_pool.setMaxThreadCount(1);
    m_pool.setThreadPriority(QThread::LowPriority);
    m_pool.start([dir = folder()] {
        const auto old = QDateTime::currentDateTime().addDays(-kKeepDays);
        for (const auto& f : QDir(dir).entryInfoList({"*.mp4", "*.part"}, QDir::Files))
            if (f.lastModified() < old) QFile::remove(f.filePath());
    });
}

ProxyService::~ProxyService()
{
    *m_cancel = true;
    m_pool.waitForDone();
}

bool ProxyService::isLarge(const MediaAsset& a) { return a.kind == MediaKind::Video && std::int64_t(a.width) * a.height > 1920 * 1088; }

QString ProxyService::filePath(const MediaAsset& a)
{
    const QString key = QStringLiteral("%1|%2|%3").arg(a.path.toLower()).arg(a.fileSize).arg(a.modified); // another one if the video changes
    return QStringLiteral("%1/%2.mp4").arg(folder(), QString::fromLatin1(QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha1).toHex()));
}

void ProxyService::request(const MediaAsset& a)
{
    if (a.missing || m_waiting.contains(a.path) || m_failed.contains(filePath(a))) return;
    m_waiting.insert(a.path);
    emit progressChanged(int(m_waiting.size()), 0);
    m_pool.start([this, a, cancel = m_cancel] {
        const QString path = filePath(a);
        QString error;
        if (*cancel) return;
        if (QFileInfo::exists(path)) {
            touch(path);
        } else {
            int percent = 0;
            error = create(a, path, *cancel, [&](double done) {
                if (int(done * 100) == percent) return;
                percent = int(done * 100);
                QMetaObject::invokeMethod(this, [this, done, cancel] {
                    if (!*cancel) emit progressChanged(int(m_waiting.size()), done);
                }, Qt::QueuedConnection);
            });
        }
        QMetaObject::invokeMethod(this, [this, a, path, error, cancel] {
            if (*cancel) return;
            m_waiting.remove(a.path);
            if (error.isEmpty()) emit ready(a.path, path);
            else m_failed.insert(path); // the preview goes on with the video itself
            emit progressChanged(int(m_waiting.size()), 0);
        }, Qt::QueuedConnection);
    });
}

void ProxyService::cancelAll()
{
    *m_cancel = true;
    m_cancel = std::make_shared<std::atomic<bool>>(false);
    m_waiting.clear();
    emit progressChanged(0, 0);
}

QString ProxyService::create(const MediaAsset& a, const QString& path, const std::atomic<bool>& cancel, const std::function<void(double)>& progress)
{
    struct Failure {
        QString message;
    };
    const auto check = [](int rc, const char* what) {
        if (rc < 0) throw Failure{QStringLiteral("%1 (%2)").arg(QLatin1String(what), ff::errorString(rc))};
        return rc;
    };
    QElapsedTimer timer;
    timer.start();
    QDir().mkpath(QFileInfo(path).path());
    const QString partial = QStringLiteral("%1.%2.part").arg(path).arg(QCoreApplication::applicationPid());
    QString error;
    try {
        const auto decoder = VideoDecoder::open(a.path, nullptr, &error);
        if (!decoder) throw Failure{error};
        TimeUs time = 0;
        const AVFrame* f = decoder->nextFrame(&time);
        if (!f) throw Failure{QStringLiteral("no picture could be decoded")};
        const auto* format = av_pix_fmt_desc_get(AVPixelFormat(f->format));
        if (!format || format->flags & (AV_PIX_FMT_FLAG_RGB | AV_PIX_FMT_FLAG_ALPHA | AV_PIX_FMT_FLAG_PAL)) throw Failure{QStringLiteral("the picture format has no small copy")};
        const double k = std::min(1.0, double(kLongSide) / std::max(f->width, f->height));
        const int w = std::max(16, int(f->width * k) & ~1), h = std::max(16, int(f->height * k) & ~1);
        const AVColorSpace matrix = effectiveColorspace(f);

        const AVCodec* codec = avcodec_find_encoder_by_name("libopenh264");
        if (!codec) throw Failure{QStringLiteral("no encoder")};
        ff::Ptr<AVCodecContext> c(avcodec_alloc_context3(codec));
        const double fps = a.fps > 0 ? std::clamp(a.fps, 1.0, 240.0) : 30;
        c->width = w;
        c->height = h;
        c->pix_fmt = AV_PIX_FMT_YUV420P;
        c->time_base = {1, 90000};
        c->framerate = av_d2q(fps, 100000);
        c->bit_rate = std::int64_t(w) * h * std::int64_t(std::min(fps, 60.0)) / 5;
        c->gop_size = 12; // many places to start from, for moving through the video quickly
        c->max_b_frames = 0;
        c->thread_count = std::clamp(av_cpu_count() / 4, 1, 4);
        c->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
        c->color_range = AVCOL_RANGE_MPEG;
        c->colorspace = matrix;
        c->color_primaries = f->color_primaries;
        c->color_trc = f->color_trc; // HDR keeps its curve, and is shown like the original
        av_opt_set(c->priv_data, "allow_skip_frames", "0", 0);
        check(avcodec_open2(c.get(), codec, nullptr), "the encoder could not be started");

        AVFormatContext* raw = nullptr;
        check(avformat_alloc_output_context2(&raw, nullptr, "mp4", nullptr), "no MP4 writer");
        const ff::OutputPtr out(raw);
        AVStream* st = avformat_new_stream(raw, nullptr);
        if (!st) throw Failure{QStringLiteral("out of memory")};
        st->time_base = c->time_base;
        st->avg_frame_rate = c->framerate;
        check(avcodec_parameters_from_context(st->codecpar, c.get()), "the encoder parameters are not valid");
        if (decoder->rotation()) {
            auto* side = av_packet_side_data_new(&st->codecpar->coded_side_data, &st->codecpar->nb_coded_side_data, AV_PKT_DATA_DISPLAYMATRIX, 9 * sizeof(int32_t), 0);
            if (side) av_display_rotation_set(reinterpret_cast<int32_t*>(side->data), decoder->rotation());
        }
        check(avio_open(&raw->pb, partial.toUtf8().constData(), AVIO_FLAG_WRITE), "the file could not be created");
        check(avformat_write_header(raw, nullptr), "the header could not be written");

        const ff::Ptr<AVPacket> packet(av_packet_alloc());
        const auto encode = [&](const AVFrame* frame) {
            check(avcodec_send_frame(c.get(), frame), "encoding failed");
            for (;;) {
                const int rc = avcodec_receive_packet(c.get(), packet.get());
                if (rc == AVERROR(EAGAIN) || rc == AVERROR_EOF) return;
                check(rc, "encoding failed");
                if (packet->duration == 0) packet->duration = std::int64_t(90000 / fps);
                av_packet_rescale_ts(packet.get(), c->time_base, st->time_base);
                packet->stream_index = st->index;
                check(av_interleaved_write_frame(raw, packet.get()), "the file could not be written");
            }
        };

        ff::Ptr<SwsContext> sws;
        int fromW = 0, fromH = 0, fromFormat = -1;
        std::int64_t last = -1;
        for (; f && !cancel; f = decoder->nextFrame(&time)) {
            if (!sws || fromW != f->width || fromH != f->height || fromFormat != f->format) {
                sws.reset(sws_getContext(f->width, f->height, AVPixelFormat(f->format), w, h, AV_PIX_FMT_YUV420P, SWS_AREA, nullptr, nullptr, nullptr));
                if (!sws) throw Failure{QStringLiteral("the picture format has no small copy")};
                applyColorspace(sws.get(), f, matrix, false);
                fromW = f->width;
                fromH = f->height;
                fromFormat = f->format;
            }
            const ff::Ptr<AVFrame> small(av_frame_alloc()); // the encoder may still hold the one before
            small->format = AV_PIX_FMT_YUV420P;
            small->width = w;
            small->height = h;
            check(av_frame_get_buffer(small.get(), 0), "out of memory");
            check(sws_scale(sws.get(), f->data, f->linesize, 0, f->height, small->data, small->linesize), "scaling failed");
            // The first picture stands for everything before it, as in the decoder.
            small->pts = last < 0 ? 0 : std::max(last + 1, av_rescale_q(time, AV_TIME_BASE_Q, c->time_base));
            last = small->pts;
            encode(small.get());
            if (progress && a.duration > 0) progress(std::clamp(double(time) / double(a.duration), 0.0, 1.0));
        }
        if (cancel) throw Failure{QStringLiteral("cancelled")};
        encode(nullptr);
        check(av_write_trailer(raw), "the file could not be finished");
        check(avio_closep(&raw->pb), "the file could not be closed");
    } catch (const Failure& e) {
        error = e.message;
    }
    if (error.isEmpty() && !QFile::rename(partial, path) && !QFileInfo::exists(path)) error = QStringLiteral("the file could not be renamed");
    QFile::remove(partial);
    if (error.isEmpty()) qCInfo(lcMedia) << "Made a small copy of" << a.path << "in" << timer.elapsed() << "ms";
    else if (!cancel) qCWarning(lcMedia) << "No small copy of" << a.path << error;
    return error;
}

} // namespace fw
