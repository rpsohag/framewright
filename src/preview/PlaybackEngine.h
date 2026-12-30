#pragma once

#include "core/Model.h"

#include <QColor>
#include <QImage>
#include <QObject>
#include <QPointF>
#include <QSize>
#include <QTimer>
#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>

struct HWND__;

namespace fw {

/// Plays a project into a native window. One thread composites and presents, one feeds the audio device; the audio
/// device's clock is the master and video follows it, dropping frames when it cannot keep up.
class PlaybackEngine : public QObject {
    Q_OBJECT
public:
    explicit PlaybackEngine(QObject* parent = nullptr);
    ~PlaybackEngine() override;

    /// Starts rendering into `window` (size in physical pixels). The window must outlive the engine or shutdown().
    void attach(HWND__* window, QSize size);
    void resize(QSize size);
    void shutdown();

    /// A second window that shows the same picture, without margin or outlines. detachSecond() returns once nothing draws
    /// into it any more, so that it can be destroyed.
    void attachSecond(HWND__* window, QSize size);
    void resizeSecond(QSize size);
    void detachSecond();

    void setProject(std::shared_ptr<const Project> project);
    /// Clip to outline on the canvas; empty for none.
    void setHighlight(const QString& clipId);

    /// Finds a colour in the clip's own picture at the playhead, before any change to its colours: at a place on the canvas
    /// (0..1 each way), or the colour of the screen behind the subject if none is given. Answers with colorSampled().
    void sampleColor(const QString& clipId, std::optional<QPointF> at);
    /// The strong colour that most of the edge of a picture has; invalid if there is none.
    [[nodiscard]] static QColor screenColor(const QImage& picture);

    void play();
    void pause();
    void togglePlay() { m_playing ? pause() : play(); }
    void seek(TimeUs t);
    [[nodiscard]] bool isPlaying() const { return m_playing; }
    [[nodiscard]] TimeUs position() const;

    void setVolume(double volume) { m_volume = float(volume); }
    void setMuted(bool muted) { m_muted = muted; }
    [[nodiscard]] bool isMuted() const { return m_muted; }
    [[nodiscard]] float outputGain() const { return m_muted ? 0.0f : m_volume.load(); } ///< 0 while muted

    /// Where the picture sits inside a view of the given size: with a margin around it, or as large as fits.
    [[nodiscard]] static QRectF pictureRect(QSizeF view, const Project& p, bool margin = true);

signals:
    void positionChanged(fw::TimeUs t);
    void colorSampled(const QString& clipId, const QColor& color, bool picked); ///< invalid if none was found
    void playingChanged(bool playing);
    void warning(const QString& message);
    void fatalError(const QString& message);

private:
    void renderThread();
    /// Returns true to rebuild after a lost device, false to end.
    bool renderSession();
    void audioThread();
    void poll();
    [[nodiscard]] TimeUs clockNow() const; ///< with m_mutex held

    mutable std::mutex m_mutex;
    std::condition_variable m_wake;
    // Guarded by m_mutex
    HWND__* m_window = nullptr;
    QSize m_size;
    HWND__* m_second = nullptr;
    QSize m_secondSize;
    HWND__* m_secondInUse = nullptr; ///< the render thread may still touch it
    std::shared_ptr<const Project> m_project;
    QString m_highlight;
    struct Sample {
        QString clipId;
        std::optional<QPointF> at;
    };
    std::optional<Sample> m_sample;
    TimeUs m_seekPos = 0;
    TimeUs m_clockBase = 0;
    std::int64_t m_clockTicks = 0;
    quint64 m_playGeneration = 0;
    bool m_contentDirty = true;
    bool m_presentDirty = true;
    bool m_quit = false;

    std::atomic<bool> m_playing = false;
    std::atomic<float> m_volume = 1.0f;
    std::atomic<bool> m_muted = false;
    std::thread m_render;
    std::thread m_audio;
    QTimer m_timer;
    TimeUs m_lastEmitted = -1;
};

} // namespace fw
