#pragma once

#include <QByteArray>
#include <QImage>
#include <QString>
#include <array>
#include <vector>

namespace fw {

/// A table that turns every colour into another one (a 3D LUT), for colours from 0 to 1.
struct ColorTable {
    using Rgb = std::array<float, 3>;
    int size = 0;            ///< entries along each side
    std::vector<Rgb> colors; ///< red changes fastest, blue slowest

    [[nodiscard]] explicit operator bool() const { return size > 1; }
    [[nodiscard]] Rgb at(Rgb c) const; ///< in between the entries too
    /// For previews in the interface.
    [[nodiscard]] QImage applied(const QImage& picture) const;

    /// A built-in filter; empty if there is none with this id.
    [[nodiscard]] static ColorTable builtIn(const QString& id);
    /// The contents of a .cube file, 1D or 3D. Empty if it cannot be used, with the reason in `error`.
    [[nodiscard]] static ColorTable fromCube(const QByteArray& file, QString* error);
    /// Either of them, by the value of Clip::filter.
    [[nodiscard]] static ColorTable load(const QString& filter, QString* error);
};

} // namespace fw
