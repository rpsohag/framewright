#pragma once

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFrame>
#include <QLabel>
#include <QSlider>
#include <QToolButton>

class QAction;
class QVBoxLayout;

namespace fw {

/// Compact icon button; with an action it follows the action's state and shows its shortcut in the tooltip.
[[nodiscard]] QToolButton* iconButton(const char* icon, const QString& tooltip, QWidget* parent = nullptr);
[[nodiscard]] QToolButton* actionButton(QAction* action, QWidget* parent = nullptr);

/// Label, slider and number field for one value. Double-click the label to restore the default.
class SliderRow : public QWidget {
    Q_OBJECT
public:
    struct Range {
        double min, max, step, fallback;
        int decimals = 0;
        QString suffix = {};
    };
    SliderRow(const QString& label, const Range& range, QWidget* parent = nullptr);
    void setValue(double v); ///< does not emit
    void setMeaning(const QString& label, double fallback); ///< for a row that is used for different values
    [[nodiscard]] double value() const { return m_spin->value(); }

signals:
    void valueEdited(double v);
    void editingFinished(); ///< the slider was released or the field left

protected:
    bool eventFilter(QObject* o, QEvent* e) override;

private:
    void edited(double v);
    Range m_range;
    QLabel* m_label;
    QSlider* m_slider;
    QDoubleSpinBox* m_spin;
};

/// Combo box that ignores the wheel unless focused, so scrolling the inspector does not change values.
class CalmComboBox : public QComboBox {
public:
    using QComboBox::QComboBox;

protected:
    void wheelEvent(QWheelEvent* e) override;
};

/// Button showing a colour; opens a picker.
class ColorButton : public QToolButton {
    Q_OBJECT
public:
    explicit ColorButton(const QString& title, QWidget* parent = nullptr);
    void setColor(const QColor& c);

signals:
    void colorPicked(const QColor& c);

private:
    QString m_title;
    QColor m_color;
};

/// Message strip shown above the workspace. In the layout rather than floating, because nothing can overlap the
/// native preview window.
class Banner : public QFrame {
    Q_OBJECT
public:
    explicit Banner(QWidget* parent = nullptr);
    void show(const QString& level, const QString& html, int autoHideMs = 0);

private:
    QLabel* m_icon;
    QLabel* m_text;
    QTimer* m_timer;
};

/// Icon, title, hint and optional button for panels with nothing in them.
class EmptyState : public QWidget {
public:
    EmptyState(const char* icon, const QString& title, const QString& hint, QAction* action = nullptr, QWidget* parent = nullptr);
    [[nodiscard]] QVBoxLayout* body() const { return m_layout; }

private:
    QVBoxLayout* m_layout;
};

} // namespace fw
