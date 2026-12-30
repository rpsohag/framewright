#pragma once

#include "ui/Theme.h"

#include <QAbstractButton>
#include <QApplication>
#include <QDrag>
#include <QImage>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QTimer>
#include <cmath>
#include <functional>
#include <utility>

namespace fw {

/// A tile that can be clicked to apply or, if it has a MIME type, dragged to the timeline.
class PresetTile : public QAbstractButton {
public:
    PresetTile(const QString& name, QString mimeType, int value, std::function<void(QPainter&, QRectF)> draw)
        : m_mime(std::move(mimeType)), m_value(value), m_draw(std::move(draw))
    {
        setText(name);
        setAccessibleName(name);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::TabFocus);
        setAttribute(Qt::WA_Hover);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setFixedHeight(92);
        m_timer.setInterval(70);
        connect(&m_timer, &QTimer::timeout, this, [this] {
            m_frame = (m_frame + 1) % (int(m_frames.size()) + m_hold); // rests on the last frame before starting over
            update();
        });
    }
    /// Shows one of the frames, and plays them all while the mouse is over the tile, resting on the last if `hold`.
    /// They cover the tile, unless `whole`.
    void setFrames(const QList<QImage>& frames, double still = 0.4, bool hold = true, bool whole = false)
    {
        m_frames = frames;
        m_whole = whole;
        m_still = still;
        m_hold = hold ? 7 : 0;
        m_frames.removeIf([](const QImage& i) { return i.isNull(); });
        update();
    }
    [[nodiscard]] const QList<QImage>& frames() const { return m_frames; }
    /// Marks it as being in use.
    void setOn(bool on)
    {
        if (std::exchange(m_on, on) == on) return;
        setAccessibleDescription(on ? QStringLiteral("On") : QString());
        update();
    }
    [[nodiscard]] bool isOn() const { return m_on; }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        const QRectF box = QRectF(rect()).adjusted(1, 1, -1, -23);
        QPainterPath path;
        path.addRoundedRect(box, 6, 6);
        p.fillPath(path, theme::kRaised);
        p.save();
        p.setClipPath(path);
        if (m_frames.isEmpty()) {
            m_draw(p, box);
        } else {
            const auto last = m_frames.size() - 1;
            const QImage& img = m_frames[m_timer.isActive() ? std::min<qsizetype>(m_frame, last) : qsizetype(std::lround(double(last) * m_still))];
            const QSizeF s = QSizeF(img.size()).scaled(box.size(), m_whole ? Qt::KeepAspectRatio : Qt::KeepAspectRatioByExpanding);
            p.drawImage(QRectF(box.center() - QPointF(s.width() / 2, s.height() / 2), s), img);
        }
        p.restore();
        if (underMouse() || hasFocus()) {
            p.setPen(QPen(hasFocus() ? theme::kAccent : QColor(0x55, 0x5a, 0x66), 1));
            p.drawRoundedRect(box, 6, 6);
        }
        if (m_on) {
            p.setPen(QPen(theme::kAccent, 2));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(box.adjusted(0.5, 0.5, -0.5, -0.5), 6, 6);
            const QRectF dot(box.right() - 22, box.top() + 5, 17, 17);
            p.setPen(Qt::NoPen);
            p.setBrush(theme::kAccent);
            p.drawEllipse(dot);
            theme::icon("check", Qt::white).paint(&p, dot.adjusted(2, 2, -2, -2).toRect());
        }
        p.setPen(underMouse() || m_on ? theme::kText : theme::kTextDim);
        p.drawText(QRectF(2, height() - 20, width() - 4, 18), Qt::AlignLeft | Qt::AlignVCenter, p.fontMetrics().elidedText(text(), Qt::ElideRight, width() - 4));
    }
    void enterEvent(QEnterEvent* e) override
    {
        QAbstractButton::enterEvent(e);
        m_frame = 0;
        if (!m_frames.isEmpty()) m_timer.start();
    }
    void leaveEvent(QEvent* e) override
    {
        QAbstractButton::leaveEvent(e);
        m_timer.stop();
        update();
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        m_press = e->pos();
        QAbstractButton::mousePressEvent(e);
    }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        if (m_mime.isEmpty() || !(e->buttons() & Qt::LeftButton) || (e->pos() - m_press).manhattanLength() < QApplication::startDragDistance()) return;
        setDown(false);
        QDrag drag(this);
        auto* m = new QMimeData;
        m->setData(m_mime, QByteArray::number(m_value));
        drag.setMimeData(m);
        drag.setPixmap(grab(QRect(0, 0, width(), height() - 22)));
        drag.setHotSpot({12, 12});
        drag.exec(Qt::CopyAction);
    }

private:
    QString m_mime;
    int m_value;
    std::function<void(QPainter&, QRectF)> m_draw;
    QPoint m_press;
    int m_hold = 7;
    double m_still = 0.4;
    bool m_on = false;
    bool m_whole = false;
    QList<QImage> m_frames;
    QTimer m_timer;
    int m_frame = 0;
};

} // namespace fw
