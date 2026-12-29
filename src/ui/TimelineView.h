#pragma once

#include "ui/Controller.h"

#include <QAbstractScrollArea>
#include <QMimeData>
#include <QTimer>
#include <optional>

namespace fw {

/// The multitrack timeline: painting and direct manipulation. Edits go through ops:: and the session.
class TimelineView : public QAbstractScrollArea {
    Q_OBJECT
public:
    explicit TimelineView(Controller* c, QWidget* parent = nullptr);

    [[nodiscard]] double pixelsPerSecond() const { return m_pps; }
    void setPixelsPerSecond(double pps, std::optional<double> anchorX = std::nullopt);
    void zoomBy(double factor) { setPixelsPerSecond(m_pps * factor); }
    void zoomToFit();
    static constexpr double kMinPps = 2, kMaxPps = 900;

    /// Geometry, public for tests. All in viewport coordinates.
    [[nodiscard]] double xAt(TimeUs t) const;
    [[nodiscard]] TimeUs timeAt(double x) const;
    [[nodiscard]] QRectF clipRect(const QString& clipId) const;
    [[nodiscard]] QRectF trackRect(int index) const;
    /// Block of a transition, in the row above its track.
    [[nodiscard]] QRectF transitionRect(const QString& id) const;
    [[nodiscard]] QRectF headerButton(int track, int button) const; ///< 0 mute, 1 hide (video), 2 lock
    /// Dot that sets the length of a sound's fade. Empty if the clip has none or is too narrow.
    [[nodiscard]] QRectF fadeHandle(const QString& clipId, ops::Edge edge) const;

signals:
    void zoomChanged(double pps);
    void textActivated();

protected:
    void paintEvent(QPaintEvent* e) override;
    void resizeEvent(QResizeEvent* e) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void mouseDoubleClickEvent(QMouseEvent* e) override;
    void wheelEvent(QWheelEvent* e) override;
    void contextMenuEvent(QContextMenuEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;
    void dragEnterEvent(QDragEnterEvent* e) override;
    void dragMoveEvent(QDragMoveEvent* e) override;
    void dragLeaveEvent(QDragLeaveEvent* e) override;
    void dropEvent(QDropEvent* e) override;
    bool event(QEvent* e) override;
    bool viewportEvent(QEvent* e) override;

private:
    enum class Drag { None, Scrub, Press, Move, TrimStart, TrimEnd, FadeIn, FadeOut, TransitionPress, TransitionMove, TransitionTrimStart, TransitionTrimEnd, Marquee };
    enum class Part { None, Ruler, Header, Lane, Body, StartEdge, EndEdge, FadeIn, FadeOut, Transition, TransitionStart, TransitionEnd };
    struct Hit {
        Part part = Part::None;
        int track = -1;
        QString clip;
        QString transition;
        int button = -1;
    };
    struct DropGhost {
        int track = -1; ///< -1: a new track
        TrackKind kind = TrackKind::Video;
        TimeUs start = 0;
        TimeUs duration = 0;
        bool transition = false;
        QString replaces; ///< existing transition under the mouse, whose kind will change
    };

    [[nodiscard]] const Project& project() const { return m_c->session.project(); }
    [[nodiscard]] Hit hitTest(QPointF pos) const;
    [[nodiscard]] int trackAtY(double y) const; ///< -1 if none
    [[nodiscard]] double contentHeight() const;
    [[nodiscard]] double transitionRowHeight(int track) const; ///< 0 if the track has no transitions
    void updateScrollBars();
    void updateCursor(const Hit& h);
    void dragTo(QPointF pos, Qt::KeyboardModifiers mods);
    void cancelDrag();
    void ensurePlayheadVisible(TimeUs t);
    void revealSelectedTrack(); ///< scrolls up or down to a clip that was just added
    [[nodiscard]] TimeUs snapThreshold() const { return TimeUs(8.0 / m_pps * kSecond); }
    [[nodiscard]] std::optional<DropGhost> ghostFor(const QMimeData* m, QPointF pos) const;

    void paintRuler(QPainter& p) const;
    void paintTransition(QPainter& p, const Transition& tr, bool dimmed) const;
    void paintHeader(QPainter& p, int track) const;
    void paintClip(QPainter& p, const Clip& c, const QRectF& r, bool locked, bool dimmed) const;

    Controller* m_c;
    double m_pps = 60;
    Drag m_drag = Drag::None;
    QPointF m_press, m_last;
    TimeUs m_pressTime = 0;
    Hit m_pressHit;
    Project m_base;
    QSet<QString> m_marqueeBase;
    bool m_collapseSelection = false; ///< a plain click on one of several selected clips selects just that one
    std::optional<TimeUs> m_snapLine;
    QString m_hover;
    std::optional<DropGhost> m_ghost;
    QTimer m_autoScroll;
    TimeUs m_playhead = 0;
};

} // namespace fw
