#include "core/ProjectFile.h"
#include "media/MediaProbe.h"
#include "render/Compositor.h"
#include "render/EffectPreviews.h"
#include "timeline/EditOps.h"

#include <QElapsedTimer>
#include <QPainter>
#include <QSet>
#include <QTest>

using namespace fw;

namespace {

double difference(const QImage& a, const QImage& b)
{
    const QImage x = a.convertToFormat(QImage::Format_RGB32), y = b.convertToFormat(QImage::Format_RGB32);
    if (x.size() != y.size() || x.isNull()) return 1e9;
    double sum = 0;
    for (int j = 0; j < x.height(); ++j)
        for (int i = 0; i < x.width(); ++i) {
            const QRgb p = x.pixel(i, j), q = y.pixel(i, j);
            sum += std::abs(qRed(p) - qRed(q)) + std::abs(qGreen(p) - qGreen(q)) + std::abs(qBlue(p) - qBlue(q));
        }
    return sum / (3.0 * x.width() * x.height());
}

} // namespace

class TestEffects : public QObject {
    Q_OBJECT

    std::unique_ptr<Compositor> m_compositor;
    QImage m_scene;

    [[nodiscard]] QImage render(const Project& p, TimeUs t, QSize size = {640, 360}) const
    {
        const auto target = RenderTarget::create(m_compositor->device().device.Get(), size.width(), size.height());
        m_compositor->render(p, t, target);
        return target.toImage(m_compositor->device().context.Get());
    }
    /// One file on the timeline.
    [[nodiscard]] static Project projectWith(const char* file)
    {
        Project p = Project::create();
        auto found = MediaProbe::probe(qEnvironmentVariable("FRAMEWRIGHT_TEST_MEDIA") + '/' + file);
        if (!found.ok) qFatal("%s", qPrintable(found.error));
        found.asset.id = newId();
        p.assets.append(found.asset);
        const Clip c = ops::makeAssetClip(p, found.asset);
        ops::addClipAt(p, c, 0);
        return p;
    }

private slots:
    void initTestCase()
    {
        QString error;
        auto device = D3DDevice::create(&error);
        QVERIFY2(device, qPrintable(error));
        m_compositor = Compositor::create(std::move(device), &error);
        QVERIFY2(m_compositor, qPrintable(error));
        Compositor::prepareEffects();
        m_scene = EffectPreviews::scene({640, 360});
    }

    void everyEffect_data()
    {
        QTest::addColumn<int>("index");
        for (int i = 0; i < effectInfos().size(); ++i) QTest::newRow(qPrintable(effectInfos()[i].id)) << i;
    }
    void everyEffect()
    {
        QFETCH(int, index);
        const auto& info = effectInfos()[index];
        const auto frame = [&](double amount, double t) { return m_compositor->effectFrame({.type = info.type, .amount = amount}, t, m_scene); };
        const QImage usual = frame(info.amount, 1.23);
        QVERIFY(!usual.isNull());
        // Seen, but without losing the picture.
        double change = 0, range = 0, motion = 0;
        for (const double t : {0.4, 1.02, 1.23, 1.9}) {
            change = std::max(change, difference(frame(info.amount, t), m_scene));
            range = std::max(range, difference(frame(1, t), frame(0, t)));
            motion = std::max(motion, difference(frame(info.amount, t), usual));
        }
        QVERIFY2(change > 3 && change < 110, qPrintable(QString::number(change)));
        QVERIFY2(range > 3, qPrintable(QString::number(range)));
        QVERIFY2(motion > 2, qPrintable(QString::number(motion)));
        // Nothing is left of it at its lowest, except where the slider sets the speed.
        if (info.amountName != "Speed")
            for (const double t : {0.4, 1.23, 1.9}) QVERIFY2(difference(frame(0, t), m_scene) < 1, qPrintable(QString::number(difference(frame(0, t), m_scene))));
        QCOMPARE(frame(info.amount, 1.23), usual); // time is the only thing that changes it
        // The same in a small preview and in a large export.
        const QSize size(480, 270);
        for (const double t : {0.8, 1.23}) {
            const auto at = [&](int scale) { return m_compositor->effectFrame({.type = info.type, .amount = info.amount}, t, EffectPreviews::scene(size * scale)).scaled(QSize(96, 54), Qt::IgnoreAspectRatio, Qt::SmoothTransformation); };
            const double sizes = difference(at(1), at(4));
            QVERIFY2(sizes < 5, qPrintable(QString::number(sizes)));
        }
    }

