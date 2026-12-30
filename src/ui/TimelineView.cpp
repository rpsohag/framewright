#include "ui/TimelineView.h"

#include "core/Keyframes.h"
#include "media/MediaProbe.h"
#include "ui/Theme.h"

#include <QApplication>
#include <QDragEnterEvent>
#include <QFileInfo>
#include <QHelpEvent>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>
#include <QToolTip>
#include <cmath>

namespace fw {
namespace {

constexpr double kHeader = 112;
constexpr double kRuler = 28;
constexpr double kVideoHeight = 62;
constexpr double kAudioHeight = 50;
constexpr double kGap = 4;
constexpr double kPad = 22; ///< above and below the tracks: dropping there makes a new track
constexpr double kEdge = 7;
constexpr double kLabel = 17;
constexpr double kBlockRow = 24;
constexpr double kBlockGap = 2;
constexpr double kFadeInset = 13; ///< how close a fade handle gets to the edge, which is for trimming
constexpr double kFadeRadius = 5;

double trackHeight(TrackKind k) { return k == TrackKind::Video ? kVideoHeight : kAudioHeight; }

QString blockName(const Block& b) { return b.effect ? effectInfo(b.effect->type)->name : transitionName(b.transition->type); }

} // namespace

TimelineView::TimelineView(Controller* c, QWidget* parent) : QAbstractScrollArea(parent), m_c(c)
{
    setFrameShape(QFrame::NoFrame);
    setAcceptDrops(true);
    setFocusPolicy(Qt::ClickFocus);
    setAccessibleName("Timeline");
    viewport()->setMouseTracking(true);
    setMinimumHeight(140);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    connect(&c->session, &EditorSession::projectChanged, this, [this] {
        updateScrollBars();
        viewport()->update();
    });
    connect(&c->session, &EditorSession::selectionChanged, this, [this] {
        revealSelectedTrack();
        viewport()->update();
    });
    connect(&c->media, &MediaService::visualsChanged, viewport(), qOverload<>(&QWidget::update));
    connect(c, &Controller::markedChanged, viewport(), qOverload<>(&QWidget::update));
    connect(&c->engine, &PlaybackEngine::positionChanged, this, [this](TimeUs t) {
        m_playhead = t;
        if (m_c->engine.isPlaying()) ensurePlayheadVisible(t);
        viewport()->update();
    });
    connect(c->actions.zoomIn, &QAction::triggered, this, [this] { zoomBy(1.4); });
    connect(c->actions.zoomOut, &QAction::triggered, this, [this] { zoomBy(1 / 1.4); });
    connect(c->actions.zoomFit, &QAction::triggered, this, &TimelineView::zoomToFit);
    m_autoScroll.setInterval(30);
    connect(&m_autoScroll, &QTimer::timeout, this, [this] {
        const double x = m_last.x(), right = viewport()->width();
        int step = 0;
        if (x > right - 30) step = int(std::min(30.0, (x - right + 30) / 2 + 2));
        else if (x < kHeader + 20 && horizontalScrollBar()->value() > 0) step = -int(std::min(30.0, (kHeader + 20 - x) / 2 + 2));
        if (!step) return;
        horizontalScrollBar()->setValue(horizontalScrollBar()->value() + step);
        dragTo(m_last, Qt::NoModifier);
    });
}

// ---- geometry ----

double TimelineView::xAt(TimeUs t) const { return kHeader + 8 + double(t) / kSecond * m_pps - horizontalScrollBar()->value(); }
TimeUs TimelineView::timeAt(double x) const { return TimeUs((x - kHeader - 8 + horizontalScrollBar()->value()) / m_pps * kSecond); }

bool TimelineView::hasBlocks(int track, bool effects) const
{
    const auto& t = project().tracks[track];
    return t.kind == TrackKind::Video && std::any_of(t.clips.cbegin(), t.clips.cend(), [&](const Clip& c) { return effects ? !c.effects.isEmpty() : !c.transitions.isEmpty(); });
}

double TimelineView::blockRowsHeight(int track) const { return (hasBlocks(track, true) + hasBlocks(track, false)) * (kBlockRow + kBlockGap); }

double TimelineView::blockRowTop(int track, bool effects) const
{
    // Transitions are next to the clips; effects are above them.
    double y = trackRect(track).top();
    if (hasBlocks(track, false)) y -= kBlockRow + kBlockGap;
    if (effects && hasBlocks(track, true)) y -= kBlockRow + kBlockGap;
    return y;
}

QRectF TimelineView::blockRect(const QString& id) const
{
    const auto b = project().block(id);
    if (!b) return {};
    const double x0 = xAt(b.start), x1 = xAt(b.end());
    return {x0, blockRowTop(project().trackIndexOfClip(b.clip->id), b.effect), std::max(12.0, x1 - x0 - 1), kBlockRow};
}

double TimelineView::contentHeight() const
{
    double h = 2 * kPad;
    for (int i = 0; i < project().tracks.size(); ++i) h += blockRowsHeight(i) + trackHeight(project().tracks[i].kind) + kGap;
    return h;
}

QRectF TimelineView::trackRect(int index) const
{
    double y = kRuler + kPad - verticalScrollBar()->value();
    // Short timelines sit in the middle of the panel instead of hugging the ruler.
    y += std::max(0.0, (viewport()->height() - kRuler - contentHeight()) / 2);
    for (int i = 0; i < index; ++i) y += blockRowsHeight(i) + trackHeight(project().tracks[i].kind) + kGap;
    y += blockRowsHeight(index);
    return {kHeader, y, viewport()->width() - kHeader, trackHeight(project().tracks[index].kind)};
}

int TimelineView::trackAtY(double y) const
{
    for (int i = 0; i < project().tracks.size(); ++i) {
        const QRectF r = trackRect(i);
        if (y >= r.top() - blockRowsHeight(i) - kGap / 2 && y < r.bottom() + kGap / 2) return i;
    }
    return -1;
}

QRectF TimelineView::clipRect(const QString& id) const
{
    const int ti = project().trackIndexOfClip(id);
    if (ti < 0) return {};
    const auto* c = project().clip(id);
    const QRectF t = trackRect(ti);
    const double x0 = xAt(c->start), x1 = xAt(c->end());
    return {x0, t.top(), std::max(2.0, x1 - x0 - 1), t.height()};
}

QRectF TimelineView::fadeHandle(const QString& id, ops::Edge edge) const
{
    const auto* c = project().clip(id);
    const auto* a = c && clipHasAudio(project(), *c) ? project().asset(c->assetId) : nullptr;
    const QRectF r = clipRect(id);
    if (!a || a->missing || r.width() < 60) return {};
    const auto& track = project().tracks[project().trackIndexOfClip(id)];
    if (track.locked) return {};
    const double x = edge == ops::Edge::Start ? xAt(c->start + c->fadeIn) : xAt(c->end() - c->fadeOut);
    const QPointF centre(std::clamp(x, r.left() + kFadeInset, r.right() - kFadeInset), track.kind == TrackKind::Audio ? r.top() + kLabel + 6 : r.bottom() - 13);
    return {centre - QPointF(kFadeRadius, kFadeRadius), centre + QPointF(kFadeRadius, kFadeRadius)};
}

QRectF TimelineView::keyframeRect(const QString& id, int index) const
{
    const auto* c = project().clip(id);
    if (!c || index < 0 || index >= c->keyframes.size()) return {};
    const TimeUs t = roundToFrame(c->start + c->keyframes[index].offset, project().fps);
    if (t < c->start || t >= c->end()) return {};
    const QPointF centre(xAt(t), clipRect(id).top() + kLabel + 8);
    return {centre - QPointF(6, 6), centre + QPointF(6, 6)};
}

QRectF TimelineView::headerButton(int track, int button) const
{
    const QRectF t = trackRect(track);
    return {kHeader - 80 + button * 25.0, t.center().y() - 12, 24, 24};
}

TimelineView::Hit TimelineView::hitTest(QPointF pos) const
{
    Hit h;
    if (pos.y() < kRuler) {
        h.part = pos.x() >= kHeader ? Part::Ruler : Part::None;
        return h;
    }
    h.track = trackAtY(pos.y());
    if (h.track < 0) return h;
    if (pos.x() < kHeader) {
        h.part = Part::Header;
        for (int b = 0; b < 3; ++b)
            if (headerButton(h.track, b).contains(pos) && !(b == 1 && project().tracks[h.track].kind == TrackKind::Audio)) h.button = b;
        return h;
    }
    h.part = Part::Lane;
    const auto& clips = project().tracks[h.track].clips;
    if (blockRowsHeight(h.track) > 0 && pos.y() < trackRect(h.track).top()) {
        const auto check = [&](const QString& id) {
            const QRectF r = blockRect(id);
            if (!r.adjusted(-1, 0, 2, 0).contains(pos)) return;
            h.block = id;
            const double edge = std::min(kEdge, r.width() / 4);
            h.part = pos.x() >= r.right() - edge ? Part::BlockEnd : pos.x() <= r.left() + edge ? Part::BlockStart : Part::Block;
        };
        for (const auto& c : clips) {
            for (const auto& tr : c.transitions) check(tr.id);
            for (const auto& e : c.effects) check(e.id);
        }
        return h;
    }
    // A selected clip wins where edges of neighbours meet, so its handles are always reachable.
    const Clip* found = nullptr;
    for (const auto& c : clips)
        if (clipRect(c.id).adjusted(-1, 0, 1, 0).contains(pos) && (!found || m_c->session.selection().contains(c.id))) found = &c;
    if (!found) return h;
    const QRectF r = clipRect(found->id);
    h.clip = found->id;
    h.part = Part::Body;
    for (int i = 0; i < found->keyframes.size(); ++i)
        if (keyframeRect(found->id, i).contains(pos)) {
            h.keyframe = i;
            h.part = Part::Keyframe;
            return h;
        }
    const double edge = std::min(kEdge, r.width() / 4);
    if (pos.x() <= r.left() + edge) h.part = Part::StartEdge;
    else if (pos.x() >= r.right() - edge) h.part = Part::EndEdge;
    else {
        const QRectF in = fadeHandle(h.clip, ops::Edge::Start), out = fadeHandle(h.clip, ops::Edge::End);
        const bool onIn = in.adjusted(-1, -1, 1, 1).contains(pos), onOut = out.adjusted(-1, -1, 1, 1).contains(pos);
        if (onIn && (!onOut || pos.x() < (in.center().x() + out.center().x()) / 2)) h.part = Part::FadeIn;
        else if (onOut) h.part = Part::FadeOut;
    }
    return h;
}

void TimelineView::updateScrollBars()
{
    const double view = viewport()->width() - kHeader;
    const double width = double(project().duration()) / kSecond * m_pps + view * 0.6;
    horizontalScrollBar()->setPageStep(int(view));
    horizontalScrollBar()->setSingleStep(40);
    horizontalScrollBar()->setRange(0, std::max({0, int(width - view), m_drag != Drag::None ? horizontalScrollBar()->value() : 0}));
    const double vview = viewport()->height() - kRuler;
    verticalScrollBar()->setPageStep(int(vview));
    verticalScrollBar()->setSingleStep(20);
    verticalScrollBar()->setRange(0, std::max(0, int(contentHeight() - vview)));
}

void TimelineView::resizeEvent(QResizeEvent* e)
{
    QAbstractScrollArea::resizeEvent(e);
    updateScrollBars();
}

void TimelineView::setPixelsPerSecond(double pps, std::optional<double> anchorX)
{
    pps = std::clamp(pps, kMinPps, kMaxPps);
    if (pps == m_pps) return;
    // Zoom around the cursor, else the playhead if it is visible, else the middle.
    double x = anchorX.value_or(xAt(m_playhead));
    if (x < kHeader || x > viewport()->width()) x = (kHeader + viewport()->width()) / 2;
    const TimeUs t = timeAt(x);
    m_pps = pps;
    updateScrollBars();
    horizontalScrollBar()->setValue(int(std::lround(horizontalScrollBar()->value() + xAt(t) - x)));
    viewport()->update();
    emit zoomChanged(m_pps);
}

void TimelineView::zoomToFit()
{
    const TimeUs d = project().duration();
    if (d <= 0) return;
    setPixelsPerSecond((viewport()->width() - kHeader - 40) / (double(d) / kSecond));
    horizontalScrollBar()->setValue(0);
}

void TimelineView::ensurePlayheadVisible(TimeUs t)
{
    const double x = xAt(t);
    if (m_drag != Drag::None || (x >= kHeader && x <= viewport()->width() - 20)) return;
    horizontalScrollBar()->setValue(int(horizontalScrollBar()->value() + x - kHeader - 40));
}

void TimelineView::revealSelectedTrack()
{
    // Not while the mouse is at work: what is under it must stay there.
    const auto block = project().block(m_c->session.selectedBlock());
    const auto* c = block ? block.clip : m_c->selectedClip();
    if (!c || m_drag != Drag::None || QApplication::mouseButtons() != Qt::NoButton) return;
    QRectF r = trackRect(project().trackIndexOfClip(c->id));
    if (block) r.setTop(blockRowTop(project().trackIndexOfClip(c->id), block.effect));
    if (r.bottom() > viewport()->height()) verticalScrollBar()->setValue(verticalScrollBar()->value() + int(std::ceil(r.bottom() - viewport()->height())) + 6);
    else if (r.top() < kRuler) verticalScrollBar()->setValue(verticalScrollBar()->value() - int(std::ceil(kRuler - r.top())) - 6);
}

// ---- painting ----

void TimelineView::paintRuler(QPainter& p) const
{
    const QRectF r(kHeader, 0, viewport()->width() - kHeader, kRuler);
    p.save();
    p.setClipRect(r);
    p.setPen(theme::kLine);
    p.drawLine(QPointF(r.left(), kRuler - 0.5), QPointF(r.right(), kRuler - 0.5));
    // The smallest "nice" step whose labels do not collide.
    static constexpr double kSteps[] = {0.1, 0.25, 0.5, 1, 2, 5, 10, 15, 30, 60, 120, 300, 600, 1800, 3600};
    double step = kSteps[std::size(kSteps) - 1];
    for (const double s : kSteps)
        if (s * m_pps >= 74) {
            step = s;
            break;
        }
    QFont f = theme::timecodeFont(10);
    p.setFont(f);
    const double minor = step / 5;
    const auto first = std::int64_t(std::max(0.0, std::floor(double(timeAt(kHeader)) / kSecond / minor)));
    for (auto i = first;; ++i) {
        const double s = double(i) * minor, x = std::round(xAt(TimeUs(s * kSecond))) + 0.5;
        if (x > r.right()) break;
        const bool major = i % 5 == 0;
        p.setPen(major ? QColor(0x55, 0x5a, 0x66) : theme::kLine);
        p.drawLine(QPointF(x, major ? kRuler - 9 : kRuler - 5), QPointF(x, kRuler - 1));
        if (!major) continue;
        p.setPen(theme::kTextDim);
        const int whole = int(s + 1e-6);
        QString label = QStringLiteral("%1:%2").arg(whole / 60).arg(whole % 60, 2, 10, QLatin1Char('0'));
        if (whole >= 3600) label = QStringLiteral("%1:%2:%3").arg(whole / 3600).arg(whole / 60 % 60, 2, 10, QLatin1Char('0')).arg(whole % 60, 2, 10, QLatin1Char('0'));
        if (step < 1) label += QString::number(s - whole, 'f', 2).mid(1);
        p.drawText(QPointF(x + 4, 13), label);
    }
    p.restore();
}

void TimelineView::paintHeader(QPainter& p, int ti) const
{
    const auto& t = project().tracks[ti];
    const QRectF r = trackRect(ti);
    p.setPen(theme::kTextDim);
    QFont f = font();
    f.setBold(true);
    p.setFont(f);
    p.drawText(QRectF(10, r.top(), 28, r.height()), Qt::AlignVCenter | Qt::AlignLeft, project().trackLabel(ti));
    const auto button = [&](int i, const char* on, const char* off, bool active) {
        const QRectF b = headerButton(ti, i);
        if (b.contains(viewport()->mapFromGlobal(QCursor::pos())) && m_drag == Drag::None) {
            p.setPen(Qt::NoPen);
            p.setBrush(theme::kHover);
            p.drawRoundedRect(b, 5, 5);
        }
        theme::icon(active ? on : off, active ? theme::kAccent : theme::kTextFaint).paint(&p, b.adjusted(4, 4, -4, -4).toRect());
    };
    button(0, "mute", "volume", t.muted);
    if (t.kind == TrackKind::Video) button(1, "eye-off", "eye", t.hidden);
    button(2, "lock", "unlock", t.locked);
}

void TimelineView::paintClip(QPainter& p, const Clip& c, const QRectF& r, bool locked, bool dimmed) const
{
    const auto& proj = project();
    const auto* a = proj.asset(c.assetId);
    const int ti = proj.trackIndexOfClip(c.id);
    const bool onAudio = ti >= 0 && proj.tracks[ti].kind == TrackKind::Audio;
    const bool missing = c.type == ClipType::Media && (!a || a->missing);
    const bool selected = m_c->session.selection().contains(c.id);
    const QColor base = missing ? theme::kClipMissing : c.type == ClipType::Text ? theme::kClipText : onAudio ? theme::kClipAudio : theme::kClipVideo;
    const QRectF visible = r.intersected(QRectF(kHeader, 0, viewport()->width() - kHeader, viewport()->height()));
    if (visible.isEmpty()) return;

    p.save();
    p.setOpacity(dimmed ? 0.4 : 1);
    QPainterPath shape;
    const double radius = std::min(5.0, r.width() / 3);
    shape.addRoundedRect(r, radius, radius);
    p.setClipPath(shape, Qt::IntersectClip);
    p.fillRect(visible, base);

    const bool waveform = a && a->hasAudio && !missing && c.type == ClipType::Media;
    const double waveHeight = onAudio ? r.height() - kLabel - 3 : waveform ? 14 : 0;
    const QRectF pictures(r.left(), r.top() + kLabel, r.width(), r.height() - kLabel - (onAudio ? 0 : waveHeight));
    if (!onAudio && a && !missing) {
        // Tile thumbnails at their natural width; each shows the source frame at its own position.
        const auto* strip = a->kind == MediaKind::Video ? m_c->media.filmstrip(*a) : nullptr;
        const double tile = std::max(16.0, pictures.height() * a->width / std::max(1, a->height));
        const QImage still = m_c->media.thumbnail(*a);
        for (double x = r.left() + std::floor((visible.left() - r.left()) / tile) * tile; x < visible.right(); x += tile) {
            QImage img = still;
            if (strip && !strip->frames.isEmpty()) {
                const double src = double(c.sourceIn) + (x + tile / 2 - r.left()) / m_pps * kSecond * c.speed;
                const auto n = strip->frames.size();
                const auto i = std::clamp<qsizetype>(qsizetype(src / double(a->duration) * double(n)), 0, n - 1);
                if (!strip->frames[i].isNull()) img = strip->frames[i];
            }
            if (!img.isNull()) p.drawImage(QRectF(x, pictures.top(), tile, pictures.height()), img);
        }
    }
    if (waveform) {
        const QByteArray peaks = m_c->media.peaks(*a);
        const double bottom = r.bottom() - (onAudio ? 2 : 1);
        if (!onAudio) p.fillRect(QRectF(visible.left(), r.bottom() - waveHeight, visible.width(), waveHeight), QColor(0, 0, 0, 90));
        if (!peaks.isEmpty()) {
            p.setPen(Qt::NoPen);
            p.setBrush(c.muted ? theme::kTextFaint : theme::kWave);
            QPainterPath wave;
            for (double x = std::floor(visible.left() / 2) * 2; x < visible.right(); x += 2) {
                const double t0 = double(c.sourceIn) + (x - r.left()) / m_pps * kSecond * c.speed;
                const auto i0 = qsizetype(t0 / kSecond * MediaProbe::kPeaksPerSecond);
                const auto i1 = std::max(i0 + 1, qsizetype((t0 + 2 / m_pps * kSecond * c.speed) / kSecond * MediaProbe::kPeaksPerSecond));
                int peak = 0;
                for (auto i = std::max<qsizetype>(0, i0); i < i1 && i < peaks.size(); ++i) peak = std::max<int>(peak, uchar(peaks[i]));
                const double h = std::max(1.0, std::min(1.0, std::sqrt(peak / 255.0) * std::sqrt(c.volume)) * (waveHeight - 1));
                wave.addRect(QRectF(x, bottom - h, 1.4, h));
            }
            p.drawPath(wave);
        }
        // Fades as shaded corners.
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0, 0, 0, 130));
        const double top = r.bottom() - waveHeight;
        if (c.fadeIn > 0) p.drawPolygon(QPolygonF({QPointF(r.left(), top), QPointF(xAt(c.start + c.fadeIn), top), QPointF(r.left(), r.bottom())}));
        if (c.fadeOut > 0) p.drawPolygon(QPolygonF({QPointF(r.right(), top), QPointF(xAt(c.end() - c.fadeOut), top), QPointF(r.right(), r.bottom())}));
    }

    p.fillRect(QRectF(visible.left(), r.top(), visible.width(), kLabel), base.lighter(118));
    double lx = std::max(r.left(), kHeader) + 7;
    if (c.muted && c.type == ClipType::Media) {
        theme::icon("mute", QColor(255, 255, 255, 190)).paint(&p, QRectF(lx, r.top() + 2, 13, 13).toRect());
        lx += 17;
    }
    if (isCaption(c) && r.width() > 40) {
        theme::icon("caption", QColor(255, 255, 255, 190)).paint(&p, QRectF(lx, r.top() + 2, 13, 13).toRect());
        lx += 17;
    }
    if (missing) {
        theme::icon("warning", Qt::white).paint(&p, QRectF(lx, r.top() + 2, 13, 13).toRect());
        lx += 17;
    }
    QFont f = font();
    f.setPixelSize(11);
    p.setFont(f);
    p.setPen(QColor(255, 255, 255, 225));
    const double room = r.right() - lx - 6;
    if (room > 14) p.drawText(QRectF(lx, r.top(), room, kLabel), Qt::AlignVCenter, p.fontMetrics().elidedText(c.speed == 1 ? proj.clipLabel(c) : QStringLiteral("%1× · %2").arg(c.speed, 0, 'g', 3).arg(proj.clipLabel(c)), Qt::ElideRight, int(room)));

    if (locked) p.fillRect(visible, QBrush(QColor(0, 0, 0, 110), Qt::BDiagPattern));
    p.restore();

    p.setBrush(Qt::NoBrush);
    if (selected) {
        p.setPen(QPen(theme::kAccent, 2));
        p.drawRoundedRect(r.adjusted(1, 1, -1, -1), radius, radius);
        if (r.width() > 24 && !locked) { // trim handles
            p.setPen(Qt::NoPen);
            p.setBrush(theme::kAccent);
            for (const double x : {r.left() + 1, r.right() - 5}) p.drawRoundedRect(QRectF(x, r.center().y() - 9, 4, 18), 2, 2);
        }
    } else if (c.id == m_hover) {
        p.setPen(QPen(QColor(255, 255, 255, 110), 1));
        p.drawRoundedRect(r.adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);
    }
    for (int i = 0; i < c.keyframes.size(); ++i)
        if (const QRectF k = keyframeRect(c.id, i); !k.isEmpty()) {
            const bool here = std::abs(c.start + c.keyframes[i].offset - m_playhead) < frameDuration(proj.fps) / 2;
            p.setPen(QPen(QColor(0, 0, 0, 170), 1.2));
            p.setBrush(here ? theme::kAccent : QColor(255, 255, 255, selected ? 255 : 170));
            p.drawPolygon(QPolygonF({QPointF(k.center().x(), k.top()), QPointF(k.right(), k.center().y()), QPointF(k.center().x(), k.bottom()), QPointF(k.left(), k.center().y())}));
        }
    if (selected || c.id == m_hover)
        for (const auto edge : {ops::Edge::Start, ops::Edge::End})
            if (const QRectF dot = fadeHandle(c.id, edge); !dot.isEmpty()) {
                p.setPen(QPen(QColor(0, 0, 0, 170), 1.5));
                p.setBrush(Qt::white);
                p.drawEllipse(dot.adjusted(1, 1, -1, -1));
            }
}

