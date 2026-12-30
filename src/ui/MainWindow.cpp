#include "ui/MainWindow.h"

#include "core/Log.h"
#include "core/ProjectFile.h"
#include "media/Ffmpeg.h"
#include "media/MediaProbe.h"
#include "ui/ExportDialog.h"
#include "ui/Inspector.h"
#include "ui/PlayerWindow.h"
#include "ui/PreviewPanel.h"
#include "ui/SidePanel.h"
#include "ui/SilenceDialog.h"
#include "ui/SpeechDialog.h"
#include "ui/Theme.h"
#include "ui/TimelinePanel.h"
#include "ui/VoiceDialog.h"
#include "ui/TimelineView.h"
#include "ui/Widgets.h"

#include <QCloseEvent>
#include <QDesktopServices>
#include <QDir>
#include <QDragEnterEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QLineEdit>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QPushButton>
#include <QSettings>
#include <QSplitter>
#include <QStandardPaths>
#include <QUrl>
#include <QVBoxLayout>

namespace fw {
namespace {

QString lastFolder(const char* key, QStandardPaths::StandardLocation fallback)
{
    const QString dir = QSettings().value(QString::fromLatin1(key)).toString();
    return !dir.isEmpty() && QFileInfo(dir).isDir() ? dir : QStandardPaths::writableLocation(fallback);
}

QString exportPath(QString name, const char* extension)
{
    for (const char ch : {'\\', '/', ':', '*', '?', '"', '<', '>', '|'}) name.replace(QLatin1Char(ch), QLatin1Char('_'));
    return lastFolder("export/folder", QStandardPaths::MoviesLocation) + '/' + name + QString::fromLatin1(extension);
}

} // namespace

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent)
{
    setAcceptDrops(true);
    theme::styleWindow(this);
    createMenus();
    createLayout();

    connect(&m_c, &Controller::notify, this, [this](Controller::Level level, const QString& text) {
        m_banner->show(level == Controller::Level::Error ? "error" : level == Controller::Level::Warning ? "warning" : "info", text, level == Controller::Level::Info ? 6000 : 0);
    });
    connect(&m_c, &Controller::editTextRequested, m_inspector, &Inspector::focusText);
    connect(&m_c.session, &EditorSession::documentStateChanged, this, &MainWindow::refreshTitle);
    connect(&m_c.session, &EditorSession::projectChanged, this, [this] { m_export->setEnabled(!m_c.session.project().isEmpty()); });
    connect(m_preview, &PreviewPanel::openProjectRequested, this, [this](const QString& path) { if (confirmDiscard()) openProject(path); });
    m_c.engine.setProject(m_c.session.snapshot());
    m_export->setEnabled(false);
    refreshTitle();
    refreshRecents();

    m_timeline->view()->setFocus(); // not the project name, which would swallow Space and the other single-key shortcuts

    const QSettings s;
    if (!restoreGeometry(s.value("window/geometry").toByteArray())) resize(1360, 820);
    m_columns->restoreState(s.value("window/columns").toByteArray());
    m_rows->restoreState(s.value("window/rows").toByteArray());
}

MainWindow::~MainWindow()
{
    m_c.engine.shutdown(); // before the preview window it draws into is destroyed
    disconnect(&m_c, nullptr, nullptr, nullptr);
    disconnect(&m_c.session, nullptr, nullptr, nullptr);
    disconnect(&m_c.engine, nullptr, nullptr, nullptr);
    disconnect(&m_c.media, nullptr, nullptr, nullptr);
    delete m_player;
    // Widgets hold a pointer to m_c, and can still react to things like focus changes while being torn down, so all of
    // them have to go before m_c does. (QMainWindow's own destructor would delete them after our members.)
    m_name->disconnect(this);
    delete takeCentralWidget();
    delete menuWidget();
}

