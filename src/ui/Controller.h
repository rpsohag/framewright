#pragma once

#include "core/Autosave.h"
#include "core/Captions.h"
#include "core/EditorSession.h"
#include "core/LibraryStore.h"
#include "media/MediaService.h"
#include "media/ProxyService.h"
#include "preview/PlaybackEngine.h"
#include "preview/SoundPlayer.h"
#include "sounds/SoundLibrary.h"
#include "stickers/StickerLibrary.h"
#include "timeline/EditOps.h"
#include "timeline/Templates.h"

#include <QAction>
#include <QHash>
#include <QObject>
#include <QPointF>
#include <memory>
#include <optional>

namespace fw {

struct TextPreset {
    QString name;
    TextStyle style;
    double posY;
};

namespace mime {
inline const QString kAsset = QStringLiteral("application/x-framewright-asset");           // ids, newline separated
inline const QString kText = QStringLiteral("application/x-framewright-text");             // preset index
inline const QString kCaption = QStringLiteral("application/x-framewright-caption");       // index in captionStyles()
inline const QString kTransition = QStringLiteral("application/x-framewright-transition"); // TransitionType as int
inline const QString kSound = QStringLiteral("application/x-framewright-sound");           // SoundLibrary id
inline const QString kEffect = QStringLiteral("application/x-framewright-effect");         // EffectType as int
inline const QString kFilter = QStringLiteral("application/x-framewright-filter");         // index in filterInfos()
inline const QString kSticker = QStringLiteral("application/x-framewright-sticker");       // StickerLibrary id
} // namespace mime

/// Ties the document, media, playback and commands together for the widgets. Widgets talk to this, not to each other.
class Controller : public QObject {
    Q_OBJECT
public:
    enum class Level { Info, Warning, Error };
    /// Where dropped files should land once they are imported.
    struct Placement {
        QString trackId; ///< empty: a new track
        TimeUs start = 0;
        bool automatic = false; ///< use the normal "add at playhead" rules instead
        std::optional<QPointF> position = std::nullopt; ///< of the picture; as Clip::posX and posY
        TimeUs skip = 0; ///< left out at the start of the file
    };

    explicit Controller(QObject* parent = nullptr);
    ~Controller() override;

    // Order matters: later members use earlier ones and are destroyed first.
    std::shared_ptr<LibraryStore> library;
    EditorSession session;
    MediaService media;
    ProxyService proxies;
    PlaybackEngine engine;
    SoundLibrary sounds;
    SoundPlayer soundPlayer; ///< for listening to library sounds
    Autosave autosave;

    struct {
        QAction *undo, *redo, *cut, *copy, *paste, *duplicate, *selectAll, *deselect;
        QAction *split, *trimLeft, *trimRight, *remove, *rippleDelete, *detachAudio, *normalize, *snap;
        QAction* exportCaptions;
        QAction* autoCaptions;  ///< likewise
        QAction* recordVoice;   ///< likewise
        QAction* removeSilence; ///< connected by the main window
        QAction *keyframe, *previousKeyframe, *nextKeyframe;
        QAction *addText, *addVideoTrack, *addAudioTrack;
        QAction *playPause, *previousFrame, *nextFrame, *back, *forward, *toStart, *toEnd;
        QAction *zoomIn, *zoomOut, *zoomFit; ///< connected by the timeline
        QAction* smoothPreview;
        QAction *playFullScreen, *playerWindow; ///< connected by the main window
    } actions{};

    void importFiles(const QStringList& paths, const std::optional<Placement>& placement = std::nullopt);
    /// Expands folders and drops files that are clearly not media.
    [[nodiscard]] static QStringList mediaFiles(const QStringList& paths);

    void addAssetsToTimeline(const QStringList& assetIds);
    void placeAsset(const QString& assetId, const Placement& where);
    void removeAssets(const QStringList& assetIds);
    void relink(const QString& assetId, const QString& path);
    void refreshMissing();

    /// Puts a sound from the built-in library on the timeline as soon as its file is ready; at the playhead by default.
    void addSound(const QString& soundId, const std::optional<Placement>& where = std::nullopt);

    /// Puts a new recording on an audio track with room for it.
    void addRecording(const QString& path, TimeUs start, TimeUs skip);

    /// Puts a sticker from the built-in library over the video; at the playhead, in the middle, by default.
    void addSticker(const QString& stickerId, const std::optional<Placement>& where = std::nullopt);

