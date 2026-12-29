#pragma once

#include "core/LibraryStore.h"
#include "core/Model.h"
#include "media/MediaProbe.h"

#include <QHash>
#include <QImage>
#include <QObject>
#include <QSet>
#include <QThreadPool>
#include <atomic>
#include <deque>
#include <memory>
#include <optional>

namespace fw {

/// Runs probing, thumbnailing and waveform analysis on background threads and hands results back on the UI thread.
class MediaService : public QObject {
    Q_OBJECT
public:
    struct Filmstrip {
        QList<QImage> frames; ///< null until decoded
    };

    explicit MediaService(std::shared_ptr<LibraryStore> library, QObject* parent = nullptr);
    ~MediaService() override;

    void import(const QStringList& paths);
    [[nodiscard]] int pendingImports() const { return int(m_imports.size()); }

    /// Visuals for one asset. The first call starts the work; `visualsChanged` fires as results arrive.
    [[nodiscard]] QImage thumbnail(const MediaAsset& a);
    [[nodiscard]] const Filmstrip* filmstrip(const MediaAsset& a);
    [[nodiscard]] QByteArray peaks(const MediaAsset& a);

    /// Forget everything derived from a path, e.g. after relinking.
    void invalidate(const QString& path);

signals:
    /// The asset has no id yet; the receiver assigns one when adding it to a project.
    void imported(const fw::MediaAsset& asset);
    void importFailed(const QString& path, const QString& message);
    void importsFinished();
    void visualsChanged();

private:
    struct Pending {
        QString path;
        std::optional<MediaProbe::Result> result;
    };
    /// Reports finished imports in the order they were requested, whatever order probing finished in.
    void deliver();

    std::shared_ptr<LibraryStore> m_library;
    QThreadPool m_importPool;
    QThreadPool m_visualPool;
    std::shared_ptr<std::atomic<bool>> m_cancel = std::make_shared<std::atomic<bool>>(false);
    std::deque<std::shared_ptr<Pending>> m_imports;
    QHash<QString, QImage> m_thumbs; // all keyed by path
    QHash<QString, Filmstrip> m_strips;
    QHash<QString, QByteArray> m_peaks;
    QSet<QString> m_requestedThumbs;
};

} // namespace fw
