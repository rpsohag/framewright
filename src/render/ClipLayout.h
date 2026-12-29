#pragma once

#include "core/Model.h"

#include <QImage>
#include <QSizeF>
#include <QTransform>

namespace fw {

/// Geometry shared by the compositor and the on-canvas selection handles, so what you grab is what you see.

/// Size of the clip's picture at scale 1 on a canvas of the given size.
[[nodiscard]] QSizeF contentSize(const Project& p, const Clip& c, QSizeF canvas);
/// Maps picture coordinates (centred on 0,0, at scale 1) to canvas pixels.
[[nodiscard]] QTransform clipTransform(const Clip& c, QSizeF canvas);

namespace text {
[[nodiscard]] QSizeF measure(const TextStyle& style, QSizeF canvas);
/// Rasterizes the text at `scale` times its natural size, premultiplied.
[[nodiscard]] QImage render(const TextStyle& style, QSizeF canvas, double scale);
} // namespace text

} // namespace fw