    /// The clips that a click on an effect is about: the selected pictures, else the one that can be seen at the playhead.
    [[nodiscard]] QStringList effectTargets() const;
    /// Adds an effect to those clips at the playhead, or changes the one that is there. Explains itself if that is not possible.
    void applyEffect(EffectType type);
    /// Adds one at a given time on a track, or changes the one that is there.
    void placeEffect(EffectType type, int trackIndex, TimeUs start);
    void setEffectType(const QString& id, EffectType type);

    /// Changes the colours of the selected clips, or of the one at the playhead. An empty filter removes it.
    void applyFilter(const QString& filter);
    void setFilter(const QStringList& clipIds, const QString& filter);
    /// Asks for a LUT file and applies it.
    void chooseFilterFile();
    /// Applies it if it can be used, and remembers it.
    void applyFilterFile(const QString& path);
    [[nodiscard]] static QStringList recentFilterFiles();

    [[nodiscard]] static const QList<TextPreset>& textPresets();
    void addTextClip(int preset, const std::optional<Placement>& where = std::nullopt);

    /// Gives a style to the selected captions, or to the one at the playhead; if there is none, adds a caption there.
    void applyCaption(int style);
    /// Adds one that waits for its words. By default at the playhead.
    void addCaption(int style, const std::optional<Placement>& where = std::nullopt);
    void setCaptionStyle(const QSet<QString>& ids, int style);
    /// Adds many, in the style used last, and selects them all.
    void addCaptions(const QList<CaptionLine>& lines, bool replace = false); ///< `replace` removes the ones that are there
    void importCaptions(const QString& path);
    /// Writes them all to a subtitle file (SRT or VTT, by its name). Returns what went wrong, if anything.
    static QString writeCaptions(const Project& p, const QString& path);

    /// Builds a template after what is on the timeline, in one step. False if there is nothing to show.
    bool addTemplate(const VideoTemplate& t, const TemplateChoices& choices);

    /// Changes the selected transition, or adds one at a cut picked from the selection and the playhead.
    void applyTransition(TransitionType type);
    /// Adds one at a given time on a track.
    void placeTransition(TransitionType type, int trackIndex, TimeUs start);
    void setTransitionType(const QString& id, TransitionType type);

    /// Plays the selected videos and sounds at this speed.
    void setSpeed(double speed);
    [[nodiscard]] bool hasSpeed(const Clip& c) const; ///< pictures and texts do not

    /// Turns the green screen of the selected clip on or off. The first time it looks for the colour of the screen itself.
    void setKeyOn(bool on);
    /// The clips to listen to for pauses: the selected ones with sound, else all that can be heard, without music.
    [[nodiscard]] QSet<QString> speechClips() const;
    /// Cuts these stretches out of all tracks.
    void removeParts(const QList<TimeSpan>& parts);
    /// Shows stretches of time on the timeline.
    void mark(const QList<TimeSpan>& parts);
    [[nodiscard]] const QList<TimeSpan>& marked() const { return m_marked; }
    /// Adds a keyframe to the selected clip at the playhead, or removes the one that is there.
    void toggleKeyframe();
    /// While picking, a click in the preview chooses the colour that the selected clip loses.
    void setPicking(bool on);
    [[nodiscard]] bool isPicking() const { return m_picking; }
    void pickAt(QPointF canvasPosition); ///< 0..1 each way

    /// The one selected clip, or null.
    [[nodiscard]] const Clip* selectedClip() const;
    [[nodiscard]] TimeUs playhead() const { return engine.position(); }
    [[nodiscard]] bool snapping() const { return actions.snap->isChecked(); }

signals:
    void notify(fw::Controller::Level level, const QString& message);
    void editTextRequested();
    void pickingChanged(bool on);
    void markedChanged();

private:
    void createActions();
    void updateActions();
    /// Asks for the small copies that are missing, or lets go of them if they are turned off.
    void updateProxies();
    void onImported(const MediaAsset& asset);
    /// Sets each selected clip's volume so that its loudest moment is just below the maximum.
    void normalizeSelection();
    /// Library sounds and stickers a project refers to but this computer does not have yet are made again.
    void restoreLibraryFiles();
    QString insertAsset(Project& p, const MediaAsset& a, const Placement& where) const;

    std::vector<ops::CopiedClip> m_clipboard;
    QHash<QString, QList<Placement>> m_placements;      ///< by cleaned path
    QHash<QString, QList<Placement>> m_soundPlacements; ///< by sound id
    QHash<QString, QString> m_relinks;      ///< cleaned path -> asset id waiting for it
    QStringList m_importErrors;
    int m_captionStyle = 0; ///< used last
    bool m_picking = false;
    QList<TimeSpan> m_marked;
};

} // namespace fw
