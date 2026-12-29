#include "ui/PlayerWindow.h"

#include "ui/Controller.h"
#include "ui/Theme.h"
#include "ui/Widgets.h"

#include <QApplication>
#include <QCloseEvent>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QScreen>
#include <QSettings>
#include <QVBoxLayout>

#include <windows.h>

namespace fw {
namespace {

/// Goes straight to where it is clicked, instead of a page at a time.
class SeekSlider : public QSlider {
public:
    using QSlider::QSlider;

protected:
    void mousePressEvent(QMouseEvent* e) override
    {
        if (e->button() == Qt::LeftButton) jump(e);
    }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        if (e->buttons() & Qt::LeftButton) jump(e);
    }
    void mouseReleaseEvent(QMouseEvent*) override {}

private:
    void jump(const QMouseEvent* e)
    {
        constexpr double kHandle = 12; // as in the style sheet
        const double x = (e->position().x() - kHandle / 2) / std::max(1.0, width() - kHandle);
        setValue(int(std::lround(std::clamp(x, 0.0, 1.0) * maximum())));
        emit sliderMoved(value());
    }
};

} // namespace

/// The native window the engine draws into.
class PlayerWindow::Surface : public QWidget {
public:
    Surface(Controller* c, QWidget* parent) : QWidget(parent), m_c(c)
    {
        setAttribute(Qt::WA_DontCreateNativeAncestors);
        setAttribute(Qt::WA_NativeWindow);
        setAttribute(Qt::WA_PaintOnScreen);
        setAttribute(Qt::WA_NoSystemBackground);
        setAttribute(Qt::WA_OpaquePaintEvent);
        setMouseTracking(true);
        setMinimumSize(160, 90);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    }
    [[nodiscard]] QPaintEngine* paintEngine() const override { return nullptr; }

protected:
    void paintEvent(QPaintEvent*) override {}
    void showEvent(QShowEvent* e) override
    {
        QWidget::showEvent(e);
        if (!std::exchange(m_attached, true)) m_c->engine.attachSecond(reinterpret_cast<HWND__*>(winId()), physicalSize());
    }
    void resizeEvent(QResizeEvent* e) override
    {
        QWidget::resizeEvent(e);
        if (m_attached) m_c->engine.resizeSecond(physicalSize());
    }
    bool event(QEvent* e) override
    {
        if (e->type() == QEvent::DevicePixelRatioChange && m_attached) m_c->engine.resizeSecond(physicalSize());
        return QWidget::event(e);
    }

private:
    [[nodiscard]] QSize physicalSize() const { return (QSizeF(size()) * devicePixelRatioF()).toSize(); }
    Controller* m_c;
    bool m_attached = false;
};

PlayerWindow::PlayerWindow(Controller* c) : QWidget(nullptr, Qt::Window), m_c(c)
{
    setAttribute(Qt::WA_DeleteOnClose);
    setAttribute(Qt::WA_StyledBackground);
    setObjectName("player");
    setFocusPolicy(Qt::StrongFocus);
    setMinimumSize(360, 240);
    theme::styleWindow(this);
    m_layout = new QVBoxLayout(this);
    m_layout->setContentsMargins(0, 0, 0, 0);
    m_layout->setSpacing(0);
    m_surface = new Surface(c, this);
    m_surface->installEventFilter(this);
    m_layout->addWidget(m_surface, 1);
    m_bar = createBar();
    m_layout->addWidget(m_bar);

    // The editor's playback keys work here too.
    const auto& A = c->actions;
    addActions({A.playPause, A.previousFrame, A.nextFrame, A.back, A.forward, A.toStart, A.toEnd});

    m_hide.setSingleShot(true);
    m_hide.setInterval(2500);
    connect(&m_hide, &QTimer::timeout, this, [this] {
        if (!m_full) return;
        if (m_bar->underMouse()) {
            m_hide.start();
            return;
        }
        m_bar->hide();
        m_surface->setCursor(Qt::BlankCursor);
    });
    m_click.setSingleShot(true);
    m_click.setInterval(QApplication::doubleClickInterval());
    connect(&m_click, &QTimer::timeout, A.playPause, &QAction::trigger);

    connect(&c->session, &EditorSession::projectChanged, this, &PlayerWindow::refresh);
    connect(&c->session, &EditorSession::documentStateChanged, this, &PlayerWindow::refresh);
    connect(&c->engine, &PlaybackEngine::positionChanged, this, &PlayerWindow::refresh);
    connect(&c->engine, &PlaybackEngine::playingChanged, this, &PlayerWindow::keepScreenOn);
    refresh();
}

