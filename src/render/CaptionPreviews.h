#pragma once

#include "core/Captions.h"

#include <QHash>
#include <QImage>

namespace fw {

/// Every caption style on a small picture, through the time it is shown.
struct CaptionPreviews {
    static constexpr int kFrames = 36;
    QHash<QString, QList<QImage>> frames; ///< by CaptionStyle::id

    /// Takes a moment; call from a worker thread.
    [[nodiscard]] static CaptionPreviews render(QSize size);
};

} // namespace fw
