#include "render/CaptionPreviews.h"
#include "render/ClipLayout.h"
#include "render/Compositor.h"
#include "timeline/EditOps.h"

#include <QElapsedTimer>
#include <QFontInfo>
#include <QPainter>
#include <QTest>

using namespace fw;

namespace {

constexpr QSizeF kCanvas(1920, 1080);

/// Calls fn(QRgb) for every pixel.
template <class F> void eachPixel(const QImage& img, F fn)
{
    for (int y = 0; y < img.height(); ++y) {
        const auto* row = reinterpret_cast<const QRgb*>(img.constScanLine(y));
        for (int x = 0; x < img.width(); ++x) fn(row[x]);
    }
}
/// How much of the picture is not empty, 0..255.
double ink(const QImage& img)
{
    double sum = 0;
    eachPixel(img, [&](QRgb p) { sum += qAlpha(p); });
    return sum / (double(img.width()) * img.height());
}
/// How many pixels are about this colour.
int count(const QImage& img, QColor c)
{
    int n = 0;
    eachPixel(img, [&](QRgb p) { n += qAlpha(p) > 240 && std::abs(qRed(p) - c.red()) < 24 && std::abs(qGreen(p) - c.green()) < 24 && std::abs(qBlue(p) - c.blue()) < 24; });
    return n;
}
/// Whether something touches the edge, so that it may be cut off.
bool touchesEdge(const QImage& img)
{
    for (int x = 0; x < img.width(); ++x)
        if (qAlpha(img.pixel(x, 0)) > 12 || qAlpha(img.pixel(x, img.height() - 1)) > 12) return true;
    for (int y = 0; y < img.height(); ++y)
        if (qAlpha(img.pixel(0, y)) > 12 || qAlpha(img.pixel(img.width() - 1, y)) > 12) return true;
    return false;
}

} // namespace

class TestCaptions : public QObject {
    Q_OBJECT

private slots:
    void fromWords()
    {
        const auto word = [](double from, double to, const char* text) { return CaptionLine{TimeUs(from * kSecond), TimeUs((to - from) * kSecond), QString::fromUtf8(text)}; };
        const auto texts = [](const QList<CaptionLine>& lines) {
            QStringList out;
            for (const auto& l : lines) out.append(l.text);
            return out;
        };
        // Loud, but for a pause from 2 s to 4 s and the end from 9 s on.
        std::vector<float> levels(12 * 50, 0.3f);
        std::fill(levels.begin() + 100, levels.begin() + 200, 0.001f);
        std::fill(levels.begin() + 450, levels.end(), 0.001f);
        const QList<CaptionLine> words{word(0, 0.1, ""), word(0.1, 0.5, " Hello"), word(0.5, 1, " and"), word(1, 3, " welcome."), word(3, 4.2, " Today"), word(4.2, 4.2, " I"), word(4.2, 4.6, " [Music]"),
                                       word(4.6, 5.4, " will"), word(5.4, 6, " show"), word(6, 6.3, " you,"), word(6.3, 7, " step"), word(7, 7.2, " by"), word(7.2, 7.5, " step,"), word(7.5, 7.8, " how"),
                                       word(7.8, 8, " to"), word(8, 8.5, " bake"), word(8.5, 9, " bread."), word(10, 11, " Thank"), word(11, 12, " you.")};
        const auto lines = captionsFromWords(words, levels, 50, 0.02);
        QCOMPARE(texts(lines), (QStringList{"Hello and welcome.", "Today I will show you,", "step by step, how to bake bread."}));
        QCOMPARE(lines[0].start, kSecond / 10);
        QVERIFY(lines[0].start + lines[0].duration < 5 * kSecond / 2); // not through the pause
        QCOMPARE(lines[1].start, 4 * kSecond);
        for (int i = 1; i < lines.size(); ++i) QVERIFY(lines[i].start >= lines[i - 1].start + lines[i - 1].duration);

        QCOMPARE(texts(captionsFromWords({word(0, 0.5, " Yes."), word(0.5, 1, " It"), word(1, 1.5, " is.")}, {}, 50, 0)), QStringList{"Yes. It is."}); // too short to stand alone
        QCOMPARE(captionsFromWords({word(0, 0.1, " Yes.")}, {}, 50, 0)[0].duration, 7 * kSecond / 10); // long enough to read
        QVERIFY(captionsFromWords({}, levels, 50, 0.02).isEmpty());
        // As the recognizer really answered once: half of the sentence in no time.
        const auto rushed = captionsFromWords({word(1, 1, " First,"), word(1, 1, " mix"), word(1, 1, " the"), word(1, 1, " flour"), word(1, 1.1, " with"), word(1.1, 1.7, " water"), word(1.7, 2.2, " and"),
                                               word(2.2, 2.4, " a"), word(2.4, 3.6, " little"), word(3.6, 4.5, " salt.")}, {}, 50, 0);
        QCOMPARE(rushed.size(), 2);
        for (const auto& l : rushed) QVERIFY(l.duration > 3 * kSecond / 2);
        // Without spaces a whole sentence comes as one word.
        const auto japanese = captionsFromWords({word(0, 9, "今日は皆さんに家で美味しいパンを焼く方法をお見せしたいと思いますのでどうぞ最後までゆっくりご覧くださいね")}, {}, 50, 0);
        QCOMPARE(japanese.size(), 2);
        for (const auto& l : japanese) QVERIFY(l.text.size() <= 42 && !l.text.contains(' '));
    }

