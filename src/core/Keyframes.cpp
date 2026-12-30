#include "core/Keyframes.h"

#include <algorithm>

namespace fw {
namespace {

Keyframe keyOf(const Clip& pose, TimeUs offset)
{
    return {.offset = offset, .posX = pose.posX, .posY = pose.posY, .scale = pose.scale, .rotation = pose.rotation, .opacity = pose.opacity};
}

void take(Clip& c, const Keyframe& k)
{
    c.posX = k.posX;
    c.posY = k.posY;
    c.scale = k.scale;
    c.rotation = k.rotation;
    c.opacity = k.opacity;
}

/// The last frame that shows the clip.
TimeUs lastFrame(const Clip& c, Rational fps) { return std::max(c.start, roundToFrame(c.end() - frameDuration(fps), fps)); }

} // namespace

Clip posedAt(const Clip& c, TimeUs t)
{
    Clip out = c;
    if (c.keyframes.isEmpty()) return out;
    out.keyframes.clear();
    const TimeUs at = t - c.start;
    const auto next = std::find_if(c.keyframes.cbegin(), c.keyframes.cend(), [&](const Keyframe& k) { return k.offset > at; });
    if (next == c.keyframes.cbegin() || next == c.keyframes.cend()) {
        take(out, next == c.keyframes.cend() ? c.keyframes.last() : c.keyframes.first());
        return out;
    }
    const Keyframe &a = *(next - 1), &b = *next;
    double u = double(at - a.offset) / double(b.offset - a.offset);
    if (a.smooth) u = u * u * (3 - 2 * u); // starts and stops gently
    take(out, {.posX = std::lerp(a.posX, b.posX, u), .posY = std::lerp(a.posY, b.posY, u), .scale = std::lerp(a.scale, b.scale, u),
               .rotation = std::lerp(a.rotation, b.rotation, u), .opacity = std::lerp(a.opacity, b.opacity, u)});
    return out;
}

void setPoseAt(Clip& c, const Clip& pose, TimeUs t, Rational fps)
{
    take(c, keyOf(pose, 0));
    if (c.keyframes.isEmpty()) return;
    t = std::clamp(roundToFrame(t, fps), c.start, lastFrame(c, fps));
    int i = keyframeAt(c, t, fps);
    if (i < 0) {
        addKeyframe(c, t, fps);
        i = keyframeAt(c, t, fps);
    }
    if (i < 0) return;
    Keyframe k = keyOf(pose, c.keyframes[i].offset);
    k.smooth = c.keyframes[i].smooth;
    c.keyframes[i] = k;
}

int keyframeAt(const Clip& c, TimeUs t, Rational fps)
{
    const auto frame = roundToFrame(t, fps);
    for (int i = 0; i < c.keyframes.size(); ++i)
        if (std::abs(roundToFrame(c.start + c.keyframes[i].offset, fps) - frame) <= 1) return i;
    return -1;
}

bool addKeyframe(Clip& c, TimeUs t, Rational fps)
{
    t = roundToFrame(t, fps);
    if (t < c.start || t >= c.end() || keyframeAt(c, t, fps) >= 0) return false;
    Keyframe k = keyOf(posedAt(c, t), t - c.start);
    const auto next = std::find_if(c.keyframes.begin(), c.keyframes.end(), [&](const Keyframe& o) { return o.offset > k.offset; });
    if (next != c.keyframes.begin()) k.smooth = (next - 1)->smooth;
    c.keyframes.insert(next, k);
    return true;
}

bool removeKeyframe(Clip& c, int index)
{
    if (index < 0 || index >= c.keyframes.size()) return false;
    const Keyframe k = c.keyframes.takeAt(index);
    if (c.keyframes.isEmpty()) take(c, k);
    return true;
}

bool moveKeyframe(Clip& c, int index, TimeUs t, Rational fps)
{
    if (index < 0 || index >= c.keyframes.size()) return false;
    const TimeUs frame = frameDuration(fps);
    TimeUs low = c.start, high = lastFrame(c, fps);
    if (index > 0) low = std::max(low, roundToFrame(c.start + c.keyframes[index - 1].offset + frame, fps));
    if (index + 1 < c.keyframes.size()) high = std::min(high, roundToFrame(c.start + c.keyframes[index + 1].offset - frame, fps));
    if (low > high) return false;
    const TimeUs offset = std::clamp(roundToFrame(t, fps), low, high) - c.start;
    if (offset == c.keyframes[index].offset) return false;
    c.keyframes[index].offset = offset;
    return true;
}

double largestScale(const Clip& c)
{
    double most = c.keyframes.isEmpty() ? c.scale : 0;
    for (const auto& k : c.keyframes) most = std::max(most, k.scale);
    return most;
}

} // namespace fw
