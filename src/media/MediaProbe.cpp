#include "media/MediaProbe.h"

#include "core/Log.h"
#include "media/AudioDecoder.h"
#include "media/FrameConvert.h"
#include "media/VideoDecoder.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <algorithm>

namespace fw {
namespace {

constexpr QSize kThumbBox(320, 320);

QSize displaySize(const VideoDecoder& d, const AVCodecParameters* par)
{
    QSize s(int(std::lround(par->width * d.pixelAspect())), par->height);
    return d.rotation() % 180 ? s.transposed() : s;
}

QImage thumbnail(const AVFrame* f, const VideoDecoder& d, QSize box)
{
    if (!f) return {};
    if (d.rotation() % 180) box.transpose();
    const QSize full(std::max(1, int(std::lround(f->width * d.pixelAspect()))), f->height);
    return frameToImage(f, full.scaled(box, Qt::KeepAspectRatio).expandedTo({1, 1}), d.rotation());
}

} // namespace

QStringList MediaProbe::videoExtensions() { return {"mp4", "mov", "m4v", "mkv", "webm", "avi", "wmv", "mpg", "mpeg", "ts", "mts", "m2ts", "3gp", "flv", "ogv"}; }
QStringList MediaProbe::audioExtensions() { return {"mp3", "wav", "m4a", "aac", "flac", "ogg", "opus", "wma", "aif", "aiff"}; }
QStringList MediaProbe::imageExtensions() { return {"png", "jpg", "jpeg", "bmp", "webp", "gif", "tif", "tiff"}; }
bool MediaProbe::isImageFile(const QString& path) { return imageExtensions().contains(QFileInfo(path).suffix().toLower()); }

QImage MediaProbe::loadImage(const QString& path, QString* error)
{
    QImageReader reader(path);
    reader.setAutoTransform(true);
    reader.setDecideFormatFromContent(true);
    constexpr int kMax = 4096;
    if (const QSize s = reader.size(); s.isValid() && std::max(s.width(), s.height()) > kMax) reader.setScaledSize(s.scaled(kMax, kMax, Qt::KeepAspectRatio));
    QImage img = reader.read();
    if (img.isNull()) {
        // Formats Qt has no plugin for here (WebP, TIFF) go through FFmpeg.
        const QString qtError = reader.errorString();
        QString ffError;
        if (auto d = VideoDecoder::open(path, nullptr, &ffError)) img = frameToImage(d->frameAt(0), {}, d->rotation());
        if (img.isNull()) {
            qCWarning(lcMedia) << "Image load failed:" << path << qtError << ffError;
            if (error) *error = QStringLiteral("The image could not be read. It may be damaged or in an unsupported format; try saving it as PNG or JPEG.");
            return {};
        }
        if (std::max(img.width(), img.height()) > kMax) img = img.scaled(kMax, kMax, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    return img.convertToFormat(QImage::Format_ARGB32);
}

MediaProbe::Result MediaProbe::probe(const QString& path)
{
    Result r;
    const QFileInfo info(path);
    auto& a = r.asset;
    a.path = QDir::cleanPath(info.absoluteFilePath());
    a.name = info.fileName();
    a.fileSize = info.size();
    a.modified = info.lastModified().toMSecsSinceEpoch();

    if (info.isDir()) {
        r.error = QStringLiteral("This is a folder. Import the files inside it instead.");
        return r;
    }
    if (isImageFile(path) && info.exists() && info.size() > 0) {
        const QImage img = loadImage(path, &r.error);
        if (img.isNull()) return r;
        a.kind = MediaKind::Image;
        a.width = img.width();
        a.height = img.height();
        a.videoCodec = info.suffix().toUpper();
        r.thumbnail = img.scaled(kThumbBox, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        r.ok = true;
        return r;
    }

    const auto in = ff::openInput(path);
    if (!in.ctx) {
        r.error = in.error;
        return r;
    }
    AVFormatContext* ctx = in.ctx.get();
    const int vi = ff::bestVideoStream(ctx);
    const int ai = ff::bestAudioStream(ctx);
    if (vi < 0 && ai < 0) {
        r.error = QStringLiteral("The file contains no video or audio.");
        return r;
    }
    if (ctx->duration > 0) a.duration = ctx->duration;
    for (const int i : {vi, ai}) {
        if (a.duration > 0 || i < 0) continue;
        const auto* st = ctx->streams[i];
        if (st->duration > 0) a.duration = av_rescale_q(st->duration, st->time_base, AV_TIME_BASE_Q);
    }
    if (ai >= 0) {
        const auto* par = ctx->streams[ai]->codecpar;
        a.audioCodec = QString::fromUtf8(avcodec_get_name(par->codec_id));
        a.sampleRate = par->sample_rate;
        a.channels = par->ch_layout.nb_channels;
        QString audioError;
        a.hasAudio = AudioDecoder::open(path, &audioError) != nullptr;
        if (!a.hasAudio) {
            qCWarning(lcMedia) << "Audio stream is not usable:" << path << audioError;
            if (vi < 0) {
                r.error = audioError;
                return r;
            }
        }
    }
    if (vi < 0) {
        a.kind = MediaKind::Audio;
    } else {
        const auto* st = ctx->streams[vi];
        a.kind = MediaKind::Video;
        a.videoCodec = QString::fromUtf8(avcodec_get_name(st->codecpar->codec_id));
        const AVRational fr = av_guess_frame_rate(ctx, ctx->streams[vi], nullptr);
        a.fps = fr.num > 0 && fr.den > 0 ? av_q2d(fr) : 0;
        auto d = VideoDecoder::open(path, nullptr, &r.error);
        if (!d) return r;
        const QSize size = displaySize(*d, st->codecpar);
        a.width = size.width();
        a.height = size.height();
        // A little way in, to skip black lead-ins.
        const AVFrame* f = d->frameAt(std::min<TimeUs>(a.duration / 10, 2 * kSecond));
        if (!f) f = d->frameAt(0);
        if (!f) {
            r.error = QStringLiteral("No picture could be decoded from this %1 video. The file may be damaged or incomplete; try converting it to H.264 MP4.")
                          .arg(a.videoCodec);
            return r;
        }
        r.thumbnail = thumbnail(f, *d, kThumbBox);
    }
    if (a.duration <= 0) {
        r.error = QStringLiteral("The length of this file is unknown, so it cannot be placed on a timeline. Re-saving it as MP4 usually fixes this.");
        return r;
    }
    r.ok = true;
    qCInfo(lcMedia) << "Probed" << path << a.videoCodec << a.audioCodec << a.width << "x" << a.height << a.fps << "fps" << a.duration << "us";
    return r;
}

void MediaProbe::filmstrip(const QString& path, TimeUs duration, int count, int height, const std::atomic<bool>& cancel,
                           const std::function<void(int, const QImage&)>& onFrame)
{
    // Short clips are decoded fully so every thumbnail is exact; for long ones the nearest keyframe is close enough.
    auto d = VideoDecoder::open(path, nullptr, nullptr, duration > 15 * kSecond);
    if (!d) return;
    for (int i = 0; i < count && !cancel; ++i) {
        const TimeUs t = TimeUs((i + 0.5) * double(duration) / count);
        const QImage img = thumbnail(d->frameAt(t), *d, {height * 4, height});
        if (!img.isNull()) onFrame(i, img);
    }
}

QByteArray MediaProbe::audioPeaks(const QString& path, const std::atomic<bool>& cancel)
{
    const auto in = ff::openInput(path);
    if (!in.ctx || in.ctx->duration <= 0) return {};
    auto d = AudioDecoder::open(path, nullptr);
    if (!d) return {};
    constexpr int kWindow = kAudioRate / kPeaksPerSecond;
    const std::int64_t windows = timeToSample(in.ctx->duration) / kWindow + 1;
    QByteArray out;
    out.reserve(windows);
    std::vector<float> buf(kWindow * kAudioChannels);
    for (std::int64_t w = 0; w < windows; ++w) {
        if (cancel) return {};
        d->read(w * kWindow, kWindow, buf.data());
        float peak = 0;
        for (const float s : buf) peak = std::max(peak, std::abs(s));
        out.append(char(uchar(std::min(1.0f, peak) * 255)));
    }
    return out;
}

} // namespace fw
