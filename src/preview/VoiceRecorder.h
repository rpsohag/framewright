#pragma once

#include "core/Types.h"

#include <QFile>
#include <QObject>
#include <atomic>
#include <mutex>
#include <thread>
#include <vector>

namespace fw {

/// Listens to a microphone, and writes what it hears to a WAV file when asked to.
class VoiceRecorder : public QObject {
    Q_OBJECT
public:
    struct Take {
        QString path;       ///< empty if nothing was recorded
        TimeUs heard = 0;   ///< when its first sample was heard, on AudioInput::clock()
        TimeUs duration = 0;
    };

    explicit VoiceRecorder(QObject* parent = nullptr) : QObject(parent) {}
    ~VoiceRecorder() override;

    void listen(const QString& device);
    void stop();
    /// Starts a file with the next sound that comes in. Returns what went wrong, if anything.
    [[nodiscard]] QString record(const QString& path);
    Take finish();
    void discard(); ///< and deletes the file

    /// The loudest moment since this was last asked, 0..1.
    [[nodiscard]] float takeLevel() { return m_level.exchange(0); }

signals:
    void failed(const QString& message); ///< what has been recorded so far can still be finished

private:
    void run(const QString& device, quint64 turn);
    void write(const std::vector<float>& samples, TimeUs time);
    void writeHeader();

    std::thread m_thread;
    std::atomic<bool> m_stop = false;
    std::atomic<float> m_level = 0;
    quint64 m_turn = 0; ///< UI thread only; tells late messages of an earlier device apart
    // Guarded by m_mutex
    std::mutex m_mutex;
    QFile m_file;
    TimeUs m_first = 0;
    TimeUs m_next = 0; ///< when the next sample should have been heard
    std::int64_t m_samples = 0;
    std::int64_t m_headerAt = 0;
    bool m_broken = false; ///< could not be written, e.g. because the disk is full
};

} // namespace fw
