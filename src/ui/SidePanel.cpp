#include "ui/SidePanel.h"

#include "render/ClipLayout.h"
#include "render/TransitionPreviews.h"
#include "ui/AudioPage.h"
#include "ui/Controller.h"
#include "ui/MediaBin.h"
#include "ui/Theme.h"
#include "ui/Widgets.h"

#include <QApplication>
#include <QButtonGroup>
#include <QDrag>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QFuture>
#include <QPainterPath>
#include <QPromise>
#include <QScrollArea>
#include <QStackedWidget>
#include <QThreadPool>
#include <QTimer>
#include <QVBoxLayout>
#include <functional>

namespace fw {
namespace {

/// A tile that can be clicked to apply or dragged to the timeline.
class Tile : public QAbstractButton {
public:
    Tile(const QString& name, QString mimeType, int value, std::function<void(QPainter&, QRectF)> draw)
        : m_mime(std::move(mimeType)), m_value(value), m_draw(std::move(draw))
    {
        setText(name);
        setAccessibleName(name);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::TabFocus);
        setAttribute(Qt::WA_Hover);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setFixedHeight(92);
        m_timer.setInterval(70);
        connect(&m_timer, &QTimer::timeout, this, [this] {
            m_frame = (m_frame + 1) % (int(m_frames.size()) + kHold); // rests on the last frame before starting over
            update();
        });
    }
    /// Shows a still, and plays the frames while the mouse is over the tile.
    void setFrames(const QList<QImage>& frames)
    {
        m_frames = frames;
        m_frames.removeIf([](const QImage& i) { return i.isNull(); });
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        const QRectF box = QRectF(rect()).adjusted(1, 1, -1, -23);
        QPainterPath path;
        path.addRoundedRect(box, 6, 6);
        p.fillPath(path, theme::kRaised);
        p.save();
        p.setClipPath(path);
        if (m_frames.isEmpty()) {
            m_draw(p, box);
        } else {
            const auto last = m_frames.size() - 1;
            const QImage& img = m_frames[m_timer.isActive() ? std::min<qsizetype>(m_frame, last) : last * 2 / 5];
            const QSizeF s = QSizeF(img.size()).scaled(box.size(), Qt::KeepAspectRatioByExpanding);
            p.drawImage(QRectF(box.center() - QPointF(s.width() / 2, s.height() / 2), s), img);
        }
        p.restore();
        if (underMouse() || hasFocus()) {
            p.setPen(QPen(hasFocus() ? theme::kAccent : QColor(0x55, 0x5a, 0x66), 1));
            p.drawRoundedRect(box, 6, 6);
        }
        p.setPen(underMouse() ? theme::kText : theme::kTextDim);
        p.drawText(QRectF(2, height() - 20, width() - 4, 18), Qt::AlignLeft | Qt::AlignVCenter, text());
    }
    void enterEvent(QEnterEvent* e) override
    {
        QAbstractButton::enterEvent(e);
        m_frame = 0;
        if (!m_frames.isEmpty()) m_timer.start();
    }
    void leaveEvent(QEvent* e) override
    {
        QAbstractButton::leaveEvent(e);
        m_timer.stop();
        update();
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        m_press = e->pos();
        QAbstractButton::mousePressEvent(e);
    }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        if (!(e->buttons() & Qt::LeftButton) || (e->pos() - m_press).manhattanLength() < QApplication::startDragDistance()) return;
        setDown(false);
        QDrag drag(this);
        auto* m = new QMimeData;
        m->setData(m_mime, QByteArray::number(m_value));
        drag.setMimeData(m);
        drag.setPixmap(grab(QRect(0, 0, width(), height() - 22)));
        drag.setHotSpot({12, 12});
        drag.exec(Qt::CopyAction);
    }

private:
    QString m_mime;
    int m_value;
    std::function<void(QPainter&, QRectF)> m_draw;
    QPoint m_press;
    static constexpr int kHold = 7;
    QList<QImage> m_frames;
    QTimer m_timer;
    int m_frame = 0;
};

using TileGroup = std::pair<QString, QList<QWidget*>>;

QWidget* tilePage(const QString& hint, const QList<TileGroup>& groups)
{
    auto* page = new QWidget;
    auto* l = new QVBoxLayout(page);
    l->setContentsMargins(10, 12, 6, 6);
    l->setSpacing(10);
    auto* h = new QLabel(hint);
    h->setObjectName("dim");
    h->setWordWrap(true);
    l->addWidget(h);
    auto* content = new QWidget;
    auto* grid = new QGridLayout(content);
    grid->setContentsMargins(0, 0, 4, 0);
    grid->setSpacing(8);
    int row = 0;
    for (const auto& [title, tiles] : groups) {
        if (!title.isEmpty()) {
            auto* t = new QLabel(title);
            t->setObjectName("sectionTitle");
            t->setContentsMargins(0, row ? 6 : 0, 0, 0);
            grid->addWidget(t, row++, 0, 1, 2);
        }
        for (int i = 0; i < tiles.size(); ++i) grid->addWidget(tiles[i], row + i / 2, i % 2);
        row += int(tiles.size() + 1) / 2;
    }
    grid->setColumnStretch(0, 1);
    grid->setColumnStretch(1, 1);
    grid->setRowStretch(row, 1);
    auto* scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setWidget(content);
    l->addWidget(scroll, 1);
    return page;
}

} // namespace

