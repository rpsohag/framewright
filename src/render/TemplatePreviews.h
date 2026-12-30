#pragma once

#include "timeline/Templates.h"

#include <QImage>
#include <functional>

namespace fw {

/// A quick look through a whole template, built and drawn like the real thing, with a few drawn pictures in it.
struct TemplatePreviews {
    static constexpr int kFrames = 48;
    QString id;
    QList<QImage> frames; ///< in the shape that the template is made for

    /// The pictures that are put in.
    [[nodiscard]] static QList<QImage> scenes(QSize size);
    /// Makes them for every template, in the order of videoTemplates(), and hands over each as soon as it is done, until
    /// `ready` returns false. `side` is the longer one; `sticker` draws one of the sticker library.
    /// None come if the graphics device cannot be used.
    /// Slow (creates its own graphics device); call from a worker thread.
    static void render(int side, const std::function<QImage(const QString& id)>& sticker, const std::function<bool(TemplatePreviews)>& ready);
};

} // namespace fw
