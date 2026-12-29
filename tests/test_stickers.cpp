#include "stickers/StickerLibrary.h"

#include <QFileInfo>
#include <QPainter>
#include <QSet>
#include <QTest>

using namespace fw;

class TestStickers : public QObject {
    Q_OBJECT

private slots:
    void listIsConsistent()
    {
        QSet<QString> ids, names;
        QMap<QString, int> perCategory;
        QString last;
        for (const auto& s : StickerLibrary::stickers()) {
            ids.insert(s.id);
            names.insert(s.name.toLower());
            for (const QChar c : s.name) QVERIFY2(c.isLetterOrNumber() || c == ' ' || c == '-', qPrintable(s.name)); // is a file name
            QVERIFY2(s.category == last || !perCategory.contains(s.category), qPrintable(s.category)); // kept together
            ++perCategory[last = s.category];
            QCOMPARE(StickerLibrary::fromPath(StickerLibrary::filePath(s)), &s);
        }
        QCOMPARE(ids.size(), StickerLibrary::stickers().size());
        QCOMPARE(names.size(), StickerLibrary::stickers().size());
        QCOMPARE(perCategory.size(), StickerLibrary::categories().size());
        for (const int n : perCategory) QVERIFY(n >= 6);
        QCOMPARE(StickerLibrary::fromPath("C:/Users/me/Pictures/stickers/Heart.png"), nullptr); // someone's own file
    }

    void search()
    {
        const auto found = [](const QString& q) {
            QStringList out;
            for (const auto& s : StickerLibrary::stickers())
                if (StickerLibrary::matches(s, q)) out.append(s.id);
            return out;
        };
        QCOMPARE(found("").size(), StickerLibrary::stickers().size());
        QVERIFY(found("DISCOUNT").contains("half-price"));
        QCOMPARE(found("birthday cake"), QStringList{"cake"});
        QVERIFY(found("thumb").contains("like"));
        QVERIFY(!found("art").contains("heart")); // the beginning of a word, not the middle
        QVERIFY(found("qwerty").isEmpty());
    }

    void everySticker_data()
    {
        QTest::addColumn<QString>("id");
        for (const auto& s : StickerLibrary::stickers()) QTest::newRow(qPrintable(s.id)) << s.id;
    }
    void everySticker()
    {
        QFETCH(QString, id);
        const QImage img = StickerLibrary::render(*StickerLibrary::find(id), 300);
        QVERIFY(!img.isNull());
        QVERIFY2(std::max(img.width(), img.height()) > 200 && std::max(img.width(), img.height()) <= 380, qPrintable(QStringLiteral("%1x%2").arg(img.width()).arg(img.height())));
        // Nothing is cut off at the sides, there is a white edge, and there is colour inside it.
        int solid = 0, white = 0, colour = 0;
        for (int y = 0; y < img.height(); ++y)
            for (int x = 0; x < img.width(); ++x) {
                const QColor c = img.pixelColor(x, y);
                const bool border = x == 0 || y == 0 || x == img.width() - 1 || y == img.height() - 1;
                QVERIFY(!border || c.alpha() < 3);
                if (c.alpha() < 250) continue;
                ++solid;
                white += c.lightness() > 250;
                colour += c.saturation() > 80 || c.lightness() < 90;
            }
        QVERIFY(solid > img.width() * img.height() / 8);
        QVERIFY(white > solid / 50);
        QVERIFY2(colour > solid / 9, qPrintable(QStringLiteral("%1 of %2").arg(colour).arg(solid)));
    }

    void filesAreMade()
    {
        const auto& s = *StickerLibrary::find("heart");
        const QString path = StickerLibrary::filePath(s);
        QFile::remove(path);
        QCOMPARE(StickerLibrary::create(s), QString());
        const QImage img(path);
        QVERIFY(img.hasAlphaChannel());
        QVERIFY(std::max(img.width(), img.height()) > 800);
        QCOMPARE(qAlpha(img.pixel(0, 0)), 0);
        const QDateTime made = QFileInfo(path).lastModified();
        QCOMPARE(StickerLibrary::create(s), QString()); // already there
        QCOMPARE(QFileInfo(path).lastModified(), made);
    }

    void contactSheet()
    {
        // For looking at: all stickers on one picture, if asked for.
        const QString out = qEnvironmentVariable("FRAMEWRIGHT_STICKER_SHEET");
        if (out.isEmpty()) QSKIP("Set FRAMEWRIGHT_STICKER_SHEET to a folder to get pictures of all stickers.");
        for (const auto& category : StickerLibrary::categories()) {
            QImage sheet(6 * 200, 2 * 210, QImage::Format_RGB32);
            sheet.fill(QColor(0x55, 0x66, 0x77));
            QPainter p(&sheet);
            p.setRenderHint(QPainter::SmoothPixmapTransform);
            p.setPen(Qt::white);
            int i = 0;
            for (const auto& s : StickerLibrary::stickers()) {
                if (s.category != category) continue;
                const QPoint at(i % 6 * 200, i / 6 * 210);
                const QImage img = StickerLibrary::render(s, 360).scaled(180, 180, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                p.drawImage(at + QPoint(100 - img.width() / 2, 95 - img.height() / 2), img);
                p.drawText(QRect(at + QPoint(0, 188), QSize(200, 18)), Qt::AlignCenter, s.name);
                ++i;
            }
            p.end();
            QVERIFY(sheet.save(out + '/' + category + ".png"));
        }
    }
};

QTEST_MAIN(TestStickers)
#include "test_stickers.moc"
