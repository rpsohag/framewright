#pragma once

#include "core/Model.h"
#include "media/AudioDecoder.h"

#include <QHash>
#include <memory>
#include <unordered_map>
#include <vector>

namespace fw {

/// Mixes all audible clips to 48 kHz stereo. Used by playback and export; single threaded per instance.
class AudioMixer {
public:
    /// Renders `frames` stereo frames starting at timeline sample `start`.
    void mix(const Project& p, std::int64_t start, int frames, float* out);
    /// Opens decoders for clips that begin within the next second (at most one per call, to bound the delay).
    void prefetch(const Project& p, std::int64_t start);

private:
    struct Source {
        QString path;
        std::unique_ptr<AudioDecoder> decoder;
        quint64 lastUsed = 0;
    };
    struct Ramp {
        TimeUs start = 0, end = 0; ///< timeline time; empty for none
    };
    AudioDecoder* decoderFor(const Project& p, const Clip& c);
    void mixClip(const Project& p, const Clip& c, std::int64_t start, int frames, float* out, TimeUs from, TimeUs to, Ramp in, Ramp out_);

    std::unordered_map<QString, Source> m_sources;
    std::vector<float> m_scratch;
    quint64 m_block = 0;
};

} // namespace fw
