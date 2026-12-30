#include "ui/Controller.h"

#include "core/Keyframes.h"
#include "core/Log.h"
#include "core/ProjectFile.h"
#include "media/MediaProbe.h"
#include "render/ColorTable.h"
#include "ui/Theme.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QApplication>
#include <QFileDialog>
#include <QFileInfo>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <cmath>

namespace fw {
namespace {
constexpr double kStickerSize = 0.32; ///< of the shorter side of the canvas
} // namespace

Controller::Controller(QObject* parent)
    : QObject(parent), library(std::make_shared<LibraryStore>()), media(library), autosave(&session)
{
    createActions();
    connect(&session, &EditorSession::projectChanged, this, [this] { engine.setProject(session.snapshot()); });
    connect(&session, &EditorSession::projectChanged, this, &Controller::updateActions);
    connect(&session, &EditorSession::historyChanged, this, &Controller::updateActions);
    connect(&session, &EditorSession::selectionChanged, this, &Controller::updateActions);
    connect(&session, &EditorSession::selectionChanged, this, [this] {
        const auto* c = selectedClip();
        engine.setHighlight(c && clipHasVideo(session.project(), *c) ? c->id : QString());
    });
    connect(&session, &EditorSession::selectionChanged, this, [this] { setPicking(false); });
    connect(&engine, &PlaybackEngine::colorSampled, this, [this](const QString& id, const QColor& colour, bool picked) {
        if (!colour.isValid()) return;
        // What the program found by itself is undone together with turning it on.
        session.edit(picked ? "Pick screen colour" : "Green screen", [&](Project& p) {
            auto* c = p.clip(id);
            if (!c || p.tracks[p.trackIndexOfClip(id)].locked || (!picked && c->key.color != ChromaKey().color)) return false;
            c->key.color = colour;
            c->key.on = c->key.on || picked;
            return true;
        }, picked ? QString() : "key" + id);
    });
    connect(&media, &MediaService::imported, this, &Controller::onImported);
    connect(&media, &MediaService::importFailed, this, [this](const QString& path, const QString& message) {
        const QString clean = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
        m_placements.remove(clean);
        m_relinks.remove(clean);
        m_importErrors.append(QStringLiteral("<b>%1</b>: %2").arg(QFileInfo(path).fileName().toHtmlEscaped(), message.toHtmlEscaped()));
    });
    connect(&media, &MediaService::importsFinished, this, [this] {
        if (m_importErrors.isEmpty()) return;
        const auto errors = std::exchange(m_importErrors, {});
        QString text = errors.mid(0, 4).join(QStringLiteral("<br>"));
        if (errors.size() > 4) text += QStringLiteral("<br>…and %1 more. Details are in the log (Help menu).").arg(errors.size() - 4);
        emit notify(Level::Error, text);
    });
    connect(&sounds, &SoundLibrary::ready, this, [this](const QString& id, const QString& path) {
        const auto assets = session.project().assets;
        for (const auto& a : assets)
            if (const auto* s = a.missing ? SoundLibrary::fromPath(a.path) : nullptr; s && s->id == id) relink(a.id, path);
        for (const auto& where : m_soundPlacements.take(id)) importFiles({path}, where);
    });
    connect(&sounds, &SoundLibrary::failed, this, [this](const QString& id, const QString& message) {
        m_soundPlacements.remove(id);
        emit notify(Level::Error, message.toHtmlEscaped());
    });
    connect(&session, &EditorSession::assetsChanged, this, &Controller::restoreLibraryFiles);
    connect(&session, &EditorSession::assetsChanged, this, &Controller::updateProxies);
    connect(&proxies, &ProxyService::ready, this, [this](const QString& path, const QString& proxy) {
        if (!actions.smoothPreview->isChecked()) return;
        session.updateAssets([&](QList<MediaAsset>& assets) {
            for (auto& a : assets)
                if (a.path == path) a.proxy = proxy;
        }, false);
    });
    connect(&engine, &PlaybackEngine::warning, this, [this](const QString& m) { emit notify(Level::Warning, m.toHtmlEscaped()); });
    connect(&engine, &PlaybackEngine::fatalError, this, [this](const QString& m) { emit notify(Level::Error, m.toHtmlEscaped()); });
    connect(&engine, &PlaybackEngine::playingChanged, this, [this](bool playing) {
        actions.playPause->setIcon(theme::icon(playing ? "pause" : "play"));
        actions.playPause->setText(playing ? QStringLiteral("Pause") : QStringLiteral("Play"));
    });
    connect(&autosave, &Autosave::autosaveFailed, this, [this](const QString& m) {
        emit notify(Level::Warning, QStringLiteral("Your work could not be backed up automatically (%1). Save the project to be safe.").arg(m.toHtmlEscaped()));
    });
    updateActions();
}

Controller::~Controller()
{
    // The engine emits from its own threads; stop it before anything it reports to goes away.
    engine.shutdown();
}

void Controller::createActions()
{
    const auto make = [this](const char* icon, const QString& text, const QList<QKeySequence>& keys, auto&& fn) {
        auto* a = new QAction(theme::icon(icon), text, this);
        a->setShortcuts(keys);
        a->setToolTip(keys.isEmpty() ? text : QStringLiteral("%1  (%2)").arg(text, keys.first().toString(QKeySequence::NativeText)));
        connect(a, &QAction::triggered, this, fn);
        return a;
    };
    auto& A = actions;
    A.undo = make("undo", "Undo", {QKeySequence::Undo}, [this] { session.undo(); });
    A.redo = make("redo", "Redo", {QKeySequence(Qt::CTRL | Qt::Key_Y), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Z)}, [this] { session.redo(); });
    A.copy = make("media", "Copy", {QKeySequence::Copy}, [this] {
        m_clipboard = ops::copyClips(session.project(), session.selection());
        updateActions();
    });
    A.cut = make("media", "Cut", {QKeySequence::Cut}, [this] {
        m_clipboard = ops::copyClips(session.project(), session.selection());
        const auto ids = session.selection();
        session.edit("Cut", [&](Project& p) { return ops::deleteClips(p, ids, false); });
    });
    A.paste = make("media", "Paste at playhead", {QKeySequence::Paste}, [this] {
        QSet<QString> added;
        session.edit("Paste", [&](Project& p) { added = ops::pasteClips(p, m_clipboard, playhead()); return !added.isEmpty(); });
        if (!added.isEmpty()) session.select(added);
    });
    A.duplicate = make("add", "Duplicate", {QKeySequence(Qt::CTRL | Qt::Key_D)}, [this] {
        QSet<QString> added;
        const auto ids = session.selection();
        session.edit("Duplicate", [&](Project& p) { added = ops::duplicateClips(p, ids); return !added.isEmpty(); });
        if (!added.isEmpty()) session.select(added);
    });
    A.selectAll = make("check", "Select all clips", {QKeySequence::SelectAll}, [this] {
        QSet<QString> ids;
        for (const auto& t : session.project().tracks)
            for (const auto& c : t.clips) ids.insert(c.id);
        session.select(ids);
    });
    A.deselect = make("close", "Deselect", {QKeySequence(Qt::Key_Escape)}, [this] { session.select({}); });
    A.split = make("split", "Split at playhead", {QKeySequence(Qt::Key_S), QKeySequence(Qt::CTRL | Qt::Key_B)}, [this] {
        const TimeUs t = playhead();
        // Split the selection if the playhead is over it, otherwise whatever is under the playhead.
        QSet<QString> ids;
        for (const auto& id : session.selection())
            if (const auto* c = session.project().clip(id); c && t > c->start && t < c->end()) ids.insert(id);
        if (!session.edit("Split", [&](Project& p) { return ops::splitClips(p, ids, t); }))
            emit notify(Level::Info, "Move the playhead inside a clip to split it.");
    });
    const auto trimTo = [this](ops::Edge edge) {
        const TimeUs t = playhead();
        QSet<QString> ids = session.selection();
        if (ids.isEmpty())
            for (const auto& track : session.project().tracks)
                for (const auto& c : track.clips)
                    if (t > c.start && t < c.end()) ids.insert(c.id);
        session.edit(edge == ops::Edge::Start ? "Trim start" : "Trim end", [&](Project& p) {
            bool any = false;
            for (const auto& id : ids)
                if (const auto* c = p.clip(id); c && t > c->start && t < c->end()) any |= ops::trimClip(p, id, edge, t);
            return any;
        });
    };
    A.trimLeft = make("trim-left", "Trim start to playhead", {QKeySequence(Qt::Key_Q)}, [=] { trimTo(ops::Edge::Start); });
    A.trimRight = make("trim-right", "Trim end to playhead", {QKeySequence(Qt::Key_W)}, [=] { trimTo(ops::Edge::End); });
    A.remove = make("delete", "Delete", {QKeySequence(Qt::Key_Delete), QKeySequence(Qt::Key_Backspace)}, [this] {
        if (const QString id = session.selectedBlock(); !id.isEmpty()) {
            session.edit(session.selectedEffect().isEmpty() ? "Remove transition" : "Remove effect", [&](Project& p) { return ops::removeBlock(p, id); });
            return;
        }
        const auto ids = session.selection();
        session.edit("Delete", [&](Project& p) { return ops::deleteClips(p, ids, false); });
    });
    A.rippleDelete = make("delete", "Delete and close gap", {QKeySequence(Qt::SHIFT | Qt::Key_Delete)}, [this] {
        const auto ids = session.selection();
        session.edit("Ripple delete", [&](Project& p) { return ops::deleteClips(p, ids, true); });
    });
    A.detachAudio = make("audio", "Detach audio", {QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_S)}, [this] {
        if (const auto* c = selectedClip()) session.edit("Detach audio", [id = c->id](Project& p) { return ops::detachAudio(p, id); });
    });
    A.detachAudio->setShortcuts(QList<QKeySequence>{}); // Ctrl+Shift+S is Save As
    A.detachAudio->setToolTip("Detach audio");
    A.normalize = make("volume", "Normalize volume", {}, [this] { normalizeSelection(); });
    A.exportCaptions = make("caption", QString::fromUtf8("Export captions…"), {}, [] {});
    A.exportCaptions->setToolTip("Save all captions as a subtitle file (SRT or VTT), for example for YouTube");
    A.normalize->setToolTip("Set the volume so that the loudest moment is just below the maximum");
    A.autoCaptions = make("caption", QString::fromUtf8("Captions from speech…"), {}, [] {});
    A.autoCaptions->setToolTip("Write down what is said in the video, as captions");
    A.recordVoice = make("mic", QString::fromUtf8("Record voice-over…"), {}, [] {});
    A.recordVoice->setToolTip("Speak while watching the video");
    A.removeSilence = make("silence", QString::fromUtf8("Remove silent parts…"), {}, [] {});
    A.removeSilence->setToolTip("Cut the pauses out of speech, on all tracks together");
    A.keyframe = make("keyframe", "Add or remove keyframe", {QKeySequence(Qt::CTRL | Qt::Key_K)}, [this] { toggleKeyframe(); });
    const auto toKeyframe = [this](int direction) {
        const auto* c = selectedClip();
        if (!c) return;
        std::optional<TimeUs> best;
        for (const auto& k : c->keyframes) {
            const TimeUs t = roundToFrame(c->start + k.offset, session.project().fps);
            if (t < c->start || t >= c->end() || (t - playhead()) * direction <= 1) continue;
            if (!best || std::abs(t - playhead()) < std::abs(*best - playhead())) best = t;
        }
        if (!best) return;
        engine.pause();
        engine.seek(*best);
    };
    A.previousKeyframe = make("prev-frame", "Go to previous keyframe", {QKeySequence(Qt::CTRL | Qt::Key_Left)}, [=] { toKeyframe(-1); });
    A.nextKeyframe = make("next-frame", "Go to next keyframe", {QKeySequence(Qt::CTRL | Qt::Key_Right)}, [=] { toKeyframe(1); });
    A.snap = make("snap", "Snapping", {QKeySequence(Qt::Key_N)}, [] {});
    A.snap->setCheckable(true);
    A.snap->setChecked(true);
    A.addText = make("text", "Add text", {QKeySequence(Qt::Key_T)}, [this] { addTextClip(0); });
    A.addVideoTrack = make("add-track", "Add video track", {}, [this] { session.edit("Add track", [](Project& p) { ops::addTrack(p, TrackKind::Video); return true; }); });
    A.addAudioTrack = make("add-track", "Add audio track", {}, [this] { session.edit("Add track", [](Project& p) { ops::addTrack(p, TrackKind::Audio); return true; }); });

    const auto step = [this](TimeUs delta) {
        engine.pause();
        engine.seek(std::clamp<TimeUs>(playhead() + delta, 0, std::max<TimeUs>(0, session.project().duration())));
    };
    A.playPause = make("play", "Play", {QKeySequence(Qt::Key_Space), QKeySequence(Qt::Key_K)}, [this] { engine.togglePlay(); });
    A.previousFrame = make("prev-frame", "Previous frame", {QKeySequence(Qt::Key_Left)}, [=, this] { step(-frameDuration(session.project().fps)); });
    A.nextFrame = make("next-frame", "Next frame", {QKeySequence(Qt::Key_Right)}, [=, this] { step(frameDuration(session.project().fps)); });
    A.back = make("prev-frame", "Back 1 second", {QKeySequence(Qt::SHIFT | Qt::Key_Left)}, [=] { step(-kSecond); });
    A.forward = make("next-frame", "Forward 1 second", {QKeySequence(Qt::SHIFT | Qt::Key_Right)}, [=] { step(kSecond); });
    A.toStart = make("to-start", "Go to start", {QKeySequence(Qt::Key_Home)}, [this] { engine.seek(0); });
    A.toEnd = make("to-end", "Go to end", {QKeySequence(Qt::Key_End)}, [this] {
        engine.pause();
        engine.seek(session.project().duration());
    });
    A.zoomIn = make("zoom-in", "Zoom in", {QKeySequence(Qt::CTRL | Qt::Key_Equal), QKeySequence(Qt::CTRL | Qt::Key_Plus)}, [] {});
    A.zoomOut = make("zoom-out", "Zoom out", {QKeySequence(Qt::CTRL | Qt::Key_Minus)}, [] {});
    A.smoothPreview = make("film", "Smooth preview of large videos", {}, [this] {
        QSettings().setValue("preview/proxies", actions.smoothPreview->isChecked());
        updateProxies();
    });
    A.smoothPreview->setCheckable(true);
    A.smoothPreview->setChecked(QSettings().value("preview/proxies", false).toBool());
    A.smoothPreview->setToolTip("Makes small copies of videos larger than full HD in the background and shows those in the preview. Exports always use the original.");
    A.playFullScreen = make("fullscreen", "Play full screen", {QKeySequence(Qt::Key_F11)}, [] {});
    A.playerWindow = make("pop-out", "Open video in its own window", {QKeySequence(Qt::SHIFT | Qt::Key_F11)}, [] {});
    A.zoomFit = make("fit", "Fit timeline", {QKeySequence(Qt::SHIFT | Qt::Key_Z)}, [] {});
}

