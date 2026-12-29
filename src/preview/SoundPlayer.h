#pragma once

#include <QObject>
#include <QString>
#include <atomic>
#include <thread>

namespace fw {

/// Plays one audio file from start to end, apart from the timeline: for listening to a sound before using it.
class SoundPlayer : public QObject {
    Q_OBJECT
public:
    explicit SoundPlayer(QObject* parent = nullptr) : QObject(parent) {}
    ~SoundPlayer() override { stop(); }

    void play(const QString& path); ///< replaces what is playing
    void stop();
    void setVolume(float volume) { m_volume = volume; }
    [[nodiscard]] double position() const { return m_position; } ///< seconds

signals:
    void finished(); ///< played to the end; not sent by stop()
    void failed(const QString& message);

private:
    void run(const QString& path, quint64 turn);

    std::thread m_thread;
    std::atomic<bool> m_stop = false;
    std::atomic<float> m_volume = 1.0f;
    std::atomic<double> m_position = 0;
    quint64 m_turn = 0; ///< UI thread only; tells late messages of an earlier file apart
};

} // namespace fw
