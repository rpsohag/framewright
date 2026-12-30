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
        {OffsetGhosting, s("offsetGhosting"), s("Offset ghosting"), s("Retro"), s("double echo copies shadow blur"), s("Strength"), 0.7},
        {SecurityScan, s("securityScan"), s("Security scan"), s("Retro"), s("camera cctv surveillance recording target green"), s("Strength"), 0.8},
        {CameraWiggle, s("cameraWiggle"), s("Camera wiggle"), s("Movement"), s("shake handheld wobble"), s("Strength"), 0.5},
        {RocketAscent, s("rocketAscent"), s("Rocket ascent"), s("Movement"), s("launch fly up fire rumble"), s("Strength"), 0.5},
        {NextPage, s("nextPage"), s("Next page"), s("Movement"), s("turn flip book paper curl"), s("Speed"), 0.6},
        {CubePop, s("cubePop"), s("Cube pop"), s("Movement"), s("3d box rotate spin bounce"), s("Strength"), 0.6},
        {CircleShock, s("circleShock"), s("Circle shock"), s("Movement"), s("rings rotate twist wave impact beat"), s("Strength"), 0.6},
        {ParallaxShake, s("parallaxShake"), s("Parallax shake"), s("Movement"), s("3d depth layers zoom beat"), s("Strength"), 0.6},
        {BlueSliceWhip, s("blueSliceWhip"), s("Blue slice whip"), s("Movement"), s("strips cut slash fast beat"), s("Strength"), 0.6},
        {SilkGlide, s("silkGlide"), s("Silk glide"), s("Movement"), s("fabric cloth satin wave smooth"), s("Strength"), 0.7},
        {SlowWobble, s("slowWobble"), s("Slow wobble"), s("Movement"), s("jelly wave sway dream drunk"), s("Strength"), 0.7},
        {CubeRevolve, s("cubeRevolve"), s("Cube revolve"), s("Movement"), s("3d box rotate turn sides"), s("Strength"), 0.6},
        {FlameShockwave, s("flameShockwave"), s("Flame shockwave"), s("Movement"), s("fire ring explosion blast beat"), s("Strength"), 0.7},
        {BokehFlash, s("bokehFlash"), s("Bokeh flash"), s("Light"), s("lights circles glow party sparkle"), s("Strength"), 0.7},
        {LensFlash, s("lensFlash"), s("Lens flash"), s("Light"), s("flare sun light star camera"), s("Strength"), 0.7},
        {LensOrbs, s("lensOrbs"), s("Lens orbs"), s("Light"), s("glass balls bubbles crystal light"), s("Strength"), 0.8},
        {GoldDustFade, s("goldDustFade"), s("Gold dust fade"), s("Light"), s("glitter sparkle particles golden wedding luxury"), s("Strength"), 0.7},
        {SnowBokehGlow, s("snowBokehGlow"), s("Snow bokeh glow"), s("Light"), s("winter christmas flakes cold lights"), s("Strength"), 0.7},
        {PinkGlowBurst, s("pinkGlowBurst"), s("Pink glow burst"), s("Light"), s("rays shine neon sparkle beat"), s("Strength"), 0.7},
        {PrismRingExpand, s("prismRingExpand"), s("Prism ring expand"), s("Light"), s("rainbow circle glass refraction wave"), s("Strength"), 0.7},
        {LaserGridScan, s("laserGridScan"), s("Laser grid scan"), s("Light"), s("neon lines scanner cyber future"), s("Strength"), 0.7},
        {BokehLight, s("bokehLight"), s("Bokeh light"), s("Light"), s("lights warm blur circles party soft"), s("Strength"), 0.7},
        {NeonBeamFan, s("neonBeamFan"), s("Neon beam fan"), s("Light"), s("laser rays club party colours colors"), s("Strength"), 0.7},
        {BlueBeamSlide, s("blueBeamSlide"), s("Blue beam slide"), s("Light"), s("light stripes shine laser"), s("Strength"), 0.7},
        {RadialSparkles, s("radialSparkles"), s("Radial sparkles"), s("Light"), s("stars glitter burst magic gold"), s("Strength"), 0.7},
        {PinkParticleGlow, s("pinkParticleGlow"), s("Pink particle glow"), s("Light"), s("dust glitter sparkle swirl"), s("Strength"), 0.7},
        {HeatedFlash, s("heatedFlash"), s("Heated flash"), s("Light"), s("hot heat fire warm haze burn beat"), s("Strength"), 0.7},
        {HeartDrift, s("heartDrift"), s("Heart drift"), s("Love"), s("hearts romantic wedding valentine float"), s("Amount"), 0.7},
        {HeartPattern, s("heartPattern"), s("Heart pattern"), s("Love"), s("hearts wallpaper romantic valentine love"), s("Strength"), 0.7},
        {HeartZoom, s("heartZoom"), s("Heart zoom"), s("Love"), s("hearts tunnel romantic valentine love"), s("Strength"), 0.7},
        {LoveSpam, s("loveSpam"), s("Love spam"), s("Love"), s("hearts messages chat bubbles like"), s("Strength"), 0.8},
        {HeartShower, s("heartShower"), s("Heart shower"), s("Love"), s("hearts rain fall romantic valentine"), s("Strength"), 0.7},
        {HeartPortal, s("heartPortal"), s("Heart portal 2"), s("Love"), s("hearts neon tunnel endless zoom"), s("Strength"), 0.8},
        {HeartsScatter, s("heartsScatter"), s("Hearts scatter"), s("Love"), s("hearts burst explode romantic valentine"), s("Strength"), 0.7},
        {HeartMerge, s("heartMerge"), s("Heart merge"), s("Love"), s("hearts two couple wedding romantic valentine"), s("Strength"), 0.7},
        {RedBlooms, s("redBlooms"), s("Red blooms"), s("Love"), s("roses flowers petals wedding valentine romantic"), s("Strength"), 0.8},
        {GridCircus, s("gridCircus"), s("Grid circus 2"), s("Grids and shapes"), s("tiles nine copies flip tent show"), s("Strength"), 0.7},
        {GridGlitch, s("gridGlitch"), s("Grid glitch"), s("Grids and shapes"), s("squares blocks error digital colour color"), s("Strength"), 0.7},
        {GridBlinks, s("gridBlinks"), s("Grid blinks"), s("Grids and shapes"), s("squares tiles lights flash mosaic"), s("Strength"), 0.7},
        {GridShear, s("gridShear"), s("Grid shear"), s("Grids and shapes"), s("squares tiles slide rows columns"), s("Strength"), 0.7},
        {FourPieces, s("fourPieces"), s("4 pieces"), s("Grids and shapes"), s("four split quarters parts apart"), s("Strength"), 0.7},
        {PentagonTurn, s("pentagonTurn"), s("Pentagon turn"), s("Grids and shapes"), s("five rings rotate shape spin"), s("Strength"), 0.7},
        {DiamondUnfold, s("diamondUnfold"), s("Diamond unfold"), s("Grids and shapes"), s("tiles flip fold rhombus shape"), s("Strength"), 0.7},
        {PixelSplinter, s("pixelSplinter"), s("Pixel splinter"), s("Grids and shapes"), s("squares shatter break disintegrate dissolve"), s("Strength"), 0.7},
        {PartyConfetti, s("partyConfetti"), s("Party confetti"), s("Party and seasons"), s("birthday celebration paper new year"), s("Strength"), 0.7},
        {DiscoFlash, s("discoFlash"), s("Disco flash"), s("Party and seasons"), s("party club ball dance lights beat"), s("Strength"), 0.7},
        {CandyFall, s("candyFall"), s("Candy fall"), s("Party and seasons"), s("sweets lollipop sugar birthday rain"), s("Strength"), 0.8},
        {PumpkinFloat, s("pumpkinFloat"), s("Pumpkin float"), s("Party and seasons"), s("halloween lantern jack scary autumn"), s("Strength"), 0.8},
        {FrostySnow, s("frostySnow"), s("Frosty snow"), s("Party and seasons"), s("winter ice christmas cold flakes"), s("Strength"), 0.8},
        {SantaDoodles, s("santaDoodles"), s("Santa doodles"), s("Party and seasons"), s("christmas drawing chalk tree gift winter"), s("Strength"), 0.8},
        {PhoneTriple, s("phoneTriple"), s("Phone 3x"), s("Frames and art"), s("three phones mobile mockup screen triple"), s("Strength"), 0.7},
        {PolaroidFan, s("polaroidFan"), s("Polaroid fan"), s("Frames and art"), s("instant photos cards memories frame"), s("Strength"), 0.7},
        {PolaroidSway, s("polaroidSway"), s("Polaroid sway"), s("Frames and art"), s("instant photo hanging swing memories frame"), s("Strength"), 0.7},
        {ScribbleOver, s("scribbleOver"), s("Scribble over"), s("Frames and art"), s("draw doodle pencil sketch chalk lines"), s("Strength"), 0.8},
        {StainedGlassGlow, s("stainedGlassGlow"), s("Stained glass glow"), s("Frames and art"), s("church window mosaic colours colors"), s("Strength"), 0.8},
        {PinkPaperPop, s("pinkPaperPop"), s("Pink paper pop"), s("Frames and art"), s("torn frame collage scraps cut"), s("Strength"), 0.7},
        {RedLacquer, s("redLacquer"), s("Red lacquer"), s("Frames and art"), s("paint gloss drip liquid nail varnish"), s("Strength"), 0.7},
        {BeastMorph, s("beastMorph"), s("Beast morph"), s("Fantasy"), s("monster claws eyes horror wild warp"), s("Strength"), 0.7},
        {Mushroom, s("mushroom"), s("Mushroom"), s("Fantasy"), s("trippy psychedelic forest spores magic"), s("Strength"), 0.7},
        {PortraitMelt, s("portraitMelt"), s("Portrait melt"), s("Fantasy"), s("drip liquid wax warp face"), s("Strength"), 0.6},
        {SkullAltar, s("skullAltar"), s("Skull altar"), s("Fantasy"), s("halloween candles gothic dark horror"), s("Strength"), 0.8},
        {InkEye, s("inkEye"), s("Ink eye spread"), s("Fantasy"), s("black iris open drops paint"), s("Strength"), 0.8},
        {PlanetRings, s("planetRings"), s("Planet rings"), s("Fantasy"), s("space saturn globe stars universe sphere"), s("Strength"), 0.7},
        {GlowWings, s("glowWings"), s("Glow wings"), s("Fantasy"), s("angel feathers light fairy"), s("Strength"), 0.8},
        {RedNight, s("redNight"), s("Red night"), s("Fantasy"), s("moon dark fog horror blood"), s("Strength"), 0.8},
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
