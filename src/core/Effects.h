#pragma once

#include "core/Types.h"

#include <QList>
#include <QString>

namespace fw {

/// Picture effects. The numbers are shared with render/EffectShaders.h and MoreEffectShaders.h.
enum class EffectType {
    None, GrainyCrackle, OldTv, RgbShear, CameraWiggle, RocketAscent, NextPage, HeartDrift, BokehFlash, AgedFilmGrain,
    PrismRingExpand, CubePop, PhoneTriple, DigitalScreen, HeartPattern, HeartZoom, BeastMorph, CircleShock, LensFlash,
    PolaroidFan, Mushroom, PortraitMelt, ParallaxShake, StaticCopy, GoldDustFade, LaserGridScan, RgbShiftWrap,
    ScribbleOver, LensOrbs, SnowBokehGlow, RoadtripGrunge, StainedGlassGlow, PolaroidSway, PinkGlowBurst, SkullAltar,
    GridCircus, InkEye, NeonBeamFan, BokehLight, CandyFall, SecurityScan, GridGlitch, FourPieces, BlueSliceWhip,
    PinkPaperPop, SilkGlide, PumpkinFloat, OffsetGhosting, HeatedFlash, GridBlinks, PinkParticleGlow, PartyConfetti,
    RedBlooms, RadialSparkles, BlueBeamSlide, PixelSplinter, SlowWobble, LoveSpam, PentagonTurn, DiamondUnfold,
    FrostySnow, SantaDoodles, RedNight, HeartShower, CubeRevolve, DiscoFlash, HeartPortal, HeartsScatter, HeartMerge,
    PlanetRings, GridShear, GlowWings, FlameShockwave, RedLacquer
};
inline constexpr int kEffectCount = 74; ///< with None

/// A block on the track's effects row: it changes the pictures of the track while it lasts, also across cuts. It is stored
/// with the clip that it covers most of, so that it travels with it, at `offset` from that clip's start.
struct Effect {
    QString id;
    EffectType type = EffectType::None;
    double amount = 1; ///< 0..1
    TimeUs offset = 0;
    TimeUs duration = 0;
    bool operator==(const Effect&) const = default;
};

struct EffectInfo {
    EffectType type;
    QString id; ///< in project files
    QString name;
    QString category;
    QString keywords;   ///< other words to find it by
    QString amountName; ///< what the slider is called
    double amount;      ///< to start with
};

/// Every effect except None, category by category.
[[nodiscard]] const QList<EffectInfo>& effectInfos();
[[nodiscard]] const EffectInfo* effectInfo(EffectType type); ///< null for None

} // namespace fw
