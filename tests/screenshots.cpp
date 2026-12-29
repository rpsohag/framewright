// Developer tool: opens the real window with some media and saves pictures of it in several states.
// Usage: screenshots <output folder> <video> <video> <audio> <image>
#include "render/TransitionPreviews.h"
#include "ui/ExportDialog.h"
#include "ui/MainWindow.h"
#include "ui/SidePanel.h"
#include "ui/Theme.h"
#include "ui/TimelinePanel.h"
#include "ui/TimelineView.h"

#include <QApplication>
#include <QImage>
#include <QPainter>
#include <QSettings>
#include <QSignalSpy>
#include <QTest>
#include <windows.h>

using namespace fw;

/// Asks Windows for the composed window, which includes the Direct3D preview that QWidget::grab() cannot see.
static void shoot(QWidget& w, const QString& path)
{
    QTest::qWait(500);
    const auto hwnd = reinterpret_cast<HWND>(w.winId());
    RECT r;
    GetWindowRect(hwnd, &r);
    QImage img(r.right - r.left, r.bottom - r.top, QImage::Format_RGB32);
    const HDC screen = GetDC(nullptr), dc = CreateCompatibleDC(screen);
    const HBITMAP bmp = CreateCompatibleBitmap(screen, img.width(), img.height());
    const auto old = SelectObject(dc, bmp);
    PrintWindow(hwnd, dc, 2 /* PW_RENDERFULLCONTENT */);
    SelectObject(dc, old);
    BITMAPINFO info{};
    info.bmiHeader = {sizeof(BITMAPINFOHEADER), img.width(), -img.height(), 1, 32, BI_RGB, 0, 0, 0, 0, 0};
    GetDIBits(dc, bmp, 0, UINT(img.height()), img.bits(), &info, DIB_RGB_COLORS);
    DeleteObject(bmp);
    DeleteDC(dc);
    ReleaseDC(nullptr, screen);
    if (!img.save(path)) qWarning() << "Could not save" << path;
}

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    const QStringList args = QApplication::arguments();
    if (args.size() < 6) return 2;
    const QString out = args[1] + '/';
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, args[1]);
    QApplication::setOrganizationName("shots");
    QApplication::setApplicationName("shots");
    theme::apply(app);
    MainWindow w;
    auto& c = w.controller();
    c.engine.setMuted(true);
    w.resize(1360, 820);
    w.show();
    shoot(w, out + "1-empty.png");

    QSignalSpy done(&c.media, &MediaService::importsFinished);
    c.importFiles(args.mid(2, 4));
    done.wait(20000);
    QStringList ids;
    for (const auto& a : c.session.project().assets) ids.append(a.id);
    c.addAssetsToTimeline(ids);
    const auto clipOf = [&](int asset) {
        for (const auto& t : c.session.project().tracks)
            for (const auto& k : t.clips)
                if (k.assetId == ids[asset]) return k.id;
        return QString();
    };
    w.timeline()->view()->zoomToFit();
    c.session.select({clipOf(1)});
    c.applyTransition(TransitionType::Glitch);
    c.placeTransition(TransitionType::Flash, 0, 2 * kSecond);
    c.placeTransition(TransitionType::Dissolve, 0, 13 * kSecond);
    c.placeTransition(TransitionType::Spin, 0, 10700000);
    const TimeUs cut = c.session.project().clip(clipOf(1))->start;
    w.findChild<SidePanel*>()->showPage(2);
    c.engine.seek(cut + 300000);
    QTest::qWait(1200); // filmstrips and waveforms
    shoot(w, out + "2-clip.png");
    c.engine.seek(kSecond);
    c.addTextClip(0);
    shoot(w, out + "3-text.png");
    c.session.select({});
    w.resize(1000, 640);
    shoot(w, out + "4-small.png");
    ExportDialog d(c.session.snapshot(), "C:/Videos/Holiday.mp4", &w);
    d.show();
    shoot(d, out + "5-export.png");

    // Every transition at five moments, two per row.
    const auto previews = TransitionPreviews::render({160, 90});
    QImage sheet(2 * 5 * 112 + 20, 14 * 82, QImage::Format_RGB32);
    sheet.fill(Qt::black);
    QPainter p(&sheet);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.setPen(Qt::white);
    for (int i = 1; i < kTransitionCount; ++i) {
        const int x = (i - 1) % 2 * (5 * 112 + 20), y = (i - 1) / 2 * 82;
        for (int f = 0; f < 5; ++f) p.drawImage(QRectF(x + f * 112, y, 110, 62), previews.frames[TransitionType(i)].value(1 + f * 2));
        p.drawText(x + 2, y + 75, transitionName(TransitionType(i)));
    }
    p.end();
    sheet.save(out + "6-transitions.png");
    return 0;
}