void TimelineView::paintBlock(QPainter& p, const QString& id, bool dimmed) const
{
    const auto b = project().block(id);
    const QRectF r = blockRect(id);
    if (r.right() < kHeader || r.left() > viewport()->width()) return;
    p.save();
    p.setOpacity(dimmed ? 0.4 : 1);
    p.setPen(Qt::NoPen);
    p.setBrush(b.effect ? theme::kClipEffect : theme::kClipTransition);
    p.drawRoundedRect(r, 4, 4);
    double x = r.left() + 5;
    if (r.width() > 20) {
        theme::icon(b.effect ? "effect" : "transition", Qt::white).paint(&p, QRectF(x, r.center().y() - 6.5, 13, 13).toRect());
        x += 17;
    }
    if (const double room = r.right() - x - 8; room > 24) {
        QFont f = font();
        f.setPixelSize(11);
        p.setFont(f);
        p.setPen(QColor(255, 255, 255, 230));
        p.drawText(QRectF(x, r.top(), room, r.height()), Qt::AlignVCenter, p.fontMetrics().elidedText(blockName(b), Qt::ElideRight, int(room)));
    }
    p.restore();
    p.setBrush(Qt::NoBrush);
    if (id == m_c->session.selectedBlock()) {
        p.setPen(QPen(theme::kAccent, 2));
        p.drawRoundedRect(r.adjusted(1, 1, -1, -1), 4, 4);
        p.setPen(Qt::NoPen);
        p.setBrush(theme::kAccent);
        if (r.width() > 24)
            for (const double hx : {r.left() + 1, r.right() - 5}) p.drawRoundedRect(QRectF(hx, r.center().y() - 6, 4, 12), 2, 2);
    } else if (m_hover == id) {
        p.setPen(QPen(QColor(255, 255, 255, 110), 1));
        p.drawRoundedRect(r.adjusted(0.5, 0.5, -0.5, -0.5), 4, 4);
    }
}

