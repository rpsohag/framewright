#pragma once

#include <QString>
#include <cmath>
#include <cstdint>

namespace fw {

/// All timeline and source positions are integer microseconds. Frame positions are derived from them, never stored.
using TimeUs = std::int64_t;
inline constexpr TimeUs kSecond = 1'000'000;

struct Rational {
    int num = 30;
    int den = 1;
    [[nodiscard]] double value() const { return den ? double(num) / den : 0.0; }
    bool operator==(const Rational&) const = default;
};

[[nodiscard]] inline TimeUs frameToTime(std::int64_t frame, Rational fps)
{
    return std::llround(double(frame) * double(kSecond) * fps.den / fps.num);
}

/// Frame that is on screen at `t`. The 1 us tolerance absorbs the rounding in frameToTime().
[[nodiscard]] inline std::int64_t frameAt(TimeUs t, Rational fps)
{
    return std::int64_t(std::floor(double(t + 1) * fps.num / (double(kSecond) * fps.den)));
}

/// Nearest frame boundary to `t`.
[[nodiscard]] inline TimeUs roundToFrame(TimeUs t, Rational fps)
{
    return frameToTime(std::llround(double(t) * fps.num / (double(kSecond) * fps.den)), fps);
}

[[nodiscard]] inline TimeUs frameDuration(Rational fps) { return frameToTime(1, fps); }

/// HH:MM:SS:FF
[[nodiscard]] QString formatTimecode(TimeUs t, Rational fps);
/// M:SS or H:MM:SS, for badges and labels.
[[nodiscard]] QString formatDuration(TimeUs t);
[[nodiscard]] QString formatFileSize(std::int64_t bytes);

} // namespace fw
