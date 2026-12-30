#pragma once

#include "core/Model.h"

namespace fw {

/// A clip with keyframes moves from one to the next: position, size, rotation and opacity together. Without any it keeps
/// the values of the clip itself.

/// The clip as it looks at a time on the timeline: with the values of that moment, and without keyframes.
[[nodiscard]] Clip posedAt(const Clip& c, TimeUs t);
/// Gives the clip the position, size, rotation and opacity of `pose`. With keyframes this changes the one at `t`, or adds
/// one there.
void setPoseAt(Clip& c, const Clip& pose, TimeUs t, Rational fps);

/// Index of the keyframe on the frame at `t`, or -1.
[[nodiscard]] int keyframeAt(const Clip& c, TimeUs t, Rational fps);
/// Keeps how the clip looks at `t`. False if there is a keyframe already, or `t` is outside the clip.
bool addKeyframe(Clip& c, TimeUs t, Rational fps);
/// After the last one is gone, the clip stays as it was there.
bool removeKeyframe(Clip& c, int index);
/// Moves one in time, as far as its neighbours and the ends of the clip allow. It keeps its index.
bool moveKeyframe(Clip& c, int index, TimeUs t, Rational fps);
/// The largest size it gets, so that texts are drawn sharp enough only once.
[[nodiscard]] double largestScale(const Clip& c);

} // namespace fw
