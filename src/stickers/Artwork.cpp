#include "stickers/Artwork.h"

#include <QFont>
#include <QPainterPath>
#include <QTransform>
#include <algorithm>
#include <cmath>
#include <numbers>

namespace fw::artwork {
namespace {

using B = QByteArray;

// ---- building blocks ----

B num(double v) { return B::number(v, 'f', 1); }

/// A star or burst with n points between two radii.
B burst(double cx, double cy, double outer, double inner, int n, const B& style)
{
    B points;
    for (int i = 0; i < 2 * n; ++i) {
        const double a = std::numbers::pi * (i / double(n) - 0.5), r = i % 2 ? inner : outer;
        points += num(cx + r * std::cos(a)) + ',' + num(cy + r * std::sin(a)) + ' ';
    }
    return "<polygon points='" + points + "' " + style + "/>";
}
B star(double cx, double cy, double r, const B& fill) { return burst(cx, cy, r, r * 0.5, 5, "fill='" + fill + "' stroke='" + fill + "' stroke-width='" + num(r * 0.12) + "' stroke-linejoin='round'"); }

B path(const char* d, const B& fill) { return B("<path d='") + d + "' fill='" + fill + "'/>"; }
B line(const char* d, const B& color, double width)
{
    return B("<path d='") + d + "' fill='none' stroke='" + color + "' stroke-width='" + num(width) + "' stroke-linecap='round' stroke-linejoin='round'/>";
}
B dot(double x, double y, double rx, double ry, const B& fill) { return "<ellipse cx='" + num(x) + "' cy='" + num(y) + "' rx='" + num(rx) + "' ry='" + num(ry) + "' fill='" + fill + "'/>"; }
B dot(double x, double y, double r, const B& fill) { return dot(x, y, r, r, fill); }
B box(double x, double y, double w, double h, double r, const B& fill)
{
    return "<rect x='" + num(x) + "' y='" + num(y) + "' width='" + num(w) + "' height='" + num(h) + "' rx='" + num(r) + "' ry='" + num(r) + "' fill='" + fill + "'/>";
}
/// Heavy letters as outlines, centred on x, no wider than `room` whatever fonts there are.
B words(double x, double y, double size, const B& fill, const char* text, double room)
{
    QFont font(QStringLiteral("Segoe UI"));
    font.setWeight(QFont::Black);
    font.setPixelSize(100);
    QPainterPath outline;
    outline.addText(0, 0, font, QString::fromLatin1(text));
    const QRectF r = outline.boundingRect();
    const double k = std::min(size / 100, room / std::max(1.0, r.width()));
    // Stays centred between the lines it was given if it had to shrink.
    const QTransform t = QTransform::fromScale(k, k) * QTransform::fromTranslate(x - r.center().x() * k, y - 0.35 * (size - k * 100));
    outline = t.map(outline);
    B d;
    for (int i = 0; i < outline.elementCount(); ++i) {
        const auto e = outline.elementAt(i);
        d += (e.isMoveTo() ? "M" : e.isLineTo() ? "L" : e.type == QPainterPath::CurveToElement ? "C" : " ") + B::number(e.x, 'f', 2) + ' ' + B::number(e.y, 'f', 2);
    }
    return "<path d='" + d + "' fill='" + fill + "' fill-rule='nonzero'/>";
}
B place(const B& svg, double x, double y, double scale = 1, double angle = 0)
{
    return "<g transform='translate(" + num(x) + ' ' + num(y) + ") rotate(" + num(angle) + ") scale(" + B::number(scale, 'f', 3) + ")'>" + svg + "</g>";
}
B turn(const B& svg, double angle, double cx, double cy) { return "<g transform='rotate(" + num(angle) + ' ' + num(cx) + ' ' + num(cy) + ")'>" + svg + "</g>"; }

const B kInk = "#3d2a20";
const B kDark = "#2b2e3a";
const B kWhite = "#ffffff";

/// Centred on 0,0 and about 164 wide.
B heart(const B& fill) { return path("M0 72 C-60 28 -82 -2 -82 -34 C-82 -62 -60 -80 -36 -80 C-20 -80 -7 -71 0 -58 C7 -71 20 -80 36 -80 C60 -80 82 -62 82 -34 C82 -2 60 28 0 72z", fill); }
B shinyHeart(const B& fill) { return heart(fill) + line("M-60 -34 C-60 -48 -50 -58 -37 -59", "#ffd9e2", 9); }

B face(const B& fill = "url(#face)") { return dot(100, 100, 84, fill) + dot(74, 42, 26, 11, "#fff3b0"); }
B eyes() { return dot(70, 84, 10, 14, kInk) + dot(130, 84, 10, 14, kInk) + dot(73, 79, 4, kWhite) + dot(133, 79, 4, kWhite); }
B closedEyes() { return line("M52 90 Q69 68 86 90", kInk, 8) + line("M114 90 Q131 68 148 90", kInk, 8); }
B grin()
{
    return path("M52 108 H148 A48 48 0 0 1 52 108z", "#7a2430") + path("M58 108 H142 V114 Q100 124 58 114z", kWhite) + path("M66 141 Q100 120 134 141 A48 48 0 0 1 66 141z", "#ff6b7d");
}
B cheeks() { return dot(46, 112, 12, 8, "#ff9e6b") + dot(154, 112, 12, 8, "#ff9e6b"); }
B drop(const B& fill) { return path("M0 -22 C10 -6 14 2 14 9 A14 14 0 0 1 -14 9 C-14 2 -10 -6 0 -22z", fill); }

/// A rounded button with an icon on the left.
B button(const B& fill, const char* text, double size, const B& icon, double textX = 178) { return box(8, 18, 304, 84, 42, fill) + icon + words(textX, 60 + size * 0.35, size, kWhite, text, 190); }
/// Words on a burst.
B shout(const B& outer, const B& inner, const char* text, double size, const B& color)
{
    return burst(130, 100, 0, 0, 3, "fill='none'") + "<g transform='translate(130 100) scale(1.35 1)'>" + burst(0, 0, 92, 66, 14, "fill='" + outer + "'") + burst(0, 0, 76, 56, 14, "fill='" + inner + "'") + "</g>"
        + turn(words(130, 100 + size * 0.35, size, color, text, 160), -7, 130, 100);
}

B balloon(const B& fill) { return dot(0, 0, 30, 37, fill) + path("M-6 43 L6 43 L0 34z", fill) + dot(-11, -14, 6, 10, "#ffffff"); }
B cloud(const B& fill) { return path("M56 138 H146 A32 32 0 0 0 150 74 A46 46 0 0 0 64 66 A36 36 0 0 0 56 138z", fill); }

} // namespace

QByteArray definitions()
{
    const auto gradient = [](const char* id, const char* top, const char* bottom) {
        return B("<linearGradient id='") + id + "' x1='0' y1='0' x2='0' y2='1'><stop offset='0' stop-color='" + top + "'/><stop offset='1' stop-color='" + bottom + "'/></linearGradient>";
    };
    return "<defs>" + gradient("face", "#ffe169", "#ffb32b") + gradient("red", "#ff6a6a", "#dd2342") + gradient("pink", "#ff9ccb", "#ee3f8a") + gradient("orange", "#ffb550", "#f46a1b")
        + gradient("green", "#74dd86", "#1c9f57") + gradient("blue", "#6cc4ff", "#1f6fe5") + gradient("purple", "#b795ff", "#743add") + gradient("gold", "#ffe37c", "#efa21a")
        + gradient("silver", "#ffffff", "#c6cedb") + gradient("dark", "#4c5162", "#23262f") + gradient("brown", "#c08655", "#7c4727") + gradient("teal", "#5fe0d3", "#129a9c") + "</defs>";
}

QList<Drawing> drawings()
{
    QList<Drawing> out;
    const char* category = "";
    const auto add = [&](const char* id, const char* name, const char* keywords, const B& svg, QSize size = {200, 200}) { out.append({id, name, category, keywords, size, svg}); };

    category = "Emoji";
    add("happy", "Happy", "smile grin face joy", face() + eyes() + grin() + cheeks());
    add("laughing", "Laughing", "lol tears joy funny face", face() + closedEyes() + grin() + place(drop("url(#blue)"), 34, 112, 1.2, 25) + place(drop("url(#blue)"), 166, 112, 1.2, -25));
    add("in-love", "In love", "heart eyes face adore", face() + place(heart("url(#red)"), 66, 84, 0.33, -8) + place(heart("url(#red)"), 134, 84, 0.33, 8) + grin());
    add("wink", "Wink", "face flirt joke", face() + dot(70, 84, 10, 14, kInk) + dot(73, 79, 4, kWhite) + line("M114 88 Q131 72 148 86", kInk, 8) + line("M60 118 Q104 158 144 112", kInk, 9) + cheeks());
    add("cool", "Cool", "sunglasses face boss", face() + path("M30 70 H170 V80 Q168 112 138 112 Q112 112 106 84 H94 Q88 112 62 112 Q32 112 30 80z", kDark) + line("M46 82 L58 78", "#8d94aa", 7) + line("M122 82 L134 78", "#8d94aa", 7)
        + line("M70 136 Q108 152 136 126", kInk, 9));
    add("star-struck", "Star-struck", "wow excited stars eyes face", face() + star(66, 82, 25, "#f4511e") + star(134, 82, 25, "#f4511e") + grin());
    add("kiss-face", "Blowing a kiss", "love face lips", face() + closedEyes() + line("M94 112 Q112 114 104 126 Q116 130 106 142 Q100 146 94 144", kInk, 8) + cheeks() + place(shinyHeart("url(#red)"), 158, 140, 0.32, 14));
    add("surprised", "Surprised", "shock wow omg face", face() + dot(68, 86, 16, 18, kWhite) + dot(132, 86, 16, 18, kWhite) + dot(68, 87, 7, 9, kInk) + dot(132, 87, 7, 9, kInk) + line("M50 56 Q64 44 80 52", kInk, 7) + line("M120 52 Q136 44 150 56", kInk, 7)
        + dot(100, 140, 17, 22, "#7a2430"));
    add("crying", "Crying", "sad tears face sorry", face() + path("M56 92 H82 V168 Q68 178 56 164z", "url(#blue)") + path("M118 92 H144 V164 Q132 178 118 168z", "url(#blue)") + line("M50 90 Q68 102 86 90", kInk, 8) + line("M114 90 Q132 102 150 90", kInk, 8)
        + line("M50 66 L76 56", kInk, 7) + line("M150 66 L124 56", kInk, 7) + path("M82 146 A18 22 0 0 1 118 146z", "#7a2430"));
    add("angry", "Angry", "mad rage red face", dot(100, 100, 84, "url(#red)") + dot(74, 42, 26, 11, "#ff9c9c") + dot(70, 96, 10, 12, kInk) + dot(130, 96, 10, 12, kInk) + line("M48 68 L84 84", kInk, 10) + line("M152 68 L116 84", kInk, 10) + line("M66 146 Q100 118 134 146", kInk, 10));
    add("sleepy", "Sleepy", "zzz tired night face bed", face() + line("M52 88 Q69 104 86 88", kInk, 8) + line("M114 88 Q131 104 148 88", kInk, 8) + dot(100, 136, 13, 10, "#7a2430") + line("M140 34 H164 L140 60 H164", "#3f6fe0", 9) + line("M172 8 H188 L172 26 H188", "#3f6fe0", 7));
    add("party-face", "Party face", "birthday celebrate hat",
        place(face() + path("M50 46 L108 -44 L146 46 Q98 12 50 46z", "url(#purple)") + line("M76 22 L92 -4", "#ffd54a", 9) + line("M104 20 L116 -12", "#ff7ab0", 9) + dot(108, -44, 13, "#ffd54a") + closedEyes() + line("M62 116 Q92 144 118 126", kInk, 9)
                  + path("M116 118 L186 96 L190 116 L120 134z", "url(#pink)") + dot(26, 14, 7, "#ff5a7a") + dot(180, 20, 7, "#39b6ff") + dot(16, 176, 7, "#38c172"), 0, 52), {200, 240});

    category = "Love";
    add("heart", "Heart", "red love like", place(shinyHeart("url(#red)"), 100, 104));
    add("two-hearts", "Two hearts", "pink love couple", place(shinyHeart("url(#pink)"), 74, 88, 0.72, -14) + place(shinyHeart("url(#red)"), 142, 134, 0.5, 14));
    add("broken-heart", "Broken heart", "sad love over breakup", place(heart("url(#red)"), 100, 104) + path("M100 40 L86 76 L112 96 L90 128 L102 178 L108 128 L130 94 L104 74 L112 34z", kWhite));
    add("heart-arrow", "Heart with arrow", "cupid valentine love", line("M14 152 L186 48", "url(#gold)", 9) + place(shinyHeart("url(#pink)"), 100, 104, 0.8) + line("M126 85 L176 54", "#efa21a", 9) + path("M196 42 L160 44 L178 74z", "#efa21a") + line("M14 152 L8 134 M14 152 L30 162 M30 142 L24 124 M30 142 L46 152", "#efa21a", 8));
    add("love-letter", "Love letter", "mail envelope valentine", box(16, 44, 168, 118, 12, "#ffe3ec") + path("M16 150 L78 98 L122 98 L184 150 Q184 162 172 162 H28 Q16 162 16 150z", "#ffc4d6") + path("M20 48 Q100 134 180 48 Q176 44 172 44 H28 Q24 44 20 48z", "#fff4f7") + line("M20 50 L100 114 L180 50", "#ff9dbb", 5) + place(shinyHeart("url(#red)"), 100, 106, 0.38));
    add("rose", "Rose", "flower red valentine", line("M100 100 Q106 150 94 194", "#1c9f57", 9) + path("M100 158 Q136 122 160 142 Q140 172 100 158z", "url(#green)") + path("M99 172 Q64 142 42 162 Q62 188 99 172z", "url(#green)") + path("M46 46 Q50 114 100 118 Q150 114 154 46 Q134 54 124 36 Q100 14 76 36 Q66 54 46 46z", "url(#red)")
        + path("M70 40 Q100 4 130 40 Q124 76 100 78 Q76 76 70 40z", "#ff8080") + line("M84 42 Q102 26 114 42 Q112 60 98 56 Q92 50 100 45", "#b3152f", 6) + line("M50 54 Q74 92 100 94 Q126 92 150 54", "#b3152f", 5));
    add("lips", "Kiss", "lips red mouth love", path("M10 88 Q44 40 76 46 Q92 48 100 60 Q108 48 124 46 Q156 40 190 88 Q160 154 100 154 Q40 154 10 88z", "url(#red)") + path("M24 90 Q62 80 100 88 Q138 80 176 90 Q138 112 100 108 Q62 112 24 90z", "#7a1428") + path("M56 88 Q100 82 144 88 L136 96 Q100 92 64 96z", kWhite) + line("M66 130 Q86 138 104 137", "#ff9da8", 8));
    add("ring", "Diamond ring", "wedding marry engaged proposal", "<circle cx='100' cy='130' r='54' fill='none' stroke='url(#gold)' stroke-width='16'/>" + path("M64 24 H136 L158 50 L100 96 L42 50z", "url(#blue)") + path("M64 24 L78 50 H42z M136 24 L158 50 H122z", "#d9f1ff") + path("M78 50 H122 L100 96z", "#b5e2ff") + path("M64 24 H136 L122 50 H78z", "#8fd0ff"));
    add("love-word", "Love you", "text words valentine", box(8, 14, 264, 112, 30, "url(#pink)") + words(118, 92, 60, kWhite, "LOVE", 176) + place(shinyHeart("url(#red)"), 232, 74, 0.33, 10), {280, 140});

    category = "Arrows and marks";
    add("arrow", "Arrow", "right pointer next", path("M12 74 H112 V34 L190 100 L112 166 V126 H12z", "url(#red)"));
    add("arrow-down", "Arrow down", "below link pointer", path("M74 12 V112 H34 L100 190 L166 112 H126 V12z", "url(#blue)"));
    add("curved-arrow", "Curved arrow", "swoosh pointer here", line("M22 164 Q30 54 144 62", "#f46a1b", 20) + line("M108 22 L154 62 L112 106", "#f46a1b", 20));
    add("loop-arrow", "Loop arrow", "swirl pointer here", line("M14 150 Q86 176 112 116 Q124 66 90 62 Q58 66 74 104 Q100 144 176 92", "#743add", 15) + line("M138 76 L180 90 L164 132", "#743add", 15));
    add("zigzag-arrow", "Zigzag arrow", "down pointer decline", line("M16 40 L78 118 L98 66 L172 154", "#1c9f57", 18) + line("M124 160 L176 158 L174 106", "#1c9f57", 18));
    add("double-arrow", "Double arrow", "left right swipe both", path("M8 70 L74 14 V46 H146 V14 L212 70 L146 126 V94 H74 V126z", "url(#teal)"), {220, 140});
    add("circle-mark", "Circle", "highlight round marker around", line("M196 34 Q120 2 56 34 Q-6 76 40 122 Q104 162 196 128 Q256 86 208 44 Q180 22 130 24", "#e02743", 12), {250, 160});
    add("underline", "Underline", "highlight marker line", line("M14 34 Q120 8 284 24 Q150 24 50 58 Q150 40 240 52", "#ffb32b", 14), {300, 76});
    add("pointing-hand", "Pointing hand", "finger here look click", path("M20 84 Q44 58 76 62 L170 62 Q188 62 188 78 Q188 94 170 94 L122 94 Q138 98 136 112 Q134 122 124 122 Q132 128 128 140 Q124 148 114 147 Q118 156 110 164 Q104 168 84 168 Q48 168 20 146z", "url(#face)")
        + line("M100 94 H122 M98 122 H124 M96 147 H114", "#c97a18", 6) + box(4, 74, 26, 84, 8, "url(#blue)"));
    add("click", "Mouse click", "cursor tap press button", path("M72 62 L72 172 L98 148 L116 186 L138 176 L120 138 L156 136z", "url(#dark)") + line("M56 44 L42 24 M40 70 L16 62 M82 36 L88 12", "#f46a1b", 11));
    add("check", "Check mark", "yes ok right tick done", dot(100, 100, 86, "url(#green)") + line("M58 104 L88 134 L144 70", kWhite, 20));
    add("cross", "Cross", "no wrong x delete", dot(100, 100, 86, "url(#red)") + line("M68 68 L132 132 M132 68 L68 132", kWhite, 20));

    category = "Social";
    add("like", "Like", "thumbs up good", path("M66 92 L96 22 Q100 10 114 16 Q130 24 124 48 L116 78 H164 Q184 80 180 100 L166 158 Q162 174 144 174 H66z", "url(#blue)") + box(16, 86, 40, 92, 9, "url(#dark)") + line("M82 96 L106 40", "#c5e6ff", 7));
    add("subscribe", "Subscribe", "button channel red", box(6, 14, 328, 92, 22, "url(#red)") + words(170, 77, 47, kWhite, "SUBSCRIBE", 284), {340, 120});
    add("follow", "Follow me", "button plus", button("url(#blue)", "FOLLOW ME", 36, line("M46 60 H74 M60 46 V74", kWhite, 9), 190), {320, 120});
    add("bell", "Bell", "notification ring alert reminder", path("M100 24 Q152 28 154 88 Q154 126 176 146 H24 Q46 126 46 88 Q48 28 100 24z", "url(#gold)") + dot(100, 22, 11, "#efa21a") + path("M76 152 H124 Q122 178 100 178 Q78 178 76 152z", "#c97a18") + line("M68 84 Q70 56 90 48", "#fff6cf", 9) + dot(158, 42, 24, "url(#red)") + words(158, 54, 34, kWhite, "1", 40));
    add("comment", "Comment", "speech bubble chat talk", path("M40 24 H160 Q188 24 188 52 V112 Q188 140 160 140 H104 L58 182 L62 140 H40 Q12 140 12 112 V52 Q12 24 40 24z", "url(#green)") + dot(62, 82, 12, kWhite) + dot(100, 82, 12, kWhite) + dot(138, 82, 12, kWhite));
    add("share", "Share", "send forward arrow", dot(100, 100, 86, "url(#purple)") + line("M132 62 L66 100 L132 138", kWhite, 12) + dot(134, 62, 19, kWhite) + dot(64, 100, 19, kWhite) + dot(134, 138, 19, kWhite));
    add("play", "Play button", "video watch start", dot(100, 100, 86, "url(#red)") + "<path d='M80 62 L142 100 L80 138z' fill='#ffffff' stroke='#ffffff' stroke-width='10' stroke-linejoin='round'/>");
    add("live", "Live", "stream on air broadcast", box(8, 12, 224, 96, 22, "url(#red)") + dot(52, 60, 17, kWhite) + words(146, 79, 53, kWhite, "LIVE", 132), {240, 120});
    add("link-in-bio", "Link in bio", "button profile url", button("url(#purple)", "LINK IN BIO", 35, line("M48 66 L70 48 M44 74 Q32 68 42 56 M76 40 Q88 48 78 58", kWhite, 9), 190), {320, 120});
    add("camera", "Camera", "photo picture", path("M66 38 H134 L148 62 H52z", "url(#dark)") + box(12, 58, 176, 110, 20, "url(#dark)") + box(12, 84, 176, 20, 0, "#ff7a47") + dot(100, 112, 44, "url(#silver)") + dot(100, 112, 33, "#23262f") + dot(100, 112, 23, "url(#blue)") + dot(91, 102, 7, kWhite) + dot(164, 74, 7, "#ffd54a"));
    add("microphone", "Microphone", "podcast sing voice record", box(66, 10, 68, 112, 34, "url(#silver)") + line("M84 40 H116 M84 58 H116 M84 76 H116", "#8b94a8", 6) + line("M42 88 Q44 142 100 144 Q156 142 158 88", "#ee3f8a", 12) + line("M100 146 V176 M66 182 H134", "#ee3f8a", 13));
    add("views", "Eye", "views watch look see", path("M6 80 Q56 14 110 14 Q164 14 214 80 Q164 146 110 146 Q56 146 6 80z", "url(#silver)") + dot(110, 80, 46, "url(#teal)") + dot(110, 80, 23, kDark) + dot(97, 66, 10, kWhite) + line("M6 80 Q56 14 110 14 Q164 14 214 80", kDark, 9), {220, 160});

    category = "Words";
    add("wow", "Wow", "text amazing shout", shout("#e02743", "url(#gold)", "WOW!", 58, "#c4152f"), {260, 200});
    add("boom", "Boom", "text explosion comic shout", shout("#23262f", "url(#orange)", "BOOM!", 50, kWhite), {260, 200});
    add("omg", "OMG", "text shock shout", shout("#743add", "url(#pink)", "OMG!", 58, kWhite), {260, 200});
    add("lol", "LOL", "text laugh funny", turn(words(76, 120, 100, "#1f6fe5", "L", 90) + words(134, 128, 100, "#e02743", "O", 90) + words(196, 120, 100, "#1c9f57", "L", 90), -5, 130, 80), {260, 170});
    add("yes", "Yes", "text ok agree", turn(box(14, 24, 212, 104, 28, "url(#green)") + words(120, 101, 70, kWhite, "YES!", 180), -6, 120, 76), {240, 152});
    add("no", "No", "text never disagree", turn(box(14, 24, 192, 104, 28, "url(#red)") + words(110, 101, 70, kWhite, "NO!", 150), 6, 110, 76), {220, 152});
    add("hello", "Hello", "text hi greeting speech", path("M36 14 H244 Q272 14 272 42 V92 Q272 120 244 120 H110 L64 160 L70 120 H36 Q8 120 8 92 V42 Q8 14 36 14z", "url(#blue)") + words(140, 88, 58, kWhite, "HELLO!", 226), {280, 170});
    add("thank-you", "Thank you", "text thanks grateful", turn(box(10, 26, 340, 98, 49, "url(#teal)") + words(166, 92, 44, kWhite, "THANK YOU", 254) + place(heart("#ff5a7a"), 320, 78, 0.18), -3, 180, 75), {360, 150});
    add("wait", "Wait for it", "text suspense watch", box(10, 14, 340, 100, 20, "url(#dark)") + box(18, 22, 324, 84, 14, "#ffd54a") + words(180, 80, 45, kDark, "WAIT FOR IT", 292), {360, 128});

    category = "Shop and sale";
    const B seal = burst(100, 100, 92, 80, 18, "fill='url(#red)'") + "<circle cx='100' cy='100' r='70' fill='none' stroke='#ffd9d9' stroke-width='4'/>";
    add("sale", "Sale", "shop discount offer price", seal + turn(words(100, 119, 52, kWhite, "SALE", 122), -8, 100, 100));
    add("half-price", "Half price", "50% off discount sale shop", burst(100, 100, 92, 78, 14, "fill='url(#gold)'") + words(100, 104, 62, "#c4152f", "50%", 136) + words(100, 146, 42, kDark, "OFF", 100));
    add("new", "New", "arrival product shop", burst(100, 100, 92, 74, 12, "fill='url(#green)'") + turn(words(100, 120, 56, kWhite, "NEW", 124), -8, 100, 100));
    add("best-seller", "Best seller", "top product shop award", path("M52 132 L34 196 L66 182 L88 198 L100 150z M148 132 L166 196 L134 182 L112 198 L100 150z", "url(#red)") + burst(100, 88, 86, 77, 20, "fill='url(#gold)'") + dot(100, 88, 66, "#fff6d6") + words(100, 84, 36, "#c4152f", "BEST", 104) + words(100, 113, 27, kDark, "SELLER", 112) + star(100, 41, 11, "#efa21a"));
    add("free-delivery", "Free delivery", "shipping truck shop", box(8, 26, 150, 100, 12, "url(#green)") + words(83, 91, 47, kWhite, "FREE", 128) + path("M164 56 H204 Q212 56 216 64 L238 98 V126 H164z", "url(#blue)") + path("M178 68 H202 L218 96 H178z", "#d9f1ff") + dot(56, 132, 21, kDark) + dot(56, 132, 9, "#c6cedb") + dot(190, 132, 21, kDark) + dot(190, 132, 9, "#c6cedb"), {246, 164});
    add("limited-offer", "Limited time", "offer hurry clock shop sale", box(66, 26, 286, 88, 20, "url(#orange)") + words(224, 64, 34, kWhite, "LIMITED", 196) + words(224, 101, 34, "#5a1d05", "TIME", 196) + dot(66, 70, 58, "url(#dark)") + dot(66, 70, 45, kWhite) + line("M66 42 V72 L86 84", "#e02743", 9) + dot(66, 72, 6, kDark), {360, 140});
    add("order-now", "Order now", "button buy shop", box(6, 10, 328, 92, 46, "url(#orange)") + words(152, 71, 42, kWhite, "ORDER NOW", 236) + path("M286 38 V86 L297 76 L305 92 L315 87 L307 72 L322 70z", kDark), {340, 112});
    add("price-tag", "Price tag", "label shop sale", path("M96 14 H172 Q186 14 186 28 V104 L104 186 Q94 194 84 186 L14 116 Q6 106 14 96z", "url(#pink)") + dot(152, 48, 14, kWhite) + words(94, 130, 62, kWhite, "%", 80));
    add("cart", "Shopping cart", "buy shop basket", line("M12 34 H42 L68 130 H158", kDark, 12) + path("M46 50 H186 L166 114 H64z", "url(#orange)") + line("M90 56 L98 108 M122 56 V108 M154 56 L146 108 M56 82 H172", "#ffe0bd", 5) + dot(80, 162, 16, "url(#dark)") + dot(146, 162, 16, "url(#dark)") + dot(80, 162, 6, kWhite) + dot(146, 162, 6, kWhite));

    category = "Party";
    add("balloons", "Balloons", "birthday celebrate", line("M58 104 Q66 150 98 192 M142 100 Q134 150 100 192 M100 84 Q104 140 100 192", "#8b94a8", 4) + place(balloon("url(#blue)"), 52, 66, 1, -8) + place(balloon("url(#green)"), 148, 62, 1, 8) + place(balloon("url(#red)"), 100, 48, 1.15));
    add("popper", "Party popper", "confetti celebrate congratulations", path("M58 72 L132 146 L20 186 Q10 188 14 178z", "url(#gold)") + path("M46 106 L98 158 L74 166 L36 130z", "url(#red)") + dot(95, 109, 52, 17, "none") + turn(dot(95, 109, 53, 15, "#a35b10"), 45, 95, 109) + line("M104 92 Q108 56 88 24", "#ee3f8a", 9) + line("M112 100 Q150 70 178 92", "#1f6fe5", 9) + line("M108 94 Q134 62 128 34 Q146 22 160 34", "#1c9f57", 9)
        + star(170, 48, 15, "#ffb32b") + star(60, 34, 12, "#743add") + dot(150, 120, 8, "#e02743") + dot(184, 130, 8, "#1c9f57") + dot(110, 16, 8, "#39b6ff") + dot(168, 154, 7, "#ffb32b"));
    add("cake", "Birthday cake", "party candle sweet", line("M70 40 V66 M100 34 V62 M130 40 V66", "#39a0ff", 9) + place(drop("url(#orange)"), 70, 26, 0.62) + place(drop("url(#orange)"), 100, 20, 0.62) + place(drop("url(#orange)"), 130, 26, 0.62) + box(46, 64, 108, 56, 14, "url(#pink)") + box(18, 108, 164, 70, 16, "url(#brown)")
        + path("M18 122 Q18 104 36 104 H164 Q182 104 182 122 Q182 142 168 142 Q156 142 154 130 Q150 152 136 150 Q124 150 122 132 Q116 146 104 144 Q92 142 90 130 Q86 156 70 154 Q56 152 56 132 Q50 144 36 142 Q18 140 18 122z", "#fff1f6") + dot(66, 86, 5, kWhite) + dot(100, 92, 5, kWhite) + dot(134, 86, 5, kWhite) + box(8, 174, 184, 14, 7, "url(#silver)"));
    add("gift", "Gift", "present box birthday", box(26, 86, 148, 98, 10, "url(#purple)") + box(14, 58, 172, 38, 9, "#8d57ec") + box(84, 58, 32, 126, 0, "url(#gold)") + line("M100 56 Q58 58 54 36 Q56 14 78 22 Q96 32 100 56 Q104 32 122 22 Q144 14 146 36 Q142 58 100 56z", "#efa21a", 13));
    add("trophy", "Trophy", "winner award cup first", line("M52 40 H20 Q22 90 64 96 M148 40 H180 Q178 90 136 96", "#efa21a", 13) + path("M46 18 H154 Q156 112 112 126 V148 H88 V126 Q44 112 46 18z", "url(#gold)") + box(66, 146, 68, 14, 4, "#c97a18") + box(50, 158, 100, 28, 7, "url(#dark)") + star(100, 66, 24, kWhite));
    add("medal", "Medal", "winner first award gold", path("M48 8 H88 L118 90 H78z", "url(#blue)") + path("M152 8 H112 L82 90 H122z", "url(#red)") + dot(100, 130, 58, "url(#gold)") + "<circle cx='100' cy='130' r='45' fill='none' stroke='#fff3b8' stroke-width='5'/>" + words(100, 155, 68, "#a35b10", "1", 60));
    add("crown", "Crown", "king queen best royal", path("M22 142 L12 58 L60 96 L100 30 L140 96 L188 58 L178 142z", "url(#gold)") + box(20, 138, 160, 28, 8, "#efa21a") + dot(12, 54, 11, "#ff5a7a") + dot(188, 54, 11, "#ff5a7a") + dot(100, 26, 12, "#39a0ff") + dot(60, 152, 8, "#e02743") + dot(100, 152, 8, "#1f6fe5") + dot(140, 152, 8, "#1c9f57") + line("M36 120 L32 92", "#fff6cf", 7));
    B rays;
    for (int i = 0; i < 12; ++i) {
        const char* colors[] = {"#ee3f8a", "#ffb32b", "#39a0ff"};
        rays += turn(line("M100 72 V40", colors[i % 3], 10) + dot(100, i % 2 ? 24 : 14, 7, colors[(i + 1) % 3]), i * 30, 100, 100);
    }
    add("fireworks", "Fireworks", "celebrate new year night", rays + star(100, 100, 20, "#ffb32b"));
    add("star", "Star", "gold favourite rating", star(100, 108, 88, "url(#gold)") + line("M66 92 L84 88 L94 66", "#fff6cf", 9));

    category = "Nature";
    B beams;
    for (int i = 0; i < 10; ++i) beams += turn(path("M86 40 L100 4 L114 40z", "url(#orange)"), i * 36, 100, 100);
    add("sun", "Sun", "summer weather hot smile", beams + dot(100, 100, 56, "url(#face)") + dot(82, 92, 6, 9, kInk) + dot(118, 92, 6, 9, kInk) + line("M78 112 Q100 134 122 112", kInk, 7) + dot(68, 110, 8, 6, "#ff9e6b") + dot(132, 110, 8, 6, "#ff9e6b"));
    add("cloud", "Cloud", "weather sky", place(cloud("url(#blue)"), -5, -10) + line("M72 78 Q80 58 98 56", "#e3f4ff", 9));
    add("rain", "Rain", "weather cloud umbrella wet", place(cloud("#8797b5"), -5, -34) + place(drop("url(#blue)"), 60, 138, 1, 14) + place(drop("url(#blue)"), 100, 156, 1, 14) + place(drop("url(#blue)"), 140, 138, 1, 14));
    add("lightning", "Lightning", "power energy fast storm", path("M118 6 L34 112 H88 L70 194 L166 78 H108z", "url(#gold)") + line("M104 44 L66 96", "#fff6cf", 8));
    add("rainbow", "Rainbow", "colour sky weather", line("M22 140 A78 78 0 0 1 178 140", "#ef4444", 14) + line("M35 140 A65 65 0 0 1 165 140", "#ffa62b", 14) + line("M48 140 A52 52 0 0 1 152 140", "#ffe14d", 14) + line("M61 140 A39 39 0 0 1 139 140", "#3cc46a", 14) + line("M74 140 A26 26 0 0 1 126 140", "#3b8cff", 14)
        + place(cloud("url(#silver)"), -8, 86, 0.46) + place(cloud("url(#silver)"), 112, 86, 0.46));
    B arms;
    for (int i = 0; i < 6; ++i) arms += turn(line("M100 100 V16 M100 44 L82 28 M100 44 L118 28 M100 68 L84 54 M100 68 L116 54", "#3aa5f5", 11), i * 60, 100, 100);
    add("snowflake", "Snowflake", "winter cold christmas ice", arms);
    add("moon", "Moon", "night sleep stars", path("M124 16 A86 86 0 1 0 184 134 A72 72 0 0 1 124 16z", "url(#gold)") + star(150, 60, 17, "#ffb32b") + star(176, 98, 10, "#ffb32b") + dot(66, 92, 11, "#efb53a") + dot(88, 142, 14, "#efb53a") + dot(46, 126, 7, "#efb53a"));
    B petals;
    for (int i = 0; i < 6; ++i) petals += turn(dot(100, 46, 28, 38, "url(#pink)"), i * 60, 100, 100);
    add("flower", "Flower", "spring blossom pink", petals + dot(100, 100, 32, "url(#gold)") + dot(90, 90, 7, "#fff3b0"));
    add("fire", "Fire", "hot flame trending lit", path("M104 8 C112 52 160 66 162 124 A62 64 0 0 1 38 124 C38 94 56 82 60 54 C74 62 80 72 82 84 C98 66 106 42 104 8z", "url(#red)") + path("M104 62 C110 92 138 98 138 136 A38 46 0 0 1 62 136 C62 116 74 108 78 94 C86 98 90 104 92 112 C100 98 106 84 104 62z", "url(#orange)") + path("M100 122 C104 138 120 142 120 160 A20 24 0 0 1 80 160 C80 146 94 140 100 122z", "#ffe469"));

    category = "Food";
    add("coffee", "Coffee", "drink cup morning cafe", line("M70 52 Q58 36 70 22 M100 52 Q88 36 100 18 M130 52 Q118 36 130 22", "#b9a294", 9) + "<path d='M150 88 H164 Q186 90 184 112 Q180 136 146 136' fill='none' stroke='#e65a4d' stroke-width='14'/>" + path("M30 72 H158 V128 Q156 168 118 168 H70 Q32 168 30 128z", "url(#red)") + dot(94, 74, 64, 14, "#ffd9d2") + dot(94, 76, 53, 9, "#6b3a1f") + box(22, 172, 144, 14, 7, "url(#silver)") + line("M46 102 V128", "#ffb3ad", 8));
    add("pizza", "Pizza", "slice cheese food", path("M22 50 Q100 4 178 50 L104 190 Q100 196 96 190z", "url(#gold)") + line("M22 52 Q100 8 178 52", "#c1762f", 21) + dot(80, 80, 16, "url(#red)") + dot(126, 86, 16, "url(#red)") + dot(100, 128, 15, "url(#red)") + line("M100 66 L108 58 M62 104 L68 110 M118 118 L126 114", "#1c9f57", 7));
    add("burger", "Burger", "hamburger fast food", path("M20 100 Q24 26 100 26 Q176 26 180 100z", "url(#orange)") + dot(66, 56, 6, 4, "#fff1cf") + dot(100, 44, 6, 4, "#fff1cf") + dot(134, 56, 6, 4, "#fff1cf") + dot(84, 70, 6, 4, "#fff1cf") + dot(120, 72, 6, 4, "#fff1cf")
        + path("M12 96 Q24 84 40 96 Q56 108 72 96 Q88 84 104 96 Q120 108 136 96 Q152 84 168 96 Q180 104 188 96 V108 H12z", "#4cc466") + path("M22 136 H178 Q178 176 150 176 H50 Q22 176 22 136z", "url(#orange)") + box(16, 104, 168, 36, 14, "url(#brown)") + path("M30 104 H170 L146 126 L122 104z", "#ffd54a"));
    add("ice-cream", "Ice cream", "cone sweet summer", path("M56 98 L100 196 L144 98z", "#e8a254") + line("M72 108 L114 164 M96 104 L126 142 M128 108 L86 164 M104 104 L74 142", "#b9722c", 4) + box(48, 92, 104, 20, 10, "#f3dcb4") + dot(100, 48, 38, "url(#pink)") + dot(68, 82, 34, "#fff1d6") + dot(132, 82, 34, "#9be3d2") + dot(100, 10, 11, "url(#red)") + dot(86, 36, 9, 6, "#ffe1ef"));
    add("donut", "Donut", "doughnut sweet pink", "<circle cx='100' cy='104' r='56' fill='none' stroke='#d6924a' stroke-width='62'/><circle cx='100' cy='98' r='54' fill='none' stroke='url(#pink)' stroke-width='52'/>" + line("M56 62 L66 56", "#ffe469", 8) + line("M100 40 L112 44", "#6cc4ff", 8) + line("M146 66 L150 78", "#ffffff", 8) + line("M154 112 L148 122", "#ffe469", 8) + line("M46 106 L50 118", "#6cc4ff", 8) + line("M78 146 L90 152", "#ffffff", 8) + line("M122 148 L132 142", "#74dd86", 8) + line("M74 40 L78 48", "#74dd86", 7));
    add("watermelon", "Watermelon", "fruit summer slice", path("M8 60 H192 A92 92 0 0 1 8 60z", "url(#green)") + path("M22 60 H178 A78 78 0 0 1 22 60z", "#eafbd9") + path("M31 60 H169 A69 69 0 0 1 31 60z", "url(#red)") + dot(66, 78, 5, 8, kDark) + dot(100, 82, 5, 8, kDark) + dot(134, 78, 5, 8, kDark) + dot(82, 104, 5, 8, kDark) + dot(118, 104, 5, 8, kDark), {200, 170});

    category = "Animals";
    add("cat", "Cat", "kitten pet cute", path("M28 92 L30 18 L78 48z M172 92 L170 18 L122 48z", "url(#orange)") + path("M40 66 L42 38 L62 52z M160 66 L158 38 L138 52z", "#ffc9b8") + dot(100, 108, 78, 68, "url(#orange)") + line("M100 44 V64 M80 48 L84 64 M120 48 L116 64", "#c4530f", 8) + eyes() + dot(100, 130, 34, 24, "#fff1e2") + path("M90 116 H110 L100 127z", "#ff6b8a") + line("M100 126 Q98 140 84 138 M100 126 Q102 140 116 138", kInk, 5)
        + line("M14 108 L46 114 M12 132 L46 128 M186 108 L154 114 M188 132 L154 128", kInk, 4));
    add("dog", "Dog", "puppy pet cute", dot(100, 100, 74, 78, "url(#brown)") + path("M44 36 Q6 36 10 92 Q14 130 34 126 Q52 112 52 58z M156 36 Q194 36 190 92 Q186 130 166 126 Q148 112 148 58z", "#633818") + dot(100, 128, 44, 38, "#fbe6cf") + eyes() + dot(100, 112, 16, 11, kInk) + dot(95, 108, 5, 3, "#a08a80") + path("M86 144 H114 V158 A14 14 0 0 1 86 158z", "#ff6b7d") + line("M100 122 V136 Q86 150 72 138 M100 136 Q114 150 128 138", kInk, 6));
    add("panda", "Panda", "bear cute", dot(38, 44, 28, "url(#dark)") + dot(162, 44, 28, "url(#dark)") + dot(100, 106, 82, 76, "url(#silver)") + turn(dot(66, 98, 21, 27, kDark), 24, 66, 98) + turn(dot(134, 98, 21, 27, kDark), -24, 134, 98) + dot(70, 94, 8, kWhite) + dot(130, 94, 8, kWhite) + dot(71, 95, 4, kInk) + dot(129, 95, 4, kInk) + dot(100, 128, 12, 8, kDark) + line("M100 134 Q98 150 84 148 M100 134 Q102 150 116 148", kDark, 6)
        + dot(44, 134, 11, 7, "#ffb3c4") + dot(156, 134, 11, 7, "#ffb3c4"));
    add("chick", "Chick", "bird easter baby cute", line("M94 26 Q84 6 72 14 M100 26 Q104 2 120 12", "#efa21a", 9) + line("M78 176 V192 M122 176 V192 M64 192 H88 M112 192 H136", "#f46a1b", 8) + dot(100, 104, 78, 80, "url(#face)") + path("M20 104 Q0 130 24 148 Q40 134 38 108z M180 104 Q200 130 176 148 Q160 134 162 108z", "#f7b22e") + dot(70, 86, 9, 12, kInk) + dot(130, 86, 9, 12, kInk) + dot(73, 82, 3.5, kWhite) + dot(133, 82, 3.5, kWhite) + path("M82 102 Q100 90 118 102 L100 124z", "url(#orange)") + dot(50, 110, 11, 8, "#ff9e6b") + dot(150, 110, 11, 8, "#ff9e6b"), {200, 204});
    add("bee", "Bee", "honey insect busy", turn(dot(84, 54, 24, 40, "#d3ecff"), -18, 84, 54) + turn(dot(126, 54, 24, 40, "#b9e0ff"), 18, 126, 54) + path("M180 110 L200 116 L180 126z", kDark) + dot(106, 116, 80, 54, "url(#face)") + path("M94 63 Q82 116 94 169 L116 169 Q106 116 116 63z", kDark) + path("M138 70 Q130 116 138 163 L156 157 Q150 116 156 76z", kDark) + dot(54, 106, 8, 11, kInk) + dot(57, 102, 3, kWhite) + line("M44 130 Q58 142 72 130", kInk, 6) + dot(74, 118, 9, 6, "#ff9e6b") + line("M50 74 Q40 50 26 48 M66 66 Q62 44 50 34", kDark, 6) + dot(24, 48, 7, kDark) + dot(48, 32, 7, kDark), {210, 180});
    add("fish", "Fish", "sea ocean water", path("M136 90 L198 38 Q184 90 198 142z", "url(#orange)") + path("M66 46 Q92 4 128 28 L118 56z M82 138 Q100 170 122 156 L114 128z", "#f46a1b") + dot(84, 90, 78, 52, "url(#orange)") + path("M66 41 Q92 90 66 139 L84 142 Q112 90 84 38z", "#fff4e6") + path("M112 44 Q134 90 112 136 L126 130 Q146 90 126 50z", "#fff4e6") + dot(38, 78, 13, kWhite) + dot(35, 79, 7, kInk) + line("M14 106 Q28 118 42 108", kInk, 6) + "<circle cx='14' cy='30' r='9' fill='#d9f1ff' stroke='#39a0ff' stroke-width='5'/>", {204, 176});

    return out;
}

} // namespace fw::artwork