void TimelineView::paintEvent(QPaintEvent*)
{
    QPainter p(viewport());
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    const auto& proj = project();
    const QRectF lanes(kHeader, kRuler, viewport()->width() - kHeader, viewport()->height() - kRuler);

    p.save();
    p.setClipRect(QRectF(0, kRuler, viewport()->width(), viewport()->height() - kRuler));
    for (int i = 0; i < proj.tracks.size(); ++i) {
        const QRectF r = trackRect(i);
        p.fillRect(r, QColor(0x20, 0x21, 0x26));
        paintHeader(p, i);
        for (const bool effects : {true, false}) {
            if (!hasBlocks(i, effects)) continue;
            const QRectF row(kHeader, blockRowTop(i, effects), r.width(), kBlockRow);
            p.fillRect(row, QColor(0x1d, 0x1e, 0x22));
            theme::icon(effects ? "effect" : "transition", theme::kTextFaint).paint(&p, QRectF(10, row.center().y() - 6, 12, 12).toRect());
            QFont f = font();
            f.setPixelSize(11);
            p.setFont(f);
            p.setPen(theme::kTextFaint);
            p.drawText(QRectF(27, row.top(), kHeader - 30, row.height()), Qt::AlignVCenter, effects ? "Effects" : "Transitions");
        }
    }
    p.setClipRect(lanes, Qt::IntersectClip);
    for (int i = 0; i < proj.tracks.size(); ++i) {
        const auto& t = proj.tracks[i];
        const bool dimmed = t.kind == TrackKind::Video ? t.hidden : t.muted;
        for (const auto& c : t.clips) paintClip(p, c, clipRect(c.id), t.locked, dimmed);
        for (const auto& c : t.clips) {
            for (const auto& tr : c.transitions) paintBlock(p, tr.id, dimmed);
            for (const auto& e : c.effects) paintBlock(p, e.id, dimmed);
        }
    }
    for (const auto& s : m_c->marked()) {
        const QRectF r(xAt(s.start), kRuler, std::max(1.0, xAt(s.end) - xAt(s.start)), lanes.height());
        p.fillRect(r, QColor(0xff, 0x45, 0x45, 90));
    }
    if (proj.isEmpty() && !m_ghost) {
        p.setPen(theme::kTextFaint);
        QFont f = font();
        p.setFont(f);
        for (int i = 0; i < proj.tracks.size(); ++i)
            p.drawText(trackRect(i).adjusted(14, 0, 0, 0), Qt::AlignVCenter, proj.tracks[i].kind == TrackKind::Video ? "Drag video, images or text here" : "Drag music and sound here");
    }
    if (m_ghost && (m_ghost->transition || m_ghost->effect)) {
        // Where the block will be: in its row, or over the clips if the track has no such row yet.
        const QRectF lane = trackRect(m_ghost->track);
        const double x0 = xAt(m_ghost->start), x1 = xAt(m_ghost->start + m_ghost->duration), y = blockRowTop(m_ghost->track, m_ghost->effect);
        p.setPen(QPen(theme::kAccent, 1.5));
        p.setBrush(QColor(0xff, 0x7a, 0x47, 110));
        p.drawRoundedRect(QRectF(x0, y, std::max(12.0, x1 - x0), kBlockRow), 4, 4);
        p.fillRect(QRectF(x0, y + kBlockRow, std::max(12.0, x1 - x0), lane.bottom() - y - kBlockRow), QColor(0xff, 0x7a, 0x47, 45));
    } else if (m_ghost) {
        QRectF lane;
        if (m_ghost->track >= 0) lane = trackRect(m_ghost->track);
        else if (m_ghost->kind == TrackKind::Video) lane = trackRect(0).translated(0, -trackRect(0).height() / 2 - 6);
        else lane = trackRect(int(proj.tracks.size()) - 1).translated(0, kAudioHeight / 2 + 6);
        const QRectF r(xAt(m_ghost->start), lane.top(), std::max(4.0, double(m_ghost->duration) / kSecond * m_pps), lane.height());
        p.setPen(QPen(theme::kAccent, 1.5, m_ghost->track < 0 ? Qt::DashLine : Qt::SolidLine));
        p.setBrush(QColor(0xff, 0x7a, 0x47, 60));
        p.drawRoundedRect(r, 5, 5);
        if (m_ghost->track < 0) {
            p.setPen(theme::kText);
            p.drawText(r.adjusted(8, 0, 0, 0), Qt::AlignVCenter, "New track");
        }
    }
    if (m_drag == Drag::Marquee) {
        p.setPen(QPen(theme::kAccent, 1));
        p.setBrush(QColor(0xff, 0x7a, 0x47, 35));
        p.drawRect(QRectF(m_press, m_last).normalized());
    }
    if (m_snapLine) {
        const double x = std::round(xAt(*m_snapLine)) + 0.5;
        p.setPen(QPen(theme::kWarning, 1, Qt::DashLine));
        p.drawLine(QPointF(x, kRuler), QPointF(x, viewport()->height()));
    }
    p.restore();

    paintRuler(p);
    p.setPen(theme::kLine);
    p.drawLine(QPointF(kHeader - 0.5, 0), QPointF(kHeader - 0.5, viewport()->height()));
    const double x = std::round(xAt(m_playhead)) + 0.5;
    if (x >= kHeader - 1 && x <= viewport()->width()) {
        p.setPen(QPen(Qt::white, 1.4));
        p.drawLine(QPointF(x, 10), QPointF(x, viewport()->height()));
        p.setPen(Qt::NoPen);
        p.setBrush(Qt::white);
        p.drawPolygon(QPolygonF({QPointF(x - 6, 5), QPointF(x + 6, 5), QPointF(x + 6, 12), QPointF(x, 18), QPointF(x - 6, 12)}));
    }
}