    void everyStyle_data()
    {
        QTest::addColumn<int>("index");
        for (int i = 0; i < captionStyles().size(); ++i) QTest::newRow(qPrintable(captionStyles()[i].id)) << i;
    }
    void everyStyle()
    {
        QFETCH(int, index);
        const auto& look = captionStyles()[index].look;
        QFont font(look.family);
        font.setWeight(QFont::Weight(look.weight ? look.weight : look.bold ? 700 : 400));
        QCOMPARE(QFontInfo(font).family(), look.family); // and not another one in its place
        QCOMPARE(QFontInfo(font).weight(), int(font.weight()));
        const QSizeF size = text::measure(look, kCanvas);
        QVERIFY(size.width() < kCanvas.width() && size.height() < kCanvas.height() * 0.4);
        QList<QImage> seen;
        for (TimeUs t = 0; t < 3 * kSecond; t += 120000) {
            const auto moment = text::momentAt(look, t, 3 * kSecond);
            const QImage img = text::render(look, kCanvas, 1, moment);
            QCOMPARE(img.size(), size.toSize()); // or it would jump
            QVERIFY2(ink(img) > 0.2, qPrintable(QString::number(t))); // never nothing
            if (!look.background) QVERIFY2(!touchesEdge(img), qPrintable(QString::number(t)));
            if (seen.isEmpty() || seen.last() != img) seen.append(img);
        }
        QVERIFY2((seen.size() > 1) == (look.motion != TextMotion::None), qPrintable(QString::number(seen.size())));
        QCOMPARE(text::render(look, kCanvas, 1), text::render(look, kCanvas, 1));
    }

