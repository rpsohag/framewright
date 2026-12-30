#include "core/Captions.h"
#include "core/ProjectFile.h"
#include "render/TemplatePreviews.h"
#include "sounds/SoundLibrary.h"
#include "stickers/StickerLibrary.h"
#include "timeline/EditOps.h"
#include "timeline/Templates.h"

#include <QElapsedTimer>
#include <QPainter>
#include <QSet>
#include <QTemporaryDir>
#include <QTest>

using namespace fw;

namespace {

MediaAsset picture(const QString& id, int width = 1600, int height = 1200)
{
    return {.id = id, .path = "C:/media/" + id + ".jpg", .name = id + ".jpg", .kind = MediaKind::Image, .width = width, .height = height};
}
MediaAsset video(const QString& id, TimeUs duration)
{
    return {.id = id, .path = "C:/media/" + id + ".mp4", .name = id + ".mp4", .kind = MediaKind::Video, .duration = duration, .width = 1920, .height = 1080, .fps = 30, .hasAudio = true};
}
MediaAsset music(TimeUs duration = 60 * kSecond) { return {.id = "music", .path = "C:/media/m.wav", .name = "m.wav", .kind = MediaKind::Audio, .duration = duration, .hasAudio = true}; }

/// Everything the template asks for, with these pictures.
TemplateChoices choicesFor(const VideoTemplate& t, const QStringList& media)
{
    TemplateChoices c{.media = media, .music = "music", .format = t.format};
    for (const auto& text : t.texts) c.words.append(text.words);
    for (int i = 0; i < t.stickers.size(); ++i) c.stickers.append("sticker");
    return c;
}
Project projectWith(const QList<MediaAsset>& assets)
{
    Project p = Project::create();
    p.assets = assets;
    p.assets.append(music());
    p.assets.append(picture("sticker", 300, 300));
    return p;
}
const Track& mainTrack(const Project& p) { return p.tracks[p.trackCount(TrackKind::Video) - 1]; }
/// Sorted, on whole frames and without overlaps.
void checkTracks(const Project& p)
{
    for (const auto& t : p.tracks)
        for (int i = 0; i < t.clips.size(); ++i) {
            QVERIFY(t.clips[i].duration > 0);
            QCOMPARE(t.clips[i].start, roundToFrame(t.clips[i].start, p.fps));
            if (i) QVERIFY(t.clips[i].start >= t.clips[i - 1].end());
        }
}

} // namespace

class TestTemplates : public QObject {
    Q_OBJECT

private slots:
    void listIsSound()
    {
        QSet<QString> ids, names;
        QStringList categories;
        QStringList filters;
        for (const auto& f : filterInfos()) filters.append(f.id);
        for (const auto& t : videoTemplates()) {
            const auto what = [&](const QString& id) { return qPrintable(t.id + ": " + id); };
            QVERIFY2(!ids.contains(t.id) && !names.contains(t.name), what(t.name));
            ids.insert(t.id);
            names.insert(t.name);
            if (categories.isEmpty() || categories.last() != t.category) {
                QVERIFY2(!categories.contains(t.category), what("not with its category"));
                categories.append(t.category);
            }
            QCOMPARE(videoTemplate(t.id), &t);
            QVERIFY2(t.shots.size() >= 3 && !t.format.isEmpty(), what("shots"));
            const auto* sound = SoundLibrary::find(t.music);
            QVERIFY2(sound && sound->music, what(t.music));
            QVERIFY2(filters.contains(t.filter), what(t.filter));
            for (const auto& s : t.shots) QVERIFY2(s.seconds >= 0.5 && (t.effect == EffectType::None || s.effect == EffectType::None), what("shot"));
            const auto fits = [&](const TemplateSpan& s) { return s.shot >= -t.shots.size() && s.shot < t.shots.size() && s.shots >= 1; };
            QVERIFY2(!t.texts.isEmpty(), what("texts"));
            for (const auto& text : t.texts) QVERIFY2(captionStyle(text.style) && !text.words.isEmpty() && !text.label.isEmpty() && fits(text.when), what(text.label));
            for (const auto& s : t.stickers) QVERIFY2(StickerLibrary::find(s.id) && fits(s.when), what(s.id));
        }
        QVERIFY(!videoTemplate("nothing"));
    }