void MainWindow::createMenus()
{
    const auto make = [this](const char* icon, const QString& text, const QKeySequence& key, auto fn) {
        auto* a = new QAction(theme::icon(icon), text, this);
        a->setShortcut(key);
        a->setToolTip(key.isEmpty() ? text : QStringLiteral("%1  (%2)").arg(text, key.toString(QKeySequence::NativeText)));
        connect(a, &QAction::triggered, this, fn);
        return a;
    };
    m_new = make("add", "New project", QKeySequence::New, [this] { newProject(); });
    m_open = make("media", "Open project…", QKeySequence::Open, [this] {
        if (!confirmDiscard()) return;
        const QString f = QFileDialog::getOpenFileName(this, "Open project", lastFolder("project/folder", QStandardPaths::DocumentsLocation), "Framewright project (*.fwproj)");
        if (!f.isEmpty()) openProject(f);
    });
    m_save = make("check", "Save", QKeySequence::Save, [this] { save(); });
    m_saveAs = make("check", "Save as…", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_S), [this] { saveAs(); });
    m_import = make("import", "Import media…", QKeySequence(Qt::CTRL | Qt::Key_I), [this] { importDialog(); });
    m_export = make("export", "Export video…", QKeySequence(Qt::CTRL | Qt::Key_E), [this] { exportDialog(); });

    auto* bar = new QMenuBar;
    bar->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
    auto& A = m_c.actions;
    auto* file = bar->addMenu("&File");
    file->addAction(m_new);
    file->addAction(m_open);
    m_recentMenu = file->addMenu("Open recent");
    file->addSeparator();
    file->addAction(m_save);
    file->addAction(m_saveAs);
    file->addSeparator();
    file->addAction(m_import);
    file->addAction(m_export);
    file->addAction(A.exportCaptions);
    connect(A.exportCaptions, &QAction::triggered, this, &MainWindow::exportCaptions);
    file->addSeparator();
    file->addAction("Exit", QKeySequence(Qt::ALT | Qt::Key_F4), this, &QWidget::close);
    auto* edit = bar->addMenu("&Edit");
    edit->addActions({A.undo, A.redo});
    edit->addSeparator();
    edit->addActions({A.cut, A.copy, A.paste, A.duplicate});
    edit->addSeparator();
    edit->addActions({A.remove, A.rippleDelete});
    edit->addSeparator();
    edit->addActions({A.selectAll, A.deselect});
    auto* clip = bar->addMenu("&Clip");
    clip->addActions({A.split, A.trimLeft, A.trimRight});
    clip->addSeparator();
    clip->addActions({A.detachAudio, A.normalize, A.addText});
    clip->addSeparator();
    clip->addActions({A.recordVoice, A.removeSilence, A.autoCaptions});
    connect(A.autoCaptions, &QAction::triggered, this, [this] {
        m_c.engine.pause();
        SpeechDialog(&m_c, this).exec();
    });
    connect(A.recordVoice, &QAction::triggered, this, [this] {
        m_c.engine.pause();
        VoiceDialog(&m_c, this).exec();
    });
    connect(A.removeSilence, &QAction::triggered, this, [this] {
        m_c.engine.pause();
        SilenceDialog d(&m_c, this);
        if (d.exec() == QDialog::Accepted) m_c.removeParts(d.parts());
    });
    clip->addActions({A.keyframe, A.previousKeyframe, A.nextKeyframe});
    clip->addSeparator();
    clip->addActions({A.addVideoTrack, A.addAudioTrack});
    auto* view = bar->addMenu("&View");
    view->addActions({A.playPause, A.previousFrame, A.nextFrame, A.back, A.forward, A.toStart, A.toEnd});
    view->addSeparator();
    view->addActions({A.playFullScreen, A.playerWindow, A.smoothPreview});
    view->setToolTipsVisible(true);
    connect(A.playFullScreen, &QAction::triggered, this, [this] { openPlayer(true); });
    connect(A.playerWindow, &QAction::triggered, this, [this] { openPlayer(false); });
    view->addSeparator();
    view->addActions({A.zoomIn, A.zoomOut, A.zoomFit, A.snap});
    view->addSeparator();
    view->addAction("Reset panel layout", this, [this] {
        m_columns->setSizes({330, 700, 300});
        m_rows->setSizes({520, 290});
    });
    auto* help = bar->addMenu("&Help");
    help->addAction("Keyboard shortcuts", QKeySequence(Qt::Key_F1), this, &MainWindow::showShortcuts);
    help->addAction("Open log folder", this, [] { QDesktopServices::openUrl(QUrl::fromLocalFile(logDirectory())); });
    help->addSeparator();
    help->addAction("About Framewright", this, &MainWindow::showAbout);

    auto* header = new QWidget;
    header->setObjectName("headerBar");
    auto* l = new QHBoxLayout(header);
    l->setContentsMargins(12, 6, 10, 6);
    l->setSpacing(8);
    auto* left = new QWidget;
    auto* ll = new QHBoxLayout(left);
    ll->setContentsMargins(0, 0, 0, 0);
    ll->setSpacing(6);
    auto* mark = new QLabel;
    mark->setPixmap(theme::appIcon().pixmap(QSize(22, 22), devicePixelRatioF()));
    ll->addWidget(mark);
    ll->addWidget(bar);
    ll->addStretch();
    l->addWidget(left, 1);
    m_name = new QLineEdit;
    m_name->setObjectName("projectName");
    m_name->setAlignment(Qt::AlignCenter);
    m_name->setMaximumWidth(320);
    m_name->setMinimumWidth(140);
    m_name->setMaxLength(120);
    m_name->setToolTip("Project name");
    m_name->setAccessibleName("Project name");
    connect(m_name, &QLineEdit::editingFinished, this, [this] {
        m_c.session.setName(m_name->text());
        m_name->setText(m_c.session.project().name);
        m_timeline->view()->setFocus();
    });
    l->addWidget(m_name);
    auto* right = new QWidget;
    auto* rl = new QHBoxLayout(right);
    rl->setContentsMargins(0, 0, 0, 0);
    m_state = new QLabel;
    m_state->setObjectName("dim");
    rl->addWidget(m_state);
    rl->addStretch();
    auto* exportButton = new QPushButton(theme::icon("export", theme::kAccentText), "Export");
    exportButton->setObjectName("primary");
    exportButton->setToolTip(m_export->toolTip());
    connect(exportButton, &QPushButton::clicked, m_export, &QAction::trigger);
    connect(m_export, &QAction::enabledChanged, exportButton, &QWidget::setEnabled);
    rl->addWidget(exportButton);
    l->addWidget(right, 1);
    setMenuWidget(header);

    // Shortcuts keep working whatever menu or panel is showing.
    addActions({m_new, m_open, m_save, m_saveAs, m_import, m_export});
    addActions({A.undo, A.redo, A.cut, A.copy, A.paste, A.duplicate, A.selectAll, A.deselect, A.split, A.trimLeft, A.trimRight, A.remove, A.rippleDelete, A.detachAudio, A.normalize, A.snap, A.addText, A.recordVoice, A.removeSilence, A.autoCaptions, A.keyframe, A.previousKeyframe, A.nextKeyframe,
                A.addVideoTrack, A.addAudioTrack, A.playPause, A.previousFrame, A.nextFrame, A.back, A.forward, A.toStart, A.toEnd, A.zoomIn, A.zoomOut, A.zoomFit, A.playFullScreen, A.playerWindow});
}