PlayerWindow::~PlayerWindow()
{
    m_c->engine.detachSecond(); // before the window it draws into goes away
    SetThreadExecutionState(ES_CONTINUOUS);
}

QFrame* PlayerWindow::createBar()
{
    auto* bar = new QFrame;
    bar->setObjectName("playerBar");
    bar->installEventFilter(this);
    auto* l = new QHBoxLayout(bar);
    l->setContentsMargins(10, 6, 10, 6);
    l->setSpacing(8);
    auto* play = actionButton(m_c->actions.playPause);
    play->setIconSize({22, 22});
    m_time = new QLabel;
    m_total = new QLabel;
    for (auto* t : {m_time, m_total}) t->setFont(theme::timecodeFont(12));
    m_total->setObjectName("dim");
    m_seek = new SeekSlider(Qt::Horizontal);
    m_seek->setAccessibleName("Position");
    connect(m_seek, &QSlider::sliderMoved, this, [this](int frame) { m_c->engine.seek(frameToTime(frame, m_c->session.project().fps)); });
    m_toggle = iconButton("fullscreen", {});
    connect(m_toggle, &QToolButton::clicked, this, [this] { setFullScreen(!m_full); });
    auto* close = iconButton("close", "Close and go back to the editor");
    connect(close, &QToolButton::clicked, this, &QWidget::close);
    l->addWidget(play);
    l->addWidget(m_time);
    l->addWidget(m_seek, 1);
    l->addWidget(m_total);
    l->addWidget(m_toggle);
    l->addWidget(close);
    for (auto* w : bar->findChildren<QWidget*>()) w->setFocusPolicy(Qt::NoFocus); // the keys belong to the player
    return bar;
}

void PlayerWindow::open(QScreen* screen, bool fullScreen)
{
    if (isVisible()) {
        if (isMinimized()) showNormal();
        if (fullScreen) setFullScreen(true);
    } else {
        const auto& p = m_c->session.project();
        const QRect area = screen->availableGeometry();
        // The shape of the video, over at most two thirds of the screen.
        const int bar = m_bar->sizeHint().height();
        const QSize video = QSize(p.width, p.height).scaled(area.size() * 2 / 3 - QSize(0, bar), Qt::KeepAspectRatio);
        QRect r(QPoint(), (video + QSize(0, bar)).expandedTo(minimumSize()));
        r.moveCenter(area.center());
        if (!fullScreen) {
            const QRect last = QSettings().value("player/geometry").toRect();
            const auto screens = QGuiApplication::screens();
            if (last.isValid() && std::any_of(screens.cbegin(), screens.cend(), [&](const QScreen* s) { return s->availableGeometry().contains(last.center()); })) r = last;
        }
        setGeometry(r);
        m_onlyFull = fullScreen;
        if (fullScreen) setFullScreen(true);
        else show();
    }
    raise();
    activateWindow();
    setFocus();
    if (fullScreen) m_c->engine.play();
}

