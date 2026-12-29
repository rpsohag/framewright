#pragma once

#include "core/Effects.h"

#include <QHash>
#include <QImage>

namespace fw {

/// Short looks at every effect on a drawn picture, made with the same shaders as the real thing.
struct EffectPreviews {
    static constexpr int kFrames = 36;
    static constexpr double kFrameSeconds = 0.07; ///< together one round of the effects that repeat
    /// Empty if the graphics device could not be used.
    QHash<EffectType, QList<QImage>> frames;

    /// The picture that the effects are shown on.
    [[nodiscard]] static QImage scene(QSize size);
    /// Slow (creates its own graphics device and compiles the effects); call from a worker thread.
    [[nodiscard]] static EffectPreviews render(QSize size);
};

} // namespace fw
