#include "core/ProjectFile.h"
#include "ui/ExportDialog.h"
#include "ui/Inspector.h"
#include "ui/MainWindow.h"
#include "ui/MediaBin.h"
#include "ui/PlayerWindow.h"
#include "ui/PreviewPanel.h"
#include "ui/SidePanel.h"
#include "ui/Theme.h"
#include "ui/TimelinePanel.h"
#include "ui/TimelineView.h"
#include "ui/Widgets.h"

#include <QCheckBox>
#include <QDropEvent>
#include <QFileInfo>
#include <QLineEdit>
#include <QListView>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScreen>
#include <QSettings>
#include <QSignalSpy>
#include <QSlider>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>

using namespace fw;

static QString media(const char* name) { return qEnvironmentVariable("FRAMEWRIGHT_TEST_MEDIA") + "/" + name; }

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
        const auto block = [&] { return m_view->transitionRect(id); };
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
        session().selectTransition(id);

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
    }
};

QTEST_MAIN(TestUi)
#include "test_ui.moc"
