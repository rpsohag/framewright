#include "media/AudioDecoder.h"
#include "media/FrameConvert.h"
#include "media/MediaProbe.h"
#include "media/MediaService.h"
#include "media/VideoDecoder.h"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <numbers>

using namespace fw;

static QString media(const char* name) { return qEnvironmentVariable("FRAMEWRIGHT_TEST_MEDIA") + "/" + name; }

/// Frame number shown in counter.mp4, from its grey levels.
static int counterValue(const AVFrame* f)
{
    if (!f) return -1;
    const auto* row = f->data[0] + f->linesize[0] * (f->height / 2);
    return int(std::lround((row[f->width / 4] - 20) / 7.0)) + 30 * int(std::lround((row[f->width * 3 / 4] - 20) / 60.0));
}

class TestMedia : public QObject {
    Q_OBJECT
private slots:
    void probe_data()
    {
        QTest::addColumn<QString>("file");
        QTest::addColumn<int>("kind");
        QTest::addColumn<QSize>("size");
        QTest::addColumn<double>("seconds");
        QTest::addColumn<bool>("audio");
        QTest::newRow("h264+aac") << "counter.mp4" << int(MediaKind::Video) << QSize(320, 180) << 3.0 << true;
        QTest::newRow("silent") << "red.mp4" << int(MediaKind::Video) << QSize(1280, 720) << 4.0 << false;
        QTest::newRow("rotated") << "rotated.mp4" << int(MediaKind::Video) << QSize(720, 1280) << 4.0 << false;
        QTest::newRow("vp9") << "vp9.webm" << int(MediaKind::Video) << QSize(640, 360) << 2.0 << false;
        QTest::newRow("wav") << "tone.wav" << int(MediaKind::Audio) << QSize(0, 0) << 5.0 << true;
        QTest::newRow("mp3") << "tone.mp3" << int(MediaKind::Audio) << QSize(0, 0) << 3.0 << true;
        QTest::newRow("png") << "green.png" << int(MediaKind::Image) << QSize(400, 300) << 0.0 << false;
    }
    void probe()
    {
        QFETCH(QString, file);
        QFETCH(int, kind);
        QFETCH(QSize, size);
        QFETCH(double, seconds);
        QFETCH(bool, audio);
        const auto r = MediaProbe::probe(media(qPrintable(file)));
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(int(r.asset.kind), kind);
        QCOMPARE(QSize(r.asset.width, r.asset.height), size);
        QVERIFY(std::abs(r.asset.duration / 1e6 - seconds) < 0.1);
        QCOMPARE(r.asset.hasAudio, audio);
        QCOMPARE(r.thumbnail.isNull(), kind == int(MediaKind::Audio));
    }

    void probeFailuresExplainThemselves()
    {
        for (const char* f : {"broken.mp4", "empty.mp4", "missing.mp4"}) {
            const auto r = MediaProbe::probe(media(f));
            QVERIFY(!r.ok);
            QVERIFY2(r.error.size() > 20, qPrintable(r.error));
        }
    }

    void frameAccurateSeeking()
    {
        QString error;
        auto d = VideoDecoder::open(media("counter.mp4"), nullptr, &error);
        QVERIFY2(d != nullptr, qPrintable(error));
        // Forward, backward, across keyframes (every 30 frames), repeated, first and last.
        for (const int n : {0, 1, 2, 3, 40, 41, 10, 89, 88, 30, 29, 31, 31, 0, 60}) {
            const int got = counterValue(d->frameAt(frameToTime(n, {30, 1})));
            QVERIFY2(got == n, qPrintable(QString("wanted %1, got %2").arg(n).arg(got)));
        }
        QCOMPARE(counterValue(d->frameAt(60 * kSecond)), 89); // past the end: hold the last frame
    }

    void audioIsSampleAccurate()
    {
        auto d = AudioDecoder::open(media("tone.wav"), nullptr);
        QVERIFY(d);
        // Compare against the generated tone's phase at arbitrary positions, in arbitrary order and block sizes.
        for (const std::int64_t pos : {48000, 48512, 100000, 9600, 200000}) {
            std::vector<float> buf(512 * 2);
            d->read(pos, 512, buf.data());
            double worst = 0;
            for (int i = 0; i < 512; ++i) worst = std::max(worst, std::abs(buf[size_t(i) * 2] - 0.125 * std::sin(2 * std::numbers::pi * 440 * double(pos + i) / 48000)));
            QVERIFY2(worst < 0.01, qPrintable(QString("position %1: error %2").arg(pos).arg(worst)));
            QCOMPARE(buf[100], buf[101]); // mono is centred
        }
        std::vector<float> past(512 * 2, 1.0f);
        d->read(48000 * 60, 512, past.data());
        QCOMPARE(*std::max_element(past.begin(), past.end()), 0.0f);
        d->read(48000, 512, past.data()); // and back again
        QVERIFY(*std::max_element(past.begin(), past.end()) > 0.1f);
    }

    void peaksAndFilmstrip()
    {
        const std::atomic<bool> cancel = false;
        const QByteArray peaks = MediaProbe::audioPeaks(media("tone.wav"), cancel);
        QVERIFY(std::abs(peaks.size() - 5 * MediaProbe::kPeaksPerSecond) <= 1);
        QVERIFY(std::abs(uchar(peaks[100]) - 32) <= 3); // 0.125 of full scale
        QList<int> levels;
        MediaProbe::filmstrip(media("counter.mp4"), 3 * kSecond, 6, 36, cancel, [&](int, const QImage& img) { levels.append(qGray(img.pixel(50, 10))); });
        QCOMPARE(levels.size(), 6);
        QVERIFY(std::is_sorted(levels.begin(), levels.end()) && levels.first() < levels.last() - 80);
    }

    void serviceImportsAndCaches()
    {
        QTemporaryDir dir;
        auto lib = std::make_shared<LibraryStore>(dir.filePath("lib.db"));
        for (int pass = 0; pass < 2; ++pass) {
            MediaService s(lib);
            QSignalSpy ok(&s, &MediaService::imported), bad(&s, &MediaService::importFailed), done(&s, &MediaService::importsFinished);
            s.import({media("counter.mp4"), media("tone.wav"), media("green.png"), media("broken.mp4")});
            QVERIFY(done.wait(20000));
            QCOMPARE(ok.size(), 3);
            QCOMPARE(bad.size(), 1);
        }
        const QFileInfo info(media("counter.mp4"));
        QVERIFY(lib->findAsset(QDir::cleanPath(info.absoluteFilePath()), info.size(), info.lastModified().toMSecsSinceEpoch()));
    }
};

QTEST_GUILESS_MAIN(TestMedia)
#include "test_media.moc"
