#pragma once

#include "core/Effects.h"

#include <QImage>
#include <functional>

namespace fw {

/// A short look at an effect on a drawn picture, made with the same shaders as the real thing.
struct EffectPreviews {
    static constexpr int kFrames = 36;
    static constexpr double kFrameSeconds = 0.07; ///< together one round of the effects that repeat
    EffectType type = EffectType::None;
    QList<QImage> frames;

    /// The picture that the effects are shown on.
    [[nodiscard]] static QImage scene(QSize size);
    /// Makes them for every effect, in the order of effectInfos(), and hands over each as soon as it is done, until `ready`
    /// returns false. None come if the graphics device cannot be used.
    /// Slow (creates its own graphics device and compiles the effects); call from a worker thread.
    static void render(QSize size, const std::function<bool(EffectPreviews)>& ready);
};

} // namespace fw
