#pragma once

#include <QListView>
#include <QWidget>

class QLabel;
class QLineEdit;
class QProgressBar;
class QStackedWidget;

namespace fw {

class Controller;

/// Grid of imported files: thumbnail, name, length. Drag to the timeline, or double-click to add at the playhead.
class MediaBin : public QWidget {
    Q_OBJECT
public:
    MediaBin(Controller* c, QAction* importAction, QWidget* parent = nullptr);

private:
    class Model;
    class Delegate;
    class View;
    void refresh();
    void contextMenu(const QPoint& pos);
    [[nodiscard]] QStringList selectedIds() const;

    Controller* m_c;
    Model* m_model;
    View* m_view;
    QLineEdit* m_search;
    QStackedWidget* m_stack;
    QWidget* m_progress;
    QLabel* m_progressText;
};

} // namespace fw
