#include "core/Keyframes.h"
#include "media/MediaProbe.h"
#include "media/ProxyService.h"
#include "preview/PlaybackEngine.h"
#include "render/AudioMixer.h"
#include "render/ClipLayout.h"
#include "render/ColorTable.h"
#include "render/Compositor.h"
#include "render/Equalizer.h"
#include "timeline/EditOps.h"

#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QPainter>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QWindow>
#include <random>

#include <windows.h>

using namespace fw;

static QString media(const char* name) { return qEnvironmentVariable("FRAMEWRIGHT_TEST_MEDIA") + "/" + name; }

static MediaAsset import(Project& p, const char* name)
{
    auto r = MediaProbe::probe(media(name));
    if (!r.ok) qFatal("%s: %s", name, qPrintable(r.error));
    r.asset.id = newId();
    p.assets.append(r.asset);
    return r.asset;
}

static bool isColour(QRgb c, int r, int g, int b, int tol = 8)
{
    const bool ok = std::abs(qRed(c) - r) <= tol && std::abs(qGreen(c) - g) <= tol && std::abs(qBlue(c) - b) <= tol;
    if (!ok) qWarning("got %d,%d,%d wanted %d,%d,%d", qRed(c), qGreen(c), qBlue(c), r, g, b);
    return ok;
}

/// 16-bit mono sound at 48 kHz.
static void writeWav(const QString& path, const std::vector<float>& samples)
{
    QByteArray data;
    const auto put = [&](auto v) { data.append(reinterpret_cast<const char*>(&v), sizeof v); };
    const auto bytes = quint32(samples.size() * 2);
    data.append("RIFF");
    put(quint32(36 + bytes));
    data.append("WAVEfmt ");
    put(quint32(16)), put(quint16(1)), put(quint16(1)), put(quint32(48000)), put(quint32(96000)), put(quint16(2)), put(quint16(16));
    data.append("data");
    put(bytes);
    for (const float s : samples) put(qint16(std::lround(std::clamp(s, -1.0f, 1.0f) * 32767)));
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size()) qFatal("Could not write %s", qPrintable(path));
}

/// Average over all channels of all pixels.
static double difference(const QImage& u, const QImage& v)
{
    double sum = 0;
    for (int y = 0; y < u.height(); ++y)
        for (int x = 0; x < u.width(); ++x) {
            const QRgb p = u.pixel(x, y), q = v.pixel(x, y);
            sum += std::abs(qRed(p) - qRed(q)) + std::abs(qGreen(p) - qGreen(q)) + std::abs(qBlue(p) - qBlue(q));
        }
    return sum / (u.width() * u.height() * 3);
}

class TestEngine : public QObject {
    Q_OBJECT
    std::unique_ptr<Compositor> m_compositor;
    RenderTarget m_target;

    QImage render(const Project& p, TimeUs t)
    {
        m_compositor->render(p, t, m_target);
        return m_target.toImage(m_compositor->device().context.Get());
    }

private slots:
    void initTestCase()
    {
        QString error;
        m_compositor = Compositor::create(D3DDevice::create(&error), &error);
        QVERIFY2(m_compositor != nullptr, qPrintable(error));
        qInfo() << "Adapter:" << m_compositor->device().adapterName;
        m_target = RenderTarget::create(m_compositor->device().device.Get(), 640, 360);
        QVERIFY(m_target);
    }
    void cleanupTestCase()
    {
        m_target = {};
        m_compositor.reset();
    }

    void hardwareDecodingMatchesColours()
    {
        Project p = Project::create();
        const auto red = import(p, "red.mp4");
        auto hw = VideoDecoder::open(red.path, m_compositor->device().device.Get(), nullptr);
        QVERIFY(hw && hw->frameAt(kSecond));
        qInfo() << "Hardware decoding:" << hw->isHardware();
        ops::addClipAt(p, ops::makeAssetClip(p, red), 0);
        QVERIFY(isColour(render(p, kSecond).pixel(320, 180), 0xE0, 0x20, 0x20));
        QVERIFY(isColour(render(p, 100 * kSecond).pixel(320, 180), 0, 0, 0));
    }

    void framesMatchTimeline()
    {
        Project p = Project::create();
        ops::addClipAt(p, ops::makeAssetClip(p, import(p, "counter.mp4")), 0);
        ops::splitClips(p, {}, kSecond);
        ops::deleteClips(p, {p.tracks[0].clips[0].id}, true); // timeline 0 now shows source 1 s
        for (const int n : {0, 5, 6, 59, 20}) {
            const auto grey = [](int y) { return int(std::lround((y - 16) * 255.0 / 219)); };
            const int l = grey(20 + 7 * (n % 30)), r = grey(20 + 60 * (1 + n / 30));
            const QImage img = render(p, frameToTime(n, p.fps));
            QVERIFY(isColour(img.pixel(160, 180), l, l, l, 3));
            QVERIFY(isColour(img.pixel(480, 180), r, r, r, 3));
        }
    }

    void layersOpacityAndTransforms()
    {
        Project p = Project::create();
        ops::addClipAt(p, ops::makeAssetClip(p, import(p, "red.mp4")), 0);
        const auto id = ops::insertOnNewTrack(p, ops::makeAssetClip(p, import(p, "green.png")), 0);
        auto* c = p.clip(id);
        c->scale = 0.5; // 400x300 fits to 480x360, halved: 240x180 around the centre
        QImage img = render(p, 0);
        QVERIFY(isColour(img.pixel(320, 180), 0x20, 0xC0, 0x40));
        QVERIFY(isColour(img.pixel(320 - 125, 180), 0xE0, 0x20, 0x20));
        QVERIFY(isColour(img.pixel(320 - 115, 180), 0x20, 0xC0, 0x40));
        c->posX = 0.25;
        c->opacity = 0.5;
        img = render(p, 0);
        QVERIFY(isColour(img.pixel(480, 180), 0x80, 0x70, 0x30));
        QVERIFY(isColour(img.pixel(340, 180), 0xE0, 0x20, 0x20));
        c->opacity = 1;
        c->posX = 0;
        c->rotation = 90;
        img = render(p, 0);
        QVERIFY(isColour(img.pixel(320, 180 - 115), 0x20, 0xC0, 0x40));
        QVERIFY(isColour(img.pixel(320 - 115, 180), 0xE0, 0x20, 0x20));
        c->rotation = 0;
        c->saturation = -1;
        img = render(p, 0);
        QVERIFY(std::abs(qRed(img.pixel(320, 180)) - qGreen(img.pixel(320, 180))) <= 2);
        p.tracks[0].hidden = true;
        QVERIFY(isColour(render(p, 0).pixel(320, 180), 0xE0, 0x20, 0x20));
    }

