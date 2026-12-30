#include "core/ProjectFile.h"

#include "core/Log.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>
#include <algorithm>

namespace fw {
namespace {

template <typename E> struct EnumName { E value; const char* name; };

constexpr EnumName<MediaKind> kMediaKinds[] = {{MediaKind::Video, "video"}, {MediaKind::Audio, "audio"}, {MediaKind::Image, "image"}};
constexpr EnumName<TransitionType> kTransitions[] = {
    {TransitionType::None, "none"},         {TransitionType::Dissolve, "dissolve"}, {TransitionType::FadeBlack, "fadeBlack"},
    {TransitionType::WipeLeft, "wipeLeft"}, {TransitionType::PushLeft, "pushLeft"}, {TransitionType::Zoom, "zoom"},
    {TransitionType::Iris, "iris"},
    {TransitionType::FadeWhite, "fadeWhite"}, {TransitionType::Flash, "flash"}, {TransitionType::Blur, "blur"},
    {TransitionType::WipeRight, "wipeRight"}, {TransitionType::WipeUp, "wipeUp"}, {TransitionType::WipeDown, "wipeDown"},
    {TransitionType::WipeDiagonal, "wipeDiagonal"}, {TransitionType::Clock, "clock"}, {TransitionType::Blinds, "blinds"},
    {TransitionType::Split, "split"}, {TransitionType::PushRight, "pushRight"}, {TransitionType::PushUp, "pushUp"},
    {TransitionType::PushDown, "pushDown"}, {TransitionType::Cover, "cover"}, {TransitionType::Reveal, "reveal"},
    {TransitionType::Diamond, "diamond"}, {TransitionType::Checker, "checker"}, {TransitionType::WhipPan, "whipPan"},
    {TransitionType::Spin, "spin"}, {TransitionType::Pixelate, "pixelate"}, {TransitionType::Glitch, "glitch"},
    {TransitionType::Ripple, "ripple"}};
static_assert(std::size(kTransitions) == kTransitionCount);
constexpr EnumName<TextMotion> kMotions[] = {{TextMotion::None, "none"}, {TextMotion::Pop, "pop"}, {TextMotion::Highlight, "highlight"}, {TextMotion::Box, "box"},
                                             {TextMotion::Fill, "fill"}, {TextMotion::Reveal, "reveal"}, {TextMotion::OneWord, "oneWord"}, {TextMotion::Type, "type"}};
constexpr const char* kAligns[] = {"left", "center", "right"};

template <typename E, std::size_t N> QString enumName(const EnumName<E> (&table)[N], E v)
{
    for (const auto& e : table)
        if (e.value == v) return QString::fromLatin1(e.name);
    return {};
}
template <typename E, std::size_t N> E enumValue(const EnumName<E> (&table)[N], const QString& s, E fallback)
{
    for (const auto& e : table)
        if (s == QLatin1String(e.name)) return e.value;
    return fallback;
}

TimeUs readTime(const QJsonObject& o, const char* key) { return std::max<TimeUs>(0, o[QLatin1String(key)].toInteger()); }

double readNumber(const QJsonObject& o, const char* key, double fallback, double lo, double hi)
{
    const double v = o[QLatin1String(key)].toDouble(fallback);
    return std::isfinite(v) ? std::clamp(v, lo, hi) : fallback;
}

QJsonObject assetToJson(const MediaAsset& a, const QDir* base)
{
    QJsonObject o{{"id", a.id},           {"path", a.path},           {"name", a.name},
                  {"kind", enumName(kMediaKinds, a.kind)},            {"duration", qint64(a.duration)},
                  {"width", a.width},     {"height", a.height},       {"fps", a.fps},
                  {"hasAudio", a.hasAudio}, {"videoCodec", a.videoCodec}, {"audioCodec", a.audioCodec},
                  {"sampleRate", a.sampleRate}, {"channels", a.channels}, {"fileSize", qint64(a.fileSize)},
                  {"modified", qint64(a.modified)}};
    if (base) {
        const QString rel = base->relativeFilePath(a.path);
        if (!QDir::isAbsolutePath(rel)) o["relativePath"] = rel; // absolute means it is on another drive
    }
    return o;
}

MediaAsset assetFromJson(const QJsonObject& o, const QDir* base)
{
    MediaAsset a;
    a.id = o["id"].toString();
    a.path = o["path"].toString();
    a.name = o["name"].toString(QFileInfo(a.path).fileName());
    a.kind = enumValue(kMediaKinds, o["kind"].toString(), MediaKind::Video);
    a.duration = readTime(o, "duration");
    a.width = o["width"].toInt();
    a.height = o["height"].toInt();
    a.fps = o["fps"].toDouble();
    a.hasAudio = o["hasAudio"].toBool();
    a.videoCodec = o["videoCodec"].toString();
    a.audioCodec = o["audioCodec"].toString();
    a.sampleRate = o["sampleRate"].toInt();
    a.channels = o["channels"].toInt();
    a.fileSize = o["fileSize"].toInteger();
    a.modified = o["modified"].toInteger();
    if (base && !QFileInfo::exists(a.path) && o.contains("relativePath")) {
        const QString moved = QDir::cleanPath(base->absoluteFilePath(o["relativePath"].toString()));
        if (QFileInfo::exists(moved)) a.path = moved;
    }
    return a;
}

/// Files are stored like those of assets, so that a project folder can be moved.
QJsonObject filterToJson(const Clip& c, const QDir* base)
{
    QJsonObject o{{"amount", c.filterAmount}};
    if (!isFilterFile(c.filter)) {
        o["id"] = c.filter;
        return o;
    }
    o["path"] = c.filter;
    if (base)
        if (const QString rel = base->relativeFilePath(c.filter); !QDir::isAbsolutePath(rel)) o["relativePath"] = rel;
    return o;
}

QJsonObject clipToJson(const Clip& c, const QDir* base)
{
    QJsonObject o{{"id", c.id},
                  {"type", c.type == ClipType::Text ? "text" : "media"},
                  {"start", qint64(c.start)},
                  {"duration", qint64(c.duration)},
                  {"transform", QJsonObject{{"x", c.posX}, {"y", c.posY}, {"scale", c.scale}, {"rotation", c.rotation}, {"opacity", c.opacity}}}};
    if (c.type == ClipType::Media) {
        o["assetId"] = c.assetId;
        o["sourceIn"] = qint64(c.sourceIn);
        if (c.speed != 1) o["speed"] = c.speed;
        o["adjust"] = QJsonObject{{"brightness", c.brightness}, {"contrast", c.contrast}, {"saturation", c.saturation}};
        if (c.cropLeft > 0 || c.cropTop > 0 || c.cropRight > 0 || c.cropBottom > 0)
            o["crop"] = QJsonObject{{"left", c.cropLeft}, {"top", c.cropTop}, {"right", c.cropRight}, {"bottom", c.cropBottom}};
        if (!c.filter.isEmpty()) o["filter"] = filterToJson(c, base);
        if (c.key != ChromaKey())
            o["key"] = QJsonObject{{"on", c.key.on}, {"color", c.key.color.name()}, {"range", c.key.range}, {"softness", c.key.softness}, {"spill", c.key.spill}};
        o["audio"] = QJsonObject{{"volume", c.volume}, {"muted", c.muted}, {"fadeIn", qint64(c.fadeIn)}, {"fadeOut", qint64(c.fadeOut)},
                                 {"balance", c.balance}, {"bass", c.bass}, {"voice", c.voice}, {"treble", c.treble}, {"denoise", c.denoise}, {"duck", c.duck}};
    } else {
        const auto& t = c.text;
        o["text"] = QJsonObject{{"content", t.text}, {"family", t.family}, {"size", t.size}, {"color", t.color.name(QColor::HexArgb)},
                                {"bold", t.bold}, {"italic", t.italic}, {"align", kAligns[std::clamp(t.align, 0, 2)]}, {"shadow", t.shadow},
                                {"background", t.background}, {"backgroundColor", t.backgroundColor.name(QColor::HexArgb)},
                                {"outline", t.outline}, {"outlineColor", t.outlineColor.name(QColor::HexArgb)}, {"glow", t.glow}, {"glowColor", t.glowColor.name(QColor::HexArgb)},
                                {"weight", t.weight}, {"capitals", t.capitals}, {"motion", enumName(kMotions, t.motion)}, {"accentColor", t.accentColor.name(QColor::HexArgb)}, {"caption", t.caption}};
    }
    if (!c.keyframes.isEmpty()) {
        QJsonArray list;
        for (const auto& k : c.keyframes)
            list.append(QJsonObject{{"offset", qint64(k.offset)}, {"x", k.posX}, {"y", k.posY}, {"scale", k.scale}, {"rotation", k.rotation}, {"opacity", k.opacity}, {"smooth", k.smooth}});
        o["keyframes"] = list;
    }
    if (!c.effects.isEmpty()) {
        QJsonArray list;
        for (const auto& e : c.effects)
            if (const auto* info = effectInfo(e.type))
                list.append(QJsonObject{{"id", e.id}, {"type", info->id}, {"amount", e.amount}, {"offset", qint64(e.offset)}, {"duration", qint64(e.duration)}});
        o["effects"] = list;
    }
    if (!c.transitions.isEmpty()) {
        QJsonArray list;
        for (const auto& t : c.transitions)
            list.append(QJsonObject{{"id", t.id}, {"type", enumName(kTransitions, t.type)}, {"offset", qint64(t.offset)}, {"duration", qint64(t.duration)}});
        o["transitions"] = list;
    }
    return o;
}

Clip clipFromJson(const QJsonObject& o, const QDir* base)
{
    Clip c;
    c.id = o["id"].toString();
    c.type = o["type"].toString() == QLatin1String("text") ? ClipType::Text : ClipType::Media;
    c.assetId = o["assetId"].toString();
    c.start = readTime(o, "start");
    c.duration = readTime(o, "duration");
    c.sourceIn = readTime(o, "sourceIn");
    const auto tr = o["transform"].toObject();
    c.posX = readNumber(tr, "x", 0, -5, 5);
    c.posY = readNumber(tr, "y", 0, -5, 5);
    c.scale = readNumber(tr, "scale", 1, 0.01, 20);
    c.rotation = readNumber(tr, "rotation", 0, -360, 360);
    c.opacity = readNumber(tr, "opacity", 1, 0, 1);
    for (const auto v : o["keyframes"].toArray()) {
        const auto k = v.toObject();
        c.keyframes.append({.offset = k["offset"].toInteger(), .posX = readNumber(k, "x", 0, -5, 5), .posY = readNumber(k, "y", 0, -5, 5), .scale = readNumber(k, "scale", 1, 0.01, 20),
                            .rotation = readNumber(k, "rotation", 0, -360, 360), .opacity = readNumber(k, "opacity", 1, 0, 1), .smooth = k["smooth"].toBool(true)});
    }
    std::sort(c.keyframes.begin(), c.keyframes.end(), [](const Keyframe& a, const Keyframe& b) { return a.offset < b.offset; });
    c.keyframes.erase(std::unique(c.keyframes.begin(), c.keyframes.end(), [](const Keyframe& a, const Keyframe& b) { return a.offset == b.offset; }), c.keyframes.end());
    const auto crop = o["crop"].toObject();
    c.cropLeft = readNumber(crop, "left", 0, 0, kMaxCrop);
    c.cropTop = readNumber(crop, "top", 0, 0, kMaxCrop);
    c.cropRight = readNumber(crop, "right", 0, 0, kMaxCrop - c.cropLeft);
    c.cropBottom = readNumber(crop, "bottom", 0, 0, kMaxCrop - c.cropTop);
    const auto key = o["key"].toObject();
    c.key.on = key["on"].toBool();
    if (const QColor colour(key["color"].toString()); colour.isValid()) c.key.color = colour;
    c.key.range = readNumber(key, "range", c.key.range, 0, 1);
    c.key.softness = readNumber(key, "softness", c.key.softness, 0, 1);
    c.key.spill = readNumber(key, "spill", c.key.spill, 0, 1);
    c.speed = readNumber(o, "speed", 1, kMinSpeed, kMaxSpeed);
    const auto filter = o["filter"].toObject();
    c.filter = filter["id"].toString();
    if (const QString path = filter["path"].toString(); isFilterFile(path)) {
        c.filter = path;
        const QString moved = base && filter.contains("relativePath") ? QDir::cleanPath(base->absoluteFilePath(filter["relativePath"].toString())) : QString();
        if (!QFileInfo::exists(path) && isFilterFile(moved) && QFileInfo::exists(moved)) c.filter = moved;
    }
    c.filterAmount = readNumber(filter, "amount", 1, 0, 1);
    const auto adj = o["adjust"].toObject();
    c.brightness = readNumber(adj, "brightness", 0, -1, 1);
    c.contrast = readNumber(adj, "contrast", 0, -1, 1);
    c.saturation = readNumber(adj, "saturation", 0, -1, 1);
    const auto au = o["audio"].toObject();
    c.volume = readNumber(au, "volume", 1, 0, kMaxVolume);
    c.muted = au["muted"].toBool();
    c.fadeIn = readTime(au, "fadeIn");
    c.fadeOut = readTime(au, "fadeOut");
    c.balance = readNumber(au, "balance", 0, -1, 1);
    c.bass = readNumber(au, "bass", 0, -12, 12);
    c.voice = readNumber(au, "voice", 0, -12, 12);
    c.treble = readNumber(au, "treble", 0, -12, 12);
    c.denoise = readNumber(au, "denoise", 0, 0, 1);
    c.duck = au["duck"].toBool();
    for (const auto v : o["effects"].toArray()) {
        const auto eo = v.toObject();
        const auto info = std::find_if(effectInfos().cbegin(), effectInfos().cend(), [&](const EffectInfo& i) { return i.id == eo["type"].toString(); });
        if (info == effectInfos().cend()) continue;
        Effect e{.id = eo["id"].toString(), .type = info->type, .amount = readNumber(eo, "amount", info->amount, 0, 1), .offset = eo["offset"].toInteger(), .duration = readTime(eo, "duration")};
        if (!eo.contains("duration")) { // from when an effect was for a whole clip, and several could be on it
            if (!c.effects.isEmpty()) continue;
            e.offset = 0;
            e.duration = c.duration;
        }
        if (e.id.isEmpty()) e.id = newId();
        if (e.duration <= 0 || e.offset < -e.duration || e.offset >= c.duration) continue;
        c.effects.append(e);
    }
    QJsonArray transitions = o["transitions"].toArray();
    if (o.contains("transition")) transitions = {o["transition"]}; // version 1: at most one, always at the start of the clip
    for (const auto v : transitions) {
        const auto to = v.toObject();
        Transition t{.id = to["id"].toString(), .type = enumValue(kTransitions, to["type"].toString(), TransitionType::None),
                     .offset = to["offset"].toInteger(), .duration = std::min(readTime(to, "duration"), c.duration * 2)};
        if (t.id.isEmpty()) t.id = newId();
        if (t.type == TransitionType::None || t.duration <= 0 || t.offset < -t.duration || t.offset >= c.duration) continue;
        c.transitions.append(t);
    }
    if (c.type == ClipType::Text) {
        const auto t = o["text"].toObject();
        const TextStyle def;
        c.text.text = t["content"].toString();
        c.text.family = t["family"].toString(def.family);
        c.text.size = readNumber(t, "size", def.size, 4, 1000);
        c.text.color = QColor::fromString(t["color"].toString(QStringLiteral("#ffffffff")));
        if (!c.text.color.isValid()) c.text.color = def.color;
        c.text.bold = t["bold"].toBool(def.bold);
        c.text.italic = t["italic"].toBool();
        const QString al = t["align"].toString(QStringLiteral("center"));
        for (int i = 0; i < 3; ++i)
            if (al == QLatin1String(kAligns[i])) c.text.align = i;
        c.text.shadow = t["shadow"].toBool(def.shadow);
        c.text.background = t["background"].toBool();
        c.text.backgroundColor = QColor::fromString(t["backgroundColor"].toString());
        if (!c.text.backgroundColor.isValid()) c.text.backgroundColor = def.backgroundColor;
        const auto colour = [&](const char* key, const QColor& fallback) {
            const auto read = QColor::fromString(t[QLatin1String(key)].toString());
            return read.isValid() ? read : fallback;
        };
        c.text.outline = readNumber(t, "outline", 0, 0, kMaxOutline);
        c.text.outlineColor = colour("outlineColor", def.outlineColor);
        c.text.glow = readNumber(t, "glow", 0, 0, 1);
        c.text.glowColor = colour("glowColor", def.glowColor);
        c.text.weight = int(readNumber(t, "weight", 0, 0, 900));
        c.text.capitals = t["capitals"].toBool();
        c.text.motion = enumValue(kMotions, t["motion"].toString(), TextMotion::None);
        c.text.accentColor = colour("accentColor", def.accentColor);
        c.text.caption = t["caption"].toString();
    }
    return c;
}

} // namespace

QByteArray ProjectFile::toJson(const Project& p, const QString& projectPath)
{
    const QDir base = QFileInfo(projectPath).absoluteDir();
    const QDir* basePtr = projectPath.isEmpty() ? nullptr : &base;
    QJsonArray assets, tracks;
    for (const auto& a : p.assets) assets.append(assetToJson(a, basePtr));
    for (const auto& t : p.tracks) {
        QJsonArray clips;
        for (const auto& c : t.clips) clips.append(clipToJson(c, basePtr));
        tracks.append(QJsonObject{{"id", t.id}, {"kind", t.kind == TrackKind::Video ? "video" : "audio"}, {"muted", t.muted},
                                  {"hidden", t.hidden}, {"locked", t.locked}, {"clips", clips}});
    }
    const QJsonObject root{{"format", "framewright-project"}, {"formatVersion", kFormatVersion}, {"id", p.id}, {"name", p.name},
                           {"canvas", QJsonObject{{"width", p.width}, {"height", p.height}, {"fpsNum", p.fps.num}, {"fpsDen", p.fps.den}}},
                           {"assets", assets}, {"tracks", tracks}};
    return QJsonDocument(root).toJson(QJsonDocument::Indented);
}

std::optional<Project> ProjectFile::fromJson(const QByteArray& json, const QString& projectPath, QString* error)
{
    const auto fail = [&](const QString& m) -> std::optional<Project> {
        if (error) *error = m;
        return std::nullopt;
    };
    QJsonParseError pe;
    const auto doc = QJsonDocument::fromJson(json, &pe);
    if (pe.error != QJsonParseError::NoError)
        return fail(QStringLiteral("The project file is damaged (%1 at byte %2).").arg(pe.errorString()).arg(pe.offset));
    const auto root = doc.object();
    if (root["format"].toString() != QLatin1String("framewright-project")) return fail(QStringLiteral("This is not a Framewright project file."));
    const int version = root["formatVersion"].toInt();
    if (version > kFormatVersion)
        return fail(QStringLiteral("This project was saved by a newer version of Framewright (format %1, this build reads up to %2). "
                                   "Update Framewright to open it.").arg(version).arg(kFormatVersion));
    if (version < 1) return fail(QStringLiteral("The project file has no valid format version."));
    // Version 1 differs only in how a clip's transition is written; clipFromJson() reads both.

    const QDir base = QFileInfo(projectPath).absoluteDir();
    const QDir* basePtr = projectPath.isEmpty() ? nullptr : &base;
    Project p;
    p.id = root["id"].toString();
    if (p.id.isEmpty()) p.id = newId();
    p.name = root["name"].toString(p.name);
    const auto canvas = root["canvas"].toObject();
    p.width = std::clamp(canvas["width"].toInt(1920), 16, 7680) & ~1;
    p.height = std::clamp(canvas["height"].toInt(1080), 16, 7680) & ~1;
    p.fps = {canvas["fpsNum"].toInt(30), canvas["fpsDen"].toInt(1)};
    if (p.fps.num <= 0 || p.fps.den <= 0 || p.fps.value() > 240 || p.fps.value() < 1) p.fps = {30, 1};
    for (const auto v : root["assets"].toArray()) {
        auto a = assetFromJson(v.toObject(), basePtr);
        if (!a.id.isEmpty()) p.assets.append(a);
    }

    QList<Track> video, audio;
    QSet<QString> ids;
    int dropped = 0;
    for (const auto v : root["tracks"].toArray()) {
        const auto o = v.toObject();
        Track t;
        t.id = o["id"].toString();
        if (t.id.isEmpty() || ids.contains(t.id)) t.id = newId();
        ids.insert(t.id);
        t.kind = o["kind"].toString() == QLatin1String("audio") ? TrackKind::Audio : TrackKind::Video;
        t.muted = o["muted"].toBool();
        t.hidden = o["hidden"].toBool();
        t.locked = o["locked"].toBool();
        QList<Clip> clips;
        for (const auto cv : o["clips"].toArray()) clips.append(clipFromJson(cv.toObject(), basePtr));
        std::stable_sort(clips.begin(), clips.end(), [](const Clip& a, const Clip& b) { return a.start < b.start; });
        // The rest of the program relies on unique ids and non-overlapping clips; enforce it on hand-edited files.
        for (auto& c : clips) {
            if (c.id.isEmpty() || ids.contains(c.id)) c.id = newId();
            if (c.duration <= 0 || (!t.clips.isEmpty() && c.start < t.clips.last().end())
                || (t.kind == TrackKind::Audio && c.type == ClipType::Text)) {
                ++dropped;
                continue;
            }
            ids.insert(c.id);
            t.clips.append(c);
        }
        (t.kind == TrackKind::Video ? video : audio).append(t);
    }
    if (dropped) qCWarning(lcProject) << "Dropped" << dropped << "invalid clips while loading" << projectPath;
    if (video.isEmpty()) video.append(Track{.id = newId(), .kind = TrackKind::Video});
    if (audio.isEmpty()) audio.append(Track{.id = newId(), .kind = TrackKind::Audio});
    p.tracks = video + audio;
    refreshMissing(p);
    return p;
}

bool ProjectFile::save(const Project& p, const QString& path, QString* error)
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(toJson(p, path)) < 0 || !f.commit()) {
        if (error) *error = QStringLiteral("Could not write %1: %2").arg(QDir::toNativeSeparators(path), f.errorString());
        qCWarning(lcProject) << "Save failed:" << path << f.errorString();
        return false;
    }
    qCInfo(lcProject) << "Saved" << path;
    return true;
}

std::optional<Project> ProjectFile::load(const QString& path, QString* error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error) *error = QStringLiteral("Could not open %1: %2").arg(QDir::toNativeSeparators(path), f.errorString());
        qCWarning(lcProject) << "Open failed:" << path << f.errorString();
        return std::nullopt;
    }
    auto p = fromJson(f.readAll(), path, error);
    if (p) qCInfo(lcProject) << "Loaded" << path << "assets" << p->assets.size() << "tracks" << p->tracks.size();
    else if (error) qCWarning(lcProject) << "Load failed:" << path << *error;
    return p;
}

bool ProjectFile::refreshMissing(Project& p)
{
    bool changed = false;
    for (auto& a : p.assets) {
        const bool missing = !QFileInfo::exists(a.path);
        if (missing != a.missing) {
            a.missing = missing;
            changed = true;
            if (missing) qCWarning(lcProject) << "Media is missing:" << a.path;
        }
    }
    return changed;
}

} // namespace fw
