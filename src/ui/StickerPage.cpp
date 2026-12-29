#include "ui/StickerPage.h"

#include "ui/Controller.h"
#include "ui/FlowBox.h"
#include "ui/Theme.h"

#include <QAbstractButton>
#include <QApplication>
#include <QButtonGroup>
#include <QDrag>
#include <QFuture>
#include <QLabel>
#include <QLineEdit>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPromise>
#include <QScrollArea>
#include <QScrollBar>
#include <QSet>
#include <QSignalBlocker>
#include <QThreadPool>
#include <QToolButton>
#include <QVBoxLayout>

namespace fw {

/// One sticker: click to add it, or drag it to the timeline or onto the picture.
class StickerPage::Tile : public QAbstractButton {
public:
    explicit Tile(const StickerLibrary::Sticker& s) : sticker(s)
    {
        setObjectName("sticker-" + s.id);
        setAccessibleName(s.name);
        setToolTip(QStringLiteral("%1. Click to add at the playhead, or drag onto the picture or the timeline.").arg(s.name));
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::TabFocus);
        setAttribute(Qt::WA_Hover);
    }
    void setPicture(const QImage& img)
    {
        m_picture = img;
        update();
    }
    const StickerLibrary::Sticker sticker;

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        if (underMouse() || hasFocus()) {
            p.setPen(hasFocus() ? QPen(theme::kAccent, 1) : QPen(Qt::NoPen));
            p.setBrush(underMouse() ? theme::kHover : theme::kRaised);
            p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 6, 6);
        }
        if (m_picture.isNull()) return;
        // Scaled once per size: painting it down each time would look rough.
        const QSize box = (QSizeF(size() - QSize(12, 12)) * devicePixelRatioF()).toSize();
        if (m_scaled.isNull() || m_scaledFor != box) {
            m_scaledFor = box;
            m_scaled = QPixmap::fromImage(m_picture.scaled(box, Qt::KeepAspectRatio, Qt::SmoothTransformation));
            m_scaled.setDevicePixelRatio(devicePixelRatioF());
        }
        const QSizeF s = m_scaled.deviceIndependentSize();
        p.drawPixmap(QPointF((width() - s.width()) / 2, (height() - s.height()) / 2), m_scaled);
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
        m->setData(mime::kSticker, sticker.id.toUtf8());
        drag.setMimeData(m);
        if (!m_scaled.isNull()) {
            drag.setPixmap(m_scaled);
            const QSizeF s = m_scaled.deviceIndependentSize();
            drag.setHotSpot(QPoint(int(s.width() / 2), int(s.height() / 2))); // it lands centred under the mouse
        }
        drag.exec(Qt::CopyAction);
    }

private:
    QImage m_picture;
    QPixmap m_scaled;
    QSize m_scaledFor;
    QPoint m_press;
};

StickerPage::StickerPage(Controller* c, QWidget* parent) : QWidget(parent), m_c(c)
{
    auto* l = new QVBoxLayout(this);
    l->setContentsMargins(10, 10, 6, 6);
    l->setSpacing(8);
    m_search = new QLineEdit;
    m_search->setObjectName("stickerSearch");
    m_search->setPlaceholderText("Search stickers");
    m_search->setClearButtonEnabled(true);
    m_search->setMinimumWidth(60);
    l->addWidget(m_search);

    auto* chips = new FlowBox({}, 4);
    m_categories = new QButtonGroup(this);
    for (int i = 0; i <= StickerLibrary::categories().size(); ++i) {
        const QString name = i ? StickerLibrary::categories()[i - 1] : QStringLiteral("All");
        auto* b = new QToolButton;
        b->setObjectName("chip");
        b->setText(name.section(QLatin1Char(' '), 0, 0)); // short, to leave room for the stickers
        b->setToolTip(name);
        b->setAccessibleName(name);
        b->setCheckable(true);
        b->setChecked(!i);
        b->setFocusPolicy(Qt::TabFocus);
        m_categories->addButton(b, i);
        chips->add(b);
    }
    l->addWidget(chips);

    m_grid = new FlowBox({60, 0}, 4);
    for (const auto& category : StickerLibrary::categories()) {
        auto* heading = new QLabel(category);
        heading->setObjectName("sectionTitle");
        heading->setContentsMargins(0, 4, 0, 2);
        m_headings.append(heading);
        m_grid->add(heading);
        for (const auto& s : StickerLibrary::stickers()) {
            if (s.category != category) continue;
            auto* t = new Tile(s);
            connect(t, &QAbstractButton::clicked, c, [c, id = s.id] { c->addSticker(id); });
            m_tiles.append(t);
            m_grid->add(t);
        }
    }
    auto* content = new QWidget;
    auto* cl = new QVBoxLayout(content);
    cl->setContentsMargins(0, 0, 4, 0);
    m_nothing = new QLabel("No stickers found. Try another word, or put your own picture on the video: import a PNG with a transparent background.");
    m_nothing->setObjectName("dim");
    m_nothing->setWordWrap(true);
    m_nothing->hide();
    cl->addWidget(m_nothing);
    cl->addWidget(m_grid);
    cl->addStretch();
    m_scroll = new QScrollArea;
    m_scroll->setWidgetResizable(true);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn); // or the grid would change width as it is filtered
    m_scroll->setWidget(content);
    l->addWidget(m_scroll, 1);

    connect(m_search, &QLineEdit::textChanged, this, [this](const QString& text) {
        if (!text.isEmpty()) m_categories->button(0)->setChecked(true); // looks everywhere
        filter();
    });
    connect(m_categories, &QButtonGroup::idClicked, this, [this](int id) {
        if (id) {
            const QSignalBlocker block(m_search);
            m_search->clear();
        }
        filter();
    });
}

void StickerPage::filter()
{
    const int chosen = m_categories->checkedId();
    const auto& categories = StickerLibrary::categories();
    QSet<QString> shown;
    for (auto* t : m_tiles) {
        const bool show = (!chosen || t->sticker.category == categories[chosen - 1]) && StickerLibrary::matches(t->sticker, m_search->text());
        t->setVisible(show);
        if (show) shown.insert(t->sticker.category);
    }
    for (int i = 0; i < m_headings.size(); ++i) m_headings[i]->setVisible(!chosen && shown.contains(categories[i]));
    m_nothing->setVisible(shown.isEmpty());
    m_grid->arrange();
    m_scroll->verticalScrollBar()->setValue(0);
}

void StickerPage::showEvent(QShowEvent* e)
{
    QWidget::showEvent(e);
    loadPictures();
}

void StickerPage::loadPictures()
{
    if (std::exchange(m_picturesRequested, true)) return;
    auto promise = std::make_shared<QPromise<QList<QImage>>>();
    // Runs on this thread, and not at all if the page is gone by then.
    promise->future().then(this, [this](const QList<QImage>& pictures) {
        for (int i = 0; i < m_tiles.size(); ++i) m_tiles[i]->setPicture(pictures[i]);
    });
    QThreadPool::globalInstance()->start([promise] {
        promise->start();
        QList<QImage> pictures;
        for (const auto& s : StickerLibrary::stickers()) pictures.append(StickerLibrary::render(s, 192)); // in the order of the tiles
        promise->addResult(std::move(pictures));
        promise->finish();
    });
}

} // namespace fw
