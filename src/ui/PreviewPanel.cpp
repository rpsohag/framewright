#include "ui/PreviewPanel.h"

#include "core/Keyframes.h"
#include "render/ClipLayout.h"
#include "ui/Controller.h"
#include "ui/Theme.h"
#include "ui/Widgets.h"

#include <QDir>
#include <QHBoxLayout>
#include <QDropEvent>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPushButton>
#include <QSettings>
#include <QStackedLayout>
#include <QVBoxLayout>
#include <cmath>
#include <numeric>

namespace fw {

PreviewSurface::PreviewSurface(Controller* c, QWidget* parent) : QWidget(parent), m_c(c)
{
    setAttribute(Qt::WA_DontCreateNativeAncestors);
    setAttribute(Qt::WA_NativeWindow);
    setAttribute(Qt::WA_PaintOnScreen);
    setAttribute(Qt::WA_NoSystemBackground);
    setAttribute(Qt::WA_OpaquePaintEvent);
    setMouseTracking(true);
    setAcceptDrops(true);
    connect(c, &Controller::pickingChanged, this, [this](bool on) { setCursor(on ? Qt::CrossCursor : Qt::ArrowCursor); });
    setMinimumSize(160, 90);
}

QSize PreviewSurface::physicalSize() const { return (QSizeF(size()) * devicePixelRatioF()).toSize(); }

bool PreviewSurface::event(QEvent* e)
{
    if (e->type() == QEvent::DevicePixelRatioChange && m_attached) m_c->engine.resize(physicalSize());
    return QWidget::event(e);
}

void PreviewSurface::showEvent(QShowEvent* e)
{
    QWidget::showEvent(e);
    if (std::exchange(m_attached, true)) return;
    m_c->engine.attach(reinterpret_cast<HWND__*>(winId()), physicalSize());
}

void PreviewSurface::resizeEvent(QResizeEvent* e)
{
    QWidget::resizeEvent(e);
    if (m_attached) m_c->engine.resize(physicalSize());
}

QRectF PreviewSurface::picture() const
{
    const double dpr = devicePixelRatioF();
    const QRectF r = PlaybackEngine::pictureRect(physicalSize(), m_c->session.project());
    return {r.topLeft() / dpr, r.size() / dpr};
}

QPolygonF PreviewSurface::quadOf(const Clip& c) const
{
    const QRectF pic = picture();
    return clipQuad(m_c->session.project(), posedAt(c, m_c->playhead()), pic.size()).translated(pic.topLeft());
}

const Clip* PreviewSurface::clipAt(QPointF pos) const
{
    const auto& p = m_c->session.project();
    const TimeUs t = m_c->playhead();
    for (const auto& track : p.tracks) { // topmost first
        if (track.kind != TrackKind::Video || track.hidden || track.locked) continue;
        for (const auto& c : track.clips)
            if (t >= c.start && t < c.end() && quadOf(c).containsPoint(pos, Qt::OddEvenFill)) return &c;
    }
    return nullptr;
}

bool PreviewSurface::onHandle(const Clip& c, QPointF pos) const
{
    for (const auto& corner : quadOf(c))
        if (std::hypot(corner.x() - pos.x(), corner.y() - pos.y()) < 10) return true;
    return false;
}

void PreviewSurface::mousePressEvent(QMouseEvent* e)
{
    if (e->button() != Qt::LeftButton) return;
    m_c->engine.pause();
    if (m_c->isPicking()) {
        const QRectF pic = picture();
        if (pic.contains(e->position())) m_c->pickAt({(e->position().x() - pic.left()) / pic.width(), (e->position().y() - pic.top()) / pic.height()});
        else m_c->setPicking(false);
        return;
    }
    const TimeUs t = m_c->playhead();
    const auto& p = m_c->session.project();
    const Clip* c = m_c->selectedClip();
    const auto editable = [&](const Clip* k) {
        const int ti = k ? p.trackIndexOfClip(k->id) : -1;
        return ti >= 0 && p.tracks[ti].kind == TrackKind::Video && !p.tracks[ti].locked && !p.tracks[ti].hidden && t >= k->start && t < k->end();
    };
    if (editable(c) && onHandle(*c, e->position())) {
        m_drag = Drag::Scale;
    } else {
        // Prefer the current selection when several clips overlap under the cursor.
        if (!editable(c) || !quadOf(*c).containsPoint(e->position(), Qt::OddEvenFill)) c = clipAt(e->position());
        m_c->session.select(c ? QSet<QString>{c->id} : QSet<QString>{});
        m_drag = c ? Drag::Move : Drag::None;
    }
    if (!c) return;
    m_press = e->position();
    m_original = posedAt(*c, t);
    m_time = t;
    m_base = p;
    m_moved = false;
}

void PreviewSurface::mouseMoveEvent(QMouseEvent* e)
{
    if (m_c->isPicking()) return;
    if (m_drag == Drag::None) {
        const auto* c = m_c->selectedClip();
        const bool handle = c && clipHasVideo(m_c->session.project(), *c) && m_c->playhead() >= c->start && m_c->playhead() < c->end() && onHandle(*c, e->position());
        setCursor(handle ? Qt::SizeFDiagCursor : clipAt(e->position()) ? Qt::SizeAllCursor : Qt::ArrowCursor);
        return;
    }
    const QPointF d = e->position() - m_press;
    if (!m_moved && d.manhattanLength() < 4) return;
    m_moved = true;
    const QRectF pic = picture();
    Project next = m_base;
    auto* clip = next.clip(m_original.id);
    if (!clip) return;
    Clip pose = m_original;
    auto* c = &pose;
    if (m_drag == Drag::Move) {
        c->posX = m_original.posX + d.x() / pic.width();
        c->posY = m_original.posY + d.y() / pic.height();
        if (m_c->snapping() && !(e->modifiers() & Qt::AltModifier)) { // to the centre lines
            if (std::abs(c->posX * pic.width()) < 7) c->posX = 0;
            if (std::abs(c->posY * pic.height()) < 7) c->posY = 0;
        }
    } else {
        const QPointF centre = pic.topLeft() + QPointF(pic.width() * (0.5 + m_original.posX), pic.height() * (0.5 + m_original.posY));
        const double before = std::hypot(m_press.x() - centre.x(), m_press.y() - centre.y());
        const double now = std::hypot(e->position().x() - centre.x(), e->position().y() - centre.y());
        if (before > 1) c->scale = std::clamp(m_original.scale * now / before, 0.05, 10.0);
        if (m_c->snapping() && std::abs(c->scale - 1) < 0.02) c->scale = 1;
    }
    setPoseAt(*clip, pose, m_time, next.fps); // makes a keyframe if the clip has some
    m_c->session.previewEdit(std::move(next));
}

void PreviewSurface::mouseReleaseEvent(QMouseEvent*)
{
    if (m_drag != Drag::None && m_moved) m_c->session.commitPreview(m_drag == Drag::Move ? "Move picture" : "Scale picture");
    m_drag = Drag::None;
}

void PreviewSurface::mouseDoubleClickEvent(QMouseEvent*)
{
    if (const auto* c = m_c->selectedClip(); c && c->type == ClipType::Text) emit m_c->editTextRequested();
}

void PreviewSurface::dragEnterEvent(QDragEnterEvent* e)
{
    if (e->mimeData()->hasFormat(mime::kFilter) || e->mimeData()->hasFormat(mime::kSticker) || e->mimeData()->hasFormat(mime::kEffect) || e->mimeData()->hasFormat(mime::kCaption)) e->acceptProposedAction();
    else e->ignore(); // files are for the window
}

void PreviewSurface::dropEvent(QDropEvent* e)
{
    if (e->mimeData()->hasFormat(mime::kFilter)) {
        e->acceptProposedAction();
        const QString filter = filterInfos().value(e->mimeData()->data(mime::kFilter).toInt()).id;
        if (const auto* c = clipAt(e->position())) m_c->setFilter({c->id}, filter);
        else m_c->applyFilter(filter);
        return;
    }
    if (e->mimeData()->hasFormat(mime::kEffect)) {
        e->acceptProposedAction();
        const auto type = EffectType(e->mimeData()->data(mime::kEffect).toInt());
        if (const auto* c = clipAt(e->position())) {
            m_c->placeEffect(type, m_c->session.project().trackIndexOfClip(c->id), m_c->playhead());
        } else {
            m_c->session.select({}); // what can be seen, not what happens to be selected
            m_c->applyEffect(type);
        }
        return;
    }
    const QRectF pic = picture();
    const QPointF at((e->position().x() - pic.left()) / pic.width() - 0.5, (e->position().y() - pic.top()) / pic.height() - 0.5);
    e->acceptProposedAction();
    m_c->engine.pause();
    const Controller::Placement where{.start = m_c->playhead(), .automatic = true, .position = QPointF(std::clamp(at.x(), -0.5, 0.5), std::clamp(at.y(), -0.5, 0.5))};
    if (e->mimeData()->hasFormat(mime::kSticker)) {
        m_c->addSticker(QString::fromUtf8(e->mimeData()->data(mime::kSticker)), where);
        return;
    }
    const int style = e->mimeData()->data(mime::kCaption).toInt();
    if (const auto* c = clipAt(e->position()); c && isCaption(*c)) m_c->setCaptionStyle({c->id}, style);
    else m_c->addCaption(style, where);
}

PreviewPanel::PreviewPanel(Controller* c, QAction* importAction, QWidget* parent) : QFrame(parent), m_c(c)
{
    setObjectName("panel");
    auto* l = new QVBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(0);

    auto* header = new QHBoxLayout;
    header->setContentsMargins(12, 8, 8, 6);
    m_title = new QLabel;
    m_title->setObjectName("dim");
    header->addWidget(m_title);
    header->addStretch();
    auto* canvas = new QToolButton;
    canvas->setIcon(theme::icon("canvas", theme::kTextDim));
    canvas->setText("Canvas");
    canvas->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    canvas->setToolTip("Change the shape of the video");
    canvas->setPopupMode(QToolButton::InstantPopup);
    canvas->setFocusPolicy(Qt::TabFocus);
    auto* menu = new QMenu(canvas);
    const std::pair<const char*, QSize> shapes[] = {{"16:9  Landscape", {1920, 1080}}, {"9:16  Vertical (Shorts, Reels)", {1080, 1920}}, {"1:1  Square", {1080, 1080}}, {"4:5  Portrait feed", {1080, 1350}}, {"21:9  Cinema", {2560, 1080}}};
    for (const auto& [name, size] : shapes)
        menu->addAction(QString::fromUtf8(name), this, [this, size] {
            m_c->session.edit("Canvas size", [size](Project& p) { p.width = size.width(); p.height = size.height(); return true; });
        });
    canvas->setMenu(menu);
    header->addWidget(canvas);
    header->addWidget(actionButton(c->actions.playerWindow));
    header->addWidget(actionButton(c->actions.playFullScreen));
    l->addLayout(header);

    auto* view = new QWidget;
    m_stack = new QStackedLayout(view);
    m_stack->addWidget(new PreviewSurface(c));
    auto* empty = new EmptyState("film", "Nothing on the timeline yet", "Import some media, then double-click it or drag it to the timeline below.", importAction);
    m_recent = new QVBoxLayout;
    m_recent->setSpacing(0);
    empty->body()->insertLayout(empty->body()->count() - 1, m_recent);
    m_stack->addWidget(empty);
    l->addWidget(view, 1);

    auto* bar = new QHBoxLayout;
    bar->setContentsMargins(12, 6, 12, 8);
    bar->setSpacing(4);
    m_current = new QLabel;
    m_current->setFont(theme::timecodeFont(13));
    m_current->setStyleSheet("font-size: 13px; color: #ff9a72;");
    m_current->setToolTip("Playhead position (hours:minutes:seconds:frames)");
    m_total = new QLabel;
    m_total->setFont(theme::timecodeFont(13));
    m_total->setStyleSheet("font-size: 13px; color: #a3a7b2;");
    m_total->setToolTip("Timeline length");
    auto* left = new QWidget;
    auto* ll = new QHBoxLayout(left);
    ll->setContentsMargins(0, 0, 0, 0);
    ll->setSpacing(8);
    ll->addWidget(m_current);
    ll->addWidget(m_total);
    ll->addStretch();
    bar->addWidget(left, 1);
    auto& A = c->actions;
    for (auto* a : {A.toStart, A.previousFrame}) bar->addWidget(actionButton(a));
    auto* play = actionButton(A.playPause);
    play->setIconSize({24, 24});
    bar->addWidget(play);
    for (auto* a : {A.nextFrame, A.toEnd}) bar->addWidget(actionButton(a));

    auto* right = new QWidget;
    auto* rl = new QHBoxLayout(right);
    rl->setContentsMargins(0, 0, 0, 0);
    rl->setSpacing(4);
    rl->addStretch();
    auto* mute = iconButton("volume", "Mute preview");
    auto* volume = new QSlider(Qt::Horizontal);
    volume->setRange(0, 100);
    volume->setFixedWidth(84);
    volume->setToolTip("Preview volume. Does not affect the export.");
    volume->setAccessibleName("Preview volume");
    rl->addWidget(mute);
    rl->addWidget(volume);
    bar->addWidget(right, 1);
    l->addLayout(bar);

    const auto applyVolume = [c, mute, volume, muted = std::make_shared<bool>(false)](bool toggle) {
        if (toggle) *muted = !*muted;
        else if (volume->value() > 0) *muted = false;
        const bool silent = *muted || volume->value() == 0;
        c->engine.setMuted(silent);
        // Perceived loudness is closer to the square of the slider position.
        c->engine.setVolume(std::pow(volume->value() / 100.0, 2));
        mute->setIcon(theme::icon(silent ? "mute" : "volume"));
        mute->setToolTip(silent ? "Unmute preview" : "Mute preview");
        QSettings().setValue("preview/volume", volume->value());
    };
    volume->setValue(QSettings().value("preview/volume", 80).toInt());
    applyVolume(false);
    connect(volume, &QSlider::valueChanged, this, [applyVolume] { applyVolume(false); });
    connect(mute, &QToolButton::clicked, this, [applyVolume] { applyVolume(true); });

    connect(&c->session, &EditorSession::projectChanged, this, &PreviewPanel::updateState);
    connect(&c->proxies, &ProxyService::progressChanged, this, [this](int waiting, double current) {
        m_work = !waiting ? QString() : QStringLiteral("   Preparing smooth preview: %1 %").arg(int(current * 100)) + (waiting > 1 ? QStringLiteral(" (%1 videos)").arg(waiting) : QString());
        updateState();
    });
    connect(&c->engine, &PlaybackEngine::positionChanged, this, &PreviewPanel::updateTime);
    updateState();
}

void PreviewPanel::setRecentProjects(const QList<QPair<QString, QString>>& recents)
{
    while (auto* item = m_recent->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    if (recents.isEmpty()) return;
    auto* title = new QLabel("Recent projects");
    title->setObjectName("dim");
    title->setContentsMargins(0, 14, 0, 2);
    m_recent->addWidget(title, 0, Qt::AlignHCenter);
    for (const auto& [name, path] : recents.mid(0, 4)) {
        auto* b = new QPushButton(name);
        b->setObjectName("link");
        b->setCursor(Qt::PointingHandCursor);
        b->setToolTip(QDir::toNativeSeparators(path));
        connect(b, &QPushButton::clicked, this, [this, path] { emit openProjectRequested(path); });
        m_recent->addWidget(b, 0, Qt::AlignHCenter);
    }
}

void PreviewPanel::resizeEvent(QResizeEvent* e)
{
    QFrame::resizeEvent(e);
    m_total->setVisible(width() >= 580); // the playhead position matters more when space is short
}

void PreviewPanel::updateState()
{
    const auto& p = m_c->session.project();
    m_stack->setCurrentIndex(p.isEmpty() ? 1 : 0);
    const int g = std::gcd(p.width, p.height);
    const int w = p.width / g, h = p.height / g;
    m_title->setText(QStringLiteral("%1 × %2%3   %4 fps").arg(p.width).arg(p.height).arg(w <= 32 && h <= 32 ? QStringLiteral("  (%1:%2)").arg(w).arg(h) : QString()).arg(p.fps.value(), 0, 'g', 4) + m_work);
    m_total->setText(formatTimecode(p.duration(), p.fps));
    updateTime(m_c->playhead());
}

void PreviewPanel::updateTime(TimeUs t) { m_current->setText(formatTimecode(t, m_c->session.project().fps)); }

} // namespace fw
