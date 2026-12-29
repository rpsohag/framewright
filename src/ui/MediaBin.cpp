#include "ui/MediaBin.h"

#include "media/MediaProbe.h"
#include "ui/Controller.h"
#include "ui/Theme.h"
#include "ui/Widgets.h"

#include <QAbstractListModel>
#include <QDir>
#include <QDrag>
#include <QFileDialog>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMenu>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollBar>
#include <QStackedWidget>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QVBoxLayout>
#include <functional>

namespace fw {

class MediaBin::Model : public QAbstractListModel {
public:
    enum Role { IdRole = Qt::UserRole };
    Model(Controller* c, QObject* parent) : QAbstractListModel(parent), m_c(c) {}

    void rebuild(const QString& filter)
    {
        QList<MediaAsset> next;
        for (const auto& a : m_c->session.project().assets)
            if (filter.isEmpty() || a.name.contains(filter, Qt::CaseInsensitive)) next.append(a);
        if (next == m_assets) return;
        beginResetModel();
        m_assets = next;
        endResetModel();
    }
    [[nodiscard]] const MediaAsset& at(int row) const { return m_assets[row]; }
    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override { return parent.isValid() ? 0 : int(m_assets.size()); }
    [[nodiscard]] Qt::ItemFlags flags(const QModelIndex& i) const override { return QAbstractListModel::flags(i) | Qt::ItemIsDragEnabled; }
    [[nodiscard]] QStringList mimeTypes() const override { return {mime::kAsset}; }
    [[nodiscard]] QMimeData* mimeData(const QModelIndexList& rows) const override
    {
        QStringList ids;
        for (const auto& i : rows) ids.append(at(i.row()).id);
        auto* m = new QMimeData;
        m->setData(mime::kAsset, ids.join('\n').toUtf8());
        return m;
    }
    [[nodiscard]] QVariant data(const QModelIndex& i, int role) const override
    {
        if (!i.isValid() || i.row() >= m_assets.size()) return {};
        const auto& a = m_assets[i.row()];
        if (role == IdRole) return a.id;
        if (role == Qt::DisplayRole) return a.name;
        if (role == Qt::ToolTipRole) {
            QStringList lines{QStringLiteral("<b>%1</b>").arg(a.name.toHtmlEscaped())};
            if (a.missing) lines.append("<span style='color:#ff6b7d'>File not found. Right-click to locate it.</span>");
            if (a.hasVideo()) lines.append(QStringLiteral("%1 × %2%3").arg(a.width).arg(a.height).arg(a.fps > 0 ? QStringLiteral(", %1 fps").arg(a.fps, 0, 'g', 4) : QString()));
            QStringList codecs;
            if (!a.videoCodec.isEmpty()) codecs.append(a.videoCodec);
            if (!a.audioCodec.isEmpty()) codecs.append(QStringLiteral("%1 %2 kHz %3").arg(a.audioCodec).arg(a.sampleRate / 1000.0, 0, 'g', 3)
                                                           .arg(a.channels == 1 ? "mono" : a.channels == 2 ? "stereo" : QStringLiteral("%1 ch").arg(a.channels)));
            if (!codecs.isEmpty()) lines.append(codecs.join(" + "));
            if (a.duration > 0) lines.append(formatDuration(a.duration));
            lines.append(formatFileSize(a.fileSize));
            lines.append(QStringLiteral("<span style='color:#a3a7b2'>%1</span>").arg(QDir::toNativeSeparators(a.path).toHtmlEscaped()));
            return lines.join("<br>");
        }
        return {};
    }

private:
    Controller* m_c;
    QList<MediaAsset> m_assets;
};

class MediaBin::Delegate : public QStyledItemDelegate {
public:
    Delegate(Controller* c, Model* m, QObject* parent) : QStyledItemDelegate(parent), m_c(c), m_model(m) {}
    [[nodiscard]] QSize sizeHint(const QStyleOptionViewItem& o, const QModelIndex&) const override
    {
        return static_cast<const QListView*>(o.widget)->gridSize();
    }
    void paint(QPainter* p, const QStyleOptionViewItem& o, const QModelIndex& i) const override
    {
        const auto& a = m_model->at(i.row());
        const bool selected = o.state & QStyle::State_Selected, hover = o.state & QStyle::State_MouseOver;
        p->save();
        p->setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        const QRectF cell = QRectF(o.rect).adjusted(4, 4, -4, -4);
        const QRectF box(cell.left(), cell.top(), cell.width(), cell.height() - 22);
        QPainterPath clip;
        clip.addRoundedRect(box, 6, 6);
        p->fillPath(clip, a.kind == MediaKind::Audio ? theme::kClipAudio.darker(140) : theme::kRaised);
        p->setClipPath(clip);
        const QImage thumb = m_c->media.thumbnail(a);
        if (!thumb.isNull()) {
            const QSizeF s = QSizeF(thumb.size()).scaled(box.size(), Qt::KeepAspectRatio);
            p->setOpacity(a.missing ? 0.3 : 1);
            p->drawImage(QRectF(box.center() - QPointF(s.width() / 2, s.height() / 2), s), thumb);
            p->setOpacity(1);
        } else if (a.kind == MediaKind::Audio) {
            drawWave(p, box, m_c->media.peaks(a));
        } else {
            theme::icon("film", theme::kTextFaint).paint(p, QRectF(box.center() - QPointF(14, 14), QSizeF(28, 28)).toRect());
        }
        if (a.missing) {
            badge(p, box, "Offline", theme::kClipMissing, true);
        } else if (a.duration > 0) {
            badge(p, box, formatDuration(a.duration), QColor(0, 0, 0, 170), false);
        }
        p->setClipping(false);
        if (selected || hover) {
            p->setPen(QPen(selected ? theme::kAccent : QColor(0x55, 0x5a, 0x66), selected ? 2 : 1));
            p->setBrush(Qt::NoBrush);
            p->drawRoundedRect(box.adjusted(0.5, 0.5, -0.5, -0.5), 6, 6);
        }
        p->setPen(a.missing ? theme::kError : selected ? theme::kText : theme::kTextDim);
        const QRectF label(cell.left() + 2, box.bottom() + 4, cell.width() - 4, 18);
        p->drawText(label, Qt::AlignLeft | Qt::AlignVCenter, p->fontMetrics().elidedText(a.name, Qt::ElideMiddle, int(label.width())));
        p->restore();
    }

private:
    static void badge(QPainter* p, const QRectF& box, const QString& text, const QColor& bg, bool left)
    {
        QFont f = p->font();
        f.setPixelSize(11);
        p->setFont(f);
        const double w = p->fontMetrics().horizontalAdvance(text) + 10;
        const QRectF r(left ? box.left() + 5 : box.right() - w - 5, box.bottom() - 21, w, 16);
        p->setPen(Qt::NoPen);
        p->setBrush(bg);
        p->drawRoundedRect(r, 4, 4);
        p->setPen(Qt::white);
        p->drawText(r, Qt::AlignCenter, text);
        f.setPixelSize(12);
        p->setFont(f);
    }
    static void drawWave(QPainter* p, const QRectF& box, const QByteArray& peaks)
    {
        if (peaks.isEmpty()) {
            theme::icon("audio", theme::kWave).paint(p, QRectF(box.center() - QPointF(14, 14), QSizeF(28, 28)).toRect());
            return;
        }
        const int bars = int(box.width() / 4);
        p->setPen(Qt::NoPen);
        p->setBrush(theme::kWave);
        for (int b = 0; b < bars; ++b) {
            const auto from = peaks.size() * b / bars, to = std::max(from + 1, peaks.size() * (b + 1) / bars);
            int peak = 0;
            for (auto k = from; k < to && k < peaks.size(); ++k) peak = std::max<int>(peak, uchar(peaks[k]));
            const double h = std::max(2.0, peak / 255.0 * box.height() * 0.8);
            p->drawRoundedRect(QRectF(box.left() + b * 4 + 1, box.center().y() - h / 2, 2, h), 1, 1);
        }
    }
    Controller* m_c;
    Model* m_model;
};

class MediaBin::View : public QListView {
public:
    using QListView::QListView;
    std::function<void()> onDelete, onActivate;

protected:
    void resizeEvent(QResizeEvent* e) override
    {
        QListView::resizeEvent(e);
        // When wrapping, QListView reserves the style's scroll bar width even while the bar is hidden or narrower.
        const int bar = std::max(style()->pixelMetric(QStyle::PM_ScrollBarExtent, nullptr, verticalScrollBar()), style()->pixelMetric(QStyle::PM_ScrollBarExtent));
        const int width = maximumViewportSize().width() - bar - 4;
        const int columns = std::max(1, width / 104);
        const int w = width / columns;
        if (gridSize().width() != w) setGridSize({w, int((w - 8) * 0.62) + 30});
    }
    bool event(QEvent* e) override
    {
        // Delete here means "remove from the bin", not "delete the selected clips".
        if (e->type() == QEvent::ShortcutOverride && static_cast<QKeyEvent*>(e)->key() == Qt::Key_Delete && selectionModel()->hasSelection()) {
            e->accept();
            return true;
        }
        return QListView::event(e);
    }
    void keyPressEvent(QKeyEvent* e) override
    {
        if (e->key() == Qt::Key_Delete) onDelete();
        else if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) onActivate();
        else QListView::keyPressEvent(e);
    }
    void startDrag(Qt::DropActions) override
    {
        const auto rows = selectionModel()->selectedIndexes();
        if (rows.isEmpty()) return;
        QDrag drag(this);
        drag.setMimeData(model()->mimeData(rows));
        const QPixmap pm = viewport()->grab(visualRect(rows.first()));
        drag.setPixmap(pm.scaled(pm.size() * 0.7, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        drag.setHotSpot({12, 12});
        drag.exec(Qt::CopyAction);
    }
};

MediaBin::MediaBin(Controller* c, QAction* importAction, QWidget* parent) : QWidget(parent), m_c(c)
{
    auto* l = new QVBoxLayout(this);
    l->setContentsMargins(10, 10, 6, 6);
    l->setSpacing(8);
    auto* top = new QHBoxLayout;
    top->setSpacing(6);
    auto* import = new QPushButton(theme::icon("import"), "Import");
    import->setToolTip(importAction->toolTip());
    connect(import, &QPushButton::clicked, importAction, &QAction::trigger);
    m_search = new QLineEdit;
    m_search->setPlaceholderText("Search media");
    m_search->setClearButtonEnabled(true);
    m_search->setMinimumWidth(60);
    top->addWidget(import);
    top->addWidget(m_search, 1);
    l->addLayout(top);

    m_progress = new QWidget;
    auto* pl = new QVBoxLayout(m_progress);
    pl->setContentsMargins(0, 0, 4, 0);
    pl->setSpacing(4);
    m_progressText = new QLabel;
    m_progressText->setObjectName("dim");
    auto* bar = new QProgressBar;
    bar->setRange(0, 0);
    bar->setTextVisible(false);
    pl->addWidget(m_progressText);
    pl->addWidget(bar);
    m_progress->hide();
    l->addWidget(m_progress);

    m_model = new Model(c, this);
    m_view = new View;
    m_view->setModel(m_model);
    m_view->setItemDelegate(new Delegate(c, m_model, this));
    m_view->setViewMode(QListView::IconMode);
    m_view->setResizeMode(QListView::Adjust);
    m_view->setMovement(QListView::Static);
    m_view->setUniformItemSizes(true);
    m_view->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_view->setDragEnabled(true);
    m_view->setMouseTracking(true);
    m_view->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_view->setContextMenuPolicy(Qt::CustomContextMenu);
    m_view->setAccessibleName("Media bin");
    m_view->onDelete = [this] { m_c->removeAssets(selectedIds()); };
    m_view->onActivate = [this] { m_c->addAssetsToTimeline(selectedIds()); };

    m_stack = new QStackedWidget;
    m_stack->addWidget(new EmptyState("media", "Bring in your footage", "Drop video, audio and images here, or import them from a folder.", importAction));
    m_stack->addWidget(m_view);
    m_stack->addWidget(new EmptyState("search", "No matches", "No imported file has that name."));
    l->addWidget(m_stack, 1);

    connect(m_search, &QLineEdit::textChanged, this, &MediaBin::refresh);
    connect(m_view, &QListView::doubleClicked, this, [this](const QModelIndex& i) { m_c->addAssetsToTimeline({m_model->at(i.row()).id}); });
    connect(m_view, &QListView::customContextMenuRequested, this, &MediaBin::contextMenu);
    connect(&c->session, &EditorSession::assetsChanged, this, &MediaBin::refresh);
    connect(&c->media, &MediaService::visualsChanged, m_view->viewport(), qOverload<>(&QWidget::update));
    auto* poll = new QTimer(this);
    connect(poll, &QTimer::timeout, this, [this] {
        const int n = m_c->media.pendingImports();
        m_progress->setVisible(n > 0);
        if (n > 0) m_progressText->setText(n == 1 ? QStringLiteral("Reading 1 file…") : QStringLiteral("Reading %1 files…").arg(n));
    });
    poll->start(150);
    refresh();
}

QStringList MediaBin::selectedIds() const
{
    QStringList ids;
    for (const auto& i : m_view->selectionModel()->selectedIndexes()) ids.append(m_model->at(i.row()).id);
    return ids;
}

void MediaBin::refresh()
{
    const auto keep = selectedIds();
    m_model->rebuild(m_search->text().trimmed());
    for (int r = 0; r < m_model->rowCount(); ++r)
        if (keep.contains(m_model->at(r).id)) m_view->selectionModel()->select(m_model->index(r), QItemSelectionModel::Select);
    m_stack->setCurrentIndex(m_c->session.project().assets.isEmpty() ? 0 : m_model->rowCount() ? 1 : 2);
}

void MediaBin::contextMenu(const QPoint& pos)
{
    const auto index = m_view->indexAt(pos);
    if (!index.isValid()) return;
    const MediaAsset a = m_model->at(index.row());
    const auto ids = selectedIds();
    QMenu menu(this);
    auto* add = menu.addAction("Add to timeline", this, [=, this] { m_c->addAssetsToTimeline(ids); });
    add->setEnabled(!a.missing);
    menu.addAction("Show in Explorer", this, [a] { QProcess::startDetached("explorer.exe", {"/select,", QDir::toNativeSeparators(a.path)}); })->setEnabled(!a.missing);
    menu.addAction(a.missing ? "Locate file…" : "Replace file…", this, [=, this] {
        const QString file = QFileDialog::getOpenFileName(window(), QStringLiteral("Locate %1").arg(a.name), QFileInfo(a.path).path());
        if (!file.isEmpty()) m_c->relink(a.id, file);
    });
    menu.addSeparator();
    menu.addAction(theme::icon("delete"), ids.size() > 1 ? QStringLiteral("Remove %1 items from project").arg(ids.size()) : "Remove from project", this, [=, this] { m_c->removeAssets(ids); });
    menu.exec(m_view->viewport()->mapToGlobal(pos));
}

} // namespace fw