    void stillPicturesScaleSmoothly()
    {
        QTemporaryDir dir;
        const auto still = [&](Project& p, const QImage& img, const char* name) {
            const QString path = dir.filePath(name);
            if (!img.save(path)) qFatal("save");
            auto r = MediaProbe::probe(path);
            r.asset.id = newId();
            p.assets.append(r.asset);
            return r.asset;
        };
        // Fine black and white lines, much finer than the output: grey all over, not a pattern of its own.
        QImage lines(3000, 1500, QImage::Format_RGB32);
        for (int y = 0; y < lines.height(); ++y)
            for (int x = 0; x < lines.width(); ++x) lines.setPixel(x, y, x / 2 % 2 ? 0xffffffff : 0xff000000);
        Project p = Project::create();
        ops::addClipAt(p, ops::makeAssetClip(p, still(p, lines, "lines.png")), 0);
        p.tracks[0].clips[0].scale = 0.5;
        QImage img = render(p, 0);
        for (int x = 200; x < 440; ++x) QVERIFY2(std::abs(qGreen(img.pixel(x, 180)) - 128) < 20, qPrintable(QStringLiteral("%1: %2").arg(x).arg(qGreen(img.pixel(x, 180)))));

        // A white disc on transparency over white: its edge must not show the black behind transparent pixels.
        QImage disc(1000, 1000, QImage::Format_ARGB32);
        disc.fill(Qt::transparent);
        {
            QPainter q(&disc);
            q.setRenderHint(QPainter::Antialiasing);
            q.setPen(Qt::NoPen);
            q.setBrush(Qt::white);
            q.drawEllipse(100, 100, 800, 800);
        }
        QImage white(640, 360, QImage::Format_RGB32);
        white.fill(Qt::white);
        p = Project::create();
        ops::addClipAt(p, ops::makeAssetClip(p, still(p, white, "white.png")), 0);
        const auto id = ops::insertOnNewTrack(p, ops::makeAssetClip(p, still(p, disc, "disc.png")), 0);
        p.clip(id)->scale = 0.37;
        img = render(p, 0);
        int darkest = 255;
        for (int y = 0; y < img.height(); ++y)
            for (int x = 0; x < img.width(); ++x) darkest = std::min(darkest, qGreen(img.pixel(x, y)));
        QVERIFY2(darkest >= 252, qPrintable(QString::number(darkest)));
    }

    void rotatedSourceIsUpright()
    {
        Project p = Project::create();
        ops::addClipAt(p, ops::makeAssetClip(p, import(p, "rotated.mp4")), 0);
        const QImage img = render(p, 0);
        QVERIFY(isColour(img.pixel(320, 10), 0xE0, 0x20, 0x20)); // portrait, pillarboxed
        QVERIFY(isColour(img.pixel(100, 180), 0, 0, 0));
    }

    void transitions_data()
    {
        QTest::addColumn<int>("type");
        for (int i = 1; i < kTransitionCount; ++i) QTest::newRow(qPrintable(transitionName(TransitionType(i)))) << i;
    }
    void transitions()
    {
        QFETCH(int, type);
        Project p = Project::create();
        ops::addClipAt(p, ops::makeAssetClip(p, import(p, "red.mp4")), 0);
        const auto id = ops::addClipAt(p, ops::makeAssetClip(p, import(p, "blue_1000hz.mp4")), 0);
        const TimeUs cut = p.clip(id)->start;
        QVERIFY(!ops::addTransition(p, 0, TransitionType(type), cut, kSecond).isEmpty());
        QVERIFY(isColour(render(p, cut - 50000).pixel(320, 180), 0xE0, 0x20, 0x20));
        QVERIFY(isColour(render(p, cut + kSecond).pixel(320, 180), 0x20, 0x40, 0xE0));
        const QImage mid = render(p, cut + kSecond / 2);
        const QRgb l = mid.pixel(20, 180), c = mid.pixel(320, 180), r = mid.pixel(620, 180);
        const auto red = [](QRgb v) { return isColour(v, 0xE0, 0x20, 0x20, 10); };
        const auto blue = [](QRgb v) { return isColour(v, 0x20, 0x40, 0xE0, 10); };
        switch (TransitionType(type)) {
        case TransitionType::Dissolve: QVERIFY(isColour(c, 0x80, 0x30, 0x80, 12)); break;
        case TransitionType::FadeBlack: QVERIFY(isColour(c, 0, 0, 0, 14)); break;
        case TransitionType::WipeLeft:
        case TransitionType::PushLeft:
            QVERIFY(isColour(l, 0xE0, 0x20, 0x20));
            QVERIFY(isColour(r, 0x20, 0x40, 0xE0));
            break;
        case TransitionType::Spin:
        case TransitionType::Zoom: QVERIFY(qRed(c) > 0x30 && qRed(c) < 0xD0); break;
        case TransitionType::Iris:
            QVERIFY(isColour(c, 0x20, 0x40, 0xE0));
            QVERIFY(isColour(l, 0xE0, 0x20, 0x20));
            break;
        case TransitionType::FadeWhite:
        case TransitionType::Flash: QVERIFY(isColour(c, 255, 255, 255, 16)); break;
        case TransitionType::Blur:
        case TransitionType::Pixelate:
        case TransitionType::Ripple: QVERIFY(isColour(c, 0x80, 0x30, 0x80, 30)); break;
        case TransitionType::WipeRight:
        case TransitionType::PushRight:
            QVERIFY(blue(l) && red(r));
            break;
        case TransitionType::Cover:
        case TransitionType::Reveal:
        case TransitionType::WhipPan:
            QVERIFY(red(l) && blue(r));
            break;
        case TransitionType::WipeUp:
        case TransitionType::PushUp: QVERIFY(red(mid.pixel(320, 20)) && blue(mid.pixel(320, 340))); break;
        case TransitionType::WipeDown:
        case TransitionType::PushDown: QVERIFY(blue(mid.pixel(320, 20)) && red(mid.pixel(320, 340))); break;
        case TransitionType::WipeDiagonal: QVERIFY(blue(mid.pixel(20, 20)) && red(mid.pixel(620, 340))); break;
        case TransitionType::Clock: QVERIFY(blue(r) && red(l)); break;
        case TransitionType::Blinds: QVERIFY(blue(mid.pixel(320, 185)) && red(mid.pixel(320, 215))); break;
        case TransitionType::Split:
        case TransitionType::Diamond: QVERIFY(blue(c) && red(l) && red(r)); break;
        case TransitionType::Checker:
        case TransitionType::Glitch: {
            int reds = 0, blues = 0;
            for (int y = 0; y < mid.height(); y += 4)
                for (int x = 0; x < mid.width(); x += 4) red(mid.pixel(x, y)) ? ++reds : blue(mid.pixel(x, y)) ? ++blues : 0;
            QVERIFY(reds > 500 && blues > 500);
            break;
        }
        default: QFAIL("untested transition");
        }
    }

