#pragma once

#include "core/Effects.h"
#include "core/Filters.h"
#include "core/Types.h"

#include <QColor>
#include <QList>
#include <QString>
#include <QStringList>

namespace fw {

/// The project model is made of plain value types. It never owns media: assets are references to files on disk and
/// clips are edit decisions over them, so every operation is non-destructive and a copy of Project is a full snapshot.

enum class MediaKind { Video, Audio, Image };

struct MediaAsset {
    QString id;
    QString path;
    QString name;
    MediaKind kind = MediaKind::Video;
    TimeUs duration = 0; ///< 0 for still images
    int width = 0;       ///< display size, after rotation and pixel aspect ratio
    int height = 0;
    double fps = 0;
    bool hasAudio = false;
    QString videoCodec;
    QString audioCodec;
    int sampleRate = 0;
    int channels = 0;
    std::int64_t fileSize = 0;
    std::int64_t modified = 0;
    bool missing = false; ///< runtime state, not serialized
    QString proxy;        ///< likewise: a small copy to show in the preview; empty for none

    [[nodiscard]] bool hasVideo() const { return kind != MediaKind::Audio; }
    bool operator==(const MediaAsset&) const = default;
};

/// The numbers are shared with psTransition in render/Shaders.h.
enum class TransitionType {
    None, Dissolve, FadeBlack, WipeLeft, PushLeft, Zoom, Iris,
    FadeWhite, Flash, Blur, WipeRight, WipeUp, WipeDown, WipeDiagonal, Clock, Blinds, Split, PushRight, PushUp, PushDown,
    Cover, Reveal, Diamond, Checker, WhipPan, Spin, Pixelate, Glitch, Ripple
};
inline constexpr int kTransitionCount = 29;

/// A block on the track's transitions row. It is stored with a clip, so that it travels with it, at `offset` from that
/// clip's start. If the block touches a cut it belongs to the clip after the cut (offset <= 0) and blends the two clips;
/// elsewhere it belongs to the clip it lies in. See ops::transitionSides().
struct Transition {
    QString id;
    TransitionType type = TransitionType::None;
    TimeUs offset = 0;
    TimeUs duration = 0;
    bool operator==(const Transition&) const = default;
};

/// What a text does while it is shown. All but the first two follow the words, which share the time of the clip.
enum class TextMotion {
    None,
    Pop,       ///< comes in quickly
    Highlight, ///< the current word has the accent colour
    Box,       ///< the current word has a box in the accent colour
    Fill,      ///< the accent colour runs through the words
    Reveal,    ///< the words appear one after another and stay
    OneWord,   ///< only the current word can be seen
    Type       ///< letter by letter
};

struct TextStyle {
    QString text;
    QString family = QStringLiteral("Segoe UI");
    double size = 80; ///< pixels on a canvas whose short side is 1080
    QColor color = Qt::white;
    bool bold = true;
    bool italic = false;
    int align = 1; ///< 0 left, 1 centre, 2 right
    bool shadow = true;
    bool background = false;
    QColor backgroundColor = QColor(0, 0, 0, 170);
    double outline = 0; ///< thickness as a share of the size, 0..kMaxOutline
    QColor outlineColor = Qt::black;
    double glow = 0; ///< 0..1
    QColor glowColor = QColor(0xff, 0x2d, 0xa0);
    int weight = 0; ///< 100..900 for fonts with more than two; 0: as `bold` says
    bool capitals = false;
    TextMotion motion = TextMotion::None;
    QColor accentColor = QColor(0xff, 0xd9, 0x2e);
    QString caption; ///< CaptionStyle that it began with; empty if this is not a caption
    bool operator==(const TextStyle&) const = default;
};

inline constexpr double kMaxOutline = 0.2;

/// Makes one colour of a picture transparent, such as a green screen.
struct ChromaKey {
    bool on = false;
    QColor color = QColor(0, 177, 64);
    double range = 0.4;    ///< how different from the colour may be and still go, 0..1
    double softness = 0.8; ///< of the edges, 0..1
    double spill = 1;         ///< how much of the light that the screen throws on the rest is taken out, 0..1
    bool operator==(const ChromaKey&) const = default;
};

/// How a clip looks at one moment; see Keyframes.h.
struct Keyframe {
    TimeUs offset = 0; ///< from the start of the clip; may lie outside it after trimming
    double posX = 0, posY = 0, scale = 1, rotation = 0, opacity = 1; ///< as in Clip
    bool smooth = true; ///< the way to the next one starts and stops gently
    bool operator==(const Keyframe&) const = default;
};

enum class ClipType { Media, Text };

inline constexpr double kMaxCrop = 0.95; ///< of two opposite sides together
inline constexpr double kMinSpeed = 0.1;
inline constexpr double kMaxSpeed = 10;
inline constexpr double kMaxVolume = 4; ///< +12 dB

struct Clip {
    QString id;
    ClipType type = ClipType::Media;
    QString assetId;
    TimeUs start = 0;
    TimeUs duration = 0;
    TimeUs sourceIn = 0;
    double speed = 1; ///< of videos and sound, kMinSpeed..kMaxSpeed; `duration` is what it lasts at this speed

