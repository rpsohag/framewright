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
        {AgedFilmGrain, s("agedFilmGrain"), s("Aged film grain"), s("Retro"), s("old movie sepia vintage noise hair light leak"), s("Strength"), 0.8},
        {RgbShiftWrap, s("rgbShiftWrap"), s("RGB shift wrap"), s("Retro"), s("glitch colour color split channels slide around"), s("Strength"), 0.5},
        {StaticCopy, s("staticCopy"), s("Static copy"), s("Retro"), s("echo ghost double clone noise tv repeat"), s("Strength"), 0.7},
        {DigitalScreen, s("digitalScreen"), s("Digital screen"), s("Retro"), s("led pixel display matrix monitor"), s("Strength"), 0.8},
        {RoadtripGrunge, s("roadtripGrunge"), s("Roadtrip grunge"), s("Retro"), s("travel dirty texture worn border light leak film"), s("Strength"), 0.8},
        {CameraWiggle, s("cameraWiggle"), s("Camera wiggle"), s("Movement"), s("shake handheld wobble"), s("Strength"), 0.5},
        {RocketAscent, s("rocketAscent"), s("Rocket ascent"), s("Movement"), s("launch fly up fire rumble"), s("Strength"), 0.5},
        {NextPage, s("nextPage"), s("Next page"), s("Movement"), s("turn flip book paper curl"), s("Speed"), 0.6},
        {CubePop, s("cubePop"), s("Cube pop"), s("Movement"), s("3d box rotate spin bounce"), s("Strength"), 0.6},
        {CircleShock, s("circleShock"), s("Circle shock"), s("Movement"), s("rings rotate twist wave impact beat"), s("Strength"), 0.6},
        {ParallaxShake, s("parallaxShake"), s("Parallax shake"), s("Movement"), s("3d depth layers zoom beat"), s("Strength"), 0.6},
        {HeartDrift, s("heartDrift"), s("Heart drift"), s("Light and love"), s("hearts romantic wedding valentine float"), s("Amount"), 0.7},
        {BokehFlash, s("bokehFlash"), s("Bokeh flash"), s("Light and love"), s("lights circles glow party sparkle"), s("Strength"), 0.7},
        {HeartPattern, s("heartPattern"), s("Heart pattern"), s("Light and love"), s("hearts wallpaper romantic valentine love"), s("Strength"), 0.7},
        {HeartZoom, s("heartZoom"), s("Heart zoom"), s("Light and love"), s("hearts tunnel romantic valentine love"), s("Strength"), 0.7},
        {LensFlash, s("lensFlash"), s("Lens flash"), s("Light and love"), s("flare sun light star camera"), s("Strength"), 0.7},
        {LensOrbs, s("lensOrbs"), s("Lens orbs"), s("Light and love"), s("glass balls bubbles crystal light"), s("Strength"), 0.8},
        {GoldDustFade, s("goldDustFade"), s("Gold dust fade"), s("Light and love"), s("glitter sparkle particles golden wedding luxury"), s("Strength"), 0.7},
        {SnowBokehGlow, s("snowBokehGlow"), s("Snow bokeh glow"), s("Light and love"), s("winter christmas flakes cold lights"), s("Strength"), 0.7},
        {PinkGlowBurst, s("pinkGlowBurst"), s("Pink glow burst"), s("Light and love"), s("rays shine neon sparkle beat"), s("Strength"), 0.7},
        {PrismRingExpand, s("prismRingExpand"), s("Prism ring expand"), s("Light and love"), s("rainbow circle glass refraction wave"), s("Strength"), 0.7},
        {LaserGridScan, s("laserGridScan"), s("Laser grid scan"), s("Light and love"), s("neon lines scanner cyber future"), s("Strength"), 0.7},
        {PhoneTriple, s("phoneTriple"), s("Phone 3x"), s("Frames and art"), s("three phones mobile mockup screen triple"), s("Strength"), 0.7},
        {PolaroidFan, s("polaroidFan"), s("Polaroid fan"), s("Frames and art"), s("instant photos cards memories frame"), s("Strength"), 0.7},
        {PolaroidSway, s("polaroidSway"), s("Polaroid sway"), s("Frames and art"), s("instant photo hanging swing memories frame"), s("Strength"), 0.7},
        {ScribbleOver, s("scribbleOver"), s("Scribble over"), s("Frames and art"), s("draw doodle pencil sketch chalk lines"), s("Strength"), 0.8},
        {StainedGlassGlow, s("stainedGlassGlow"), s("Stained glass glow"), s("Frames and art"), s("church window mosaic colours colors"), s("Strength"), 0.8},
        {BeastMorph, s("beastMorph"), s("Beast morph"), s("Fantasy"), s("monster claws eyes horror wild warp"), s("Strength"), 0.7},
        {Mushroom, s("mushroom"), s("Mushroom"), s("Fantasy"), s("trippy psychedelic forest spores magic"), s("Strength"), 0.7},
        {PortraitMelt, s("portraitMelt"), s("Portrait melt"), s("Fantasy"), s("drip liquid wax warp face"), s("Strength"), 0.6},
        {SkullAltar, s("skullAltar"), s("Skull altar"), s("Fantasy"), s("halloween candles gothic dark horror"), s("Strength"), 0.8},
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