    void transitionsAtAnyTime()
    {
        Project p = Project::create();
        ops::addClipAt(p, ops::makeAssetClip(p, import(p, "red.mp4")), 0);
        const auto id = ops::addClipAt(p, ops::makeAssetClip(p, import(p, "blue_1000hz.mp4")), 0);
        const TimeUs cut = p.clip(id)->start, end = p.clip(id)->end();
        const auto centre = [&](TimeUs t) { return render(p, t).pixel(320, 180); };
        const auto tr = ops::addTransition(p, 0, TransitionType::Dissolve, cut - kSecond / 2, kSecond);
        // Centred on the cut: the next clip already shows before it.
        QVERIFY(isColour(centre(cut - kSecond / 2 - 40000), 0xE0, 0x20, 0x20));
        QVERIFY(isColour(centre(cut - kSecond / 4), 0xB0, 0x28, 0x50, 14));
        QVERIFY(isColour(centre(cut + kSecond / 4), 0x50, 0x38, 0xB0, 14));
        QVERIFY(isColour(centre(cut + kSecond / 2), 0x20, 0x40, 0xE0));
        // Inside one clip, as an effect.
        ops::setTransitionType(p, tr, TransitionType::FadeBlack);
        ops::moveBlock(p, tr, kSecond);
        QVERIFY(isColour(centre(kSecond + kSecond / 2), 0, 0, 0, 16));
        QVERIFY(isColour(centre(2 * kSecond), 0xE0, 0x20, 0x20));
        QVERIFY(isColour(centre(cut), 0x20, 0x40, 0xE0));
        // At the end of the last clip, going out to nothing.
        ops::setTransitionType(p, tr, TransitionType::Dissolve);
        ops::moveBlock(p, tr, end);
        QVERIFY(isColour(centre(end - kSecond), 0x20, 0x40, 0xE0, 10));
        QVERIFY(isColour(centre(end - kSecond / 2), 0x10, 0x20, 0x70, 14));
    }

    void soundFollowsTransitions()
    {
        // The tone clip after a silent one: heard early when the transition starts before the cut, if its file has sound to give.
        Project p = Project::create();
        ops::addClipAt(p, ops::makeAssetClip(p, import(p, "red.mp4")), 0);
        Clip tone = ops::makeAssetClip(p, import(p, "blue_1000hz.mp4"));
        tone.sourceIn = kSecond;
        tone.duration = 2 * kSecond;
        const auto id = ops::addClipAt(p, tone, 0);
        const TimeUs cut = p.clip(id)->start;
        AudioMixer mixer;
        const auto level = [&](TimeUs t) {
            std::vector<float> buf(4800 * kAudioChannels);
            mixer.mix(p, timeToSample(t), 4800, buf.data());
            float peak = 0;
            for (const float v : buf) peak = std::max(peak, std::abs(v));
            return peak;
        };
        const float full = level(cut + kSecond);
        QVERIFY(full > 0.05f);
        QVERIFY(level(cut - 200000) < 0.001f);
        const auto tr = ops::addTransition(p, 0, TransitionType::Dissolve, cut - kSecond / 2, kSecond);
        QVERIFY(level(cut - 400000) > 0.1f * full && level(cut - 400000) < 0.6f * full);
        QVERIFY(level(cut + 550000) > 0.9f * full);
        // In the middle of a clip it leaves the sound alone; at the end it fades it out.
        ops::moveBlock(p, tr, cut + 600000);
        QVERIFY(level(cut + kSecond) > 0.9f * full);
        ops::moveBlock(p, tr, cut + 5 * kSecond);
        QVERIFY(level(cut + 1900000) < 0.3f * full);
    }

    /// No effect may jump at its ends: it has to begin on exactly the old picture and finish on exactly the new one.
    void transitionsStartAndEndCleanly_data() { transitions_data(); }
    void transitionsStartAndEndCleanly()
    {
        QFETCH(int, type);
        QImage a(320, 180, QImage::Format_RGB32), b(320, 180, QImage::Format_RGB32);
        for (int y = 0; y < 180; ++y)
            for (int x = 0; x < 320; ++x) {
                a.setPixel(x, y, qRgb(x * 255 / 319, y * 255 / 179, (x / 20 + y / 20) % 2 * 200));
                b.setPixel(x, y, qRgb((x / 30) % 2 * 220, 255 - x * 255 / 319, y * 255 / 179));
            }
        const auto t = TransitionType(type);
        QVERIFY2(difference(m_compositor->transitionFrame(t, 0, a, b), a) < 0.5, "start");
        QVERIFY2(difference(m_compositor->transitionFrame(t, 1, a, b), b) < 0.5, "end");
        const QImage mid = m_compositor->transitionFrame(t, 0.5, a, b);
        QVERIFY(difference(mid, a) > 5 && difference(mid, b) > 5);
    }

    void croppingCutsTheRightSides()
    {
        // Quarters: red, green over blue, white. Also as a file stored rotated, where top left is another corner.
        QTemporaryDir dir;
        QImage img(320, 180, QImage::Format_RGB32);
        for (int y = 0; y < 180; ++y)
            for (int x = 0; x < 320; ++x) img.setPixel(x, y, y < 90 ? (x < 160 ? qRgb(220, 0, 0) : qRgb(0, 220, 0)) : (x < 160 ? qRgb(0, 0, 220) : qRgb(220, 220, 220)));
        QVERIFY(img.save(dir.filePath("quarters.png")));
        auto a = MediaProbe::probe(dir.filePath("quarters.png")).asset;
        a.id = newId();
        Project p = Project::create();
        p.assets.append(a);
        const auto id = ops::addClipAt(p, ops::makeAssetClip(p, a), 0);
        auto& c = *p.clip(id);
        c.cropLeft = 0.25;
        c.cropBottom = 0.5;
        QImage out = render(p, 0);
        QVERIFY(isColour(out.pixel(150, 90), 0, 0, 0)); // cut off
        QVERIFY(isColour(out.pixel(170, 90), 220, 0, 0)); // the rest is where it was
        QVERIFY(isColour(out.pixel(330, 170), 0, 220, 0));
        QVERIFY(isColour(out.pixel(330, 190), 0, 0, 0));
        // With an effect the same part is seen.
        QVERIFY(!ops::addEffect(p, 0, EffectType::CameraWiggle, 0).isEmpty());
        QVERIFY(ops::setEffectAmount(p, p.clip(id)->effects[0].id, 0));
        QVERIFY(difference(render(p, 0), out) < 1.0);
        p.clip(id)->effects.clear();
        // Fill: what is left covers the canvas, even if it is turned.
        auto& k = *p.clip(id);
        k.cropLeft = 0.5;
        fitToCanvas(p, k, true);
        out = render(p, 0);
        for (const QPoint at : {QPoint(2, 2), QPoint(637, 357), QPoint(320, 180)}) QVERIFY(isColour(out.pixel(at), 0, 220, 0));
        k.rotation = 180;
        fitToCanvas(p, k, false);
        out = render(p, 0);
        for (const QPoint at : {QPoint(4, 4), QPoint(635, 355)}) QVERIFY(isColour(out.pixel(at), 0, 220, 0));

        // rotated.mp4 is stored on its side; its left half must be its left half on the screen.
        Project q = Project::create();
        const auto r = ops::addClipAt(q, ops::makeAssetClip(q, import(q, "rotated.mp4")), 0);
        q.clip(r)->cropLeft = 0.5;
        const QRectF seen = clipQuad(q, *q.clip(r), {640, 360}).boundingRect();
        out = render(q, 0);
        QVERIFY(isColour(out.pixel(int(seen.left()) + 3, 180), 224, 32, 32, 12));
        QVERIFY(isColour(out.pixel(int(seen.left()) - 3, 180), 0, 0, 0));
        QVERIFY(isColour(out.pixel(int(seen.right()) + 3, 180), 0, 0, 0));
    }