void MainWindow::createLayout()
{
    auto* central = new QWidget;
    auto* l = new QVBoxLayout(central);
    l->setContentsMargins(8, 0, 8, 8);
    l->setSpacing(6);
    m_banner = new Banner;
    l->addWidget(m_banner);
    m_preview = new PreviewPanel(&m_c, m_import);
    m_inspector = new Inspector(&m_c);
    m_timeline = new TimelinePanel(&m_c);
    m_columns = new QSplitter(Qt::Horizontal);
    m_columns->addWidget(new SidePanel(&m_c, m_import));
    m_columns->addWidget(m_preview);
    m_columns->addWidget(m_inspector);
    m_columns->setStretchFactor(0, 0);
    m_columns->setStretchFactor(1, 1);
    m_columns->setStretchFactor(2, 0);
    m_columns->setSizes({330, 700, 300});
    m_preview->setMinimumWidth(420);
    m_rows = new QSplitter(Qt::Vertical);
    m_rows->addWidget(m_columns);
    m_rows->addWidget(m_timeline);
    m_rows->setStretchFactor(0, 1);
    m_rows->setStretchFactor(1, 0);
    m_rows->setSizes({520, 290});
    for (auto* s : {m_columns, m_rows}) {
        s->setHandleWidth(6);
        s->setChildrenCollapsible(false);
    }
    l->addWidget(m_rows, 1);
    setCentralWidget(central);
}

