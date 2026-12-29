#include "export/Exporter.h"

#include "core/Log.h"
#include "media/Ffmpeg.h"
#include "render/AudioMixer.h"
#include "render/Compositor.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QStorageInfo>
#include <algorithm>
#include <array>

#include <windows.h>

namespace fw {
namespace {

struct ExportError {
    QString message;
};

void check(int rc, const QString& what)
{
    if (rc >= 0) return;
    qCWarning(lcExport) << what << ff::errorString(rc);
    if (rc == AVERROR(ENOSPC)) throw ExportError{QStringLiteral("The disk is full. Free up space or export to another drive.")};
    if (rc == AVERROR(EACCES) || rc == AVERROR(EPERM))
        throw ExportError{QStringLiteral("Windows denied access to the output location. Choose another folder, or close programs using the file.")};
    throw ExportError{QStringLiteral("%1 (%2).").arg(what, ff::errorString(rc))};
}

struct EncoderChoice {
    const char* name;
    const char* label;
    bool hardware;
};
// All of these are available in LGPL builds of FFmpeg; x264 would make the application GPL.
constexpr EncoderChoice kEncoders[] = {{"h264_nvenc", "NVIDIA NVENC", true},
                                       {"h264_qsv", "Intel Quick Sync", true},
                                       {"h264_amf", "AMD AMF", true},
                                       {"h264_mf", "Windows Media Foundation", true},
                                       {"libopenh264", "OpenH264 (software)", false}};

ff::Ptr<AVCodecContext> openVideoEncoder(const EncoderChoice& choice, const ExportSettings& s, bool globalHeader)
{
    const AVCodec* codec = avcodec_find_encoder_by_name(choice.name);
    if (!codec) return {};
    ff::Ptr<AVCodecContext> c(avcodec_alloc_context3(codec));
    c->width = s.width;
    c->height = s.height;
    c->time_base = {s.fps.den, s.fps.num};
    c->framerate = {s.fps.num, s.fps.den};
    c->pix_fmt = choice.hardware ? AV_PIX_FMT_NV12 : AV_PIX_FMT_YUV420P;
    c->bit_rate = s.videoBitrate();
    c->rc_max_rate = c->bit_rate * 3 / 2;
    c->rc_buffer_size = int(std::min<std::int64_t>(c->bit_rate * 2, INT_MAX));
    c->gop_size = std::max(1, int(std::lround(s.fps.value() * 2)));
    c->color_range = AVCOL_RANGE_MPEG;
    c->colorspace = AVCOL_SPC_BT709;
    c->color_primaries = AVCOL_PRI_BT709;
    c->color_trc = AVCOL_TRC_BT709;
    c->chroma_sample_location = AVCHROMA_LOC_LEFT;
    if (globalHeader) c->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
    const QByteArray name(choice.name);
    if (name == "h264_nvenc") {
        av_opt_set(c->priv_data, "preset", "p5", 0);
        av_opt_set(c->priv_data, "rc", "vbr", 0);
    } else if (name == "h264_amf") {
        av_opt_set(c->priv_data, "quality", "balanced", 0);
        av_opt_set(c->priv_data, "rc", "vbr_peak", 0);
    } else if (name == "h264_mf") {
        av_opt_set(c->priv_data, "rate_control", "pc_vbr", 0);
        c->max_b_frames = 0;
    } else if (name == "libopenh264") {
        av_opt_set(c->priv_data, "allow_skip_frames", "0", 0);
        c->thread_count = std::clamp(av_cpu_count() - 1, 1, 4);
        c->max_b_frames = 0;
    }
    if (const int rc = avcodec_open2(c.get(), codec, nullptr); rc < 0) {
        qCInfo(lcExport) << "Encoder" << choice.name << "is not usable here:" << ff::errorString(rc);
        return {};
    }
    return c;
}

/// GPU to CPU transfer with a few frames in flight, so the GPU is never waited on while it still has work queued.
class YuvReadback {
public:
    YuvReadback(Compositor& c, int w, int h) : m_compositor(c), m_width(w), m_height(h)
    {
        auto* dev = c.device().device.Get();
        m_luma = RenderTarget::create(dev, w, h, DXGI_FORMAT_R8_UNORM);
        m_chroma = RenderTarget::create(dev, w / 2, h / 2, DXGI_FORMAT_R8G8_UNORM);
        if (!m_luma || !m_chroma) throw ExportError{QStringLiteral("The graphics device could not allocate export buffers. Try a lower resolution.")};
        for (auto& s : m_staging) {
            s.luma = staging(m_luma);
            s.chroma = staging(m_chroma);
        }
    }
    static constexpr int kDepth = 3;

