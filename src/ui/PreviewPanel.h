#pragma once

#include "core/Model.h"

#include <QFrame>
#include <QWidget>

class QLabel;
class QStackedLayout;
class QVBoxLayout;

namespace fw {

class Controller;

/// Native window the playback engine draws into. Also lets the selected picture or text be dragged and scaled in place.
class PreviewSurface : public QWidget {
    Q_OBJECT
public:
    explicit PreviewSurface(Controller* c, QWidget* parent = nullptr);
    [[nodiscard]] QPaintEngine* paintEngine() const override { return nullptr; }

protected:
    bool event(QEvent* e) override;
    void paintEvent(QPaintEvent*) override {}
    void resizeEvent(QResizeEvent* e) override;
    void showEvent(QShowEvent* e) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void mouseDoubleClickEvent(QMouseEvent* e) override;
    void dragEnterEvent(QDragEnterEvent* e) override; ///< stickers, put where they are dropped
    void dropEvent(QDropEvent* e) override;

private:
    enum class Drag { None, Move, Scale };
    [[nodiscard]] QSize physicalSize() const;
    [[nodiscard]] QRectF picture() const; ///< in logical pixels
    [[nodiscard]] QPolygonF quadOf(const Clip& c) const;
    [[nodiscard]] const Clip* clipAt(QPointF pos) const;
    [[nodiscard]] bool onHandle(const Clip& c, QPointF pos) const;

    Controller* m_c;
    bool m_attached = false;
    Drag m_drag = Drag::None;
    QPointF m_press;
    Clip m_original; ///< as it looked at m_time
    TimeUs m_time = 0;
    Project m_base;
    bool m_moved = false;
};

class PreviewPanel : public QFrame {
    Q_OBJECT
public:
    explicit PreviewPanel(Controller* c, QAction* importAction, QWidget* parent = nullptr);
    void setRecentProjects(const QList<QPair<QString, QString>>& recents); ///< name, path

signals:
    void openProjectRequested(const QString& path);

protected:
    void resizeEvent(QResizeEvent* e) override;

private:
    void updateState();
    void updateTime(TimeUs t);

    Controller* m_c;
    QStackedLayout* m_stack;
    QVBoxLayout* m_recent;
    QLabel* m_title;
    QString m_work; ///< what is being prepared, shown after the title
    QLabel* m_current;
    QLabel* m_total;
};

} // namespace fw