void Controller::updateActions()
{
    auto& A = actions;
    const bool any = !session.selection().isEmpty();
    const bool content = !session.project().isEmpty();
    A.undo->setEnabled(session.canUndo());
    A.undo->setText(session.canUndo() ? QStringLiteral("Undo %1").arg(session.undoLabel().toLower()) : QStringLiteral("Undo"));
    A.redo->setEnabled(session.canRedo());
    A.redo->setText(session.canRedo() ? QStringLiteral("Redo %1").arg(session.redoLabel().toLower()) : QStringLiteral("Redo"));
    for (auto* a : {A.cut, A.copy, A.duplicate, A.remove, A.rippleDelete, A.deselect}) a->setEnabled(any);
    for (auto* a : {A.split, A.trimLeft, A.trimRight, A.selectAll, A.playPause, A.previousFrame, A.nextFrame, A.back, A.forward, A.toStart, A.toEnd, A.zoomFit, A.playFullScreen, A.playerWindow})
        a->setEnabled(content);
    if (!session.selectedBlock().isEmpty())
        for (auto* a : {A.remove, A.deselect}) a->setEnabled(true);
    A.paste->setEnabled(!m_clipboard.empty());
    A.exportCaptions->setEnabled(std::any_of(session.project().tracks.cbegin(), session.project().tracks.cend(), [](const Track& t) { return !t.hidden && std::any_of(t.clips.cbegin(), t.clips.cend(), isCaption); }));
    A.normalize->setEnabled(std::any_of(session.selection().cbegin(), session.selection().cend(), [this](const QString& id) {
        const auto* k = session.project().clip(id);
        return k && clipHasAudio(session.project(), *k);
    }));
    const auto* c = selectedClip();
    for (auto* a : {A.removeSilence, A.autoCaptions}) a->setEnabled(!speechClips().isEmpty());
    A.keyframe->setEnabled(c && clipHasVideo(session.project(), *c) && session.project().tracks[session.project().trackIndexOfClip(c->id)].kind == TrackKind::Video);
    for (auto* a : {A.previousKeyframe, A.nextKeyframe}) a->setEnabled(c && !c->keyframes.isEmpty());
    A.detachAudio->setEnabled(c && clipHasVideo(session.project(), *c) && clipHasAudio(session.project(), *c)
                              && session.project().tracks[session.project().trackIndexOfClip(c->id)].kind == TrackKind::Video);
}

