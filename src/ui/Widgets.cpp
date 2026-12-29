#include "ui/Widgets.h"

#include "ui/Theme.h"

#include <QAction>
#include <QColorDialog>
#include <QEvent>
#include <QHBoxLayout>
#include <QPainter>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <cmath>

namespace fw {

QToolButton* iconButton(const char* icon, const QString& tooltip, QWidget* parent)
{
    auto* b = new QToolButton(parent);
    b->setIcon(theme::icon(icon));
    b->setIconSize({18, 18});
    b->setToolTip(tooltip);
    b->setAccessibleName(tooltip);
    b->setFocusPolicy(Qt::TabFocus);
    return b;
}

QToolButton* actionButton(QAction* action, QWidget* parent)
{
    auto* b = new QToolButton(parent);
    b->setDefaultAction(action);
    b->setIconSize({18, 18});
    b->setToolButtonStyle(Qt::ToolButtonIconOnly);
    b->setFocusPolicy(Qt::TabFocus);
    return b;
}

SliderRow::SliderRow(const QString& label, const Range& range, QWidget* parent) : QWidget(parent), m_range(range)
{
    auto* l = new QHBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(8);
    m_label = new QLabel(label);
    m_label->setObjectName("dim");
    m_label->setFixedWidth(68);
    m_label->setToolTip("Double-click to reset");
    m_label->installEventFilter(this);
    m_slider = new QSlider(Qt::Horizontal);
    m_slider->setRange(0, int(std::lround((range.max - range.min) / range.step)));
    m_slider->setPageStep(std::max(1, m_slider->maximum() / 10));
    m_slider->installEventFilter(this);
    m_slider->setAccessibleName(label);
    m_spin = new QDoubleSpinBox;
    m_spin->setRange(range.min, range.max);
    m_spin->setSingleStep(range.step);
    m_spin->setDecimals(range.decimals);
    m_spin->setSuffix(range.suffix);
    m_spin->setFixedWidth(66);
    m_spin->setAlignment(Qt::AlignRight);
    m_spin->setKeyboardTracking(false);
    m_spin->installEventFilter(this);
    m_spin->setAccessibleName(label);
    l->addWidget(m_label);
    l->addWidget(m_slider, 1);
    l->addWidget(m_spin);
    setValue(range.fallback);
    connect(m_slider, &QSlider::valueChanged, this, [this](int v) { edited(m_range.min + v * m_range.step); });
    connect(m_slider, &QSlider::sliderReleased, this, &SliderRow::editingFinished);
    connect(m_spin, &QDoubleSpinBox::valueChanged, this, &SliderRow::edited);
    connect(m_spin, &QDoubleSpinBox::editingFinished, this, &SliderRow::editingFinished);
}

void SliderRow::setValue(double v)
{
    const QSignalBlocker a(m_slider), b(m_spin);
    m_slider->setValue(int(std::lround((v - m_range.min) / m_range.step)));
    if (std::abs(m_spin->value() - v) > std::pow(10.0, -m_range.decimals) / 2) m_spin->setValue(v);
}

void SliderRow::setMeaning(const QString& label, double fallback)
{
    m_label->setText(label);
    m_slider->setAccessibleName(label);
    m_spin->setAccessibleName(label);
    m_range.fallback = fallback;
}

void SliderRow::edited(double v)
{
    setValue(v);
    emit valueEdited(v);
}

bool SliderRow::eventFilter(QObject* o, QEvent* e)
{
    if (e->type() == QEvent::Wheel && o != m_label && !static_cast<QWidget*>(o)->hasFocus()) {
        e->ignore();
        return true;
    }
    if (o == m_label && e->type() == QEvent::MouseButtonDblClick && isEnabled()) {
        edited(m_range.fallback);
        emit editingFinished();
        return true;
    }
    return QWidget::eventFilter(o, e);
}

void CalmComboBox::wheelEvent(QWheelEvent* e)
{
    if (hasFocus()) QComboBox::wheelEvent(e);
    else e->ignore();
}

ColorButton::ColorButton(const QString& title, QWidget* parent) : QToolButton(parent), m_title(title)
{
    setToolTip(title);
    setAccessibleName(title);
    setIconSize({30, 16});
    connect(this, &QToolButton::clicked, this, [this] {
        const QColor c = QColorDialog::getColor(m_color, window(), m_title, QColorDialog::ShowAlphaChannel);
        if (c.isValid()) {
            setColor(c);
            emit colorPicked(c);
        }
    });
}

void ColorButton::setColor(const QColor& c)
{
    if (c == m_color) return;
    m_color = c;
    const double dpr = devicePixelRatioF();
    QPixmap pm((QSizeF(iconSize()) * dpr).toSize());
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(QColor(255, 255, 255, 70), 1));
    p.setBrush(QBrush(QColor(0x80, 0x80, 0x80), Qt::Dense4Pattern)); // visible through translucent colours
    const QRectF r(0.5, 0.5, iconSize().width() - 1, iconSize().height() - 1);
    p.drawRoundedRect(r, 3, 3);
    p.setBrush(c);
    p.drawRoundedRect(r, 3, 3);
    p.end();
    setIcon(pm);
}