    void submit(const RenderTarget& canvas, std::int64_t frame)
    {
        m_compositor.convertToYuv(canvas, m_luma, m_chroma);
        auto& s = m_staging[std::size_t(frame % kDepth)];
        m_compositor.device().context->CopyResource(s.luma.Get(), m_luma.texture.Get());
        m_compositor.device().context->CopyResource(s.chroma.Get(), m_chroma.texture.Get());
    }

    void read(std::int64_t frame, AVFrame* out)
    {
        auto& s = m_staging[std::size_t(frame % kDepth)];
        auto* ctx = m_compositor.device().context.Get();
        D3D11_MAPPED_SUBRESOURCE m{};
        map(ctx, s.luma.Get(), m);
        for (int y = 0; y < m_height; ++y)
            std::memcpy(out->data[0] + std::ptrdiff_t(y) * out->linesize[0], static_cast<const uint8_t*>(m.pData) + std::size_t(y) * m.RowPitch, std::size_t(m_width));
        ctx->Unmap(s.luma.Get(), 0);
        map(ctx, s.chroma.Get(), m);
        for (int y = 0; y < m_height / 2; ++y) {
            const auto* src = static_cast<const uint8_t*>(m.pData) + std::size_t(y) * m.RowPitch;
            if (out->format == AV_PIX_FMT_NV12) {
                std::memcpy(out->data[1] + std::ptrdiff_t(y) * out->linesize[1], src, std::size_t(m_width));
            } else {
                auto* u = out->data[1] + std::ptrdiff_t(y) * out->linesize[1];
                auto* v = out->data[2] + std::ptrdiff_t(y) * out->linesize[2];
                for (int x = 0; x < m_width / 2; ++x) {
                    u[x] = src[2 * x];
                    v[x] = src[2 * x + 1];
                }
            }
        }
        ctx->Unmap(s.chroma.Get(), 0);
    }

private:
    struct Staging {
        ComPtr<ID3D11Texture2D> luma, chroma;
    };
    ComPtr<ID3D11Texture2D> staging(const RenderTarget& t) const
    {
        D3D11_TEXTURE2D_DESC d{};
        t.texture->GetDesc(&d);
        d.Usage = D3D11_USAGE_STAGING;
        d.BindFlags = 0;
        d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> out;
        if (FAILED(m_compositor.device().device->CreateTexture2D(&d, nullptr, &out)))
            throw ExportError{QStringLiteral("Not enough memory for export buffers. Try a lower resolution.")};
        return out;
    }
    void map(ID3D11DeviceContext* ctx, ID3D11Texture2D* tex, D3D11_MAPPED_SUBRESOURCE& m) const
    {
        const HRESULT hr = ctx->Map(tex, 0, D3D11_MAP_READ, 0, &m);
        if (FAILED(hr)) throw ExportError{QStringLiteral("The graphics device was reset during the export (%1). Please try again.").arg(hresultString(hr))};
    }

