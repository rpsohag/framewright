#include "ui/CategoryPage.h"

#include "ui/FlowBox.h"
#include "ui/PresetTile.h"

#include <QButtonGroup>
#include <QLabel>
#include <QLineEdit>
#include <QScrollArea>
#include <QScrollBar>
#include <QSet>
#include <QSignalBlocker>
#include <QToolButton>
#include <QVBoxLayout>

namespace fw {

void CategoryPage::build(const Texts& texts, const QList<Item>& items, const QList<QWidget*>& above)
{
    m_items = items;
    for (const auto& item : items)
        if (!m_categoryNames.contains(item.category)) m_categoryNames.append(item.category);

    auto* l = new QVBoxLayout(this);
    l->setContentsMargins(10, 10, 6, 6);
    l->setSpacing(8);
    for (auto* w : above) l->addWidget(w);
    m_search = new QLineEdit;
    m_search->setObjectName(texts.id + "Search");
    m_search->setPlaceholderText(texts.search);
    m_search->setClearButtonEnabled(true);
    m_search->setMinimumWidth(60);
    l->addWidget(m_search);

    auto* chips = new FlowBox({}, 4);
    m_categories = new QButtonGroup(this);
    for (int i = 0; i <= m_categoryNames.size(); ++i) {
        const QString name = i ? m_categoryNames[i - 1] : QStringLiteral("All");
        auto* b = new QToolButton;
        b->setObjectName("chip");
        b->setText(name.section(QLatin1Char(' '), 0, 0)); // short, to leave room for the tiles
        b->setToolTip(name);
        b->setAccessibleName(name);
        b->setCheckable(true);
        b->setChecked(!i);
        b->setFocusPolicy(Qt::TabFocus);
        m_categories->addButton(b, i);
        chips->add(b);
    }
    l->addWidget(chips);

    m_grid = new FlowBox(texts.cell, 8);
    QString category;
    for (const auto& item : items) {
        if (item.category != category) {
            category = item.category;
            auto* heading = new QLabel(category);
            heading->setObjectName("sectionTitle");
            heading->setContentsMargins(0, 4, 0, 0);
            m_headings.append(heading);
            m_grid->add(heading);
        }
        item.tile->setFixedHeight(texts.cell.height());
        m_grid->add(item.tile);
    }
    auto* content = new QWidget;
    auto* cl = new QVBoxLayout(content);
    cl->setContentsMargins(0, 0, 4, 0);
    auto* hint = new QLabel(texts.hint);
    m_nothing = new QLabel(texts.nothing);
    for (auto* label : {hint, m_nothing}) {
        label->setObjectName("dim");
        label->setWordWrap(true);
        cl->addWidget(label);
    }
    m_nothing->hide();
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

void CategoryPage::filter()
{
    const int chosen = m_categories->checkedId();
    const auto query = m_search->text().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    QSet<QString> shown;
    for (const auto& item : m_items) {
        // Every word typed must begin a word of the name, the category or the keywords.
        const QString text = QStringLiteral(" %1 %2 %3").arg(item.name, item.category, item.keywords);
        const bool found = std::all_of(query.cbegin(), query.cend(), [&](const QString& word) { return text.contains(QLatin1Char(' ') + word, Qt::CaseInsensitive); });
        const bool show = found && (!chosen || item.category == m_categoryNames[chosen - 1]);
        item.tile->setVisible(show);
        if (show) shown.insert(item.category);
    }
    for (int i = 0; i < m_headings.size(); ++i) m_headings[i]->setVisible(!chosen && shown.contains(m_categoryNames[i]));
    m_nothing->setVisible(shown.isEmpty());
    m_grid->arrange();
    m_scroll->verticalScrollBar()->setValue(0);
}

} // namespace fw
