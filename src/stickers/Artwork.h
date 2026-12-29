#pragma once

#include <QByteArray>
#include <QList>
#include <QSize>

namespace fw::artwork {

/// One drawing: the inside of an SVG document of the given size, without the white edge, which is added when rendering.
struct Drawing {
    const char* id;
    const char* name; ///< also the file name
    const char* category;
    const char* keywords; ///< other words to find it by
    QSize size;
    QByteArray svg;
};

/// All of them, category by category. Drawn for this program.
[[nodiscard]] QList<Drawing> drawings();
/// Gradients the drawings refer to by name.
[[nodiscard]] QByteArray definitions();

} // namespace fw::artwork