    void greenScreenShowsWhatIsBelow()
    {
        // A screen, lit on the left and in shadow on the right, with a skin tone, white, black and a blurred edge on it.
        QTemporaryDir dir;
        QImage img(640, 360, QImage::Format_RGB32);
        const auto mixed = [](QRgb a, QRgb b, double k) { return qRgb(int(qRed(a) * (1 - k) + qRed(b) * k), int(qGreen(a) * (1 - k) + qGreen(b) * k), int(qBlue(a) * (1 - k) + qBlue(b) * k)); };
        const QRgb lit = qRgb(20, 180, 60), shade = qRgb(12, 110, 36), skin = qRgb(205, 155, 130);
        for (int y = 0; y < 360; ++y)
            for (int x = 0; x < 640; ++x) img.setPixel(x, y, x < 320 ? lit : shade);
        {
            QPainter p(&img);
            p.fillRect(100, 100, 60, 160, QColor(skin));
            p.fillRect(200, 100, 60, 160, Qt::white);
            p.fillRect(400, 100, 60, 160, Qt::black);
            p.fillRect(500, 100, 60, 160, QColor(mixed(shade, skin, 0.5)));
            p.fillRect(100, 300, 60, 40, QColor(mixed(skin, lit, 0.12))); // green light on skin
        }
        QVERIFY(img.save(dir.filePath("screen.png")));
        QCOMPARE(PlaybackEngine::screenColor(img).hsvHue() / 10, QColor(lit).hsvHue() / 10);
        QVERIFY(!PlaybackEngine::screenColor(QImage(media("green.png")).scaled(64, 64).convertToFormat(QImage::Format_Grayscale8).convertToFormat(QImage::Format_RGB32)).isValid());

        auto a = MediaProbe::probe(dir.filePath("screen.png")).asset;
        a.id = newId();
        Project p = Project::create();
        ops::addClipAt(p, ops::makeAssetClip(p, import(p, "red.mp4")), 0);
        p.assets.append(a);
        const auto id = ops::insertOnNewTrack(p, ops::makeAssetClip(p, a), 0);
        const QImage plain = render(p, 0);
        QVERIFY(isColour(plain.pixel(50, 50), 20, 180, 60));
        p.clip(id)->key = {.on = true, .color = QColor(lit)};
        const QImage out = render(p, 0);
        QVERIFY(isColour(out.pixel(50, 50), 0xE0, 0x20, 0x20)); // the video below
        QVERIFY(isColour(out.pixel(600, 50), 0xE0, 0x20, 0x20)); // also in the shadow
        QVERIFY(isColour(out.pixel(130, 180), 205, 155, 130)); // these stay as they are
        QVERIFY(isColour(out.pixel(230, 180), 255, 255, 255));
        QVERIFY(isColour(out.pixel(430, 180), 0, 0, 0));
        const QRgb edge = out.pixel(530, 180); // partly transparent, and not green
        QVERIFY(edge != plain.pixel(530, 180) && qGreen(edge) <= qRed(edge) + 2);
        const QRgb cleaned = out.pixel(130, 320), dirty = plain.pixel(130, 320);
        QVERIFY(qRed(cleaned) >= qRed(dirty) - 8 && qGreen(cleaned) <= qGreen(dirty));
        // Together with an effect.
        QVERIFY(!ops::addEffect(p, p.trackIndexOfClip(id), EffectType::CameraWiggle, 0).isEmpty());
        QVERIFY(ops::setEffectAmount(p, p.clip(id)->effects[0].id, 0));
        QVERIFY(difference(render(p, 0), out) < 1.5);
        p.clip(id)->effects.clear();
        // White has no colour to go by, but can be chosen too.
        p.clip(id)->key.color = Qt::white;
        QVERIFY(isColour(render(p, 0).pixel(230, 180), 0xE0, 0x20, 0x20));
        QVERIFY(isColour(render(p, 0).pixel(130, 180), 205, 155, 130));

        // In a video, where the colours are stored in another way.
        Project q = Project::create();
        ops::addClipAt(q, ops::makeAssetClip(q, import(q, "green.png")), 0);
        const auto red = ops::insertOnNewTrack(q, ops::makeAssetClip(q, import(q, "red.mp4")), 0);
        const QImage below = [&] { Project only = q; only.tracks.removeAt(0); return render(only, 0); }();
        q.clip(red)->key = {.on = true, .color = QColor(0xE0, 0x20, 0x20)};
        QVERIFY(difference(render(q, 0), below) < 0.5);
    }