    void wordsTakeTurns()
    {
        TextStyle s{.text = "one three seventeen", .size = 100, .shadow = false, .motion = TextMotion::Highlight, .accentColor = Qt::red};
        // Longer words get more time, and every word gets some.
        int last = -1;
        QHash<int, int> frames;
        for (TimeUs t = 0; t < 3 * kSecond; t += 33333) {
            const int word = text::momentAt(s, t, 3 * kSecond).word;
            QVERIFY(word == last || word == last + 1);
            last = word;
            ++frames[word];
        }
        QCOMPARE(last, 2);
        QVERIFY(frames[0] > 5 && frames[0] < frames[1] && frames[1] < frames[2]);
        const auto at = [&](int word, int step = text::Moment::kSteps) { return text::render(s, kCanvas, 1, {word, step}); };
        const int first = count(at(0), Qt::red), third = count(at(2), Qt::red);
        QVERIFY(first > 100 && third > first);
        QVERIFY(count(at(0), Qt::white) > third * 0.9);

        s.motion = TextMotion::Fill;
        QVERIFY(count(at(1, 0), Qt::red) < count(at(1, 5), Qt::red) && count(at(1, 5), Qt::red) < count(at(1), Qt::red));
        QVERIFY(count(at(2), Qt::white) < 100); // all of it by the end
        s.motion = TextMotion::Box;
        QVERIFY(count(at(0), Qt::red) > 2 * first);
        s.motion = TextMotion::Reveal;
        QVERIFY(ink(at(0)) < ink(at(1)) && ink(at(1)) < ink(at(2)));
        QCOMPARE(at(2), text::render(s, kCanvas, 1));
        s.motion = TextMotion::Type;
        QVERIFY(ink(at(1)) < ink(at(4)) && ink(at(4)) < ink(at(12)));
        QCOMPARE(text::momentAt(s, 0, 3 * kSecond).word, 1);
        QCOMPARE(text::momentAt(s, 2900000, 3 * kSecond), text::Moment{});
        s.motion = TextMotion::OneWord;
        QVERIFY(at(0).width() < text::render(TextStyle{.text = s.text, .size = 100}, kCanvas, 1).width());
        QVERIFY(ink(at(0)) < ink(at(2)));
    }

    void otherLanguagesAndOddTexts()
    {
        const QString samples[] = {QString::fromUtf8("আমার সোনার বাংলা"), QString::fromUtf8("مرحبا بكم في العالم"), QString::fromUtf8("字幕很有用"), QString::fromUtf8("Party 🎉 time 😀"),
                                   "a", "  spaces   everywhere  ", "two\nlines", QString("long").repeated(60)};
        for (const auto& sample : samples)
            for (int m = 0; m <= int(TextMotion::Type); ++m) {
                const TextStyle s{.text = sample, .size = 80, .outline = 0.05, .glow = 0.5, .capitals = true, .motion = TextMotion(m), .caption = "x"};
                for (const TimeUs t : {TimeUs(0), kSecond * 6 / 10}) QVERIFY2(ink(text::render(s, kCanvas, 0.3, text::momentAt(s, t, kSecond))) > 0.05, qPrintable(sample));
            }
        for (int m = 0; m <= int(TextMotion::Type); ++m) { // nothing to show, and nothing to trip over
            const TextStyle s{.text = " \n ", .motion = TextMotion(m)};
            QVERIFY(!text::render(s, kCanvas, 1, text::momentAt(s, 0, kSecond)).isNull());
        }
    }

    void inTheVideo()
    {
        QString error;
        auto device = D3DDevice::create(&error);
        QVERIFY2(device, qPrintable(error));
        const auto compositor = Compositor::create(std::move(device), &error);
        QVERIFY2(compositor, qPrintable(error));
        const auto target = RenderTarget::create(compositor->device().device.Get(), 1280, 720);
        const auto render = [&](const Project& p, TimeUs t) {
            compositor->render(p, t, target);
            return target.toImage(compositor->device().context.Get());
        };
        Project p = Project::create();
        const auto ids = ops::addCaptions(p, {{kSecond, 2 * kSecond, "first second third"}}, *captionStyle("moving-box"));
        QCOMPARE(ids.size(), 1);
        const QColor box = captionStyle("moving-box")->look.accentColor;
        const auto place = [&](TimeUs t) { // of the box
            const QImage img = render(p, t);
            double x = 0;
            int n = 0;
            for (int j = 0; j < img.height(); ++j)
                for (int i = 0; i < img.width(); ++i)
                    if (const QColor c = img.pixelColor(i, j); std::abs(c.red() - box.red()) + std::abs(c.green() - box.green()) + std::abs(c.blue() - box.blue()) < 12) {
                        x += i;
                        ++n;
                        if (j < img.height() / 2) return -1.0; // it belongs in the lower half
                    }
            return n > 200 ? x / n : 0.0;
        };
        QCOMPARE(place(kSecond / 2), 0.0);
        const double a = place(kSecond + 100000), b = place(2 * kSecond), c = place(3 * kSecond - 100000);
        QVERIFY2(a > 300 && b > a + 100 && c > b + 100 && c < 1000, qPrintable(QStringLiteral("%1 %2 %3").arg(a).arg(b).arg(c)));
        QCOMPARE(place(3 * kSecond), 0.0);
        // The same picture for the same time, whatever was shown before.
        const QImage again = render(p, 2 * kSecond);
        (void)render(p, kSecond);
        QCOMPARE(render(p, 2 * kSecond), again);
    }