// ---- documents ----

void MainWindow::refreshTitle()
{
    const auto& s = m_c.session;
    if (!m_name->hasFocus()) m_name->setText(s.project().name);
    m_state->setText(s.isDirty() ? "Unsaved changes" : s.path().isEmpty() ? QString() : "Saved");
    setWindowTitle(QStringLiteral("%1[*] - Framewright").arg(s.path().isEmpty() ? s.project().name : QFileInfo(s.path()).completeBaseName()));
    setWindowModified(s.isDirty());
}

void MainWindow::refreshRecents()
{
    m_recentMenu->clear();
    QList<QPair<QString, QString>> list;
    for (const auto& r : m_c.library->recents()) {
        if (!QFileInfo::exists(r.path)) continue; // may be on a drive that is not connected; keep it in the database
        list.append({r.name, r.path});
        auto* a = m_recentMenu->addAction(QStringLiteral("%1   %2").arg(r.name, QDir::toNativeSeparators(r.path)));
        connect(a, &QAction::triggered, this, [this, path = r.path] { if (confirmDiscard()) openProject(path); });
    }
    m_recentMenu->setEnabled(!list.isEmpty());
    m_preview->setRecentProjects(list);
}

bool MainWindow::confirmDiscard()
{
    if (!m_c.session.isDirty()) return true;
    m_c.engine.pause();
    QMessageBox box(QMessageBox::Warning, "Save changes?", QStringLiteral("Save the changes to \"%1\"?").arg(m_c.session.project().name), QMessageBox::NoButton, this);
    box.setInformativeText("If you don't save, they will be lost.");
    auto* saveButton = box.addButton("Save", QMessageBox::AcceptRole);
    auto* discard = box.addButton("Don't save", QMessageBox::DestructiveRole);
    box.addButton("Cancel", QMessageBox::RejectRole);
    box.setDefaultButton(saveButton);
    theme::styleWindow(&box);
    box.exec();
    if (box.clickedButton() == saveButton) return save();
    if (box.clickedButton() != discard) return false;
    m_c.autosave.clear();
    return true;
}

void MainWindow::newProject()
{
    if (!confirmDiscard()) return;
    m_c.engine.pause();
    m_c.session.reset(Project::create(), {});
    m_c.engine.seek(0);
    m_banner->hide();
}

bool MainWindow::openProject(const QString& path)
{
    QString error;
    auto p = ProjectFile::load(path, &error);
    if (!p) {
        m_banner->show("error", error.toHtmlEscaped());
        return false;
    }
    m_c.engine.pause();
    const QString clean = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
    const auto missing = std::count_if(p->assets.cbegin(), p->assets.cend(), [](const MediaAsset& a) { return a.missing && !SoundLibrary::fromPath(a.path) && !StickerLibrary::fromPath(a.path); }); // those are made again
    m_c.session.reset(std::move(*p), clean);
    m_c.engine.seek(0);
    m_banner->hide();
    if (missing > 0)
        m_banner->show("warning", QStringLiteral("%1 could not be found. Clips using missing media show as \"Media offline\". Right-click them in the media bin to locate the files.")
                                      .arg(missing == 1 ? QStringLiteral("1 media file") : QStringLiteral("%1 media files").arg(missing)));
    m_c.library->addRecent(clean, m_c.session.project().name);
    QSettings().setValue("project/folder", QFileInfo(clean).absolutePath());
    refreshRecents();
    m_timeline->view()->zoomToFit();
    return true;
}

