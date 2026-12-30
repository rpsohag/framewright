// Developer tool: opens the real window with some media and saves pictures of it in several states.
// Usage: screenshots <output folder> <video> <video> <audio> <image> [part of a picture's name, to take only those]
#include "preview/AudioInput.h"
#include "render/TransitionPreviews.h"
#include "ui/ExportDialog.h"
#include "ui/MainWindow.h"
#include "ui/PlayerWindow.h"
#include "ui/PresetTile.h"
#include "ui/SidePanel.h"
#include "ui/SilenceDialog.h"
#include "ui/SpeechDialog.h"
#include "ui/TemplateDialog.h"
#include "ui/Theme.h"
#include "ui/TimelinePanel.h"
#include "ui/TimelineView.h"
#include "ui/VoiceDialog.h"

#include <QApplication>
#include <QImage>
#include <QPainter>
#include <QSettings>
#include <QSignalSpy>
#include <QTest>
#include <QToolButton>
#include <windows.h>

using namespace fw;

static QString g_only;

/// For things that are still being made. Not needed if only some pictures are wanted.
static void rest(int ms) { QTest::qWait(g_only.isEmpty() ? ms : std::min(ms, 300)); }

/// Asks Windows for the composed window, which includes the Direct3D preview that QWidget::grab() cannot see.
static void shoot(QWidget& w, const QString& path)
{
    if (!path.contains(g_only)) return;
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
    g_only = args.value(6);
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
    w.findChild<SidePanel*>()->showPage(SidePanel::Transitions);
    c.engine.seek(cut + 300000);
    rest(1200); // filmstrips and waveforms
    shoot(w, out + "2-clip.png");
    w.findChild<SidePanel*>()->showPage(SidePanel::Audio);
    c.addSound("sunny-day", Controller::Placement{.start = 0});
    c.addSound("whoosh", Controller::Placement{.start = cut - 400000});
    rest(6000); // the music is made on first use
    for (const auto& t : c.session.project().tracks)
        for (const auto& k : t.clips)
            if (c.session.project().clipLabel(k).startsWith("Sunny")) {
                c.session.select({k.id});
                c.session.edit("Fades", [id = k.id](Project& p) { return ops::setFade(p, id, ops::Edge::Start, 2 * kSecond) && ops::setFade(p, id, ops::Edge::End, 6 * kSecond); });
                break;
            }
    w.timeline()->view()->zoomToFit();
    if (auto* listen = w.findChild<QWidget*>("sound-late-night")) listen->findChild<QToolButton*>()->click();
    rest(4000);
    shoot(w, out + "2b-audio.png");
    if (auto* page = w.findChild<QWidget*>("sound-late-night")) page->findChild<QToolButton*>()->click();
    w.findChild<SidePanel*>()->showPage(SidePanel::Text);
    c.engine.seek(kSecond);
    c.addTextClip(0);
    shoot(w, out + "3-text.png");
    w.findChild<SidePanel*>()->showPage(SidePanel::Stickers);
    c.addSticker("subscribe", Controller::Placement{.start = kSecond, .automatic = true, .position = QPointF(0, 0.33)});
    c.addSticker("in-love", Controller::Placement{.start = kSecond, .automatic = true, .position = QPointF(0.3, -0.2)});
    rest(1500);
    shoot(w, out + "3b-stickers.png");
    w.findChild<SidePanel*>()->showPage(SidePanel::Effects);
    c.placeEffect(EffectType::NextPage, c.session.project().trackIndexOfClip(clipOf(0)), 4 * kSecond);
    c.placeEffect(EffectType::HeartDrift, c.session.project().trackIndexOfClip(clipOf(0)), kSecond / 2);
    rest(3000); // the previews are made on first use
    shoot(w, out + "3c-effects.png");
    w.findChild<SidePanel*>()->showPage(SidePanel::Filters);
    c.session.select({clipOf(0)});
    c.applyFilter("tealOrange");
    shoot(w, out + "3e-filters.png");
    c.applyFilter({});
    c.session.edit("Keyframes", [id = clipOf(0)](Project& p) {
        p.clip(id)->keyframes = {{.offset = kSecond, .scale = 0.4, .rotation = -20}, {.offset = 3 * kSecond, .posX = 0.2, .scale = 0.8}, {.offset = 5 * kSecond}};
        return true;
    });
    c.engine.seek(c.session.project().clip(clipOf(0))->start + 3 * kSecond);
    shoot(w, out + "3f-keyframes.png");
    c.session.undo();
    {
        AudioInput::substitute = [] { return nullptr; }; // no picture is worth listening in
        VoiceDialog d(&c, &w);
        d.show();
        shoot(d, out + "3i-voice.png");
    }
    {
        SpeechDialog d(&c, &w);
        d.show();
        shoot(d, out + "3j-speech.png");
    }
    {
        SilenceDialog d(&c, &w);
        d.show();
        rest(500);
        c.mark({{kSecond, 2 * kSecond}, {4 * kSecond, 5 * kSecond}, {7 * kSecond, 7 * kSecond + kSecond / 2}});
        shoot(d, out + "3g-silence.png");
        shoot(w, out + "3h-silence-marks.png");
    }
    w.findChild<SidePanel*>()->showPage(SidePanel::Templates);
    if (QString("3k-templates.png 3l-template-dialog.png").contains(g_only)) {
        QTest::qWait(8000); // the previews are made on first use
        shoot(w, out + "3k-templates.png");
        TemplateDialog d(&c, *videoTemplate("top-three"), static_cast<PresetTile*>(w.findChild<QAbstractButton*>("template-top-three"))->frames(), &w);
        d.show();
        shoot(d, out + "3l-template-dialog.png");
    }
    w.findChild<SidePanel*>()->showPage(SidePanel::Captions);
    c.engine.seek(7 * kSecond);
    c.addCaptions(captionsFromText("Today I will show you something new\nFollow along with me", 7 * kSecond));
    c.setCaptionStyle(c.session.selection(), 6);
    c.engine.seek(7 * kSecond + 700000);
    for (const auto& id : c.session.selection())
        if (c.session.project().clip(id)->start == 7 * kSecond) {
            c.session.select({id});
            break;
        }
    rest(3000); // the previews are made on first use
    shoot(w, out + "3d-captions.png");
    c.session.select({});
    w.resize(1000, 640);
    shoot(w, out + "4-small.png");
    w.findChild<SidePanel*>()->showPage(SidePanel::Text);
    c.engine.seek(3 * kSecond);
    c.actions.playerWindow->trigger();
    for (auto* top : QApplication::topLevelWidgets())
        if (auto* player = qobject_cast<PlayerWindow*>(top)) {
            shoot(*player, out + "7-player.png");
            player->setFullScreen(true);
            rest(500);
            shoot(*player, out + "8-fullscreen.png");
            // The controls are a window of their own, so they get their own picture.
            if (auto* bar = player->findChild<QFrame*>("playerBar")) bar->grab().save(out + "9-player-bar.png");
            player->close();
            break;
        }
    rest(200);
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
