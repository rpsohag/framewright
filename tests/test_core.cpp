#include "core/Autosave.h"
#include "core/EditorSession.h"
#include "core/LibraryStore.h"
#include "core/ProjectFile.h"
#include "timeline/EditOps.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>
#include <random>

using namespace fw;

namespace {

MediaAsset videoAsset(TimeUs duration = 10 * kSecond)
{
    return {.id = newId(), .path = "C:/media/a.mp4", .name = "a.mp4", .kind = MediaKind::Video, .duration = duration, .width = 1920, .height = 1080, .fps = 30, .hasAudio = true};
}
MediaAsset audioAsset() { return {.id = newId(), .path = "C:/media/a.mp3", .name = "a.mp3", .kind = MediaKind::Audio, .duration = 20 * kSecond, .hasAudio = true}; }

struct Fixture {
    Project p = Project::create();
    MediaAsset video = videoAsset(), audio = audioAsset();
    Fixture() { p.assets = {video, audio}; }
    QString add(TimeUs at, TimeUs duration = 2 * kSecond, int track = 0)
    {
        Clip c = ops::makeAssetClip(p, p.tracks[track].kind == TrackKind::Video ? video : audio);
        c.duration = duration;
        return ops::insertClip(p, c, track, at);
    }
};

/// The invariants every operation must keep.
QString violation(const Project& p)
{
    QSet<QString> ids;
    for (const auto& t : p.tracks) {
        TimeUs last = 0;
        for (const auto& c : t.clips) {
            if (ids.contains(c.id)) return "duplicate id";
            ids.insert(c.id);
            if (c.duration <= 0) return "empty clip";
            if (c.start < last) return "overlap or unsorted";
            if (c.sourceIn < 0) return "negative source";
            if (roundToFrame(c.start, p.fps) != c.start) return "start not on a frame";
            const auto* a = p.asset(c.assetId);
            if (a && a->kind != MediaKind::Image && c.sourceIn + c.duration > a->duration + frameDuration(p.fps)) return "reads past the source";
            last = c.end();
        }
        TimeUs free = 0;
        for (int i = 0; i < t.clips.size(); ++i)
            for (const auto& tr : t.clips[i].transitions) {
                const auto& c = t.clips[i];
                const TimeUs start = c.start + tr.offset, end = start + tr.duration;
                if (ids.contains(tr.id)) return "duplicate transition id";
                ids.insert(tr.id);
                if (tr.duration <= 0) return "empty transition";
                if (start < free) return "transitions overlap or are unsorted";
                free = end;
                if (roundToFrame(start, p.fps) != start || roundToFrame(end, p.fps) != end) return "transition not on frames";
                if (start > c.end() || end < c.start) return "transition stored with the wrong clip";
                if (tr.offset < 0 && !ops::previousAdjacent(t, i)) return "transition over nothing before a clip";
                TimeUs run = c.end(); // where the clips touching this one end
                for (int k = i; const auto* next = ops::nextAdjacent(t, k); ++k) run = next->end();
                if (end > run) return "transition over nothing after a clip";
            }
    }
    return {};
}

} // namespace

class TestCore : public QObject {
    Q_OBJECT
private slots:
    void frameMath()
    {
        for (const Rational fps : {Rational{30, 1}, {30000, 1001}, {24000, 1001}, {25, 1}, {60, 1}})
            for (std::int64_t f = 0; f < 200000; f += 7) {
                QCOMPARE(frameAt(frameToTime(f, fps), fps), f);
                QCOMPARE(roundToFrame(frameToTime(f, fps), fps), frameToTime(f, fps));
            }
        QCOMPARE(formatTimecode(3661 * kSecond + 500000, {30, 1}), "01:01:01:15");
        QCOMPARE(formatDuration(75 * kSecond), "1:15");
    }

    void insertAvoidsOverlap()
    {
        Fixture f;
        f.add(0);
        const QString b = f.add(kSecond); // wants the middle of the first clip
        QCOMPARE(f.p.clip(b)->start, 2 * kSecond);
        QCOMPARE(violation(f.p), QString());
    }

    void insertRejectsWrongTrackKind()
    {
        Fixture f;
        QVERIFY(ops::insertClip(f.p, ops::makeAssetClip(f.p, f.audio), 0, 0).isEmpty());
        QVERIFY(ops::insertClip(f.p, ops::makeAssetClip(f.p, f.video), 1, 0).isEmpty());
    }

