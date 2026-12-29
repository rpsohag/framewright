#include "core/Model.h"

#include <QUuid>
#include <algorithm>

namespace fw {

QString newId() { return QUuid::createUuid().toString(QUuid::Id128); }

QString transitionName(TransitionType type)
{
    switch (type) {
    case TransitionType::None: return QStringLiteral("None");
    case TransitionType::Dissolve: return QStringLiteral("Dissolve");
    case TransitionType::FadeBlack: return QStringLiteral("Dip to black");
    case TransitionType::WipeLeft: return QStringLiteral("Wipe left");
    case TransitionType::PushLeft: return QStringLiteral("Push left");
    case TransitionType::Zoom: return QStringLiteral("Zoom");
    case TransitionType::Iris: return QStringLiteral("Circle");
    case TransitionType::FadeWhite: return QStringLiteral("Dip to white");
    case TransitionType::Flash: return QStringLiteral("Flash");
    case TransitionType::Blur: return QStringLiteral("Blur");
    case TransitionType::WipeRight: return QStringLiteral("Wipe right");
    case TransitionType::WipeUp: return QStringLiteral("Wipe up");
    case TransitionType::WipeDown: return QStringLiteral("Wipe down");
    case TransitionType::WipeDiagonal: return QStringLiteral("Diagonal wipe");
    case TransitionType::Clock: return QStringLiteral("Clock wipe");
    case TransitionType::Blinds: return QStringLiteral("Blinds");
    case TransitionType::Split: return QStringLiteral("Split");
    case TransitionType::PushRight: return QStringLiteral("Push right");
    case TransitionType::PushUp: return QStringLiteral("Push up");
    case TransitionType::PushDown: return QStringLiteral("Push down");
    case TransitionType::Cover: return QStringLiteral("Cover");
    case TransitionType::Reveal: return QStringLiteral("Reveal");
    case TransitionType::Diamond: return QStringLiteral("Diamond");
    case TransitionType::Checker: return QStringLiteral("Checkerboard");
    case TransitionType::WhipPan: return QStringLiteral("Whip pan");
    case TransitionType::Spin: return QStringLiteral("Spin");
    case TransitionType::Pixelate: return QStringLiteral("Pixelate");
    case TransitionType::Glitch: return QStringLiteral("Glitch");
    case TransitionType::Ripple: return QStringLiteral("Ripple");
    }
    return {};
}

const QList<TransitionGroup>& transitionGroups()
{
    using enum TransitionType;
    static const QList<TransitionGroup> groups{
        {QStringLiteral("Fades"), {Dissolve, FadeBlack, FadeWhite, Flash, Blur}},
        {QStringLiteral("Movement"), {PushLeft, PushRight, PushUp, PushDown, Cover, Reveal, Zoom, WhipPan, Spin}},
        {QStringLiteral("Wipes"), {WipeLeft, WipeRight, WipeUp, WipeDown, WipeDiagonal, Clock, Split, Blinds}},
        {QStringLiteral("Shapes"), {Iris, Diamond, Checker}},
        {QStringLiteral("Distortion"), {Glitch, Pixelate, Ripple}}};
    return groups;
}

Project Project::create()
{
    Project p;
    p.id = newId();
    p.tracks = {Track{.id = newId(), .kind = TrackKind::Video}, Track{.id = newId(), .kind = TrackKind::Audio}};
    return p;
}

const MediaAsset* Project::asset(const QString& id) const
{
    const auto it = std::find_if(assets.cbegin(), assets.cend(), [&](const MediaAsset& a) { return a.id == id; });
    return it == assets.cend() ? nullptr : &*it;
}

MediaAsset* Project::asset(const QString& id)
{
    for (auto& a : assets)
        if (a.id == id) return &a;
    return nullptr;
}

const Clip* Project::clip(const QString& id) const
{
    for (const auto& t : tracks)
        for (const auto& c : t.clips)
            if (c.id == id) return &c;
    return nullptr;
}

Clip* Project::clip(const QString& id)
{
    const int ti = trackIndexOfClip(id);
    if (ti < 0) return nullptr;
    for (auto& c : tracks[ti].clips)
        if (c.id == id) return &c;
    return nullptr;
}

const Transition* Project::transition(const QString& id, const Clip** carrier) const
{
    if (id.isEmpty()) return nullptr;
    for (const auto& t : tracks)
        for (const auto& c : t.clips)
            for (const auto& tr : c.transitions)
                if (tr.id == id) {
                    if (carrier) *carrier = &c;
                    return &tr;
                }
    return nullptr;
}

Block Project::block(const QString& id) const
{
    const Clip* c = nullptr;
    if (const auto* tr = transition(id, &c)) return {c, tr, nullptr, c->start + tr->offset, tr->duration};
    if (id.isEmpty()) return {};
    for (const auto& t : tracks)
        for (const auto& k : t.clips)
            for (const auto& e : k.effects)
                if (e.id == id) return {&k, nullptr, &e, k.start + e.offset, e.duration};
    return {};
}

Block effectAt(const Track& track, TimeUs t)
{
    for (const auto& c : track.clips)
        for (const auto& e : c.effects)
            if (const TimeUs start = c.start + e.offset; t >= start && t < start + e.duration) return {&c, nullptr, &e, start, e.duration};
    return {};
}

int Project::trackIndexOfClip(const QString& clipId) const
{
    for (int i = 0; i < tracks.size(); ++i)
        for (const auto& c : tracks[i].clips)
            if (c.id == clipId) return i;
    return -1;
}

int Project::trackIndex(const QString& trackId) const
{
    for (int i = 0; i < tracks.size(); ++i)
        if (tracks[i].id == trackId) return i;
    return -1;
}

TimeUs Project::duration() const
{
    TimeUs end = 0;
    for (const auto& t : tracks)
        if (!t.clips.isEmpty()) end = std::max(end, t.clips.last().end());
    return end;
}

int Project::trackCount(TrackKind kind) const
{
    return int(std::count_if(tracks.cbegin(), tracks.cend(), [&](const Track& t) { return t.kind == kind; }));
}

bool Project::isEmpty() const
{
    return std::all_of(tracks.cbegin(), tracks.cend(), [](const Track& t) { return t.clips.isEmpty(); });
}

QString Project::trackLabel(int index) const
{
    if (index < 0 || index >= tracks.size()) return {};
    const int video = trackCount(TrackKind::Video);
    return tracks[index].kind == TrackKind::Video ? QStringLiteral("V%1").arg(video - index)
                                                  : QStringLiteral("A%1").arg(index - video + 1);
}

QString Project::clipLabel(const Clip& clip) const
{
    if (clip.type == ClipType::Text) {
        const QString s = clip.text.text.simplified();
        return s.isEmpty() ? QStringLiteral("Empty text") : s;
    }
    const auto* a = asset(clip.assetId);
    return a ? a->name : QStringLiteral("Missing media");
}

bool clipHasVideo(const Project& p, const Clip& c)
{
    if (c.type == ClipType::Text) return true;
    const auto* a = p.asset(c.assetId);
    return a && a->hasVideo();
}

bool clipHasAudio(const Project& p, const Clip& c)
{
    if (c.type == ClipType::Text) return false;
    const auto* a = p.asset(c.assetId);
    return a && a->hasAudio;
}

} // namespace fw
