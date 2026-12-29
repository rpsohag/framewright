#include "media/AudioDecoder.h"

#include "core/Log.h"

#include <algorithm>

namespace fw {

std::unique_ptr<AudioDecoder> AudioDecoder::open(const QString& path, QString* error)
{
    std::unique_ptr<AudioDecoder> d(new AudioDecoder);
    d->m_path = path;
    auto in = ff::openInput(path);
    if (!in.ctx) {
        if (error) *error = in.error;
        return nullptr;
    }
    d->m_format = std::move(in.ctx);
    d->m_stream = ff::bestAudioStream(d->m_format.get());
    if (d->m_stream < 0) {
        if (error) *error = QStringLiteral("The file has no audio stream.");
        return nullptr;
    }
    for (unsigned i = 0; i < d->m_format->nb_streams; ++i)
        d->m_format->streams[i]->discard = int(i) == d->m_stream ? AVDISCARD_DEFAULT : AVDISCARD_ALL;
    const auto* st = d->m_format->streams[d->m_stream];
    if (d->m_format->start_time != AV_NOPTS_VALUE) d->m_startTime = d->m_format->start_time;
    const AVCodec* codec = avcodec_find_decoder(st->codecpar->codec_id);
    if (!codec) {
        if (error)
            *error = QStringLiteral("The audio codec \"%1\" is not supported. Convert the audio to AAC, MP3 or WAV.")
                         .arg(QString::fromUtf8(avcodec_get_name(st->codecpar->codec_id)));
        return nullptr;
    }
    d->m_codec.reset(avcodec_alloc_context3(codec));
    int rc = avcodec_parameters_to_context(d->m_codec.get(), st->codecpar);
    d->m_codec->pkt_timebase = st->time_base;
    if (rc >= 0) rc = avcodec_open2(d->m_codec.get(), codec, nullptr);
    if (rc < 0) {
        qCWarning(lcMedia) << "Opening audio decoder failed:" << path << ff::errorString(rc);
        if (error) *error = QStringLiteral("The audio decoder could not be started (%1).").arg(ff::errorString(rc));
        return nullptr;
    }
    d->m_packet.reset(av_packet_alloc());
    d->m_frame.reset(av_frame_alloc());
    return d;
}

void AudioDecoder::seek(std::int64_t position)
{
    m_buffer.clear();
    m_positioned = true;
    m_validFrom = position;
    m_synced = m_eof = false;
    m_errors = 0;
    m_swr.reset();
    m_inFormat = -1;
    // Land early: lossy codecs need a few packets before their output is correct.
    const TimeUs t = std::max<TimeUs>(0, sampleToTime(position) - kSecond / 10) + m_startTime;
    const auto* st = m_format->streams[m_stream];
    int rc = av_seek_frame(m_format.get(), m_stream, av_rescale_q(t, AV_TIME_BASE_Q, st->time_base), AVSEEK_FLAG_BACKWARD);
    if (rc < 0) rc = avformat_seek_file(m_format.get(), -1, INT64_MIN, m_startTime, INT64_MAX, 0);
    if (rc < 0) qCWarning(lcMedia) << "Audio seek failed:" << m_path << ff::errorString(rc);
    avcodec_flush_buffers(m_codec.get());
}

void AudioDecoder::append(const AVFrame* f)
{
    AVChannelLayout layout = f->ch_layout;
    if (layout.order == AV_CHANNEL_ORDER_UNSPEC) av_channel_layout_default(&layout, f->ch_layout.nb_channels);
    if (!m_swr || m_inFormat != f->format || m_inRate != f->sample_rate || av_channel_layout_compare(&m_inLayout, &layout) != 0) {
        SwrContext* raw = nullptr;
        const AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
        if (swr_alloc_set_opts2(&raw, &stereo, AV_SAMPLE_FMT_FLT, kAudioRate, &layout, AVSampleFormat(f->format), f->sample_rate, 0, nullptr) < 0) return;
        m_swr.reset(raw);
        if (layout.nb_channels == 1) {
            // The default places mono at -3 dB; people expect a mono recording to keep its level.
            const double full[2] = {1.0, 1.0};
            swr_set_matrix(raw, full, 1);
        }
        if (swr_init(raw) < 0) {
            qCWarning(lcMedia) << "Audio conversion is not possible for" << m_path;
            m_swr.reset();
            return;
        }
        m_inFormat = f->format;
        m_inRate = f->sample_rate;
        av_channel_layout_copy(&m_inLayout, &layout);
    }
    if (!m_synced) {
        const auto ts = f->best_effort_timestamp;
        const auto us = ts == AV_NOPTS_VALUE ? m_startTime : av_rescale_q(ts, m_format->streams[m_stream]->time_base, AV_TIME_BASE_Q);
        m_bufferPos = timeToSample(us - m_startTime);
        m_synced = true;
    }
    const int capacity = swr_get_out_samples(m_swr.get(), f->nb_samples);
    if (capacity <= 0) return;
    const std::size_t old = m_buffer.size();
    m_buffer.resize(old + std::size_t(capacity) * kAudioChannels);
    auto* dst = reinterpret_cast<uint8_t*>(m_buffer.data() + old);
    const int got = swr_convert(m_swr.get(), &dst, capacity, const_cast<const uint8_t**>(f->extended_data), f->nb_samples);
    m_buffer.resize(old + std::size_t(std::max(0, got)) * kAudioChannels);
}

bool AudioDecoder::decodeMore()
{
    while (!m_eof) {
        int rc = avcodec_receive_frame(m_codec.get(), m_frame.get());
        if (rc == 0) {
            append(m_frame.get());
            av_frame_unref(m_frame.get());
            m_errors = 0;
            return true;
        }
        if (rc == AVERROR_EOF) break;
        rc = av_read_frame(m_format.get(), m_packet.get());
        if (rc < 0) {
            avcodec_send_packet(m_codec.get(), nullptr);
            // Drain what is left in the decoder.
            while (avcodec_receive_frame(m_codec.get(), m_frame.get()) == 0) {
                append(m_frame.get());
                av_frame_unref(m_frame.get());
            }
            break;
        }
        if (m_packet->stream_index == m_stream && avcodec_send_packet(m_codec.get(), m_packet.get()) < 0 && ++m_errors > 100) {
            av_packet_unref(m_packet.get());
            break;
        }
        av_packet_unref(m_packet.get());
    }
    m_eof = true;
    return false;
}

void AudioDecoder::read(std::int64_t position, int frames, float* out)
{
    std::fill_n(out, std::size_t(frames) * kAudioChannels, 0.0f);
    const auto buffered = [&] { return std::int64_t(m_buffer.size() / kAudioChannels); };
    const std::int64_t reach = std::max(m_validFrom, m_synced ? m_bufferPos + buffered() : m_validFrom) + kAudioRate;
    if (!m_positioned || position < m_validFrom || position > reach) seek(position);
    while (!m_eof && (!m_synced || m_bufferPos + buffered() < position + frames)) {
        decodeMore();
        // Drop audio that is already behind the read position.
        const std::int64_t skip = m_synced ? std::clamp<std::int64_t>(position - m_bufferPos, 0, buffered()) : 0;
        if (skip > kAudioRate / 4) {
            m_buffer.erase(m_buffer.begin(), m_buffer.begin() + skip * kAudioChannels);
            m_bufferPos += skip;
        }
    }
    m_validFrom = position + frames;
    if (!m_synced) return;
    const std::int64_t from = std::max(position, m_bufferPos);
    const std::int64_t to = std::min(position + frames, m_bufferPos + buffered());
    if (to > from)
        std::copy_n(m_buffer.data() + (from - m_bufferPos) * kAudioChannels, std::size_t(to - from) * kAudioChannels, out + (from - position) * kAudioChannels);
    const std::int64_t used = std::clamp<std::int64_t>(position + frames - m_bufferPos, 0, buffered());
    m_buffer.erase(m_buffer.begin(), m_buffer.begin() + used * kAudioChannels);
    m_bufferPos += used;
}

} // namespace fw
