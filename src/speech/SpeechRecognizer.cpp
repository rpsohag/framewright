#include "speech/SpeechRecognizer.h"

#include "core/Log.h"
#include "media/Ffmpeg.h"
#include "render/AudioMixer.h"
#include "timeline/Silence.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QStorageInfo>
#include <algorithm>
#include <windows.h>

namespace fw {
namespace {

struct SpeechError {
    QString message;
};
struct Cancelled {};

constexpr int kRate = 16000; ///< what the model listens to
const QString kVersion = QStringLiteral("whisper-b5907");
const QString kProgramUrl = QStringLiteral("https://github.com/ggml-org/whisper.cpp/releases/download/b5907/whisper-bin-x64.zip");
constexpr qint64 kProgramSize = 9'168'428;
const QByteArray kProgramHash = "ecca07b277d943e9b9f4712856a144b857271a6b333104e511e1988e80db582b";
const QString kModelUrl = QStringLiteral("https://huggingface.co/ggerganov/whisper.cpp/resolve/main/");

QString system(const char* program) { return QDir::fromNativeSeparators(qEnvironmentVariable("SystemRoot", "C:/Windows")) + "/System32/" + program; }

/// Deletes files of ours when the work is over, however it ends.
struct Temporary {
    QStringList paths;
    ~Temporary()
    {
        for (const auto& p : paths) QFile::remove(p);
    }
};

/// Writes the sound of the project as the model wants it, and notes how loud it is, kLevelsPerSecond times a second.
SoundLevels writeSound(const Project& p, TimeUs from, const QString& path, const std::atomic<bool>& cancel, const std::function<void(double)>& progress)
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly)) throw SpeechError{QStringLiteral("The sound could not be written to %1 (%2).").arg(QDir::toNativeSeparators(path), f.errorString())};
    f.write(QByteArray(44, 0));
    SwrContext* raw = nullptr;
    const AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO, mono = AV_CHANNEL_LAYOUT_MONO;
    swr_alloc_set_opts2(&raw, &mono, AV_SAMPLE_FMT_S16, kRate, &stereo, AV_SAMPLE_FMT_FLT, kAudioRate, 0, nullptr);
    const ff::Ptr<SwrContext> swr(raw);
    if (!swr || swr_init(swr.get()) < 0) throw SpeechError{QStringLiteral("The sound could not be converted.")};
    AudioMixer mixer;
    SoundLevels levels;
    constexpr int kBlock = kAudioRate / kLevelsPerSecond;
    std::vector<float> block(kBlock * kAudioChannels);
    std::vector<qint16> out(kBlock);
    qint64 bytes = 0;
    const auto write = [&](const float* in, int frames) {
        const auto* src = reinterpret_cast<const uint8_t*>(in);
        auto* dst = reinterpret_cast<uint8_t*>(out.data());
        const int n = swr_convert(swr.get(), &dst, int(out.size()), in ? &src : nullptr, frames);
        if (n <= 0) return;
        if (f.write(reinterpret_cast<const char*>(out.data()), n * 2) != n * 2) throw SpeechError{QStringLiteral("The sound could not be written (%1). Free some space on the disk.").arg(f.errorString())};
        bytes += n * 2;
    };
    const auto first = timeToSample(from), last = timeToSample(p.duration());
    for (auto s = first; s < last; s += kBlock) {
        if (cancel) throw Cancelled{};
        mixer.mix(p, s, kBlock, block.data());
        float peak = 0;
        for (const float v : block) peak = std::max(peak, std::abs(v));
        levels.push_back(peak);
        write(block.data(), kBlock);
        if (levels.size() % 100 == 0) progress(double(s - first) / double(last - first));
    }
    write(nullptr, 0);
    QByteArray header;
    const auto put = [&](auto v) { header.append(reinterpret_cast<const char*>(&v), sizeof v); };
    header.append("RIFF");
    put(quint32(36 + bytes));
    header.append("WAVEfmt ");
    put(quint32(16)), put(quint16(1)), put(quint16(1)), put(quint32(kRate)), put(quint32(kRate * 2)), put(quint16(2)), put(quint16(16));
    header.append("data");
    put(quint32(bytes));
    f.seek(0);
    f.write(header);
    return levels;
}

} // namespace

const QList<SpeechRecognizer::Model>& SpeechRecognizer::models()
{
    static const QList<Model> list{
        {"base", "Quick", "ggml-base-q5_1.bin", 59'707'625, "422f1ae452ade6f30a004d7e5c6a43195e4433bc370bf23fac9cc591f01a8898"},
        {"small", "Better", "ggml-small-q5_1.bin", 190'085'487, "ae85e4a935d7a567bd102fe55afc16bb595bdb618e11b2fc7591bc08120411bb"},
        {"turbo", "Best", "ggml-large-v3-turbo-q5_0.bin", 574'041'195, "394221709cd5ad1f40c46e6031ca61bce88931e6e088c188294c6d5a55ffa7e2"},
    };
    return list;
}