    void colourTablesAreRead()
    {
        QString error;
        // Red and blue change places; red is counted fastest.
        QByteArray swap = "TITLE \"Swap\"\r\n# made by hand\r\nLUT_3D_SIZE 2\r\nDOMAIN_MIN 0 0 0\r\nDOMAIN_MAX 1 1 1\r\n\r\n";
        for (int i = 0; i < 8; ++i) swap += QByteArray::number(i >> 2 & 1) + ' ' + QByteArray::number(i >> 1 & 1) + ".0  " + QByteArray::number(i & 1) + "\r\n";
        const auto cube = ColorTable::fromCube(swap, &error);
        QVERIFY2(cube, qPrintable(error));
        const auto c = cube.at({0.9f, 0.5f, 0.2f});
        QVERIFY(std::abs(c[0] - 0.2f) < 1e-5 && std::abs(c[1] - 0.5f) < 1e-5 && std::abs(c[2] - 0.9f) < 1e-5);
        // Curves, and another range.
        const auto invert = ColorTable::fromCube("LUT_1D_SIZE 3\n1 1 1\n0.5 0.5 0.5\n0 0 0", &error);
        QVERIFY(invert && std::abs(invert.at({0.25f, 0, 1})[0] - 0.75f) < 0.01);
        const auto wide = ColorTable::fromCube("LUT_1D_SIZE 2\nDOMAIN_MIN 0 0 0\nDOMAIN_MAX 2 2 2\n0 0 0\n1 1 1\n", &error);
        QVERIFY(wide && std::abs(wide.at({1, 1, 1})[1] - 0.5f) < 0.01);
        for (const char* bad : {"", "hello", "LUT_3D_SIZE 2\n0 0 0\n", "LUT_3D_SIZE 1\n0 0 0", "LUT_3D_SIZE 9999", "0 0 0", "LUT_1D_SIZE 2\n0 0 x\n1 1 1", "LUT_1D_SIZE 2\n0 0 nan\n1 1 1", "LUT_1D_SIZE 2\n0 0 0\n1 1 1\n1 1 1"}) {
            error.clear();
            QVERIFY(!ColorTable::fromCube(bad, &error) && !error.isEmpty());
        }
        for (const auto& info : filterInfos()) QVERIFY2(ColorTable::builtIn(info.id), qPrintable(info.id));

        // The video gets the same colours as the table says.
        QTemporaryDir dir;
        QFile f(dir.filePath("Swap.cube"));
        QVERIFY(f.open(QIODevice::WriteOnly) && f.write(swap) > 0);
        f.close();
        Project p = Project::create();
        const auto id = ops::addClipAt(p, ops::makeAssetClip(p, import(p, "pattern_1080p.mp4")), 0);
        const QImage plain = render(p, 0);
        for (const QString& filter : {QString("tealOrange"), QString("noir"), QString("faded"), f.fileName()}) {
            p.clip(id)->filter = filter;
            p.clip(id)->filterAmount = 1;
            const QImage out = render(p, 0);
            QVERIFY2(difference(out, plain) > 1.5, qPrintable(QStringLiteral("%1: %2").arg(filter).arg(difference(out, plain))));
            QVERIFY(difference(out, ColorTable::load(filter, &error).applied(plain)) < 0.6);
            p.clip(id)->filterAmount = 0;
            QVERIFY(difference(render(p, 0), plain) < 0.01);
        }
        (void)m_compositor->takeErrors();
        p.clip(id)->filterAmount = 1;
        p.clip(id)->filter = dir.filePath("gone.cube");
        QVERIFY(difference(render(p, 0), plain) < 0.01);
        QCOMPARE(m_compositor->takeErrors().size(), 1);
        (void)render(p, 0);
        QVERIFY(m_compositor->takeErrors().isEmpty()); // said once
    }

    void proxiesShowTheSamePictures()
    {
        QTemporaryDir dir;
        const std::atomic<bool> go = false, stop = true;
        int index = 0;
        for (const char* name : {"counter.mp4", "pattern_1080p.mp4", "vp9.webm", "rotated.mp4"}) {
            Project p = Project::create();
            const auto a = import(p, name);
            const auto id = ops::addClipAt(p, ops::makeAssetClip(p, a), 0);
            const QString path = dir.filePath(QStringLiteral("%1.mp4").arg(index++));
            double done = 0;
            const QString error = ProxyService::create(a, path, go, [&](double v) { done = v; });
            QVERIFY2(error.isEmpty(), qPrintable(error));
            QVERIFY(done > 0.9);
            const auto r = MediaProbe::probe(path);
            QVERIFY(r.ok && std::max(r.asset.width, r.asset.height) <= 1280);
            p.assets.last().proxy = path;
            for (const TimeUs t : {TimeUs(0), frameToTime(1, p.fps), frameToTime(17, p.fps), kSecond, a.duration - frameDuration(p.fps)}) {
                p.clip(id)->start = 0;
                m_compositor->setUseProxies(false);
                const QImage original = render(p, t);
                m_compositor->setUseProxies(true);
                const QImage copy = render(p, t);
                m_compositor->setUseProxies(false);
                const double d = difference(original, copy);
                QVERIFY2(d < 4, qPrintable(QStringLiteral("%1 at %2: %3").arg(name).arg(t).arg(d)));
            }
        }
        // Only the preview shows them, and one that has gone does no harm.
        Project p = Project::create();
        auto a = import(p, "red.mp4");
        (void)ops::addClipAt(p, ops::makeAssetClip(p, a), 0);
        p.assets.last().proxy = media("blue_1000hz.mp4");
        QVERIFY(qRed(render(p, 0).pixel(320, 180)) > 150);
        m_compositor->setUseProxies(true);
        QVERIFY(qBlue(render(p, 0).pixel(320, 180)) > 150);
        p.assets.last().proxy = dir.filePath("gone.mp4");
        QVERIFY(qRed(render(p, 0).pixel(320, 180)) > 150);
        m_compositor->setUseProxies(false);
        // Nothing is left of one that was stopped.
        QVERIFY(!ProxyService::create(a, dir.filePath("stopped.mp4"), stop).isEmpty());
        QCOMPARE(QDir(dir.path()).entryList({"stopped*"}, QDir::Files).size(), 0);
    }

    void keyframesMoveThePicture()
    {
        Project p = Project::create();
        const auto id = ops::addClipAt(p, ops::makeAssetClip(p, import(p, "red.mp4")), 0);
        auto& c = *p.clip(id);
        c.scale = 0.25;
        c.posX = -0.25;
        QVERIFY(addKeyframe(c, 0, p.fps));
        Clip end = c;
        end.posX = 0.25;
        end.opacity = 0.5;
        setPoseAt(c, end, kSecond, p.fps);
        QCOMPARE(c.keyframes.size(), 2);
        const auto lit = [&](const QImage& img, int x) { return qRed(img.pixel(x, 180)); };
        const QImage a = render(p, 0), b = render(p, kSecond / 2), d = render(p, kSecond);
        QVERIFY(lit(a, 160) > 200 && lit(a, 320) < 10 && lit(a, 480) < 10);
        QVERIFY(lit(b, 160) < 10 && lit(b, 320) > 150 && lit(b, 320) < 185 && lit(b, 480) < 10);
        QVERIFY(lit(d, 160) < 10 && lit(d, 320) < 10 && lit(d, 480) > 95 && lit(d, 480) < 125);
        // A text that grows is sharp at its largest.
        Project q = Project::create();
        TextStyle style;
        style.text = "Grow";
        style.shadow = false;
        const auto text = ops::insertOnNewTrack(q, ops::makeTextClip(q, style), 0);
        auto& k = *q.clip(text);
        k.scale = 3;
        const QImage large = render(q, kSecond);
        k.scale = 0.2;
        QVERIFY(addKeyframe(k, 0, q.fps));
        Clip big = k;
        big.scale = 3;
        setPoseAt(k, big, kSecond, q.fps);
        QVERIFY(difference(render(q, kSecond), large) < 0.2);
        QVERIFY(difference(render(q, 0), large) > 5);
    }