    void addAtPlayhead()
    {
        Fixture f;
        const auto a = ops::addClipAt(f.p, ops::makeAssetClip(f.p, f.video), 0);
        const auto b = ops::addClipAt(f.p, ops::makeAssetClip(f.p, f.video), 0); // occupied: appended
        QCOMPARE(f.p.clip(b)->start, f.p.clip(a)->end());
        const auto t = ops::addClipAt(f.p, ops::makeTextClip(f.p, {.text = "Hi"}), kSecond); // gets its own track on top
        QCOMPARE(f.p.trackIndexOfClip(t), 0);
        QCOMPARE(f.p.trackCount(TrackKind::Video), 2);
        QCOMPARE(violation(f.p), QString());
    }

    void moveSingleAndGroup()
    {
        Fixture f;
        const auto a = f.add(0), b = f.add(2 * kSecond), c = f.add(8 * kSecond);
        QVERIFY(ops::moveClips(f.p, {a}, 5 * kSecond, 0)); // fits exactly in 4..8 at 5
        QCOMPARE(f.p.clip(a)->start, 5 * kSecond);
        QVERIFY(ops::moveClips(f.p, {a, b}, kSecond, 0));
        QCOMPARE(f.p.clip(a)->start, 6 * kSecond);
        QCOMPARE(f.p.clip(b)->start, 3 * kSecond);
        QVERIFY(!ops::moveClips(f.p, {a, b}, kSecond, 0)); // would hit c
        QCOMPARE(f.p.clip(c)->start, 8 * kSecond);
        QVERIFY(ops::moveClips(f.p, {a, b}, -100 * kSecond, 0)); // stops at zero, keeps spacing
        QCOMPARE(f.p.clip(b)->start, 0);
        QCOMPARE(f.p.clip(a)->start, 3 * kSecond);
        QCOMPARE(violation(f.p), QString());
    }

    void trimRespectsSourceAndNeighbours()
    {
        Fixture f;
        const auto a = f.add(0, 2 * kSecond), b = f.add(4 * kSecond, 2 * kSecond);
        QVERIFY(ops::trimClip(f.p, a, ops::Edge::End, 9 * kSecond));
        QCOMPARE(f.p.clip(a)->end(), 4 * kSecond); // stopped by b
        QVERIFY(!ops::trimClip(f.p, b, ops::Edge::Start, kSecond)); // no material before sourceIn = 0
        QVERIFY(ops::trimClip(f.p, b, ops::Edge::End, 60 * kSecond));
        QCOMPARE(f.p.clip(b)->duration, 10 * kSecond); // whole source
        QVERIFY(ops::trimClip(f.p, b, ops::Edge::Start, 5 * kSecond));
        QCOMPARE(f.p.clip(b)->sourceIn, kSecond);
        QCOMPARE(violation(f.p), QString());
    }

    void splitKeepsContent()
    {
        Fixture f;
        const auto a = f.add(kSecond, 4 * kSecond);
        f.p.clip(a)->fadeIn = f.p.clip(a)->fadeOut = kSecond / 2;
        QVERIFY(ops::splitClips(f.p, {}, 3 * kSecond));
        const auto& clips = f.p.tracks[0].clips;
        QCOMPARE(clips.size(), 2);
        QCOMPARE(clips[0].end(), clips[1].start);
        QCOMPARE(clips[1].sourceIn, 2 * kSecond);
        QCOMPARE(clips[0].fadeOut, 0);
        QCOMPARE(clips[1].fadeOut, kSecond / 2);
        QVERIFY(!ops::splitClips(f.p, {}, 3 * kSecond)); // already an edge
        QCOMPARE(violation(f.p), QString());
    }

    void rippleDelete()
    {
        Fixture f;
        f.add(0);
        const auto b = f.add(2 * kSecond), c = f.add(5 * kSecond);
        QVERIFY(ops::deleteClips(f.p, {b}, true));
        QCOMPARE(f.p.clip(c)->start, 3 * kSecond);
    }

    void lockedTracksDoNotChange()
    {
        Fixture f;
        const auto a = f.add(0);
        f.p.tracks[0].locked = true;
        const Project before = f.p;
        QVERIFY(!ops::moveClips(f.p, {a}, kSecond, 0));
        QVERIFY(!ops::trimClip(f.p, a, ops::Edge::End, kSecond));
        QVERIFY(!ops::splitClips(f.p, {a}, kSecond));
        QVERIFY(!ops::deleteClips(f.p, {a}, false));
        QVERIFY(ops::addTransition(f.p, 0, TransitionType::Dissolve, 0).isEmpty());
        QVERIFY(ops::addTransitionAtCut(f.p, a, TransitionType::Dissolve).isEmpty());
        QVERIFY(f.p == before);
    }

