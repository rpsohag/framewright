#pragma once

#include "core/Model.h"

#include <QImage>
#include <QPolygonF>
#include <QRectF>
#include <QSizeF>
#include <QTransform>

namespace fw {

/// Geometry shared by the compositor and the on-canvas selection handles, so what you grab is what you see.

/// Size of the clip's whole picture at scale 1 on a canvas of the given size.
[[nodiscard]] QSizeF contentSize(const Project& p, const Clip& c, QSizeF canvas);
/// The part of it that is left after cropping, in picture coordinates.
[[nodiscard]] QRectF contentRect(const Project& p, const Clip& c, QSizeF canvas);
/// Its corners on the canvas, clockwise from the top left.
[[nodiscard]] QPolygonF clipQuad(const Project& p, const Clip& c, QSizeF canvas);
/// Resizes and moves the clip so that what is left of its picture fits inside the canvas, or covers all of it.
void fitToCanvas(const Project& p, Clip& c, bool cover);
/// Maps picture coordinates (centred on 0,0, at scale 1) to canvas pixels.
[[nodiscard]] QTransform clipTransform(const Clip& c, QSizeF canvas);

namespace text {
/// What a moving text looks like at some time. There are only so many, so that their pictures can be kept.
struct Moment {
    static constexpr int kSteps = 10;
    int word = -1;     ///< whose turn it is, or how many letters have been typed; -1: nothing moves, all of it is shown
    int step = kSteps; ///< how far that word, or the whole text, has come
    bool operator==(const Moment&) const = default;
};
[[nodiscard]] Moment momentAt(const TextStyle& style, TimeUs t, TimeUs duration);

/// Includes the room for outline and glow, and is the same at every moment.
[[nodiscard]] QSizeF measure(const TextStyle& style, QSizeF canvas);
/// Rasterizes the text at `scale` times its natural size, premultiplied.
[[nodiscard]] QImage render(const TextStyle& style, QSizeF canvas, double scale, Moment moment = {});
} // namespace text

} // namespace fw
