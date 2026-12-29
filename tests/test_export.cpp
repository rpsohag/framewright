#include "export/Exporter.h"
#include "media/AudioDecoder.h"
#include "media/FrameConvert.h"
#include "media/MediaProbe.h"
#include "media/VideoDecoder.h"
#include "render/Compositor.h"
#include "timeline/EditOps.h"

#include <QSet>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace fw;

static QString media(const char* name) { return qEnvironmentVariable("FRAMEWRIGHT_TEST_MEDIA") + "/" + name; }

class TestExport : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;

    static MediaAsset import(Project& p, const char* name)
    {
        auto r = MediaProbe::probe(media(name));
        if (!r.ok) qFatal("%s: %s", name, qPrintable(r.error));
        r.asset.id = newId();
        p.assets.append(r.asset);
        return r.asset;
    }
    static Project redThenBlue()
    {
        Project p = Project::create();
        const auto red = import(p, "red.mp4"), blue = import(p, "blue_1000hz.mp4");
        Clip a = ops::makeAssetClip(p, red), b = ops::makeAssetClip(p, blue);
        a.duration = b.duration = 2 * kSecond;
        ops::addClipAt(p, a, 0);
        ops::addClipAt(p, b, 0);
        return p;
    }
    static QRgb colourAt(const QString& file, TimeUs t)
    {
        auto d = VideoDecoder::open(file, nullptr, nullptr);
        const QImage img = d ? frameToImage(d->frameAt(t), {}, 0) : QImage();
        return img.isNull() ? 0 : img.pixel(img.width() / 2, img.height() / 2);
    }
    static bool isColour(QRgb c, int r, int g, int b)
    {
        const bool ok = std::abs(qRed(c) - r) <= 10 && std::abs(qGreen(c) - g) <= 10 && std::abs(qBlue(c) - b) <= 10;
        if (!ok) qWarning("got %d,%d,%d wanted %d,%d,%d", qRed(c), qGreen(c), qBlue(c), r, g, b);
        return ok;
    }