    void detachAudioCopiesTiming()
    {
        Fixture f;
        const auto a = f.add(kSecond);
        QVERIFY(ops::detachAudio(f.p, a));
        QVERIFY(f.p.clip(a)->muted);
        QCOMPARE(f.p.tracks[1].clips.size(), 1);
        QCOMPARE(f.p.tracks[1].clips[0].start, kSecond);
        QVERIFY(!f.p.tracks[1].clips[0].muted);
    }

    void effectList()
    {
        QSet<QString> ids, names;
        QMap<QString, int> perCategory;
        QString last;
        int number = 0;
        for (const auto& e : effectInfos()) {
            QCOMPARE(effectInfo(e.type), &e);
            ids.insert(e.id);
            names.insert(e.name.toLower());
            number = std::max(number, int(e.type));
            QVERIFY(e.amount >= 0 && e.amount <= 1);
            QVERIFY2(e.category == last || !perCategory.contains(e.category), qPrintable(e.category)); // kept together
            ++perCategory[last = e.category];
        }
        QCOMPARE(effectInfos().size(), kEffectCount - 1);
        QCOMPARE(number, kEffectCount - 1);
        QCOMPARE(ids.size(), effectInfos().size());
        QCOMPARE(names.size(), effectInfos().size());
        for (const int n : perCategory) QVERIFY(n >= 2);
        QCOMPARE(effectInfo(EffectType::None), nullptr);
    }

    void effectBlocks()
    {
        Fixture f;
        const auto a = f.add(0); // clips of the fixture touch each other when added one after the other
        const TimeUs cut = f.p.clip(a)->end();
        const auto b = f.add(cut);
        QCOMPARE(f.p.clip(b)->start, cut);
        const auto at = [&](const QString& id) { return f.p.block(id); };

        // Three seconds where it was asked for, or as much as there is room for.
        const auto hearts = ops::addEffect(f.p, 0, EffectType::HeartDrift, kSecond / 2, kSecond);
        QVERIFY(at(hearts).effect);
        QCOMPARE(at(hearts).start, kSecond / 2);
        QCOMPARE(at(hearts).duration, kSecond);
        QCOMPARE(at(hearts).effect->amount, effectInfo(EffectType::HeartDrift)->amount);
        const auto squeezed = ops::addEffect(f.p, 0, EffectType::OldTv, 0);
        QCOMPARE(at(squeezed).start, 0);
        QCOMPARE(at(squeezed).duration, kSecond / 2);
        QVERIFY(ops::removeBlock(f.p, squeezed));
        QVERIFY(ops::addEffect(f.p, 0, EffectType::None, 0).isEmpty());
        QVERIFY(ops::addEffect(f.p, 1, EffectType::OldTv, 0).isEmpty()); // sound
        QVERIFY(ops::addEffect(f.p, 9, EffectType::OldTv, 0).isEmpty());
        QCOMPARE(effectAt(f.p.tracks[0], kSecond).effect->id, hearts);
        QVERIFY(!effectAt(f.p.tracks[0], kSecond / 2 - 1) && !effectAt(f.p.tracks[0], kSecond * 3 / 2));

        // It can go anywhere over the clips, also over a cut, and beside a transition.
        const auto transition = ops::addTransitionAtCut(f.p, b, TransitionType::Dissolve);
        QVERIFY(!transition.isEmpty());
        QVERIFY(ops::moveBlock(f.p, hearts, cut - kSecond / 5));
        QCOMPARE(at(hearts).start, cut - kSecond / 5);
        QCOMPARE(at(hearts).duration, kSecond);
        QCOMPARE(at(hearts).clip->id, b); // the one it covers most of
        QCOMPARE(at(transition).start, cut);
        QVERIFY(ops::trimBlock(f.p, hearts, ops::Edge::End, cut + kSecond / 2));
        QCOMPARE(at(hearts).end(), cut + kSecond / 2);
        QVERIFY(ops::trimBlock(f.p, hearts, ops::Edge::Start, cut - kSecond / 2));
        QCOMPARE(at(hearts).start, cut - kSecond / 2);
        QVERIFY(ops::setEffectType(f.p, hearts, EffectType::NextPage));
        QVERIFY(ops::setEffectAmount(f.p, hearts, 7));
        QCOMPARE(at(hearts).effect->amount, 1);
        QVERIFY(!ops::setEffectType(f.p, transition, EffectType::NextPage));

        // Others of its kind are in the way.
        const auto tv = ops::addEffect(f.p, 0, EffectType::OldTv, cut, kSecond / 2);
        QVERIFY(at(tv).start >= at(hearts).end() || at(tv).end() <= at(hearts).start);
        QVERIFY(ops::trimBlock(f.p, tv, ops::Edge::Start, 0));
        QVERIFY(at(tv).start >= at(hearts).end() || at(tv).end() <= at(hearts).start);
        QVERIFY(ops::removeBlock(f.p, tv));

        // A split changes nothing about it.
        const auto before = at(hearts);
        const TimeUs start = before.start, end = before.end();
        QVERIFY(ops::splitClips(f.p, {}, cut + kSecond / 5));
        QCOMPARE(at(hearts).start, start);
        QCOMPARE(at(hearts).end(), end);

        f.p.tracks[0].locked = true;
        QVERIFY(ops::addEffect(f.p, 0, EffectType::OldTv, 0).isEmpty());
        QVERIFY(!ops::moveBlock(f.p, hearts, 0) && !ops::removeBlock(f.p, hearts) && !ops::setEffectAmount(f.p, hearts, 0.5));
        QCOMPARE(violation(f.p), QString());
    }

