#pragma once

#include "core/Captions.h"
#include "core/Model.h"

#include <QObject>
#include <atomic>
#include <memory>
#include <thread>

namespace fw {

/// Turns speech into captions on this computer, with whisper.cpp run as a program of its own. That program and the model that
/// knows the languages are downloaded the first time, checked, and kept in the data folder. No sound leaves the computer.
class SpeechRecognizer : public QObject {
    Q_OBJECT
public:
    struct Model {
        QString id;
        QString name;
        QString file;
        qint64 size = 0;
        QByteArray sha256;
    };
    /// From quick to accurate.
    [[nodiscard]] static const QList<Model>& models();
    /// Codes such as "en", for `start()`.
    [[nodiscard]] static const QStringList& languages();
    [[nodiscard]] static QString folder();
    [[nodiscard]] static QString programPath();
    [[nodiscard]] static bool isReady(const Model& m) { return bytesToDownload(m) == 0; }
    [[nodiscard]] static qint64 bytesToDownload(const Model& m);

    explicit SpeechRecognizer(QObject* parent = nullptr) : QObject(parent) {}
    ~SpeechRecognizer() override;

    /// Listens to everything that can be heard in the project. An empty language is recognized too.
    void start(std::shared_ptr<const Project> project, const Model& model, const QString& language);
    void cancel() { m_cancel = true; } ///< cancelled() follows
    [[nodiscard]] bool isRunning() const { return m_running; }

    /// Reads what the program writes: the words with their times.
    [[nodiscard]] static QList<CaptionLine> readWords(const QByteArray& json);

signals:
    void progress(const QString& step, double fraction);
    void finished(const QList<fw::CaptionLine>& lines); ///< in the order they are said; empty if nothing was understood
    void failed(const QString& message);
    void cancelled();

private:
    QList<CaptionLine> run(const Project& project, const Model& model, const QString& language);
    void download(const QString& url, const QString& path, qint64 size, const QByteArray& sha256, const QString& step);
    void installProgram();
    /// Runs a program until it ends or the user cancels, and returns its exit code. `tick` is given what it reports meanwhile.
    int execute(const QString& program, const QStringList& arguments, const QString& directory, QByteArray* messages, const std::function<void()>& tick = {});

    std::thread m_thread;
    std::atomic<bool> m_cancel = false;
    std::atomic<bool> m_running = false;
};

} // namespace fw
