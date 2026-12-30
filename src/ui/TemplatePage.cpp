#include "ui/TemplatePage.h"

#include "render/TemplatePreviews.h"
#include "ui/Controller.h"
#include "ui/PresetTile.h"
#include "ui/TemplateDialog.h"
#include "ui/Theme.h"

#include <QFutureWatcher>
#include <QPromise>
#include <QThreadPool>

namespace fw {

TemplatePage::TemplatePage(Controller* c, QWidget* parent) : CategoryPage(parent)
{
    QList<Item> items;
    for (const auto& info : videoTemplates()) {
        auto* t = new PresetTile(info.name, {}, 0, [](QPainter& p, QRectF r) {
            theme::icon("template", theme::kTextFaint).paint(&p, QRectF(r.center() - QPointF(10, 10), QSizeF(20, 20)).toRect()); // until the previews are ready
        });
        t->setObjectName("template-" + info.id);
        t->setToolTip(QStringLiteral("%1. Click to make a video like this from your own pictures and videos.").arg(info.name));
        connect(t, &QAbstractButton::clicked, this, [this, c, t, &info] {
            c->engine.pause();
            TemplateDialog(c, info, t->frames(), window()).exec();
        });
        m_tiles.append(t);
        items.append({info.name, info.category, info.keywords, t});
    }
    build({.id = "template", .search = "Search templates", .hint = "Click a template, choose your pictures and videos, and get a finished video that you can change as you like.",
           .nothing = "No templates found. Try another word, such as travel, birthday or sale.", .cell = {100, 136}}, items);
}

void TemplatePage::showEvent(QShowEvent* e)
{
    QWidget::showEvent(e);
    loadPreviews();
}

void TemplatePage::loadPreviews()
{
    if (std::exchange(m_previewsRequested, true)) return;
    auto promise = std::make_shared<QPromise<TemplatePreviews>>();
    // Each tile gets its pictures as soon as they are made. Nothing more is made once the page is gone.
    auto* watcher = new QFutureWatcher<TemplatePreviews>(this);
    connect(watcher, &QFutureWatcherBase::resultReadyAt, this, [this, watcher](int i) { m_tiles[i]->setFrames(watcher->resultAt(i).frames, 0.1, true, true); });
    connect(watcher, &QFutureWatcherBase::finished, watcher, &QObject::deleteLater);
    connect(this, &QObject::destroyed, [future = promise->future()]() mutable { future.cancel(); });
    promise->start();
    watcher->setFuture(promise->future());
    QThreadPool::globalInstance()->start([promise] {
        const auto sticker = [](const QString& id) {
            const auto* s = StickerLibrary::find(id);
            return s ? StickerLibrary::render(*s, 320) : QImage();
        };
        TemplatePreviews::render(192, sticker, [&](TemplatePreviews one) { return promise->addResult(std::move(one)) && !promise->isCanceled(); });
        promise->finish();
    });
}

} // namespace fw