    // Visual. Position is the offset of the clip centre from the canvas centre, as a fraction of the canvas size.
    double posX = 0;
    double posY = 0;
    double scale = 1; ///< 1 = fitted inside the canvas
    double rotation = 0;
    double opacity = 1;
    QList<Keyframe> keyframes; ///< sorted; if there are any, they take the place of the five values above
    // What is cut off each side of the picture, as a share of its width or height. The rest stays where it is.
    double cropLeft = 0;
    double cropTop = 0;
    double cropRight = 0;
    double cropBottom = 0;
    ChromaKey key;
    double brightness = 0; ///< -1..1
    double contrast = 0;   ///< -1..1
    double saturation = 0; ///< -1..1
    QString filter;        ///< a built-in one or a LUT file, see Filters.h; empty for none
    double filterAmount = 1; ///< 0..1

    // Audio
    double volume = 1; ///< linear gain, 0..kMaxVolume
    bool muted = false;
    TimeUs fadeIn = 0;
    TimeUs fadeOut = 0;
    double balance = 0; ///< -1 left only .. 1 right only
    double bass = 0;    ///< dB, -12..12, like the next two
    double voice = 0;
    double treble = 0;
    double denoise = 0; ///< how much steady background noise is taken out, 0..1
    bool duck = false; ///< gets quieter while clips without this flag can be heard

    QList<Transition> transitions; ///< sorted; never overlapping others on the track
    QList<Effect> effects;         ///< likewise, among themselves
    TextStyle text;

    [[nodiscard]] TimeUs end() const { return start + duration; }
    /// The time in the file that is shown at a time on the timeline; not limited to the clip or the file.
    [[nodiscard]] TimeUs sourceTime(TimeUs t) const { return sourceIn + scaled(t - start, speed); }
    /// How long a stretch of the file lasts on the timeline.
    [[nodiscard]] TimeUs played(TimeUs source) const { return scaled(source, 1 / speed); }
    [[nodiscard]] static TimeUs scaled(TimeUs t, double by) { return by == 1 ? t : TimeUs(std::llround(double(t) * by)); }
    bool operator==(const Clip&) const = default;
};

enum class TrackKind { Video, Audio };

struct Track {
    QString id;
    TrackKind kind = TrackKind::Video;
    bool muted = false;
    bool hidden = false;
    bool locked = false;
    QList<Clip> clips; ///< sorted by start, never overlapping

    bool operator==(const Track&) const = default;
};

/// A transition or an effect, with its place on the timeline.
struct Block {
    const Clip* clip = nullptr; ///< it is stored with this one
    const Transition* transition = nullptr;
    const Effect* effect = nullptr;
    TimeUs start = 0;
    TimeUs duration = 0;
    [[nodiscard]] TimeUs end() const { return start + duration; }
    [[nodiscard]] explicit operator bool() const { return clip != nullptr; }
};
/// The effect at a time on a track, or none.
[[nodiscard]] Block effectAt(const Track& track, TimeUs t);

struct Project {
    QString id;
    QString name = QStringLiteral("Untitled project");
    int width = 1920;
    int height = 1080;
    Rational fps{30, 1};
    QList<MediaAsset> assets;
    /// Display order, top to bottom: video tracks first (the first one is composited on top), then audio tracks.
    QList<Track> tracks;

    /// A new project: fresh id, one video and one audio track.
    [[nodiscard]] static Project create();

    [[nodiscard]] const MediaAsset* asset(const QString& id) const;
    [[nodiscard]] MediaAsset* asset(const QString& id);
    [[nodiscard]] const Clip* clip(const QString& id) const;
    [[nodiscard]] Clip* clip(const QString& id);
    /// Null if there is no such transition. `carrier` receives the clip it is stored with.
    [[nodiscard]] const Transition* transition(const QString& id, const Clip** carrier = nullptr) const;
    /// The transition or effect with this id.
    [[nodiscard]] Block block(const QString& id) const;
    [[nodiscard]] int trackIndexOfClip(const QString& clipId) const;
    [[nodiscard]] int trackIndex(const QString& trackId) const;
    [[nodiscard]] TimeUs duration() const;
    [[nodiscard]] int trackCount(TrackKind kind) const;
    [[nodiscard]] bool isEmpty() const;
    /// "V1", "V2" counting upwards from the lowest video track; "A1", "A2" counting downwards.
    [[nodiscard]] QString trackLabel(int index) const;
    [[nodiscard]] QString clipLabel(const Clip& clip) const;

    bool operator==(const Project&) const = default;
};

[[nodiscard]] QString newId();
[[nodiscard]] QString transitionName(TransitionType type);
struct TransitionGroup {
    QString name;
    QList<TransitionType> types;
};
/// Every transition except None, in the order to show them.
[[nodiscard]] const QList<TransitionGroup>& transitionGroups();
[[nodiscard]] bool clipHasVideo(const Project& p, const Clip& c);
[[nodiscard]] bool clipHasAudio(const Project& p, const Clip& c);

} // namespace fw
