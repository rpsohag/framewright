#include "render/CaptionPreviews.h"

#include "render/ClipLayout.h"

#include <QPainter>

namespace fw {

CaptionPreviews CaptionPreviews::render(QSize size)
{
    QImage back(size, QImage::Format_RGB32);
    {
        QPainter p(&back);
        QLinearGradient g(0, 0, size.width(), size.height());
        g.setColorAt(0, QColor(0x4b, 0x5f, 0x7d));
        g.setColorAt(1, QColor(0x2a, 0x2f, 0x45));
        p.fillRect(back.rect(), g);
    }
    CaptionPreviews out;
    const QSizeF canvas(size);
    for (const auto& style : captionStyles()) {
        TextStyle look = style.look;
        look.size = look.motion == TextMotion::OneWord ? 260 : 210; // large enough to read on a small tile
        const QSizeF natural = text::measure(look, canvas);
        const double fit = std::min({1.0, canvas.width() * 0.98 / natural.width(), canvas.height() * 0.98 / natural.height()});
        QList<QImage> frames;
        text::Moment last{-2};
        for (int i = 0; i < kFrames; ++i) {
            const auto moment = text::momentAt(look, i, kFrames);
            if (moment == last) {
                frames.append(frames.last());
                continue;
            }
            last = moment;
            QImage frame = back;
            QPainter p(&frame);
            p.setRenderHint(QPainter::SmoothPixmapTransform);
            const QSizeF shown = natural * fit;
            p.drawImage(QRectF(QPointF((canvas.width() - shown.width()) / 2, (canvas.height() - shown.height()) / 2), shown), text::render(look, canvas, fit, moment));
            p.end();
            frames.append(frame);
        }
        out.frames.insert(style.id, frames);
    }
    return out;
}

} // namespace fw