    void effectsTravelWithClips()
    {
        Fixture f;
        const auto a = f.add(0);
        const TimeUs length = f.p.clip(a)->duration;
        const auto id = ops::addEffect(f.p, 0, EffectType::OldTv, kSecond / 2, kSecond);
        QVERIFY(ops::moveClips(f.p, {a}, 5 * kSecond, 0));
        QCOMPARE(f.p.block(id).start, 5 * kSecond + kSecond / 2);
        // Trimming the clip cuts off what no longer has a picture, and moves nothing.
        QVERIFY(ops::trimClip(f.p, a, ops::Edge::Start, 6 * kSecond));
        QCOMPARE(f.p.block(id).start, 6 * kSecond);
        QCOMPARE(f.p.block(id).end(), 6 * kSecond + kSecond / 2);
        // Copies have their own.
        const auto copies = ops::duplicateClips(f.p, {a});
        QCOMPARE(copies.size(), 1);
        const auto* copy = f.p.clip(*copies.cbegin());
        QCOMPARE(copy->effects.size(), 1);
        QVERIFY(copy->effects[0].id != id);
        QVERIFY(ops::detachAudio(f.p, a));
        for (const auto& t : f.p.tracks)
            if (t.kind == TrackKind::Audio)
                for (const auto& c : t.clips) QVERIFY(c.effects.isEmpty());
        QVERIFY(ops::deleteClips(f.p, {a}, false));
        QVERIFY(!f.p.block(id));
        QVERIFY(length > 0);
        QCOMPARE(violation(f.p), QString());
    }

    void effectsInTheProjectFile()
    {
        Fixture f;
        const auto a = f.add(0);
        QString error;
        // Every kind is written and read.
        for (const auto& e : effectInfos()) {
            f.p.clip(a)->effects.clear();
            const auto id = ops::addEffect(f.p, 0, e.type, kSecond / 2, kSecond / 2);
            QVERIFY(ops::setEffectAmount(f.p, id, 0.25));
            const auto back = ProjectFile::fromJson(ProjectFile::toJson(f.p, {}), {}, &error);
            QVERIFY2(back, qPrintable(error));
            QCOMPARE(back->clip(a)->effects, f.p.clip(a)->effects);
        }
        const QByteArray json = ProjectFile::toJson(f.p, {});
        const auto from = json.indexOf("\"effects\"");
        QVERIFY(from > 0);
        const auto read = [&](const char* effects) {
            QByteArray other = json;
            other.replace(from, json.indexOf(']', from) - from + 1, effects);
            const auto p = ProjectFile::fromJson(other, {}, &error);
            return p ? p->clip(a)->effects : QList<Effect>{};
        };
        // Unknown kinds and strange numbers from other hands do no harm.
        const auto odd = read(R"("effects": [{"type": "sepia", "duration": 1000000}, {"type": "nextPage", "amount": 7, "duration": 500000}, 5, {"type": "oldTv", "offset": 99000000000, "duration": 1000}])");
        QCOMPARE(odd.size(), 1);
        QCOMPARE(odd[0].type, EffectType::NextPage);
        QCOMPARE(odd[0].amount, 1);
        QVERIFY(!odd[0].id.isEmpty());
        // Effects used to be for whole clips; the first one stays, over all of the clip.
        const auto old = read(R"("effects": [{"type": "oldTv", "amount": 0.5}, {"type": "nextPage", "amount": 0.5}])");
        QCOMPARE(old.size(), 1);
        QCOMPARE(old[0].type, EffectType::OldTv);
        QCOMPARE(old[0].offset, 0);
        QCOMPARE(old[0].duration, f.p.clip(a)->duration);
    }

