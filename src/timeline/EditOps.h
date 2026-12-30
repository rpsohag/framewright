#pragma once

#include "core/Captions.h"
#include "core/Model.h"
#include "timeline/Silence.h"

#include <QSet>
#include <optional>
#include <vector>

/// Timeline editing as plain functions over a Project. Each returns false (or an empty id) and leaves the project
/// usable if the edit is not possible. They keep the invariants: clips sorted, never overlapping, frame aligned.
namespace fw::ops {

enum class Edge { Start, End };

inline constexpr TimeUs kDefaultStillDuration = 5 * kSecond;
inline constexpr TimeUs kDefaultTransition = kSecond / 2;
inline constexpr TimeUs kDefaultEffect = 3 * kSecond;

/// Start closest to `want` at which `duration` fits on the track without touching other clips.
[[nodiscard]] TimeUs nearestFreeStart(const Track& track, TimeUs want, TimeUs duration, const QSet<QString>& ignore = {});
[[nodiscard]] bool isFree(const Track& track, TimeUs start, TimeUs end, const QSet<QString>& ignore = {});
/// The clip ending exactly where clips[index] starts, or null.
[[nodiscard]] const Clip* previousAdjacent(const Track& track, int index);
/// How long the clip could be if its end were dragged as far right as its source allows (ignoring neighbours).
[[nodiscard]] TimeUs maxDuration(const Project& p, const Clip& c);

[[nodiscard]] TrackKind trackKindFor(const MediaAsset& a);
[[nodiscard]] Clip makeAssetClip(const Project& p, const MediaAsset& a);
[[nodiscard]] Clip makeTextClip(const Project& p, const TextStyle& style, double posY = 0);
/// Clip::scale for a sticker: all about equally large, whatever their shape. `size` is a share of the shorter side of the canvas.
[[nodiscard]] double overlayScale(const Project& p, const MediaAsset& a, double size);

/// Puts captions on one track, over everything else if there is no track with room for all of them. Returns their ids.
QSet<QString> addCaptions(Project& p, const QList<CaptionLine>& lines, const CaptionStyle& style);
/// Low in the picture, and higher in an upright one, where apps cover the lower part.
[[nodiscard]] double captionPosition(const Project& p);
/// Gives all other captions the look and the place of this one.
bool matchCaptions(Project& p, const QString& id);

/// Drops the clip on a specific track, in the free space nearest to `start`.
QString insertClip(Project& p, Clip clip, int trackIndex, TimeUs start);
/// Picks a sensible track: video goes to the main (lowest) video track at the playhead, or after its last clip when the
/// playhead is occupied; audio and text go to the first track with room at the playhead, or a new one.
QString addClipAt(Project& p, Clip clip, TimeUs playhead);
/// The lowest video track above the main one where a clip put there would not be covered or in the way; -1 if there is none.
[[nodiscard]] int overlayTrack(const Project& p, TimeUs start, TimeUs end);
/// Adds a track of the clip's kind (on top for video, at the bottom for audio) and puts the clip there.
QString insertOnNewTrack(Project& p, Clip clip, TimeUs start);

/// Moves clips by a time and track offset. A single clip slides to the nearest free space; a group moves only if every
/// clip fits.
bool moveClips(Project& p, const QSet<QString>& ids, TimeUs delta, int trackDelta);
bool moveClipToNewTrack(Project& p, const QString& id, TimeUs start);
bool trimClip(Project& p, const QString& id, Edge edge, TimeUs to);
/// Splits the given clips at `t`, or every unlocked clip under `t` if `ids` is empty. If the words of a text have their turn
/// one after another, each half keeps its own.
bool splitClips(Project& p, const QSet<QString>& ids, TimeUs t);
/// Plays a video or sound faster or slower. The same part of the file is shown, so the clip gets shorter or longer, and what
/// comes after it on the track moves along.
bool setSpeed(Project& p, const QString& id, double speed);
bool deleteClips(Project& p, const QSet<QString>& ids, bool ripple);
/// Takes stretches of time out of all tracks, so that everything stays in step. Texts, pictures and sound in the background
/// (`Clip::duck`, or one of `background`) are not cut into pieces but get shorter. Not possible if that concerns a locked track.
bool cutTime(Project& p, const QList<TimeSpan>& spans, const QSet<QString>& background = {});
/// Returns the ids of the copies.
QSet<QString> duplicateClips(Project& p, const QSet<QString>& ids);

struct CopiedClip {
    Clip clip;
    TrackKind kind = TrackKind::Video;
    int trackFromMain = 0; ///< 0 = V1/A1, 1 = V2/A2, ...
};
[[nodiscard]] std::vector<CopiedClip> copyClips(const Project& p, const QSet<QString>& ids);
QSet<QString> pasteClips(Project& p, const std::vector<CopiedClip>& clips, TimeUs at);

/// Length of the fade at one end of a clip's sound. The two fades never overlap.
bool setFade(Project& p, const QString& id, Edge edge, TimeUs length);
/// Moves the clip's sound to its own clip on an audio track and mutes the original.
bool detachAudio(Project& p, const QString& id);
/// What a transition blends. Null means nothing (empty track); both the same means it plays inside one clip.
struct TransitionSides {
    const Clip* from = nullptr;
    const Clip* to = nullptr;
};
[[nodiscard]] TransitionSides transitionSides(const Track& track, int clipIndex, const Transition& tr);
/// The transition on the cut at the start of a clip, or null.
[[nodiscard]] const Transition* cutTransition(const Clip& c);

/// Transitions can lie anywhere over the clips of a video track, but not over each other. These put them in the free
/// place closest to what was asked for.
QString addTransition(Project& p, int trackIndex, TransitionType type, TimeUs start, TimeUs duration = kDefaultTransition);
/// Starts it on the cut before a clip, or changes the kind of the one already there.
QString addTransitionAtCut(Project& p, const QString& clipId, TransitionType type);
bool setTransitionType(Project& p, const QString& id, TransitionType type);
/// Effects lie over the clips of a video track in the same way, in a row of their own. A new one is made shorter if there is
/// not enough room for it near `start`.
QString addEffect(Project& p, int trackIndex, EffectType type, TimeUs start, TimeUs duration = kDefaultEffect);
bool setEffectType(Project& p, const QString& id, EffectType type);
bool setEffectAmount(Project& p, const QString& id, double amount);
/// For transitions and effects.
bool moveBlock(Project& p, const QString& id, TimeUs start);
bool trimBlock(Project& p, const QString& id, Edge edge, TimeUs to);
bool removeBlock(Project& p, const QString& id);
/// The clip after the cut closest to `t`: one that another clip touches, on an unlocked video track. Empty if there is none.
[[nodiscard]] QString nearestCut(const Project& p, TimeUs t);
/// The clip right after this one on its track with no gap, or null.
[[nodiscard]] const Clip* nextAdjacent(const Track& track, int index);

/// Changes the project frame rate and re-aligns all clips to the new frames.
void setFrameRate(Project& p, Rational fps);
/// Matches canvas and frame rate to a video, used when the first clip lands in an untouched project.
void adoptFormat(Project& p, const MediaAsset& a);

QString addTrack(Project& p, TrackKind kind);
bool removeTrack(Project& p, const QString& trackId);
bool removeAsset(Project& p, const QString& assetId);

[[nodiscard]] std::vector<TimeUs> snapPoints(const Project& p, const QSet<QString>& ignore, TimeUs playhead);
[[nodiscard]] std::optional<TimeUs> snap(TimeUs t, const std::vector<TimeUs>& points, TimeUs threshold);

} // namespace fw::ops
