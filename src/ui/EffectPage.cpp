#include "ui/EffectPage.h"

#include "render/EffectPreviews.h"
#include "ui/Controller.h"
#include "ui/FlowBox.h"
#include "ui/PresetTile.h"
#include "ui/Theme.h"

#include <QButtonGroup>
#include <QFuture>
#include <QLabel>
#include <QLineEdit>
#include <QPromise>
#include <QScrollArea>
#include <QScrollBar>
#include <QSet>
#include <QSignalBlocker>
#include <QThreadPool>
#include <QToolButton>
#include <QVBoxLayout>

namespace fw {
namespace {

/// Every word typed must begin a word of the name, the category or the keywords.
bool matches(const EffectInfo& info, const QString& query)
{
    const QString text = QStringLiteral(" %1 %2 %3").arg(info.name, info.category, info.keywords);
    for (const auto& word : query.split(QLatin1Char(' '), Qt::SkipEmptyParts))
        if (!text.contains(QLatin1Char(' ') + word, Qt::CaseInsensitive)) return false;
    return true;
}

} // namespace

EffectPage::EffectPage(Controller* c, QWidget* parent) : QWidget(parent), m_c(c)
{
    for (const auto& info : effectInfos())
        if (!m_categoryNames.contains(info.category)) m_categoryNames.append(info.category);

    auto* l = new QVBoxLayout(this);
    l->setContentsMargins(10, 10, 6, 6);
    l->setSpacing(8);
    m_search = new QLineEdit;
    m_search->setObjectName("effectSearch");
    m_search->setPlaceholderText("Search effects");
    m_search->setClearButtonEnabled(true);
    m_search->setMinimumWidth(60);
    l->addWidget(m_search);

    auto* chips = new FlowBox({}, 4);
    m_categories = new QButtonGroup(this);
    for (int i = 0; i <= m_categoryNames.size(); ++i) {
        const QString name = i ? m_categoryNames[i - 1] : QStringLiteral("All");
        auto* b = new QToolButton;
        b->setObjectName("chip");
        b->setText(name.section(QLatin1Char(' '), 0, 0)); // short, to leave room for the effects
        b->setToolTip(name);
        b->setAccessibleName(name);
        b->setCheckable(true);
        b->setChecked(!i);
        b->setFocusPolicy(Qt::TabFocus);
        m_categories->addButton(b, i);
        chips->add(b);
    }
    l->addWidget(chips);

    auto* hint = new QLabel("Click to add at the playhead, or drag to the timeline. Drag the edges of the block to make it longer or shorter.");
    hint->setObjectName("dim");
    hint->setWordWrap(true);
    l->addWidget(hint);

    m_grid = new FlowBox({84, 92}, 8);
    for (const auto& category : m_categoryNames) {
        auto* heading = new QLabel(category);
        heading->setObjectName("sectionTitle");
        heading->setContentsMargins(0, 4, 0, 0);
        m_headings.append(heading);
        m_grid->add(heading);
        for (const auto& info : effectInfos()) {
            if (info.category != category) continue;
            auto* t = new PresetTile(info.name, mime::kEffect, int(info.type), [](QPainter& p, QRectF r) {
                theme::icon("effect", theme::kTextFaint).paint(&p, QRectF(r.center() - QPointF(10, 10), QSizeF(20, 20)).toRect()); // until the previews are ready
            });
            t->setObjectName("effect-" + info.id);
            t->setToolTip(QStringLiteral("%1. Click to add it at the playhead, or drag it to any time on the timeline.").arg(info.name));
            connect(t, &QAbstractButton::clicked, c, [c, type = info.type] { c->applyEffect(type); });
            m_tiles.append(t);
            m_grid->add(t);
        }
    }
    auto* content = new QWidget;
    auto* cl = new QVBoxLayout(content);
    cl->setContentsMargins(0, 0, 4, 0);
    m_nothing = new QLabel("No effects found. Try another word, such as film, shake or love.");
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
    connect(&c->session, &EditorSession::projectChanged, this, &EffectPage::markSelected);
    connect(&c->session, &EditorSession::selectionChanged, this, &EffectPage::markSelected);
}

void EffectPage::filter()
{
    const int chosen = m_categories->checkedId();
    QSet<QString> shown;
    for (int i = 0; i < m_tiles.size(); ++i) {
        const auto& info = effectInfos()[i];
        const bool show = (!chosen || info.category == m_categoryNames[chosen - 1]) && matches(info, m_search->text());
        m_tiles[i]->setVisible(show);
        if (show) shown.insert(info.category);
    }
    for (int i = 0; i < m_headings.size(); ++i) m_headings[i]->setVisible(!chosen && shown.contains(m_categoryNames[i]));
    m_nothing->setVisible(shown.isEmpty());
    m_grid->arrange();
    m_scroll->verticalScrollBar()->setValue(0);
}

void EffectPage::markSelected()
{
    if (!isVisible()) return;
    const auto selected = m_c->session.project().block(m_c->session.selectedBlock());
    for (int i = 0; i < m_tiles.size(); ++i)
        m_tiles[i]->setOn(selected.effect && selected.effect->type == effectInfos()[i].type);
}

void EffectPage::showEvent(QShowEvent* e)
{
    QWidget::showEvent(e);
    markSelected();
    loadPreviews();
}

void EffectPage::loadPreviews()
{
    if (std::exchange(m_previewsRequested, true)) return;
    auto promise = std::make_shared<QPromise<EffectPreviews>>();
    // Runs on this thread, and not at all if the page is gone by then.
    promise->future().then(this, [this](const EffectPreviews& previews) {
        for (int i = 0; i < m_tiles.size(); ++i) m_tiles[i]->setFrames(previews.frames.value(effectInfos()[i].type), 0.4, false);
    });
    QThreadPool::globalInstance()->start([promise] {
        promise->start();
        promise->addResult(EffectPreviews::render({160, 90}));
        promise->finish();
    });
}

} // namespace fw
