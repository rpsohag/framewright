#include "core/Effects.h"

#include <algorithm>

namespace fw {

const QList<EffectInfo>& effectInfos()
{
    using enum EffectType;
    const auto s = [](const char* text) { return QString::fromLatin1(text); };
    static const QList<EffectInfo> list{
        {GrainyCrackle, s("grainyCrackle"), s("Grainy crackle"), s("Retro"), s("film grain noise dust scratches old movie"), s("Strength"), 0.7},
        {OldTv, s("oldTv"), s("Old TV"), s("Retro"), s("television crt screen scan lines static vhs"), s("Strength"), 0.7},
        {RgbShear, s("rgbShear"), s("RGB shear"), s("Retro"), s("glitch colour color split chromatic 3d"), s("Strength"), 0.6},
        {CameraWiggle, s("cameraWiggle"), s("Camera wiggle"), s("Movement"), s("shake handheld wobble"), s("Strength"), 0.5},
        {RocketAscent, s("rocketAscent"), s("Rocket ascent"), s("Movement"), s("launch fly up fire rumble"), s("Strength"), 0.5},
        {NextPage, s("nextPage"), s("Next page"), s("Movement"), s("turn flip book paper curl"), s("Speed"), 0.6},
        {HeartDrift, s("heartDrift"), s("Heart drift"), s("Light and love"), s("hearts romantic wedding valentine float"), s("Amount"), 0.7},
        {BokehFlash, s("bokehFlash"), s("Bokeh flash"), s("Light and love"), s("lights circles glow party sparkle"), s("Strength"), 0.7},
    };
    return list;
}

const EffectInfo* effectInfo(EffectType type)
{
    const auto& all = effectInfos();
    const auto it = std::find_if(all.cbegin(), all.cend(), [&](const EffectInfo& i) { return i.type == type; });
    return it == all.cend() ? nullptr : &*it;
}

} // namespace fw