// ---- mouse ----

void TimelineView::updateCursor(const Hit& h)
{
    const bool locked = h.track >= 0 && project().tracks[h.track].locked;
    Qt::CursorShape s = Qt::ArrowCursor;
    if (!locked && (h.part == Part::StartEdge || h.part == Part::EndEdge || h.part == Part::FadeIn || h.part == Part::FadeOut || h.part == Part::Keyframe || h.part == Part::BlockStart || h.part == Part::BlockEnd)) s = Qt::SizeHorCursor;
    else if (h.part == Part::Header && h.button >= 0) s = Qt::PointingHandCursor;
    viewport()->setCursor(s);
}

void TimelineView::mousePressEvent(QMouseEvent* e)
{
    if (e->button() == Qt::RightButton || m_drag != Drag::None) return;
    m_press = m_last = e->position();
    m_pressTime = timeAt(m_press.x());
    m_pressHit = hitTest(m_press);
    m_collapseSelection = false;
    auto& s = m_c->session;
    const bool toggle = e->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier);

    switch (m_pressHit.part) {
    case Part::Ruler:
        m_drag = Drag::Scrub;
        m_c->engine.pause();
        dragTo(m_press, e->modifiers());
        break;
    case Part::Header:
        if (m_pressHit.button >= 0) {
            static constexpr const char* names[] = {"Mute track", "Hide track", "Lock track"};
            s.edit(names[m_pressHit.button], [&](Project& p) {
                auto& t = p.tracks[m_pressHit.track];
                bool& flag = m_pressHit.button == 0 ? t.muted : m_pressHit.button == 1 ? t.hidden : t.locked;
                flag = !flag;
                return true;
            });
        }
        return;
    case Part::Body:
    case Part::StartEdge:
    case Part::EndEdge:
    case Part::FadeIn:
    case Part::FadeOut:
    case Part::Keyframe: {
        auto sel = s.selection();
        if (toggle) {
            if (!sel.remove(m_pressHit.clip)) sel.insert(m_pressHit.clip);
            s.select(sel);
        } else if (sel.contains(m_pressHit.clip)) {
            m_collapseSelection = sel.size() > 1;
        } else {
            s.select({m_pressHit.clip});
        }
        if (project().tracks[m_pressHit.track].locked || !s.selection().contains(m_pressHit.clip)) return;
        m_base = project();
        m_drag = m_pressHit.part == Part::StartEdge ? Drag::TrimStart
            : m_pressHit.part == Part::EndEdge      ? Drag::TrimEnd
            : m_pressHit.part == Part::FadeIn       ? Drag::FadeIn
            : m_pressHit.part == Part::FadeOut      ? Drag::FadeOut
            : m_pressHit.part == Part::Keyframe     ? Drag::Keyframe
                                                    : Drag::Press;
        if (m_drag == Drag::Keyframe) { // show it
            const auto* c = m_base.clip(m_pressHit.clip);
            m_c->engine.pause();
            m_c->engine.seek(c->start + c->keyframes[m_pressHit.keyframe].offset);
        }
        break;
    }
    case Part::Block:
    case Part::BlockStart:
    case Part::BlockEnd:
        s.selectBlock(m_pressHit.block);
        if (project().tracks[m_pressHit.track].locked) return;
        m_base = project();
        m_drag = m_pressHit.part == Part::Block ? Drag::BlockPress : m_pressHit.part == Part::BlockStart ? Drag::BlockTrimStart : Drag::BlockTrimEnd;
        break;
    case Part::Lane:
    case Part::None:
        if (m_press.x() < kHeader) return;
        m_marqueeBase = toggle ? s.selection() : QSet<QString>{};
        s.select(m_marqueeBase);
        m_drag = Drag::Marquee;
        break;
    }
    if (m_drag != Drag::None) m_autoScroll.start();
}

