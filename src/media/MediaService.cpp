#include "media/MediaService.h"

#include "core/Log.h"
#include "media/MediaProbe.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <algorithm>

namespace fw {

MediaService::MediaService(std::shared_ptr<LibraryStore> library, QObject* parent) : QObject(parent), m_library(std::move(library))
{
    m_importPool.setMaxThreadCount(3);
    m_visualPool.setMaxThreadCount(2);
    m_visualPool.setThreadPriority(QThread::LowPriority);
}

MediaService::~MediaService()
{
    *m_cancel = true;
    m_importPool.clear();
    m_visualPool.clear();
    m_importPool.waitForDone();
    m_visualPool.waitForDone();
}

void MediaService::import(const QStringList& paths)
{
    for (const auto& path : paths) {
        auto pending = std::make_shared<Pending>(Pending{path, std::nullopt});
        m_imports.push_back(pending);
        m_importPool.start([this, path, pending, library = m_library, cancel = m_cancel] {
            if (*cancel) return;
            const QFileInfo info(path);
            const QString clean = QDir::cleanPath(info.absoluteFilePath());
            const auto modified = info.lastModified().toMSecsSinceEpoch();
            MediaProbe::Result r;
            if (auto hit = info.isFile() ? library->findAsset(clean, info.size(), modified) : std::nullopt) {
                r.ok = true;
                r.asset = hit->asset;
                r.thumbnail = hit->thumbnail;
            } else {
                r = MediaProbe::probe(path);
                if (r.ok) library->storeAsset(r.asset, r.thumbnail);
            }
            // `this` outlives the pool: the destructor waits for it, and queued calls to a dead object are dropped.
            QMetaObject::invokeMethod(this, [this, r, pending] {
                pending->result = r;
                deliver();
            }, Qt::QueuedConnection);
        });
    }
}

void MediaService::deliver()
{
    while (!m_imports.empty() && m_imports.front()->result) {
        const auto done = m_imports.front();
        m_imports.pop_front(); // first, because receivers may start more imports
        const auto& r = *done->result;
        if (r.ok) {
            m_thumbs[r.asset.path] = r.thumbnail;
            emit imported(r.asset);
        } else {
            qCWarning(lcMedia) << "Import failed:" << done->path << r.error;
            emit importFailed(done->path, r.error);
        }
        if (m_imports.empty()) emit importsFinished();
    }
}

QImage MediaService::thumbnail(const MediaAsset& a)
{
    if (const auto it = m_thumbs.constFind(a.path); it != m_thumbs.cend()) return *it;
    if (a.missing || a.kind == MediaKind::Audio || m_requestedThumbs.contains(a.path)) return {};
    m_requestedThumbs.insert(a.path);
    m_visualPool.start([this, a, library = m_library, cancel = m_cancel] {
        if (*cancel) return;
        QImage img;
        if (const auto hit = library->findAsset(a.path, a.fileSize, a.modified)) {
            img = hit->thumbnail;
        } else if (const auto r = MediaProbe::probe(a.path); r.ok) {
            img = r.thumbnail;
            library->storeAsset(r.asset, r.thumbnail);
        }
        QMetaObject::invokeMethod(this, [this, img, path = a.path] {
            m_thumbs[path] = img;
            emit visualsChanged();
        }, Qt::QueuedConnection);
    }, 1);
    return {};
}

const MediaService::Filmstrip* MediaService::filmstrip(const MediaAsset& a)
{
    if (const auto it = m_strips.constFind(a.path); it != m_strips.cend()) return &*it;
    if (a.missing || a.kind != MediaKind::Video || a.duration <= 0) return nullptr;
    const int count = int(std::clamp<TimeUs>(a.duration / kSecond, 8, 80));
    m_strips[a.path].frames.resize(count);
    m_visualPool.start([this, a, count, cancel = m_cancel] {
        MediaProbe::filmstrip(a.path, a.duration, count, 72, *cancel, [&](int i, const QImage& img) {
            QMetaObject::invokeMethod(this, [this, i, img, path = a.path] {
                const auto it = m_strips.find(path);
                if (it == m_strips.end() || i >= it->frames.size()) return;
                it->frames[i] = img;
                emit visualsChanged();
            }, Qt::QueuedConnection);
        });
    });
    return &m_strips[a.path];
}

QByteArray MediaService::peaks(const MediaAsset& a)
{
    if (const auto it = m_peaks.constFind(a.path); it != m_peaks.cend()) return *it;
    if (a.missing || !a.hasAudio) return {};
    m_peaks[a.path] = {};
    m_visualPool.start([this, a, library = m_library, cancel = m_cancel] {
        QByteArray peaks = library->findPeaks(a.path, a.fileSize, a.modified);
        if (peaks.isEmpty()) {
            peaks = MediaProbe::audioPeaks(a.path, *cancel);
            if (!peaks.isEmpty()) library->storePeaks(a.path, a.fileSize, a.modified, peaks);
        }
        if (*cancel) return;
        QMetaObject::invokeMethod(this, [this, peaks, path = a.path] {
            m_peaks[path] = peaks;
            emit visualsChanged();
        }, Qt::QueuedConnection);
    });
    return {};
}

void MediaService::invalidate(const QString& path)
{
    m_thumbs.remove(path);
    m_strips.remove(path);
    m_peaks.remove(path);
    m_requestedThumbs.remove(path);
}

} // namespace fw