const Clip* Controller::selectedClip() const
{
    return session.selection().size() == 1 ? session.project().clip(*session.selection().cbegin()) : nullptr;
}

QStringList Controller::mediaFiles(const QStringList& paths)
{
    const QStringList known = MediaProbe::videoExtensions() + MediaProbe::audioExtensions() + MediaProbe::imageExtensions();
    QStringList out;
    for (const auto& path : paths) {
        if (!QFileInfo(path).isDir()) {
            out.append(path); // an explicitly chosen file is always tried; probing explains if it does not work
            continue;
        }
        QDirIterator it(path, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext() && out.size() < 1000)
            if (const auto info = it.nextFileInfo(); known.contains(info.suffix().toLower())) out.append(info.filePath());
    }
    return out;
}

void Controller::importFiles(const QStringList& paths, const std::optional<Placement>& placement)
{
    QStringList fresh;
    bool captions = false;
    for (const auto& path : mediaFiles(paths)) {
        if (isSubtitleFile(path)) {
            importCaptions(path);
            captions = true;
            continue;
        }
        const QString clean = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
        const auto& assets = session.project().assets;
        const auto it = std::find_if(assets.cbegin(), assets.cend(), [&](const MediaAsset& a) { return a.path.compare(clean, Qt::CaseInsensitive) == 0; });
        if (it != assets.cend() && !it->missing) {
            if (placement) placeAsset(it->id, *placement); // already in the bin
            continue;
        }
        if (placement) {
            m_placements[clean].append(*placement);
            if (m_placements[clean].size() > 1) continue; // its import is already under way
        }
        fresh.append(path);
    }
    if (!fresh.isEmpty()) media.import(fresh);
    else if (!paths.isEmpty() && !placement && !captions) emit notify(Level::Info, "Nothing new to import: these files are already in the media bin, or the folder contains no media.");
}

