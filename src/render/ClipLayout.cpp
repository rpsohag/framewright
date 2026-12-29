#include "render/ClipLayout.h"

#include <QFont>
#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>
#include <algorithm>
#include <cmath>

namespace fw {

QTransform clipTransform(const Clip& c, QSizeF canvas)
{
    QTransform t;
    t.translate(canvas.width() * (0.5 + c.posX), canvas.height() * (0.5 + c.posY));
    t.rotate(c.rotation);
    t.scale(c.scale, c.scale);
    return t;
}

QSizeF contentSize(const Project& p, const Clip& c, QSizeF canvas)
{
    if (c.type == ClipType::Text) return text::measure(c.text, canvas);
    const auto* a = p.asset(c.assetId);
    if (!a || a->width <= 0 || a->height <= 0) return canvas;
    return QSizeF(a->width, a->height).scaled(canvas, Qt::KeepAspectRatio);
}

namespace text {
namespace {

struct Layout {
    QFont font;
    double wrap = 0;
    int flags = 0;
    double pad = 0;
    QSizeF text;
    QSizeF total;
};

Layout layout(const TextStyle& s, QSizeF canvas, double scale)
{
    Layout l;
    const double unit = std::min(canvas.width(), canvas.height()) / 1080.0 * scale;
    l.font = QFont(s.family);
    l.font.setPixelSize(std::clamp(int(std::lround(s.size * unit)), 1, 4000));
    l.font.setBold(s.bold);
    l.font.setItalic(s.italic);
    l.font.setHintingPreference(QFont::PreferNoHinting);
    l.font.setStyleStrategy(QFont::StyleStrategy(QFont::PreferAntialias | QFont::NoSubpixelAntialias));
    l.wrap = canvas.width() * 0.92 * scale;
    l.flags = Qt::TextWordWrap | Qt::AlignTop | (s.align == 0 ? Qt::AlignLeft : s.align == 2 ? Qt::AlignRight : Qt::AlignHCenter);
    l.pad = s.size * unit * 0.3;
    const QRectF r = QFontMetricsF(l.font).boundingRect(QRectF(0, 0, l.wrap, 1e6), l.flags, s.text.isEmpty() ? QStringLiteral(" ") : s.text);
    l.text = QSizeF(std::ceil(r.width()) + 2, std::ceil(r.height()));
    l.total = l.text + QSizeF(2 * l.pad, 2 * l.pad);
    return l;
}

} // namespace

QSizeF measure(const TextStyle& style, QSizeF canvas) { return layout(style, canvas, 1).total; }

QImage render(const TextStyle& s, QSizeF canvas, double scale)
{
    // Keep pathological sizes within texture limits; the result is stretched to its layout size anyway.
    for (;;) {
        const QSizeF size = layout(s, canvas, scale).total;
        const double longest = std::max(size.width(), size.height());
        if (longest <= 8192 || scale < 0.01) break;
        scale *= 8000.0 / longest;
    }
    const auto l = layout(s, canvas, scale);
    QImage img(l.total.toSize().expandedTo({1, 1}), QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    QPainter p(&img);
    p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
    if (s.background) {
        p.setPen(Qt::NoPen);
        p.setBrush(s.backgroundColor);
        p.drawRoundedRect(QRectF(QPointF(0, 0), l.total), l.pad * 0.5, l.pad * 0.5);
    }
    p.setFont(l.font);
    const QRectF box(QPointF(l.pad, l.pad), l.text);
    if (s.shadow) {
        const double d = l.pad * 0.12;
        for (const auto& [off, alpha] : {std::pair{QPointF(d, d * 1.6), 90}, {QPointF(0, d * 1.6), 45}, {QPointF(2 * d, d * 1.6), 45}, {QPointF(d, d * 2.6), 45}}) {
            p.setPen(QColor(0, 0, 0, alpha * s.color.alpha() / 255));
            p.drawText(box.translated(off), l.flags, s.text);
        }
    }
    p.setPen(s.color);
    p.drawText(box, l.flags, s.text);
    return img;
}

} // namespace text
} // namespace fw
