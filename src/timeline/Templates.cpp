#include "timeline/Templates.h"

#include "core/Captions.h"
#include "timeline/EditOps.h"

#include <QHash>
#include <algorithm>
#include <cmath>

namespace fw {
namespace {

QList<VideoTemplate> makeTemplates()
{
    using enum TransitionType;
    using enum TemplateMove;
    using E = EffectType;
    constexpr QSize wide(1920, 1080), tall(1080, 1920), square(1080, 1080);
    const QString social = "Social", travel = "Travel and life", love = "Love and family", party = "Party", business = "Business", film = "Film", seasons = "Seasons";
    // Words that stand low are higher in upright videos, where apps cover the lower part.
    return {
        {.id = "fast-cuts", .name = "Fast cuts", .category = social, .keywords = "quick beat reel short energetic sport", .format = tall, .music = "neon-drive", .filter = "vivid",
         .shots = {{1.2, None, ZoomIn}, {0.8, WhipPan, ZoomOut}, {0.8, None, ZoomIn}, {0.8, Zoom, ZoomIn}, {0.8, None, ZoomOut}, {0.8, WhipPan, ZoomIn}, {0.8, Spin, ZoomOut}, {2, Flash, ZoomIn}},
         .texts = {{"Title", "Watch this", "big-yellow", 130, 0, {0, 2}}, {"Ending", "Follow for more", "loud", 110, 0, {-1}}}},
        {.id = "top-three", .name = "Top 3", .category = social, .keywords = "list ranking countdown best favourites tips", .format = tall, .music = "street-steps", .filter = "vivid",
         .shots = {{2, None, ZoomIn}, {2.6, PushUp, ZoomIn}, {2.6, PushUp, ZoomOut}, {2.6, PushUp, ZoomIn}, {2.4, Flash, ZoomOut}},
         .texts = {{"Title", "My top 3", "big-yellow", 140, 0, {0}}, {"Third place", "3. Really good", "white-label", 74, 0.24, {1}}, {"Second place", "2. Even better", "white-label", 74, 0.24, {2}},
                   {"First place", "1. The best of all", "red-punch", 78, 0.24, {3}}, {"Ending", "Which one is yours?", "build-up", 96, 0, {-1}}},
         .stickers = {{"crown", 0, -0.26, 0.3, {3}}}},
        {.id = "glitch-intro", .name = "Glitch intro", .category = social, .keywords = "gaming channel opener cyber digital tech stream", .format = wide, .music = "neon-drive", .filter = "neon",
         .shots = {{1.4, FadeBlack, ZoomIn, E::RgbShear}, {1, Glitch, ZoomOut}, {1, Pixelate, ZoomIn, E::GridGlitch}, {1, Glitch, ZoomOut}, {3, Glitch, ZoomIn, E::RgbShiftWrap}},
         .texts = {{"Name", "Your channel", "neon-blue", 150, 0, {-1}}, {"Line below", "New videos every week", "neon-pink", 68, 0.17, {-1}}}},
        {.id = "my-day", .name = "My day", .category = social, .keywords = "vlog daily routine diary morning evening", .format = tall, .music = "late-night", .filter = "soft",
         .shots = {{2.4, FadeWhite, ZoomIn}, {2.4, PushUp, Left}, {2.4, Dissolve, ZoomOut}, {2.4, PushUp, Right}, {2.4, Dissolve, ZoomIn}, {2.8, PushUp, ZoomOut}},
         .texts = {{"Title", "A day with me", "handwritten", 110, 0, {0}}, {"Morning", "Morning", "handwritten", 104, 0.24, {1}}, {"Midday", "Midday", "handwritten", 104, 0.24, {3}},
                   {"Ending", "Good night!", "handwritten", 100, 0, {-1}}},
         .stickers = {{"coffee", 0.28, -0.3, 0.26, {1}}, {"moon", 0.28, -0.3, 0.26, {-1}}}},
        {.id = "before-after", .name = "Before and after", .category = social, .keywords = "makeover change compare renovation fitness result", .format = square, .music = "moving-forward", .filter = "clear",
         .shots = {{2.6, None, ZoomIn}, {3, WipeLeft, ZoomOut}, {2.6, Flash, ZoomIn}},
         .texts = {{"First picture", "Before", "dark-bar", 84, 0.36, {0}}, {"Second picture", "After", "white-label", 84, 0.36, {1}}, {"Ending", "What do you think?", "green-pop", 92, 0.33, {-1}}}},

        {.id = "travel-diary", .name = "Travel diary", .category = travel, .keywords = "holiday vacation trip summer beach memories", .format = wide, .music = "sunny-day", .filter = "sunset",
         .shots = {{3, FadeWhite, ZoomIn}, {2.4, PushLeft, Left}, {2.4, Dissolve, ZoomOut}, {2.4, WhipPan, Right}, {2.4, Dissolve, ZoomIn}, {2.4, PushLeft, Left}, {3.2, Dissolve, ZoomOut}},
         .texts = {{"Title", "Our trip", "ocean", 160, 0, {0}}, {"Ending", "Until next time", "handwritten", 96, 0, {-1}}},
         .stickers = {{"sun", 0.36, -0.3, 0.26, {0}}}},
        {.id = "road-trip", .name = "Road trip", .category = travel, .keywords = "car drive adventure grunge film friends", .format = wide, .music = "moving-forward", .filter = "goldenFilm", .effect = E::RoadtripGrunge,
         .shots = {{2.6, FadeBlack, ZoomIn}, {1.8, WhipPan, Left}, {1.8, None, ZoomIn}, {1.8, WhipPan, Right}, {1.8, None, ZoomOut}, {1.8, WhipPan, Left}, {3, Dissolve, ZoomOut}},
         .texts = {{"Title", "On the road", "loud", 170, 0, {0}}, {"Ending", "Where to next?", "handwritten", 96, 0, {-1}}}},
        {.id = "city-nights", .name = "City nights", .category = travel, .keywords = "urban lights neon street evening", .format = tall, .music = "neon-drive", .filter = "neon",
         .shots = {{2, FadeBlack, ZoomIn, E::NeonBeamFan}, {1.6, Zoom, Up}, {1.6, Spin, ZoomOut}, {1.6, Zoom, Down}, {1.6, WhipPan, ZoomIn}, {2.6, Zoom, ZoomOut, E::BokehLight}},
         .texts = {{"Title", "City nights", "neon-pink", 150, 0, {0}}, {"Ending", "Never sleeps", "neon-blue", 110, 0, {-1}}}},
        {.id = "quiet-nature", .name = "Quiet nature", .category = travel, .keywords = "calm slow landscape forest sea mountains relax", .format = wide, .music = "still-water", .filter = "clear",
         .shots = {{5, FadeBlack, ZoomIn}, {4.5, Dissolve, Left}, {4.5, Dissolve, ZoomOut}, {4.5, Dissolve, Right}, {5, Dissolve, ZoomIn}},
         .texts = {{"Title", "Breathe in", "serif", 120, 0, {0}}, {"Ending", "Filmed on a quiet morning", "serif", 70, 0.34, {-1}}}},

        {.id = "wedding-day", .name = "Wedding day", .category = love, .keywords = "marriage couple bride romantic gold elegant", .format = wide, .music = "big-horizon", .filter = "rose",
         .shots = {{4.5, FadeWhite, ZoomIn, E::GoldDustFade}, {3.5, Dissolve, Left}, {3.5, Dissolve, ZoomOut}, {3.5, FadeWhite, Right}, {3.5, Dissolve, ZoomIn}, {5, Dissolve, ZoomOut, E::GoldDustFade}},
         .texts = {{"Names", "Our wedding day", "script", 130, -0.04, {0}}, {"Date and place", "The date and the place", "serif", 68, 0.14, {0}}, {"Ending", "Forever starts today", "script", 100, 0, {-1}}}},
        {.id = "love-story", .name = "Love story", .category = love, .keywords = "couple hearts valentine anniversary romantic", .format = tall, .music = "still-water", .filter = "rose",
         .shots = {{3, FadeWhite, ZoomIn, E::HeartDrift}, {2.6, Dissolve, ZoomOut}, {2.6, Iris, ZoomIn}, {2.6, Dissolve, Up}, {3.4, FadeWhite, ZoomIn, E::HeartShower}},
         .texts = {{"Title", "You and me", "script", 130, 0, {0}}, {"Ending", "I love you", "script", 140, 0, {-1}}},
         .stickers = {{"two-hearts", 0, -0.24, 0.32, {0}}}},
        {.id = "little-one", .name = "Little one", .category = love, .keywords = "baby child kids first year cute", .format = square, .music = "sunny-day", .filter = "soft",
         .shots = {{2.8, FadeWhite, ZoomIn}, {2.4, Iris, ZoomOut}, {2.4, PushUp, ZoomIn}, {2.4, Iris, ZoomOut}, {3, Dissolve, ZoomIn}},
         .texts = {{"Title", "Hello, little one", "bubblegum", 116, 0.3, {0}}, {"Ending", "We love you so much", "bubblegum", 96, 0.3, {-1}}},
         .stickers = {{"chick", -0.32, -0.32, 0.26, {0}}, {"two-hearts", 0.32, -0.32, 0.26, {-1}}}},
        {.id = "family-album", .name = "Family album", .category = love, .keywords = "photos memories polaroid grandparents old", .format = wide, .music = "late-night", .filter = "goldenFilm",
         .shots = {{3.4, FadeBlack, Still, E::PolaroidSway}, {2.8, Dissolve, ZoomIn}, {3, PushLeft, Still, E::PolaroidFan}, {2.8, Dissolve, ZoomOut}, {3.6, Dissolve, Still, E::PolaroidSway}},
         .texts = {{"Title", "Our family", "typewriter", 84, 0.4, {0}}, {"Ending", "To be continued", "typewriter", 76, 0.4, {-1}}}},
        {.id = "my-pet", .name = "My pet", .category = love, .keywords = "dog cat animal cute funny", .format = square, .music = "sunny-day", .filter = "bright",
         .shots = {{2.4, None, ZoomIn}, {1.8, Zoom, ZoomOut}, {1.8, PushLeft, ZoomIn}, {1.8, Zoom, ZoomOut}, {2.6, Iris, ZoomIn}},
         .texts = {{"Name", "Meet my best friend", "comic", 92, 0.34, {0}}, {"Funny moment", "Oops!", "comic", 100, 0.34, {2}}, {"Ending", "Good boy!", "comic", 110, 0.34, {-1}}},
         .stickers = {{"heart", 0.33, -0.33, 0.24, {-1}}}},

        {.id = "happy-birthday", .name = "Happy birthday", .category = party, .keywords = "cake balloons confetti celebration age", .format = wide, .music = "sunny-day", .filter = "vivid",
         .shots = {{3, FadeWhite, ZoomIn, E::PartyConfetti}, {2.2, Zoom, ZoomOut}, {2.2, PushLeft, ZoomIn}, {2.2, Zoom, ZoomOut}, {2.2, PushRight, ZoomIn}, {3.4, Flash, ZoomIn, E::PartyConfetti}},
         .texts = {{"Title", "Happy birthday!", "bubblegum", 150, 0, {0}}, {"Ending", "Make a wish", "bubblegum", 130, 0, {-1}}},
         .stickers = {{"balloons", -0.37, -0.12, 0.42, {0}}, {"cake", 0.37, 0.2, 0.36, {-1}}}},
        {.id = "party-night", .name = "Party night", .category = party, .keywords = "club dance disco friends dj", .format = tall, .music = "neon-drive", .filter = "neon",
         .shots = {{1.8, FadeBlack, ZoomIn, E::DiscoFlash}, {1, Zoom, ZoomOut}, {1, Spin, ZoomIn, E::NeonBeamFan}, {1, Zoom, ZoomOut}, {1, Spin, ZoomIn, E::BokehFlash}, {1, Zoom, ZoomOut}, {2.6, Flash, ZoomIn, E::DiscoFlash}},
         .texts = {{"Title", "Party night", "neon-words", 150, 0, {0}}, {"Ending", "What a night!", "neon-pink", 120, 0, {-1}}}},

        {.id = "new-product", .name = "New product", .category = business, .keywords = "launch shop brand advert ad store", .format = square, .music = "moving-forward", .filter = "bright",
         .shots = {{2.4, FadeWhite, ZoomIn}, {2.4, Cover, ZoomOut}, {2.4, Cover, ZoomIn}, {2.4, Cover, ZoomOut}, {3, Dissolve, ZoomIn}},
         .texts = {{"Product", "Say hello to something new", "white-label", 80, 0.34, {0}}, {"First reason", "Made to last", "dark-bar", 72, 0.36, {1}}, {"Second reason", "Easy to use", "dark-bar", 72, 0.36, {2}},
                   {"Third reason", "Ready when you are", "dark-bar", 72, 0.36, {3}}, {"Ending", "Get yours today", "white-label", 84, 0.12, {-1}}},
         .stickers = {{"new", 0.33, -0.33, 0.3, {0}}, {"order-now", 0, 0.33, 0.34, {-1}}}},
        {.id = "big-sale", .name = "Big sale", .category = business, .keywords = "discount offer shop price advert ad black friday", .format = tall, .music = "street-steps", .filter = "vivid",
         .shots = {{1.8, None, ZoomIn}, {1.4, PushLeft, ZoomOut}, {1.4, PushLeft, ZoomIn}, {1.4, PushLeft, ZoomOut}, {2.8, Flash, ZoomIn}},
         .texts = {{"Title", "Big sale", "red-punch", 170, 0, {0}}, {"What is on offer", "Prices you will love", "big-yellow", 90, 0.24, {1, 2}}, {"Ending", "Only this week", "red-punch", 110, 0, {-1}}},
         .stickers = {{"sale", 0.24, -0.27, 0.42, {0}}, {"limited-offer", 0, 0.2, 0.36, {-1}}}},
        {.id = "about-us", .name = "About us", .category = business, .keywords = "company team corporate office presentation", .format = wide, .music = "moving-forward", .filter = "clear",
         .shots = {{3.2, FadeWhite, ZoomIn}, {3, WipeLeft, Left}, {3, WipeLeft, ZoomOut}, {3, WipeLeft, Right}, {3.4, Dissolve, ZoomIn}},
         .texts = {{"Company", "Your company", "headline", 120, 0, {0}}, {"Who you are", "Who we are", "headline", 80, 0.36, {1}}, {"What you do", "What we do", "headline", 80, 0.36, {2}},
                   {"Why you", "Why people choose us", "headline", 80, 0.36, {3}}, {"Contact", "Let's talk: www.example.com", "headline", 72, 0, {-1}}}},
        {.id = "house-tour", .name = "House tour", .category = business, .keywords = "home property real estate rooms rent interior", .format = wide, .music = "late-night", .filter = "bright",
         .shots = {{3.4, FadeWhite, ZoomIn}, {3.2, Dissolve, Left}, {3.2, Dissolve, Right}, {3.2, Dissolve, Left}, {3.2, Dissolve, Right}, {3.6, Dissolve, ZoomOut}},
         .texts = {{"Title", "Welcome home", "white-label", 110, 0, {0}}, {"First room", "Living room", "white-label", 76, 0.36, {1}}, {"Second room", "Kitchen", "white-label", 76, 0.36, {2}},
                   {"Third room", "Bedroom", "white-label", 76, 0.36, {3}}, {"Contact", "Book a visit", "white-label", 90, 0, {-1}}}},

        {.id = "film-trailer", .name = "Film trailer", .category = film, .keywords = "cinema movie epic dramatic hollywood", .format = wide, .music = "big-horizon", .filter = "tealOrange",
         .shots = {{3.2, FadeBlack, ZoomIn}, {2.6, FadeBlack, Left}, {2.6, FadeBlack, ZoomOut}, {1.4, None, ZoomIn}, {1.4, Flash, ZoomIn}, {1.4, None, ZoomOut}, {4, FadeBlack, ZoomIn, E::LensFlash}},
         .texts = {{"First line", "This year", "soft-shadow", 120, 0, {0}}, {"Second line", "One story changes everything", "soft-shadow", 96, 0, {2}}, {"Title", "The title", "golden", 170, 0, {-1}},
                   {"Line below", "Coming soon", "soft-shadow", 66, 0.17, {-1}}}},
        {.id = "dark-secret", .name = "Dark secret", .category = film, .keywords = "suspense thriller horror mystery crime scary", .format = wide, .music = "closing-in", .filter = "bleak", .effect = E::GrainyCrackle,
         .shots = {{3.6, FadeBlack, ZoomIn}, {3, FadeBlack, ZoomIn}, {3, Dissolve, Left}, {3, FadeBlack, ZoomIn}, {4, FadeBlack, ZoomIn}},
         .texts = {{"First line", "Nobody was supposed to know", "typewriter", 64, 0.3, {0}}, {"Second line", "Until that night", "typewriter", 64, 0.3, {2}}, {"Title", "Dark secret", "serif", 150, 0, {-1}}}},
        {.id = "old-film", .name = "Old film", .category = film, .keywords = "vintage retro silent sepia history", .format = wide, .music = "late-night", .filter = "sepia", .effect = E::AgedFilmGrain,
         .shots = {{3.2, FadeBlack, Still}, {2.8, None, Still}, {2.8, FadeBlack, Still}, {2.8, None, Still}, {3.4, FadeBlack, Still}},
         .texts = {{"Title", "Once upon a time", "serif", 120, 0, {0}}, {"Ending", "The end", "serif", 150, 0, {-1}}}},

        {.id = "merry-christmas", .name = "Merry Christmas", .category = seasons, .keywords = "winter snow holidays santa greeting xmas", .format = wide, .music = "still-water", .filter = "honey",
         .shots = {{4, FadeBlack, ZoomIn, E::FrostySnow}, {3.2, Dissolve, ZoomOut}, {3.2, Dissolve, ZoomIn, E::SnowBokehGlow}, {3.2, Dissolve, ZoomOut}, {4, Dissolve, ZoomIn, E::FrostySnow}},
         .texts = {{"Title", "Merry Christmas", "golden", 150, 0, {0}}, {"Ending", "With love from all of us", "script", 110, 0, {-1}}},
         .stickers = {{"gift", 0.36, 0.24, 0.32, {-1}}}},
        {.id = "new-year", .name = "Happy New Year", .category = seasons, .keywords = "fireworks midnight countdown celebrate greeting review", .format = tall, .music = "neon-drive", .filter = "goldenFilm",
         .shots = {{2.6, FadeBlack, ZoomIn, E::RadialSparkles}, {1.4, Zoom, ZoomOut}, {1.4, Dissolve, ZoomIn}, {1.4, Zoom, ZoomOut}, {1.4, Dissolve, ZoomIn}, {1.4, Zoom, ZoomOut}, {3.4, Flash, ZoomIn, E::RadialSparkles}},
         .texts = {{"Title", "What a year", "golden", 140, 0, {0}}, {"Ending", "Happy New Year!", "golden", 140, 0, {-1}}},
         .stickers = {{"fireworks", 0, -0.27, 0.42, {-1}}}},
        {.id = "halloween", .name = "Halloween", .category = seasons, .keywords = "scary pumpkin spooky trick treat october costume", .format = tall, .music = "closing-in", .filter = "moonlight",
         .shots = {{2.8, FadeBlack, ZoomIn, E::PumpkinFloat}, {2, Glitch, ZoomOut}, {2, FadeBlack, ZoomIn, E::RedNight}, {2, Glitch, ZoomOut}, {3, FadeBlack, ZoomIn, E::PumpkinFloat}},
         .texts = {{"Title", "Trick or treat", "loud", 160, 0, {0}}, {"Ending", "Happy Halloween", "loud", 150, 0, {-1}}}},
    };
}

/// Shots from the first to the last, with those between them repeated as needed.
QList<TemplateShot> shotsFor(const VideoTemplate& t, qsizetype pictures)
{
    const auto n = t.shots.size();
    if (pictures <= n || n < 3) return t.shots;
    QList<TemplateShot> out{t.shots.first()};
    for (qsizetype i = 0; i < pictures - 2; ++i) out.append(t.shots[1 + i % (n - 2)]);
    out.append(t.shots.last());
    return out;
}

/// Makes the picture cover the canvas, or fit into it, and lets it move.
void frame(const Project& p, Clip& c, const MediaAsset& a, bool fill, TemplateMove move, bool effect)
{
    if (!fill || a.width <= 0 || a.height <= 0) return;
    const double picture = double(a.width) / a.height, canvas = double(p.width) / p.height;
    const double cover = std::max(picture / canvas, canvas / picture);
    if (effect) {
        // An effect is drawn on the picture, so only what can be seen of it is left.
        const double cut = std::min(kMaxCrop, 1 - 1 / cover) / 2;
        (picture > canvas ? c.cropLeft : c.cropTop) = cut;
        (picture > canvas ? c.cropRight : c.cropBottom) = cut;
    }
    constexpr double kCloser = 1.12, kAway = 0.05; // the edges stay outside the canvas
    Keyframe from{.offset = 0, .scale = std::min(20.0, cover), .smooth = false}, to = from;
    c.scale = from.scale;
    switch (move) {
    case TemplateMove::Still: return;
    case TemplateMove::ZoomIn: to.scale *= kCloser; break;
    case TemplateMove::ZoomOut: from.scale *= kCloser; break;
    default: {
        const bool across = move == TemplateMove::Left || move == TemplateMove::Right;
        const double way = move == TemplateMove::Left || move == TemplateMove::Up ? kAway : -kAway;
        from.scale = to.scale = from.scale * kCloser;
        (across ? from.posX : from.posY) = way;
        (across ? to.posX : to.posY) = -way;
    }
    }
    to.offset = roundToFrame(c.duration - frameDuration(p.fps), p.fps);
    if (to.offset > 0) c.keyframes = {from, to};
}

} // namespace

const QList<VideoTemplate>& videoTemplates()
{
    static const QList<VideoTemplate> list = makeTemplates();
    return list;
}

const VideoTemplate* videoTemplate(const QString& id)
{
    for (const auto& t : videoTemplates())
        if (t.id == id) return &t;
    return nullptr;
}

QSet<QString> ops::addTemplate(Project& p, const VideoTemplate& t, const TemplateChoices& choices)
{
    QStringList media;
    for (const auto& id : choices.media)
        if (const auto* a = p.asset(id); a && a->hasVideo() && !a->missing) media.append(id);
    if (media.isEmpty() || t.shots.isEmpty()) return {};
    if (!choices.format.isEmpty()) {
        p.width = choices.format.width();
        p.height = choices.format.height();
    }
    const TimeUs begin = roundToFrame(p.duration(), p.fps), frameLength = frameDuration(p.fps);
    const auto shots = shotsFor(t, media.size());
    QSet<QString> added;

    // The pictures, on the main track if possible.
    QString trackId = p.tracks[p.trackCount(TrackKind::Video) - 1].id;
    if (const auto& main = p.tracks[p.trackIndex(trackId)]; main.locked || main.hidden) trackId = addTrack(p, TrackKind::Video);
    QHash<QString, int> uses, used;
    for (int i = 0; i < shots.size(); ++i) ++uses[media[i % media.size()]];
    QList<TimeSpan> spans;
    TimeUs at = begin;
    // They come after everything else and on whole frames, so they can simply be appended with what lies over them. Placing
    // them one by one would take long with hundreds.
    auto& pictures = p.tracks[p.trackIndex(trackId)].clips;
    for (int i = 0; i < shots.size(); ++i) {
        const auto& shot = shots[i];
        const MediaAsset a = *p.asset(media[i % media.size()]);
        Clip c = makeAssetClip(p, a);
        const TimeUs wanted = std::max(frameLength, roundToFrame(at + TimeUs(std::llround(shot.seconds * choices.pace * kSecond)), p.fps) - at);
        if (a.kind == MediaKind::Video && a.duration > 0) {
            // A video that is shown several times goes on instead of starting again.
            const TimeUs last = std::max<TimeUs>(0, a.duration - wanted - frameLength);
            c.sourceIn = std::min(last, a.duration / uses[a.id] * used[a.id]++);
            c.duration = std::min(wanted, maxDuration(p, c));
        } else {
            c.duration = wanted;
        }
        c.muted = a.hasAudio && !choices.sound;
        c.filter = t.filter;
        frame(p, c, a, choices.fill, shot.move, shot.effect != EffectType::None || t.effect != EffectType::None);
        c.start = at;
        c.duration = std::max(frameLength, roundToFrame(at + c.duration, p.fps) - at);
        if (shot.cut != TransitionType::None) c.transitions = {{.id = newId(), .type = shot.cut, .duration = std::max(frameLength, std::min(kDefaultTransition, c.duration / 2))}};
        if (shot.effect != EffectType::None) c.effects = {{.id = newId(), .type = shot.effect, .amount = effectInfo(shot.effect)->amount, .duration = c.duration}};
        at = c.end();
        spans.append({c.start, at});
        added.insert(c.id);
        pictures.append(c);
    }
    const TimeUs end = at;
    if (t.effect != EffectType::None) addEffect(p, p.trackIndex(trackId), t.effect, begin, end - begin);
    const TimeUs outro = std::min(kDefaultTransition, (spans.last().end - spans.last().start) / 3);
    addTransition(p, p.trackIndex(trackId), TransitionType::FadeBlack, end - outro, outro);

    // Texts and stickers go above them, each on the lowest track with room.
    const auto spanOf = [&](const TemplateSpan& s) {
        const int n = int(spans.size()), first = std::clamp(s.shot < 0 ? n + s.shot : s.shot, 0, n - 1);
        return TimeSpan{spans[first].start, spans[std::min(n - 1, first + std::max(1, s.shots) - 1)].end};
    };
    QStringList above;
    const auto put = [&](Clip c, const TimeSpan& when) {
        c.duration = when.end - when.start;
        int target = -1;
        for (int i = p.trackIndex(trackId) - 1; i >= 0 && target < 0; --i)
            if (const auto& track = p.tracks[i]; !track.locked && !track.hidden && isFree(track, when.start, when.end)) target = i;
        const QString id = target >= 0 ? insertClip(p, c, target, when.start) : insertOnNewTrack(p, c, when.start);
        added.insert(id);
        above.append(id);
    };
    for (int i = 0; i < t.stickers.size(); ++i) {
        const auto* a = p.asset(choices.stickers.value(i));
        if (!a || a->missing) continue;
        const auto& s = t.stickers[i];
        Clip c = makeAssetClip(p, *a);
        c.posX = s.posX;
        c.posY = s.posY;
        c.scale = overlayScale(p, *a, s.size);
        put(c, spanOf(s.when));
    }
    for (int i = 0; i < t.texts.size(); ++i) {
        const auto& text = t.texts[i];
        const QString words = choices.words.value(i).trimmed();
        const auto* style = captionStyle(text.style);
        if (words.isEmpty() || !style) continue;
        Clip c = makeTextClip(p, style->look, text.posY);
        c.text.text = words;
        c.text.size = text.size;
        c.text.caption.clear(); // a title, and no part of the subtitles
        put(c, spanOf(text.when));
    }
    for (const auto& id : above) {
        const int track = p.trackIndexOfClip(id);
        const Clip c = *p.clip(id);
        const TimeUs fade = std::min(kSecond * 3 / 10, c.duration / 4);
        if (c.type == ClipType::Media || c.text.motion == TextMotion::None) addTransition(p, track, TransitionType::Dissolve, c.start, fade);
        const auto& all = p.tracks[track].clips;
        if (std::none_of(all.cbegin(), all.cend(), [&](const Clip& o) { return o.start == c.end(); })) addTransition(p, track, TransitionType::Dissolve, c.end() - fade, fade);
    }

    // Music as long as the pictures, from the beginning again if it is too short.
    if (const auto* found = p.asset(choices.music); found && found->hasAudio && !found->missing) {
        const MediaAsset music = *found;
        int target = -1;
        for (int i = p.trackCount(TrackKind::Video); i < p.tracks.size() && target < 0; ++i)
            if (!p.tracks[i].locked && !p.tracks[i].muted && isFree(p.tracks[i], begin, end)) target = i;
        if (target < 0) target = p.trackIndex(addTrack(p, TrackKind::Audio));
        for (TimeUs from = begin; from < end;) {
            Clip c = makeAssetClip(p, music);
            c.duration = std::min(c.duration, end - from);
            c.duck = choices.sound;
            if (from + c.duration >= end) c.fadeOut = std::min(3 * kSecond / 2, c.duration);
            from += c.duration;
            added.insert(insertClip(p, c, target, from - c.duration));
        }
    }
    return added;
}

} // namespace fw