void Controller::onImported(const MediaAsset& imported)
{
    MediaAsset a = imported;
    if (const QString target = m_relinks.take(a.path); !target.isEmpty()) {
        session.updateAssets([&](QList<MediaAsset>& assets) {
            for (auto& old : assets)
                if (old.id == target) {
                    a.id = old.id;
                    old = a;
                }
        });
        return;
    }
    QString id;
    session.updateAssets([&](QList<MediaAsset>& assets) {
        for (auto& old : assets)
            if (old.path.compare(a.path, Qt::CaseInsensitive) == 0) { // reimport of a file that had gone missing
                id = a.id = old.id;
                old = a;
                return;
            }
        id = a.id = newId();
        assets.append(a);
    });
    for (const auto& where : m_placements.take(a.path)) placeAsset(id, where);
    if (ProxyService::isLarge(a) && !actions.smoothPreview->isChecked() && !QSettings().value("hints/smoothPreview").toBool()) {
        QSettings().setValue("hints/smoothPreview", true);
        emit notify(Level::Info, "This is a large video. If it does not play smoothly, turn on <b>View > Smooth preview of large videos</b>.");
    }
}

void Controller::updateProxies()
{
    const bool on = actions.smoothPreview->isChecked();
    const auto assets = session.project().assets;
    if (!on) proxies.cancelAll();
    for (const auto& a : assets)
        if (on && ProxyService::isLarge(a) && a.proxy.isEmpty()) proxies.request(a);
    if (!on && std::any_of(assets.cbegin(), assets.cend(), [](const MediaAsset& a) { return !a.proxy.isEmpty(); }))
        session.updateAssets([](QList<MediaAsset>& all) { for (auto& a : all) a.proxy.clear(); }, false);
}

void Controller::addSound(const QString& soundId, const std::optional<Placement>& where)
{
    if (!SoundLibrary::find(soundId)) return;
    m_soundPlacements[soundId].append(where.value_or(Placement{.start = playhead(), .automatic = true}));
    sounds.prepare(soundId);
}

void Controller::addRecording(const QString& path, TimeUs start, TimeUs skip)
{
    importFiles({path}, Placement{.start = start, .automatic = true, .skip = skip});
}

void Controller::addSticker(const QString& stickerId, const std::optional<Placement>& where)
{
    const auto* s = StickerLibrary::find(stickerId);
    if (!s) return;
    if (const QString error = StickerLibrary::create(*s); !error.isEmpty()) {
        emit notify(Level::Error, error.toHtmlEscaped());
        return;
    }
    importFiles({StickerLibrary::filePath(*s)}, where.value_or(Placement{.start = playhead(), .automatic = true}));
}

void Controller::restoreLibraryFiles()
{
    const auto assets = session.project().assets;
    for (const auto& a : assets) {
        if (!a.missing) continue;
        if (const auto* s = SoundLibrary::fromPath(a.path)) sounds.prepare(s->id);
        const auto* sticker = StickerLibrary::fromPath(a.path);
        if (!sticker || m_relinks.key(a.id).size()) continue; // or it is on its way
        if (const QString error = StickerLibrary::create(*sticker); error.isEmpty()) relink(a.id, StickerLibrary::filePath(*sticker));
        else emit notify(Level::Error, error.toHtmlEscaped());
    }
}

bool Controller::hasSpeed(const Clip& c) const
{
    const auto* a = session.project().asset(c.assetId);
    return c.type == ClipType::Media && a && a->kind != MediaKind::Image;
}

void Controller::setSpeed(double speed)
{
    const auto ids = session.selection();
    session.edit("Clip speed", [&](Project& p) {
        bool changed = false;
        for (const auto& id : ids) changed |= ops::setSpeed(p, id, speed);
        return changed;
    });
}