void TimelineView::dragTo(QPointF pos, Qt::KeyboardModifiers mods)
{
    m_last = pos;
    const bool snapping = m_c->snapping() && !(mods & Qt::AltModifier);
    const auto snapped = [&](TimeUs t, const QSet<QString>& ignore, bool playhead) {
        m_snapLine.reset();
        if (snapping)
            if (const auto s = ops::snap(t, ops::snapPoints(m_base, ignore, playhead ? m_playhead : -1), snapThreshold())) {
                m_snapLine = s;
                return *s;
            }
        return t;
    };
    auto& s = m_c->session;
    switch (m_drag) {
    case Drag::Scrub: {
        TimeUs t = std::max<TimeUs>(0, timeAt(pos.x()));
        if (snapping)
            if (const auto k = ops::snap(t, ops::snapPoints(project(), {}, -1), snapThreshold() / 2)) t = *k;
        m_c->engine.seek(std::min(t, std::max(project().duration(), TimeUs(0))));
        break;
    }
    case Drag::Press:
        if ((pos - m_press).manhattanLength() < 5) return;
        m_drag = Drag::Move;
        m_collapseSelection = false;
        [[fallthrough]];
    case Drag::Move: {
        const auto ids = s.selection();
        TimeUs delta = timeAt(pos.x()) - m_pressTime;
        m_snapLine.reset();
        if (snapping) { // whichever moving edge is closest to something wins
            const auto points = ops::snapPoints(m_base, ids, m_playhead);
            TimeUs best = snapThreshold() + 1;
            for (const auto& id : ids)
                if (const auto* c = m_base.clip(id))
                    for (const TimeUs edge : {c->start + delta, c->end() + delta})
                        if (const auto k = ops::snap(edge, points, snapThreshold()); k && std::abs(*k - edge) < std::abs(best)) {
                            best = *k - edge;
                            m_snapLine = k;
                        }
            if (m_snapLine) delta += best;
        }
        Project next = m_base;
        // Track geometry must come from the base project: the preview may have added a track.
        s.previewEdit(Project(m_base));
        const int target = trackAtY(pos.y());
        const auto kind = m_base.tracks[m_pressHit.track].kind;
        const bool above = pos.y() < trackRect(0).top() - kGap, below = pos.y() > trackRect(int(m_base.tracks.size()) - 1).bottom() + kGap;
        if (ids.size() == 1 && ((above && kind == TrackKind::Video) || (below && kind == TrackKind::Audio)) && m_base.tracks[m_pressHit.track].clips.size() > 1) {
            const auto* c = m_base.clip(m_pressHit.clip);
            if (c && ops::moveClipToNewTrack(next, m_pressHit.clip, c->start + delta)) s.previewEdit(std::move(next));
        } else if (ops::moveClips(next, ids, delta, target >= 0 ? target - m_pressHit.track : 0)) {
            s.previewEdit(std::move(next));
        }
        break;
    }
    case Drag::TrimStart:
    case Drag::TrimEnd: {
        const auto edge = m_drag == Drag::TrimStart ? ops::Edge::Start : ops::Edge::End;
        const auto* c = m_base.clip(m_pressHit.clip);
        if (!c) return;
        const TimeUs origin = edge == ops::Edge::Start ? c->start : c->end();
        const TimeUs t = snapped(origin + timeAt(pos.x()) - m_pressTime, {c->id}, true);
        Project next = m_base;
        ops::trimClip(next, c->id, edge, t);
        s.previewEdit(std::move(next));
        const auto* now = project().clip(m_pressHit.clip);
        QToolTip::showText(viewport()->mapToGlobal(pos.toPoint() + QPoint(12, 16)), formatTimecode(now->duration, project().fps), viewport());
        break;
    }
    case Drag::FadeIn:
    case Drag::FadeOut: {
        const bool in = m_drag == Drag::FadeIn;
        const auto* c = m_base.clip(m_pressHit.clip);
        if (!c || (!s.isPreviewing() && std::abs(pos.x() - m_press.x()) < 3)) return;
        // Measured from the clip's edge. The last few pixels, where the handle rests when there is no fade, mean none.
        const double pixels = in ? pos.x() - xAt(c->start) : xAt(c->end()) - pos.x();
        Project next = m_base;
        ops::setFade(next, c->id, in ? ops::Edge::Start : ops::Edge::End, pixels <= kFadeInset ? 0 : TimeUs(pixels / m_pps * kSecond));
        s.previewEdit(std::move(next));
        const auto* now = project().clip(m_pressHit.clip);
        QToolTip::showText(viewport()->mapToGlobal(pos.toPoint() + QPoint(12, 16)), QStringLiteral("%1 %2 s").arg(in ? "Fade in" : "Fade out").arg(double(in ? now->fadeIn : now->fadeOut) / kSecond, 0, 'f', 2), viewport());
        break;
    }
    case Drag::Keyframe: {
        const auto* c = m_base.clip(m_pressHit.clip);
        if (!c || (!s.isPreviewing() && std::abs(pos.x() - m_press.x()) < 3)) return;
        const TimeUs origin = c->start + c->keyframes[m_pressHit.keyframe].offset;
        Project next = m_base;
        moveKeyframe(*next.clip(c->id), m_pressHit.keyframe, origin + timeAt(pos.x()) - m_pressTime, next.fps);
        s.previewEdit(std::move(next));
        const auto* now = project().clip(m_pressHit.clip);
        m_c->engine.seek(now->start + now->keyframes[m_pressHit.keyframe].offset);
        QToolTip::showText(viewport()->mapToGlobal(pos.toPoint() + QPoint(12, 16)), formatTimecode(m_c->playhead(), project().fps), viewport());
        break;
    }
    case Drag::BlockPress:
        if ((pos - m_press).manhattanLength() < 5) return;
        m_drag = Drag::BlockMove;
        [[fallthrough]];
    case Drag::BlockMove: {
        const auto b = m_base.block(m_pressHit.block);
        if (!b) return;
        TimeUs start = b.start + timeAt(pos.x()) - m_pressTime;
        m_snapLine.reset();
        if (snapping) { // its start, middle or end, whichever is closest to a cut or the playhead
            const auto points = ops::snapPoints(m_base, {}, m_playhead);
            TimeUs best = snapThreshold() + 1;
            for (const TimeUs at : {start, start + b.duration / 2, start + b.duration})
                if (const auto k = ops::snap(at, points, snapThreshold()); k && std::abs(*k - at) < std::abs(best)) {
                    best = *k - at;
                    m_snapLine = k;
                }
            if (m_snapLine) start += best;
        }
        Project next = m_base;
        ops::moveBlock(next, m_pressHit.block, start);
        s.previewEdit(std::move(next));
        if (const auto now = project().block(m_pressHit.block))
            QToolTip::showText(viewport()->mapToGlobal(pos.toPoint() + QPoint(12, 16)), formatTimecode(now.start, project().fps), viewport());
        break;
    }
    case Drag::BlockTrimStart:
    case Drag::BlockTrimEnd: {
        const auto b = m_base.block(m_pressHit.block);
        if (!b) return;
        const auto edge = m_drag == Drag::BlockTrimStart ? ops::Edge::Start : ops::Edge::End;
        const TimeUs origin = edge == ops::Edge::End ? b.end() : b.start;
        const TimeUs t = snapped(origin + timeAt(pos.x()) - m_pressTime, {}, true);
        Project next = m_base;
        ops::trimBlock(next, m_pressHit.block, edge, t);
        s.previewEdit(std::move(next));
        if (const auto now = project().block(m_pressHit.block))
            QToolTip::showText(viewport()->mapToGlobal(pos.toPoint() + QPoint(12, 16)), formatTimecode(now.duration, project().fps), viewport());
        break;
    }
    case Drag::Marquee: {
        const QRectF area = QRectF(m_press, pos).normalized();
        auto sel = m_marqueeBase;
        for (const auto& t : project().tracks)
            for (const auto& c : t.clips)
                if (clipRect(c.id).intersects(area)) sel.insert(c.id);
        s.select(sel);
        break;
    }
    case Drag::None: break;
    }
    viewport()->update();
}