bool MainWindow::save()
{
    if (m_c.session.path().isEmpty()) return saveAs();
    QString error;
    if (!ProjectFile::save(m_c.session.project(), m_c.session.path(), &error)) {
        QMessageBox::warning(this, "The project was not saved", error + "\n\nTry \"Save as\" with a different folder.");
        return false;
    }
    m_c.session.markSaved(m_c.session.path());
    m_c.library->addRecent(m_c.session.path(), m_c.session.project().name);
    refreshRecents();
    return true;
}

bool MainWindow::saveAs()
{
    const auto& s = m_c.session;
    QString name = s.project().name;
    for (const char ch : {'\\', '/', ':', '*', '?', '"', '<', '>', '|'}) name.replace(QLatin1Char(ch), QLatin1Char('_'));
    const QString suggestion = s.path().isEmpty() ? lastFolder("project/folder", QStandardPaths::DocumentsLocation) + '/' + name + ".fwproj" : s.path();
    const QString f = QFileDialog::getSaveFileName(this, "Save project", suggestion, "Framewright project (*.fwproj)");
    if (f.isEmpty()) return false;
    // An untitled project takes the name of its file.
    if (s.project().name == Project().name) m_c.session.setName(QFileInfo(f).completeBaseName());
    QString error;
    if (!ProjectFile::save(s.project(), f, &error)) {
        QMessageBox::warning(this, "The project was not saved", error);
        return false;
    }
    m_c.session.markSaved(QDir::cleanPath(f));
    m_c.library->addRecent(QDir::cleanPath(f), s.project().name);
    QSettings().setValue("project/folder", QFileInfo(f).absolutePath());
    refreshRecents();
    return true;
}

void MainWindow::offerRecovery()
{
    for (auto& r : Autosave::findRecoveries()) {
        QMessageBox box(QMessageBox::Question, "Restore unsaved work?",
                        QStringLiteral("Framewright closed before \"%1\" was saved.").arg(r.project.name), QMessageBox::NoButton, this);
        box.setInformativeText(QStringLiteral("A backup from %1 is available.").arg(QLocale().toString(r.saved, QLocale::ShortFormat)));
        auto* restore = box.addButton("Restore", QMessageBox::AcceptRole);
        auto* discard = box.addButton("Delete backup", QMessageBox::DestructiveRole);
        box.addButton("Not now", QMessageBox::RejectRole);
        box.setDefaultButton(restore);
        theme::styleWindow(&box);
        box.exec();
        if (box.clickedButton() == discard) {
            Autosave::discard(r);
        } else if (box.clickedButton() == restore) {
            m_c.session.reset(std::move(r.project), r.originalPath, true);
            m_timeline->view()->zoomToFit();
            return; // others are offered next time
        }
    }
}

void MainWindow::closeEvent(QCloseEvent* e)
{
    if (!confirmDiscard()) {
        e->ignore();
        return;
    }
    QSettings s;
    s.setValue("window/geometry", saveGeometry());
    s.setValue("window/columns", m_columns->saveState());
    s.setValue("window/rows", m_rows->saveState());
    if (m_player) m_player->close();
    e->accept();
}

void MainWindow::changeEvent(QEvent* e)
{
    // Files may have been moved or drives plugged in while another program was in front.
    if (e->type() == QEvent::ActivationChange && isActiveWindow()) m_c.refreshMissing();
    QMainWindow::changeEvent(e);
}

// ---- import and export ----

void MainWindow::importDialog()
{
    const auto pattern = [](const QStringList& ext) { return "*." + ext.join(" *."); };
    const QString v = pattern(MediaProbe::videoExtensions()), a = pattern(MediaProbe::audioExtensions()), i = pattern(MediaProbe::imageExtensions());
    const auto files = QFileDialog::getOpenFileNames(this, "Import media", lastFolder("import/folder", QStandardPaths::MoviesLocation),
                                                     QStringLiteral("Media files (%1 %2 %3 *.srt *.vtt);;Video (%1);;Audio (%2);;Images (%3);;Captions (*.srt *.vtt);;All files (*)").arg(v, a, i));
    if (files.isEmpty()) return;
    QSettings().setValue("import/folder", QFileInfo(files.first()).absolutePath());
    m_c.importFiles(files);
}