    void fadesStayInsideTheClip()
    {
        Fixture f;
        const auto a = f.add(0);
        const TimeUs length = f.p.clip(a)->duration;
        QVERIFY(ops::setFade(f.p, a, ops::Edge::Start, kSecond));
        QVERIFY(ops::setFade(f.p, a, ops::Edge::End, length)); // only as long as the other fade leaves room for
        QCOMPARE(f.p.clip(a)->fadeIn, kSecond);
        QCOMPARE(f.p.clip(a)->fadeOut, length - kSecond);
        QVERIFY(ops::setFade(f.p, a, ops::Edge::Start, -kSecond));
        QCOMPARE(f.p.clip(a)->fadeIn, 0);
        f.p.tracks[0].locked = true;
        QVERIFY(!ops::setFade(f.p, a, ops::Edge::Start, kSecond));
    }

    void copyPasteAcrossTracks()
    {
        Fixture f;
        const auto a = f.add(0), b = f.add(kSecond, 2 * kSecond, 1);
        const auto pasted = ops::pasteClips(f.p, ops::copyClips(f.p, {a, b}), 10 * kSecond);
        QCOMPARE(pasted.size(), 2);
        QCOMPARE(f.p.tracks[0].clips[1].start, 10 * kSecond);
        QCOMPARE(f.p.tracks[1].clips[1].start, 11 * kSecond);
        QCOMPARE(violation(f.p), QString());
    }

    void randomEditsKeepInvariants()
    {
        std::mt19937 rng(20240);
        const auto pick = [&](int n) { return int(rng() % unsigned(n)); };
        for (int round = 0; round < 40; ++round) {
            Fixture f;
            if (round % 2) f.p.fps = {30000, 1001};
            ops::addTrack(f.p, TrackKind::Video);
            for (int i = 0; i < 6; ++i) f.add(pick(20) * kSecond, frameToTime(20 + pick(100), f.p.fps), pick(3));
            for (int step = 0; step < 150; ++step) {
                QStringList ids;
                for (const auto& t : f.p.tracks)
                    for (const auto& c : t.clips) ids.append(c.id);
                if (ids.isEmpty()) break;
                const QString id = ids[pick(int(ids.size()))], other = ids[pick(int(ids.size()))];
                const TimeUs t = TimeUs(pick(30'000'000));
                switch (pick(12)) {
                case 0: ops::moveClips(f.p, {id}, t - 15 * kSecond, pick(3) - 1); break;
                case 1: ops::moveClips(f.p, {id, other}, t - 15 * kSecond, pick(3) - 1); break;
                case 2: ops::trimClip(f.p, id, ops::Edge::Start, t); break;
                case 3: ops::trimClip(f.p, id, ops::Edge::End, t); break;
                case 4: ops::splitClips(f.p, {}, t); break;
                case 5: ops::duplicateClips(f.p, {id}); break;
                case 6: ops::deleteClips(f.p, {id}, pick(2)); break;
                case 7: ops::moveClipToNewTrack(f.p, id, t); break;
                case 8: ops::addTransition(f.p, pick(int(f.p.tracks.size())), TransitionType(1 + pick(kTransitionCount - 1)), t, pick(3000) * 1000); break;
                case 9: ops::addTransitionAtCut(f.p, id, TransitionType::Glitch); break;
                case 10:
                case 11:
                    if (const auto* c = f.p.clip(id); !c->transitions.isEmpty()) {
                        const QString tr = c->transitions.first().id;
                        if (pick(2)) ops::moveBlock(f.p, tr, t);
                        else ops::trimBlock(f.p, tr, pick(2) ? ops::Edge::Start : ops::Edge::End, t);
                    }
                    break;
                }
                const QString v = violation(f.p);
                QVERIFY2(v.isEmpty(), qPrintable(v));
            }
        }
    }

