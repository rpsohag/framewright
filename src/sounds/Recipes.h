#pragma once

#include "sounds/Synth.h"

/// The pieces and effects of the built-in library. Each returns a finished buffer of exactly the length SoundLibrary lists.
namespace fw::recipes {

using synth::Bus;

[[nodiscard]] Bus sunnyDay(double seconds);
[[nodiscard]] Bus lateNight(double seconds);
[[nodiscard]] Bus bigHorizon(double seconds);
[[nodiscard]] Bus movingForward(double seconds);
[[nodiscard]] Bus neonDrive(double seconds);
[[nodiscard]] Bus stillWater(double seconds);
[[nodiscard]] Bus streetSteps(double seconds);
[[nodiscard]] Bus closingIn(double seconds);

[[nodiscard]] Bus whoosh(double seconds);
[[nodiscard]] Bus quickSwish(double seconds);
[[nodiscard]] Bus deepPass(double seconds);
[[nodiscard]] Bus riser(double seconds);
[[nodiscard]] Bus reverseSwell(double seconds);
[[nodiscard]] Bus impact(double seconds);
[[nodiscard]] Bus subDrop(double seconds);
[[nodiscard]] Bus glitch(double seconds);

[[nodiscard]] Bus click(double seconds);
[[nodiscard]] Bus pop(double seconds);
[[nodiscard]] Bus ding(double seconds);
[[nodiscard]] Bus notification(double seconds);
[[nodiscard]] Bus success(double seconds);
[[nodiscard]] Bus wrong(double seconds);
[[nodiscard]] Bus coin(double seconds);
[[nodiscard]] Bus typing(double seconds);
[[nodiscard]] Bus shutter(double seconds);

[[nodiscard]] Bus applause(double seconds);
[[nodiscard]] Bus drumRoll(double seconds);
[[nodiscard]] Bus heartbeat(double seconds);
[[nodiscard]] Bus clockTicking(double seconds);
[[nodiscard]] Bus rain(double seconds);
[[nodiscard]] Bus wind(double seconds);
[[nodiscard]] Bus thunder(double seconds);
[[nodiscard]] Bus waterDrop(double seconds);

} // namespace fw::recipes