void Controller::normalizeSelection()
{
    const auto& p = session.project();
    QHash<QString, double> volumes;
    bool waiting = false;
    for (const auto& id : session.selection()) {
        const auto* c = p.clip(id);
        const auto* a = c && clipHasAudio(p, *c) ? p.asset(c->assetId) : nullptr;
        if (!a || a->missing || p.tracks[p.trackIndexOfClip(id)].locked) continue;
        const QByteArray peaks = media.peaks(*a);
        waiting |= peaks.isEmpty();
        const auto first = c->sourceIn * MediaProbe::kPeaksPerSecond / kSecond, last = c->sourceTime(c->end()) * MediaProbe::kPeaksPerSecond / kSecond;
        int peak = 0;
        for (auto i = first; i <= last && i < peaks.size(); ++i) peak = std::max<int>(peak, uchar(peaks[i]));
        if (peak > 0) volumes[id] = std::min(kMaxVolume, 0.9 * 255 / (peak + 0.5));
    }
    if (volumes.isEmpty()) {
        emit notify(Level::Info, waiting ? "The sound is still being analysed. Try again in a moment." : "There is no sound to normalize in this clip.");
        return;
    }
    session.edit("Normalize volume", [&](Project& next) {
        for (auto it = volumes.cbegin(); it != volumes.cend(); ++it) next.clip(it.key())->volume = it.value();
        return true;
    });
}

QString Controller::insertAsset(Project& p, const MediaAsset& a, const Placement& where) const
{
    // The first video sets the format, unless the user already chose one.
    const bool hasVideo = std::any_of(p.tracks.cbegin(), p.tracks.cend(), [&](const Track& t) {
        return std::any_of(t.clips.cbegin(), t.clips.cend(), [&](const Clip& c) {
            const auto* used = p.asset(c.assetId);
            return used && used->kind == MediaKind::Video;
        });
    });
    const Project untouched;
    if (!hasVideo && p.width == untouched.width && p.height == untouched.height && p.fps == untouched.fps) ops::adoptFormat(p, a);
    Clip clip = ops::makeAssetClip(p, a);
    if (where.skip > 0 && where.skip < clip.duration) {
        clip.sourceIn = where.skip;
        clip.duration = std::max(roundToFrame(clip.duration - where.skip, p.fps), frameDuration(p.fps));
    }
    if (where.position) {
        clip.posX = where.position->x();
        clip.posY = where.position->y();
    }
    if (StickerLibrary::fromPath(a.path)) {
        clip.scale = ops::overlayScale(p, a, kStickerSize); // and over the video instead of after it
        if (where.automatic) {
            const int over = ops::overlayTrack(p, where.start, where.start + clip.duration);
            return over >= 0 ? ops::insertClip(p, clip, over, where.start) : ops::insertOnNewTrack(p, clip, where.start);
        }
    }
    if (where.automatic) return ops::addClipAt(p, clip, where.start);
    const int track = p.trackIndex(where.trackId);
    if (track >= 0)
        if (const QString id = ops::insertClip(p, clip, track, where.start); !id.isEmpty()) return id;
    return ops::insertOnNewTrack(p, clip, where.start);
}

void Controller::addAssetsToTimeline(const QStringList& assetIds)
{
    QSet<QString> added;
    session.edit("Add to timeline", [&](Project& p) {
        for (const auto& id : assetIds)
            if (const auto* a = session.project().asset(id); a && !a->missing) added.insert(insertAsset(p, *a, {.start = playhead(), .automatic = true}));
        return !added.isEmpty();
    });
    if (!added.isEmpty()) session.select(added);
}

void Controller::placeAsset(const QString& assetId, const Placement& where)
{
    const auto* a = session.project().asset(assetId);
    if (!a) return;
    if (a->missing) {
        emit notify(Level::Warning, QStringLiteral("%1 is offline. Right-click it in the media bin to locate the file.").arg(a->name.toHtmlEscaped()));
        return;
    }
    const MediaAsset asset = *a;
    QString id;
    session.edit("Add to timeline", [&](Project& p) { id = insertAsset(p, asset, where); return !id.isEmpty(); });
    if (!id.isEmpty()) session.select({id});
}

void Controller::removeAssets(const QStringList& assetIds)
{
    session.edit("Remove media", [&](Project& p) {
        bool any = false;
        for (const auto& id : assetIds) any |= ops::removeAsset(p, id);
        return any;
    });
    emit session.assetsChanged();
}

void Controller::relink(const QString& assetId, const QString& path)
{
    const QString clean = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
    m_relinks[clean] = assetId;
    media.invalidate(clean);
    media.import({path});
}

void Controller::refreshMissing()
{
    session.updateAssets([](QList<MediaAsset>& assets) {
        Project probe;
        probe.assets = assets;
        ProjectFile::refreshMissing(probe);
        assets = probe.assets;
    }, false);
}

const QList<TextPreset>& Controller::textPresets()
{
    static const QList<TextPreset> presets{
        {"Title", {.text = "Your title", .size = 130, .bold = true}, 0},
        {"Subtitle", {.text = "A line that supports it", .size = 64, .bold = false}, 0.12},
        {"Caption", {.text = "Caption text", .size = 56, .bold = true, .shadow = false, .background = true}, 0.38},
        {"Lower third", {.text = "Name\nRole", .size = 50, .bold = true, .align = 0, .shadow = false, .background = true, .backgroundColor = QColor(0xb8, 0x4a, 0x20, 230)}, 0.33},
    };
    return presets;
}

