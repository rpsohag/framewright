#pragma once

#include "core/Model.h"

#include <QImage>
#include <atomic>
#include <functional>
#include <vector>

namespace fw {

/// Blocking media inspection; call from worker threads.
class MediaProbe {
public:
    struct Result {
        bool ok = false;
        MediaAsset asset; ///< id left empty
        QImage thumbnail;
        QString error; ///< user-facing
    };
    [[nodiscard]] static Result probe(const QString& path);

    /// Evenly spaced small frames for the timeline; frame i is at (i + 0.5) * duration / count.
    static void filmstrip(const QString& path, TimeUs duration, int count, int height, const std::atomic<bool>& cancel,
                          const std::function<void(int index, const QImage&)>& onFrame);

    static constexpr int kPeaksPerSecond = 50;
    /// Peak level (0..255) for each 1/kPeaksPerSecond s of audio.
    [[nodiscard]] static QByteArray audioPeaks(const QString& path, const std::atomic<bool>& cancel);

    /// Loads a still image with EXIF orientation applied, limited to 4096 px on the long side.
    [[nodiscard]] static QImage loadImage(const QString& path, QString* error = nullptr);

    [[nodiscard]] static bool isImageFile(const QString& path);
    /// File dialog filter and drag-and-drop acceptance.
    [[nodiscard]] static QStringList videoExtensions();
    [[nodiscard]] static QStringList audioExtensions();
    [[nodiscard]] static QStringList imageExtensions();
};

} // namespace fw
