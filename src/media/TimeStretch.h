#pragma once

#include "core/Types.h"

#include <functional>
#include <vector>

namespace fw {

/// Plays sound faster or slower without changing its pitch: short pieces are taken from the source at another pace and
/// joined where their waves match (WSOLA).
class TimeStretch {
public:
    /// Fills a buffer with stereo frames from a source position, which is never negative.
    using Reader = std::function<void(std::int64_t position, int frames, float* out)>;

    /// Stereo frames of the changed sound. Position n is source position n * speed, so a pause is where it is in the picture.
    void read(const Reader& source, double speed, std::int64_t position, int frames, float* out);

private:
    static constexpr int kSize = 2048, kHop = kSize / 2; ///< 43 ms pieces, half of each over the next
    static constexpr int kSearch = 512;                  ///< how far a piece may be moved to fit, each way

    void step(const Reader& source);
    void fetch(const Reader& source, std::int64_t from, std::int64_t to);
    [[nodiscard]] std::int64_t bestStart(std::int64_t wanted) const;
    [[nodiscard]] const float* at(std::int64_t position) const { return m_input.data() + (position - m_inputStart) * 2; }

    double m_speed = 0;
    std::vector<float> m_input; ///< source sound from m_inputStart on
    std::vector<float> m_mono;  ///< the same, both channels together
    std::int64_t m_inputStart = 0;
    std::int64_t m_piece = 0; ///< number of the next piece
    std::int64_t m_last = -1; ///< where the last one was taken from; below -kSize if there is none
    bool m_first = true;
    std::vector<float> m_tail;  ///< second half of the last piece, still to be joined
    std::vector<float> m_ready; ///< finished sound; starts at m_next
    std::int64_t m_next = -1;
};

} // namespace fw
