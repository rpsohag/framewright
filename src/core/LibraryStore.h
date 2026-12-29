#pragma once

#include "core/Model.h"

#include <QByteArray>
#include <QDateTime>
#include <QImage>
#include <optional>

namespace fw {

/// Local SQLite database: recently opened projects and a cache of probe results, thumbnails and waveforms.
/// It is only a cache: deleting it loses nothing but the recent list. Safe to call from any thread.
class LibraryStore {
public:
    struct RecentProject {
        QString path;
        QString name;
        QDateTime opened;
    };
    struct CachedAsset {
        MediaAsset asset; ///< id is empty; the caller assigns one per project
        QImage thumbnail;
    };

    explicit LibraryStore(QString databasePath = {});

    void addRecent(const QString& path, const QString& name) const;
    void removeRecent(const QString& path) const;
    [[nodiscard]] QList<RecentProject> recents(int limit = 10) const;

    /// Cache hits require the same path, size and modification time.
    [[nodiscard]] std::optional<CachedAsset> findAsset(const QString& path, std::int64_t size, std::int64_t modified) const;
    void storeAsset(const MediaAsset& asset, const QImage& thumbnail) const;
    [[nodiscard]] QByteArray findPeaks(const QString& path, std::int64_t size, std::int64_t modified) const;
    void storePeaks(const QString& path, std::int64_t size, std::int64_t modified, const QByteArray& peaks) const;

private:
    QString m_path;
    bool m_ok = false;
};

} // namespace fw