void Controller::addTextClip(int preset, const std::optional<Placement>& where)
{
    if (preset < 0 || preset >= textPresets().size()) return;
    const auto& t = textPresets()[preset];
    QString id;
    session.edit("Add text", [&](Project& p) {
        const Clip c = ops::makeTextClip(p, t.style, t.posY);
        if (!where) id = ops::addClipAt(p, c, playhead());
        else if (const int track = p.trackIndex(where->trackId); track >= 0) id = ops::insertClip(p, c, track, where->start);
        if (id.isEmpty()) id = ops::insertOnNewTrack(p, c, where ? where->start : playhead());
        return true;
    });
    session.select({id});
    emit editTextRequested();
}

void Controller::applyCaption(int style)
{
    const auto& p = session.project();
    const auto usable = [&](const Clip* c) { return c && isCaption(*c) && !p.tracks[p.trackIndexOfClip(c->id)].locked; };
    const auto here = [&](const Clip& c) { return playhead() >= c.start && playhead() < c.end(); };
    QSet<QString> targets;
    if (const auto* c = selectedClip()) {
        if (usable(c) && here(*c)) targets.insert(c->id); // elsewhere, the playhead was moved to where the next one should be
    } else {
        for (const auto& id : session.selection())
            if (usable(p.clip(id))) targets.insert(id);
    }
    if (targets.isEmpty()) {
        for (const auto& t : p.tracks)
            for (const auto& c : t.clips)
                if (targets.isEmpty() && !t.hidden && here(c) && usable(&c)) targets.insert(c.id);
    }
    if (targets.isEmpty()) addCaption(style);
    else setCaptionStyle(targets, style);
}

void Controller::setCaptionStyle(const QSet<QString>& clipIds, int style)
{
    if (style < 0 || style >= captionStyles().size()) return;
    m_captionStyle = style;
    const auto ids = clipIds; // may be the selection
    session.edit("Caption style", [&](Project& p) {
        bool changed = false;
        for (const auto& id : ids) {
            auto* c = p.clip(id);
            if (!c || c->type != ClipType::Text || p.tracks[p.trackIndexOfClip(id)].locked) continue;
            const TextStyle before = c->text;
            applyCaptionStyle(c->text, captionStyles()[style]);
            changed |= !(c->text == before);
        }
        return changed;
    });
    session.select(ids);
}

void Controller::addCaption(int style, const std::optional<Placement>& where)
{
    if (style < 0 || style >= captionStyles().size()) return;
    m_captionStyle = style;
    QString id;
    session.edit("Add caption", [&](Project& p) {
        Clip c = ops::makeTextClip(p, captionStyles()[style].look, ops::captionPosition(p));
        if (where && where->position) {
            c.posX = where->position->x();
            c.posY = where->position->y();
        }
        const TimeUs start = where ? where->start : playhead();
        if (!where || where->automatic) id = ops::addClipAt(p, c, start);
        else if (const int track = p.trackIndex(where->trackId); track >= 0) id = ops::insertClip(p, c, track, start);
        if (id.isEmpty()) id = ops::insertOnNewTrack(p, c, start);
        return true;
    });
    session.select({id});
    emit editTextRequested();
}

void Controller::addCaptions(const QList<CaptionLine>& lines, bool replace)
{
    QSet<QString> ids;
    session.edit("Add captions", [&](Project& p) {
        for (auto& t : p.tracks)
            if (replace && !t.locked) t.clips.removeIf(isCaption);
        return !(ids = ops::addCaptions(p, lines, captionStyles()[m_captionStyle])).isEmpty();
    });
    if (ids.isEmpty()) return;
    session.select(ids);
    engine.seek(lines.first().start); // to see one of them
    emit notify(Level::Info, ids.size() == 1 ? QStringLiteral("1 caption added. Click a style to change it.")
                                             : QStringLiteral("%1 captions added. They are all selected, so a click on a style changes them together.").arg(ids.size()));
}

void Controller::importCaptions(const QString& path)
{
    const QString name = QFileInfo(path).fileName().toHtmlEscaped();
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        emit notify(Level::Error, QStringLiteral("%1 could not be opened: %2").arg(name, f.errorString().toHtmlEscaped()));
        return;
    }
    constexpr qint64 kTooLarge = 8 << 20; // a whole film has about 100 KB
    const auto lines = f.size() > kTooLarge ? QList<CaptionLine>{} : readSubtitles(f.readAll());
    if (lines.isEmpty()) emit notify(Level::Error, QStringLiteral("%1 has no captions that can be read. SRT and VTT files work.").arg(name));
    else addCaptions(lines);
}

QString Controller::writeCaptions(const Project& p, const QString& path)
{
    QSaveFile f(path);
    const QByteArray data = writeSubtitles(captionsOf(p), path);
    if (f.open(QIODevice::WriteOnly) && f.write(data) == data.size() && f.commit()) return {};
    qCWarning(lcProject) << "Writing captions failed:" << path << f.errorString();
    return QStringLiteral("The captions could not be written to %1: %2").arg(QDir::toNativeSeparators(path), f.errorString());
}

void Controller::setKeyOn(bool on)
{
    const auto* clip = selectedClip();
    if (!clip) return;
    const QString id = clip->id;
    const bool changed = session.edit("Green screen", [&](Project& p) {
        if (p.tracks[p.trackIndexOfClip(id)].locked) return false;
        p.clip(id)->key.on = on;
        return true;
    }, "key" + id);
    if (changed && on && session.project().clip(id)->key.color == ChromaKey().color) engine.sampleColor(id, std::nullopt);
    if (!on) setPicking(false);
}

/// Music, which plays on while the rest is cut.
static bool isBackground(const Project& p, const Clip& c)
{
    const auto* a = p.asset(c.assetId);
    const auto* sound = a ? SoundLibrary::fromPath(a->path) : nullptr;
    return c.duck || (sound && sound->music);
}

