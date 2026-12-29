#pragma once

#include <QFrame>

namespace fw {

class Controller;
class TimelineView;

/// Timeline with its toolbar.
class TimelinePanel : public QFrame {
    Q_OBJECT
public:
    explicit TimelinePanel(Controller* c, QWidget* parent = nullptr);
    [[nodiscard]] TimelineView* view() const { return m_view; }

private:
    TimelineView* m_view;
};

} // namespace fw
