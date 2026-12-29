#pragma once

#include "core/Types.h"

#include <QTimer>
#include <QWidget>

class QFrame;
class QLabel;
class QScreen;
class QSlider;
class QToolButton;
class QVBoxLayout;

namespace fw {

class Controller;

/// Shows the video on its own, full screen or in a window that can be put on another monitor. It is a second view of what
/// the editor plays, so both stay in step. Always keeps the shape of the video. Deletes itself when closed.
class PlayerWindow : public QWidget {
    Q_OBJECT
public:
    explicit PlayerWindow(Controller* c);
    ~PlayerWindow() override;

    /// Full screen covers `screen` and starts playing. If the window is already open, it is brought to the front.
    void open(QScreen* screen, bool fullScreen);
    void setFullScreen(bool on);

protected:
    bool eventFilter(QObject* o, QEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;
    void moveEvent(QMoveEvent* e) override;
    void resizeEvent(QResizeEvent* e) override;
    void closeEvent(QCloseEvent* e) override;

private:
    class Surface;
    [[nodiscard]] QFrame* createBar();
    void refresh();
    void showBar(); ///< and the mouse pointer; both go away again when the mouse rests
    void placeBar();
    void leave(); ///< Escape
    void keepScreenOn();

    Controller* m_c;
    QVBoxLayout* m_layout;
    Surface* m_surface;
    QFrame* m_bar; ///< below the video, or floating over it in full screen
    QLabel *m_time, *m_total;
    QSlider* m_seek;
    QToolButton* m_toggle;
    QTimer m_hide;
    QTimer m_click; ///< waits to see whether a click becomes a double-click
    QPoint m_mouse;
    bool m_full = false;
    bool m_onlyFull = false; ///< opened in full screen: leaving that goes back to the editor
};

} // namespace fw
