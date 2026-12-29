#pragma once

#include "core/Model.h"

#include <QHash>
#include <QImage>

namespace fw {

/// Short looks at every transition between two drawn scenes, made with the same shader as the real thing.
struct TransitionPreviews {
    static constexpr int kFrames = 12;
    QHash<TransitionType, QList<QImage>> frames; ///< empty if the graphics device could not be used

    /// Slow (creates its own graphics device); call from a worker thread.
    [[nodiscard]] static TransitionPreviews render(QSize size);
};

} // namespace fw