    void speed()
    {
        // New pictures are drawn while the video plays.
        for (const auto& style : captionStyles()) {
            QElapsedTimer timer;
            (void)text::render(style.look, kCanvas, 1);
            timer.start();
            for (int i = 0; i < 5; ++i) (void)text::render(style.look, kCanvas, 1, {0, i * 2});
            const double ms = double(timer.nsecsElapsed()) / 5e6;
            QVERIFY2(ms < 25, qPrintable(QStringLiteral("%1: %2 ms").arg(style.id).arg(ms)));
        }
        // Much text without spaces, as in some languages.
        const TextStyle s{.text = QString("long").repeated(60), .outline = 0.05, .glow = 0.5};
        qint64 best = 1000000;
        for (int i = 0; i < 3; ++i) { // the computer may be busy with something else
            QElapsedTimer timer;
            timer.start();
            (void)text::render(s, kCanvas, 1);
            best = std::min(best, timer.elapsed());
        }
        QVERIFY2(best < 300, qPrintable(QString::number(best)));
    }

    void previews()
    {
        const auto previews = CaptionPreviews::render({160, 100});
        for (const auto& style : captionStyles()) {
            const auto frames = previews.frames.value(style.id);
            QCOMPARE(frames.size(), CaptionPreviews::kFrames);
            const bool moves = std::any_of(frames.cbegin(), frames.cend(), [&](const QImage& f) { return f != frames.first(); });
            QCOMPARE(moves, style.look.motion != TextMotion::None);
        }
    }

    void contactSheet()
    {
        // For looking at: all styles, if asked for.
        const QString out = qEnvironmentVariable("FRAMEWRIGHT_CAPTION_SHEET");
        if (out.isEmpty()) QSKIP("Set FRAMEWRIGHT_CAPTION_SHEET to a folder to get a picture of all styles.");
        constexpr int kColumns = 3, w = 420, h = 120;
        const int rows = int(captionStyles().size() + 1) / 2;
        QImage sheet(2 * (kColumns * w + 10), rows * h, QImage::Format_RGB32);
        QPainter p(&sheet);
        QLinearGradient sky(0, 0, sheet.width(), 0);
        for (int i = 0; i <= 8; ++i) sky.setColorAt(i / 8.0, i % 2 ? QColor(0x7e, 0xa8, 0x8a) : QColor(0x3a, 0x4b, 0x66));
        p.fillRect(sheet.rect(), sky);
        for (int i = 0; i < captionStyles().size(); ++i) {
            const auto& style = captionStyles()[i];
            for (int k = 0; k < kColumns; ++k) {
                const TimeUs t = k == 0 ? 60000 : k * 1300000;
                const QImage img = text::render(style.look, kCanvas, 0.42, text::momentAt(style.look, t, 3 * kSecond));
                p.drawImage(QPointF(i % 2 * (kColumns * w + 10) + k * w + (w - img.width()) / 2.0, i / 2 * h + (h - img.height()) / 2.0), img);
            }
            p.setPen(Qt::white);
            p.drawText(i % 2 * (kColumns * w + 10) + 4, i / 2 * h + 12, style.name);
        }
        p.end();
        QVERIFY(sheet.save(out + "/captions.png"));
    }
};

QTEST_MAIN(TestCaptions)
#include "test_captions.moc"
