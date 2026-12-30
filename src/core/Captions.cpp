#include "core/Captions.h"

#include <QRegularExpression>
#include <QStringDecoder>
#include <algorithm>
#include <cmath>
#include <limits>

namespace fw {
namespace {

constexpr qsizetype kLongLine = 42; ///< characters; what is usual for subtitles

QList<CaptionStyle> makeStyles()
{
    // Only fonts that come with Windows 10 and 11.
    const QString ui = "Segoe UI";
    constexpr int kBlack = 900, kSemibold = 600, kLight = 300;
    const QColor white = Qt::white, ink(0x10, 0x10, 0x14), yellow(0xff, 0xd9, 0x2e);
    const QString basic = "Basic", words = "Word by word", bold = "Bold and social", glow = "Glow", playful = "Playful", elegant = "Elegant";
    return {
        {"classic", "Classic", basic, "outline white subtitle film simple",
         {.text = "Every story starts somewhere", .family = ui, .size = 62, .shadow = false, .outline = 0.07, .outlineColor = ink}},
        {"dark-bar", "Dark bar", basic, "background box black readable",
         {.text = "Here is how it works", .family = ui, .size = 56, .shadow = false, .background = true, .backgroundColor = QColor(0, 0, 0, 185), .weight = kSemibold}},
        {"white-label", "White label", basic, "background box light clean",
         {.text = "Three things to know", .family = ui, .size = 56, .color = ink, .shadow = false, .background = true, .backgroundColor = QColor(255, 255, 255, 240), .weight = kSemibold}},
        {"yellow-film", "Yellow film", basic, "outline movie subtitle cinema",
         {.text = "Meanwhile, back at home", .family = "Arial", .size = 58, .color = yellow, .bold = false, .shadow = false, .outline = 0.06, .outlineColor = ink}},
        {"soft-shadow", "Soft shadow", basic, "simple plain clean",
         {.text = "A quiet little moment", .family = ui, .size = 60, .glow = 0.45, .glowColor = QColor(0, 0, 0, 220), .weight = kSemibold}},

        {"highlight", "Highlight", words, "karaoke colour yellow follow",
         {.text = "Watch the words light up", .family = ui, .size = 66, .shadow = false, .outline = 0.07, .outlineColor = ink, .weight = kBlack, .motion = TextMotion::Highlight, .accentColor = yellow}},
        {"moving-box", "Moving box", words, "karaoke background follow purple",
         {.text = "Follow along with me", .family = ui, .size = 64, .shadow = false, .outline = 0.045, .outlineColor = ink, .weight = kBlack, .motion = TextMotion::Box, .accentColor = QColor(0x7c, 0x3a, 0xed)}},
        {"karaoke", "Karaoke", words, "sing song music lyrics fill",
         {.text = "Sing it back to me", .family = ui, .size = 66, .shadow = false, .outline = 0.07, .outlineColor = QColor(0x1b, 0x12, 0x40), .weight = kBlack, .motion = TextMotion::Fill, .accentColor = QColor(0x3d, 0xe0, 0xff)}},
        {"one-word", "One word", words, "single big fast shorts reels",
         {.text = "This changes everything today", .family = ui, .size = 120, .shadow = false, .outline = 0.06, .outlineColor = ink, .weight = kBlack, .capitals = true, .motion = TextMotion::OneWord}},
        {"build-up", "Build up", words, "reveal appear one after another",
         {.text = "And then it all makes sense", .family = ui, .size = 64, .shadow = false, .outline = 0.06, .outlineColor = ink, .weight = kBlack, .motion = TextMotion::Reveal}},

        {"loud", "Loud", bold, "impact meme capitals outline",
         {.text = "Wait for it", .family = "Impact", .size = 92, .bold = false, .shadow = false, .outline = 0.08, .outlineColor = ink, .capitals = true, .motion = TextMotion::Pop}},
        {"big-yellow", "Big yellow", bold, "capitals shorts reels creator",
         {.text = "You need to see this", .family = ui, .size = 80, .color = yellow, .shadow = false, .outline = 0.09, .outlineColor = ink, .weight = kBlack, .capitals = true, .motion = TextMotion::Pop}},
        {"red-punch", "Red punch", bold, "sale alert background capitals",
         {.text = "Only this week", .family = ui, .size = 70, .shadow = false, .background = true, .backgroundColor = QColor(0xe1, 0x1d, 0x2e), .weight = kBlack, .capitals = true, .motion = TextMotion::Pop}},
        {"headline", "Headline", bold, "news breaking bar blue",
         {.text = "Breaking news", .family = "Bahnschrift", .size = 68, .shadow = false, .background = true, .backgroundColor = QColor(0x0f, 0x3d, 0x91, 240), .capitals = true}},
        {"green-pop", "Green pop", bold, "highlight capitals money business tips",
         {.text = "Save this for later", .family = ui, .size = 74, .shadow = false, .outline = 0.08, .outlineColor = ink, .weight = kBlack, .capitals = true, .motion = TextMotion::Highlight, .accentColor = QColor(0x4a, 0xf2, 0x6d)}},

        {"neon-pink", "Neon pink", glow, "light night club",
         {.text = "Good vibes only", .family = ui, .size = 74, .color = QColor(0xff, 0xe3, 0xf4), .shadow = false, .glow = 0.9, .glowColor = QColor(0xff, 0x2d, 0xa0), .weight = kSemibold}},
        {"neon-blue", "Neon blue", glow, "light night cyber game",
         {.text = "Welcome to the future", .family = "Bahnschrift", .size = 72, .color = QColor(0xe2, 0xfa, 0xff), .bold = false, .shadow = false, .glow = 0.9, .glowColor = QColor(0x12, 0x9c, 0xff)}},
        {"golden", "Golden", glow, "light warm luxury award",
         {.text = "A night to remember", .family = "Georgia", .size = 70, .color = QColor(0xff, 0xe9, 0xb0), .shadow = false, .glow = 0.7, .glowColor = QColor(0xd9, 0x7e, 0x06)}},
        {"neon-words", "Neon words", glow, "light highlight follow karaoke green",
         {.text = "Turn the music up", .family = ui, .size = 70, .shadow = false, .glow = 0.8, .glowColor = QColor(0x8b, 0x2b, 0xff), .weight = kBlack, .motion = TextMotion::Highlight, .accentColor = QColor(0x7d, 0xff, 0x9a)}},

        {"bubblegum", "Bubblegum", playful, "pink cute kids sweet",
         {.text = "So cute I can't even", .family = "Comic Sans MS", .size = 70, .color = QColor(0xff, 0x4f, 0x9a), .shadow = false, .outline = 0.1, .outlineColor = white, .motion = TextMotion::Pop}},
        {"comic", "Comic", playful, "cartoon kids funny yellow",
         {.text = "Oops, not again!", .family = "Comic Sans MS", .size = 66, .color = ink, .shadow = false, .background = true, .backgroundColor = QColor(0xff, 0xe0, 0x3d), .motion = TextMotion::Pop}},
        {"handwritten", "Handwritten", playful, "pen notes diary vlog",
         {.text = "Notes from my trip", .family = "Segoe Print", .size = 60, .shadow = false, .outline = 0.045, .outlineColor = ink}},
        {"ocean", "Ocean", playful, "blue summer travel fun",
         {.text = "Take me to the beach", .family = "Trebuchet MS", .size = 68, .color = QColor(0x0b, 0x8a, 0xd9), .shadow = false, .outline = 0.09, .outlineColor = white, .motion = TextMotion::Reveal}},

        {"serif", "Serif", elegant, "italic wedding quote book",
         {.text = "The best is yet to come", .family = "Georgia", .size = 62, .bold = false, .italic = true, .glow = 0.3, .glowColor = QColor(0, 0, 0, 200)}},
        {"script", "Script", elegant, "wedding love handwriting romantic",
         {.text = "Forever starts today", .family = "Segoe Script", .size = 66, .bold = false, .glow = 0.35, .glowColor = QColor(0, 0, 0, 200)}},
        {"typewriter", "Typewriter", elegant, "typing old letter code story",
         {.text = "Dear diary, today was different", .family = "Courier New", .size = 56, .shadow = false, .background = true, .backgroundColor = QColor(0x14, 0x14, 0x16, 205), .motion = TextMotion::Type}},
        {"small-print", "Small print", elegant, "minimal thin light quiet credits",
         {.text = "Filmed on a Sunday afternoon", .family = ui, .size = 46, .glow = 0.3, .glowColor = QColor(0, 0, 0, 200), .weight = kLight}},
    };
}

} // namespace

const QList<CaptionStyle>& captionStyles()
{
    static const QList<CaptionStyle> styles = [] {
        auto all = makeStyles();
        for (auto& s : all) s.look.caption = s.id;
        return all;
    }();
    return styles;
}

const CaptionStyle* captionStyle(const QString& id)
{
    for (const auto& s : captionStyles())
        if (s.id == id) return &s;
    return nullptr;
}

void applyCaptionStyle(TextStyle& text, const CaptionStyle& style)
{
    const QString words = text.text;
    text = style.look;
    text.text = words;
}

QList<TextWord> textWords(const QString& text)
{
    QList<TextWord> out;
    for (qsizetype i = 0; i < text.size();) {
        if (text[i].isSpace()) {
            ++i;
            continue;
        }
        const qsizetype from = i;
        while (i < text.size() && !text[i].isSpace()) ++i;
        out.append({from, i - from});
    }
    return out;
}

TimeUs wordStart(const QList<TextWord>& words, qsizetype i, TimeUs duration)
{
    double before = 0, all = 0;
    for (qsizetype w = 0; w < words.size(); ++w) {
        const double part = double(words[w].length) + 2; // short words take time too
        if (w < i) before += part;
        all += part;
    }
    return all > 0 ? TimeUs(double(duration) * before / all) : 0;
}

bool followsWords(TextMotion motion) { return motion != TextMotion::None && motion != TextMotion::Pop; }

bool isSubtitleFile(const QString& path) { return path.endsWith(".srt", Qt::CaseInsensitive) || path.endsWith(".vtt", Qt::CaseInsensitive); }

QList<CaptionLine> captionsOf(const Project& p)
{
    QList<CaptionLine> out;
    for (const auto& t : p.tracks) {
        if (t.hidden) continue;
        for (const auto& c : t.clips) {
            if (!isCaption(c)) continue;
            QStringList lines; // an empty one would end the caption in the file
            for (const auto& line : c.text.text.split('\n'))
                if (!line.trimmed().isEmpty()) lines.append(line.trimmed());
            if (!lines.isEmpty()) out.append({c.start, c.duration, lines.join('\n')});
        }
    }
    std::stable_sort(out.begin(), out.end(), [](const CaptionLine& a, const CaptionLine& b) { return a.start < b.start; });
    return out;
}

QByteArray writeSubtitles(const QList<CaptionLine>& lines, const QString& path)
{
    const bool vtt = path.endsWith(".vtt", Qt::CaseInsensitive);
    const auto time = [&](TimeUs t) {
        const auto ms = (t + 500) / 1000;
        const auto two = [](std::int64_t v) { return QStringLiteral("%1").arg(v, 2, 10, QLatin1Char('0')); };
        return QStringLiteral("%1:%2:%3%4%5").arg(two(ms / 3600000), two(ms / 60000 % 60), two(ms / 1000 % 60), vtt ? QStringLiteral(".") : QStringLiteral(",")).arg(ms % 1000, 3, 10, QLatin1Char('0'));
    };
    QString out = vtt ? QStringLiteral("WEBVTT\n\n") : QString();
    int number = 0;
    for (const auto& line : lines) {
        // Players show an escaped character in SubRip files as it is written.
        const QString text = vtt ? QString(line.text).replace('&', "&amp;").replace('<', "&lt;").replace('>', "&gt;") : line.text;
        out += QStringLiteral("%1\n%2 --> %3\n").arg(++number).arg(time(line.start), time(line.start + line.duration)) + text + QStringLiteral("\n\n");
    }
    if (!vtt) out.replace('\n', "\r\n"); // what old players expect
    return out.toUtf8();
}

QList<CaptionLine> readSubtitles(const QByteArray& file)
{
    // Mostly UTF-8; old files are in the code page of the computer they were made on.
    QString text;
    if (const auto encoding = QStringConverter::encodingForData(file)) {
        text = QStringDecoder(*encoding).decode(file);
    } else {
        QStringDecoder utf8(QStringConverter::Utf8);
        text = utf8.decode(file);
        if (utf8.hasError()) text = QString::fromLocal8Bit(file);
    }
    static const QRegularExpression times(R"(^\s*(?:(\d{1,3}):)?(\d{1,2}):(\d{1,2})[.,](\d{1,3})\s*-->\s*(?:(\d{1,3}):)?(\d{1,2}):(\d{1,2})[.,](\d{1,3}))");
    static const QRegularExpression tags(R"(<[^>]*>|\{\\[^}]*\})"), lineEnds(R"(\r\n|\r|\n)");
    const auto at = [](const QRegularExpressionMatch& m, int g) {
        const auto ms = m.captured(g + 3).leftJustified(3, '0').toLongLong();
        return ((m.captured(g).toLongLong() * 60 + m.captured(g + 1).toLongLong()) * 60 + m.captured(g + 2).toLongLong()) * kSecond + ms * 1000;
    };
    QList<CaptionLine> all;
    const auto lines = text.split(lineEnds);
    for (qsizetype i = 0; i < lines.size(); ++i) {
        const auto m = times.match(lines[i]);
        if (!m.hasMatch()) continue;
        CaptionLine c{.start = at(m, 1), .duration = at(m, 5) - at(m, 1)};
        QStringList words;
        while (i + 1 < lines.size() && !lines[i + 1].trimmed().isEmpty() && !times.match(lines[i + 1]).hasMatch()) words.append(lines[++i]);
        c.text = words.join('\n').remove(tags).replace("&nbsp;", " ").replace("&lt;", "<").replace("&gt;", ">").replace("&amp;", "&").trimmed();
        if (c.duration > 0 && c.start < 24 * 3600 * kSecond && !c.text.isEmpty()) all.append(c);
    }
    std::stable_sort(all.begin(), all.end(), [](const CaptionLine& a, const CaptionLine& b) { return a.start < b.start; });
    QList<CaptionLine> out;
    for (const auto& c : all) {
        if (!out.isEmpty()) {
            auto& last = out.last();
            if (c.start == last.start) { // two people talking
                last.text += '\n' + c.text;
                last.duration = std::max(last.duration, c.duration);
                continue;
            }
            last.duration = std::min(last.duration, c.start - last.start);
        }
        out.append(c);
    }
    return out;
}

QList<CaptionLine> captionsFromWords(const QList<CaptionLine>& words, const std::vector<float>& levels, int levelsPerSecond, double silence)
{
    constexpr TimeUs kPause = 7 * kSecond / 10, kShortest = 7 * kSecond / 10, kStay = 3 * kSecond / 10;
    constexpr qsizetype kLongWord = 24; // Chinese and Japanese are written without spaces
    struct Word {
        QString text;
        TimeUs start, end;
        bool space;
    };
    QList<Word> list;
    for (const auto& w : words) {
        const QString text = w.text.simplified();
        // Descriptions such as [Music] are not speech.
        if (text.isEmpty() || QStringLiteral("[(♪*").contains(text[0]) || QStringLiteral("])♪*").contains(text.back())) continue;
        const qsizetype parts = (text.size() + kLongWord - 1) / kLongWord;
        for (qsizetype i = 0; i < parts; ++i) {
            const qsizetype a = text.size() * i / parts, b = text.size() * (i + 1) / parts;
            list.append({text.mid(a, b - a), w.start + w.duration * i / parts, w.start + w.duration * (i + 1) / parts, i == 0});
        }
    }
    /// Leaves out the quiet at both ends. False if there is nothing else.
    const auto tighten = [&](TimeUs& start, TimeUs& end) {
        if (levels.empty()) return true;
        const TimeUs step = kSecond / levelsPerSecond;
        const auto count = qsizetype(levels.size());
        auto a = std::min<qsizetype>(start / step, count), b = std::min<qsizetype>((end + step - 1) / step, count);
        while (a < b && levels[std::size_t(a)] < silence) ++a;
        while (b > a && levels[std::size_t(b - 1)] < silence) --b;
        if (a >= b) return false;
        start = std::max(start, a * step);
        end = std::max(start + 1, std::min(end, b * step));
        return true;
    };
    for (auto& w : list) (void)tighten(w.start, w.end); // the word before a pause often seems to last through it
    const auto length = [&](qsizetype from, qsizetype to) {
        qsizetype n = 0;
        for (auto i = from; i < to; ++i) n += list[i].text.size() + (i > from && list[i].space);
        return n;
    };
    const auto ends = [&](qsizetype i, const QString& marks) { return marks.contains(list[i].text.back()); };
    const QString sentence = QStringLiteral(".?!…。？！।"), clause = sentence + QStringLiteral(",;:،、，");

    QList<CaptionLine> out;
    const auto add = [&](qsizetype from, qsizetype to) {
        QString text;
        for (auto i = from; i < to; ++i) text += (i > from && list[i].space ? QStringLiteral(" ") : QString()) + list[i].text;
        TimeUs start = list[from].start, end = std::max(list[to - 1].end, start + 1);
        if (!tighten(start, end)) return;
        out.append({start, end - start, text});
    };
    for (qsizetype from = 0; from < list.size();) {
        qsizetype to = from + 1;
        while (to < list.size() && list[to].start - list[to - 1].end < kPause) {
            // A very short sentence shares its caption with the next one.
            if (ends(to - 1, sentence) && length(from, to) > 14) break;
            ++to;
        }
        while (length(from, to) > kLongLine) {
            const qsizetype all = length(from, to), ideal = all / ((all + kLongLine - 1) / kLongLine);
            qsizetype cut = from + 1;
            double best = 1e9;
            for (auto i = from + 1; i < to && length(from, i) <= kLongLine; ++i) {
                const double off = std::abs(double(length(from, i) - ideal)) - (ends(i - 1, clause) ? 12 : 0);
                if (off < best) {
                    best = off;
                    cut = i;
                }
            }
            // The time of a word can be far off. If somebody would have had to speak impossibly fast, the length of the words tells
            // better where the line ends.
            const TimeUs start = list[from].start, end = std::max(list[to - 1].end, start + 1);
            const auto before = length(from, cut);
            const auto tooFast = [](qsizetype letters, TimeUs time) { return time * 25 < letters * kSecond; };
            if (tooFast(before, list[cut].start - start) || tooFast(all - before, end - list[cut].start)) {
                const TimeUs at = start + (end - start) * before / all;
                for (auto i = from; i < cut; ++i) list[i].start = std::min(list[i].start, at), list[i].end = std::min(list[i].end, at);
                for (auto i = cut; i < to; ++i) list[i].start = std::max(list[i].start, at), list[i].end = std::max(list[i].end, at);
                list[cut - 1].end = at;
            }
            add(from, cut);
            from = cut;
        }
        add(from, to);
        from = to;
    }
    // Long enough to read, but never into the next one.
    for (qsizetype i = 0; i < out.size(); ++i) {
        auto& c = out[i];
        if (i > 0) {
            const TimeUs late = out[i - 1].start + out[i - 1].duration - c.start;
            if (late > 0) c.start += late, c.duration = std::max<TimeUs>(1, c.duration - late);
        }
        TimeUs room = std::numeric_limits<TimeUs>::max();
        if (i + 1 < out.size()) room = std::max<TimeUs>(c.duration, out[i + 1].start - c.start);
        c.duration = std::min(room, std::max(c.duration + kStay, kShortest));
    }
    return out;
}

QList<CaptionLine> captionsFromText(const QString& text, TimeUs start)
{
    QList<CaptionLine> out;
    const auto add = [&](const QString& words) {
        const TimeUs time = std::clamp<TimeUs>(kSecond * 4 / 10 + words.size() * kSecond * 65 / 1000, kSecond * 12 / 10, 6 * kSecond);
        out.append({start, time, words});
        start += time;
    };
    for (const auto& line : text.split('\n')) {
        QString rest = line.simplified();
        while (rest.size() > kLongLine) {
            // Parts of about the same length, preferably ending where a sentence pauses.
            const qsizetype parts = (rest.size() + kLongLine - 1) / kLongLine, ideal = rest.size() / parts;
            qsizetype cut = -1;
            double best = 1e9;
            for (qsizetype i = rest.indexOf(' '); i > 0 && i <= kLongLine; i = rest.indexOf(' ', i + 1)) {
                const double off = std::abs(double(i - ideal)) - (QStringLiteral(".,;:!?").contains(rest[i - 1]) ? 12 : 0);
                if (off < best) {
                    best = off;
                    cut = i;
                }
            }
            if (cut < 0) cut = rest.indexOf(' '); // one very long word
            if (cut < 0) break;
            add(rest.left(cut));
            rest = rest.mid(cut + 1);
        }
        if (!rest.isEmpty()) add(rest);
    }
    return out;
}

} // namespace fw