    void every_data()
    {
        QTest::addColumn<QString>("id");
        for (const auto& t : videoTemplates()) QTest::newRow(qPrintable(t.id)) << t.id;
    }
    void every()
    {
        QFETCH(QString, id);
        const auto& t = *videoTemplate(id);
        Project p = projectWith({picture("a"), picture("b", 900, 1600), video("c", 20 * kSecond)});
        const auto added = ops::addTemplate(p, t, choicesFor(t, {"a", "b", "c"}));
        checkTracks(p);
        QCOMPARE(QSize(p.width, p.height), t.format);
        const auto& clips = mainTrack(p).clips;
        QCOMPARE(clips.size(), t.shots.size());
        double seconds = 0;
        qsizetype effects = 0, wanted = t.effect != EffectType::None;
        for (int i = 0; i < clips.size(); ++i) {
            seconds += t.shots[i].seconds;
            wanted += t.shots[i].effect != EffectType::None;
            effects += clips[i].effects.size();
            QCOMPARE(clips[i].assetId, QStringList({"a", "b", "c"})[i % 3]);
            QCOMPARE(clips[i].filter, t.filter);
            if (i) QCOMPARE(clips[i].start, clips[i - 1].end());
            const auto* cut = ops::cutTransition(clips[i]);
            QCOMPARE(cut ? cut->type : TransitionType::None, t.shots[i].cut);
        }
        QCOMPARE(effects, wanted);
        QVERIFY(std::abs(p.duration() - TimeUs(seconds * kSecond)) < kSecond / 5);
        qsizetype all = 0, texts = 0;
        for (const auto& track : p.tracks) {
            all += track.clips.size();
            for (const auto& c : track.clips) {
                texts += c.type == ClipType::Text;
                QVERIFY(!isCaption(c) && added.contains(c.id));
                QVERIFY(c.end() <= clips.last().end());
            }
        }
        QCOMPARE(texts, t.texts.size());
        QCOMPARE(all, added.size());
        QCOMPARE(all, clips.size() + texts + t.stickers.size() + 1);

        // It is an ordinary project that can be saved.
        QTemporaryDir dir;
        const QString file = dir.filePath("t.fwproj");
        QVERIFY(ProjectFile::save(p, file, nullptr));
        QVERIFY(QFileInfo(file).size() > 0);
    }

    void morePicturesThanPlaces()
    {
        const auto& t = *videoTemplate("travel-diary");
        QList<MediaAsset> assets;
        QStringList ids;
        for (int i = 0; i < 20; ++i) {
            ids.append(QStringLiteral("p%1").arg(i));
            assets.append(picture(ids.last()));
        }
        Project p = projectWith(assets);
        QVERIFY(!ops::addTemplate(p, t, choicesFor(t, ids)).isEmpty());
        checkTracks(p);
        const auto& clips = mainTrack(p).clips;
        QCOMPARE(clips.size(), 20);
        for (int i = 0; i < 20; ++i) QCOMPARE(clips[i].assetId, ids[i]);
        for (const auto& track : p.tracks)
            for (const auto& c : track.clips)
                if (c.type == ClipType::Text && c.text.text == t.texts.last().words) QCOMPARE(c.start, clips.last().start); // still at the end
    }

    void hundredsOfPictures()
    {
        QList<MediaAsset> assets;
        QStringList ids;
        for (int i = 0; i < 500; ++i) {
            ids.append(QStringLiteral("p%1").arg(i));
            assets.append(picture(ids.last()));
        }
        const auto& t = *videoTemplate("party-night");
        Project p = projectWith(assets);
        p.fps = {30000, 1001}; // frames are no whole number of microseconds
        QElapsedTimer clock;
        clock.start();
        ops::addTemplate(p, t, choicesFor(t, ids));
        qInfo("500 pictures: %lld ms", clock.elapsed());
        QVERIFY(clock.elapsed() < 1000); // it is tried out after every click in the dialog
        checkTracks(p);
        const auto& clips = mainTrack(p).clips;
        QCOMPARE(clips.size(), 500);
        for (int i = 1; i < 500; ++i) {
            QCOMPARE(clips[i].start, clips[i - 1].end());
            QVERIFY(ops::cutTransition(clips[i]));
        }
    }

