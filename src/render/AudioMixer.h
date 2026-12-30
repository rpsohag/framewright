#pragma once

#include "core/Model.h"
#include "media/AudioDecoder.h"
#include "media/NoiseReducer.h"
#include "media/TimeStretch.h"
#include "render/Equalizer.h"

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
        std::unique_ptr<NoiseReducer> reducer; ///< made when it is first needed
        TimeStretch stretch;
        Equalizer equalizer;
        std::int64_t next = -1; ///< sample the equalizer has reached
        quint64 lastUsed = 0;
    };
    struct Ramp {
        TimeUs start = 0, end = 0; ///< timeline time; empty for none
    };
    /// Reads the clip's source at the speed of the clip, without its noise if that was asked for.
    static void read(Source& s, const Clip& c, std::int64_t position, int frames, float* out);
    /// Null if the clip makes no sound.
    Source* sourceFor(const Project& p, const Clip& c);
    void mixTracks(const Project& p, bool ducked, std::int64_t start, int frames, float* out);
    /// Adds the clips that make room for others, turned down while `out` already has sound.
    void mixDucked(const Project& p, std::int64_t start, int frames, float* out);
    void mixClip(const Project& p, const Clip& c, std::int64_t start, int frames, float* out, TimeUs from, TimeUs to, Ramp in, Ramp out_);

    std::unordered_map<QString, Source> m_sources;
    std::vector<float> m_scratch;
    std::vector<float> m_ducked;
    std::int64_t m_duckNext = -1;
    double m_duckLevel = 0;
    double m_duckGain = 1;
    quint64 m_block = 0;
};

} // namespace fw