    void transitionsGoAnywhereOverClips()
    {
        Fixture f;
        const auto a = f.add(0), b = f.add(2 * kSecond), alone = f.add(10 * kSecond);
        const auto at = [&](const QString& id) {
            const Clip* c = nullptr;
            const auto* tr = f.p.transition(id, &c);
            return tr ? c->start + tr->offset : -1;
        };
        const auto sides = [&](const QString& id) {
            const Clip* c = nullptr;
            const auto* tr = f.p.transition(id, &c);
            const auto& track = f.p.tracks[0];
            const auto s = ops::transitionSides(track, int(c - track.clips.constData()), *tr);
            return (s.from ? s.from->id : "-") + ">" + (s.to ? s.to->id : "-");
        };
        QCOMPARE(ops::nearestCut(f.p, 20 * kSecond), b); // the clip standing alone has no cut
        const QString t = ops::addTransitionAtCut(f.p, b, TransitionType::Clock);
        QCOMPARE(at(t), 2 * kSecond);
        QCOMPARE(sides(t), a + ">" + b);
        QCOMPARE(ops::addTransitionAtCut(f.p, b, TransitionType::Spin), t); // changes the one already there
        QCOMPARE(f.p.transition(t)->type, TransitionType::Spin);

        // Any time over the clips works: around the cut, ending on it, inside a clip, at the very end.
        QVERIFY(ops::moveBlock(f.p, t, 1800000));
        QCOMPARE(at(t), 1800000);
        QCOMPARE(sides(t), a + ">" + b);
        QVERIFY(ops::moveBlock(f.p, t, 1500000));
        QCOMPARE(sides(t), a + ">" + b);
        QVERIFY(ops::moveBlock(f.p, t, kSecond));
        QCOMPARE(at(t), kSecond);
        QCOMPARE(sides(t), a + ">" + a);
        QVERIFY(ops::moveBlock(f.p, t, 0));
        QCOMPARE(sides(t), "->" + a);
        QVERIFY(ops::moveBlock(f.p, t, 3500000));
        QCOMPARE(sides(t), b + ">-");
        QVERIFY(ops::moveBlock(f.p, t, 5 * kSecond)); // empty track: back to the nearest clip
        QCOMPARE(at(t), 3500000);
        QVERIFY(ops::moveBlock(f.p, t, 11 * kSecond));
        QCOMPARE(sides(t), alone + ">" + alone);

        // Two do not overlap: the second one stops at the first.
        const QString u = ops::addTransition(f.p, 0, TransitionType::Blur, 11200000);
        QVERIFY(at(u) >= at(t) + kSecond / 2 || at(u) + kSecond / 2 <= at(t));
        QVERIFY(ops::trimBlock(f.p, t, ops::Edge::End, 20 * kSecond));
        QVERIFY(violation(f.p).isEmpty());

        // It travels with its clip, and trimming the clip leaves it over the same picture.
        QVERIFY(ops::removeBlock(f.p, u));
        QVERIFY(ops::moveBlock(f.p, t, 11 * kSecond));
        QVERIFY(ops::moveClips(f.p, {alone}, 5 * kSecond, 0));
        QCOMPARE(at(t), 16 * kSecond);
        QVERIFY(ops::trimClip(f.p, alone, ops::Edge::Start, 15500000));
        QCOMPARE(at(t), 16 * kSecond);
        // Splitting next to it keeps it in the right half.
        QVERIFY(ops::splitClips(f.p, {alone}, 15800000));
        QCOMPARE(at(t), 16 * kSecond);
        QVERIFY(violation(f.p).isEmpty());

        // Selected on its own, and forgotten once it no longer exists.
        EditorSession s;
        s.reset(f.p, {});
        s.select({a});
        s.selectBlock("nonsense");
        QCOMPARE(s.selection().size(), 1);
        s.selectBlock(t);
        QVERIFY(s.selection().isEmpty());
        s.edit("x", [&](Project& p) { return ops::removeBlock(p, t); });
        QVERIFY(s.selectedTransition().isEmpty());
    }

    void readsTransitionsFromVersion1()
    {
        Fixture f;
        const auto id = f.add(0);
        auto root = QJsonDocument::fromJson(ProjectFile::toJson(f.p, {})).object();
        root["formatVersion"] = 1;
        auto tracks = root["tracks"].toArray();
        auto track = tracks[0].toObject();
        auto clip = track["clips"].toArray()[0].toObject();
        clip["transition"] = QJsonObject{{"type", "iris"}, {"duration", 400000}};
        track["clips"] = QJsonArray{clip};
        tracks[0] = track;
        root["tracks"] = tracks;
        const auto p = ProjectFile::fromJson(QJsonDocument(root).toJson(), {}, nullptr);
        QVERIFY(p);
        const auto& got = p->clip(id)->transitions;
        QCOMPARE(got.size(), 1);
        QCOMPARE(got[0].type, TransitionType::Iris);
        QCOMPARE(got[0].offset, 0);
        QCOMPARE(got[0].duration, 400000);
    }

    void everyTransitionIsListedAndSaved()
    {
        QSet<TransitionType> listed;
        for (const auto& g : transitionGroups())
            for (const auto t : g.types) listed.insert(t);
        QCOMPARE(listed.size(), kTransitionCount - 1);
        Fixture f;
        const auto id = f.add(0);
        for (int i = 1; i < kTransitionCount; ++i) {
            QVERIFY(!transitionName(TransitionType(i)).isEmpty());
            QVERIFY(!ops::addTransitionAtCut(f.p, id, TransitionType(i)).isEmpty());
            const auto back = ProjectFile::fromJson(ProjectFile::toJson(f.p, {}), {}, nullptr);
            QVERIFY(back);
            QCOMPARE(back->clip(id)->transitions, f.p.clip(id)->transitions);
        }
    }