const QStringList& SpeechRecognizer::languages()
{
    static const QStringList list = QStringLiteral("en zh de es ru ko fr ja pt tr pl ca nl ar sv it id hi fi vi he uk el ms cs ro da hu ta no th ur hr bg lt la mi ml cy sk te fa lv bn sr az sl kn et mk br eu is "
                                                   "hy ne mn bs kk sq sw gl mr pa si km sn yo so af oc ka be tg sd gu am yi lo uz fo ht ps tk nn mt sa lb my bo mg as tt haw ln ha ba su yue").split(' ');
    return list;
}

QString SpeechRecognizer::folder() { return dataDirectory() + QStringLiteral("/speech"); }
QString SpeechRecognizer::programPath() { return folder() + '/' + kVersion + QStringLiteral("/whisper-cli.exe"); }

qint64 SpeechRecognizer::bytesToDownload(const Model& m)
{
    // Files get their names only after they have been checked.
    return (QFileInfo::exists(programPath()) ? 0 : kProgramSize) + (QFileInfo::exists(folder() + '/' + m.file) ? 0 : m.size);
}

SpeechRecognizer::~SpeechRecognizer()
{
    m_cancel = true;
    if (m_thread.joinable()) m_thread.join();
}

void SpeechRecognizer::start(std::shared_ptr<const Project> project, const Model& model, const QString& language)
{
    if (m_running) return;
    if (m_thread.joinable()) m_thread.join();
    m_cancel = false;
    m_running = true;
    m_thread = std::thread([this, project = std::move(project), model, language] {
        SetThreadDescription(GetCurrentThread(), L"fw-speech");
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        QString error;
        QList<CaptionLine> lines;
        bool stopped = false;
        try {
            lines = run(*project, model, language);
        } catch (const SpeechError& e) {
            error = e.message;
        } catch (const Cancelled&) {
            stopped = true;
        }
        m_running = false;
        if (stopped) {
            emit cancelled();
        } else if (!error.isEmpty()) {
            qCWarning(lcMedia) << "Speech recognition failed:" << error;
            emit failed(error);
        } else {
            emit finished(lines);
        }
    });
}

int SpeechRecognizer::execute(const QString& program, const QStringList& arguments, const QString& directory, QByteArray* messages, const std::function<void()>& tick)
{
    QProcess process;
    process.setProgram(program);
    process.setArguments(arguments);
    process.setWorkingDirectory(directory);
    process.setStandardOutputFile(QProcess::nullDevice());
    auto environment = QProcessEnvironment::systemEnvironment(); // the C++ runtime may only be next to this program
    environment.insert("PATH", QDir::toNativeSeparators(QCoreApplication::applicationDirPath()) + ';' + environment.value("PATH"));
    process.setProcessEnvironment(environment);
    process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* a) { a->flags |= CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS; });
    process.start();
    if (!process.waitForStarted()) throw SpeechError{QStringLiteral("%1 could not be started (%2).").arg(QDir::toNativeSeparators(program), process.errorString())};
    while (!process.waitForFinished(100) && process.state() != QProcess::NotRunning) {
        if (messages) messages->append(process.readAllStandardError());
        if (tick) tick();
        if (m_cancel) {
            process.kill();
            process.waitForFinished();
            throw Cancelled{};
        }
    }
    if (messages) messages->append(process.readAllStandardError());
    return process.exitStatus() == QProcess::NormalExit ? process.exitCode() : -1;
}