void TimelineView::mouseMoveEvent(QMouseEvent* e)
{
    if (m_drag != Drag::None) {
        dragTo(e->position(), e->modifiers());
        return;
    }
    const Hit h = hitTest(e->position());
    updateCursor(h);
    const QString over = h.block.isEmpty() ? h.clip : h.block;
    if (over != m_hover || h.part == Part::Header) {
        m_hover = over;
        viewport()->update();
    }
}

void TimelineView::mouseReleaseEvent(QMouseEvent* e)
{
    if (e->button() != Qt::LeftButton || m_drag == Drag::None) return;
    const Drag d = std::exchange(m_drag, Drag::None);
    m_autoScroll.stop();
    m_snapLine.reset();
    auto& s = m_c->session;
    const bool effect = project().block(m_pressHit.block).effect;
    if (d == Drag::Move) s.commitPreview("Move");
    else if (d == Drag::TrimStart || d == Drag::TrimEnd) s.commitPreview("Trim");
    else if (d == Drag::FadeIn || d == Drag::FadeOut) s.commitPreview(d == Drag::FadeIn ? "Fade in" : "Fade out");
    else if (d == Drag::Keyframe) s.commitPreview("Move keyframe");
    else if (d == Drag::BlockMove) s.commitPreview(effect ? "Move effect" : "Move transition");
    else if (d == Drag::BlockTrimStart || d == Drag::BlockTrimEnd) s.commitPreview(effect ? "Effect length" : "Transition length");
    else if (d == Drag::Press && m_collapseSelection) s.select({m_pressHit.clip});
    else if (d == Drag::Marquee && (m_last - m_press).manhattanLength() < 5) m_c->engine.seek(std::min(std::max<TimeUs>(0, m_pressTime), project().duration())); // plain click on empty space
    updateScrollBars();
    updateCursor(hitTest(e->position()));
    viewport()->update();
}

void TimelineView::cancelDrag()
{
    m_drag = Drag::None;
    m_autoScroll.stop();
    m_snapLine.reset();
    m_c->session.cancelPreview();
    viewport()->update();
}

void TimelineView::keyPressEvent(QKeyEvent* e)
{
    if (e->key() == Qt::Key_Escape && m_drag != Drag::None) cancelDrag();
    else QAbstractScrollArea::keyPressEvent(e);
}

void TimelineView::mouseDoubleClickEvent(QMouseEvent* e)
{
    const Hit h = hitTest(e->position());
    if (const auto* c = project().clip(h.clip); c && c->type == ClipType::Text) {
        // Bring the playhead over the text, so what is being typed is visible.
        if (m_playhead < c->start || m_playhead >= c->end()) m_c->engine.seek(c->start);
        emit m_c->editTextRequested();
    } else {
        mousePressEvent(e);
    }
}

void TimelineView::wheelEvent(QWheelEvent* e)
{
    const QPoint d = e->angleDelta();
    if (e->modifiers() & Qt::ControlModifier) {
        setPixelsPerSecond(m_pps * std::pow(1.0015, d.y()), e->position().x());
    } else if (e->modifiers() & (Qt::ShiftModifier | Qt::AltModifier) || std::abs(d.x()) > std::abs(d.y()) || verticalScrollBar()->maximum() == 0) {
        const int amount = std::abs(d.x()) > std::abs(d.y()) ? d.x() : d.y();
        horizontalScrollBar()->setValue(horizontalScrollBar()->value() - amount);
    } else {
        verticalScrollBar()->setValue(verticalScrollBar()->value() - d.y() / 2);
    }
    viewport()->update();
    e->accept();
}

bool TimelineView::event(QEvent* e)
{
    // While dragging, Escape cancels the drag; otherwise it is the "Deselect" shortcut.
    if (e->type() == QEvent::ShortcutOverride && m_drag != Drag::None && static_cast<QKeyEvent*>(e)->key() == Qt::Key_Escape) {
        e->accept();
        return true;
    }
    return QAbstractScrollArea::event(e);
}