    void overlayTrackIsNeverCovered()
    {
        Fixture f;
        f.add(0);
        QCOMPARE(ops::overlayTrack(f.p, 0, kSecond), -1); // only the main track
        const auto add = [&] { return ops::insertOnNewTrack(f.p, ops::makeTextClip(f.p, {.text = "Hi"}), 0); }; // 3 s
        add();
        QCOMPARE(ops::overlayTrack(f.p, kSecond, 2 * kSecond), -1);
        QCOMPARE(ops::overlayTrack(f.p, 3 * kSecond, 4 * kSecond), 0);
        ops::addTrack(f.p, TrackKind::Video);
        QCOMPARE(ops::overlayTrack(f.p, kSecond, 2 * kSecond), 0);     // above the text
        QCOMPARE(ops::overlayTrack(f.p, 3 * kSecond, 4 * kSecond), 1); // the lowest that is free
        f.p.tracks[1].locked = true;
        QCOMPARE(ops::overlayTrack(f.p, 3 * kSecond, 4 * kSecond), 0);
        f.p.tracks[0].hidden = true;
        QCOMPARE(ops::overlayTrack(f.p, 3 * kSecond, 4 * kSecond), -1);
    }

    void projectRoundTrip()
    {
        Fixture f;
        const auto a = f.add(0), b = f.add(2 * kSecond);
        ops::addTransitionAtCut(f.p, b, TransitionType::Iris);
        ops::addTransition(f.p, 0, TransitionType::Glitch, kSecond);
        auto* c = f.p.clip(a);
        c->posX = 0.25, c->scale = 1.5, c->volume = 0.4, c->fadeIn = 300000, c->saturation = -0.5;
        c->balance = -0.25, c->bass = 6, c->voice = -3.5, c->treble = 12, c->duck = true;
        ops::addClipAt(f.p, ops::makeTextClip(f.p, {.text = QString::fromUtf8("Zażółć 日本語 \"quoted\"\nline"), .color = QColor(1, 2, 3, 4), .align = 2}), 0);
        QTemporaryDir dir;
        QString error;
        const QString path = dir.filePath("p.fwproj");
        QVERIFY2(ProjectFile::save(f.p, path, &error), qPrintable(error));
        auto loaded = ProjectFile::load(path, &error);
        QVERIFY2(loaded.has_value(), qPrintable(error));
        QVERIFY(loaded->assets[0].missing); // the file does not exist here, and that is not an error
        for (auto& as : loaded->assets) as.missing = false;
        QVERIFY(*loaded == f.p);
    }

    void projectFileFollowsMovedFolder()
    {
        QTemporaryDir dir;
        QDir(dir.path()).mkpath("one");
        QFile media(dir.filePath("one/clip.mp4"));
        QVERIFY(media.open(QIODevice::WriteOnly));
        media.write("x");
        media.close();
        Project p = Project::create();
        p.assets = {MediaAsset{.id = "1", .path = dir.filePath("one/clip.mp4"), .name = "clip.mp4"}};
        QVERIFY(ProjectFile::save(p, dir.filePath("one/p.fwproj"), nullptr));
        QVERIFY(QDir(dir.path()).rename("one", "two"));
        const auto q = ProjectFile::load(dir.filePath("two/p.fwproj"), nullptr);
        QVERIFY(q && !q->assets[0].missing);
        QCOMPARE(q->assets[0].path, dir.filePath("two/clip.mp4"));
    }

