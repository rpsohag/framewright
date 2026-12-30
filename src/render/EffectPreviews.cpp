#include "render/EffectPreviews.h"

#include "core/Log.h"
#include "render/Compositor.h"

#include <QElapsedTimer>
#include <QPainter>
#include <QPainterPath>
#include <thread>

namespace fw {

QImage EffectPreviews::scene(QSize size)
{
    QImage img(size, QImage::Format_RGB32);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(size.width() / 160.0, size.height() / 90.0);
    QLinearGradient sky(0, 0, 0, 62);
    sky.setColorAt(0, QColor(0x3f, 0x8f, 0xd6));
    sky.setColorAt(1, QColor(0xf7, 0xdc, 0xb4));
    p.fillRect(0, 0, 160, 90, sky);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0xff, 0xf6, 0xdc));
    p.drawEllipse(QPointF(28, 22), 8, 8);
    p.setBrush(QColor(255, 255, 255, 210));
    for (const auto& [x, y, r] : {std::tuple{120., 16., 5.}, {127., 14., 7.}, {135., 17., 5.}, {52., 31., 3.5}, {57., 30., 5.}, {63., 32., 3.5}}) p.drawEllipse(QPointF(x, y), r * 1.3, r * 0.8);
    const auto ridge = [&](const QColor& c, std::initializer_list<QPointF> points) {
        QPainterPath path(QPointF(0, 90));
        for (const auto& q : points) path.lineTo(q);
        path.lineTo(160, 90);
        p.fillPath(path, c);
    };
    ridge(QColor(0x6d, 0x86, 0xa8), {{0, 52}, {22, 38}, {44, 54}, {74, 34}, {102, 55}, {132, 40}, {160, 54}});
    ridge(QColor(0x4e, 0x9a, 0x58), {{0, 62}, {40, 56}, {84, 64}, {124, 57}, {160, 62}});
    ridge(QColor(0x2f, 0x6f, 0x46), {{0, 76}, {50, 70}, {100, 79}, {160, 72}});
    for (const auto& [x, y, h] : {std::tuple{14., 78., 24.}, {27., 80., 17.}, {140., 80., 26.}, {152., 82., 18.}}) {
        p.setBrush(QColor(0x5a, 0x3c, 0x2a));
        p.drawRect(QRectF(x - 1, y - 3, 2, 6));
        p.setBrush(QColor(0x1d, 0x4d, 0x35));
        p.drawPolygon(QPolygonF({{x - h * 0.28, y - 2}, {x, y - h}, {x + h * 0.28, y - 2}}));
    }
    // A balloon in the middle, with strong colours and clear edges.
    QPainterPath balloon(QPointF(82, 60));
    balloon.cubicTo(70, 48, 62, 42, 62, 30);
    balloon.cubicTo(62, 4, 102, 4, 102, 30);
    balloon.cubicTo(102, 42, 94, 48, 82, 60);
    p.fillPath(balloon, QColor(0xe8, 0x3f, 0x4b));
    p.save();
    p.setClipPath(balloon);
    p.setBrush(QColor(0xff, 0xc9, 0x3c));
    p.drawEllipse(QPointF(82, 32), 12, 30);
    p.setBrush(QColor(0xf7, 0xf3, 0xea));
    p.drawEllipse(QPointF(82, 32), 4.5, 30);
    p.restore();
    p.setPen(QPen(QColor(0x4a, 0x33, 0x28), 0.7));
    p.drawLine(QPointF(79, 57), QPointF(79, 64));
    p.drawLine(QPointF(85, 57), QPointF(85, 64));
    p.setBrush(QColor(0x9a, 0x62, 0x35));
    p.drawRoundedRect(QRectF(78, 63, 8, 6), 1, 1);
    return img;
}

void EffectPreviews::render(QSize size, const std::function<bool(EffectPreviews)>& ready)
{
    QElapsedTimer clock;
    clock.start();
    QString error;
    auto device = D3DDevice::create(&error);
    const auto compositor = device ? Compositor::create(std::move(device), &error) : nullptr;
    if (!compositor) {
        qCWarning(lcRender) << "No effect previews:" << error;
        return;
    }
    const std::jthread compiling([](std::stop_token stop) { Compositor::prepareEffects(stop); });
    // Larger than needed and then scaled down, or fine lines and grain would look coarser than they are.
    const QImage picture = scene(size * 3);
    for (const auto& info : effectInfos()) {
        EffectPreviews one{.type = info.type};
        for (int f = 0; f < kFrames; ++f) {
            const QImage img = compositor->effectFrame({.type = info.type, .amount = info.amount}, f * kFrameSeconds, picture);
            if (img.isNull()) break;
            // Two bytes for a pixel instead of four, because there are thousands of these.
            one.frames.append(img.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB16, Qt::PreferDither));
        }
        if (!ready(std::move(one))) return;
    }
    qCInfo(lcRender) << "Effect previews took" << clock.elapsed() << "ms";
}

} // namespace fw