    void picturesCoverTheCanvas()
    {
        // At any moment, whatever their shape. With an effect only what can be seen is left of them.
        for (const auto& t : videoTemplates()) {
            Project p = projectWith({picture("wide", 3000, 1000), picture("tall", 1000, 3000), picture("same", t.format.width(), t.format.height())});
            ops::addTemplate(p, t, choicesFor(t, {"wide", "tall", "same"}));
            for (const auto& c : mainTrack(p).clips) {
                const auto& a = *p.asset(c.assetId);
                const QSizeF fitted = QSizeF(a.width, a.height).scaled(p.width, p.height, Qt::KeepAspectRatio);
                auto poses = c.keyframes;
                if (poses.isEmpty()) poses.append({.posX = c.posX, .posY = c.posY, .scale = c.scale});
                for (const auto& k : poses) {
                    const double w = fitted.width() * (1 - c.cropLeft - c.cropRight) * k.scale, h = fitted.height() * (1 - c.cropTop - c.cropBottom) * k.scale;
                    QVERIFY2(w / 2 - std::abs(k.posX) * p.width >= p.width / 2.0 - 1 && h / 2 - std::abs(k.posY) * p.height >= p.height / 2.0 - 1, qPrintable(t.id + ' ' + a.id));
                }
            }
        }
        const auto& t = *videoTemplate("quiet-nature");
        Project p = projectWith({picture("tall", 1000, 3000)});
        auto c = choicesFor(t, {"tall"});
        c.fill = false;
        ops::addTemplate(p, t, c);
        for (const auto& clip : mainTrack(p).clips) QVERIFY(clip.scale == 1 && clip.keyframes.isEmpty() && clip.cropLeft == 0);
    }

    void videosGoOnAndEndInTime()
    {
        const auto& t = *videoTemplate("quiet-nature");
        Project p = projectWith({video("long", 60 * kSecond), video("short", kSecond)});
        ops::addTemplate(p, t, choicesFor(t, {"long", "short"}));
        checkTracks(p);
        TimeUs before = -1;
        for (const auto& c : mainTrack(p).clips) {
            const auto& a = *p.asset(c.assetId);
            QVERIFY(c.sourceTime(c.end()) <= a.duration);
            QVERIFY(c.muted);
            if (a.id == "long") {
                QVERIFY(c.sourceIn > before);
                before = c.sourceIn;
            } else {
                QVERIFY(c.duration <= kSecond);
            }
        }
        auto choices = choicesFor(t, {"long"});
        choices.sound = true;
        Project q = projectWith({video("long", 60 * kSecond)});
        ops::addTemplate(q, t, choices);
        QVERIFY(!mainTrack(q).clips[0].muted);
        QVERIFY(q.tracks.last().clips[0].duck);
    }

    void choices()
    {
        const auto& t = *videoTemplate("top-three");
        const auto length = [&](double pace) {
            Project p = projectWith({picture("a")});
            auto c = choicesFor(t, {"a"});
            c.pace = pace;
            ops::addTemplate(p, t, c);
            return double(p.duration());
        };
        QVERIFY(std::abs(length(2) / length(1) - 2) < 0.02);

        // Without words, stickers and music there are only pictures.
        Project p = projectWith({picture("a")});
        auto c = choicesFor(t, {"a"});
        c.words = {"", "  ", "", "", ""};
        c.stickers.clear();
        c.music.clear();
        c.format = {};
        QCOMPARE(ops::addTemplate(p, t, c).size(), t.shots.size());
        QCOMPARE(QSize(p.width, p.height), QSize(1920, 1080));
        QCOMPARE(p.tracks.size(), 2);

        // Nothing to show: nothing happens.
        const Project before = p;
        c.format = t.format;
        c.media = {"music", "gone"};
        QVERIFY(ops::addTemplate(p, t, c).isEmpty());
        p.assets[0].missing = true;
        c.media = {"a"};
        QVERIFY(ops::addTemplate(p, t, c).isEmpty());
        p.assets[0].missing = false;
        QVERIFY(p == before);
    }

