#pragma once

#include "core/Types.h"
#include "media/Ffmpeg.h"

#include <QString>
#include <algorithm>
#include <memory>
#include <vector>

namespace fw {

/// The whole audio path runs at this format; sources are converted on decode.
inline constexpr int kAudioRate = 48000;
inline constexpr int kAudioChannels = 2;

[[nodiscard]] inline std::int64_t timeToSample(TimeUs t) { return std::int64_t(std::floor(double(t) * kAudioRate / kSecond + 0.5)); }
[[nodiscard]] inline TimeUs sampleToTime(std::int64_t s) { return std::int64_t(std::floor(double(s) * kSecond / kAudioRate + 0.5)); }

/// Decodes one file's audio as 48 kHz interleaved stereo float with sample-accurate positioning.
class AudioDecoder {
public:
    [[nodiscard]] static std::unique_ptr<AudioDecoder> open(const QString& path, QString* error);

    ~AudioDecoder() { av_channel_layout_uninit(&m_inLayout); }
    AudioDecoder(const AudioDecoder&) = delete;
    AudioDecoder& operator=(const AudioDecoder&) = delete;

    /// Fills `out` with `frames` stereo frames from source sample `position`. Consecutive positions stream; others seek.
    /// Where the source has no audio the output is silent.
    void read(std::int64_t position, int frames, float* out);
    /// Length of the file as its header gives it, 0 if unknown.
    [[nodiscard]] TimeUs duration() const { return std::max<TimeUs>(0, m_format->duration); }

private:
    AudioDecoder() = default;
    void seek(std::int64_t position);
    bool decodeMore();
    void append(const AVFrame* frame);

    QString m_path;
    ff::Ptr<AVFormatContext> m_format;
    ff::Ptr<AVCodecContext> m_codec;
    ff::Ptr<SwrContext> m_swr;
    ff::Ptr<AVPacket> m_packet;
    ff::Ptr<AVFrame> m_frame;
    AVChannelLayout m_inLayout{};
    int m_inRate = 0;
    int m_inFormat = -1;
    int m_stream = -1;
    TimeUs m_startTime = 0;
    std::vector<float> m_buffer; ///< decoded, not yet consumed; starts at m_bufferPos
    std::int64_t m_bufferPos = 0;
    std::int64_t m_validFrom = 0; ///< everything between here and m_bufferPos is known to be silent
    bool m_positioned = false;
    bool m_synced = false; ///< m_bufferPos is known, i.e. a frame was decoded since the last seek
    bool m_eof = false;
    int m_errors = 0;
};

} // namespace fw
