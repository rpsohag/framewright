#include "render/ClipLayout.h"

#include "core/Captions.h"

#include <QFont>
#include <QFontMetricsF>
#include <QGlyphRun>
#include <QPainter>
#include <QPainterPath>
#include <QRawFont>
#include <QTextLayout>
#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <vector>

namespace fw {

QTransform clipTransform(const Clip& c, QSizeF canvas)
{
    QTransform t;
    t.translate(canvas.width() * (0.5 + c.posX), canvas.height() * (0.5 + c.posY));
    t.rotate(c.rotation);
    t.scale(c.scale, c.scale);
    return t;
}

QSizeF contentSize(const Project& p, const Clip& c, QSizeF canvas)
{
    if (c.type == ClipType::Text) return text::measure(c.text, canvas);
    const auto* a = p.asset(c.assetId);
    if (!a || a->width <= 0 || a->height <= 0) return canvas;
    return QSizeF(a->width, a->height).scaled(canvas, Qt::KeepAspectRatio);
}

QRectF contentRect(const Project& p, const Clip& c, QSizeF canvas)
{
    const QSizeF s = contentSize(p, c, canvas);
    return {s.width() * (c.cropLeft - 0.5), s.height() * (c.cropTop - 0.5), s.width() * (1 - c.cropLeft - c.cropRight), s.height() * (1 - c.cropTop - c.cropBottom)};
}

QPolygonF clipQuad(const Project& p, const Clip& c, QSizeF canvas)
{
    const QRectF r = contentRect(p, c, canvas);
    return clipTransform(c, canvas).map(QPolygonF(QList<QPointF>{r.topLeft(), r.topRight(), r.bottomRight(), r.bottomLeft()}));
}

void fitToCanvas(const Project& p, Clip& c, bool cover)
{
    const QSizeF canvas(p.width, p.height);
    const QRectF r = contentRect(p, c, canvas);
    const double across = canvas.width() / r.width(), down = canvas.height() / r.height();
    c.scale = std::clamp(cover ? std::max(across, down) : std::min(across, down), 0.01, 20.0);
    c.posX = c.posY = 0;
    const QPointF off = clipTransform(c, canvas).map(r.center()) - QPointF(canvas.width() / 2, canvas.height() / 2);
    c.posX = -off.x() / canvas.width();
    c.posY = -off.y() / canvas.height();
}

namespace text {
namespace {

/// A text broken into lines.
struct Flow {
    std::unique_ptr<QTextLayout> layout;
    QSizeF size;
};

Flow flow(QString text, const QFont& font, double wrap, int align)
{
    Flow f;
    text.replace(QLatin1Char('\n'), QChar(QChar::LineSeparator));
    f.layout = std::make_unique<QTextLayout>(text, font);
    QTextOption option(Qt::AlignLeft | Qt::AlignAbsolute);
    option.setWrapMode(QTextOption::WordWrap);
    f.layout->setTextOption(option);
    const double leading = QFontMetricsF(font).leading();
    double y = -leading, width = 0;
    f.layout->beginLayout();
    for (auto line = f.layout->createLine(); line.isValid(); line = f.layout->createLine()) {
        line.setLineWidth(wrap);
        y = std::ceil(y + leading);
        line.setPosition({0, y});
        y += line.height();
        width = std::max(width, line.naturalTextWidth());
    }
    f.layout->endLayout();
    f.size = QSizeF(std::ceil(width) + 2, std::ceil(y));
    for (int i = 0; i < f.layout->lineCount(); ++i) {
        auto line = f.layout->lineAt(i);
        line.setPosition({(f.size.width() - line.naturalTextWidth()) * align / 2, line.y()});
    }
    return f;
}

struct Setup {
    QFont font;
    double em = 0; ///< size of the letters in pixels
    double wrap = 0;
    double pad = 0;
    QList<TextWord> words;
    QSizeF text;
    QSizeF total;
};

Setup setup(const TextStyle& s, QSizeF canvas, double scale)
{
    Setup l;
    l.em = s.size * std::min(canvas.width(), canvas.height()) / 1080.0 * scale;
    l.font = QFont(s.family);
    l.font.setPixelSize(std::clamp(int(std::lround(l.em)), 1, 4000));
    l.font.setWeight(s.weight > 0 ? QFont::Weight(std::clamp(s.weight, 100, 900)) : s.bold ? QFont::Bold : QFont::Normal);
    l.font.setItalic(s.italic);
    if (s.capitals) l.font.setCapitalization(QFont::AllUppercase);
    l.font.setHintingPreference(QFont::PreferNoHinting);
    l.font.setStyleStrategy(QFont::StyleStrategy(QFont::PreferAntialias | QFont::NoSubpixelAntialias));
    l.wrap = canvas.width() * (s.caption.isEmpty() ? 0.92 : 0.84) * scale;
    l.pad = l.em * (0.3 + s.outline + s.glow * 0.4);
    l.words = textWords(s.text);
    if (s.motion == TextMotion::OneWord && !l.words.isEmpty()) {
        for (const auto& w : l.words) l.text = l.text.expandedTo(flow(s.text.mid(w.start, w.length), l.font, l.wrap, s.align).size);
    } else {
        l.text = flow(s.text.isEmpty() ? QStringLiteral(" ") : s.text, l.font, l.wrap, s.align).size;
    }
    l.total = l.text + QSizeF(2 * l.pad, 2 * l.pad);
    return l;
}

/// Three box blurs, which together are close to a Gaussian one.
void blur(QImage& img, int radius)
{
    const int w = img.width(), h = img.height();
    if (radius < 1 || w < 2 || h < 2) return;
    std::vector<uchar> line(std::size_t(std::max(w, h)) * 4);
    const auto pass = [&](uchar* first, int count, qsizetype stride) {
        const auto at = [&](int i) { return first + std::clamp(i, 0, count - 1) * stride; };
        int sum[4] = {};
        for (int i = -radius; i <= radius; ++i)
            for (int k = 0; k < 4; ++k) sum[k] += i < 0 ? 0 : i < count ? at(i)[k] : 0;
        for (int i = 0; i < count; ++i) {
            for (int k = 0; k < 4; ++k) {
                line[std::size_t(i) * 4 + std::size_t(k)] = uchar(sum[k] / (2 * radius + 1));
                sum[k] += (i + radius + 1 < count ? at(i + radius + 1)[k] : 0) - (i - radius >= 0 ? at(i - radius)[k] : 0);
            }
        }
        for (int i = 0; i < count; ++i) std::copy_n(line.data() + i * 4, 4, first + i * stride);
    };
    for (int n = 0; n < 3; ++n) {
        for (int y = 0; y < h; ++y) pass(img.scanLine(y), w, 4);
        for (int x = 0; x < w; ++x) pass(img.bits() + x * 4, h, img.bytesPerLine());
    }
}

} // namespace

Moment momentAt(const TextStyle& s, TimeUs t, TimeUs duration)
{
    if (s.motion == TextMotion::None || duration <= 0) return {};
    t = std::clamp<TimeUs>(t, 0, duration - 1);
    const auto steps = [](TimeUs since, TimeUs length) { return int(std::clamp<TimeUs>(since * Moment::kSteps / std::max<TimeUs>(1, length), 0, Moment::kSteps)); };
    if (s.motion == TextMotion::Pop) return {-1, steps(t, std::min<TimeUs>(kSecond / 4, duration / 3))};
    if (s.motion == TextMotion::Type) {
        qsizetype first = 0;
        while (first < s.text.size() && s.text[first].isSpace()) ++first;
        const auto letters = s.text.size() - first;
        if (letters <= 0) return {};
        const TimeUs time = std::max<TimeUs>(1, std::min<TimeUs>(letters * kSecond * 6 / 100, duration * 7 / 10));
        return t >= time ? Moment{} : Moment{int(first + 1 + t * letters / time)};
    }
    const auto words = textWords(s.text);
    if (words.isEmpty()) return {};
    qsizetype i = 0;
    while (i + 1 < words.size() && wordStart(words, i + 1, duration) <= t) ++i;
    const TimeUs start = wordStart(words, i, duration), length = wordStart(words, i + 1, duration) - start;
    if (s.motion == TextMotion::Fill) return {int(i), steps(t - start, length)};
    if (s.motion == TextMotion::Reveal || s.motion == TextMotion::OneWord) return {int(i), steps(t - start, std::min<TimeUs>(kSecond * 15 / 100, length / 2))};
    return {int(i)};
}

QSizeF measure(const TextStyle& style, QSizeF canvas) { return setup(style, canvas, 1).total; }

QImage render(const TextStyle& s, QSizeF canvas, double scale, Moment moment)
{
    // Keep pathological sizes within texture limits; the result is stretched to its layout size anyway.
    for (;;) {
        const QSizeF size = setup(s, canvas, scale).total;
        const double longest = std::max(size.width(), size.height());
        if (longest <= 8192 || scale < 0.01) break;
        scale *= 8000.0 / longest;
    }
    const auto l = setup(s, canvas, scale);
    QImage img(l.total.toSize().expandedTo({1, 1}), QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);

    QString shown = s.text;
    auto words = l.words;
    const bool single = s.motion == TextMotion::OneWord && !words.isEmpty();
    if (single) {
        const auto w = words[std::clamp<qsizetype>(moment.word, 0, words.size() - 1)];
        shown = s.text.mid(w.start, w.length);
        words = {{0, w.length}};
    }
    const auto lines = flow(shown, l.font, l.wrap, s.align);
    QPointF origin(l.pad, l.pad);
    if (single) origin += QPointF((l.text.width() - lines.size.width()) * s.align / 2, (l.text.height() - lines.size.height()) / 2);
    if (s.motion == TextMotion::Type && moment.word >= 0) {
        qsizetype typed = moment.word;
        while (typed < shown.size() && (shown[typed].isLowSurrogate() || shown[typed].isMark())) ++typed; // whole letters
        for (auto& w : words) w.length = std::clamp<qsizetype>(typed - w.start, 0, w.length);
    } else if (s.motion == TextMotion::Reveal && moment.word >= 0) {
        words = words.first(std::min<qsizetype>(words.size(), moment.word + 1));
    }

    const auto rectOf = [&](const TextWord& w) {
        const auto line = lines.layout->lineForTextPosition(int(w.start));
        const double a = line.cursorToX(int(w.start)), b = line.cursorToX(int(w.start + w.length));
        return QRectF(std::min(a, b), line.y(), std::abs(b - a), line.height()).translated(origin);
    };
    const double come = 1 - std::pow(1 - double(std::clamp(moment.step, 0, Moment::kSteps)) / Moment::kSteps, 2.0);
    const bool arriving = moment.step < Moment::kSteps && (s.motion == TextMotion::Pop || s.motion == TextMotion::Reveal || s.motion == TextMotion::OneWord);
    const auto arrive = [&](QPainter& p, QPointF centre) {
        p.translate(centre);
        p.scale(0.7 + 0.3 * come, 0.7 + 0.3 * come);
        p.translate(-centre);
        p.setOpacity(p.opacity() * (0.25 + 0.75 * come));
    };
    /// Draws the words, or with a thickness their outlines.
    const auto draw = [&](QPainter& p, const std::function<QColor(qsizetype)>& colour, double thickness, QPointF offset = {}) {
        for (qsizetype i = 0; i < words.size(); ++i) {
            if (words[i].length <= 0) continue;
            p.save();
            if (arriving && s.motion == TextMotion::Reveal && i == moment.word) arrive(p, rectOf(words[i]).center());
            const QColor c = colour(i);
            for (const auto& run : lines.layout->glyphRuns(int(words[i].start), int(words[i].length))) {
                p.setPen(c);
                if (thickness <= 0) {
                    p.drawGlyphRun(origin + offset, run);
                    continue;
                }
                const auto font = run.rawFont();
                const auto glyphs = run.glyphIndexes();
                const auto places = run.positions();
                // The time for one path grows with the square of its length. But if one can see through them, the outlines
                // of neighbours must not add up.
                const int together = c.alpha() < 255 || p.opacity() < 1 ? 16 : 1;
                const QPen pen(c, 2 * thickness, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
                QPainterPath path;
                for (qsizetype g = 0; g < glyphs.size(); ++g) {
                    path.addPath(font.pathForGlyph(glyphs[g]).translated(places[g] + origin + offset));
                    if ((g + 1) % together && g + 1 < glyphs.size()) continue;
                    p.strokePath(path, pen);
                    path = {};
                }
            }
            p.restore();
        }
    };

    const auto prepare = [&](QPainter& p) {
        p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);
        if (arriving && s.motion != TextMotion::Reveal) arrive(p, QPointF(l.total.width() / 2, l.total.height() / 2));
    };
    const double outline = std::clamp(s.outline, 0.0, kMaxOutline) * l.em;
    QImage halo;
    const double small = std::max(1.0, l.em * 0.05); // it is blurred anyway
    if (s.glow > 0) {
        halo = QImage((l.total / small).toSize().expandedTo({1, 1}), QImage::Format_ARGB32_Premultiplied);
        halo.fill(Qt::transparent);
        QPainter p(&halo);
        p.scale(halo.width() / l.total.width(), halo.height() / l.total.height());
        prepare(p);
        draw(p, [&](qsizetype) { return s.glowColor; }, outline + l.em * 0.035);
        p.end();
        blur(halo, std::max(1, int(std::lround(l.em * 0.12 * s.glow / small))));
    }
    QPainter p(&img);
    if (s.background) {
        p.save();
        prepare(p);
        p.setPen(Qt::NoPen);
        p.setBrush(s.backgroundColor);
        const QRectF area = single ? QRectF(origin, lines.size).adjusted(-l.pad, -l.pad, l.pad, l.pad) : QRectF(QPointF(0, 0), l.total);
        p.drawRoundedRect(area, l.em * 0.15, l.em * 0.15);
        p.restore();
    }
    if (!halo.isNull()) {
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        for (int i = 0; i < 2; ++i) p.drawImage(QRectF(QPointF(0, 0), l.total), halo);
    }
    prepare(p);
    if (s.motion == TextMotion::Box && moment.word >= 0 && moment.word < words.size()) {
        const double x = l.em * 0.14;
        p.setPen(Qt::NoPen);
        p.setBrush(s.accentColor);
        p.drawRoundedRect(rectOf(words[moment.word]).adjusted(-x, 0, x, 0), l.em * 0.16, l.em * 0.16);
    }
    if (s.shadow) {
        const double d = l.em * 0.036;
        for (const auto& [off, alpha] : {std::pair{QPointF(d, d * 1.6), 90}, {QPointF(0, d * 1.6), 45}, {QPointF(2 * d, d * 1.6), 45}, {QPointF(d, d * 2.6), 45}})
            draw(p, [&](qsizetype) { return QColor(0, 0, 0, alpha * s.color.alpha() / 255); }, outline, off);
    }
    if (outline > 0) draw(p, [&](qsizetype) { return s.outlineColor; }, outline);
    draw(p, [&](qsizetype i) {
        const bool accent = s.motion == TextMotion::Highlight ? i == moment.word : s.motion == TextMotion::Fill && i < moment.word;
        return accent ? s.accentColor : s.color;
    }, 0);
    if (s.motion == TextMotion::Fill && moment.word >= 0 && moment.word < words.size() && moment.step > 0) {
        QRectF part = rectOf(words[moment.word]);
        part.setWidth(part.width() * moment.step / Moment::kSteps);
        p.setClipRect(part);
        words = {words[moment.word]};
        draw(p, [&](qsizetype) { return s.accentColor; }, 0);
    }
    return img;
}

} // namespace text
} // namespace fw