    void afterWhatIsThere()
    {
        const auto& t = *videoTemplate("merry-christmas");
        Project p = projectWith({picture("a"), video("v", 5 * kSecond)});
        ops::addClipAt(p, ops::makeAssetClip(p, *p.asset("v")), 0);
        const Clip first = mainTrack(p).clips[0];
        auto c = choicesFor(t, {"a"});
        c.format = {};
        const auto added = ops::addTemplate(p, t, c);
        checkTracks(p);
        QCOMPARE(mainTrack(p).clips[0].start, first.start);
        QCOMPARE(mainTrack(p).clips[0].duration, first.duration);
        for (const auto& id : added) QVERIFY(p.clip(id)->start >= first.end());

        // Locked and hidden tracks are left alone, and words are still over the pictures.
        Project q = projectWith({picture("a")});
        q.tracks[0].locked = true;
        q.tracks[1].muted = true;
        ops::addTemplate(q, t, c);
        QVERIFY(q.trackCount(TrackKind::Video) >= 3 && q.trackCount(TrackKind::Audio) == 2);
        int pictures = -1;
        for (int i = 0; i < q.tracks.size(); ++i) {
            if (q.tracks[i].locked || q.tracks[i].muted) QVERIFY(q.tracks[i].clips.isEmpty());
            for (const auto& clip : q.tracks[i].clips)
                if (clip.assetId == "a") pictures = i;
        }
        for (const auto& track : q.tracks)
            for (const auto& clip : track.clips)
                if (clip.type == ClipType::Text) QVERIFY(q.trackIndexOfClip(clip.id) < pictures);
    }

    void shortMusicStartsAgain()
    {
        const auto& t = *videoTemplate("quiet-nature");
        Project p = projectWith({picture("a")});
        for (auto& a : p.assets)
            if (a.id == "music") a.duration = 10 * kSecond;
        ops::addTemplate(p, t, choicesFor(t, {"a"}));
        const auto& clips = p.tracks.last().clips;
        QCOMPARE(clips.size(), 3);
        QCOMPARE(clips.last().end(), p.duration());
        QVERIFY(clips.last().fadeOut > 0 && clips.first().fadeOut == 0);
    }

    void previews()
    {
        // For looking at too: set FRAMEWRIGHT_TEMPLATE_SHEET to a folder to get pictures of all templates.
        const QString out = qEnvironmentVariable("FRAMEWRIGHT_TEMPLATE_SHEET");
        const auto sticker = [](const QString& id) { return StickerLibrary::render(*StickerLibrary::find(id), 320); };
        QStringList ids;
        QList<TemplatePreviews> all;
        TemplatePreviews::render(out.isEmpty() ? 96 : 320, sticker, [&](const TemplatePreviews& one) {
            ids.append(one.id);
            all.append(one);
            return one.frames.size() == TemplatePreviews::kFrames;
        });
        QCOMPARE(ids.size(), videoTemplates().size());
        for (int i = 0; i < ids.size(); ++i) {
            QCOMPARE(ids[i], videoTemplates()[i].id);
            QCOMPARE(all[i].frames[0].width() > all[i].frames[0].height(), videoTemplates()[i].format.width() > videoTemplates()[i].format.height());
            QVERIFY(all[i].frames[4] != all[i].frames[24]);
        }
        int made = 0;
        TemplatePreviews::render(96, sticker, [&](const TemplatePreviews&) { return ++made < 2; });
        QCOMPARE(made, 2);
        if (out.isEmpty()) return;
        constexpr int kColumns = 8, kRows = 5;
        for (int first = 0; first < all.size(); first += kRows) {
            QImage sheet(kColumns * 244, kRows * 262, QImage::Format_RGB32);
            sheet.fill(QColor(0x22, 0x24, 0x28));
            QPainter p(&sheet);
            p.setRenderHint(QPainter::SmoothPixmapTransform);
            p.setPen(Qt::white);
            for (int i = 0; i < kRows && first + i < all.size(); ++i)
                for (int f = 0; f < kColumns; ++f) {
                    const QImage img = all[first + i].frames[1 + f * 46 / (kColumns - 1)].scaled(240, 240, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                    p.drawImage(f * 244, i * 262, img);
                    if (!f) p.drawText(4, i * 262 + 254, all[first + i].id);
                }
            p.end();
            QVERIFY(sheet.save(QStringLiteral("%1/templates-%2.png").arg(out).arg(first / kRows + 1)));
        }
    }
};

QTEST_MAIN(TestTemplates)
#include "test_templates.moc"
