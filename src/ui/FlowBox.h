#pragma once

#include <QLabel>
#include <QList>
#include <QResizeEvent>
#include <QWidget>
#include <algorithm>

namespace fw {

/// Lays its children out in lines from left to right and takes the height that needs. Labels get a line of their own.
class FlowBox : public QWidget {
public:
    /// With a cell width, the other children become at least that wide, all equal, and fill the line; with no height, they
    /// are squares. Without a cell they keep their own size.
    FlowBox(QSize cell, int gap) : m_cell(std::max(0, cell.width()), std::max(0, cell.height())), m_gap(gap) {}
    void add(QWidget* w)
    {
        w->setParent(this);
        m_items.append(w);
    }
    void arrange()
    {
        const int wide = m_cell.width();
        const int columns = wide ? std::max(1, (width() + m_gap) / (wide + m_gap)) : 0;
        const int side = wide ? (width() - (columns - 1) * m_gap) / columns : 0;
        int x = 0, y = 0, line = 0;
        const auto wrap = [&] {
            if (x > 0) y += line + m_gap;
            x = line = 0;
        };
        for (auto* w : m_items) {
            if (w->isHidden()) continue;
            const bool heading = qobject_cast<QLabel*>(w);
            const QSize s = heading ? QSize(width(), w->sizeHint().height()) : wide ? QSize(side, m_cell.height() ? m_cell.height() : side) : w->sizeHint();
            if (heading || x + s.width() > width()) wrap();
            w->setGeometry(QRect(QPoint(x, y), s));
            x += s.width() + m_gap;
            line = std::max(line, s.height());
            if (heading) wrap();
        }
        wrap();
        setFixedHeight(std::max(0, y - m_gap));
    }

protected:
    void resizeEvent(QResizeEvent* e) override
    {
        QWidget::resizeEvent(e);
        if (e->oldSize().width() != width()) arrange();
    }

private:
    QSize m_cell;
    int m_gap;
    QList<QWidget*> m_items;
};

} // namespace fw
