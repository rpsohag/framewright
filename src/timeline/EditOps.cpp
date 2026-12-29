#include "timeline/EditOps.h"

#include <algorithm>
#include <limits>

namespace fw::ops {
namespace {

/// At NTSC rates a frame is not a whole number of microseconds, so sums of frame-aligned times can be off by one or two.
/// Comparisons allow for that, and tidy() then puts every edge back on its exact frame time.
constexpr TimeUs kSlack = 2;

int indexOf(const Track& t, const QString& id)
{
    for (int i = 0; i < t.clips.size(); ++i)
        if (t.clips[i].id == id) return i;
    return -1;
}

/// Whole frame closest to a time.
std::int64_t frameNear(TimeUs t, Rational fps) { return frameAt(roundToFrame(t, fps) + kSlack, fps); }

/// A stretch of a track in frames, end exclusive.
struct Span {
    std::int64_t start = 0, end = 0;
};
/// Everything covered by clips that touch each other, around clip `i`.
Span runAround(const Track& t, int i, Rational fps)
{
    int first = i, last = i;
    while (ops::previousAdjacent(t, first)) --first;
    while (last + 1 < t.clips.size() && ops::previousAdjacent(t, last + 1)) ++last;
    return {frameNear(t.clips[first].start, fps), frameNear(t.clips[last].end(), fps)};
}

/// Keeps transitions over clips, in order and apart from each other, and stores each with the clip it now belongs to.
void tidyTransitions(Track& track, Rational fps)
{
    struct Item {
        Transition transition;
        Span span;
    };
    std::vector<Item> items;
    for (int i = 0; i < track.clips.size(); ++i) {
        auto& c = track.clips[i];
        if (c.transitions.isEmpty()) continue;
        const Span run = runAround(track, i, fps);
        for (const auto& tr : c.transitions) {
            const auto length = std::clamp<std::int64_t>(frameNear(tr.duration, fps), 1, std::max<std::int64_t>(1, run.end - run.start));
            const auto start = std::clamp(frameNear(std::max<TimeUs>(0, c.start + tr.offset), fps), run.start, std::max(run.start, run.end - length));
            items.push_back({tr, {start, start + length}});
        }
        c.transitions.clear();
    }
    std::stable_sort(items.begin(), items.end(), [](const Item& a, const Item& b) { return a.span.start < b.span.start; });
    std::int64_t last = 0;
    for (auto& [tr, span] : items) {
        span.start = std::max(span.start, last);
        if (span.end <= span.start) continue; // squeezed out by the one before it
        last = span.end;
        const TimeUs start = frameToTime(span.start, fps), end = frameToTime(span.end, fps);
        Clip* carrier = nullptr;
        TimeUs best = std::numeric_limits<TimeUs>::max();
        for (auto& c : track.clips) // the clip after the cut closest to the middle of the block
            if (c.start >= start - kSlack && c.start <= end + kSlack && std::abs(c.start * 2 - start - end) < best) {
                best = std::abs(c.start * 2 - start - end);
                carrier = &c;
            }
        // A clip that starts where the block ends is only a cut if something touches it there.
        if (carrier && std::abs(carrier->start - end) <= kSlack && !ops::previousAdjacent(track, int(carrier - track.clips.data()))) carrier = nullptr;
        for (auto& c : track.clips)
            if (!carrier && start >= c.start - kSlack && start < c.end() - kSlack) carrier = &c;
        if (!carrier) continue;
        tr.offset = start - carrier->start;
        tr.duration = end - start;
        carrier->transitions.append(tr);
    }
}

/// Parts of the track where a transition can lie: over clips and not over other transitions.
std::vector<Span> freeSpans(const Track& track, const QString& ignore, Rational fps)
{
    std::vector<Span> taken, out;
    for (const auto& c : track.clips)
        for (const auto& tr : c.transitions)
            if (tr.id != ignore) taken.push_back({frameNear(c.start + tr.offset, fps), frameNear(c.start + tr.offset + tr.duration, fps)});
    std::sort(taken.begin(), taken.end(), [](const Span& a, const Span& b) { return a.start < b.start; });
    for (int i = 0; i < track.clips.size(); ++i) {
        if (ops::previousAdjacent(track, i)) continue; // same run as the clip before
        Span run = runAround(track, i, fps);
        for (const auto& t : taken) {
            if (t.end <= run.start || t.start >= run.end) continue;
            if (t.start > run.start) out.push_back({run.start, t.start});
            run.start = t.end;
        }
        if (run.end > run.start) out.push_back(run);
    }
    return out;
}

/// Puts a transition where it fits closest to `want`, shortening it only if there is no room for all of it.
bool place(Track& track, Transition tr, TimeUs want, Rational fps)
{
    const auto spans = freeSpans(track, tr.id, fps);
    if (spans.empty()) return false;
    const auto wanted = frameNear(std::max<TimeUs>(0, want), fps);
    auto length = std::max<std::int64_t>(1, frameNear(tr.duration, fps));
    std::int64_t longest = 0;
    for (const auto& s : spans) longest = std::max(longest, s.end - s.start);
    length = std::min(length, longest);
    std::int64_t best = -1;
    for (const auto& s : spans) {
        if (s.end - s.start < length) continue;
        const auto at = std::clamp(wanted, s.start, s.end - length);
        if (best < 0 || std::abs(at - wanted) < std::abs(best - wanted)) best = at;
    }
    for (auto& c : track.clips) c.transitions.removeIf([&](const Transition& t) { return t.id == tr.id; });
    const TimeUs start = frameToTime(best, fps);
    for (auto& c : track.clips)
        if (start >= c.start - kSlack && start < c.end() - kSlack) {
            tr.offset = start - c.start;
            tr.duration = frameToTime(best + length, fps) - start;
            c.transitions.append(tr);
            break;
        }
    tidyTransitions(track, fps);
    return true;
}

/// Sorts the clips and aligns their edges to frames, so that touching clips share exactly the same time.
void tidy(Track& t, Rational fps)
{
    for (auto& c : t.clips) {
        const TimeUs start = roundToFrame(c.start, fps);
        c.duration = std::max(roundToFrame(c.end(), fps) - start, TimeUs(1));
        c.start = start;
    }
    std::sort(t.clips.begin(), t.clips.end(), [](const Clip& a, const Clip& b) { return a.start < b.start; });
    tidyTransitions(t, fps);
}

void tidy(Project& p)
{
    for (auto& t : p.tracks) tidy(t, p.fps);
}

TrackKind trackKindFor(const Project& p, const Clip& c)
{
    if (c.type == ClipType::Text) return TrackKind::Video;
    const auto* a = p.asset(c.assetId);
    return a ? ops::trackKindFor(*a) : TrackKind::Video;
}

int mainVideoTrack(const Project& p) { return p.trackCount(TrackKind::Video) - 1; }

/// Fits a duration to whole frames without exceeding it (sources must not run past their end), but at least one frame.
TimeUs floorToFrames(TimeUs d, Rational fps) { return frameToTime(std::max<std::int64_t>(1, frameAt(d, fps)), fps); }

void clampDependents(Clip& c)
{
    c.fadeIn = std::min(c.fadeIn, c.duration);
    c.fadeOut = std::min(c.fadeOut, c.duration);
}

} // namespace

bool isFree(const Track& track, TimeUs start, TimeUs end, const QSet<QString>& ignore)
{
    return std::none_of(track.clips.cbegin(), track.clips.cend(),
                        [&](const Clip& c) { return !ignore.contains(c.id) && c.start < end - kSlack && c.end() > start + kSlack; });
}

TimeUs nearestFreeStart(const Track& track, TimeUs want, TimeUs duration, const QSet<QString>& ignore)
{
    want = std::max<TimeUs>(0, want);
    TimeUs best = -1;
    const auto consider = [&](TimeUs gapStart, TimeUs gapEnd) { // gapEnd < 0: open ended
        if (gapEnd >= 0 && gapEnd - gapStart < duration - kSlack) return;
        const TimeUs s = gapEnd < 0 ? std::max(want, gapStart) : std::clamp(want, gapStart, std::max(gapStart, gapEnd - duration));
        if (best < 0 || std::abs(s - want) < std::abs(best - want)) best = s;
    };
    TimeUs cursor = 0;
    for (const auto& c : track.clips) {
        if (ignore.contains(c.id)) continue;
        if (c.start > cursor) consider(cursor, c.start);
        cursor = std::max(cursor, c.end());
    }
    consider(cursor, -1);
    return best;
}

const Clip* previousAdjacent(const Track& track, int index)
{
    if (index <= 0 || index >= track.clips.size()) return nullptr;
    const auto& prev = track.clips[index - 1];
    return prev.end() == track.clips[index].start ? &prev : nullptr;
}

TimeUs maxDuration(const Project& p, const Clip& c)
{
    constexpr TimeUs unlimited = 24 * 3600 * kSecond;
    if (c.type == ClipType::Text) return unlimited;
    const auto* a = p.asset(c.assetId);
    if (!a || a->kind == MediaKind::Image || a->duration <= 0) return unlimited;
    return floorToFrames(std::max<TimeUs>(0, a->duration - c.sourceIn), p.fps);
}

TrackKind trackKindFor(const MediaAsset& a) { return a.kind == MediaKind::Audio ? TrackKind::Audio : TrackKind::Video; }

Clip makeAssetClip(const Project& p, const MediaAsset& a)
{
    Clip c;
    c.id = newId();
    c.assetId = a.id;
    c.duration = floorToFrames(a.kind == MediaKind::Image || a.duration <= 0 ? kDefaultStillDuration : a.duration, p.fps);
    return c;
}

Clip makeTextClip(const Project& p, const TextStyle& style, double posY)
{
    Clip c;
    c.id = newId();
    c.type = ClipType::Text;
    c.text = style;
    c.posY = posY;
    c.duration = roundToFrame(3 * kSecond, p.fps);
    return c;
}

QString insertClip(Project& p, Clip clip, int trackIndex, TimeUs start)
{
    if (trackIndex < 0 || trackIndex >= p.tracks.size()) return {};
    auto& track = p.tracks[trackIndex];
    if (track.locked || track.kind != trackKindFor(p, clip)) return {};
    clip.start = nearestFreeStart(track, roundToFrame(start, p.fps), clip.duration);
    track.clips.append(clip);
    tidy(track, p.fps);
    return clip.id;
}

QString insertOnNewTrack(Project& p, Clip clip, TimeUs start)
{
    const QString trackId = addTrack(p, trackKindFor(p, clip));
    return insertClip(p, std::move(clip), p.trackIndex(trackId), start);
}

QString addClipAt(Project& p, Clip clip, TimeUs playhead)
{
    playhead = std::max<TimeUs>(0, roundToFrame(playhead, p.fps));
    const TrackKind kind = trackKindFor(p, clip);
    const int main = mainVideoTrack(p);
    if (kind == TrackKind::Video && clip.type == ClipType::Media && !p.tracks[main].locked) {
        const auto& t = p.tracks[main];
        const bool occupied = std::any_of(t.clips.cbegin(), t.clips.cend(), [&](const Clip& c) { return playhead >= c.start && playhead < c.end(); });
        return insertClip(p, clip, main, occupied ? t.clips.last().end() : playhead);
    }
    if (kind == TrackKind::Video) {
        for (int i = main - 1; i >= 0; --i)
            if (!p.tracks[i].locked && isFree(p.tracks[i], playhead, playhead + clip.duration)) return insertClip(p, clip, i, playhead);
    } else {
        for (int i = main + 1; i < p.tracks.size(); ++i)
            if (!p.tracks[i].locked && isFree(p.tracks[i], playhead, playhead + clip.duration)) return insertClip(p, clip, i, playhead);
    }
    return insertOnNewTrack(p, clip, playhead);
}

bool moveClips(Project& p, const QSet<QString>& ids, TimeUs delta, int trackDelta)
{
    struct Item { Clip clip; int from; };
    std::vector<Item> items;
    for (int i = 0; i < p.tracks.size(); ++i)
        for (const auto& c : p.tracks[i].clips)
            if (ids.contains(c.id)) {
                if (p.tracks[i].locked) return false;
                items.push_back({c, i});
            }
    if (items.empty()) return false;

    const auto canShiftTracks = [&](int d) {
        return std::all_of(items.begin(), items.end(), [&](const Item& it) {
            const int to = it.from + d;
            return to >= 0 && to < p.tracks.size() && p.tracks[to].kind == p.tracks[it.from].kind && !p.tracks[to].locked;
        });
    };
    if (trackDelta && !canShiftTracks(trackDelta)) trackDelta = 0;

    TimeUs first = items.front().clip.start;
    for (const auto& it : items) first = std::min(first, it.clip.start);
    delta = std::max(roundToFrame(first + delta, p.fps), TimeUs(0)) - first;

    if (items.size() == 1) {
        const auto& it = items.front();
        delta = nearestFreeStart(p.tracks[it.from + trackDelta], it.clip.start + delta, it.clip.duration, ids) - it.clip.start;
    } else {
        for (const auto& it : items)
            if (!isFree(p.tracks[it.from + trackDelta], it.clip.start + delta, it.clip.end() + delta, ids)) return false;
    }
    for (auto& t : p.tracks) t.clips.removeIf([&](const Clip& c) { return ids.contains(c.id); });
    for (auto& it : items) {
        it.clip.start += delta;
        p.tracks[it.from + trackDelta].clips.append(it.clip);
    }
    tidy(p);
    return true;
}

bool moveClipToNewTrack(Project& p, const QString& id, TimeUs start)
{
    const int ti = p.trackIndexOfClip(id);
    if (ti < 0 || p.tracks[ti].locked) return false;
    const Clip c = p.tracks[ti].clips.takeAt(indexOf(p.tracks[ti], id));
    tidy(p.tracks[ti], p.fps);
    return !insertOnNewTrack(p, c, start).isEmpty();
}

bool trimClip(Project& p, const QString& id, Edge edge, TimeUs to)
{
    const int ti = p.trackIndexOfClip(id);
    if (ti < 0 || p.tracks[ti].locked) return false;
    auto& track = p.tracks[ti];
    const int ci = indexOf(track, id);
    auto& c = track.clips[ci];
    const TimeUs frame = frameDuration(p.fps);
    to = roundToFrame(to, p.fps);
    const auto* a = p.asset(c.assetId);
    const bool bounded = c.type == ClipType::Media && a && a->kind != MediaKind::Image;

    if (edge == Edge::Start) {
        TimeUs lo = ci > 0 ? track.clips[ci - 1].end() : 0;
        if (bounded) {
            // First frame boundary at which the source has material.
            const TimeUs earliest = c.start - c.sourceIn;
            TimeUs aligned = roundToFrame(earliest, p.fps);
            if (aligned < earliest) aligned = frameToTime(frameAt(aligned, p.fps) + 1, p.fps);
            lo = std::max(lo, std::min(aligned, c.start));
        }
        const TimeUs hi = std::max(lo, roundToFrame(c.end() - frame, p.fps));
        const TimeUs start = std::clamp(to, lo, hi);
        if (start == c.start) return false;
        const TimeUs shift = start - c.start;
        c.start = start;
        c.duration -= shift;
        if (bounded) c.sourceIn = std::max<TimeUs>(0, c.sourceIn + shift);
        for (auto& tr : c.transitions)
            if (tr.offset > 0) tr.offset -= shift; // stays over the same picture; one on the cut follows the cut
    } else {
        TimeUs hi = c.start + maxDuration(p, c);
        hi = std::max(roundToFrame(hi, p.fps), c.end()); // never shrink a clip that is being extended
        if (ci + 1 < track.clips.size()) hi = std::min(hi, track.clips[ci + 1].start);
        const TimeUs lo = std::min(hi, roundToFrame(c.start + frame, p.fps));
        const TimeUs end = std::clamp(to, lo, hi);
        if (end == c.end()) return false;
        const TimeUs shift = end - c.end();
        for (auto& tr : c.transitions)
            if (tr.offset > 0 && tr.offset + tr.duration >= c.duration - kSlack) tr.offset += shift; // an outro stays at the end
        c.duration = end - c.start;
    }
    clampDependents(c);
    tidy(track, p.fps);
    return true;
}

bool splitClips(Project& p, const QSet<QString>& ids, TimeUs t)
{
    t = roundToFrame(t, p.fps);
    bool any = false;
    for (auto& track : p.tracks) {
        if (track.locked) continue;
        for (int i = 0; i < track.clips.size(); ++i) {
            auto& left = track.clips[i];
            if ((!ids.isEmpty() && !ids.contains(left.id)) || t <= left.start || t >= left.end()) continue;
            Clip right = left;
            right.id = newId();
            right.start = t;
            right.duration = left.end() - t;
            const auto* a = p.asset(left.assetId);
            if (left.type == ClipType::Media && a && a->kind != MediaKind::Image) right.sourceIn += t - left.start;
            right.transitions.clear(); // tidy() hands over the ones that now lie in the right half
            right.fadeIn = 0;
            left.duration = t - left.start;
            left.fadeOut = 0;
            clampDependents(left);
            clampDependents(right);
            track.clips.insert(i + 1, right);
            tidy(track, p.fps);
            any = true;
            break; // clips do not overlap, so at most one per track
        }
    }
    return any;
}

bool deleteClips(Project& p, const QSet<QString>& ids, bool ripple)
{
    bool any = false;
    for (auto& track : p.tracks) {
        if (track.locked) continue;
        TimeUs shift = 0;
        QList<Clip> kept;
        for (auto c : track.clips) {
            if (ids.contains(c.id)) {
                any = true;
                if (ripple) shift += c.duration;
                continue;
            }
            c.start -= shift;
            kept.append(c);
        }
        track.clips = kept;
        tidy(track, p.fps);
    }
    return any;
}

QSet<QString> duplicateClips(Project& p, const QSet<QString>& ids)
{
    TimeUs end = 0;
    for (const auto& id : ids)
        if (const auto* c = p.clip(id)) end = std::max(end, c->end());
    return pasteClips(p, copyClips(p, ids), end);
}

std::vector<CopiedClip> copyClips(const Project& p, const QSet<QString>& ids)
{
    std::vector<CopiedClip> out;
    const int main = mainVideoTrack(p);
    for (int i = 0; i < p.tracks.size(); ++i)
        for (const auto& c : p.tracks[i].clips)
            if (ids.contains(c.id)) out.push_back({c, p.tracks[i].kind, i <= main ? main - i : i - main - 1});
    return out;
}

QSet<QString> pasteClips(Project& p, const std::vector<CopiedClip>& clips, TimeUs at)
{
    QSet<QString> out;
    if (clips.empty()) return out;
    at = roundToFrame(at, p.fps);
    TimeUs first = clips.front().clip.start;
    for (const auto& c : clips) first = std::min(first, c.clip.start);
    for (const auto& item : clips) {
        if (item.clip.type == ClipType::Media && !p.asset(item.clip.assetId)) continue;
        while (p.trackCount(item.kind) <= item.trackFromMain) addTrack(p, item.kind);
        const int main = mainVideoTrack(p);
        const int ti = item.kind == TrackKind::Video ? main - item.trackFromMain : main + 1 + item.trackFromMain;
        Clip c = item.clip;
        c.id = newId();
        for (auto& tr : c.transitions) tr.id = newId();
        QString id = insertClip(p, c, ti, at + (item.clip.start - first));
        if (id.isEmpty()) id = insertOnNewTrack(p, c, at + (item.clip.start - first)); // the original track is locked
        if (!id.isEmpty()) out.insert(id);
    }
    return out;
}

bool setFade(Project& p, const QString& id, Edge edge, TimeUs length)
{
    auto* c = p.clip(id);
    if (!c || p.tracks[p.trackIndexOfClip(id)].locked) return false;
    TimeUs& fade = edge == Edge::Start ? c->fadeIn : c->fadeOut;
    const TimeUs other = edge == Edge::Start ? c->fadeOut : c->fadeIn;
    fade = std::clamp<TimeUs>(length, 0, std::max<TimeUs>(0, c->duration - other));
    return true;
}

bool detachAudio(Project& p, const QString& id)
{
    auto* c = p.clip(id);
    const auto* a = c ? p.asset(c->assetId) : nullptr;
    const int from = p.trackIndexOfClip(id);
    if (!a || !a->hasAudio || a->kind == MediaKind::Audio || p.tracks[from].locked || p.tracks[from].kind != TrackKind::Video) return false;
    Clip audio = *c;
    audio.id = newId();
    audio.transitions.clear();
    audio.muted = false;
    c->muted = true;
    // insertClip() files clips by asset kind; a detached clip is the one case of a video asset on an audio track.
    int target = -1;
    for (int i = mainVideoTrack(p) + 1; i < p.tracks.size() && target < 0; ++i)
        if (!p.tracks[i].locked && isFree(p.tracks[i], audio.start, audio.end())) target = i;
    if (target < 0) target = p.trackIndex(addTrack(p, TrackKind::Audio));
    p.tracks[target].clips.append(audio);
    tidy(p.tracks[target], p.fps);
    return true;
}

const Transition* cutTransition(const Clip& c) { return !c.transitions.isEmpty() && c.transitions.first().offset <= 0 ? &c.transitions.first() : nullptr; }

TransitionSides transitionSides(const Track& track, int index, const Transition& tr)
{
    const auto& c = track.clips[index];
    if (cutTransition(c) && cutTransition(c)->id == tr.id) return {previousAdjacent(track, index), &c};
    if (tr.offset + tr.duration >= c.duration - kSlack) {
        const auto* next = nextAdjacent(track, index);
        // If the following cut has a transition of its own, the hand-over happens there.
        if (!next || !cutTransition(*next)) return {&c, next};
    }
    return {&c, &c};
}

QString addTransition(Project& p, int trackIndex, TransitionType type, TimeUs start, TimeUs duration)
{
    if (trackIndex < 0 || trackIndex >= p.tracks.size() || type == TransitionType::None) return {};
    auto& track = p.tracks[trackIndex];
    if (track.locked || track.kind != TrackKind::Video) return {};
    const Transition tr{.id = newId(), .type = type, .duration = duration};
    return place(track, tr, start, p.fps) ? tr.id : QString();
}

QString addTransitionAtCut(Project& p, const QString& clipId, TransitionType type)
{
    const auto* c = p.clip(clipId);
    if (!c) return {};
    if (const auto* old = cutTransition(*c)) {
        const QString id = old->id;
        return setTransitionType(p, id, type) ? id : QString();
    }
    return addTransition(p, p.trackIndexOfClip(clipId), type, c->start);
}

namespace {
/// The track of a transition if it may be changed, else null.
Track* editableTrack(Project& p, const QString& id, const Clip** carrier, const Transition** tr)
{
    *tr = p.transition(id, carrier);
    if (!*tr) return nullptr;
    auto& track = p.tracks[p.trackIndexOfClip((*carrier)->id)];
    return track.locked ? nullptr : &track;
}
} // namespace

bool moveTransition(Project& p, const QString& id, TimeUs start)
{
    const Clip* c = nullptr;
    const Transition* tr = nullptr;
    auto* track = editableTrack(p, id, &c, &tr);
    return track && place(*track, Transition(*tr), start, p.fps);
}

bool trimTransition(Project& p, const QString& id, Edge edge, TimeUs to)
{
    const Clip* c = nullptr;
    const Transition* found = nullptr;
    auto* track = editableTrack(p, id, &c, &found);
    if (!track) return false;
    Transition tr = *found;
    auto a = frameNear(c->start + tr.offset, p.fps), b = frameNear(c->start + tr.offset + tr.duration, p.fps);
    const auto target = frameNear(std::max<TimeUs>(0, to), p.fps);
    for (const auto& s : freeSpans(*track, id, p.fps)) {
        if (a < s.start || a >= s.end) continue;
        if (edge == Edge::Start) a = std::clamp(target, s.start, b - 1);
        else b = std::clamp(target, a + 1, std::max(a + 1, s.end));
        tr.duration = frameToTime(b, p.fps) - frameToTime(a, p.fps);
        return place(*track, tr, frameToTime(a, p.fps), p.fps);
    }
    return false;
}

bool setTransitionType(Project& p, const QString& id, TransitionType type)
{
    if (type == TransitionType::None) return removeTransition(p, id);
    const Clip* c = nullptr;
    const Transition* tr = nullptr;
    if (!editableTrack(p, id, &c, &tr)) return false;
    for (auto& own : p.clip(c->id)->transitions)
        if (own.id == id) own.type = type;
    return true;
}

bool removeTransition(Project& p, const QString& id)
{
    const Clip* c = nullptr;
    const Transition* tr = nullptr;
    if (!editableTrack(p, id, &c, &tr)) return false;
    return p.clip(c->id)->transitions.removeIf([&](const Transition& t) { return t.id == id; }) > 0;
}

const Clip* nextAdjacent(const Track& track, int index)
{
    return index + 1 < track.clips.size() && previousAdjacent(track, index + 1) ? &track.clips[index + 1] : nullptr;
}

QString nearestCut(const Project& p, TimeUs t)
{
    QString best;
    TimeUs distance = std::numeric_limits<TimeUs>::max();
    for (const auto& track : p.tracks) {
        if (track.kind != TrackKind::Video || track.locked || track.hidden) continue;
        for (int i = 1; i < track.clips.size(); ++i) {
            const TimeUs d = std::abs(track.clips[i].start - t);
            if (d < distance && previousAdjacent(track, i)) {
                distance = d;
                best = track.clips[i].id;
            }
        }
    }
    return best;
}

void setFrameRate(Project& p, Rational fps)
{
    if (fps.num <= 0 || fps.den <= 0) return;
    p.fps = fps;
    for (auto& t : p.tracks) {
        tidy(t, fps);
        // At a lower rate a very short clip can round to nothing.
        t.clips.removeIf([](const Clip& c) { return c.duration <= 1; });
    }
}

void adoptFormat(Project& p, const MediaAsset& a)
{
    if (a.kind != MediaKind::Video || a.width <= 0 || a.height <= 0) return;
    const double shrink = std::min(1.0, 3840.0 / std::max(a.width, a.height));
    p.width = std::max(16, int(a.width * shrink + 0.5) & ~1);
    p.height = std::max(16, int(a.height * shrink + 0.5) & ~1);
    static constexpr Rational kRates[] = {{24000, 1001}, {24, 1}, {25, 1}, {30000, 1001}, {30, 1}, {50, 1}, {60000, 1001}, {60, 1}};
    Rational best{30, 1};
    for (const auto r : kRates)
        if (a.fps > 0 && std::abs(r.value() - a.fps) < std::abs(best.value() - a.fps)) best = r;
    setFrameRate(p, best);
}

QString addTrack(Project& p, TrackKind kind)
{
    const Track t{.id = newId(), .kind = kind};
    if (kind == TrackKind::Video) p.tracks.prepend(t);
    else p.tracks.append(t);
    return t.id;
}

bool removeTrack(Project& p, const QString& trackId)
{
    const int i = p.trackIndex(trackId);
    if (i < 0 || p.tracks[i].locked || p.trackCount(p.tracks[i].kind) <= 1) return false;
    p.tracks.removeAt(i);
    return true;
}

bool removeAsset(Project& p, const QString& assetId)
{
    for (auto& t : p.tracks) t.clips.removeIf([&](const Clip& c) { return c.type == ClipType::Media && c.assetId == assetId; });
    tidy(p);
    return p.assets.removeIf([&](const MediaAsset& a) { return a.id == assetId; }) > 0;
}

std::vector<TimeUs> snapPoints(const Project& p, const QSet<QString>& ignore, TimeUs playhead)
{
    std::vector<TimeUs> out{0};
    if (playhead >= 0) out.push_back(playhead);
    for (const auto& t : p.tracks)
        for (const auto& c : t.clips)
            if (!ignore.contains(c.id)) {
                out.push_back(c.start);
                out.push_back(c.end());
            }
    return out;
}

std::optional<TimeUs> snap(TimeUs t, const std::vector<TimeUs>& points, TimeUs threshold)
{
    std::optional<TimeUs> best;
    for (const TimeUs pt : points)
        if (std::abs(pt - t) <= threshold && (!best || std::abs(pt - t) < std::abs(*best - t))) best = pt;
    return best;
}

} // namespace fw::ops