QSet<QString> Controller::speechClips() const
{
    static_assert(kLevelsPerSecond == MediaProbe::kPeaksPerSecond);
    const auto& p = session.project();
    QSet<QString> all;
    for (const auto& t : p.tracks) {
        if (t.muted) continue;
        for (const auto& c : t.clips)
            if (clipHasAudio(p, c) && !p.asset(c.assetId)->missing && !c.muted && c.volume > 0 && !isBackground(p, c)) all.insert(c.id);
    }
    const auto selected = all & session.selection();
    return selected.isEmpty() ? all : selected;
}

void Controller::removeParts(const QList<TimeSpan>& parts)
{
    TimeUs before = 0; // the playhead stays at the same picture
    for (const auto& s : parts) before += std::clamp<TimeUs>(playhead() - s.start, 0, s.end - s.start);
    QSet<QString> background;
    for (const auto& t : session.project().tracks)
        for (const auto& c : t.clips)
            if (isBackground(session.project(), c)) background.insert(c.id);
    engine.pause();
    if (session.edit("Remove silent parts", [&](Project& p) { return ops::cutTime(p, parts, background); })) engine.seek(playhead() - before);
    else emit notify(Level::Info, "Unlock all tracks first. Parts are cut out of all of them, so that everything stays together.");
}

void Controller::mark(const QList<TimeSpan>& parts)
{
    m_marked = parts;
    emit markedChanged();
}

void Controller::toggleKeyframe()
{
    const auto* clip = selectedClip();
    if (!clip) return;
    const QString id = clip->id;
    const TimeUs t = playhead();
    if (t < clip->start || t >= clip->end()) {
        emit notify(Level::Info, "Move the playhead over the clip to add a keyframe to it.");
        return;
    }
    engine.pause();
    const int there = keyframeAt(*clip, t, session.project().fps);
    session.edit(there >= 0 ? "Remove keyframe" : "Add keyframe", [&](Project& p) {
        if (p.tracks[p.trackIndexOfClip(id)].locked) return false;
        return there >= 0 ? removeKeyframe(*p.clip(id), there) : addKeyframe(*p.clip(id), t, p.fps);
    });
}

void Controller::setPicking(bool on)
{
    if (std::exchange(m_picking, on) != on) emit pickingChanged(on);
}

void Controller::pickAt(QPointF canvasPosition)
{
    const auto* c = selectedClip();
    if (c) engine.sampleColor(c->id, canvasPosition);
    setPicking(false);
}

QStringList Controller::effectTargets() const
{
    const auto& p = session.project();
    const auto usable = [&](const Track& t, const Clip& c) { return t.kind == TrackKind::Video && !t.locked && clipHasVideo(p, c); };
    QStringList out;
    if (!session.selection().isEmpty()) {
        for (const auto& t : p.tracks)
            for (const auto& c : t.clips)
                if (session.selection().contains(c.id) && usable(t, c)) out.append(c.id);
        return out;
    }
    // Stickers and words lie on top, but it is the video that is meant.
    QString other;
    for (const auto& t : p.tracks) {
        if (t.hidden) continue;
        for (const auto& c : t.clips) {
            if (!usable(t, c) || playhead() < c.start || playhead() >= c.end()) continue;
            const auto* a = p.asset(c.assetId);
            if (c.type == ClipType::Media && a && !StickerLibrary::fromPath(a->path)) return {c.id};
            if (other.isEmpty()) other = c.id;
        }
    }
    return other.isEmpty() ? QStringList{} : QStringList{other};
}

void Controller::applyEffect(EffectType type)
{
    const auto targets = effectTargets();
    if (targets.isEmpty()) {
        emit notify(Level::Info, session.project().isEmpty() ? "Put a video or picture on the timeline first. Effects go over the clips, for as long as you want."
                                 : session.selection().isEmpty() ? "Move the playhead over a clip, or drag the effect to the timeline."
                                                                 : "Effects change the picture. Select a video, picture, sticker or text on a track that is not locked.");
        return;
    }
    QStringList added;
    session.edit(QStringLiteral("Effect"), [&](Project& p) {
        bool changed = false;
        for (const auto& id : targets) {
            const auto& c = *p.clip(id);
            const int track = p.trackIndexOfClip(id);
            const TimeUs start = playhead() >= c.start && playhead() < c.end() ? playhead() : c.start;
            if (const auto there = effectAt(p.tracks[track], start)) {
                added.append(there.effect->id);
                changed |= ops::setEffectType(p, added.last(), type);
            } else if (const QString effect = ops::addEffect(p, track, type, start); !effect.isEmpty()) {
                added.append(effect);
                changed = true;
            }
        }
        return changed;
    });
    if (added.size() == 1) session.selectBlock(added.first());
}

void Controller::placeEffect(EffectType type, int trackIndex, TimeUs start)
{
    const auto& tracks = session.project().tracks;
    if (trackIndex < 0 || trackIndex >= tracks.size()) return;
    if (const auto there = effectAt(tracks[trackIndex], start)) {
        setEffectType(there.effect->id, type);
        return;
    }
    QString id;
    session.edit("Effect", [&](Project& p) { return !(id = ops::addEffect(p, trackIndex, type, start)).isEmpty(); });
    if (id.isEmpty()) emit notify(Level::Info, "There is no room for an effect on this track.");
    else session.selectBlock(id);
}

void Controller::setEffectType(const QString& effectId, EffectType type)
{
    const QString id = effectId; // the edit replaces the project it may come from
    session.edit("Effect", [&](Project& p) { return ops::setEffectType(p, id, type); });
    session.selectBlock(id);
}

void Controller::applyFilter(const QString& filter)
{
    QStringList targets = effectTargets();
    targets.removeIf([&](const QString& id) { return session.project().clip(id)->type != ClipType::Media; });
    if (targets.isEmpty())
        emit notify(Level::Info, session.project().isEmpty() ? "Put a video or picture on the timeline first. A filter changes the colours of a clip."
                                 : session.selection().isEmpty() ? "Move the playhead over a clip, or drag the filter to one."
                                                                 : "Filters change the colours of videos and pictures. Select one on a track that is not locked.");
    else setFilter(targets, filter);
}

