#include "ui/SidePanel.h"

#include "render/ClipLayout.h"
#include "render/TransitionPreviews.h"
#include "ui/AudioPage.h"
#include "ui/CaptionPage.h"
#include "ui/Controller.h"
#include "ui/EffectPage.h"
#include "ui/FilterPage.h"
#include "ui/MediaBin.h"
#include "ui/PresetTile.h"
#include "ui/StickerPage.h"
#include "ui/TemplatePage.h"
#include "ui/Theme.h"
#include "ui/Widgets.h"

#include <QButtonGroup>
#include <QPainter>
#include <QFuture>
#include <QPromise>
#include <QScrollArea>
#include <QStackedWidget>
#include <QThreadPool>
#include <QVBoxLayout>

namespace fw {
namespace {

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
    rail->setSpacing(3);
    m_pages = new QStackedWidget;
    m_pages->addWidget(new MediaBin(c, importAction)); // in the order of Page
    m_pages->addWidget(new TemplatePage(c));
    m_pages->addWidget(new AudioPage(c, importAction));
    m_pages->addWidget(new StickerPage(c));
    m_pages->addWidget(new EffectPage(c));
    m_pages->addWidget(new FilterPage(c));
    m_pages->addWidget(createTextPage(c));
    m_pages->addWidget(new CaptionPage(c));
    m_pages->addWidget(createTransitionPage(c));
    auto* group = m_group = new QButtonGroup(this);
    const std::tuple<const char*, const char*, const char*> tabs[] = {{"media", "Media", "Imported files"}, {"template", "Templates", "Ready-made videos for your pictures"}, {"audio", "Audio", "Music and sound effects"}, {"sticker", "Stickers", "Stickers to put on the video"},
                                                                      {"effect", "Effects", "Effects to put over the clips"}, {"filter", "Filters", "Looks for the colours of clips"},
                                                                      {"text", "Text", "Text overlays"}, {"caption", "Captions", "Captions for what is said"}, {"transition", "Transitions", "Transitions between clips"}};
    int index = 0;
    for (const auto& [icon, name, tip] : tabs) {
        auto* b = new QToolButton;
        b->setObjectName("rail");
        b->setIcon(theme::icon(icon, theme::kTextDim));
        b->setIconSize({20, 20});
        b->setText(name);
        b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        b->setCheckable(true);
        b->setFixedWidth(64);
        b->setMinimumHeight(38); // closer together in a low window
        b->setMaximumHeight(50);
        b->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
        b->setFocusPolicy(Qt::TabFocus);
        b->setToolTip(tip);
        group->addButton(b, index++);
        rail->addWidget(b, 100); // before the empty space below
    }
    group->button(0)->setChecked(true);
    connect(group, &QButtonGroup::idClicked, this, &SidePanel::showPage);
    rail->addStretch(1);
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
        auto* t = new PresetTile(preset.name, mime::kText, i, [preset](QPainter& p, QRectF r) {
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
            auto* t = new PresetTile(transitionName(type), mime::kTransition, int(type), [](QPainter& p, QRectF r) {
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
        for (auto it = m_transitionTiles.cbegin(); it != m_transitionTiles.cend(); ++it) static_cast<PresetTile*>(it.value())->setFrames(previews.frames.value(it.key()));
    });
    QThreadPool::globalInstance()->start([promise] {
        promise->start();
        promise->addResult(TransitionPreviews::render({160, 90}));
        promise->finish();
    });
}

} // namespace fw
