#include "render/TemplatePreviews.h"

#include "core/Log.h"
#include "render/Compositor.h"
#include "render/EffectPreviews.h"

#include <QElapsedTimer>
#include <QPainter>
#include <QPainterPath>
#include <QTemporaryDir>

namespace fw {
namespace {

QImage draw(QSize size, const QColor& top, const QColor& bottom, const std::function<void(QPainter&)>& paint)
{
    QImage img(size, QImage::Format_RGB32);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(size.width() / 160.0, size.height() / 90.0);
    QLinearGradient sky(0, 0, 0, 60);
    sky.setColorAt(0, top);
    sky.setColorAt(1, bottom);
    p.fillRect(0, 0, 160, 90, sky);
    p.setPen(Qt::NoPen);
    paint(p);
    return img;
}

} // namespace

QList<QImage> TemplatePreviews::scenes(QSize size)
{
    // What matters is in the middle, so that it is also seen in an upright video.
    const QImage beach = draw(size, QColor(0xf2, 0x7a, 0x54), QColor(0xff, 0xd9, 0x8f), [](QPainter& p) {
        p.setBrush(QColor(0xff, 0xf3, 0xcf));
        p.drawEllipse(QPointF(80, 44), 15, 15);
        p.fillRect(QRectF(0, 50, 160, 24), QColor(0x2b, 0x7f, 0xa3));
        for (int i = 0; i < 4; ++i) p.fillRect(QRectF(80 - 13 + i * 2.5, 53 + i * 5, 26 - i * 5, 1.6), QColor(0xff, 0xe2, 0xa6, 220));
        p.fillRect(QRectF(0, 74, 160, 16), QColor(0xe8, 0xc0, 0x86));
        p.setBrush(QColor(0xf7, 0xf3, 0xea));
        p.drawPolygon(QPolygonF({{92, 58}, {92, 34}, {107, 58}}));
        p.setBrush(QColor(0x7b, 0x34, 0x2c));
        p.drawPolygon(QPolygonF({{84, 60}, {110, 60}, {105, 66}, {89, 66}}));
    });
    const QImage city = draw(size, QColor(0x17, 0x1c, 0x46), QColor(0x8a, 0x3f, 0x86), [](QPainter& p) {
        p.setBrush(QColor(0xf5, 0xee, 0xd8));
        p.drawEllipse(QPointF(98, 17), 7, 7);
        const std::tuple<int, int, int> houses[] = {{0, 18, 40}, {20, 15, 56}, {37, 20, 34}, {59, 17, 60}, {78, 14, 44}, {94, 19, 54}, {115, 16, 36}, {133, 27, 50}};
        for (int h = 0; const auto& [x, w, tall] : houses) {
            p.fillRect(QRectF(x, 90 - tall, w, tall), h % 2 ? QColor(0x23, 0x28, 0x52) : QColor(0x2e, 0x2b, 0x60));
            for (int row = 0; row < tall / 7 - 1; ++row)
                for (int column = 0; column < w / 5; ++column)
                    if ((row * 7 + column * 5 + h * 3) % 4) p.fillRect(QRectF(x + 2 + column * 5, 90 - tall + 4 + row * 7, 2.4, 3.2), QColor(0xff, 0xd0, 0x6e));
            ++h;
        }
    });
    const QImage flowers = draw(size, QColor(0xa9, 0xdc, 0xd2), QColor(0xe9, 0xf5, 0xd6), [](QPainter& p) {
        p.fillRect(QRectF(0, 66, 160, 24), QColor(0x5d, 0xa3, 0x55));
        const std::tuple<double, double, double, QColor> all[] = {{20, 50, 9, QColor(0xf0, 0x8a, 0xb4)}, {50, 40, 11, QColor(0xf7, 0xb7, 0x33)}, {80, 32, 16, QColor(0xe8, 0x4a, 0x6f)},
                                                                  {112, 44, 11, QColor(0x8e, 0x6b, 0xd8)}, {142, 50, 9, QColor(0xf0, 0x8a, 0xb4)}};
        for (const auto& [x, y, r, color] : all) {
            p.setPen(QPen(QColor(0x3b, 0x7a, 0x3c), 2));
            p.drawLine(QPointF(x, y), QPointF(x, 82));
            p.setPen(Qt::NoPen);
            p.setBrush(color);
            for (int i = 0; i < 6; ++i) p.drawEllipse(QPointF(x + r * 0.62 * std::cos(i * 1.0472), y + r * 0.62 * std::sin(i * 1.0472)), r * 0.46, r * 0.46);
            p.setBrush(QColor(0xff, 0xf1, 0xb8));
            p.drawEllipse(QPointF(x, y), r * 0.36, r * 0.36);
        }
    });
    return {EffectPreviews::scene(size), beach, flowers, city};
}

void TemplatePreviews::render(int side, const std::function<QImage(const QString&)>& sticker, const std::function<bool(TemplatePreviews)>& ready)
{
    QElapsedTimer clock;
    clock.start();
    QString error;
    auto device = D3DDevice::create(&error);
    const auto compositor = device ? Compositor::create(std::move(device), &error) : nullptr;
    const QTemporaryDir folder;
    if (!compositor || !folder.isValid()) {
        qCWarning(lcRender) << "No template previews:" << error << folder.errorString();
        return;
    }
    // The program reads media from files, so these become some for a moment.
    QList<MediaAsset> assets;
    const auto keep = [&](const QString& name, const QImage& img) {
        const QString path = folder.filePath(name + ".png");
        if (img.isNull() || !img.save(path)) return QString();
        assets.append({.id = newId(), .path = path, .name = name, .kind = MediaKind::Image, .width = img.width(), .height = img.height()});
        return assets.last().id;
    };
    TemplateChoices choices;
    for (int i = 0; const auto& scene : scenes({640, 360})) choices.media.append(keep(QString::number(i++), scene));
    QHash<QString, QString> stickers;
    for (const auto& t : videoTemplates()) {
        for (const auto& s : t.stickers)
            if (!stickers.contains(s.id)) stickers.insert(s.id, keep("sticker-" + s.id, sticker(s.id)));
        choices.words.clear();
        choices.stickers.clear();
        for (const auto& text : t.texts) choices.words.append(text.words);
        for (const auto& s : t.stickers) choices.stickers.append(stickers.value(s.id));
        choices.format = t.format;
        Project p = Project::create();
        p.assets = assets;
        ops::addTemplate(p, t, choices);
        // Drawn larger and then scaled down, or thin letters would break up.
        const QSize size = t.format.scaled(side, side, Qt::KeepAspectRatio);
        const auto target = RenderTarget::create(compositor->device().device.Get(), size.width() * 2, size.height() * 2);
        if (!target) return;
        TemplatePreviews one{.id = t.id};
        for (int f = 0; f < kFrames; ++f) {
            compositor->render(p, TimeUs((f + 0.5) * double(p.duration()) / kFrames), target);
            const QImage img = target.toImage(compositor->device().context.Get());
            if (img.isNull()) break;
            one.frames.append(img.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB16, Qt::PreferDither));
        }
        if (!ready(std::move(one))) return;
        choices.media.append(choices.media.takeFirst()); // or they would all begin with the same one
    }
    qCInfo(lcRender) << "Template previews took" << clock.elapsed() << "ms";
}

} // namespace fw