Banner::Banner(QWidget* parent) : QFrame(parent), m_icon(new QLabel), m_text(new QLabel), m_timer(new QTimer(this))
{
    setObjectName("banner");
    auto* l = new QHBoxLayout(this);
    l->setContentsMargins(12, 7, 7, 7);
    l->setSpacing(10);
    m_text->setWordWrap(true);
    m_text->setTextFormat(Qt::RichText);
    m_text->setTextInteractionFlags(Qt::TextSelectableByMouse);
    l->addWidget(m_icon, 0, Qt::AlignTop);
    l->addWidget(m_text, 1);
    auto* close = iconButton("close", "Dismiss");
    close->setIconSize({14, 14});
    l->addWidget(close, 0, Qt::AlignTop);
    connect(close, &QToolButton::clicked, this, &QWidget::hide);
    m_timer->setSingleShot(true);
    connect(m_timer, &QTimer::timeout, this, &QWidget::hide);
    hide();
}

void Banner::show(const QString& level, const QString& html, int autoHideMs)
{
    setProperty("level", level);
    style()->unpolish(this);
    style()->polish(this);
    m_icon->setPixmap(theme::icon(level == "info" ? "check" : "warning", level == "error" ? theme::kError : theme::kWarning).pixmap(QSize(18, 18), devicePixelRatioF()));
    m_text->setText(html);
    QFrame::show();
    if (autoHideMs > 0) m_timer->start(autoHideMs);
    else m_timer->stop();
}

EmptyState::EmptyState(const char* icon, const QString& title, const QString& hint, QAction* action, QWidget* parent) : QWidget(parent)
{
    m_layout = new QVBoxLayout(this);
    m_layout->setContentsMargins(20, 20, 20, 20);
    m_layout->setSpacing(8);
    m_layout->addStretch();
    auto* pic = new QLabel;
    pic->setPixmap(theme::icon(icon, theme::kTextFaint).pixmap(QSize(40, 40), devicePixelRatioF()));
    m_layout->addWidget(pic, 0, Qt::AlignHCenter);
    auto* t = new QLabel(title);
    t->setObjectName("emptyTitle");
    t->setAlignment(Qt::AlignCenter);
    t->setWordWrap(true);
    m_layout->addWidget(t);
    auto* h = new QLabel(hint);
    h->setObjectName("dim");
    h->setAlignment(Qt::AlignCenter);
    h->setWordWrap(true);
    m_layout->addWidget(h);
    if (action) {
        auto* b = new QPushButton(action->text());
        b->setObjectName("primary");
        connect(b, &QPushButton::clicked, action, &QAction::trigger);
        m_layout->addSpacing(6);
        m_layout->addWidget(b, 0, Qt::AlignHCenter);
    }
    m_layout->addStretch();
}

} // namespace fw