void Controller::setFilter(const QStringList& clipIds, const QString& filter)
{
    session.edit(filter.isEmpty() ? "Remove filter" : "Filter", [&](Project& p) {
        bool changed = false;
        for (const auto& id : clipIds) {
            auto* c = p.clip(id);
            if (!c || c->type != ClipType::Media || p.tracks[p.trackIndexOfClip(id)].locked || c->filter == filter) continue;
            if (c->filter.isEmpty() || filter.isEmpty()) c->filterAmount = 1;
            c->filter = filter;
            changed = true;
        }
        return changed;
    });
    // So that the change can be seen, and its strength set.
    if (session.selection().isEmpty() && clipIds.size() == 1 && !filter.isEmpty()) session.select({clipIds.first()});
}

void Controller::chooseFilterFile()
{
    const QString folder = QSettings().value("filters/folder", QStandardPaths::writableLocation(QStandardPaths::DownloadLocation)).toString();
    const QString file = QFileDialog::getOpenFileName(QApplication::activeWindow(), "Import LUT", folder, "LUT files (*.cube)");
    if (file.isEmpty()) return;
    QSettings().setValue("filters/folder", QFileInfo(file).absolutePath());
    applyFilterFile(file);
}

void Controller::applyFilterFile(const QString& path)
{
    QString error;
    if (!ColorTable::load(path, &error)) {
        emit notify(Level::Error, QStringLiteral("%1 cannot be used. %2").arg(QFileInfo(path).fileName(), error).toHtmlEscaped());
        return;
    }
    auto recent = recentFilterFiles();
    recent.removeAll(path);
    recent.prepend(path);
    QSettings().setValue("filters/files", QStringList(recent.mid(0, 8)));
    applyFilter(path);
}

QStringList Controller::recentFilterFiles()
{
    auto files = QSettings().value("filters/files").toStringList();
    files.removeIf([](const QString& f) { return !isFilterFile(f) || !QFileInfo::exists(f); });
    return files;
}

bool Controller::addTemplate(const VideoTemplate& t, const TemplateChoices& choices)
{
    const bool fresh = session.project().isEmpty();
    const TimeUs start = session.project().duration();
    if (!session.edit("Template", [&](Project& p) { return !ops::addTemplate(p, t, choices).isEmpty(); })) return false;
    session.select({});
    engine.seek(start);
    if (fresh) actions.zoomFit->trigger();
    emit notify(Level::Info, QStringLiteral("%1 is on the timeline. Press Space to watch it. Everything in it can be changed like any other clip.").arg(t.name.toHtmlEscaped()));
    return true;
}

void Controller::applyTransition(TransitionType type)
{
    const auto& project = session.project();
    if (!session.selectedTransition().isEmpty()) {
        setTransitionType(session.selectedTransition(), type);
        return;
    }
    QStringList targets;
    if (session.selection().isEmpty()) {
        const QString nearest = ops::nearestCut(project, playhead());
        if (nearest.isEmpty()) {
            // No cuts at all: play it inside the clip under the playhead.
            for (int ti = 0; ti < project.tracks.size(); ++ti)
                for (const auto& c : project.tracks[ti].clips)
                    if (project.tracks[ti].kind == TrackKind::Video && !project.tracks[ti].locked && playhead() >= c.start && playhead() < c.end()) {
                        placeTransition(type, ti, playhead());
                        return;
                    }
            emit notify(Level::Info, "Put a clip on the timeline first. Transitions go at the cut between two clips, or anywhere you drag them.");
            return;
        }
        targets = {nearest};
    } else {
        // Selected clips: the cut in front of each. For one clip with nothing before it, the cut behind it.
        for (int ti = 0; ti < project.tracks.size(); ++ti)
            for (int i = 0; i < project.tracks[ti].clips.size(); ++i)
                if (session.selection().contains(project.tracks[ti].clips[i].id) && ops::previousAdjacent(project.tracks[ti], i)) targets.append(project.tracks[ti].clips[i].id);
        if (targets.isEmpty() && session.selection().size() == 1) {
            const QString id = *session.selection().cbegin();
            const auto& track = project.tracks[project.trackIndexOfClip(id)];
            const auto index = std::find_if(track.clips.cbegin(), track.clips.cend(), [&](const Clip& c) { return c.id == id; }) - track.clips.cbegin();
            const auto* next = ops::nextAdjacent(track, int(index));
            targets = {next ? next->id : id};
        }
        if (targets.isEmpty()) targets = session.selection().values();
    }
    QStringList added;
    session.edit("Transition", [&](Project& p) {
        for (const auto& id : targets)
            if (const QString tr = ops::addTransitionAtCut(p, id, type); !tr.isEmpty()) added.append(tr);
        return !added.isEmpty();
    });
    if (added.isEmpty()) emit notify(Level::Info, "Transitions work on clips on unlocked video tracks, where there is room for them.");
    else if (added.size() == 1) session.selectBlock(added.first());
}

void Controller::placeTransition(TransitionType type, int trackIndex, TimeUs start)
{
    QString id;
    session.edit("Transition", [&](Project& p) { return !(id = ops::addTransition(p, trackIndex, type, start)).isEmpty(); });
    if (id.isEmpty()) emit notify(Level::Info, "There is no room for a transition on this track.");
    else session.selectBlock(id);
}

void Controller::setTransitionType(const QString& id, TransitionType type)
{
    session.edit("Transition", [&](Project& p) { return ops::setTransitionType(p, id, type); });
    session.selectBlock(id);
}

} // namespace fw