void MainWindow::dragEnterEvent(QDragEnterEvent* e)
{
    if (e->mimeData()->hasUrls()) e->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent* e)
{
    QStringList files;
    for (const auto& u : e->mimeData()->urls())
        if (u.isLocalFile()) files.append(u.toLocalFile());
    e->acceptProposedAction();
    if (files.size() == 1 && files.first().endsWith(".fwproj", Qt::CaseInsensitive)) {
        if (confirmDiscard()) openProject(files.first());
        return;
    }
    if (!files.isEmpty()) m_c.importFiles(files);
}

void MainWindow::exportDialog()
{
    if (m_c.session.project().isEmpty()) return;
    m_c.engine.pause();
    ExportDialog(m_c.session.snapshot(), exportPath(m_c.session.project().name, ".mp4"), this).exec();
}

void MainWindow::exportCaptions()
{
    const QString f = QFileDialog::getSaveFileName(this, "Export captions", exportPath(m_c.session.project().name, ".srt"), "SubRip (*.srt);;WebVTT (*.vtt)");
    if (f.isEmpty()) return;
    QSettings().setValue("export/folder", QFileInfo(f).absolutePath());
    if (const QString error = Controller::writeCaptions(m_c.session.project(), f); !error.isEmpty()) m_banner->show("error", error.toHtmlEscaped());
    else m_banner->show("info", QStringLiteral("The captions are in %1.").arg(QDir::toNativeSeparators(f).toHtmlEscaped()), 6000);
}

void MainWindow::openPlayer(bool fullScreen)
{
    if (!m_player) m_player = new PlayerWindow(&m_c);
    m_player->open(screen(), fullScreen);
}

// ---- help ----

void MainWindow::showShortcuts()
{
    QString rows;
    const auto add = [&](const QString& name, const QString& keys) {
        rows += QStringLiteral("<tr><td style='padding:3px 24px 3px 0'>%1</td><td style='padding:3px 0;color:#ff9a72'>%2</td></tr>").arg(name, keys.toHtmlEscaped());
    };
    const auto& A = m_c.actions;
    for (const auto* a : {A.playPause, A.playFullScreen, A.playerWindow, A.previousFrame, A.nextFrame, A.back, A.forward, A.split, A.trimLeft, A.trimRight, A.remove, A.rippleDelete, A.duplicate, A.addText, A.snap, A.undo, A.redo, A.zoomIn, A.zoomOut, A.zoomFit,
                          static_cast<QAction*>(m_import), static_cast<QAction*>(m_export)})
        add(a->text(), a->shortcut().toString(QKeySequence::NativeText));
    add("Zoom the timeline", "Ctrl + mouse wheel");
    add("Scroll the timeline", "Shift + mouse wheel");
    add("Ignore snapping while dragging", "Hold Alt");
    QMessageBox box(QMessageBox::NoIcon, "Keyboard shortcuts", "<table>" + rows + "</table>", QMessageBox::Close, this);
    theme::styleWindow(&box);
    box.exec();
}

void MainWindow::showAbout()
{
    QMessageBox box(QMessageBox::NoIcon, "About Framewright",
                    QStringLiteral("<h3>Framewright %1</h3><p>A video editor for Windows.</p>"
                                   "<p>Uses Qt %2 and FFmpeg %3, both under the GNU Lesser General Public License version 3. "
                                   "Their source code is available from qt.io and ffmpeg.org. H.264 encoding may use Cisco's OpenH264 (BSD licence).</p>")
                        .arg(QStringLiteral(FRAMEWRIGHT_VERSION), QString::fromLatin1(qVersion()), ff::versionString()),
                    QMessageBox::Close, this);
    box.setIconPixmap(theme::appIcon().pixmap(QSize(64, 64), devicePixelRatioF()));
    theme::styleWindow(&box);
    box.exec();
}

} // namespace fw