    void textIsDrawnWhereTheLayoutSays()
    {
        Project p = Project::create();
        Clip t = ops::makeTextClip(p, {.text = "HHHH", .size = 200, .color = QColor(255, 220, 0), .shadow = false}, 0.2);
        const auto id = ops::addClipAt(p, t, 0);
        const QImage img = render(p, 0);
        const auto& c = *p.clip(id);
        const QSizeF s = contentSize(p, c, {640, 360});
        const QRectF box = clipTransform(c, {640, 360}).mapRect(QRectF(-s.width() / 2, -s.height() / 2, s.width(), s.height()));
        int inside = 0, outside = 0;
        for (int y = 0; y < 360; ++y)
            for (int x = 0; x < 640; ++x)
                if (qRed(img.pixel(x, y)) > 200) (box.contains(x, y) ? inside : outside)++;
        QVERIFY(inside > 500);
        QCOMPARE(outside, 0);
    }

    void missingMediaIsVisibleNotFatal()
    {
        Project p = Project::create();
        auto a = import(p, "red.mp4");
        ops::addClipAt(p, ops::makeAssetClip(p, a), 0);
        p.assets[0].missing = true;
        QVERIFY(render(p, 0) != render(p, 100 * kSecond));
    }

    void mixerVolumesFadesAndMute()
    {
        Project p = Project::create();
        const auto id = ops::addClipAt(p, ops::makeAssetClip(p, import(p, "tone.wav")), 0);
        AudioMixer m;
        const auto peak = [&](TimeUs t) {
            std::vector<float> buf(4800 * 2);
            m.mix(p, timeToSample(t), 4800, buf.data());
            return *std::max_element(buf.begin(), buf.end());
        };
        QVERIFY(std::abs(peak(kSecond) - 0.125) < 0.01);
        p.clip(id)->volume = 2;
        QVERIFY(std::abs(peak(kSecond) - 0.25) < 0.01);
        p.clip(id)->fadeIn = 2 * kSecond;
        QVERIFY(std::abs(peak(kSecond) - 0.25 * 0.55) < 0.02);
        p.tracks[1].muted = true;
        QCOMPARE(peak(3 * kSecond), 0.0f);
    }

    void equalizerBands()
    {
        // Gain in dB that a steady tone gets.
        const auto gain = [](const Equalizer::Settings& s, double hz) {
            std::vector<float> x(48000 * 2);
            for (std::size_t i = 0; i < 48000; ++i) x[i * 2] = x[i * 2 + 1] = float(0.1 * std::sin(6.283185307 * hz * double(i) / 48000));
            Equalizer e;
            e.set(s);
            e.process(x.data(), 48000);
            return 20 * std::log10(*std::max_element(x.begin() + 48000, x.end()) / 0.1);
        };
        for (const double db : {-12.0, 6.0, 12.0}) {
            QVERIFY(std::abs(gain({.bass = db}, 30) - db) < 0.6);
            QVERIFY(std::abs(gain({.bass = db}, 5000)) < 0.3);
            QVERIFY(std::abs(gain({.voice = db}, 2000) - db) < 0.3);
            QVERIFY(std::abs(gain({.voice = db}, 40)) < 0.3);
            QVERIFY(std::abs(gain({.treble = db}, 18000) - db) < 0.6);
            QVERIFY(std::abs(gain({.treble = db}, 300)) < 0.3);
        }
        QVERIFY(std::abs(gain({}, 1000)) < 0.01);
    }

    void mixerBalanceAndTone()
    {
        Project p = Project::create(); // the file is 48 kHz: resampling would restart half a sample off after a cut
        const auto id = ops::addClipAt(p, ops::makeAssetClip(p, import(p, "pattern_1080p.mp4")), 0);
        const auto mixAll = [](const Project& q, int block) {
            AudioMixer m;
            std::vector<float> out(48000 * 4 * 2);
            for (int at = 0; at < 48000 * 4; at += block) m.mix(q, at, std::min(block, 48000 * 4 - at), out.data() + std::size_t(at) * 2);
            return out;
        };
        const auto differ = [](const std::vector<float>& a, const std::vector<float>& b) {
            float d = 0;
            for (std::size_t i = 0; i < a.size(); ++i) d = std::max(d, std::abs(a[i] - b[i]));
            return d;
        };
        const auto plain = mixAll(p, 1024);
        p.clip(id)->balance = 1;
        auto x = mixAll(p, 1024);
        QCOMPARE(x[48000], 0.0f); // left is silent, right keeps its level
        QVERIFY(std::abs(x[48011] - plain[48011]) < 1e-6);
        p.clip(id)->balance = 0;
        p.clip(id)->bass = 12;
        p.clip(id)->treble = -6;
        const auto toned = mixAll(p, 1024);
        QVERIFY(differ(toned, plain) > 0.02);
        QVERIFY(differ(toned, mixAll(p, 441)) < 1e-5); // does not depend on how the sound is cut into blocks
        QVERIFY(ops::splitClips(p, {}, 2 * kSecond));
        QVERIFY(differ(toned, mixAll(p, 1024)) < 5e-4); // and a cut cannot be heard
    }

