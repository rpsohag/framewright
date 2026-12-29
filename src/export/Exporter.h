#pragma once

#include "core/Model.h"

#include <QObject>
#include <atomic>
#include <memory>
#include <thread>

namespace fw {

struct ExportSettings {
    enum class Quality { Small, Balanced, High };
    enum class Encoder { Automatic, Software };
    QString path;
    int width = 1920;
    int height = 1080;
    Rational fps{30, 1};
    Quality quality = Quality::Balanced;
    Encoder encoder = Encoder::Automatic;

    [[nodiscard]] std::int64_t videoBitrate() const;
    static constexpr std::int64_t kAudioBitrate = 192'000;
    [[nodiscard]] std::int64_t estimatedBytes(TimeUs duration) const { return std::int64_t(double(videoBitrate() + kAudioBitrate) * double(duration) / 8e6); }
};

/// Renders a project snapshot to an MP4 (H.264 + AAC) on a background thread. The output appears under its final name
/// only once it is complete; cancelled or failed exports leave nothing behind.
class Exporter : public QObject {
    Q_OBJECT
public:
    explicit Exporter(QObject* parent = nullptr) : QObject(parent) {}
    ~Exporter() override;

    void start(std::shared_ptr<const Project> project, const ExportSettings& settings);
    void cancel() { m_cancel = true; }
    [[nodiscard]] bool isRunning() const { return m_running; }

signals:
    void encoderChosen(const QString& description);
    void progress(double fraction, double framesPerSecond);
    void finished(const QString& path, const QStringList& warnings);
    void failed(const QString& message);
    void cancelled();

private:
    void run(const Project& project, const ExportSettings& settings);

    std::thread m_thread;
    std::atomic<bool> m_cancel = false;
    std::atomic<bool> m_running = false;
};

} // namespace fw