SidePanel::SidePanel(Controller* c, QAction* importAction, QWidget* parent) : QFrame(parent)
{
    setObjectName("panel");
    auto* l = new QHBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(0);
    auto* rail = new QVBoxLayout;
    rail->setContentsMargins(6, 10, 0, 6);
    rail->setSpacing(4);
    m_pages = new QStackedWidget;
    m_pages->addWidget(new MediaBin(c, importAction)); // in the order of Page
    m_pages->addWidget(new AudioPage(c, importAction));
    m_pages->addWidget(createTextPage(c));
    m_pages->addWidget(createTransitionPage(c));
    auto* group = m_group = new QButtonGroup(this);
    const std::tuple<const char*, const char*, const char*> tabs[] = {{"media", "Media", "Imported files"}, {"audio", "Audio", "Music and sound effects"},
                                                                      {"text", "Text", "Text overlays"}, {"transition", "Transitions", "Transitions between clips"}};
    int index = 0;
    for (const auto& [icon, name, tip] : tabs) {
        auto* b = new QToolButton;
        b->setObjectName("rail");
        b->setIcon(theme::icon(icon, theme::kTextDim));
        b->setIconSize({20, 20});
        b->setText(name);
        b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        b->setCheckable(true);
        b->setFixedSize(64, 52);
        b->setFocusPolicy(Qt::TabFocus);
        b->setToolTip(tip);
        group->addButton(b, index++);
        rail->addWidget(b);
    }
    group->button(0)->setChecked(true);
    connect(group, &QButtonGroup::idClicked, this, &SidePanel::showPage);
    rail->addStretch();
    l->addLayout(rail);
    l->addWidget(m_pages, 1);
    setMinimumWidth(230);
}

void SidePanel::showPage(int page)
{
    m_group->button(page)->setChecked(true);
    m_pages->setCurrentIndex(page);
    if (page == Transitions) loadTransitionPreviews();
}

QWidget* SidePanel::createTextPage(Controller* c)
{
    QList<QWidget*> tiles;
    for (int i = 0; i < Controller::textPresets().size(); ++i) {
        const auto& preset = Controller::textPresets()[i];
        auto* t = new Tile(preset.name, mime::kText, i, [preset](QPainter& p, QRectF r) {
            TextStyle s = preset.style;
            s.text = preset.name == "Lower third" ? s.text : preset.name;
            s.size *= 1.5;
            const QImage img = text::render(s, QSizeF(1600, 900), 0.4);
            const QSizeF size = QSizeF(img.size()).scaled(r.size() * 0.78, Qt::KeepAspectRatio);
            p.drawImage(QRectF(r.center() - QPointF(size.width() / 2, size.height() / 2), size), img);
        });
        t->setToolTip(QStringLiteral("Click to add at the playhead, or drag to the timeline"));
        connect(t, &QAbstractButton::clicked, c, [c, i] { c->addTextClip(i); });
        tiles.append(t);
    }
    return tilePage("Click to add at the playhead, or drag onto the timeline. Edit the words and style on the right.", {{QString(), tiles}});
}

QWidget* SidePanel::createTransitionPage(Controller* c)
{
    QList<TileGroup> groups;
    for (const auto& group : transitionGroups()) {
        QList<QWidget*> tiles;
        for (const auto type : group.types) {
            auto* t = new Tile(transitionName(type), mime::kTransition, int(type), [](QPainter& p, QRectF r) {
                theme::icon("transition", theme::kTextFaint).paint(&p, QRectF(r.center() - QPointF(10, 10), QSizeF(20, 20)).toRect()); // until the previews are ready
            });
            t->setToolTip("Click to put it on the cut nearest the playhead, or drag it to the timeline");
            connect(t, &QAbstractButton::clicked, c, [c, type] { c->applyTransition(type); });
            m_transitionTiles.insert(type, t);
            tiles.append(t);
        }
        groups.append({group.name, tiles});
    }
    return tilePage("Drag a transition to a cut or anywhere on a clip, or click to add it at the cut nearest the playhead.", groups);
}

void SidePanel::loadTransitionPreviews()
{
    if (std::exchange(m_previewsRequested, true)) return;
    auto promise = std::make_shared<QPromise<TransitionPreviews>>();
    // Runs on this thread, and not at all if the panel is gone by then.
    promise->future().then(this, [this](const TransitionPreviews& previews) {
        for (auto it = m_transitionTiles.cbegin(); it != m_transitionTiles.cend(); ++it) static_cast<Tile*>(it.value())->setFrames(previews.frames.value(it.key()));
    });
    QThreadPool::globalInstance()->start([promise] {
        promise->start();
        promise->addResult(TransitionPreviews::render({160, 90}));
        promise->finish();
    });
}

} // namespace fw