void PlayerWindow::setFullScreen(bool on)
{
    if (on == m_full) return;
    m_full = on;
    if (on) {
        // Nothing in the same window can be drawn over the video, so the controls get a small window of their own.
        m_layout->removeWidget(m_bar);
        m_bar->setParent(this, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus);
        m_bar->setAttribute(Qt::WA_ShowWithoutActivating);
        showFullScreen();
        showBar();
    } else {
        m_hide.stop();
        m_onlyFull = false;
        m_bar->hide();
        m_bar->setParent(this, Qt::Widget);
        m_layout->addWidget(m_bar);
        m_bar->show();
        m_surface->unsetCursor();
        showNormal();
    }
    refresh();
    keepScreenOn();
}

void PlayerWindow::refresh()
{
    const auto& p = m_c->session.project();
    const TimeUs t = m_c->playhead();
    setWindowTitle(QStringLiteral("%1 - Player").arg(p.name));
    m_seek->setMaximum(int(std::max<std::int64_t>(1, frameAt(p.duration(), p.fps))));
    m_seek->setValue(int(frameAt(t, p.fps)));
    m_time->setText(formatDuration(t));
    m_total->setText(formatDuration(p.duration()));
    const QString tip = m_full ? QStringLiteral("Show in a window  (F11)") : QStringLiteral("Full screen  (F11)");
    if (m_toggle->toolTip() != tip) {
        m_toggle->setIcon(theme::icon(m_full ? "fullscreen-exit" : "fullscreen"));
        m_toggle->setToolTip(tip);
        m_toggle->setAccessibleName(tip);
    }
}

void PlayerWindow::showBar()
{
    if (!m_full) return;
    m_surface->unsetCursor();
    placeBar();
    m_bar->show();
    m_hide.start();
}

void PlayerWindow::placeBar()
{
    if (!m_full) return;
    const QRect g = geometry();
    const QSize s(std::min(760, g.width() - 40), m_bar->sizeHint().height());
    m_bar->setGeometry(QRect(QPoint(g.center().x() - s.width() / 2, g.bottom() - s.height() - 28), s));
}

void PlayerWindow::leave()
{
    if (m_full && !m_onlyFull) setFullScreen(false);
    else close();
}

void PlayerWindow::keepScreenOn()
{
    // Nobody touches the mouse while watching.
    const bool watching = m_full && m_c->engine.isPlaying();
    SetThreadExecutionState(watching ? ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED : ES_CONTINUOUS);
}

bool PlayerWindow::eventFilter(QObject* o, QEvent* e)
{
    if (e->type() == QEvent::MouseMove) {
        // Windows also reports a move when something under a resting mouse appears or goes away.
        const QPoint at = static_cast<QMouseEvent*>(e)->globalPosition().toPoint();
        if (std::exchange(m_mouse, at) != at) showBar();
    } else if (o == m_surface && e->type() == QEvent::MouseButtonPress && static_cast<QMouseEvent*>(e)->button() == Qt::LeftButton) {
        m_click.start();
        return true;
    } else if (o == m_surface && e->type() == QEvent::MouseButtonDblClick && static_cast<QMouseEvent*>(e)->button() == Qt::LeftButton) {
        m_click.stop();
        setFullScreen(!m_full);
        return true;
    }
    return QWidget::eventFilter(o, e);
}

void PlayerWindow::keyPressEvent(QKeyEvent* e)
{
    if (e->key() == Qt::Key_Escape) leave();
    else if (e->key() == Qt::Key_F11 || e->key() == Qt::Key_F) setFullScreen(!m_full);
    else QWidget::keyPressEvent(e);
}

void PlayerWindow::moveEvent(QMoveEvent* e)
{
    QWidget::moveEvent(e);
    placeBar();
}

void PlayerWindow::resizeEvent(QResizeEvent* e)
{
    QWidget::resizeEvent(e);
    placeBar();
}

void PlayerWindow::closeEvent(QCloseEvent* e)
{
    m_click.stop();
    if (!m_onlyFull) QSettings().setValue("player/geometry", m_full ? normalGeometry() : geometry());
    else m_c->engine.pause(); // back to the editor, at the place where one stopped watching
    m_bar->hide();
    e->accept();
}

} // namespace fw