    Compositor& m_compositor;
    int m_width, m_height;
    RenderTarget m_luma, m_chroma;
    std::array<Staging, kDepth> m_staging;
};

class Mp4Writer {
public:
    Mp4Writer(const QString& path, const ExportSettings& s, QString* encoderLabel)
    {
        AVFormatContext* raw = nullptr;
        check(avformat_alloc_output_context2(&raw, nullptr, "mp4", path.toUtf8().constData()), QStringLiteral("The MP4 writer could not be created"));
        m_format.reset(raw);
        const bool globalHeader = raw->oformat->flags & AVFMT_GLOBALHEADER;
        for (const auto& e : kEncoders) {
            if (e.hardware && s.encoder == ExportSettings::Encoder::Software) continue;
            m_video = openVideoEncoder(e, s, globalHeader);
            if (!m_video) continue;
            *encoderLabel = QString::fromLatin1(e.label);
            break;
        }
        if (!m_video)
            throw ExportError{QStringLiteral("No H.264 encoder accepts %1x%2 at %3 fps on this computer. Try a lower resolution or frame rate.")
                                  .arg(s.width).arg(s.height).arg(s.fps.value(), 0, 'g', 4)};

        const AVCodec* aac = avcodec_find_encoder(AV_CODEC_ID_AAC);
        if (!aac) throw ExportError{QStringLiteral("This FFmpeg build has no AAC encoder.")};
        m_audio.reset(avcodec_alloc_context3(aac));
        m_audio->sample_rate = kAudioRate;
        m_audio->sample_fmt = AV_SAMPLE_FMT_FLTP;
        m_audio->ch_layout = AV_CHANNEL_LAYOUT_STEREO;
        m_audio->bit_rate = ExportSettings::kAudioBitrate;
        m_audio->time_base = {1, kAudioRate};
        if (globalHeader) m_audio->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
        check(avcodec_open2(m_audio.get(), aac, nullptr), QStringLiteral("The AAC encoder could not be started"));

        m_videoStream = addStream(m_video.get());
        m_videoStream->avg_frame_rate = m_video->framerate;
        m_audioStream = addStream(m_audio.get());
        check(avio_open(&raw->pb, path.toUtf8().constData(), AVIO_FLAG_WRITE), QStringLiteral("The output file could not be created"));
        AVDictionary* options = nullptr;
        av_dict_set(&options, "movflags", "+faststart", 0);
        const int rc = avformat_write_header(raw, &options);
        av_dict_free(&options);
        check(rc, QStringLiteral("The MP4 header could not be written"));
        m_packet.reset(av_packet_alloc());
    }

    [[nodiscard]] AVPixelFormat pixelFormat() const { return m_video->pix_fmt; }
    [[nodiscard]] int audioFrameSize() const { return m_audio->frame_size; }

    void encodeVideo(const AVFrame* f) { encode(m_video.get(), m_videoStream, f, QStringLiteral("Video encoding failed")); }
    void encodeAudio(const AVFrame* f) { encode(m_audio.get(), m_audioStream, f, QStringLiteral("Audio encoding failed")); }
    void finish()
    {
        encodeVideo(nullptr);
        encodeAudio(nullptr);
        check(av_write_trailer(m_format.get()), QStringLiteral("The MP4 file could not be finalized"));
        check(avio_closep(&m_format->pb), QStringLiteral("The MP4 file could not be closed"));
    }

private:
    AVStream* addStream(const AVCodecContext* c) const
    {
        AVStream* st = avformat_new_stream(m_format.get(), nullptr);
        if (!st) throw ExportError{QStringLiteral("Out of memory.")};
        st->time_base = c->time_base;
        check(avcodec_parameters_from_context(st->codecpar, c), QStringLiteral("The encoder parameters are not valid"));
        return st;
    }
    void encode(AVCodecContext* c, const AVStream* st, const AVFrame* f, const QString& what) const
    {
        // The encoder is always drained below, so it never refuses a frame for being full.
        check(avcodec_send_frame(c, f), what);
        for (;;) {
            const int rc = avcodec_receive_packet(c, m_packet.get());
            if (rc == AVERROR(EAGAIN) || rc == AVERROR_EOF) return;
            check(rc, what);
            if (c == m_video.get() && m_packet->duration == 0) m_packet->duration = 1;
            av_packet_rescale_ts(m_packet.get(), c->time_base, st->time_base);
            m_packet->stream_index = st->index;
            check(av_interleaved_write_frame(m_format.get(), m_packet.get()), QStringLiteral("Writing the MP4 file failed"));
        }
    }

