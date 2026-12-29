#include "media/AudioDecoder.h"
#include "media/MediaProbe.h"
#include "sounds/SoundLibrary.h"
#include "sounds/Synth.h"

#include <QFileInfo>
#include <QSet>
#include <QSignalSpy>
#include <QTest>
#include <QThreadPool>
#include <cmath>

using namespace fw;

/// Nobody listens to the sounds in a test, but the faults one would hear at once can be measured.
class TestSounds : public QObject {
    Q_OBJECT

private slots:
    void initTestCase()
    {
        // Made from scratch, several at a time; everySound() then looks at the results.
        QThreadPool pool;
        pool.setMaxThreadCount(std::clamp(QThread::idealThreadCount() / 2, 1, 8));
        for (const auto& s : SoundLibrary::sounds()) {
            QFile::remove(SoundLibrary::filePath(s));
            pool.start([s] {
                if (const QString error = SoundLibrary::create(s); !error.isEmpty()) qWarning() << error;
            });
        }
        pool.waitForDone();
    }

    void listIsConsistent()
    {
        QSet<QString> ids, names;
        for (const auto& s : SoundLibrary::sounds()) {
            ids.insert(s.id);
            names.insert(s.name);
            QCOMPARE(SoundLibrary::fromPath(SoundLibrary::filePath(s)), &s);
        }
        QCOMPARE(ids.size(), SoundLibrary::sounds().size());
        QCOMPARE(names.size(), SoundLibrary::sounds().size());
        QCOMPARE(SoundLibrary::fromPath("C:/Users/me/Music/sounds/Whoosh.wav"), nullptr); // someone's own file
    }

    void everySound_data()
    {
        QTest::addColumn<QString>("id");
        for (const auto& s : SoundLibrary::sounds()) QTest::newRow(qPrintable(s.id)) << s.id;
    }
    void everySound()
    {
        QFETCH(QString, id);
        const auto& s = *SoundLibrary::find(id);
        const auto r = MediaProbe::probe(SoundLibrary::filePath(s));
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(r.asset.kind, MediaKind::Audio);
        QVERIFY(std::abs(r.asset.duration - s.duration) < 1000);

        auto d = AudioDecoder::open(SoundLibrary::filePath(s), nullptr);
        QVERIFY(d);
        const int frames = int(timeToSample(s.duration));
        std::vector<float> x(std::size_t(frames) * 2);
        d->read(0, frames, x.data());
        double peak = 0, sum = 0, dc = 0;
        for (const float v : x) {
            peak = std::max(peak, double(std::abs(v)));
            sum += double(v) * v;
            dc += v;
        }
        QVERIFY2(peak > 0.4 && peak < 0.96, qPrintable(QString::number(peak)));
        QVERIFY(std::abs(dc / double(x.size())) < 0.004);
        if (s.music) {
            const double rms = std::sqrt(sum / double(x.size())); // all pieces about equally loud
            QVERIFY2(rms > 0.05 && rms < 0.2, qPrintable(QString::number(rms)));
            // No holes in the music.
            for (int b = 1; b < frames / kAudioRate - 4; ++b) {
                double top = 0;
                for (int i = b * kAudioRate; i < (b + 1) * kAudioRate; ++i) top = std::max(top, double(std::abs(x[std::size_t(i) * 2])));
                QVERIFY2(top > 0.01, qPrintable(QStringLiteral("silent at %1 s").arg(b)));
            }
        }
        // No click at either end.
        for (const std::size_t i : {std::size_t(0), std::size_t(1), x.size() - 2, x.size() - 1}) QVERIFY(std::abs(x[i]) < 0.02);
    }

    void instrumentsAreInTune()
    {
        using namespace synth;
        using Player = void (*)(Bus&, double);
        const std::pair<const char*, Player> players[] = {
            {"pluck, dull", [](Bus& b, double n) { pluck(b, 0, 1.4, n, 0.5, 0.3); }},
            {"pluck, bright", [](Bus& b, double n) { pluck(b, 0, 1.4, n, 0.5, 0.62); }},
            {"piano", [](Bus& b, double n) { piano(b, 0, 1.4, n, 0.5); }},
            {"electric piano", [](Bus& b, double n) { electricPiano(b, 0, 1.4, n, 0.5); }},
            {"strings", [](Bus& b, double n) { play(b, 0, 1.4, n, 0.5, {.voices = 1}); }},
        };
        for (const auto& [name, player] : players)
            for (const double note : {40.0, 52.0, 64.0, 76.0}) {
                Bus b(1.5);
                player(b, note);
                // The pitch, in cents from where it should be, at which the fundamental is strongest.
                double best = 0, cents = 0;
                for (double c = -60; c <= 60; c += 2) {
                    const double w = kTau * hz(note + c / 100) / kRate;
                    double re = 0, im = 0;
                    constexpr int kFrom = 4800, kCount = 57600;
                    for (int i = 0; i < kCount; ++i) {
                        const double x = b.l[std::size_t(kFrom + i)] * (1 - std::cos(kTau * i / kCount));
                        re += x * std::cos(w * i);
                        im += x * std::sin(w * i);
                    }
                    if (re * re + im * im > best) best = re * re + im * im, cents = c;
                }
                QVERIFY2(std::abs(cents) <= 6, qPrintable(QStringLiteral("%1, note %2: %3 cents off").arg(name).arg(note).arg(cents)));
            }
    }

    void preparesInTheBackground()
    {
        const auto& s = *SoundLibrary::find("pop");
        QFile::remove(SoundLibrary::filePath(s));
        SoundLibrary library;
        QSignalSpy ready(&library, &SoundLibrary::ready);
        library.prepare("pop");
        library.prepare("pop"); // already on its way
        QVERIFY(ready.wait(10000));
        QCOMPARE(ready.size(), 1);
        QVERIFY(QFileInfo::exists(ready[0][1].toString()));
    }
};

QTEST_GUILESS_MAIN(TestSounds)
#include "test_sounds.moc"