    void projectFileRejectsBadInput()
    {
        QString error;
        QVERIFY(!ProjectFile::fromJson("{ nope", {}, &error));
        QVERIFY(error.contains("damaged"));
        QVERIFY(!ProjectFile::fromJson("{\"format\":\"other\"}", {}, &error));
        QVERIFY(!ProjectFile::fromJson("{\"format\":\"framewright-project\",\"formatVersion\":99}", {}, &error));
        QVERIFY(error.contains("newer version"));
        // Hand-edited nonsense is repaired rather than trusted.
        const auto p = ProjectFile::fromJson(R"({"format":"framewright-project","formatVersion":1,"canvas":{"fpsNum":0},"tracks":[
            {"kind":"video","clips":[{"start":0,"duration":5000000},{"start":1000000,"duration":5000000},{"start":9000000,"duration":-4}]}]})", {}, &error);
        QVERIFY(p);
        QCOMPARE(p->tracks.size(), 2);
        QCOMPARE(p->tracks[0].clips.size(), 1);
        QCOMPARE(p->fps, (Rational{30, 1}));
    }

    void undoRedo()
    {
        Fixture f;
        EditorSession s;
        s.reset(f.p, {});
        QString id;
        QVERIFY(s.edit("Add", [&](Project& p) { id = ops::addClipAt(p, ops::makeAssetClip(p, f.video), 0); return true; }));
        for (int i = 1; i <= 5; ++i) s.edit("Volume", [&](Project& p) { p.clip(id)->volume = i / 10.0; return true; }, "volume");
        QCOMPARE(s.project().clip(id)->volume, 0.5);
        s.select({id});
        s.undo(); // all five slider steps at once
        QCOMPARE(s.project().clip(id)->volume, 1.0);
        s.undo();
        QVERIFY(s.project().isEmpty());
        QVERIFY(s.selection().isEmpty());
        QVERIFY(!s.canUndo());
        s.redo();
        s.redo();
        QCOMPARE(s.project().clip(id)->volume, 0.5);
        QVERIFY(!s.edit("Nothing", [](Project&) { return true; })); // no change, no history entry
    }

    void undoKeepsImportsAndRestoresRemovedAssets()
    {
        Fixture f;
        EditorSession s;
        s.reset(f.p, {});
        s.edit("Add", [&](Project& p) { ops::addClipAt(p, ops::makeAssetClip(p, f.video), 0); return true; });
        const auto extra = videoAsset();
        s.updateAssets([&](auto& assets) { assets.append(extra); });
        s.undo();
        QVERIFY(s.project().asset(extra.id));
        s.redo();
        s.edit("Remove", [&](Project& p) { return ops::removeAsset(p, f.video.id); });
        QVERIFY(!s.project().asset(f.video.id));
        s.undo();
        QVERIFY(s.project().asset(f.video.id));
        QVERIFY(!s.project().isEmpty());
    }

    void previewEditIsOneUndoStep()
    {
        Fixture f;
        const auto id = f.add(0);
        EditorSession s;
        s.reset(f.p, {});
        for (int i = 1; i < 10; ++i) {
            Project p = f.p;
            ops::moveClips(p, {id}, i * kSecond, 0);
            s.previewEdit(p);
        }
        QVERIFY(!s.canUndo());
        s.commitPreview("Move");
        s.undo();
        QCOMPARE(s.project().clip(id)->start, 0);
        s.previewEdit(Project(f.p));
        s.cancelPreview();
        QVERIFY(!s.isPreviewing());
    }

    void libraryStore()
    {
        QTemporaryDir dir;
        const LibraryStore lib(dir.filePath("lib.db"));
        lib.addRecent("C:/a.fwproj", "A");
        QTest::qWait(5);
        lib.addRecent("C:/b.fwproj", "B");
        QCOMPARE(lib.recents().size(), 2);
        QCOMPARE(lib.recents()[0].name, "B");
        auto a = videoAsset();
        a.fileSize = 5, a.modified = 6;
        QImage thumb(16, 9, QImage::Format_RGB32);
        thumb.fill(Qt::red);
        lib.storeAsset(a, thumb);
        const auto hit = lib.findAsset(a.path, 5, 6);
        QVERIFY(hit);
        QCOMPARE(hit->asset.duration, a.duration);
        QCOMPARE(hit->thumbnail.size(), QSize(16, 9));
        QImage clear(16, 9, QImage::Format_ARGB32);
        clear.fill(Qt::transparent);
        clear.setPixelColor(3, 3, Qt::red);
        lib.storeAsset(a, clear); // stays transparent
        const auto again = lib.findAsset(a.path, 5, 6);
        QCOMPARE(again->thumbnail.pixelColor(0, 0).alpha(), 0);
        QCOMPARE(again->thumbnail.pixelColor(3, 3), QColor(Qt::red));
        QVERIFY(!lib.findAsset(a.path, 5, 7)); // file changed on disk
    }

    void autosaveRecovery()
    {
        Fixture f;
        f.add(0);
        EditorSession s;
        Project before;
        {
            Autosave a(&s);
            s.reset(f.p, "C:/x.fwproj", true);
            a.saveNow();
            before = s.project();
            QVERIFY(Autosave::findRecoveries().isEmpty()); // in use by this session
        } // destroyed without a save, as in a crash
        auto r = Autosave::findRecoveries();
        QCOMPARE(r.size(), 1);
        QCOMPARE(r[0].originalPath, "C:/x.fwproj");
        QCOMPARE(r[0].project.tracks, before.tracks);
        Autosave::discard(r[0]);
        QVERIFY(Autosave::findRecoveries().isEmpty());

        Autosave a(&s);
        s.edit("x", [](Project& p) { p.name = "y"; return true; });
        a.saveNow();
        s.markSaved("C:/x.fwproj"); // a real save removes the recovery copy
        QVERIFY(Autosave::findRecoveries().isEmpty());
    }
};

QTEST_GUILESS_MAIN(TestCore)
#include "test_core.moc"