    void speedChangesTimeAndKeepsThePitch()
    {
        // Picture: frame n of the file comes at n / speed.
        Project v = Project::create();
        const auto counter = ops::addClipAt(v, ops::makeAssetClip(v, import(v, "counter.mp4")), 0);
        QList<QImage> frames;
        for (const int n : {0, 20, 40}) frames.append(render(v, frameToTime(n, v.fps)));
        QVERIFY(ops::setSpeed(v, counter, 2));
        for (int i = 0; i < 3; ++i) QVERIFY(difference(render(v, frameToTime(i * 10, v.fps)), frames[i]) < 0.5);
        QVERIFY(ops::setSpeed(v, counter, 0.5));
        for (int i = 0; i < 3; ++i) QVERIFY(difference(render(v, frameToTime(i * 40, v.fps)), frames[i]) < 0.5);

        // Sound: beeps of 440 Hz at 1 s and 3 s, with silence between them.
        std::vector<float> beeps(48000 * 5);
        for (std::size_t i = 0; i < beeps.size(); ++i) {
            const double t = double(i) / 48000, k = t - (t < 2.5 ? 1 : 3);
            if (k >= 0 && k < 0.8) beeps[i] = float(0.4 * std::min({1.0, k * 50, (0.8 - k) * 50}) * std::sin(6.283185307 * 440 * t));
        }
        QTemporaryDir dir;
        writeWav(dir.filePath("beeps.wav"), beeps);
        auto probe = MediaProbe::probe(dir.filePath("beeps.wav"));
        QVERIFY2(probe.ok, qPrintable(probe.error));
        probe.asset.id = newId();
        for (const double speed : {0.5, 0.8, 1.5, 3.0}) {
            Project p = Project::create();
            p.assets.append(probe.asset);
            const auto id = ops::addClipAt(p, ops::makeAssetClip(p, probe.asset), 0);
            QVERIFY(ops::setSpeed(p, id, speed));
            QVERIFY(std::abs(p.duration() - TimeUs(5 * kSecond / speed)) <= frameDuration(p.fps) * 2);
            const auto total = int(timeToSample(p.duration()));
            const auto mixAll = [&](int block) {
                AudioMixer m;
                std::vector<float> out(std::size_t(total) * 2);
                for (int at = 0; at < total; at += block) m.mix(p, at, std::min(block, total - at), out.data() + std::size_t(at) * 2);
                return out;
            };
            const auto out = mixAll(1024);
            const auto level = [&](double from, double to) {
                double sum = 0;
                const auto a = std::size_t(from * 48000), b = std::size_t(to * 48000);
                for (auto i = a; i < b; ++i) sum += out[i * 2] * out[i * 2];
                return std::sqrt(sum / double(b - a));
            };
            for (const double beep : {1.0, 3.0}) {
                const double from = beep / speed, to = (beep + 0.8) / speed;
                QVERIFY(level(from + 0.04, to - 0.04) > 0.26 && level(from + 0.04, to - 0.04) < 0.30); // as loud as before
                QVERIFY(level(from - 0.2, from - 0.04) < 0.002 && level(to + 0.04, to + 0.2) < 0.002);  // and not a moment too long
                int crossings = 0;
                for (auto i = std::size_t((from + 0.04) * 48000); i < std::size_t((to - 0.04) * 48000); ++i) crossings += out[i * 2] < 0 && out[i * 2 + 2] >= 0;
                const double pitch = crossings / (to - from - 0.08);
                QVERIFY2(std::abs(pitch - 440) < 9, qPrintable(QStringLiteral("%1 Hz at speed %2").arg(pitch).arg(speed)));
            }
            const auto other = mixAll(441);
            float most = 0;
            for (std::size_t i = 0; i < out.size(); ++i) most = std::max(most, std::abs(out[i] - other[i]));
            QVERIFY(most < 1e-6);
        }
    }

    void noiseIsTakenOutAndTheVoiceStays()
    {
        // "Words" of a second with pauses of a second, and hiss all the time.
        std::mt19937 random(7);
        std::normal_distribution<float> hiss(0, 0.01f);
        std::vector<float> clean(48000 * 8), noisy;
        for (std::size_t i = 0; i < clean.size(); ++i) {
            const double t = double(i) / 48000, loud = int(t) % 2 ? std::min(1.0, 20 * std::min(t - int(t), 1 - t + int(t))) : 0;
            clean[i] = float(loud * (0.12 * std::sin(6.283185307 * 220 * t) + 0.08 * std::sin(6.283185307 * 1330 * t)));
        }
        for (const float s : clean) noisy.push_back(s + hiss(random));
        QTemporaryDir dir;
        writeWav(dir.filePath("noisy.wav"), noisy);
        auto probe = MediaProbe::probe(dir.filePath("noisy.wav"));
        QVERIFY2(probe.ok, qPrintable(probe.error));
        probe.asset.id = newId();
        Project p = Project::create();
        p.assets.append(probe.asset);
        const auto id = ops::addClipAt(p, ops::makeAssetClip(p, probe.asset), 0);
        const auto mixAll = [&](int block) {
            AudioMixer m;
            std::vector<float> out(clean.size() * 2);
            for (int at = 0; at < int(clean.size()); at += block) m.mix(p, at, std::min(block, int(clean.size()) - at), out.data() + std::size_t(at) * 2);
            return out;
        };
        const auto db = [](const std::vector<float>& x, double from, double to, const std::vector<float>* without = nullptr) {
            double sum = 0;
            for (auto i = std::size_t(from * 48000); i < std::size_t(to * 48000); ++i) sum += std::pow(double(x[i * 2]) - (without ? (*without)[i] : 0), 2);
            return 10 * std::log10(sum / ((to - from) * 48000) + 1e-12);
        };
        const auto before = mixAll(1024);
        p.clip(id)->denoise = 0.5;
        const auto half = mixAll(1024);
        p.clip(id)->denoise = 1;
        const auto all = mixAll(1024);
        for (const double pause : {2.2, 4.2, 6.2}) {
            QVERIFY(db(half, pause, pause + 0.6) < db(before, pause, pause + 0.6) - 14);
            QVERIFY(db(all, pause, pause + 0.6) < db(before, pause, pause + 0.6) - 24);
        }
        for (const double word : {1.2, 3.2, 5.2}) {
            QVERIFY(std::abs(db(all, word, word + 0.6) - db(before, word, word + 0.6)) < 0.5); // as loud as before
            QVERIFY(db(all, word, word + 0.6, &clean) < db(before, word, word + 0.6, &clean) - 6); // closer to the clean one, so not late either
        }
        const auto differ = [](const std::vector<float>& a, const std::vector<float>& b) {
            float d = 0;
            for (std::size_t i = 0; i < a.size(); ++i) d = std::max(d, std::abs(a[i] - b[i]));
            return d;
        };
        QVERIFY(differ(all, mixAll(441)) < 1e-6);
        QVERIFY(ops::splitClips(p, {}, 3 * kSecond + kSecond / 2));
        QVERIFY(differ(all, mixAll(1024)) < 2e-3); // a cut cannot be heard
    }

