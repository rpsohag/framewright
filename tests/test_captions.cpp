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
