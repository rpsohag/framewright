#include "ui/FilterPage.h"

#include "render/ColorTable.h"
#include "render/EffectPreviews.h"
#include "ui/Controller.h"
#include "ui/PresetTile.h"
#include "ui/Theme.h"

#include <QPushButton>

namespace fw {

FilterPage::FilterPage(Controller* c, QWidget* parent) : CategoryPage(parent), m_c(c)
{
    QList<Item> items;
    const auto& infos = filterInfos();
    for (int i = 0; i < infos.size(); ++i) {
        const auto& info = infos[i];
        auto* t = new PresetTile(info.name, mime::kFilter, i, [](QPainter&, QRectF) {});
        t->setObjectName("filter-" + info.id);
        t->setToolTip(QStringLiteral("%1. Click to give it to the selected clips or the one at the playhead, or drag it to a clip.").arg(info.name));
        connect(t, &QAbstractButton::clicked, c, [c, t, id = info.id] { c->applyFilter(t->isOn() ? QString() : id); });
        m_tiles.append(t);
        items.append({info.name, info.category, info.keywords, t});
    }
    auto* import = new QPushButton("Import LUT");
    import->setObjectName("filterImport");
    import->setToolTip("Use the colours from a LUT file (.cube), as made by other video and photo programs");
    connect(import, &QPushButton::clicked, c, &Controller::chooseFilterFile);
    build({"filter", "Search filters", "Click to change the colours of the selected clips, or drag to a clip. Click again to remove it. Set the strength on the right.",
           "No filters found. Try another word, such as warm, film or grey."}, items, {import});
    connect(&c->session, &EditorSession::projectChanged, this, &FilterPage::markSelected);
    connect(&c->session, &EditorSession::selectionChanged, this, &FilterPage::markSelected);
}

void FilterPage::markSelected()
{
    if (!isVisible()) return;
    std::optional<QString> filter;
    for (const auto& id : m_c->session.selection())
        if (const auto* c = m_c->session.project().clip(id); c && c->type == ClipType::Media && clipHasVideo(m_c->session.project(), *c))
            filter = !filter || *filter == c->filter ? c->filter : QString();
    for (int i = 0; i < m_tiles.size(); ++i) m_tiles[i]->setOn(filter && *filter == filterInfos()[i].id);
}

void FilterPage::showEvent(QShowEvent* e)
{
    QWidget::showEvent(e);
    markSelected();
    if (std::exchange(m_previewsMade, true)) return;
    const QImage scene = EffectPreviews::scene({240, 135});
    for (int i = 0; i < m_tiles.size(); ++i) m_tiles[i]->setFrames({ColorTable::builtIn(filterInfos()[i].id).applied(scene)}, 0, false);
}

} // namespace fw
