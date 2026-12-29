#include "render/TransitionPreviews.h"

#include "core/Log.h"
#include "render/Compositor.h"

#include <QElapsedTimer>
#include <QPainter>
#include <QPainterPath>

namespace fw {
namespace {

/// Two simple landscapes with clearly different colours, so it is easy to see which picture is which.
QImage scene(QSize size, bool day)
{
    QImage img(size, QImage::Format_RGB32);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(size.width() / 160.0, size.height() / 90.0);
    QLinearGradient sky(0, 0, 0, 90);
    sky.setColorAt(0, day ? QColor(0xff, 0x9a, 0x72) : QColor(0x1d, 0x2f, 0x4d));
    sky.setColorAt(1, day ? QColor(0xff, 0xd9, 0x9c) : QColor(0x4b, 0x7a, 0xa8));
    p.fillRect(0, 0, 160, 90, sky);
    p.setPen(Qt::NoPen);
    p.setBrush(day ? QColor(0xff, 0xf3, 0xd6) : QColor(0xdc, 0xe8, 0xf5));
    p.drawEllipse(QPointF(day ? 52 : 112, day ? 40 : 26), day ? 15 : 9, day ? 15 : 9);
    const auto ridge = [&](const QColor& c, std::initializer_list<QPointF> points) {
        QPainterPath path(QPointF(0, 90));
        for (const auto& q : points) path.lineTo(q);
        path.lineTo(160, 90);
        p.fillPath(path, c);
    };
    if (day) {
        ridge(QColor(0xc9, 0x55, 0x4a), {{0, 62}, {38, 50}, {80, 66}, {124, 48}, {160, 60}});
        ridge(QColor(0x7e, 0x2f, 0x46), {{0, 78}, {50, 68}, {104, 80}, {160, 70}});
    } else {
        ridge(QColor(0x2b, 0x4c, 0x6f), {{0, 58}, {30, 30}, {58, 60}, {88, 36}, {126, 64}, {160, 44}});
        ridge(QColor(0x14, 0x24, 0x3a), {{0, 74}, {44, 56}, {92, 78}, {130, 62}, {160, 76}});
    }
    return img;
}

} // namespace

TransitionPreviews TransitionPreviews::render(QSize size)
{
    QElapsedTimer clock;
    clock.start();
    TransitionPreviews out;
    QString error;
    auto device = D3DDevice::create(&error);
    const auto compositor = device ? Compositor::create(std::move(device), &error) : nullptr;
    if (!compositor) {
        qCWarning(lcRender) << "No transition previews:" << error;
        return out;
    }
    const QImage from = scene(size, false), to = scene(size, true);
    for (int i = 1; i < kTransitionCount; ++i)
        for (int f = 0; f < kFrames; ++f) out.frames[TransitionType(i)].append(compositor->transitionFrame(TransitionType(i), double(f) / (kFrames - 1), from, to));
    qCInfo(lcRender) << "Transition previews took" << clock.elapsed() << "ms";
    return out;
}

} // namespace fw
