#include "render/ColorTable.h"

#include "core/Filters.h"

#include <QDir>
#include <QFile>
#include <algorithm>
#include <cmath>
#include <optional>

namespace fw {
namespace {

using Rgb = ColorTable::Rgb;
constexpr int kBuiltInSize = 33;
constexpr int kLargest = 129;

float luma(const Rgb& c) { return 0.2126f * c[0] + 0.7152f * c[1] + 0.0722f * c[2]; }

struct Look {
    Rgb gain{1, 1, 1};
    double contrast = 0;   ///< more or less difference around the middle
    double saturation = 0; ///< -1 is black and white
    Rgb shadows{};         ///< added to the dark parts
    Rgb lights{};          ///< added to the light parts
    double fade = 0;       ///< how grey black becomes
    double gamma = 1;      ///< below 1 is brighter
    std::optional<Rgb> grey = std::nullopt; ///< black and white made from this much of each colour
};

std::optional<Look> look(const QString& id)
{
    static const std::pair<const char*, Look> all[] = {
        {"clear", {.contrast = 0.22, .saturation = 0.1, .gamma = 0.94}},
        {"vivid", {.contrast = 0.25, .saturation = 0.42}},
        {"soft", {.gain = {1.02f, 1, 0.98f}, .contrast = -0.2, .saturation = -0.08, .fade = 0.04, .gamma = 0.9}},
        {"bright", {.contrast = 0.05, .saturation = 0.05, .lights = {0.02f, 0.02f, 0.03f}, .gamma = 0.75}},
        {"tealOrange", {.contrast = 0.25, .saturation = 0.12, .shadows = {-0.07f, 0.02f, 0.07f}, .lights = {0.09f, 0.02f, -0.08f}}},
        {"goldenFilm", {.gain = {1.06f, 1, 0.86f}, .contrast = 0.18, .saturation = -0.05, .shadows = {0.03f, 0.01f, -0.01f}, .fade = 0.03}},
        {"coolFilm", {.gain = {0.95f, 1.01f, 1}, .contrast = 0.18, .saturation = -0.15, .shadows = {-0.03f, 0.02f, 0.05f}, .fade = 0.03}},
        {"faded", {.gain = {1.03f, 1, 0.94f}, .contrast = -0.2, .saturation = -0.3, .shadows = {0.02f, 0.01f, 0.04f}, .fade = 0.12}},
        {"matte", {.contrast = 0.1, .saturation = -0.18, .fade = 0.1}},
        {"sunset", {.gain = {1.12f, 0.98f, 0.8f}, .contrast = 0.12, .saturation = 0.2, .shadows = {0.04f, -0.01f, 0.03f}}},
        {"honey", {.gain = {1.08f, 1.02f, 0.76f}, .saturation = 0.05, .gamma = 0.93}},
        {"rose", {.gain = {1.06f, 0.95f, 1}, .contrast = -0.05, .shadows = {0.04f, 0, 0.03f}, .lights = {0.02f, -0.01f, 0.01f}, .gamma = 0.9}},
        {"ice", {.gain = {0.88f, 0.99f, 1.1f}, .contrast = 0.1, .saturation = -0.2, .gamma = 0.92}},
        {"sea", {.gain = {0.88f, 1.03f, 1.04f}, .contrast = 0.1, .saturation = 0.15, .shadows = {-0.03f, 0.02f, 0.04f}}},
        {"moonlight", {.gain = {0.6f, 0.75f, 1}, .contrast = 0.15, .saturation = -0.4, .shadows = {0, 0, 0.04f}, .gamma = 1.25}},
        {"matrix", {.gain = {0.82f, 1.08f, 0.8f}, .contrast = 0.22, .saturation = -0.25, .shadows = {-0.03f, 0.04f, -0.02f}}},
        {"neon", {.gain = {1.04f, 0.88f, 1.12f}, .contrast = 0.25, .saturation = 0.35, .shadows = {0.05f, -0.03f, 0.13f}, .lights = {0, 0.03f, 0.03f}}},
        {"bleak", {.contrast = 0.35, .saturation = -0.6, .shadows = {0, 0.01f, 0.02f}}},
        {"mono", {.contrast = 0.08, .grey = Rgb{0.3f, 0.59f, 0.11f}}},
        {"noir", {.contrast = 0.6, .gamma = 1.12, .grey = Rgb{0.45f, 0.45f, 0.1f}}},
        {"silver", {.contrast = -0.15, .fade = 0.06, .gamma = 0.85, .grey = Rgb{0.25f, 0.6f, 0.15f}}},
        {"sepia", {.gain = {1.07f, 0.95f, 0.76f}, .shadows = {0.04f, 0.02f, 0}, .fade = 0.03, .grey = Rgb{0.35f, 0.55f, 0.1f}}},
    };
    for (const auto& [name, l] : all)
        if (id == QLatin1String(name)) return l;
    return std::nullopt;
}

Rgb changed(Rgb c, const Look& l)
{
    if (l.grey) c.fill(c[0] * (*l.grey)[0] + c[1] * (*l.grey)[1] + c[2] * (*l.grey)[2]);
    for (int i = 0; i < 3; ++i) {
        double v = std::clamp(double(c[i]) * l.gain[i], 0.0, 1.0);
        v = std::pow(v, l.gamma);
        const double curve = v * v * (3 - 2 * v); // steeper in the middle, flat at the ends
        v += l.contrast * (l.contrast >= 0 ? curve - v : 0.5 - v) * (l.contrast >= 0 ? 1.4 : 0.6);
        c[i] = float(v);
    }
    const float y = luma(c), dark = (1 - y) * (1 - y), light = y * y;
    for (int i = 0; i < 3; ++i) {
        double v = y + (c[i] - y) * (1 + (l.grey ? 0 : l.saturation));
        v += l.shadows[i] * dark + l.lights[i] * light;
        c[i] = float(std::clamp(l.fade + v * (1 - l.fade), 0.0, 1.0));
    }
    return c;
}

} // namespace

Rgb ColorTable::at(Rgb c) const
{
    int low[3];
    float part[3];
    for (int i = 0; i < 3; ++i) {
        const float v = std::clamp(c[i], 0.0f, 1.0f) * float(size - 1);
        low[i] = std::min(int(v), size - 2);
        part[i] = v - float(low[i]);
    }
    Rgb out{};
    for (int corner = 0; corner < 8; ++corner) {
        float weight = 1;
        int index[3];
        for (int i = 0; i < 3; ++i) {
            const int up = corner >> i & 1;
            index[i] = low[i] + up;
            weight *= up ? part[i] : 1 - part[i];
        }
        const Rgb& entry = colors[std::size_t(index[0] + size * (index[1] + size * index[2]))];
        for (int i = 0; i < 3; ++i) out[i] += weight * entry[i];
    }
    return out;
}

QImage ColorTable::applied(const QImage& picture) const
{
    QImage img = picture.convertToFormat(QImage::Format_RGB32);
    if (!*this) return img;
    for (int y = 0; y < img.height(); ++y) {
        auto* line = reinterpret_cast<QRgb*>(img.scanLine(y));
        for (int x = 0; x < img.width(); ++x) {
            const Rgb c = at({float(qRed(line[x])) / 255, float(qGreen(line[x])) / 255, float(qBlue(line[x])) / 255});
            const auto byte = [](float v) { return int(std::lround(std::clamp(v, 0.0f, 1.0f) * 255)); };
            line[x] = qRgb(byte(c[0]), byte(c[1]), byte(c[2]));
        }
    }
    return img;
}

ColorTable ColorTable::builtIn(const QString& id)
{
    const auto l = look(id);
    if (!l) return {};
    ColorTable t{kBuiltInSize, {}};
    t.colors.reserve(std::size_t(t.size * t.size * t.size));
    const auto part = [&](int i) { return float(i) / float(t.size - 1); };
    for (int b = 0; b < t.size; ++b)
        for (int g = 0; g < t.size; ++g)
            for (int r = 0; r < t.size; ++r) t.colors.push_back(changed({part(r), part(g), part(b)}, *l));
    return t;
}

ColorTable ColorTable::fromCube(const QByteArray& file, QString* error)
{
    const auto fail = [&](const QString& why) {
        if (error) *error = why;
        return ColorTable();
    };
    int size = 0, line = 0;
    bool flat = false; // one curve for each colour instead of a cube
    Rgb low{0, 0, 0}, high{1, 1, 1};
    std::vector<Rgb> rows;
    for (qsizetype from = 0; from < file.size();) {
        qsizetype to = file.indexOf('\n', from);
        if (to < 0) to = file.size();
        const QByteArray text = file.sliced(from, to - from).simplified();
        from = to + 1;
        ++line;
        if (text.isEmpty() || text.startsWith('#') || text.startsWith("TITLE")) continue;
        const auto words = text.split(' ');
        const auto three = [&](qsizetype first) -> std::optional<Rgb> {
            if (words.size() < first + 3) return std::nullopt;
            Rgb v;
            for (int i = 0; i < 3; ++i) {
                bool ok = false;
                v[i] = words[first + i].toFloat(&ok);
                if (!ok || !std::isfinite(v[i])) return std::nullopt;
            }
            return v;
        };
        if (words[0] == "LUT_3D_SIZE" || words[0] == "LUT_1D_SIZE") {
            if (size) return fail(QStringLiteral("It holds two tables, which is not supported."));
            flat = words[0] == "LUT_1D_SIZE";
            size = words.value(1).toInt();
            if (size < 2 || size > (flat ? 65536 : kLargest)) return fail(QStringLiteral("Its size is not supported."));
            rows.reserve(std::size_t(flat ? size : size * size * size));
        } else if (words[0] == "DOMAIN_MIN" || words[0] == "DOMAIN_MAX") {
            const auto v = three(1);
            if (!v) return fail(QStringLiteral("Line %1 cannot be read.").arg(line));
            (words[0] == "DOMAIN_MIN" ? low : high) = *v;
        } else if (const auto v = three(0)) {
            if (!size) return fail(QStringLiteral("It does not say how large its table is."));
            if (rows.size() == std::size_t(flat ? size : size * size * size)) return fail(QStringLiteral("It has more colours than it should."));
            rows.push_back(*v);
        } else if (!(text[0] >= 'A' && text[0] <= 'Z')) { // other keywords do not matter
            return fail(QStringLiteral("Line %1 cannot be read.").arg(line));
        }
    }
    if (!size) return fail(QStringLiteral("This is not a .cube file."));
    if (rows.size() != std::size_t(flat ? size : size * size * size)) return fail(QStringLiteral("It is not complete."));
    for (int i = 0; i < 3; ++i)
        if (!(high[i] > low[i])) return fail(QStringLiteral("Its range of colours is not valid."));

    ColorTable cube{size, {}};
    if (!flat) {
        cube.colors = std::move(rows);
        if (low == Rgb{0, 0, 0} && high == Rgb{1, 1, 1}) return cube;
    }
    // Everything else becomes a cube for colours from 0 to 1.
    ColorTable out{flat ? 65 : size, {}};
    out.colors.reserve(std::size_t(out.size * out.size * out.size));
    const auto position = [&](int i, int channel) { return std::clamp((float(i) / float(out.size - 1) - low[channel]) / (high[channel] - low[channel]), 0.0f, 1.0f); };
    const auto curve = [&](float v, int channel) {
        const float at = v * float(size - 1);
        const int first = std::min(int(at), size - 2);
        return std::lerp(rows[std::size_t(first)][channel], rows[std::size_t(first + 1)][channel], at - float(first));
    };
    for (int b = 0; b < out.size; ++b)
        for (int g = 0; g < out.size; ++g)
            for (int r = 0; r < out.size; ++r) {
                const Rgb c{position(r, 0), position(g, 1), position(b, 2)};
                out.colors.push_back(flat ? Rgb{curve(c[0], 0), curve(c[1], 1), curve(c[2], 2)} : cube.at(c));
            }
    return out;
}

ColorTable ColorTable::load(const QString& filter, QString* error)
{
    if (!isFilterFile(filter)) {
        auto t = builtIn(filter);
        if (!t && error) *error = QStringLiteral("There is no filter called %1.").arg(filter);
        return t;
    }
    QFile f(filter);
    constexpr qint64 kLimit = 200 << 20;
    if (!f.open(QIODevice::ReadOnly) || f.size() > kLimit) {
        if (error) *error = f.isOpen() ? QStringLiteral("It is too large.") : f.errorString();
        return {};
    }
    return fromCube(f.readAll(), error);
}

} // namespace fw