    void roundsBeginAndEndWithThePicture()
    {
        const double page = effectInfo(EffectType::NextPage)->amount, rocket = effectInfo(EffectType::RocketAscent)->amount;
        for (const double t : {0.0, 0.2, 2.4, 2.5}) QVERIFY2(difference(m_compositor->effectFrame({.type = EffectType::NextPage, .amount = page}, t, m_scene), m_scene) < 0.6, qPrintable(QString::number(t)));
        for (const double t : {0.0, 2.45, 2.5}) QVERIFY2(difference(m_compositor->effectFrame({.type = EffectType::RocketAscent, .amount = rocket}, t, m_scene), m_scene) < 2, qPrintable(QString::number(t)));
    }

    void neverFlashesTooFast()
    {
        // More than three flashes a second can trigger seizures; see WCAG 2.3.1. Bright to dark and back by a tenth is one.
        for (const auto& info : effectInfos()) {
            double low = 1, high = 0;
            int turns = 0, direction = 0;
            for (int i = 0; i < 120; ++i) {
                const QImage img = m_compositor->effectFrame({.type = info.type, .amount = 1}, i / 30.0, m_scene).scaled(1, 1, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
                const double v = qGray(img.pixel(0, 0)) / 255.0;
                low = std::min(low, v);
                high = std::max(high, v);
                if (direction <= 0 && v > low + 0.1) { ++turns; direction = 1; high = v; }
                if (direction >= 0 && v < high - 0.1) { ++turns; direction = -1; low = v; }
            }
            QVERIFY2(turns / 2 <= 3 * 4, qPrintable(QStringLiteral("%1: %2 changes in 4 s").arg(info.name).arg(turns)));
        }
    }

    void noLineThroughTheMiddle()
    {
        // With an odd size there are pixels exactly in the middle, where sums such as atan2(0, 0) have no result and come out black.
        QImage grey(201, 113, QImage::Format_RGB32);
        grey.fill(QColor(180, 180, 180));
        for (const auto& info : effectInfos()) {
            for (const double t : {0.4, 1.23, 1.9}) {
                const QImage out = m_compositor->effectFrame({.type = info.type, .amount = info.amount}, t, grey).convertToFormat(QImage::Format_RGB32);
                QCOMPARE(out.size(), grey.size());
                const auto hole = [&](QPoint at, QPoint next) { return qGray(out.pixel(at)) == 0 && qGray(out.pixel(at + next)) > 25 && qGray(out.pixel(at - next)) > 25; };
                int down = 0, across = 0;
                for (int y = 0; y < out.height(); ++y) down += hole({out.width() / 2, y}, {1, 0});
                for (int x = 0; x < out.width(); ++x) across += hole({x, out.height() / 2}, {0, 1});
                QVERIFY2(down < 6 && across < 6, qPrintable(QStringLiteral("%1 at %2 s: %3 black pixels down, %4 across").arg(info.name).arg(t).arg(down).arg(across)));
            }
        }
    }

    void transparencyIsKept()
    {
        QImage half(200, 200, QImage::Format_ARGB32_Premultiplied);
        half.fill(Qt::transparent);
        QPainter(&half).fillRect(60, 60, 80, 80, QColor(200, 80, 40));
        for (const auto& info : effectInfos()) {
            const QImage out = m_compositor->effectFrame({.type = info.type, .amount = info.amount}, 1.23, half);
            QCOMPARE(out.size(), half.size());
            for (int y = 0; y < 200; ++y)
                for (int x = 0; x < 200; ++x) {
                    const QRgb c = reinterpret_cast<const QRgb*>(out.constScanLine(y))[x];
                    if (std::max({qRed(c), qGreen(c), qBlue(c)}) > qAlpha(c)) QFAIL(qPrintable(QStringLiteral("%1: brighter than its opacity at %2, %3").arg(info.name).arg(x).arg(y)));
                }
            // Hearts and lights are on the sticker, not on the empty space around it.
            if (info.category != "Movement") QVERIFY2(qAlpha(out.pixel(2, 2)) < 4, qPrintable(info.name));
        }
    }

    void onAClip()
    {
        Project p = projectWith("pattern_1080p.mp4");
        const QString id = p.tracks[0].clips[0].id;
        const QImage before = render(p, 2 * kSecond);
        const Effect hearts{.type = EffectType::HeartDrift, .amount = effectInfo(EffectType::HeartDrift)->amount};
        const QString effect = ops::addEffect(p, 0, EffectType::HeartDrift, kSecond, 2 * kSecond);
        QVERIFY(!effect.isEmpty());
        // While it lasts, counted from its own beginning, and not before or after.
        const QImage with = render(p, 2 * kSecond);
        QVERIFY(difference(with, before) > 3);
        QVERIFY(difference(with, m_compositor->effectFrame(hearts, 1, before)) < 1);
        Project without = p;
        QVERIFY(ops::removeBlock(without, effect));
        for (const TimeUs t : {TimeUs(0), kSecond - 40000, 3 * kSecond, 5 * kSecond}) QCOMPARE(render(p, t), render(without, t));
        for (const TimeUs t : {kSecond, 3 * kSecond - 40000}) QVERIFY(difference(render(p, t), render(without, t)) > 3);
        // It goes along when the clip moves.
        QVERIFY(ops::moveClips(p, {id}, 7 * kSecond, 0));
        QVERIFY(difference(render(p, 9 * kSecond), with) < 0.1);
        QVERIFY(ops::moveClips(p, {id}, -7 * kSecond, 0));
        // An effect of no strength changes nothing, so the way through it loses nothing.
        QVERIFY(ops::setEffectAmount(p, effect, 0));
        QVERIFY(difference(render(p, 2 * kSecond), before) < 0.6);
        // Position, size and opacity work as without effects.
        auto& c = *p.clip(id);
        c.scale = 0.5;
        c.posX = 0.2;
        c.rotation = 20;
        c.opacity = 0.6;
        const QImage placed = render(p, 2 * kSecond);
        c.effects.clear();
        QVERIFY2(difference(render(p, 2 * kSecond), placed) < 1.2, qPrintable(QString::number(difference(render(p, 2 * kSecond), placed))));
    }

    void overACutAndATransition()
    {
        Project p = projectWith("red.mp4");
        p.tracks[0].clips[0].duration = 2 * kSecond;
        const auto blue = MediaProbe::probe(qEnvironmentVariable("FRAMEWRIGHT_TEST_MEDIA") + "/blue_1000hz.mp4");
        QVERIFY(blue.ok);
        p.assets.append(blue.asset);
        p.assets.last().id = newId();
        const QString second = ops::insertClip(p, ops::makeAssetClip(p, p.assets.last()), 0, 2 * kSecond);
        QCOMPARE(p.clip(second)->start, 2 * kSecond);
        QVERIFY(!ops::addTransitionAtCut(p, second, TransitionType::PushLeft).isEmpty());
        const Project plain = p;
        const QString id = ops::addEffect(p, 0, EffectType::HeartDrift, kSecond, 2 * kSecond);
        QCOMPARE(p.block(id).start, kSecond);
        QCOMPARE(p.block(id).duration, 2 * kSecond);
        // On the first clip, on both during the transition, and on the second.
        for (const TimeUs t : {kSecond * 3 / 2, 2 * kSecond + kSecond / 4, 2 * kSecond + kSecond * 3 / 4}) QVERIFY2(difference(render(p, t), render(plain, t)) > 3, qPrintable(QString::number(t)));
        for (const TimeUs t : {kSecond / 2, 3 * kSecond + 40000}) QCOMPARE(render(p, t), render(plain, t));
    }

    void onRotatedAndTransparentMedia()
    {
        for (const char* file : {"rotated.mp4", "alpha.png"}) {
            Project p = projectWith(file);
            const QImage before = render(p, 0);
            QVERIFY(ops::setEffectAmount(p, ops::addEffect(p, 0, EffectType::HeartDrift, 0), 0));
            const double d = difference(render(p, 0), before);
            QVERIFY2(d < 1, qPrintable(QStringLiteral("%1: %2").arg(file).arg(d)));
        }
    }

    void missingMediaStaysReadable()
    {
        Project p = projectWith("green.png");
        p.assets[0].path = "Z:/gone.png";
        p.assets[0].missing = true;
        const QImage before = render(p, 0);
        QVERIFY(!ops::addEffect(p, 0, EffectType::BokehFlash, 0).isEmpty());
        QCOMPARE(render(p, 0), before);
    }

    void speed()
    {
        // Not a limit to be proud of, but enough to notice an effect that would make playback stop and go.
        Project p = projectWith("green.png");
        for (const auto& info : effectInfos()) {
            p.tracks[0].clips[0].effects.clear();
            QVERIFY(ops::setEffectAmount(p, ops::addEffect(p, 0, info.type, 0), 1));
            (void)render(p, 0, {1280, 720});
            QElapsedTimer clock;
            clock.start();
            for (int i = 0; i < 5; ++i) (void)render(p, i * 33000, {1280, 720});
            const double ms = double(clock.nsecsElapsed()) / 5e6;
            if (ms > 20) qInfo("%s: %.1f ms", qPrintable(info.name), ms);
            if (!m_compositor->device().software) QVERIFY2(ms < 100, qPrintable(QStringLiteral("%1: %2 ms").arg(info.name).arg(ms)));
        }
    }

    void previews()
    {
        QList<EffectType> types;
        EffectPreviews::render({160, 90}, [&](const EffectPreviews& one) {
            types.append(one.type);
            return one.frames.size() == EffectPreviews::kFrames && one.frames[0].size() == QSize(160, 90);
        });
        QCOMPARE(types.size(), effectInfos().size());
        for (int i = 0; i < types.size(); ++i) QCOMPARE(types[i], effectInfos()[i].type);
        // It stops when nobody wants any more.
        int made = 0;
        EffectPreviews::render({160, 90}, [&](const EffectPreviews&) { return ++made < 3; });
        QCOMPARE(made, 3);
    }

    void contactSheet()
    {
        // For looking at: all effects, if asked for, also on an upright picture (FRAMEWRIGHT_EFFECT_UPRIGHT).
        const QString out = qEnvironmentVariable("FRAMEWRIGHT_EFFECT_SHEET");
        if (out.isEmpty()) QSKIP("Set FRAMEWRIGHT_EFFECT_SHEET to a folder to get pictures of all effects.");
        const QImage photo(qEnvironmentVariable("FRAMEWRIGHT_EFFECT_PHOTO"));
        const QImage picture = photo.isNull() ? EffectPreviews::scene({1280, 720}) : photo.scaled(1280, 720, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation).copy(0, 0, 1280, 720);
        const QImage shown = qEnvironmentVariableIsSet("FRAMEWRIGHT_EFFECT_UPRIGHT") ? picture.copy(440, 0, 405, 720) : picture;
        constexpr int kColumns = 6, kPerSheet = 4;
        for (int first = 0; first < effectInfos().size(); first += kPerSheet) {
            QImage sheet(kColumns * 324, kPerSheet * 205, QImage::Format_RGB32);
            sheet.fill(QColor(0x22, 0x24, 0x28));
            QPainter p(&sheet);
            p.setPen(Qt::white);
            for (int i = 0; i < kPerSheet && first + i < effectInfos().size(); ++i) {
                const auto& info = effectInfos()[first + i];
                for (int f = 0; f < kColumns; ++f) {
                    const double t = 0.35 + 0.32 * f;
                    const QPoint at(f * 324, i * 205);
                    p.drawImage(at, m_compositor->effectFrame({.type = info.type, .amount = info.amount}, t, shown).scaled(320, 180, Qt::KeepAspectRatio, Qt::SmoothTransformation));
                    p.drawText(at + QPoint(4, 196), QStringLiteral("%1, %2 s").arg(info.name).arg(t));
                }
            }
            p.end();
            QVERIFY(sheet.save(QStringLiteral("%1/effects-%2.png").arg(out).arg(first / kPerSheet + 1)));
        }
    }
};

QTEST_MAIN(TestEffects)
#include "test_effects.moc"
