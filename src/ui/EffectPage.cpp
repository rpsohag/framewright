#include "ui/EffectPage.h"

#include "render/EffectPreviews.h"
#include "ui/Controller.h"
#include "ui/PresetTile.h"
#include "ui/Theme.h"

#include <QFutureWatcher>
#include <QPromise>
#include <QThreadPool>

namespace fw {

EffectPage::EffectPage(Controller* c, QWidget* parent) : CategoryPage(parent), m_c(c)
{
    QList<Item> items;
    for (const auto& info : effectInfos()) {
        auto* t = new PresetTile(info.name, mime::kEffect, int(info.type), [](QPainter& p, QRectF r) {
            theme::icon("effect", theme::kTextFaint).paint(&p, QRectF(r.center() - QPointF(10, 10), QSizeF(20, 20)).toRect()); // until the previews are ready
        });
        t->setObjectName("effect-" + info.id);
        t->setToolTip(QStringLiteral("%1. Click to add it at the playhead, or drag it to any time on the timeline.").arg(info.name));
        connect(t, &QAbstractButton::clicked, c, [c, type = info.type] { c->applyEffect(type); });
        m_tiles.append(t);
        items.append({info.name, info.category, info.keywords, t});
    }
    build({"effect", "Search effects", "Click to add at the playhead, or drag to the timeline. Drag the edges of the block to make it longer or shorter.",
           "No effects found. Try another word, such as film, shake or love."}, items);
    connect(&c->session, &EditorSession::projectChanged, this, &EffectPage::markSelected);
    connect(&c->session, &EditorSession::selectionChanged, this, &EffectPage::markSelected);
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
    // Each tile gets its pictures as soon as they are made. Nothing more is made once the page is gone.
    auto* watcher = new QFutureWatcher<EffectPreviews>(this);
    connect(watcher, &QFutureWatcherBase::resultReadyAt, this, [this, watcher](int i) { m_tiles[i]->setFrames(watcher->resultAt(i).frames, 0.4, false); });
    connect(watcher, &QFutureWatcherBase::finished, watcher, &QObject::deleteLater);
    connect(this, &QObject::destroyed, [future = promise->future()]() mutable { future.cancel(); });
    promise->start();
    watcher->setFuture(promise->future());
    QThreadPool::globalInstance()->start([promise] {
        EffectPreviews::render({160, 90}, [&](EffectPreviews one) { return promise->addResult(std::move(one)) && !promise->isCanceled(); });
        promise->finish();
    });
}

} // namespace fw