    ff::OutputPtr m_format;
    ff::Ptr<AVCodecContext> m_video, m_audio;
    AVStream* m_videoStream = nullptr; // owned by m_format
    AVStream* m_audioStream = nullptr;
    ff::Ptr<AVPacket> m_packet;
};

/// Deletes the partial file unless the export completed.
struct PartialFile {
    QString path;
    ~PartialFile()
    {
        if (!path.isEmpty()) QFile::remove(path);
    }
};

} // namespace

std::int64_t ExportSettings::videoBitrate() const
{
    const double bitsPerPixel = quality == Quality::Small ? 0.055 : quality == Quality::Balanced ? 0.11 : 0.2;
    // Higher frame rates compress better per frame.
    const double rate = fps.value() <= 30 ? fps.value() : 30 + (fps.value() - 30) * 0.6;
    return std::max<std::int64_t>(500'000, std::llround(double(width) * height * rate * bitsPerPixel));
}

Exporter::~Exporter()
{
    m_cancel = true;
    if (m_thread.joinable()) m_thread.join();
}

void Exporter::start(std::shared_ptr<const Project> project, const ExportSettings& settings)
{
    if (m_running) return;
    if (m_thread.joinable()) m_thread.join();
    m_cancel = false;
    m_running = true;
    m_thread = std::thread([this, project = std::move(project), settings] {
        SetThreadDescription(GetCurrentThread(), L"fw-export");
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        QString error;
        try {
            run(*project, settings);
        } catch (const ExportError& e) {
            error = e.message;
        } catch (const std::exception& e) {
            error = QStringLiteral("Unexpected error: %1").arg(QString::fromUtf8(e.what()));
        }
        CoUninitialize();
        m_running = false;
        if (!error.isEmpty()) {
            qCWarning(lcExport) << "Export failed:" << error;
            emit failed(error);
        } else if (m_cancel) {
            qCInfo(lcExport) << "Export cancelled";
            emit cancelled();
        }
    });
}

void Exporter::run(const Project& p, const ExportSettings& s)
{
    const TimeUs duration = p.duration();
    if (duration <= 0) throw ExportError{QStringLiteral("The timeline is empty.")};
    if (s.width % 2 || s.height % 2 || s.width < 16 || s.height < 16) throw ExportError{QStringLiteral("The export size must be even numbers of pixels.")};
    const QFileInfo target(s.path);
    for (const auto& a : p.assets)
        if (QFileInfo(a.path) == target) throw ExportError{QStringLiteral("\"%1\" is used in this project. Choose a different file name.").arg(a.name)};
    if (!target.absoluteDir().exists()) throw ExportError{QStringLiteral("The output folder does not exist.")};
    const QStorageInfo disk(target.absolutePath());
    if (const auto need = s.estimatedBytes(duration); disk.isValid() && disk.bytesAvailable() < need)
        throw ExportError{QStringLiteral("Not enough disk space: about %1 needed, %2 free on %3.")
                              .arg(formatFileSize(need), formatFileSize(disk.bytesAvailable()), QDir::toNativeSeparators(disk.rootPath()))};

    const auto totalFrames = std::max<std::int64_t>(1, std::llround(double(duration) * s.fps.num / (double(kSecond) * s.fps.den)));
    qCInfo(lcExport) << "Export start" << s.path << s.width << "x" << s.height << s.fps.value() << "fps" << totalFrames << "frames" << s.videoBitrate() << "bit/s";

    QString error;
    auto device = D3DDevice::create(&error);
    if (!device) throw ExportError{error};
    auto compositor = Compositor::create(std::move(device), &error);
    if (!compositor) throw ExportError{error};
    const auto canvas = RenderTarget::create(compositor->device().device.Get(), s.width, s.height);
    if (!canvas) throw ExportError{QStringLiteral("The graphics device cannot render at %1x%2. Try a lower resolution.").arg(s.width).arg(s.height)};
    YuvReadback readback(*compositor, s.width, s.height);
    AudioMixer mixer;

    PartialFile partial{target.absolutePath() + QLatin1Char('/') + target.completeBaseName() + QStringLiteral(".partial.mp4")};
    QStringList warnings;
    {
        QString encoder;
        Mp4Writer writer(partial.path, s, &encoder);
        qCInfo(lcExport) << "Encoder:" << encoder;
        emit encoderChosen(encoder);

        ff::Ptr<AVFrame> video(av_frame_alloc());
        video->format = writer.pixelFormat();
        video->width = s.width;
        video->height = s.height;
        video->color_range = AVCOL_RANGE_MPEG;
        video->colorspace = AVCOL_SPC_BT709;
        video->color_primaries = AVCOL_PRI_BT709;
        video->color_trc = AVCOL_TRC_BT709;
        check(av_frame_get_buffer(video.get(), 0), QStringLiteral("Out of memory"));
        const int block = writer.audioFrameSize();
        ff::Ptr<AVFrame> audio(av_frame_alloc());
        audio->format = AV_SAMPLE_FMT_FLTP;
        audio->nb_samples = block;
        audio->sample_rate = kAudioRate;
        audio->ch_layout = AV_CHANNEL_LAYOUT_STEREO;
        check(av_frame_get_buffer(audio.get(), 0), QStringLiteral("Out of memory"));
        std::vector<float> mix(std::size_t(block) * kAudioChannels);
        const std::int64_t totalSamples = timeToSample(frameToTime(totalFrames, s.fps));
        std::int64_t sample = 0;

        const auto writeAudioUntil = [&](std::int64_t end) {
            while (sample < end) {
                const int n = int(std::min<std::int64_t>(block, totalSamples - sample));
                if (n <= 0) return;
                mixer.mix(p, sample, n, mix.data());
                check(av_frame_make_writable(audio.get()), QStringLiteral("Out of memory"));
                audio->nb_samples = n; // only the last block may be short, which AAC allows
                for (int i = 0; i < n; ++i)
                    for (int ch = 0; ch < kAudioChannels; ++ch) reinterpret_cast<float*>(audio->data[ch])[i] = mix[std::size_t(i) * 2 + std::size_t(ch)];
                audio->pts = sample;
                writer.encodeAudio(audio.get());
                sample += n;
            }
        };
        const auto writeVideo = [&](std::int64_t frame) {
            check(av_frame_make_writable(video.get()), QStringLiteral("Out of memory"));
            readback.read(frame, video.get());
            video->pts = frame;
            writer.encodeVideo(video.get());
            writeAudioUntil(timeToSample(frameToTime(frame + 1, s.fps)));
        };

        QElapsedTimer clock, sinceUpdate;
        clock.start();
        sinceUpdate.start();
        constexpr int lag = YuvReadback::kDepth - 1;
        for (std::int64_t i = 0; i < totalFrames; ++i) {
            if (m_cancel) return;
            const TimeUs t = frameToTime(i, s.fps);
            compositor->render(p, t, canvas);
            compositor->prefetch(p, t);
            readback.submit(canvas, i);
            if (i >= lag) writeVideo(i - lag);
            if (sinceUpdate.elapsed() >= 100) {
                emit progress(double(i + 1) / double(totalFrames), double(i + 1) * 1000.0 / double(std::max<qint64>(1, clock.elapsed())));
                sinceUpdate.restart();
            }
            for (const auto& e : compositor->takeErrors()) warnings.append(e);
        }
        for (std::int64_t i = std::max<std::int64_t>(0, totalFrames - lag); i < totalFrames; ++i) writeVideo(i);
        writeAudioUntil(totalSamples);
        writer.finish();
        qCInfo(lcExport) << "Encoded" << totalFrames << "frames in" << clock.elapsed() << "ms";
    }
    if (m_cancel) return;
    if (QFile::exists(s.path) && !QFile::remove(s.path))
        throw ExportError{QStringLiteral("\"%1\" could not be replaced. Close any program that has it open and export again.").arg(target.fileName())};
    if (!QFile::rename(partial.path, s.path)) throw ExportError{QStringLiteral("The finished file could not be renamed to \"%1\".").arg(target.fileName())};
    partial.path.clear();
    for (const auto& a : p.assets)
        if (a.missing) {
            for (const auto& t : p.tracks)
                if (std::any_of(t.clips.cbegin(), t.clips.cend(), [&](const Clip& c) { return c.assetId == a.id; })) {
                    warnings.append(QStringLiteral("%1 was missing and shows as \"Media offline\" in the video.").arg(a.name));
                    break;
                }
        }
    emit progress(1.0, 0.0);
    emit finished(s.path, warnings);
}

} // namespace fw