void SpeechRecognizer::download(const QString& url, const QString& path, qint64 size, const QByteArray& sha256, const QString& step)
{
    if (QFileInfo::exists(path)) return;
    const QString partial = path + QStringLiteral(".part");
    if (const QStorageInfo disk(QFileInfo(path).path()); disk.isValid() && disk.bytesAvailable() < size + (64 << 20))
        throw SpeechError{QStringLiteral("There is not enough space on %1: %2 are needed.").arg(QDir::toNativeSeparators(disk.rootPath()), formatFileSize(size))};
    qCInfo(lcMedia) << "Downloading" << url;
    QByteArray messages;
    const auto report = [&] { emit progress(step, std::clamp(double(QFileInfo(partial).size()) / double(size), 0.0, 1.0)); };
    report();
    if (QFileInfo(partial).size() < size) {
        // Windows brings curl along. It continues where an earlier attempt stopped.
        const int rc = execute(system("curl.exe"), {"-q", "-fL", "--silent", "--show-error", "--proto", "=https", "--proto-redir", "=https", "--retry", "2", "--connect-timeout", "20", "--speed-limit", "100",
                                                    "--speed-time", "60", "-C", "-", "-o", partial, url},
                               {}, &messages, report);
        if (rc) {
            qCWarning(lcMedia) << "curl" << rc << messages;
            throw SpeechError{rc == 23 ? QStringLiteral("The download could not be saved. Check that there is enough space on the disk.")
                                       : QStringLiteral("The download did not work. Check the internet connection and try again; it continues where it stopped.")};
        }
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    QFile f(partial);
    const bool good = f.open(QIODevice::ReadOnly) && hash.addData(&f) && hash.result().toHex() == sha256;
    f.close();
    if (!good) {
        QFile::remove(partial);
        throw SpeechError{QStringLiteral("The downloaded file is damaged or not the expected one, so it was deleted. Try again.")};
    }
    if (!QFile::rename(partial, path)) throw SpeechError{QStringLiteral("%1 could not be saved.").arg(QDir::toNativeSeparators(path))};
}

void SpeechRecognizer::installProgram()
{
    if (QFileInfo::exists(programPath())) return;
    const QString archive = folder() + '/' + kVersion + QStringLiteral(".zip"), unpacked = folder() + '/' + kVersion + QStringLiteral(".part"), target = folder() + '/' + kVersion;
    download(kProgramUrl, archive, kProgramSize, kProgramHash, QStringLiteral("Downloading the speech recognizer"));
    QDir(unpacked).removeRecursively();
    QDir().mkpath(unpacked);
    QByteArray messages;
    // Only what is needed of the many programs in there. Relative names, because tar does not cope with every letter either.
    const int rc = execute(system("tar.exe"), {"-xf", QFileInfo(archive).fileName(), "-C", QFileInfo(unpacked).fileName(), "--strip-components", "1", "Release/whisper-cli.exe", "Release/whisper.dll", "Release/ggml*.dll"}, folder(), &messages);
    QDir(target).removeRecursively();
    if (rc || !QDir().rename(unpacked, target)) {
        qCWarning(lcMedia) << "tar" << rc << messages;
        throw SpeechError{QStringLiteral("The speech recognizer could not be unpacked in %1.").arg(QDir::toNativeSeparators(folder()))};
    }
    QFile::remove(archive);
}

QList<CaptionLine> SpeechRecognizer::run(const Project& p, const Model& model, const QString& language)
{
    TimeUs from = p.duration();
    for (const auto& t : p.tracks)
        for (const auto& c : t.clips)
            if (clipHasAudio(p, c) && !t.muted && !c.muted) from = std::min(from, c.start);
    if (from >= p.duration()) throw SpeechError{QStringLiteral("There is no sound to listen to.")};
    if (!QDir().mkpath(folder())) throw SpeechError{QStringLiteral("The folder %1 could not be made.").arg(QDir::toNativeSeparators(folder()))};
    installProgram();
    download(kModelUrl + model.file, folder() + '/' + model.file, model.size, model.sha256, QStringLiteral("Downloading the languages"));

    // Plain names, relative to the folder: the program does not cope with every letter that a user name can have.
    const QString job = QStringLiteral("job-%1").arg(QCoreApplication::applicationPid());
    const Temporary files{{folder() + '/' + job + ".wav", folder() + '/' + job + ".json"}};
    const auto levels = writeSound(p, from, files.paths[0], m_cancel, [this](double done) { emit progress(QStringLiteral("Preparing the sound"), done); });

    const QString step = QStringLiteral("Listening");
    emit progress(step, 0);
    QByteArray messages;
    const int threads = std::clamp(int(std::thread::hardware_concurrency()) / 2, 2, 8);
    const int rc = execute(programPath(),
                           {"-m", model.file, "-f", job + ".wav", "-of", job, "-oj", "-l", language.isEmpty() ? QStringLiteral("auto") : language, "-ml", "1", "-sow", "-sns", "-np", "-pp", "-t", QString::number(threads)},
                           folder(), &messages, [&] {
                               static const QRegularExpression percent(QStringLiteral("progress\\s*=\\s*(\\d+)%"));
                               const QString text = QString::fromLatin1(messages);
                               if (const auto at = text.lastIndexOf(percent); at >= 0) emit progress(step, percent.match(text, at).captured(1).toInt() / 100.0);
                           });
    QFile result(files.paths[1]);
    if (rc || !result.open(QIODevice::ReadOnly)) {
        qCWarning(lcMedia) << "whisper" << rc << messages.right(2000);
        throw SpeechError{QStringLiteral("The speech recognizer stopped with an error (%1). A smaller model needs less memory. Details are in the log (Help menu).").arg(rc)};
    }
    auto lines = captionsFromWords(readWords(result.readAll()), levels, kLevelsPerSecond, suggestedPauseLevel(levels));
    for (auto& l : lines) l.start += from;
    qCInfo(lcMedia) << "Speech recognized:" << lines.size() << "captions";
    return lines;
}

QList<CaptionLine> SpeechRecognizer::readWords(const QByteArray& json)
{
    QList<CaptionLine> out;
    const auto root = QJsonDocument::fromJson(QString::fromUtf8(json).toUtf8()).object(); // a letter can be broken, which JSON does not allow
    for (const auto v : root["transcription"].toArray()) {
        const auto word = v.toObject(), times = word["offsets"].toObject();
        const TimeUs start = times["from"].toInteger() * 1000, end = times["to"].toInteger() * 1000;
        out.append({start, std::max<TimeUs>(0, end - start), word["text"].toString()});
    }
    return out;
}

} // namespace fw
