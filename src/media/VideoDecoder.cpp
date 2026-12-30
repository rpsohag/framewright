#include "media/VideoDecoder.h"

#include "core/Log.h"

#include <d3d11.h> // must come first: its C++ operators cannot be declared inside extern "C"

extern "C" {
#include <libavutil/hwcontext_d3d11va.h>
}

#include <algorithm>

namespace fw {
namespace {

/// Decoding forward is cheaper than seeking up to about this distance.
constexpr TimeUs kForwardWindow = 2 * kSecond;

AVPixelFormat pickFormat(AVCodecContext* ctx, const AVPixelFormat* formats)
{
    for (const auto* f = formats; *f != AV_PIX_FMT_NONE; ++f)
        if (*f == AV_PIX_FMT_D3D11) return *f;
    qCInfo(lcMedia) << "No GPU decoding for this stream, using software:" << avcodec_get_name(ctx->codec_id);
    return avcodec_default_get_format(ctx, formats);
}

} // namespace

std::unique_ptr<VideoDecoder> VideoDecoder::open(const QString& path, ID3D11Device* device, QString* error, bool keyframesOnly)
{
    std::unique_ptr<VideoDecoder> d(new VideoDecoder);
    d->m_path = path;
    d->m_keyframesOnly = keyframesOnly;
    auto in = ff::openInput(path);
    if (!in.ctx) {
        if (error) *error = in.error;
        return nullptr;
    }
    d->m_format = std::move(in.ctx);
    d->m_stream = ff::bestVideoStream(d->m_format.get());
    if (d->m_stream < 0) {
        if (error) *error = QStringLiteral("The file has no video stream.");
        return nullptr;
    }
    for (unsigned i = 0; i < d->m_format->nb_streams; ++i)
        d->m_format->streams[i]->discard = int(i) == d->m_stream ? AVDISCARD_DEFAULT : AVDISCARD_ALL;
    const auto* st = d->m_format->streams[d->m_stream];
    // Containers start all streams on a common clock; source time 0 is the container start, not the first video frame.
    if (d->m_format->start_time != AV_NOPTS_VALUE) d->m_startTime = d->m_format->start_time;
    else if (st->start_time != AV_NOPTS_VALUE) d->m_startTime = av_rescale_q(st->start_time, st->time_base, AV_TIME_BASE_Q);
    d->m_rotation = ff::streamRotation(st);
    const AVRational sar = av_guess_sample_aspect_ratio(d->m_format.get(), d->m_format->streams[d->m_stream], nullptr);
    if (sar.num > 0 && sar.den > 0) d->m_sar = av_q2d(sar);
    d->m_packet.reset(av_packet_alloc());
    d->m_current.reset(av_frame_alloc());
    d->m_next.reset(av_frame_alloc());
    if (!(device && d->openCodec(device, nullptr)) && !d->openCodec(nullptr, error)) return nullptr;
    return d;
}

bool VideoDecoder::openCodec(ID3D11Device* device, QString* error)
{
    m_codec.reset();
    m_hwDevice.reset();
    const auto* par = m_format->streams[m_stream]->codecpar;
    const AVCodec* codec = avcodec_find_decoder(par->codec_id);
    if (!codec) {
        if (error)
            *error = QStringLiteral("The video codec \"%1\" is not supported. Convert the file to H.264 MP4 and import it again.")
                         .arg(QString::fromUtf8(avcodec_get_name(par->codec_id)));
        return false;
    }
    if (device) {
        bool supported = false;
        for (int i = 0; const auto* cfg = avcodec_get_hw_config(codec, i); ++i)
            supported |= cfg->pix_fmt == AV_PIX_FMT_D3D11 && (cfg->methods & AV_CODEC_HW_CONFIG_METHOD_HW_DEVICE_CTX);
        if (!supported) return false;
        ff::Ptr<AVBufferRef> hw(av_hwdevice_ctx_alloc(AV_HWDEVICE_TYPE_D3D11VA));
        if (!hw) return false;
        auto* ctx = reinterpret_cast<AVHWDeviceContext*>(hw->data);
        auto* d3d = static_cast<AVD3D11VADeviceContext*>(ctx->hwctx);
        d3d->device = device;
        device->AddRef(); // released by FFmpeg together with the context
        if (av_hwdevice_ctx_init(hw.get()) < 0) return false;
        m_hwDevice = std::move(hw);
    }
    m_codec.reset(avcodec_alloc_context3(codec));
    int rc = avcodec_parameters_to_context(m_codec.get(), par);
    m_codec->pkt_timebase = m_format->streams[m_stream]->time_base;
    if (m_hwDevice) {
        m_codec->hw_device_ctx = av_buffer_ref(m_hwDevice.get());
        m_codec->get_format = pickFormat;
        m_codec->extra_hw_frames = 4; // the two frames held here, plus slack
        m_codec->thread_count = 1;
    } else {
        m_codec->thread_count = std::clamp(av_cpu_count() / 2, 1, 8);
    }
    if (m_keyframesOnly) m_codec->skip_frame = AVDISCARD_NONKEY;
    if (rc >= 0) rc = avcodec_open2(m_codec.get(), codec, nullptr);
    if (rc < 0) {
        qCWarning(lcMedia) << "Opening decoder failed:" << m_path << codec->name << ff::errorString(rc) << "hardware" << (device != nullptr);
        if (error) *error = QStringLiteral("The %1 decoder could not be started (%2).").arg(QString::fromUtf8(codec->name), ff::errorString(rc));
        m_codec.reset();
        m_hwDevice.reset();
        return false;
    }
    m_haveCurrent = m_haveNext = m_eof = m_draining = false;
    return true;
}

TimeUs VideoDecoder::frameTime(const AVFrame* f) const
{
    const auto ts = f->best_effort_timestamp != AV_NOPTS_VALUE ? f->best_effort_timestamp : f->pts;
    if (ts == AV_NOPTS_VALUE) return 0;
    return av_rescale_q(ts, m_format->streams[m_stream]->time_base, AV_TIME_BASE_Q) - m_startTime;
}

bool VideoDecoder::seek(TimeUs t)
{
    const auto* st = m_format->streams[m_stream];
    const auto ts = av_rescale_q(std::max<TimeUs>(0, t) + m_startTime, AV_TIME_BASE_Q, st->time_base);
    int rc = av_seek_frame(m_format.get(), m_stream, ts, AVSEEK_FLAG_BACKWARD);
    if (rc < 0) rc = avformat_seek_file(m_format.get(), -1, INT64_MIN, m_startTime, INT64_MAX, 0);
    if (rc < 0) qCWarning(lcMedia) << "Seek failed:" << m_path << t << ff::errorString(rc);
    avcodec_flush_buffers(m_codec.get());
    m_haveCurrent = m_haveNext = m_eof = m_draining = false;
    return rc >= 0;
}

bool VideoDecoder::decodeNext()
{
    if (m_eof) return false;
    for (;;) {
        int rc = avcodec_receive_frame(m_codec.get(), m_next.get());
        if (rc == 0) {
            m_errors = 0;
            m_haveNext = true;
            return true;
        }
        if (rc == AVERROR_EOF) {
            m_eof = true;
            return false;
        }
        if (rc != AVERROR(EAGAIN)) {
            m_error = ff::errorString(rc);
            if (++m_errors > 50) {
                m_eof = true;
                return false;
            }
        }
        if (m_draining) {
            m_eof = true;
            return false;
        }
        rc = av_read_frame(m_format.get(), m_packet.get());
        if (rc < 0) {
            avcodec_send_packet(m_codec.get(), nullptr);
            m_draining = true;
            continue;
        }
        if (m_packet->stream_index == m_stream) {
            rc = avcodec_send_packet(m_codec.get(), m_packet.get());
            if (rc < 0 && rc != AVERROR(EAGAIN)) {
                m_error = ff::errorString(rc);
                // A few damaged packets are normal after a seek; give up only if nothing decodes at all.
                if (++m_errors > 50) m_eof = true;
            }
        }
        av_packet_unref(m_packet.get());
        if (m_eof) return false;
    }
}

const AVFrame* VideoDecoder::lookup(TimeUs t)
{
    const bool behind = m_haveCurrent && t < frameTime(m_current.get()) - 1;
    const bool farAhead = m_haveCurrent && !m_eof && t > frameTime(m_current.get()) + kForwardWindow;
    if (!m_haveCurrent || behind || farAhead) {
        if (!seek(t)) return nullptr;
    }
    for (;;) {
        if (!m_haveNext && !decodeNext()) break;
        // Keep the very first frame even if it is later than t, so the start of a stream never shows nothing.
        if (m_haveCurrent && frameTime(m_next.get()) > t + 1) break;
        std::swap(m_current, m_next);
        av_frame_unref(m_next.get());
        m_haveCurrent = true;
        m_haveNext = false;
        ++m_serial;
        if (frameTime(m_current.get()) > t + 1) break;
    }
    return m_haveCurrent ? m_current.get() : nullptr;
}

const AVFrame* VideoDecoder::nextFrame(TimeUs* time)
{
    const AVFrame* f = nullptr;
    if (!m_haveCurrent) f = frameAt(0);
    else if (m_haveNext || decodeNext()) f = lookup(std::max(frameTime(m_next.get()), frameTime(m_current.get())));
    if (f) *time = frameTime(f);
    return f;
}

const AVFrame* VideoDecoder::frameAt(TimeUs t)
{
    const AVFrame* f = lookup(t);
    if (!f && m_hwDevice) {
        qCWarning(lcMedia) << "GPU decoding failed, retrying in software:" << m_path << m_error;
        m_errors = 0;
        if (openCodec(nullptr, &m_error)) f = lookup(t);
    }
    if (!f) {
        // Seeking past the last keyframe of a damaged or oddly indexed file can come up empty; step back once.
        f = lookup(std::max<TimeUs>(0, t - 5 * kSecond));
    }
    return f;
}

} // namespace fw
