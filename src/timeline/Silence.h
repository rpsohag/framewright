#pragma once

#include "core/Model.h"

#include <QByteArray>
#include <QSet>
#include <functional>
#include <vector>

/// Finds the pauses in speech, so that they can be cut out with ops::cutTime().
namespace fw {

/// A stretch of the timeline.
struct TimeSpan {
    TimeUs start = 0, end = 0;
    bool operator==(const TimeSpan&) const = default;
};

inline constexpr int kLevelsPerSecond = 50;
/// How loud the timeline is, 0..1 (more if the volume is turned up), kLevelsPerSecond times a second. Negative where there is
/// nothing to judge.
using SoundLevels = std::vector<float>;
/// Listens to these clips together. `peaks` gives the loudest moments of a file, kLevelsPerSecond of them a second, 0..255.
[[nodiscard]] SoundLevels soundLevels(const Project& p, const QSet<QString>& clips, const std::function<QByteArray(const MediaAsset&)>& peaks);
/// What is quieter than this is probably a pause: a level between the background noise and the voice.
[[nodiscard]] double suggestedPauseLevel(const SoundLevels& levels);

struct PauseOptions {
    double level = 0.02;             ///< quieter is silent
    TimeUs shortest = kSecond / 2;   ///< shorter pauses stay
    TimeUs keep = 3 * kSecond / 20;  ///< that much of a pause stays next to the sound before and after it
};
[[nodiscard]] QList<TimeSpan> pauses(const SoundLevels& levels, const PauseOptions& options);

} // namespace fw
