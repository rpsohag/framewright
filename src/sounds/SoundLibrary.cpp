#include "sounds/SoundLibrary.h"

#include "core/Log.h"
#include "sounds/Recipes.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QHash>
#include <QSaveFile>
#include <QtEndian>
#include <algorithm>
#include <cmath>

namespace fw {
namespace {

using Recipe = synth::Bus (*)(double);

struct Entry {
    const char* id;
    const char* name;
    const char* group;
    const char* mood;
    double seconds;
    Recipe recipe;
};

constexpr Entry kEntries[] = {
    {"sunny-day", "Sunny day", "", "Happy, acoustic", 60, recipes::sunnyDay},
    {"moving-forward", "Moving forward", "", "Uplifting, business", 60, recipes::movingForward},
    {"late-night", "Late night", "", "Relaxed, lo-fi", 60, recipes::lateNight},
    {"neon-drive", "Neon drive", "", "Energetic, retro", 57, recipes::neonDrive},
    {"street-steps", "Street steps", "", "Cool, hip-hop", 58, recipes::streetSteps},
    {"big-horizon", "Big horizon", "", "Epic, cinematic", 63, recipes::bigHorizon},
    {"still-water", "Still water", "", "Calm, ambient", 64, recipes::stillWater},
    {"closing-in", "Closing in", "", "Tense, suspense", 47, recipes::closingIn},

    {"whoosh", "Whoosh", "Transitions", "", 0.9, recipes::whoosh},
    {"quick-swish", "Quick swish", "Transitions", "", 0.4, recipes::quickSwish},
    {"deep-pass", "Deep pass-by", "Transitions", "", 1.8, recipes::deepPass},
    {"riser", "Riser", "Transitions", "", 3, recipes::riser},
    {"reverse-swell", "Reverse swell", "Transitions", "", 2, recipes::reverseSwell},
    {"impact", "Impact", "Transitions", "", 3, recipes::impact},
    {"sub-drop", "Bass drop", "Transitions", "", 1.6, recipes::subDrop},
    {"glitch", "Digital glitch", "Transitions", "", 0.9, recipes::glitch},

    {"click", "Click", "Interface", "", 0.15, recipes::click},
    {"pop", "Pop", "Interface", "", 0.2, recipes::pop},
    {"ding", "Ding", "Interface", "", 2, recipes::ding},
    {"notification", "Notification", "Interface", "", 1.4, recipes::notification},
    {"success", "Success", "Interface", "", 1.9, recipes::success},
    {"wrong", "Wrong answer", "Interface", "", 0.7, recipes::wrong},
    {"coin", "Coin", "Interface", "", 0.9, recipes::coin},
    {"typing", "Typing", "Interface", "", 4, recipes::typing},
    {"shutter", "Camera shutter", "Interface", "", 0.35, recipes::shutter},

    {"applause", "Applause", "Real life", "", 6, recipes::applause},
    {"drum-roll", "Drum roll", "Real life", "", 4, recipes::drumRoll},
    {"heartbeat", "Heartbeat", "Real life", "", 6, recipes::heartbeat},
    {"clock", "Clock ticking", "Real life", "", 6, recipes::clockTicking},
    {"rain", "Rain", "Real life", "", 15, recipes::rain},
    {"wind", "Wind", "Real life", "", 12, recipes::wind},
    {"thunder", "Thunder", "Real life", "", 7, recipes::thunder},
    {"water-drop", "Water drop", "Real life", "", 1, recipes::waterDrop},
};

const QString kFolder = QStringLiteral("sounds");

/// 16-bit stereo WAV.
QByteArray wav(const synth::Bus& bus)
{
    const auto bytes = quint32(bus.frames()) * 4;
    QByteArray out;
    out.reserve(qsizetype(bytes) + 44);
    const auto put32 = [&](quint32 v) { v = qToLittleEndian(v); out.append(reinterpret_cast<const char*>(&v), 4); };
    const auto put16 = [&](quint16 v) { v = qToLittleEndian(v); out.append(reinterpret_cast<const char*>(&v), 2); };
    out.append("RIFF");
    put32(36 + bytes);
    out.append("WAVEfmt ");
    put32(16);
    put16(1); // PCM
    put16(2);
    put32(synth::kRate);
    put32(synth::kRate * 4);
    put16(4);
    put16(16);
    out.append("data");
    put32(bytes);
    for (int i = 0; i < bus.frames(); ++i)
        for (const float x : {bus.l[std::size_t(i)], bus.r[std::size_t(i)]}) put16(quint16(qint16(std::lround(std::clamp(x, -1.0f, 1.0f) * 32767.0f))));
    return out;
}

} // namespace

SoundLibrary::SoundLibrary(QObject* parent) : QObject(parent)
{
    m_pool.setMaxThreadCount(2);
    m_pool.setThreadPriority(QThread::LowPriority);
}

SoundLibrary::~SoundLibrary()
{
    m_pool.clear();
    m_pool.waitForDone();
}

const QList<SoundLibrary::Sound>& SoundLibrary::sounds()
{
    static const QList<Sound> list = [] {
        QList<Sound> out;
        for (const auto& e : kEntries)
            out.append({QString::fromLatin1(e.id), QString::fromLatin1(e.name), QString::fromLatin1(e.group), QString::fromLatin1(e.mood), TimeUs(std::llround(e.seconds * kSecond)), !*e.group});
        return out;
    }();
    return list;
}

const SoundLibrary::Sound* SoundLibrary::find(const QString& id)
{
    for (const auto& s : sounds())
        if (s.id == id) return &s;
    return nullptr;
}

QString SoundLibrary::filePath(const Sound& s) { return QDir::cleanPath(dataDirectory() + '/' + kFolder + '/' + s.name + QStringLiteral(".wav")); }

const SoundLibrary::Sound* SoundLibrary::fromPath(const QString& path)
{
    const QFileInfo info(path);
    if (info.dir().dirName() != kFolder || info.path().section('/', -2, -2).compare(QFileInfo(dataDirectory()).fileName(), Qt::CaseInsensitive) != 0) return nullptr;
    for (const auto& s : sounds())
        if (info.fileName().compare(s.name + QStringLiteral(".wav"), Qt::CaseInsensitive) == 0) return &s;
    return nullptr;
}

QString SoundLibrary::create(const Sound& s)
{
    const QString path = filePath(s);
    if (QFileInfo::exists(path)) return {};
    const auto* e = std::find_if(std::begin(kEntries), std::end(kEntries), [&](const Entry& k) { return s.id == QLatin1String(k.id); });
    if (e == std::end(kEntries)) return QStringLiteral("There is no such sound.");
    QElapsedTimer timer;
    timer.start();
    const QByteArray data = wav(e->recipe(e->seconds));
    QDir().mkpath(QFileInfo(path).path());
    QSaveFile f(path); // appears complete or not at all
    if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size() || !f.commit()) {
        qCWarning(lcMedia) << "Could not write sound:" << path << f.errorString();
        return QStringLiteral("%1 could not be saved in %2 (%3).").arg(s.name, QDir::toNativeSeparators(QFileInfo(path).path()), f.errorString());
    }
    qCInfo(lcMedia) << "Made sound" << s.id << "in" << timer.elapsed() << "ms";
    return {};
}

void SoundLibrary::prepare(const QString& id)
{
    const auto* s = find(id);
    if (!s || m_busy.contains(id)) return;
    m_busy.insert(id);
    m_pool.start([this, sound = *s] {
        const QString error = create(sound);
        // The destructor waits for this, and calls queued to a dead object are dropped.
        QMetaObject::invokeMethod(this, [this, sound, error] {
            m_busy.remove(sound.id);
            if (error.isEmpty()) emit ready(sound.id, filePath(sound));
            else emit failed(sound.id, error);
        }, Qt::QueuedConnection);
    });
}

} // namespace fw