bool TimelineView::viewportEvent(QEvent* e)
{
    if (e->type() == QEvent::ToolTip) {
        const auto* he = static_cast<QHelpEvent*>(e);
        const Hit h = hitTest(he->pos());
        QString tip;
        if (h.part == Part::Header && h.button >= 0) {
            const auto& t = project().tracks[h.track];
            tip = h.button == 0 ? (t.muted ? "Unmute track" : "Mute track") : h.button == 1 ? (t.hidden ? "Show track" : "Hide track") : t.locked ? "Unlock track" : "Lock track";
        } else if (h.part == Part::Ruler) {
            tip = "Click or drag to move the playhead";
        } else if (h.part == Part::BlockStart || h.part == Part::BlockEnd) {
            tip = project().block(h.block).effect ? "Drag to change how long the effect lasts" : "Drag to change the transition length";
        } else if (h.part == Part::FadeIn || h.part == Part::FadeOut) {
            tip = h.part == Part::FadeIn ? "Drag to fade the sound in" : "Drag to fade the sound out";
        } else if (h.part == Part::Keyframe) {
            tip = "Keyframe. Click to go to it, drag to move it, right-click to remove it.";
        } else if (const auto b = project().block(h.block)) {
            tip = QStringLiteral("<b>%1</b> (%2 s)<br>Drag it to any time over the clips, or press Delete to remove it").arg(blockName(b)).arg(double(b.duration) / kSecond, 0, 'f', 2);
        } else if (const auto* c = project().clip(h.clip)) {
            tip = QStringLiteral("<b>%1</b><br>%2 to %3 (%4 s)").arg(project().clipLabel(*c).toHtmlEscaped(), formatTimecode(c->start, project().fps), formatTimecode(c->end(), project().fps))
                      .arg(double(c->duration) / kSecond, 0, 'f', 2);
        }
        if (tip.isEmpty()) QToolTip::hideText();
        else QToolTip::showText(he->globalPos(), tip, viewport());
        return true;
    }
    if (e->type() == QEvent::Leave && !m_hover.isEmpty()) {
        m_hover.clear();
        viewport()->update();
    }
    return QAbstractScrollArea::viewportEvent(e);
}

void TimelineView::contextMenuEvent(QContextMenuEvent* e)
{
    if (m_drag != Drag::None) return;
    const Hit h = hitTest(e->pos());
    auto& A = m_c->actions;
    QMenu menu(this);
    if (const auto* tr = project().transition(h.block)) {
        m_c->session.selectBlock(h.block);
        const bool locked = project().tracks[h.track].locked;
        for (const auto& group : transitionGroups()) {
            auto* sub = menu.addMenu(group.name);
            sub->setEnabled(!locked);
            for (const auto type : group.types) {
                auto* a = sub->addAction(transitionName(type), this, [this, type, id = h.block] { m_c->setTransitionType(id, type); });
                a->setCheckable(true);
                a->setChecked(tr->type == type);
            }
        }
        menu.addSeparator();
        menu.addAction(theme::icon("delete"), "Remove transition", A.remove, &QAction::trigger)->setEnabled(!locked);
    } else if (const auto b = project().block(h.block)) {
        m_c->session.selectBlock(h.block);
        const bool locked = project().tracks[h.track].locked;
        QMenu* sub = nullptr;
        for (const auto& info : effectInfos()) {
            if (!sub || sub->title() != info.category) {
                sub = menu.addMenu(info.category);
                sub->setEnabled(!locked);
            }
            auto* a = sub->addAction(info.name, this, [this, type = info.type, id = h.block] { m_c->setEffectType(id, type); });
            a->setCheckable(true);
            a->setChecked(b.effect->type == info.type);
        }
        menu.addSeparator();
        menu.addAction(theme::icon("delete"), "Remove effect", A.remove, &QAction::trigger)->setEnabled(!locked);
    } else if (!h.clip.isEmpty()) {
        if (!m_c->session.selection().contains(h.clip)) m_c->session.select({h.clip});
        if (h.part == Part::Keyframe) {
            menu.addAction(theme::icon("delete"), "Remove keyframe", this, [this, h] { m_c->session.edit("Remove keyframe", [&](Project& p) { return removeKeyframe(*p.clip(h.clip), h.keyframe); }); })
                ->setEnabled(!project().tracks[h.track].locked);
            menu.addSeparator();
        }
        for (auto* a : {A.split, A.trimLeft, A.trimRight}) menu.addAction(a);
        menu.addSeparator();
        for (auto* a : {A.cut, A.copy, A.paste, A.duplicate}) menu.addAction(a);
        menu.addSeparator();
        menu.addAction(A.detachAudio);
        const auto* c = project().clip(h.clip);
        if (m_c->hasSpeed(*c)) {
            auto* speeds = menu.addMenu(theme::icon("speed"), "Speed");
            for (const double s : {0.25, 0.5, 0.75, 1.0, 1.25, 1.5, 2.0, 4.0, 8.0}) {
                auto* a = speeds->addAction(s == 1 ? QStringLiteral("Normal") : QStringLiteral("%1×").arg(s), this, [this, s] { m_c->setSpeed(s); });
                a->setCheckable(true);
                a->setChecked(c->speed == s);
            }
            speeds->setEnabled(!project().tracks[h.track].locked);
        }
        if (clipHasAudio(project(), *c)) {
            menu.addAction(theme::icon("mute"), c->muted ? "Unmute clip" : "Mute clip", this, [this, id = c->id] {
                m_c->session.edit("Mute clip", [&](Project& p) { p.clip(id)->muted = !p.clip(id)->muted; return true; });
            });
            menu.addAction(A.normalize);
            menu.addAction(A.removeSilence);
        }
        menu.addSeparator();
        menu.addAction(A.remove);
        menu.addAction(A.rippleDelete);
    } else {
        menu.addAction(A.paste);
        menu.addAction(A.selectAll);
        menu.addSeparator();
        menu.addAction(A.addVideoTrack);
        menu.addAction(A.addAudioTrack);
        if (h.track >= 0) {
            const auto& t = project().tracks[h.track];
            auto* remove = menu.addAction(theme::icon("delete"), QStringLiteral("Remove track %1").arg(project().trackLabel(h.track)), this,
                                          [this, id = t.id] { m_c->session.edit("Remove track", [&](Project& p) { return ops::removeTrack(p, id); }); });
            remove->setEnabled(!t.locked && project().trackCount(t.kind) > 1);
        }
    }
    menu.exec(e->globalPos());
}

// ---- drag and drop from the media bin, side panel and Explorer ----

