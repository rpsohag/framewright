#include "core/ProjectFile.h"
#include "media/AudioDecoder.h"
#include "preview/AudioInput.h"
#include "ui/ExportDialog.h"
#include "ui/Inspector.h"
#include "ui/MainWindow.h"
#include "ui/MediaBin.h"
#include "ui/PlayerWindow.h"
#include "ui/PresetTile.h"
#include "ui/PreviewPanel.h"
#include "ui/SidePanel.h"
#include "ui/SilenceDialog.h"
#include "ui/SpeechDialog.h"
#include "ui/TemplateDialog.h"
#include "ui/Theme.h"
#include "ui/TimelinePanel.h"
#include "ui/TimelineView.h"
#include "ui/VoiceDialog.h"
#include "ui/Widgets.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDropEvent>
#include <QFileInfo>
#include <QLineEdit>
#include <QListView>
#include <QListWidget>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScreen>
#include <QScrollBar>
#include <QSettings>
#include <QSignalSpy>
#include <QSlider>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QThread>
#include <QToolButton>
#include <QUrl>

using namespace fw;

static QString media(const char* name) { return qEnvironmentVariable("FRAMEWRIGHT_TEST_MEDIA") + "/" + name; }

/// Beeps for a moment each time the video is half a second into a second, as somebody would who watches it.
class Beeper : public AudioInput {
public:
    explicit Beeper(PlaybackEngine& e) : m_engine(e), m_heard(clock()) {}
    bool read(std::vector<float>& samples, TimeUs& time) override
    {
        QThread::msleep(10);
        const TimeUs now = clock(), at = m_engine.position();
        time = m_heard;
        samples.assign(std::size_t((now - m_heard) * 48 / 1000), 0.0f);
        if (m_engine.isPlaying())
            for (std::size_t i = 0; i < samples.size(); ++i)
                if ((at - now + time + TimeUs(i) * 1000 / 48) % kSecond / 100000 == 5) samples[i] = i % 40 < 20 ? 0.5f : -0.5f;
        m_heard += TimeUs(samples.size()) * 1000 / 48;
        return true;
    }

private:
    PlaybackEngine& m_engine;
    TimeUs m_heard;
};

/// Drives the real window with mouse and keyboard events, as a user would.
class TestUi : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;
    std::unique_ptr<MainWindow> m_window;
    TimelineView* m_view = nullptr;

    EditorSession& session() { return m_window->controller().session; }
    const Project& project() { return session().project(); }
    QWidget* canvas() { return m_view->viewport(); }
    QPoint middle(const QString& clip) { return m_view->clipRect(clip).center().toPoint(); }
    void drag(QPoint from, QPoint to, Qt::KeyboardModifiers mods = {})
    {
        QTest::mousePress(canvas(), Qt::LeftButton, mods, from);
        for (int i = 1; i <= 5; ++i) QTest::mouseMove(canvas(), from + (to - from) * i / 5);
        QTest::mouseRelease(canvas(), Qt::LeftButton, mods, to);
    }
    /// Shortcuts only act in the active window, and on a desktop in use another program can come to the front mid-test.
    void shortcut(Qt::Key key, Qt::KeyboardModifiers mods = {})
    {
        QVERIFY(activate(m_window.get()));
        QTest::keyClick(m_window.get(), key, mods);
    }
    /// Asks more than once, because somebody may be working in another program.
    static bool activate(QWidget* w)
    {
        for (int i = 0; i < 20; ++i) {
            w->raise();
            w->activateWindow();
            if (QTest::qWaitForWindowActive(w, 1000)) return true;
        }
        return false;
    }
    void importAll(const QStringList& files)
    {
        QSignalSpy done(&m_window->controller().media, &MediaService::importsFinished);
        m_window->controller().importFiles(files);
        QVERIFY(done.wait(20000));
    }
    QString assetId(const char* name)
    {
        for (const auto& a : project().assets)
            if (a.name == name) return a.id;
        return {};
    }