    void duckingMakesRoomForOtherSound()
    {
        Project p = Project::create();
        const auto music = ops::addClipAt(p, ops::makeAssetClip(p, import(p, "tone.wav")), 0);
        const auto voiceId = ops::insertOnNewTrack(p, ops::makeAssetClip(p, import(p, "tone.mp3")), 0);
        QVERIFY(ops::trimClip(p, voiceId, ops::Edge::Start, kSecond));
        QVERIFY(ops::trimClip(p, voiceId, ops::Edge::End, 2 * kSecond));
        p.clip(music)->balance = -1; // left channel: the music; right: the voice
        p.clip(voiceId)->balance = 1;
        const auto level = [&](TimeUs t) {
            AudioMixer m;
            std::vector<float> buf(480 * 2);
            float top = 0;
            for (TimeUs at = 0; at < t + 50000; at += 10000) {
                m.mix(p, timeToSample(at), 480, buf.data());
                if (at < t) continue;
                for (std::size_t i = 0; i < 480; ++i) top = std::max(top, buf[i * 2]);
            }
            return top;
        };
        QVERIFY(std::abs(level(1700000) - 0.125) < 0.01);
        p.clip(music)->duck = true;
        QVERIFY(std::abs(level(800000) - 0.125) < 0.01);       // nothing else is playing yet
        QVERIFY(std::abs(level(1700000) - 0.125 * 0.28) < 0.01); // turned down
        QVERIFY(level(4500000) > 0.12);                        // and back
        p.clip(voiceId)->muted = true;
        QVERIFY(std::abs(level(1700000) - 0.125) < 0.01);
    }

    void secondWindowShowsTheWholePicture()
    {
        Project p = Project::create();
        p.width = 1280, p.height = 720;
        ops::addClipAt(p, ops::makeAssetClip(p, import(p, "red.mp4")), 0);
        const auto window = [](QSize size) {
            auto w = std::make_unique<QWindow>();
            w->setSurfaceType(QSurface::RasterSurface);
            w->setFlag(Qt::FramelessWindowHint);
            w->resize(size);
            w->show();
            return w;
        };
        const auto handle = [](QWindow& w) { return reinterpret_cast<HWND__*>(w.winId()); };
        const auto physical = [](QWindow& w) { return (QSizeF(w.size()) * w.devicePixelRatio()).toSize(); };
        // What Windows has composed for a window, Direct3D included.
        const auto shot = [&](QWindow& w) {
            const QSize s = physical(w);
            QImage img(s, QImage::Format_RGB32);
            const HDC screen = GetDC(nullptr), dc = CreateCompatibleDC(screen);
            const HBITMAP bmp = CreateCompatibleBitmap(screen, s.width(), s.height());
            const auto old = SelectObject(dc, bmp);
            PrintWindow(handle(w), dc, 2 /* PW_RENDERFULLCONTENT */);
            SelectObject(dc, old);
            BITMAPINFO info{};
            info.bmiHeader = {sizeof(BITMAPINFOHEADER), s.width(), -s.height(), 1, 32, BI_RGB, 0, 0, 0, 0, 0};
            GetDIBits(dc, bmp, 0, UINT(s.height()), img.bits(), &info, DIB_RGB_COLORS);
            DeleteObject(bmp);
            DeleteDC(dc);
            ReleaseDC(nullptr, screen);
            return img;
        };
        const auto red = [](QRgb c) { return qRed(c) > 180 && qGreen(c) < 80; };
        const auto w1 = window({640, 360});
        QVERIFY(QTest::qWaitForWindowExposed(w1.get()));
        PlaybackEngine e;
        QSignalSpy fatal(&e, &PlaybackEngine::fatalError), warning(&e, &PlaybackEngine::warning);
        e.setMuted(true);
        e.setProject(std::make_shared<Project>(p));
        e.attach(handle(*w1), physical(*w1));
        for (int round = 0; round < 3; ++round) { // open and close repeatedly
            auto w2 = window({480, 480});
            QVERIFY(QTest::qWaitForWindowExposed(w2.get()));
            e.attachSecond(handle(*w2), physical(*w2));
            QImage img;
            QTRY_VERIFY_WITH_TIMEOUT((img = shot(*w2), red(img.pixel(img.rect().center()))), 5000);
            // A 16:9 picture in a square: edge to edge, with black above and below.
            const int w = img.width(), h = img.height();
            QVERIFY(red(img.pixel(2, h / 2)) && red(img.pixel(w - 3, h / 2)));
            const int top = (h - w * 9 / 16) / 2;
            QCOMPARE(img.pixel(w / 2, top - 4) & 0xffffff, 0u);
            QCOMPARE(img.pixel(w / 2, h - top + 3) & 0xffffff, 0u);
            QVERIFY(red(img.pixel(w / 2, top + 4)));
            if (round == 1) { // follows a change of size
                w2->resize(640, 360);
                e.resizeSecond(physical(*w2));
                QTRY_VERIFY_WITH_TIMEOUT((img = shot(*w2), img.width() > w && red(img.pixel(img.width() / 2, 3)) && red(img.pixel(3, 3))), 5000);
            }
            e.play();
            QTRY_VERIFY_WITH_TIMEOUT(e.position() > 200000, 3000);
            if (round == 2) e.pause();
            e.detachSecond();
            w2.reset();
            QVERIFY(red(shot(*w1).pixel(physical(*w1).width() / 2, physical(*w1).height() / 2)));
            e.pause();
            e.seek(0);
        }
        QCOMPARE(fatal.size(), 0);
        QCOMPARE(warning.size(), 0);
        e.shutdown();
        e.detachSecond(); // must not wait for a thread that has ended
    }

    void playbackAdvancesAtRealTime()
    {
        Project p = Project::create();
        ops::addClipAt(p, ops::makeAssetClip(p, import(p, "pattern_1080p.mp4")), 0);
        QWindow w;
        w.setSurfaceType(QSurface::RasterSurface);
        w.resize(640, 360);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        PlaybackEngine e;
        QSignalSpy fatal(&e, &PlaybackEngine::fatalError);
        e.setVolume(0);
        e.setProject(std::make_shared<Project>(p));
        e.attach(reinterpret_cast<HWND__*>(w.winId()), QSize(640, 360));
        e.seek(kSecond);
        QTest::qWait(300);
        QCOMPARE(e.position(), kSecond);
        e.play();
        QTRY_VERIFY_WITH_TIMEOUT(e.position() > kSecond + 200000, 3000); // running
        const TimeUs p0 = e.position();
        QElapsedTimer clock;
        clock.start();
        QTest::qWait(1500);
        const double ratio = double(e.position() - p0) / double(clock.nsecsElapsed() / 1000);
        QVERIFY2(std::abs(ratio - 1) < 0.05, qPrintable(QString::number(ratio)));
        e.pause();
        const TimeUs paused = e.position();
        QTest::qWait(100);
        QCOMPARE(e.position(), paused);
        QCOMPARE(roundToFrame(paused, p.fps), paused);
        e.seek(p.duration() - kSecond / 2);
        e.play();
        QTRY_VERIFY_WITH_TIMEOUT(!e.isPlaying(), 3000); // stops by itself at the end
        QCOMPARE(e.position(), p.duration());
        QCOMPARE(fatal.size(), 0);
        e.shutdown();
    }
};

QTEST_MAIN(TestEngine)
#include "test_engine.moc"