std::optional<TimelineView::DropGhost> TimelineView::ghostFor(const QMimeData* m, QPointF pos) const
{
    DropGhost g;
    if (m->hasFormat(mime::kEffect)) {
        const Hit h = hitTest(pos);
        if (h.track < 0 || pos.x() < kHeader || project().tracks[h.track].kind != TrackKind::Video || project().tracks[h.track].locked) return std::nullopt;
        g.effect = true;
        g.track = h.track;
        g.start = std::max<TimeUs>(0, timeAt(pos.x()));
        Block b = effectAt(project().tracks[h.track], g.start);
        Project trial = project();
        if (b) {
            g.replaces = b.effect->id;
        } else {
            if (m_c->snapping())
                if (const auto s = ops::snap(g.start, ops::snapPoints(project(), {}, m_playhead), snapThreshold())) g.start = *s;
            // Try it, to show the place it will really get.
            b = trial.block(ops::addEffect(trial, h.track, effectInfos().first().type, g.start));
            if (!b) return std::nullopt;
        }
        g.start = b.start;
        g.duration = b.duration;
        return g;
    }
    if (m->hasFormat(mime::kTransition)) {
        const Hit h = hitTest(pos);
        if (h.track < 0 || pos.x() < kHeader || project().tracks[h.track].kind != TrackKind::Video || project().tracks[h.track].locked) return std::nullopt;
        g.transition = true;
        g.track = h.track;
        const Clip* c = nullptr;
        if (const auto* tr = project().transition(h.block, &c)) {
            g.replaces = tr->id;
            g.start = c->start + tr->offset;
            g.duration = tr->duration;
            return g;
        }
        // Anywhere over the clips, with a wide pull towards cuts, where most transitions belong.
        g.start = timeAt(pos.x()) - ops::kDefaultTransition / 2;
        double nearest = 28;
        const auto& clips = project().tracks[h.track].clips;
        for (int i = 0; i < clips.size() && m_c->snapping(); ++i) {
            if (const double d = std::abs(pos.x() - xAt(clips[i].start)); d < nearest) {
                nearest = d;
                g.start = clips[i].start;
            }
            if (const double d = std::abs(pos.x() - xAt(clips[i].end())); d < nearest && !ops::nextAdjacent(project().tracks[h.track], i)) {
                nearest = d;
                g.start = clips[i].end() - ops::kDefaultTransition;
            }
        }
        // Try it, to show the place it will really get.
        Project trial = project();
        const auto* tr = trial.transition(ops::addTransition(trial, h.track, TransitionType::Dissolve, g.start), &c);
        if (!tr) return std::nullopt;
        g.start = c->start + tr->offset;
        g.duration = tr->duration;
        return g;
    }
    if (m->hasFormat(mime::kAsset)) {
        const auto* a = project().asset(QString::fromUtf8(m->data(mime::kAsset)).section('\n', 0, 0));
        if (!a) return std::nullopt;
        g.kind = ops::trackKindFor(*a);
        g.duration = ops::makeAssetClip(project(), *a).duration;
    } else if (m->hasFormat(mime::kSound)) {
        const auto* s = SoundLibrary::find(QString::fromUtf8(m->data(mime::kSound)));
        if (!s) return std::nullopt;
        g.kind = TrackKind::Audio;
        g.duration = s->duration;
    } else if (m->hasFormat(mime::kSticker)) {
        if (!StickerLibrary::find(QString::fromUtf8(m->data(mime::kSticker)))) return std::nullopt;
        g.duration = ops::kDefaultStillDuration;
    } else if (m->hasFormat(mime::kFilter)) {
        const Hit h = hitTest(pos);
        const auto* c = project().clip(h.clip);
        if (!c || c->type != ClipType::Media || project().tracks[h.track].kind != TrackKind::Video || project().tracks[h.track].locked) return std::nullopt;
        g.replaces = c->id;
        g.track = h.track;
        g.start = c->start;
        g.duration = c->duration;
        return g;
    } else if (m->hasFormat(mime::kText)) {
        g.duration = 3 * kSecond;
    } else if (m->hasFormat(mime::kCaption)) {
        const Hit h = hitTest(pos);
        if (const auto* c = project().clip(h.clip); c && isCaption(*c) && !project().tracks[h.track].locked) {
            g.replaces = c->id;
            g.track = h.track;
            g.start = c->start;
            g.duration = c->duration;
            return g;
        }
        g.duration = 3 * kSecond;
    } else if (m->hasUrls()) {
        const QString suffix = QFileInfo(m->urls().first().toLocalFile()).suffix().toLower();
        g.kind = MediaProbe::audioExtensions().contains(suffix) ? TrackKind::Audio : TrackKind::Video;
        g.duration = 3 * kSecond; // unknown until imported
    } else {
        return std::nullopt;
    }
    g.start = std::max<TimeUs>(0, timeAt(pos.x()));
    if (m_c->snapping()) {
        const auto points = ops::snapPoints(project(), {}, m_playhead);
        if (const auto s = ops::snap(g.start, points, snapThreshold())) g.start = *s;
        else if (const auto e = ops::snap(g.start + g.duration, points, snapThreshold()); e && *e >= g.duration) g.start = *e - g.duration;
    }
    // Over a track of the other kind, use the nearest one that fits; outside all tracks, make a new one.
    const int over = trackAtY(pos.y());
    if (over >= 0) {
        const int video = project().trackCount(TrackKind::Video);
        g.track = project().tracks[over].kind == g.kind ? over : g.kind == TrackKind::Video ? video - 1 : video;
        // A sticker or caption dropped on a clip goes over it, not behind the last one.
        if ((m->hasFormat(mime::kSticker) || m->hasFormat(mime::kCaption)) && !ops::isFree(project().tracks[g.track], g.start, g.start + g.duration)) g.track = ops::overlayTrack(project(), g.start, g.start + g.duration);
        if (g.track < 0 || project().tracks[g.track].locked) g.track = -1;
        else g.start = ops::nearestFreeStart(project().tracks[g.track], g.start, g.duration);
    }
    return g;
}

void TimelineView::dragEnterEvent(QDragEnterEvent* e) { dragMoveEvent(e); }

void TimelineView::dragMoveEvent(QDragMoveEvent* e)
{
    m_ghost = ghostFor(e->mimeData(), e->position());
    viewport()->update();
    e->setDropAction(Qt::CopyAction);
    // Stay in the drag over places that do not accept it, so moving on to a valid clip works.
    e->setAccepted(m_ghost.has_value() || e->mimeData()->hasFormat(mime::kTransition) || e->mimeData()->hasFormat(mime::kEffect) || e->mimeData()->hasFormat(mime::kFilter));
}

void TimelineView::dragLeaveEvent(QDragLeaveEvent*)
{
    m_ghost.reset();
    viewport()->update();
}

void TimelineView::dropEvent(QDropEvent* e)
{
    const auto g = std::exchange(m_ghost, std::nullopt);
    viewport()->update();
    if (!g) return;
    e->setDropAction(Qt::CopyAction);
    e->accept();
    const auto* m = e->mimeData();
    if (g->effect) {
        const auto type = EffectType(m->data(mime::kEffect).toInt());
        if (g->replaces.isEmpty()) m_c->placeEffect(type, g->track, g->start);
        else m_c->setEffectType(g->replaces, type);
        setFocus();
        return;
    }
    if (g->transition) {
        const auto type = TransitionType(std::clamp(m->data(mime::kTransition).toInt(), 1, kTransitionCount - 1));
        if (g->replaces.isEmpty()) m_c->placeTransition(type, g->track, g->start);
        else m_c->setTransitionType(g->replaces, type);
        return;
    }
    const Controller::Placement where{.trackId = g->track >= 0 ? project().tracks[g->track].id : QString(), .start = g->start};
    if (m->hasFormat(mime::kFilter)) {
        m_c->setFilter({g->replaces}, filterInfos().value(m->data(mime::kFilter).toInt()).id);
    } else if (m->hasFormat(mime::kText)) {
        m_c->addTextClip(m->data(mime::kText).toInt(), where);
    } else if (m->hasFormat(mime::kCaption)) {
        const int style = m->data(mime::kCaption).toInt();
        if (g->replaces.isEmpty()) m_c->addCaption(style, where);
        else m_c->setCaptionStyle({g->replaces}, style);
    } else if (m->hasFormat(mime::kSound)) {
        m_c->addSound(QString::fromUtf8(m->data(mime::kSound)), where);
    } else if (m->hasFormat(mime::kSticker)) {
        m_c->addSticker(QString::fromUtf8(m->data(mime::kSticker)), where);
    } else if (m->hasFormat(mime::kAsset)) {
        // Several files dropped together line up one after another.
        auto next = where;
        for (const auto& id : QString::fromUtf8(m->data(mime::kAsset)).split('\n')) {
            m_c->placeAsset(id, next);
            if (const auto* c = m_c->selectedClip()) {
                next.start = c->end();
                next.trackId = project().tracks[project().trackIndexOfClip(c->id)].id;
            }
        }
    } else {
        QStringList files;
        for (const auto& u : m->urls())
            if (u.isLocalFile()) files.append(u.toLocalFile());
        m_c->importFiles(files, where);
    }
    setFocus();
}

} // namespace fw