private slots:
    void initTestCase()
    {
        // Settings go to a throwaway file, never to the registry.
        QApplication::setOrganizationName("FramewrightTest");
        QApplication::setApplicationName("FramewrightTest");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_dir.path());
        theme::apply(*qApp);
    }
    void init()
    {
        m_window = std::make_unique<MainWindow>();
        m_window->resize(1280, 800);
        m_window->controller().engine.setMuted(true);
        m_window->show();
        QVERIFY(QTest::qWaitForWindowExposed(m_window.get()));
        m_view = m_window->timeline()->view();
    }
    void cleanup() { m_window.reset(); }

    void importAndAddByDoubleClick()
    {
        importAll({media("red.mp4"), media("tone.wav"), media("green.png"), media("broken.mp4")});
        QCOMPARE(project().assets.size(), 3);
        QCOMPARE(project().assets[0].name, "red.mp4"); // in the order chosen, not the order probing finished
        QCOMPARE(project().assets[1].name, "tone.wav");
        QCOMPARE(project().assets[2].name, "green.png");
        auto* banner = m_window->findChild<Banner*>();
        QVERIFY(banner->isVisible()); // the broken file is reported
        auto* list = m_window->findChild<MediaBin*>()->findChild<QListView*>();
        QCOMPARE(list->model()->rowCount(), 3);
        QTRY_COMPARE(list->visualRect(list->model()->index(0, 0)).top(), list->visualRect(list->model()->index(1, 0)).top()); // at least two columns
        for (int row = 0; row < 3; ++row) {
            const QPoint at = list->visualRect(list->model()->index(row, 0)).center();
            QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, at);
            QTest::mouseDClick(list->viewport(), Qt::LeftButton, {}, at);
        }
        int clips = 0;
        for (const auto& t : project().tracks) clips += int(t.clips.size());
        QCOMPARE(clips, 3);
        QCOMPARE(project().width, 1280); // took the format of the first video or kept the default for others
    }

    void editWithMouseAndKeys()
    {
        auto& c = m_window->controller();
        importAll({media("red.mp4"), media("blue_1000hz.mp4")});
        c.addAssetsToTimeline({assetId("red.mp4"), assetId("blue_1000hz.mp4")});
        QCOMPARE(project().tracks[0].clips.size(), 2);
        const QString red = project().tracks[0].clips[0].id, blue = project().tracks[0].clips[1].id;

        // Click selects; the ruler moves the playhead; S splits there.
        QTest::mouseClick(canvas(), Qt::LeftButton, {}, middle(red));
        QCOMPARE(session().selection(), QSet<QString>{red});
        QTest::mouseClick(canvas(), Qt::LeftButton, {}, QPoint(int(m_view->xAt(2 * kSecond)), 10));
        QVERIFY(std::abs(c.playhead() - 2 * kSecond) < 100000);
        shortcut(Qt::Key_S);
        QCOMPARE(project().tracks[0].clips.size(), 3);
        shortcut(Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(project().tracks[0].clips.size(), 2);

        // Drag the end edge left: trims. The next clip stays put.
        const TimeUs blueStart = project().clip(blue)->start;
        const QRectF r = m_view->clipRect(red);
        drag(QPoint(int(r.right()) - 2, int(r.center().y())), QPoint(int(r.right()) - 62, int(r.center().y())), Qt::AltModifier);
        QVERIFY(std::abs(project().clip(red)->duration - 3 * kSecond) < 150000); // 60 px at 60 px/s
        QCOMPARE(project().clip(blue)->start, blueStart);

        // Drag the second clip near the first: snaps to its end.
        const double gap = m_view->clipRect(blue).left() - m_view->clipRect(red).right();
        drag(middle(blue), middle(blue) - QPoint(int(gap) - 4, 0));
        QCOMPARE(project().clip(blue)->start, project().clip(red)->end());

        // Drag it above all tracks: gets a new track. One undo restores everything.
        const QPoint above(middle(blue).x(), int(m_view->trackRect(0).top()) - 12);
        drag(middle(blue), above);
        QCOMPARE(project().trackCount(TrackKind::Video), 2);
        QCOMPARE(project().trackIndexOfClip(blue), 0);
        shortcut(Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(project().trackCount(TrackKind::Video), 1);

        // Escape abandons a drag.
        const Project before = project();
        QTest::mousePress(canvas(), Qt::LeftButton, {}, middle(blue));
        QTest::mouseMove(canvas(), middle(blue) + QPoint(200, 0));
        QVERIFY(session().isPreviewing());
        QTest::keyClick(m_view, Qt::Key_Escape);
        QTest::mouseRelease(canvas(), Qt::LeftButton, {}, middle(blue));
        QVERIFY(project().tracks == before.tracks);

        // Marquee over everything, then delete.
        const QRectF lane = m_view->trackRect(0);
        drag(QPoint(int(m_view->clipRect(blue).right()) + 30, int(lane.bottom()) + 2), QPoint(int(lane.left()) + 2, int(lane.top()) + 5));
        QCOMPARE(session().selection().size(), 2);
        shortcut(Qt::Key_Delete);
        QVERIFY(project().isEmpty());
    }

    void singleKeyShortcutsWorkAtStartup()
    {
        QVERIFY(!qobject_cast<QLineEdit*>(QApplication::focusWidget()));
    }

    void trackHeaderButtons()
    {
        QTest::mouseClick(canvas(), Qt::LeftButton, {}, m_view->headerButton(0, 1).center().toPoint());
        QVERIFY(project().tracks[0].hidden);
        QTest::mouseClick(canvas(), Qt::LeftButton, {}, m_view->headerButton(1, 0).center().toPoint());
        QVERIFY(project().tracks[1].muted);
        QTest::mouseClick(canvas(), Qt::LeftButton, {}, m_view->headerButton(0, 2).center().toPoint());
        QVERIFY(project().tracks[0].locked);
    }

    void textEditing()
    {
        m_window->controller().addTextClip(0);
        const auto* c = m_window->controller().selectedClip();
        QVERIFY(c && c->type == ClipType::Text);
        auto* edit = m_window->findChild<QPlainTextEdit*>();
        QTRY_VERIFY(edit->hasFocus());
        QTest::keyClicks(edit, "Same shortcuts: s q w n k"); // letters must type, not trigger commands
        QCOMPARE(m_window->controller().selectedClip()->text.text, "Same shortcuts: s q w n k");
        QCOMPARE(project().tracks[0].clips.size(), 1);
        session().undo(); // all typing is one step
        QCOMPARE(m_window->controller().selectedClip()->text.text, "Your title");
    }

    void dropFromExplorerAndBin()
    {
        QMimeData files;
        files.setUrls({QUrl::fromLocalFile(media("blue_1000hz.mp4"))});
        const QPointF at(m_view->xAt(kSecond), m_view->trackRect(0).center().y());
        const auto send = [&](const QMimeData& m, QPointF pos) {
            QDragEnterEvent enter(pos.toPoint(), Qt::CopyAction, &m, Qt::LeftButton, {});
            QApplication::sendEvent(canvas(), &enter);
            QVERIFY(enter.isAccepted());
            QDropEvent drop(pos, Qt::CopyAction, &m, Qt::LeftButton, {});
            QApplication::sendEvent(canvas(), &drop);
        };
        send(files, at);
        QTRY_COMPARE_WITH_TIMEOUT(project().tracks[0].clips.size(), 1, 10000);
        const QString id = project().tracks[0].clips[0].id;
        QVERIFY(std::abs(project().clip(id)->start - kSecond) < 40000);
        QMimeData transition;
        transition.setData(mime::kTransition, "1");
        send(transition, m_view->clipRect(id).center());
        const auto& got = project().clip(id)->transitions;
        QCOMPARE(got.size(), 1);
        QCOMPARE(got[0].type, TransitionType::Dissolve);
        QVERIFY(std::abs(got[0].offset + got[0].duration / 2 - project().clip(id)->duration / 2) < 60000); // where it was dropped
    }

    void soundLibrary()
    {
        auto& c = m_window->controller();
        m_window->findChild<SidePanel*>()->showPage(SidePanel::Audio);
        const auto buttons = [&](const char* sound) { return m_window->findChild<QWidget*>(sound)->findChildren<QToolButton*>(); };
        // The + button adds at the playhead; asking twice before the file is ready adds two.
        const auto pop = buttons("sound-pop");
        QCOMPARE(pop.size(), 2);
        pop[1]->click();
        pop[1]->click();
        const auto clips = [&] {
            int n = 0;
            for (const auto& t : project().tracks) n += int(t.clips.size());
            return n;
        };
        QTRY_COMPARE_WITH_TIMEOUT(clips(), 2, 10000);
        QCOMPARE(project().assets.size(), 1);
        QCOMPARE(project().assets[0].kind, MediaKind::Audio);

        // Dropping one on the timeline.
        QMimeData m;
        m.setData(mime::kSound, "ding");
        const int track = int(project().tracks.size()) - 1;
        const QPointF to(m_view->xAt(3 * kSecond), m_view->trackRect(track).center().y());
        QDragEnterEvent enter(to.toPoint(), Qt::CopyAction, &m, Qt::LeftButton, {});
        QApplication::sendEvent(canvas(), &enter);
        QVERIFY(enter.isAccepted());
        QDropEvent drop(to, Qt::CopyAction, &m, Qt::LeftButton, {});
        QApplication::sendEvent(canvas(), &drop);
        QTRY_COMPARE_WITH_TIMEOUT(clips(), 3, 10000);
        QVERIFY(std::abs(project().tracks[track].clips.last().start - 3 * kSecond) < 100000);

        // Listening does not touch the project, and pressing again stops.
        const Project before = project();
        const auto ding = buttons("sound-ding");
        ding[0]->click();
        QVERIFY(ding[0]->accessibleName().startsWith("Stop"));
        QTRY_VERIFY_WITH_TIMEOUT(c.soundPlayer.position() > 0.1 || !ding[0]->accessibleName().startsWith("Stop"), 5000); // the latter without an audio device
        if (ding[0]->accessibleName().startsWith("Stop")) ding[0]->click();
        QVERIFY(ding[0]->accessibleName().startsWith("Listen"));
        QVERIFY(project() == before);
    }

    void libraryFilesAreMadeAgain()
    {
        auto& c = m_window->controller();
        c.addSound("click");
        QTRY_COMPARE_WITH_TIMEOUT(project().assets.size(), 1, 10000);
        const QString file = m_dir.filePath("sound.fwproj");
        // As if saved on another computer, with another user name.
        Project p = project();
        p.assets[0].path = "C:/Users/someone else/AppData/Local/" + QFileInfo(qEnvironmentVariable("FRAMEWRIGHT_DATA_DIR")).fileName() + "/sounds/Click.wav";
        QVERIFY(ProjectFile::save(p, file, nullptr));
        QVERIFY(QFile::remove(SoundLibrary::filePath(*SoundLibrary::find("click"))));
        QVERIFY(m_window->openProject(file));
        QVERIFY(!m_window->findChild<Banner*>()->isVisible());
        QTRY_VERIFY_WITH_TIMEOUT(!project().assets[0].missing, 10000);
        QVERIFY(QFileInfo::exists(project().assets[0].path));
        c.session.markSaved(file);
    }

    void captionLibrary()
    {
        importAll({media("pattern_1080p.mp4")});
        auto& c = m_window->controller();
        c.addAssetsToTimeline({project().assets[0].id});
        const QString video = project().tracks[0].clips[0].id;
        auto* side = m_window->findChild<SidePanel*>();
        side->showPage(SidePanel::Captions);
        const auto tile = [&](const char* id) { return static_cast<PresetTile*>(m_window->findChild<QAbstractButton*>(QStringLiteral("caption-") + id)); };
        const auto captions = [&] {
            QList<Clip> out;
            for (const auto& t : project().tracks)
                for (const auto& k : t.clips)
                    if (isCaption(k)) out.append(k);
            return out;
        };
        const auto now = [&] { return *c.selectedClip(); };

        // Categories and search.
        QAbstractButton* glow = nullptr;
        for (auto* b : side->findChildren<QToolButton*>("chip"))
            if (b->text() == "Glow" && b->isVisible()) glow = b;
        QVERIFY(glow && tile("classic")->isVisible());
        glow->click();
        QVERIFY(tile("neon-pink")->isVisible() && !tile("classic")->isVisible());
        auto* search = m_window->findChild<QLineEdit*>("captionSearch");
        search->setText("wedding");
        QVERIFY(tile("script")->isVisible() && !tile("neon-pink")->isVisible());
        search->clear();

        // A click adds one at the playhead, over the video, ready for typing.
        c.session.select({});
        c.engine.seek(kSecond);
        tile("karaoke")->click();
        QCOMPARE(captions().size(), 1);
        QCOMPARE(now().start, kSecond);
        QCOMPARE(now().text.caption, "karaoke");
        QVERIFY(project().trackIndexOfClip(now().id) < project().trackIndexOfClip(video));
        auto* edit = m_window->findChild<Inspector*>()->findChild<QPlainTextEdit*>();
        QVERIFY(activate(m_window.get()));
        QTRY_VERIFY(edit->hasFocus());
        QTest::keyClicks(edit, "my own words");
        QCOMPARE(now().text.text, "my own words");
        QVERIFY(tile("karaoke")->isOn() && !tile("neon-pink")->isOn());
        // Another click changes its style and not its words.
        tile("neon-pink")->click();
        QCOMPARE(captions().size(), 1);
        QCOMPARE(now().text.caption, "neon-pink");
        QCOMPARE(now().text.text, "my own words");
        QVERIFY(tile("neon-pink")->isOn() && !tile("karaoke")->isOn());

        // Its properties on the right.
        const auto spin = [&](const char* name) { return m_window->findChild<QWidget*>(name)->findChild<QDoubleSpinBox*>(); };
        spin("textOutline")->setValue(50);
        QCOMPARE(now().text.outline, 0.5 * kMaxOutline);
        spin("textGlow")->setValue(10);
        QCOMPARE(now().text.glow, 0.1);
        auto* motion = m_window->findChild<QComboBox*>("textMotion");
        motion->setCurrentIndex(motion->findData(int(TextMotion::Box)));
        emit motion->activated(motion->currentIndex());
        QCOMPARE(now().text.motion, TextMotion::Box);
        auto* match = m_window->findChild<QPushButton*>("matchCaptions");
        QVERIFY(!match->isVisible()); // there is only one

        // Moved to where nothing is shown, the playhead asks for a second one.
        c.engine.seek(5 * kSecond);
        tile("classic")->click();
        QCOMPARE(captions().size(), 2);
        QCOMPARE(now().start, 5 * kSecond);
        QVERIFY(match->isVisible());
        match->click();
        for (const auto& k : captions()) QCOMPARE(k.text.caption, "classic");
        c.actions.undo->trigger();
        QCOMPARE(captions()[0].text.caption, "neon-pink");

        // Written text, with the real dialog.
        bool opened = false;
        QTimer::singleShot(0, this, [&] {
            auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!d) return;
            auto* add = d->findChild<QPushButton*>("primary");
            opened = add && !add->isEnabled();
            d->findChild<QPlainTextEdit*>()->setPlainText("Line one\nLine two\nLine three");
            opened &= add->isEnabled();
            add->click();
        });
        c.engine.seek(20 * kSecond);
        m_window->findChild<QPushButton*>("captionWrite")->click();
        QVERIFY(opened);
        QCOMPARE(captions().size(), 5);
        QCOMPARE(session().selection().size(), 3);
        QCOMPARE(project().clip(*session().selection().cbegin())->text.caption, "classic"); // the last one used
        tile("loud")->click(); // for all three
        QCOMPARE(captions().size(), 5);
        const auto all = captions();
        QCOMPARE(std::count_if(all.cbegin(), all.cend(), [](const Clip& k) { return k.text.caption == "loud"; }), 3);
        c.actions.undo->trigger();
        c.actions.undo->trigger();
        QCOMPARE(captions().size(), 2);

        // A subtitle file, brought in like any other file.
        QFile srt(m_dir.filePath("film.srt"));
        QVERIFY(srt.open(QIODevice::WriteOnly));
        srt.write("1\n00:00:30,000 --> 00:00:31,000\nFirst\n\n2\n00:00:32,000 --> 00:00:34,000\nSecond\n");
        srt.close();
        c.importFiles({srt.fileName()});
        QCOMPARE(captions().size(), 4);
        QCOMPARE(project().assets.size(), 1);
        QFile bad(m_dir.filePath("bad.srt"));
        QVERIFY(bad.open(QIODevice::WriteOnly));
        bad.write("nothing");
        bad.close();
        QSignalSpy notes(&c, &Controller::notify);
        c.importCaptions(bad.fileName());
        c.importCaptions(m_dir.filePath("gone.srt"));
        QCOMPARE(notes.size(), 2);
        QCOMPARE(captions().size(), 4);

        // Dropped on the timeline: on a caption it changes that, on the video it goes over it.
        m_view->zoomToFit();
        QMimeData m;
        const auto style = [&](const char* id) { m.setData(mime::kCaption, QByteArray::number(captionStyle(id) - captionStyles().constData())); };
        const auto send = [&](QWidget* target, QPointF at) {
            QDragEnterEvent enter(at.toPoint(), Qt::CopyAction, &m, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(target, &enter);
            QDropEvent drop(at, Qt::CopyAction, &m, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(target, &drop);
        };
        style("golden");
        const QString first = captions()[0].id;
        send(canvas(), m_view->clipRect(first).center());
        QCOMPARE(captions().size(), 4);
        QCOMPARE(project().clip(first)->text.caption, "golden");
        send(canvas(), m_view->clipRect(video).center());
        QCOMPARE(captions().size(), 5);
        QVERIFY(project().trackIndexOfClip(now().id) < project().trackIndexOfClip(video));
        QVERIFY(now().start < 6 * kSecond);
        // Dropped on the picture: at the playhead, where the mouse is.
        c.engine.seek(50 * kSecond);
        auto* picture = m_window->findChild<PreviewSurface*>();
        send(picture, QPointF(picture->width() / 2.0, picture->height() * 0.25));
        QCOMPARE(captions().size(), 6);
        QCOMPARE(now().start, 50 * kSecond);
        QVERIFY(now().posY < -0.1);
    }

    void effectLibrary()
    {
        importAll({media("pattern_1080p.mp4"), media("tone.mp3")});
        auto& c = m_window->controller();
        auto* side = m_window->findChild<SidePanel*>();
        side->showPage(SidePanel::Effects);
        const auto tile = [&](const char* id) { return static_cast<PresetTile*>(m_window->findChild<QAbstractButton*>(QStringLiteral("effect-") + id)); };
        QSignalSpy notes(&c, &Controller::notify);
        tile("heartDrift")->click(); // nothing to put it on yet
        QCOMPARE(notes.size(), 1);

        c.addAssetsToTimeline({project().assets[0].id, project().assets[1].id});
        const auto clipOf = [&](TrackKind kind) {
            for (const auto& t : project().tracks)
                if (t.kind == kind && !t.clips.isEmpty()) return t.clips.first().id;
            return QString();
        };
        const QString id = clipOf(TrackKind::Video), sound = clipOf(TrackKind::Audio);
        const auto effects = [&] { return project().clip(id)->effects; };

        // Categories and search.
        QAbstractButton* retro = nullptr;
        for (auto* b : side->findChildren<QToolButton*>("chip"))
            if (b->text() == "Retro" && b->isVisible()) retro = b;
        QVERIFY(retro && tile("heartDrift")->isVisible() && tile("heartDrift")->width() >= 84);
        retro->click();
        QVERIFY(tile("rgbShear")->isVisible() && !tile("heartDrift")->isVisible());
        auto* search = m_window->findChild<QLineEdit*>("effectSearch");
        search->setText("shake");
        QVERIFY(tile("cameraWiggle")->isVisible() && !tile("bokehFlash")->isVisible() && !retro->isChecked());
        search->setText("nothing like this");
        QVERIFY(!tile("cameraWiggle")->isVisible());
        search->clear();
        QVERIFY(tile("heartDrift")->isVisible() && tile("bokehFlash")->isVisible());

        // A click adds it at the playhead, in a row of its own above the clips, and selects it.
        const double before = m_view->trackRect(0).top();
        c.session.select({});
        c.engine.seek(kSecond);
        tile("heartDrift")->click();
        QCOMPARE(effects().size(), 1);
        QCOMPARE(effects()[0].type, EffectType::HeartDrift);
        const QString block = c.session.selectedEffect();
        QCOMPARE(block, effects()[0].id);
        const auto now = [&] { return project().block(block); };
        QCOMPARE(now().start, kSecond);
        QCOMPARE(now().duration, ops::kDefaultEffect);
        QVERIFY(m_view->trackRect(0).top() > before || m_view->trackRect(0).top() >= m_view->blockRect(block).bottom());
        QVERIFY(m_view->blockRect(block).bottom() <= m_view->clipRect(id).top());
        QVERIFY(tile("heartDrift")->isOn() && !tile("oldTv")->isOn());
        tile("oldTv")->click(); // at the same place: another kind
        QCOMPARE(effects().size(), 1);
        QCOMPARE(now().effect->type, EffectType::OldTv);
        QVERIFY(!tile("heartDrift")->isOn() && tile("oldTv")->isOn());

        // Its properties on the right.
        auto* amount = m_window->findChild<QWidget*>("effectAmount");
        auto* length = m_window->findChild<QWidget*>("effectLength");
        QVERIFY(amount->isVisible() && length->isVisible());
        amount->findChild<QDoubleSpinBox*>()->setValue(35);
        QCOMPARE(now().effect->amount, 0.35);
        c.actions.undo->trigger();
        QCOMPARE(now().effect->amount, effectInfo(EffectType::OldTv)->amount);
        length->findChild<QDoubleSpinBox*>()->setValue(2);
        QCOMPARE(now().duration, 2 * kSecond);
        QCOMPARE(now().start, kSecond);

        // Dragged with the mouse: the middle moves it, the edges make it longer or shorter.
        c.actions.snap->setChecked(false);
        const auto drag = [&](QPointF from, double dx) {
            QTest::mousePress(canvas(), Qt::LeftButton, {}, from.toPoint());
            for (int i = 1; i <= 4; ++i) {
                const QPointF at = from + QPointF(dx * i / 4, 0);
                QMouseEvent move(QEvent::MouseMove, at, canvas()->mapToGlobal(at), Qt::NoButton, Qt::LeftButton, {});
                QApplication::sendEvent(canvas(), &move);
            }
            QTest::mouseRelease(canvas(), Qt::LeftButton, {}, (from + QPointF(dx, 0)).toPoint());
        };
        const auto rect = [&] { return m_view->blockRect(block); };
        const double second = m_view->pixelsPerSecond();
        drag(rect().center(), second);
        QVERIFY(std::abs(now().start - 2 * kSecond) < 80000);
        QCOMPARE(now().duration, 2 * kSecond);
        drag({rect().right() - 2, rect().center().y()}, second);
        QVERIFY(std::abs(now().duration - 3 * kSecond) < 80000);
        drag({rect().left() + 2, rect().center().y()}, second);
        QVERIFY(std::abs(now().start - 3 * kSecond) < 80000);
        QVERIFY(std::abs(now().duration - 2 * kSecond) < 120000);
        c.actions.undo->trigger();
        QVERIFY(std::abs(now().start - 2 * kSecond) < 80000);

        // Delete removes it and not the clip.
        QCOMPARE(c.session.selectedEffect(), block);
        c.actions.remove->trigger();
        QVERIFY(effects().isEmpty());
        QVERIFY(project().clip(id));

        // Sound has no picture.
        notes.clear();
        c.session.select({sound});
        tile("heartDrift")->click();
        QCOMPARE(notes.size(), 1);
        QVERIFY(effects().isEmpty() && project().clip(sound)->effects.isEmpty());

        // Dropped at a time on a video track, and only there.
        QMimeData m;
        m.setData(mime::kEffect, QByteArray::number(int(EffectType::RgbShear)));
        QWidget* target = canvas();
        const auto send = [&](QPointF at) {
            QDragEnterEvent enter(at.toPoint(), Qt::CopyAction, &m, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(target, &enter);
            QDropEvent drop(at, Qt::CopyAction, &m, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(target, &drop);
        };
        const auto spot = [&](double seconds) { return QPointF(m_view->xAt(TimeUs(seconds * kSecond)), m_view->clipRect(id).center().y()); };
        send(spot(0.5));
        QCOMPARE(effects().size(), 1);
        QVERIFY(std::abs(effects()[0].offset - kSecond / 2) < 80000);
        m.setData(mime::kEffect, QByteArray::number(int(EffectType::NextPage)));
        send(spot(1.5)); // on top of it: another kind
        QCOMPARE(effects().size(), 1);
        QCOMPARE(effects()[0].type, EffectType::NextPage);
        send(spot(4.5)); // beside it: a second one
        QCOMPARE(effects().size(), 2);
        send(m_view->clipRect(sound).center());
        QVERIFY(project().clip(sound)->effects.isEmpty());

        // With many tracks, the timeline scrolls to a new one.
        QVERIFY(c.session.edit("Tracks", [](Project& p) { for (int i = 0; i < 8; ++i) ops::addTrack(p, TrackKind::Video); return true; }));
        c.session.select({});
        c.engine.seek(0);
        m_view->verticalScrollBar()->setValue(0);
        QVERIFY(m_view->clipRect(id).bottom() > canvas()->height());
        m.setData(mime::kEffect, QByteArray::number(int(EffectType::BokehFlash)));
        tile("bokehFlash")->click();
        QTRY_VERIFY(m_view->blockRect(c.session.selectedEffect()).bottom() <= canvas()->height());
        QVERIFY(m_view->blockRect(c.session.selectedEffect()).top() > 0);

        // Dropped on the picture, it goes to the playhead.
        while (!effects().isEmpty()) QVERIFY(c.session.edit("Clear", [&](Project& p) { return ops::removeBlock(p, p.clip(id)->effects.first().id); }));
        c.session.select({sound});
        c.engine.seek(kSecond);
        target = m_window->findChild<PreviewSurface*>();
        send(target->rect().center());
        QCOMPARE(effects().size(), 1);
        QCOMPARE(effects()[0].offset, kSecond);
        c.actions.snap->setChecked(true);
    }

    void templates()
    {
        importAll({media("green.png"), media("pattern_1080p.mp4"), media("tone.mp3")});
        auto& c = m_window->controller();
        auto* side = m_window->findChild<SidePanel*>();
        side->showPage(SidePanel::Templates);
        const auto tile = [&](const char* id) { return m_window->findChild<QAbstractButton*>(QStringLiteral("template-") + id); };
        QVERIFY(tile("happy-birthday")->isVisible() && tile("happy-birthday")->height() == 136);
        auto* search = m_window->findChild<QLineEdit*>("templateSearch");
        search->setText("cake");
        QVERIFY(tile("happy-birthday")->isVisible() && !tile("film-trailer")->isVisible());
        search->clear();

        // A click asks for the pictures, words and options.
        bool asked = false;
        QTimer::singleShot(0, this, [&] {
            auto* d = m_window->findChild<TemplateDialog*>();
            asked = d && d->isVisible() && d->windowTitle().contains("Happy birthday");
            if (d) d->reject();
        });
        tile("happy-birthday")->click();
        QVERIFY(asked);
        QVERIFY(project().isEmpty());

        const auto& birthday = *videoTemplate("happy-birthday");
        {
            TemplateDialog d(&c, birthday, {}, m_window.get());
            d.show();
            auto* list = d.findChild<QListWidget*>("templateMedia");
            auto* start = d.findChild<QPushButton*>("primary");
            auto* summary = d.findChild<QLabel*>("templateSummary");
            QCOMPARE(list->count(), 2); // sound is not a picture
            QVERIFY(summary->text().contains("2 chosen"));
            d.findChild<QPushButton*>("templateNone")->click();
            QVERIFY(!start->isEnabled());
            const auto click = [&](int i) { QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, list->visualItemRect(list->item(i)).center()); };
            click(1); // in the order of the clicks
            click(0);
            QVERIFY(start->isEnabled() && summary->text().contains("2 chosen"));
            // Files that are added are chosen too.
            d.addFiles({media("red.mp4"), media("green.png")});
            QTRY_COMPARE_WITH_TIMEOUT(list->count(), 3, 20000);
            QVERIFY(summary->text().contains("3 chosen"));

            d.findChild<QLineEdit*>("templateWords0")->setText("Happy 30th, Kim!");
            d.findChild<QLineEdit*>("templateWords1")->clear();
            auto* format = d.findChild<QComboBox*>("templateFormat");
            QCOMPARE(format->currentData().toSize(), QSize(1920, 1080));
            format->setCurrentIndex(format->findData(QSize(1080, 1920)));
            QSignalSpy done(&d, &QDialog::accepted);
            start->click();
            QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 60000); // the music is made on first use
        }
        QCOMPARE(QSize(project().width, project().height), QSize(1080, 1920));
        const auto& pictures = project().tracks[project().trackCount(TrackKind::Video) - 1].clips;
        QCOMPARE(pictures.size(), birthday.shots.size());
        QCOMPARE(project().asset(pictures[0].assetId)->name, "pattern_1080p.mp4");
        QCOMPARE(project().asset(pictures[1].assetId)->name, "green.png");
        QCOMPARE(project().asset(pictures[2].assetId)->name, "red.mp4");
        QStringList words;
        int stickers = 0, sounds = 0;
        for (const auto& t : project().tracks)
            for (const auto& k : t.clips) {
                const auto* a = project().asset(k.assetId);
                if (k.type == ClipType::Text) words.append(k.text.text);
                else if (StickerLibrary::fromPath(a->path)) ++stickers;
                else if (SoundLibrary::fromPath(a->path)) ++sounds;
            }
        QCOMPARE(words, QStringList{"Happy 30th, Kim!"});
        QCOMPARE(stickers, 2);
        QCOMPARE(sounds, 1);

        // All of it is one step.
        const TimeUs length = project().duration();
        c.actions.undo->trigger();
        QVERIFY(project().isEmpty());
        QCOMPARE(project().width, 1920);
        c.actions.redo->trigger();
        QCOMPARE(project().duration(), length);

        // Another one goes behind it and keeps the shape. Now that everything is there, it does not wait.
        TemplateDialog d(&c, birthday, {}, m_window.get());
        QVERIFY(!d.findChild<QComboBox*>("templateFormat")->isEnabled());
        QCOMPARE(d.findChild<QListWidget*>("templateMedia")->count(), 3); // without the stickers
        QSignalSpy done(&d, &QDialog::accepted);
        d.findChild<QPushButton*>("primary")->click();
        QCOMPARE(done.size(), 1);
        QCOMPARE(QSize(project().width, project().height), QSize(1080, 1920));
        QVERIFY(std::abs(project().duration() - 2 * length) < kSecond);
        QTRY_COMPARE(c.playhead(), length);
    }

    void stickerLibrary()
    {
        importAll({media("pattern_1080p.mp4")});
        auto& c = m_window->controller();
        c.addAssetsToTimeline({project().assets[0].id});
        m_window->findChild<SidePanel*>()->showPage(SidePanel::Stickers);
        const auto tile = [&](const char* id) { return m_window->findChild<QAbstractButton*>(QStringLiteral("sticker-") + id); };
        const auto clips = [&] {
            int n = 0;
            for (const auto& t : project().tracks) n += int(t.clips.size());
            return n;
        };
        const auto last = [&] { return *c.selectedClip(); };

        // Categories and search.
        QAbstractButton* love = nullptr;
        for (auto* b : m_window->findChildren<QToolButton*>("chip"))
            if (b->text() == "Love") love = b;
        QVERIFY(love && tile("fire")->isVisible());
        love->click();
        QVERIFY(tile("heart")->isVisible() && !tile("fire")->isVisible());
        auto* search = m_window->findChild<QLineEdit*>("stickerSearch");
        search->setText("discount");
        QVERIFY(tile("sale")->isVisible() && !tile("heart")->isVisible() && !love->isChecked());
        search->setText("nothing like this");
        QVERIFY(!tile("sale")->isVisible());
        search->clear();
        QVERIFY(tile("heart")->isVisible() && tile("fire")->isVisible());
        QVERIFY(tile("fire")->width() >= 60 && tile("fire")->width() == tile("fire")->height());

        // A click puts it over the video at the playhead, in the middle and not too large.
        c.engine.seek(kSecond);
        tile("fire")->click();
        QTRY_COMPARE_WITH_TIMEOUT(clips(), 2, 10000);
        QCOMPARE(project().trackIndexOfClip(last().id), 0);
        QCOMPARE(project().trackCount(TrackKind::Video), 2);
        QCOMPARE(last().start, kSecond);
        QCOMPARE(last().posX, 0);
        QVERIFY(last().scale > 0.2 && last().scale < 0.5);
        QCOMPARE(project().width, 1920);
        const double fire = last().scale;
        tile("fire")->click(); // the same moment again: over the first one
        QTRY_COMPARE_WITH_TIMEOUT(clips(), 3, 10000);
        QCOMPARE(project().trackIndexOfClip(last().id), 0);
        QCOMPARE(project().trackCount(TrackKind::Video), 3);
        QCOMPARE(project().assets.size(), 2);
        tile("subscribe")->click(); // a wide one covers about the same area
        QTRY_COMPARE_WITH_TIMEOUT(clips(), 4, 10000);
        QVERIFY(last().scale < fire);

        // Dropped on the picture, it lands there; other things are left to the window.
        auto* surface = m_window->findChild<PreviewSurface*>();
        const QSizeF dpr = QSizeF(surface->size()) * surface->devicePixelRatioF();
        const QRectF pic = PlaybackEngine::pictureRect(dpr, project());
        const QPointF at = (pic.topLeft() + QPointF(pic.width() * 0.75, pic.height() * 0.25)) / surface->devicePixelRatioF();
        QMimeData m;
        m.setData(mime::kSticker, "heart");
        QDragEnterEvent enter(at.toPoint(), Qt::CopyAction, &m, Qt::LeftButton, {});
        QApplication::sendEvent(surface, &enter);
        QVERIFY(enter.isAccepted());
        QDropEvent drop(at, Qt::CopyAction, &m, Qt::LeftButton, {});
        QApplication::sendEvent(surface, &drop);
        QTRY_COMPARE_WITH_TIMEOUT(clips(), 5, 10000);
        QVERIFY(std::abs(last().posX - 0.25) < 0.01 && std::abs(last().posY + 0.25) < 0.01);

        // Dropped on the video's own track in the timeline, it goes over the video at that time, not after it.
        const int before = project().trackCount(TrackKind::Video);
        c.session.select({});
        const int main = before - 1;
        const QPointF to(m_view->xAt(kSecond / 2), m_view->trackRect(main).center().y());
        m.setData(mime::kSticker, "star");
        QDragEnterEvent enterTimeline(to.toPoint(), Qt::CopyAction, &m, Qt::LeftButton, {});
        QApplication::sendEvent(canvas(), &enterTimeline);
        QVERIFY(enterTimeline.isAccepted());
        QDropEvent dropTimeline(to, Qt::CopyAction, &m, Qt::LeftButton, {});
        QApplication::sendEvent(canvas(), &dropTimeline);
        QTRY_COMPARE_WITH_TIMEOUT(clips(), 6, 10000);
        QVERIFY(project().trackIndexOfClip(last().id) < project().trackCount(TrackKind::Video) - 1);
        QVERIFY(std::abs(last().start - kSecond / 2) < 200000);

        // One step back takes it away again.
        session().undo();
        QCOMPARE(clips(), 5);
    }

    void stickersFromAnotherComputer()
    {
        auto& c = m_window->controller();
        c.addSticker("trophy");
        QTRY_COMPARE_WITH_TIMEOUT(project().assets.size(), 1, 10000);
        QTRY_VERIFY(c.selectedClip());
        const QString file = m_dir.filePath("sticker.fwproj");
        Project p = project();
        p.assets[0].path = "C:/Users/someone else/AppData/Local/" + QFileInfo(qEnvironmentVariable("FRAMEWRIGHT_DATA_DIR")).fileName() + "/stickers/Trophy.png";
        QVERIFY(ProjectFile::save(p, file, nullptr));
        QVERIFY(QFile::remove(StickerLibrary::filePath(*StickerLibrary::find("trophy"))));
        QVERIFY(m_window->openProject(file));
        QVERIFY(!m_window->findChild<Banner*>()->isVisible());
        QTRY_VERIFY_WITH_TIMEOUT(!project().assets[0].missing, 10000);
        QVERIFY(QFileInfo::exists(project().assets[0].path));
        QCOMPARE(project().tracks[0].clips.size(), 1);
        c.session.markSaved(file);
    }

    void audioEditing()
    {
        auto& c = m_window->controller();
        importAll({media("tone.wav")});
        c.addAssetsToTimeline({assetId("tone.wav")});
        const QString id = project().tracks[1].clips[0].id;
        const auto clip = [&] { return *project().clip(id); };
        c.session.select({id});
        m_view->setPixelsPerSecond(100);

        // The dots at the corners set the fades; back at the corner means none. Each drag is one undo step.
        const QPoint in = m_view->fadeHandle(id, ops::Edge::Start).center().toPoint();
        drag(in, QPoint(int(m_view->xAt(kSecond)), in.y()));
        QVERIFY(std::abs(clip().fadeIn - kSecond) < 30000);
        QCOMPARE(clip().start, 0);
        const QPoint out = m_view->fadeHandle(id, ops::Edge::End).center().toPoint();
        drag(out, QPoint(int(m_view->xAt(clip().end() - 2 * kSecond)), out.y()));
        QVERIFY(std::abs(clip().fadeOut - 2 * kSecond) < 30000);
        const QPoint moved = m_view->fadeHandle(id, ops::Edge::Start).center().toPoint();
        drag(moved, QPoint(int(m_view->clipRect(id).left()) + 3, moved.y()));
        QCOMPARE(clip().fadeIn, 0);
        session().undo();
        QVERIFY(std::abs(clip().fadeIn - kSecond) < 30000);
        QTest::mouseClick(canvas(), Qt::LeftButton, {}, m_view->fadeHandle(id, ops::Edge::Start).center().toPoint());
        QVERIFY(std::abs(clip().fadeIn - kSecond) < 30000); // a click alone changes nothing

        // Normalize: the tone peaks at 1/8, so it gets louder up to the limit.
        QTRY_VERIFY(!c.media.peaks(project().assets[0]).isEmpty());
        QVERIFY(c.actions.normalize->isEnabled());
        c.actions.normalize->trigger();
        QCOMPARE(clip().volume, kMaxVolume);

        auto* inspector = m_window->findChild<Inspector*>();
        for (auto* row : inspector->findChildren<SliderRow*>())
            if (auto* slider = row->findChild<QSlider*>(); slider->accessibleName() == "Bass") slider->setValue(slider->maximum());
        QCOMPARE(clip().bass, 12.0);
        for (auto* box : inspector->findChildren<QCheckBox*>())
            if (box->text().startsWith("Lower under")) box->click();
        QVERIFY(clip().duck);
        for (auto* b : inspector->findChildren<QPushButton*>())
            if (b->text() == "Reset" && b->toolTip().contains("sound")) b->click();
        QCOMPARE(clip().volume, 1.0);
        QCOMPARE(clip().bass, 0.0);
        QCOMPARE(clip().fadeOut, 0);
        QVERIFY(!clip().duck);
    }

    void filters()
    {
        importAll({media("pattern_1080p.mp4"), media("tone.mp3")});
        auto& c = m_window->controller();
        auto* side = m_window->findChild<SidePanel*>();
        side->showPage(SidePanel::Filters);
        const auto tile = [&](const char* id) { return static_cast<PresetTile*>(m_window->findChild<QAbstractButton*>(QStringLiteral("filter-") + id)); };
        QSignalSpy notes(&c, &Controller::notify);
        tile("noir")->click(); // nothing to put it on yet
        QCOMPARE(notes.size(), 1);
        c.addAssetsToTimeline({project().assets[0].id});
        const QString id = project().tracks[0].clips[0].id;
        const auto clip = [&] { return *project().clip(id); };
        c.session.select({});
        c.engine.seek(0);

        // A click gives it to the clip at the playhead, another one takes it away.
        tile("noir")->click();
        QCOMPARE(clip().filter, "noir");
        QVERIFY(tile("noir")->isOn());
        auto* amount = m_window->findChild<SliderRow*>("filterAmount");
        QVERIFY(amount->isVisible());
        amount->findChild<QSlider*>()->setValue(amount->findChild<QSlider*>()->maximum() / 2);
        QVERIFY(std::abs(clip().filterAmount - 0.5) < 0.02);
        tile("sunset")->click(); // the strength stays
        QVERIFY(clip().filter == "sunset" && clip().filterAmount < 0.6 && !tile("noir")->isOn());
        tile("sunset")->click();
        QVERIFY(clip().filter.isEmpty() && !amount->isVisible());

        // Dropped on the timeline and on the picture.
        QMimeData data;
        data.setData(mime::kFilter, "1");
        const auto drop = [&](QWidget* target, QPointF at) {
            QDragEnterEvent enter(at.toPoint(), Qt::CopyAction, &data, Qt::LeftButton, {});
            QApplication::sendEvent(target, &enter);
            QDropEvent e(at, Qt::CopyAction, &data, Qt::LeftButton, {});
            QApplication::sendEvent(target, &e);
        };
        drop(canvas(), middle(id));
        QCOMPARE(clip().filter, filterInfos()[1].id);
        session().undo();
        QVERIFY(clip().filter.isEmpty());
        auto* surface = m_window->findChild<PreviewSurface*>();
        drop(surface, surface->rect().center());
        QCOMPARE(clip().filter, filterInfos()[1].id);

        // LUT files.
        const auto write = [&](const char* name, const QByteArray& text) {
            QFile f(m_dir.filePath(name));
            if (f.open(QIODevice::WriteOnly)) f.write(text);
            return f.fileName();
        };
        notes.clear();
        c.applyFilterFile(write("broken.cube", "LUT_3D_SIZE 2\n0 0 0\n"));
        QCOMPARE(notes.size(), 1);
        QCOMPARE(clip().filter, filterInfos()[1].id);
        const QString good = write("Holiday look.cube", "LUT_1D_SIZE 2\n1 1 1\n0 0 0\n");
        c.applyFilterFile(good);
        QCOMPARE(clip().filter, good);
        auto* box = m_window->findChild<QComboBox*>("filterType");
        QCOMPARE(box->currentText(), "Holiday look");
        QCOMPARE(Controller::recentFilterFiles(), QStringList{good});
    }

    void clipSpeed()
    {
        importAll({media("red.mp4"), media("tone.wav"), media("green.png")});
        auto& c = m_window->controller();
        c.addAssetsToTimeline({assetId("red.mp4"), assetId("green.png")});
        const QString id = project().tracks[0].clips[0].id, still = project().tracks[0].clips[1].id;
        const TimeUs length = project().clip(id)->duration;
        c.session.select({id});
        auto* row = m_window->findChild<SliderRow*>("clipSpeed");
        QVERIFY(row->isVisible());
        // Dragging the slider to and fro ends exactly where it began, and is one step for undo.
        auto* slider = row->findChild<QSlider*>();
        const int start = slider->value();
        for (const int to : {start + 7, start + 31, start - 9, start + 60}) slider->setValue(to);
        QVERIFY(project().clip(id)->speed > 1 && project().clip(id)->duration < length);
        QCOMPARE(project().clip(still)->start, project().clip(id)->end());
        slider->setValue(start);
        QVERIFY(std::abs(project().clip(id)->speed - 1) < 0.06);
        QVERIFY(std::abs(project().clip(id)->duration - length) < length / 15);
        emit row->editingFinished();
        c.setSpeed(2);
        QCOMPARE(project().clip(id)->duration, length / 2);
        c.setSpeed(1);
        QCOMPARE(project().clip(id)->duration, length);
        c.session.select({still});
        QVERIFY(!row->isVisible());
    }

    void recordsVoiceInTime()
    {
        importAll({media("counter.mp4")});
        auto& c = m_window->controller();
        c.addAssetsToTimeline({assetId("counter.mp4")});
        AudioInput::substitute = [&] { return std::make_unique<Beeper>(c.engine); };
        const auto restore = qScopeGuard([] { AudioInput::substitute = nullptr; VoiceDialog::countdown = 3; });
        VoiceDialog::countdown = 0;
        c.engine.setMuted(false);
        c.engine.setVolume(0);
        c.engine.seek(kSecond);
        const auto during = [&](int ms, const std::function<void(VoiceDialog*)>& stop) {
            QTimer::singleShot(0, this, [&, ms, stop] {
                auto* d = qobject_cast<VoiceDialog*>(QApplication::activeModalWidget());
                QVERIFY(d);
                auto* record = d->findChild<QPushButton*>("primary");
                record->click();
                QVERIFY(c.engine.isPlaying() && c.engine.isMuted());
                QTest::qWait(ms);
                stop(d);
            });
            c.actions.recordVoice->trigger();
        };
        QSignalSpy done(&c.media, &MediaService::importsFinished);
        during(1100, [](VoiceDialog* d) { d->findChild<QPushButton*>("primary")->click(); });
        QVERIFY(!c.engine.isPlaying() && !c.engine.isMuted());
        QVERIFY(done.count() || done.wait(10000));
        const auto& sound = project().tracks.last();
        QCOMPARE(sound.clips.size(), 1);
        const Clip clip = sound.clips[0];
        QVERIFY(clip.start >= kSecond && clip.start < kSecond + kSecond / 4);
        QVERIFY(clip.duration > 3 * kSecond / 4 && clip.duration < 2 * kSecond);
        const QString path = project().asset(clip.assetId)->path;
        QVERIFY(QFileInfo(path).path() == QFileInfo(VoiceDialog::folder()).filePath());
        // The beep has to be heard half a second into the second.
        const auto decoder = AudioDecoder::open(path, nullptr);
        std::vector<float> all(2 * std::size_t(timeToSample(clip.duration)));
        decoder->read(timeToSample(clip.sourceIn), int(all.size() / 2), all.data());
        const auto first = std::find_if(all.cbegin(), all.cend(), [](float s) { return std::abs(s) > 0.2f; }) - all.cbegin();
        const TimeUs heard = clip.start + sampleToTime(first / 2);
        QVERIFY2(std::abs(heard - (kSecond + kSecond / 2)) < 40000, qPrintable(QString::number(heard)));

        // Discarding leaves nothing behind; Escape keeps what was said.
        const auto files = [] { return QDir(VoiceDialog::folder()).entryList(QDir::Files).size(); };
        const auto before = files();
        c.engine.seek(0);
        during(200, [](VoiceDialog* d) { d->findChild<QPushButton*>("voiceCancel")->click(); });
        QCOMPARE(files(), before);
        QCOMPARE(project().tracks.last().clips.size(), 1);
        c.engine.seek(0);
        done.clear();
        during(300, [](VoiceDialog* d) { QTest::keyClick(d, Qt::Key_Escape); });
        QCOMPARE(files(), before + 1);
        QVERIFY(done.count() || done.wait(10000));
        QVERIFY(c.media.pendingImports() == 0);
    }

    void smoothPreview()
    {
        auto& c = m_window->controller();
        importAll({media("uhd.mp4"), media("red.mp4")});
        c.addAssetsToTimeline({assetId("uhd.mp4")});
        const auto proxy = [&](const char* name) { return project().asset(assetId(name))->proxy; };
        QVERIFY(proxy("uhd.mp4").isEmpty());
        const auto changes = session().undoLabel();
        c.actions.smoothPreview->trigger();
        QTRY_VERIFY_WITH_TIMEOUT(!proxy("uhd.mp4").isEmpty(), 20000);
        QVERIFY(QFileInfo::exists(proxy("uhd.mp4")));
        QVERIFY(proxy("red.mp4").isEmpty()); // small enough
        QCOMPARE(session().undoLabel(), changes);
        QVERIFY(!ProjectFile::toJson(project(), {}).contains("proxies"));
        c.actions.smoothPreview->trigger();
        QVERIFY(proxy("uhd.mp4").isEmpty());
    }

    void captionsFromSpeech()
    {
        importAll({media("speech.wav")});
        auto& c = m_window->controller();
        auto* button = m_window->findChild<QPushButton*>("captionSpeech");
        QVERIFY(!button->isEnabled());
        c.addAssetsToTimeline({assetId("speech.wav")});
        QVERIFY(button->isEnabled());
        session().edit("Later", [](Project& p) { p.tracks.last().clips[0].start = 2 * kSecond; return true; });
        c.addCaptions({{0, kSecond, "Old"}});
        // As if everything had been downloaded.
        const auto& model = SpeechRecognizer::models()[1];
        QVERIFY(!SpeechRecognizer::isReady(model));
        const auto clean = qScopeGuard([] { QDir(SpeechRecognizer::folder()).removeRecursively(); });
        QVERIFY(QDir().mkpath(QFileInfo(SpeechRecognizer::programPath()).path()));
        QVERIFY(QFile::copy(FAKE_WHISPER, SpeechRecognizer::programPath()));
        QFile f(SpeechRecognizer::folder() + '/' + model.file);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.close();
        bool started = false;
        QTimer::singleShot(0, this, [&] {
            auto* d = qobject_cast<SpeechDialog*>(QApplication::activeModalWidget());
            QVERIFY(d);
            auto* models = d->findChild<QComboBox*>("speechModel");
            auto* start = d->findChild<QPushButton*>("primary");
            models->setCurrentIndex(0);
            QCOMPARE(start->text(), "Download and start"); // nothing is downloaded without asking
            models->setCurrentIndex(1);
            QCOMPARE(start->text(), "Make captions");
            d->findChild<QCheckBox*>("speechReplace")->setChecked(true);
            started = true;
            start->click();
            QTimer::singleShot(15000, d, [d] { d->done(QDialog::Rejected); });
        });
        c.actions.autoCaptions->trigger();
        QVERIFY(started);
        const auto lines = captionsOf(project());
        QCOMPARE(lines.size(), 2); // the old one is gone, and nobody said thank you at the quiet end
        QCOMPARE(lines[0].text, "Hello there.");
        QCOMPARE(lines[1].text, "This is a test.");
        // With the voice, at the place of the clip on the timeline.
        QVERIFY(std::abs(lines[0].start - 2 * kSecond) < 60000 && lines[0].duration < 3 * kSecond / 2);
        QVERIFY2(std::abs(lines[1].start - (4 * kSecond + kSecond / 5)) < 80000, qPrintable(QString::number(lines[1].start)));
        QCOMPARE(QDir(SpeechRecognizer::folder()).entryList({"job*"}).size(), 0);
        session().undo();
        QCOMPARE(captionsOf(project()).size(), 1);
    }

    void removeSilentParts()
    {
        importAll({media("speech.wav"), media("red.mp4")});
        auto& c = m_window->controller();
        QVERIFY(!c.actions.removeSilence->isEnabled());
        c.addAssetsToTimeline({assetId("speech.wav")});
        c.engine.seek(0);
        c.addAssetsToTimeline({assetId("red.mp4")});
        QVERIFY(c.actions.removeSilence->isEnabled());
        const TimeUs before = project().duration();
        QCOMPARE(before, 6 * kSecond);
        c.engine.seek(3 * kSecond);
        bool seen = false;
        QTimer::singleShot(0, this, [&] {
            auto* d = qobject_cast<SilenceDialog*>(QApplication::activeModalWidget());
            QVERIFY(d);
            auto* remove = d->findChild<QPushButton*>("primary");
            QTRY_VERIFY(remove->isEnabled());
            QCOMPARE(d->parts().size(), 2); // the breath stays
            QCOMPARE(c.marked(), d->parts());
            seen = true;
            remove->click();
        });
        c.actions.removeSilence->trigger();
        QVERIFY(seen);
        QVERIFY(c.marked().isEmpty());
        const TimeUs after = project().duration();
        QVERIFY2(std::abs(after - (6 * kSecond - 900000 - 1850000)) < 150000, qPrintable(QString::number(after)));
        QVERIFY(std::abs(c.playhead() - 2100000) < 100000); // at the same words
        for (const auto& t : project().tracks)
            if (!t.clips.isEmpty()) QCOMPARE(t.clips[1].start, project().tracks[0].clips[1].start);
        session().undo();
        QCOMPARE(project().duration(), before);
    }

    void keyframeEditing()
    {
        importAll({media("red.mp4")});
        auto& c = m_window->controller();
        c.addAssetsToTimeline({assetId("red.mp4")});
        const QString id = project().tracks[0].clips[0].id;
        const auto clip = [&] { return *project().clip(id); };
        c.session.select({id});
        m_view->setPixelsPerSecond(100);
        auto* button = m_window->findChild<QToolButton*>("keyframe");
        auto* clear = m_window->findChild<QPushButton*>("clearKeyframes");
        QVERIFY(button->isVisible() && !clear->isVisible());
        c.engine.seek(0);
        button->click();
        QCOMPARE(clip().keyframes.size(), 1);

        // A change somewhere else makes a second one; the sliders follow the playhead.
        SliderRow* rotation = nullptr;
        for (auto* row : m_window->findChildren<SliderRow*>())
            if (auto* slider = row->findChild<QSlider*>(); slider->accessibleName() == "Rotation") rotation = row;
        QVERIFY(rotation);
        c.engine.seek(2 * kSecond);
        auto* slider = rotation->findChild<QSlider*>();
        slider->setValue(slider->maximum());
        QCOMPARE(clip().keyframes.size(), 2);
        QCOMPARE(clip().keyframes[1].rotation, 180.0);
        c.engine.seek(kSecond);
        QCOMPARE(rotation->value(), 90.0);
        QCOMPARE(clip().keyframes.size(), 2); // looking does not change anything
        shortcut(Qt::Key_Left, Qt::ControlModifier);
        QCOMPARE(c.playhead(), 0);
        shortcut(Qt::Key_Right, Qt::ControlModifier);
        QCOMPARE(c.playhead(), 2 * kSecond);

        // Dragging the picture changes the keyframe under the playhead.
        auto* surface = m_window->findChild<PreviewSurface*>();
        const QPoint centre = surface->rect().center();
        QTest::mousePress(surface, Qt::LeftButton, {}, centre);
        QTest::mouseMove(surface, centre + QPoint(30, 40));
        QTest::mouseMove(surface, centre + QPoint(60, 40));
        QTest::mouseRelease(surface, Qt::LeftButton, {}, centre + QPoint(60, 40));
        QCOMPARE(clip().keyframes.size(), 2);
        QVERIFY(clip().keyframes[1].posX > 0.05 && clip().keyframes[0].posX == 0);

        // The diamonds on the timeline: click to go there, drag to move.
        const QPoint first = m_view->keyframeRect(id, 0).center().toPoint(), second = m_view->keyframeRect(id, 1).center().toPoint();
        QTest::mouseClick(canvas(), Qt::LeftButton, {}, first + QPoint(2, 0));
        QCOMPARE(c.playhead(), 0);
        QCOMPARE(clip().start, 0);
        drag(second, second + QPoint(100, 0));
        QVERIFY(std::abs(clip().keyframes[1].offset - 3 * kSecond) < 50000);
        session().undo();
        QCOMPARE(clip().keyframes[1].offset, 2 * kSecond);

        clear->click();
        QVERIFY(clip().keyframes.isEmpty());
        QVERIFY(!clear->isVisible());
    }

    void greenScreen()
    {
        QImage img(640, 360, QImage::Format_RGB32);
        img.fill(QColor(30, 170, 70));
        for (int y = 120; y < 240; ++y)
            for (int x = 240; x < 400; ++x) img.setPixel(x, y, qRgb(200, 30, 40));
        QVERIFY(img.save(m_dir.filePath("screen.png")));
        auto& c = m_window->controller();
        importAll({m_dir.filePath("screen.png")});
        c.addAssetsToTimeline({project().assets[0].id});
        const QString id = project().tracks[0].clips[0].id;
        const auto key = [&] { return project().clip(id)->key; };
        const auto near = [](const QColor& a, const QColor& b) { return std::abs(a.red() - b.red()) + std::abs(a.green() - b.green()) + std::abs(a.blue() - b.blue()) < 12; };
        c.session.select({id});

        // It finds the colour by itself, in one step for undo.
        auto* on = m_window->findChild<QCheckBox*>("keyOn");
        auto* range = m_window->findChild<SliderRow*>("keyRange");
        QVERIFY(on->isVisible() && !range->isVisible());
        on->click();
        QVERIFY(key().on && range->isVisible());
        QTRY_VERIFY(near(key().color, QColor(30, 170, 70)));
        session().undo();
        QCOMPARE(key(), ChromaKey());
        session().redo();
        QVERIFY(key().on);

        // Or the user clicks on it.
        auto* pick = m_window->findChild<QToolButton*>("keyPick");
        auto* surface = m_window->findChild<PreviewSurface*>();
        pick->click();
        QVERIFY(c.isPicking());
        QTest::mouseClick(surface, Qt::LeftButton, {}, surface->rect().center());
        QVERIFY(!c.isPicking() && !pick->isChecked());
        QTRY_VERIFY(near(key().color, QColor(200, 30, 40)));
        QCOMPARE(session().selection(), QSet<QString>{id}); // the click did nothing else
        range->findChild<QSlider*>()->setValue(range->findChild<QSlider*>()->maximum());
        QCOMPARE(key().range, 1.0);
        pick->click();
        c.session.select({});
        QVERIFY(!c.isPicking());
    }

    void transitionsHaveTheirOwnRow()
    {
        auto& c = m_window->controller();
        importAll({media("red.mp4"), media("blue_1000hz.mp4"), media("green.png")});
        c.addAssetsToTimeline({assetId("red.mp4"), assetId("blue_1000hz.mp4"), assetId("green.png")});
        const QString second = project().tracks[0].clips[1].id;
        const TimeUs cut = project().clip(second)->start;
        session().select({});
        c.engine.seek(kSecond);
        c.applyTransition(TransitionType::Glitch); // nothing selected: the cut nearest the playhead
        const QString id = session().selectedTransition();
        const auto start = [&] {
            const Clip* k = nullptr;
            const auto* tr = project().transition(id, &k);
            return tr ? k->start + tr->offset : -1;
        };
        QCOMPARE(start(), cut);
        const auto block = [&] { return m_view->blockRect(id); };
        const auto grip = [&] { return block().center().toPoint(); };
        QVERIFY(block().bottom() <= m_view->trackRect(0).top()); // above the clips, not on them

        // Clicking a clip and then the block switches the selection between them.
        QTest::mouseClick(canvas(), Qt::LeftButton, {}, middle(second));
        QVERIFY(session().selectedTransition().isEmpty());
        QTest::mouseClick(canvas(), Qt::LeftButton, {}, grip());
        QCOMPARE(session().selectedTransition(), id);
        QVERIFY(session().selection().isEmpty());

        // Drag it to any time, both ways (Alt: no snapping). The clips themselves stay as they were.
        const auto clips = [&] {
            QList<std::pair<TimeUs, TimeUs>> out;
            for (const auto& k : project().tracks[0].clips) out.append({k.start, k.duration});
            return out;
        };
        const auto before = clips();
        QTest::mousePress(canvas(), Qt::LeftButton, {}, grip());
        const QPoint from = grip();
        for (int i = 1; i <= 5; ++i) {
            QMouseEvent move(QEvent::MouseMove, QPointF(from - QPoint(24 * i, 0)), canvas()->mapToGlobal(QPointF(from - QPoint(24 * i, 0))), Qt::NoButton, Qt::LeftButton, Qt::AltModifier);
            QApplication::sendEvent(canvas(), &move);
        }
        QTest::mouseRelease(canvas(), Qt::LeftButton, {}, from - QPoint(120, 0));
        QVERIFY2(std::abs(start() - (cut - 2 * kSecond)) < 60000, qPrintable(QString::number(start()))); // 120 px at 60 px/s
        QCOMPARE(session().selectedTransition(), id);
        drag(grip(), grip() + QPoint(200, 0));
        QVERIFY(start() > cut + kSecond);
        // Near a cut it snaps: here its middle lands on it.
        drag(grip(), QPoint(int(m_view->xAt(cut)) + 3, grip().y()));
        QVERIFY(std::abs(start() + project().transition(id)->duration / 2 - cut) <= 34000);

        // Stretch it from both ends.
        const TimeUs was = start(), length = project().transition(id)->duration;
        drag(QPoint(int(block().right()) - 2, grip().y()), QPoint(int(block().right()) + 38, grip().y()));
        QVERIFY(project().transition(id)->duration > length + kSecond / 3);
        QCOMPARE(start(), was);
        drag(QPoint(int(block().left()) + 2, grip().y()), QPoint(int(block().left()) - 38, grip().y()));
        QVERIFY(start() < was - kSecond / 3);
        QVERIFY(clips() == before);
        QTest::keyClick(m_window.get(), Qt::Key_Escape); // harmless without a drag
        session().selectBlock(id);

        // Another kind replaces it in place; Delete removes only the transition.
        const TimeUs place = start();
        c.applyTransition(TransitionType::Spin);
        QCOMPARE(project().transition(id)->type, TransitionType::Spin);
        QCOMPARE(start(), place);
        shortcut(Qt::Key_Delete);
        QVERIFY(!project().transition(id));
        QVERIFY(clips() == before);
    }

    void saveReopenAndRelink()
    {
        QVERIFY(QFile::copy(media("red.mp4"), m_dir.filePath("moving.mp4")));
        importAll({m_dir.filePath("moving.mp4")});
        m_window->controller().addAssetsToTimeline({project().assets[0].id});
        const QString path = m_dir.filePath("test.fwproj");
        QVERIFY(ProjectFile::save(project(), path, nullptr));
        session().markSaved(path);
        QVERIFY(!m_window->isWindowModified());
        QVERIFY(QDir(m_dir.path()).rename("moving.mp4", "renamed.mp4"));

        QVERIFY(m_window->openProject(path));
        QVERIFY(project().assets[0].missing);
        QVERIFY(m_window->findChild<Banner*>()->isVisible());
        QCOMPARE(project().tracks[0].clips.size(), 1);
        m_window->controller().relink(project().assets[0].id, m_dir.filePath("renamed.mp4"));
        QTRY_VERIFY_WITH_TIMEOUT(!project().assets[0].missing, 10000);
        QCOMPARE(project().tracks[0].clips[0].assetId, project().assets[0].id);
        session().markSaved(path);
        QVERIFY(!m_window->openProject(m_dir.filePath("nope.fwproj")));
        QCOMPARE(project().tracks[0].clips.size(), 1); // the open project is untouched
    }

    void playButtonPlays()
    {
        importAll({media("blue_1000hz.mp4")});
        auto& c = m_window->controller();
        c.addAssetsToTimeline({project().assets[0].id});
        QTest::qWait(300);
        shortcut(Qt::Key_Space);
        QVERIFY(c.engine.isPlaying());
        QTRY_VERIFY_WITH_TIMEOUT(c.playhead() > kSecond / 2, 4000);
        shortcut(Qt::Key_Space);
        QVERIFY(!c.engine.isPlaying());
    }

    void playerWindow()
    {
        importAll({media("pattern_1080p.mp4")});
        auto& c = m_window->controller();
        QVERIFY(!c.actions.playFullScreen->isEnabled()); // nothing to show yet
        c.addAssetsToTimeline({project().assets[0].id});
        QTest::qWait(300);
        const auto player = [] {
            for (auto* w : QApplication::topLevelWidgets())
                if (auto* p = qobject_cast<PlayerWindow*>(w); p && p->isVisible()) return p;
            return static_cast<PlayerWindow*>(nullptr);
        };
        const auto bar = [&] { return player()->findChild<QFrame*>("playerBar"); };

        // F11 covers the screen and plays; the controls float over it and go away by themselves; Escape goes back, paused.
        shortcut(Qt::Key_F11);
        QVERIFY(player());
        QVERIFY(activate(player()));
        QVERIFY(player()->isFullScreen());
        QTRY_COMPARE(player()->size(), player()->screen()->size());
        QVERIFY(c.engine.isPlaying());
        QVERIFY(bar()->isVisible() && bar()->isWindow());
        QVERIFY(player()->geometry().contains(bar()->geometry()));
        QTRY_VERIFY_WITH_TIMEOUT(c.playhead() > kSecond / 2, 4000);
        QVERIFY(activate(player()));
        QTest::keyClick(player(), Qt::Key_Space);
        QVERIFY(!c.engine.isPlaying());
        QVERIFY(activate(player()));
        QTest::keyClick(player(), Qt::Key_Space);
        QVERIFY(c.engine.isPlaying());
        QTRY_VERIFY_WITH_TIMEOUT(!bar()->isVisible() || bar()->underMouse(), 20000); // once the mouse rests
        QTest::keyClick(player(), Qt::Key_Escape);
        QTRY_VERIFY(!player());
        QVERIFY(!c.engine.isPlaying());
        QVERIFY(c.playhead() > kSecond / 2);

        // In a window of the video's shape; F11 there goes to full screen and Escape back to the window.
        shortcut(Qt::Key_F11, Qt::ShiftModifier);
        QVERIFY(player());
        QVERIFY(activate(player()));
        QVERIFY(!player()->isFullScreen() && !c.engine.isPlaying());
        const QSize video = player()->size() - QSize(0, bar()->height());
        QVERIFY(std::abs(double(video.width()) / video.height() - 16.0 / 9) < 0.03);
        auto* seek = bar()->findChild<QSlider*>();
        QTest::mouseClick(seek, Qt::LeftButton, {}, seek->rect().center());
        QVERIFY(std::abs(c.playhead() - project().duration() / 2) < 100000);
        QTest::keyClick(player(), Qt::Key_F11);
        QVERIFY(player()->isFullScreen());
        QTest::keyClick(player(), Qt::Key_Escape);
        QVERIFY(player() && !player()->isFullScreen());
        QTRY_COMPARE(player()->size() - QSize(0, bar()->height()), video);
        QVERIFY(!bar()->isWindow() && bar()->isVisible());

        // It goes away with the editor.
        c.session.markSaved({});
        m_window->close();
        QTRY_VERIFY(!player());
    }

    void exportDialogCompletes()
    {
        importAll({media("red.mp4")});
        m_window->controller().addAssetsToTimeline({project().assets[0].id});
        ExportDialog d(session().snapshot(), m_dir.filePath("dialog.mp4"));
        d.show();
        const auto button = [&](const QString& text) -> QPushButton* {
            for (auto* b : d.findChildren<QPushButton*>())
                if (b->text() == text) return b;
            return nullptr;
        };
        QTest::mouseClick(button("Export"), Qt::LeftButton);
        QTRY_VERIFY_WITH_TIMEOUT(button("Play video")->isVisible(), 30000);
        QVERIFY(QFileInfo(m_dir.filePath("dialog.mp4")).size() > 1000);
        QVERIFY(!d.findChild<QCheckBox*>("exportCaptions")->isChecked()); // there are none

        // Captions can go into a file next to the video.
        QVERIFY(!m_window->controller().actions.exportCaptions->isEnabled());
        m_window->controller().addCaptions({{kSecond, kSecond, "Hello"}});
        QVERIFY(m_window->controller().actions.exportCaptions->isEnabled());
        ExportDialog with(session().snapshot(), m_dir.filePath("spoken.mp4"));
        with.show();
        auto* box = with.findChild<QCheckBox*>("exportCaptions");
        QVERIFY(box->isVisible());
        box->setChecked(true);
        for (auto* b : with.findChildren<QPushButton*>())
            if (b->text() == "Export") b->click();
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(m_dir.filePath("spoken.srt")), 30000);
        QFile srt(m_dir.filePath("spoken.srt"));
        QVERIFY(srt.open(QIODevice::ReadOnly));
        QCOMPARE(readSubtitles(srt.readAll()), (QList<CaptionLine>{{kSecond, kSecond, "Hello"}}));
    }
};

QTEST_MAIN(TestUi)
#include "test_ui.moc"
