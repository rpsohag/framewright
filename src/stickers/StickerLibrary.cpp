#include "stickers/StickerLibrary.h"

#include "core/Log.h"
#include "core/Types.h"
#include "stickers/Artwork.h"

#include <QBuffer>
#include <QDir>
#include <QFileInfo>
#include <QPainter>
#include <QSaveFile>
#include <QSvgRenderer>
#include <algorithm>
#include <cmath>
#include <vector>

namespace fw {
namespace {

const QString kFolder = QStringLiteral("stickers");
constexpr int kFileSize = 1024;

const QList<artwork::Drawing>& drawings()
{
    static const QList<artwork::Drawing> list = artwork::drawings();
    return list;
}

/// One pass of the exact squared distance transform (Felzenszwalb and Huttenlocher).
void distancePass(const float* f, float* d, int n, std::vector<int>& v, std::vector<float>& z)
{
    int k = 0;
    v[0] = 0;
    z[0] = -1e20f;
    z[1] = 1e20f;
    for (int q = 1; q < n; ++q) {
        float s = 0;
        for (;;) {
            const int p = v[std::size_t(k)];
            s = ((f[q] + float(q) * float(q)) - (f[p] + float(p) * float(p))) / float(2 * (q - p));
            if (s > z[std::size_t(k)] || k == 0) break;
            --k;
        }
        if (s <= z[std::size_t(k)]) s = z[std::size_t(k)];
        ++k;
        v[std::size_t(k)] = q;
        z[std::size_t(k)] = s;
        z[std::size_t(k) + 1] = 1e20f;
    }
    k = 0;
    for (int q = 0; q < n; ++q) {
        while (z[std::size_t(k) + 1] < float(q)) ++k;
        const int p = v[std::size_t(k)];
        d[q] = float(q - p) * float(q - p) + f[p];
    }
}

/// How far each pixel is from the drawing, in pixels.
std::vector<float> distanceTo(const QImage& art)
{
    const int w = art.width(), h = art.height();
    constexpr float kFar = 1e9f;
    std::vector<float> field(std::size_t(w) * std::size_t(h));
    for (int y = 0; y < h; ++y) {
        const auto* row = reinterpret_cast<const QRgb*>(art.constScanLine(y));
        for (int x = 0; x < w; ++x) field[std::size_t(y) * std::size_t(w) + std::size_t(x)] = qAlpha(row[x]) >= 128 ? 0 : kFar;
    }
    const auto n = std::size_t(std::max(w, h));
    std::vector<float> in(n), out(n), z(n + 1);
    std::vector<int> v(n);
    for (int x = 0; x < w; ++x) {
        for (int y = 0; y < h; ++y) in[std::size_t(y)] = field[std::size_t(y) * std::size_t(w) + std::size_t(x)];
        distancePass(in.data(), out.data(), h, v, z);
        for (int y = 0; y < h; ++y) field[std::size_t(y) * std::size_t(w) + std::size_t(x)] = out[std::size_t(y)];
    }
    for (int y = 0; y < h; ++y) {
        float* row = field.data() + std::size_t(y) * std::size_t(w);
        distancePass(row, out.data(), w, v, z);
        for (int x = 0; x < w; ++x) row[x] = std::sqrt(out[std::size_t(x)]);
    }
    return field;
}

} // namespace

const QList<StickerLibrary::Sticker>& StickerLibrary::stickers()
{
    static const QList<Sticker> list = [] {
        QList<Sticker> out;
        for (const auto& d : drawings()) out.append({QString::fromLatin1(d.id), QString::fromLatin1(d.name), QString::fromLatin1(d.category), QString::fromLatin1(d.keywords)});
        return out;
    }();
    return list;
}

const QStringList& StickerLibrary::categories()
{
    static const QStringList list = [] {
        QStringList out;
        for (const auto& s : stickers())
            if (!out.contains(s.category)) out.append(s.category);
        return out;
    }();
    return list;
}

const StickerLibrary::Sticker* StickerLibrary::find(const QString& id)
{
    for (const auto& s : stickers())
        if (s.id == id) return &s;
    return nullptr;
}

bool StickerLibrary::matches(const Sticker& s, const QString& query)
{
    const QString all = QStringLiteral(" %1 %2 %3").arg(s.name, s.category, s.keywords);
    const auto words = query.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    return std::all_of(words.cbegin(), words.cend(), [&](const QString& w) { return all.contains(QLatin1Char(' ') + w, Qt::CaseInsensitive); });
}

QString StickerLibrary::filePath(const Sticker& s) { return QDir::cleanPath(dataDirectory() + '/' + kFolder + '/' + s.name + QStringLiteral(".png")); }

const StickerLibrary::Sticker* StickerLibrary::fromPath(const QString& path)
{
    const QFileInfo info(path);
    if (info.dir().dirName() != kFolder || info.path().section('/', -2, -2).compare(QFileInfo(dataDirectory()).fileName(), Qt::CaseInsensitive) != 0) return nullptr;
    for (const auto& s : stickers())
        if (info.fileName().compare(s.name + QStringLiteral(".png"), Qt::CaseInsensitive) == 0) return &s;
    return nullptr;
}

QImage StickerLibrary::render(const Sticker& s, int longestSide)
{
    const auto it = std::find_if(drawings().cbegin(), drawings().cend(), [&](const auto& d) { return s.id == QLatin1String(d.id); });
    if (it == drawings().cend() || longestSide < 8) return {};
    // In units of the drawing. The margin also catches parts that reach past its edges.
    constexpr double kEdge = 7, kMargin = 26, kSoft = 5, kDrop = 4;
    const QRectF area(-kMargin, -kMargin, it->size.width() + 2 * kMargin, it->size.height() + 2 * kMargin);
    const double k = longestSide / double(std::max(it->size.width(), it->size.height()) + 2 * kEdge);
    QImage art((area.size() * k).toSize(), QImage::Format_ARGB32_Premultiplied);
    art.fill(Qt::transparent);
    {
        const QByteArray box = QByteArray::number(area.x()) + ' ' + QByteArray::number(area.y()) + ' ' + QByteArray::number(area.width()) + ' ' + QByteArray::number(area.height());
        QSvgRenderer svg("<svg xmlns='http://www.w3.org/2000/svg' viewBox='" + box + "'>" + artwork::definitions() + it->svg + "</svg>");
        if (!svg.isValid()) return {};
        QPainter p(&art);
        p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
        svg.render(&p, QRectF(art.rect()));
    }

    const int w = art.width(), h = art.height();
    const auto distance = distanceTo(art);
    const double edge = kEdge * k, soft = kSoft * k;
    const int drop = int(std::lround(kDrop * k));
    QImage out(art.size(), QImage::Format_ARGB32_Premultiplied);
    int left = w, right = -1, top = h, bottom = -1;
    for (int y = 0; y < h; ++y) {
        const auto* from = reinterpret_cast<const QRgb*>(art.constScanLine(y));
        auto* to = reinterpret_cast<QRgb*>(out.scanLine(y));
        for (int x = 0; x < w; ++x) {
            const double white = std::clamp(edge + 0.5 - double(distance[std::size_t(y) * std::size_t(w) + std::size_t(x)]), 0.0, 1.0);
            const double below = y >= drop ? double(distance[std::size_t(y - drop) * std::size_t(w) + std::size_t(x)]) : 1e9;
            const double fade = std::clamp((edge + soft - below) / (2 * soft), 0.0, 1.0);
            const double shadow = 0.3 * fade * fade * (3 - 2 * fade) * (1 - white);
            const double rest = (255 - qAlpha(from[x])) / 255.0; // what the drawing leaves visible of the edge
            const auto mix = [&](int c) { return std::min(255, int(std::lround(c + rest * white * 255))); };
            const int alpha = std::min(255, int(std::lround(qAlpha(from[x]) + rest * (white + shadow) * 255)));
            to[x] = qRgba(std::min(alpha, mix(qRed(from[x]))), std::min(alpha, mix(qGreen(from[x]))), std::min(alpha, mix(qBlue(from[x]))), alpha);
            if (alpha > 2) {
                left = std::min(left, x);
                right = std::max(right, x);
                top = std::min(top, y);
                bottom = std::max(bottom, y);
            }
        }
    }
    constexpr int kClear = 2; // transparent all around, so that the edge stays soft when the picture is scaled or turned
    return right < 0 ? QImage() : out.copy(QRect(QPoint(left, top), QPoint(right, bottom)).adjusted(-kClear, -kClear, kClear, kClear));
}

QString StickerLibrary::create(const Sticker& s)
{
    const QString path = filePath(s);
    if (QFileInfo::exists(path)) return {};
    const QImage img = render(s, kFileSize);
    if (img.isNull()) return QStringLiteral("%1 could not be drawn.").arg(s.name);
    QByteArray png;
    QBuffer buffer(&png);
    buffer.open(QIODevice::WriteOnly);
    if (!img.save(&buffer, "PNG")) return QStringLiteral("%1 could not be drawn.").arg(s.name);
    QDir().mkpath(QFileInfo(path).path());
    QSaveFile f(path); // appears complete or not at all
    if (!f.open(QIODevice::WriteOnly) || f.write(png) != png.size() || !f.commit()) {
        qCWarning(lcMedia) << "Could not write sticker:" << path << f.errorString();
        return QStringLiteral("%1 could not be saved in %2 (%3).").arg(s.name, QDir::toNativeSeparators(QFileInfo(path).path()), f.errorString());
    }
    return {};
}

} // namespace fw