private slots:
    void exports_data()
    {
        QTest::addColumn<int>("encoder");
        QTest::addColumn<QSize>("size");
        QTest::addColumn<int>("fpsNum");
        QTest::addColumn<int>("fpsDen");
        QTest::newRow("automatic 720p30") << int(ExportSettings::Encoder::Automatic) << QSize(1280, 720) << 30 << 1;
        QTest::newRow("software 480p25") << int(ExportSettings::Encoder::Software) << QSize(854, 480) << 25 << 1;
        QTest::newRow("automatic 1080p59.94") << int(ExportSettings::Encoder::Automatic) << QSize(1920, 1080) << 60000 << 1001;
    }
    void exports()
    {
        QFETCH(int, encoder);
        QFETCH(QSize, size);
        QFETCH(int, fpsNum);
        QFETCH(int, fpsDen);
        const Project p = redThenBlue();
        ExportSettings s;
        s.path = m_dir.filePath(QString::fromUtf8("wyjście %1.mp4").arg(size.height()));
        s.width = size.width();
        s.height = size.height();
        s.fps = {fpsNum, fpsDen};
        s.encoder = ExportSettings::Encoder(encoder);
        Exporter e;
        QSignalSpy done(&e, &Exporter::finished), failed(&e, &Exporter::failed), chosen(&e, &Exporter::encoderChosen), progress(&e, &Exporter::progress);
        e.start(std::make_shared<Project>(p), s);
        QTRY_VERIFY_WITH_TIMEOUT(done.size() + failed.size() > 0, 60000);
        QVERIFY2(failed.isEmpty(), failed.isEmpty() ? "" : qPrintable(failed[0][0].toString()));
        qInfo() << "Encoder:" << chosen[0][0].toString();
        QCOMPARE(progress.last()[0].toDouble(), 1.0);

        const auto r = MediaProbe::probe(s.path);
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(QSize(r.asset.width, r.asset.height), size);
        QCOMPARE(r.asset.videoCodec, "h264");
        QCOMPARE(r.asset.audioCodec, "aac");
        QVERIFY(std::abs(r.asset.fps - double(fpsNum) / fpsDen) < 0.05);
        QVERIFY(std::abs(r.asset.duration - 4 * kSecond) < 100000);
        const TimeUs frame = frameDuration(s.fps);
        QVERIFY(isColour(colourAt(s.path, 0), 0xE0, 0x20, 0x20));
        QVERIFY(isColour(colourAt(s.path, 2 * kSecond - frame), 0xE0, 0x20, 0x20)); // the cut is on the right frame
        QVERIFY(isColour(colourAt(s.path, 2 * kSecond + frame), 0x20, 0x40, 0xE0));
        QVERIFY(isColour(colourAt(s.path, 4 * kSecond - frame), 0x20, 0x40, 0xE0));
        // Silence under the first clip, a tone under the second.
        auto a = AudioDecoder::open(s.path, nullptr);
        std::vector<float> buf(4800 * 2);
        a->read(48000, 4800, buf.data());
        QVERIFY(*std::max_element(buf.begin(), buf.end()) < 0.01f);
        a->read(3 * 48000, 4800, buf.data());
        QVERIFY(*std::max_element(buf.begin(), buf.end()) > 0.08f);
    }

    void effectsAreInTheFile()
    {
        Project p = redThenBlue();
        QVERIFY(!ops::addEffect(p, 0, EffectType::HeartDrift, 0, kSecond * 3 / 2).isEmpty());
        QVERIFY(!ops::addEffect(p, 0, EffectType::NextPage, kSecond * 3 / 2, 2 * kSecond).isEmpty()); // over the cut
        ExportSettings s;
        s.path = m_dir.filePath("effects.mp4");
        s.width = 640;
        s.height = 360;
        Exporter e;
        QSignalSpy done(&e, &Exporter::finished), failed(&e, &Exporter::failed);
        e.start(std::make_shared<Project>(p), s);
        QTRY_VERIFY_WITH_TIMEOUT(done.size() + failed.size() > 0, 60000);
        QVERIFY2(failed.isEmpty(), failed.isEmpty() ? "" : qPrintable(failed[0][0].toString()));
        // Every frame looks like the preview.
        QString error;
        auto device = D3DDevice::create(&error);
        QVERIFY2(device, qPrintable(error));
        const auto compositor = Compositor::create(std::move(device), &error);
        QVERIFY2(compositor, qPrintable(error));
        const auto target = RenderTarget::create(compositor->device().device.Get(), 640, 360);
        auto decoder = VideoDecoder::open(s.path, nullptr, nullptr);
        QVERIFY(decoder);
        for (const TimeUs t : {kSecond / 2, kSecond, 2 * kSecond + kSecond / 2, 2 * kSecond + kSecond * 7 / 10}) {
            compositor->render(p, t, target);
            const QImage shown = target.toImage(compositor->device().context.Get()).convertToFormat(QImage::Format_RGB32);
            const QImage exported = frameToImage(decoder->frameAt(t), {}, 0).convertToFormat(QImage::Format_RGB32);
            QCOMPARE(exported.size(), shown.size());
            double sum = 0;
            QSet<QRgb> colours;
            for (int y = 0; y < 360; y += 3)
                for (int x = 0; x < 640; x += 3) {
                    const QRgb a = shown.pixel(x, y), b = exported.pixel(x, y);
                    colours.insert(a);
                    sum += std::abs(qRed(a) - qRed(b)) + std::abs(qGreen(a) - qGreen(b)) + std::abs(qBlue(a) - qBlue(b));
                }
            QVERIFY(colours.size() > 20); // the effect is there: without it, there is one colour
            const double average = sum / (3 * 120 * 214);
            QVERIFY2(average < 5, qPrintable(QStringLiteral("%1 at %2 us").arg(average).arg(t)));
        }
        QVERIFY(isColour(colourAt(s.path, 3 * kSecond + kSecond * 3 / 4), 0x20, 0x40, 0xE0)); // it is over by then
    }

    void cancelLeavesNothingBehind()
    {
        Project p = Project::create();
        for (int i = 0; i < 10; ++i) ops::addClipAt(p, ops::makeAssetClip(p, i ? p.assets[0] : import(p, "pattern_1080p.mp4")), 0);
        ExportSettings s;
        s.path = m_dir.filePath("cancelled.mp4");
        Exporter e;
        QSignalSpy cancelled(&e, &Exporter::cancelled), progress(&e, &Exporter::progress);
        e.start(std::make_shared<Project>(p), s);
        QTRY_VERIFY_WITH_TIMEOUT(!progress.isEmpty(), 20000);
        e.cancel();
        QTRY_COMPARE_WITH_TIMEOUT(cancelled.size(), 1, 10000);
        QVERIFY(QDir(m_dir.path()).entryList({"cancelled*"}).isEmpty());
    }

    void refusesBadTargets()
    {
        const Project p = redThenBlue();
        for (const QString& path : {p.assets[0].path, m_dir.filePath("no/such/folder/x.mp4")}) {
            ExportSettings s;
            s.path = path;
            Exporter e;
            QSignalSpy failed(&e, &Exporter::failed);
            e.start(std::make_shared<Project>(p), s);
            QTRY_COMPARE_WITH_TIMEOUT(failed.size(), 1, 10000);
            QVERIFY(failed[0][0].toString().size() > 20);
        }
        QVERIFY(QFileInfo::exists(p.assets[0].path));
    }
};

QTEST_MAIN(TestExport)
#include "test_export.moc"
