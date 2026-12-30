#pragma once

#include "core/Model.h"

#include <QObject>
#include <QSet>
#include <QThreadPool>
#include <atomic>
#include <functional>
#include <memory>

namespace fw {

/// Makes small copies of large videos, which play smoothly in the preview. They are kept in the data folder and can always be
/// made again; exports never use them.
class ProxyService : public QObject {
    Q_OBJECT
public:
    explicit ProxyService(QObject* parent = nullptr);
    ~ProxyService() override;

    /// Larger than full HD.
    [[nodiscard]] static bool isLarge(const MediaAsset& a);
    [[nodiscard]] static QString filePath(const MediaAsset& a);

    /// Answers later with ready(), also if the copy exists already, unless it cannot be made.
    void request(const MediaAsset& a);
    void cancelAll();

    /// Makes one right here: no larger than 1280 x 1280, with the same pictures at the same times. Returns what went wrong.
    [[nodiscard]] static QString create(const MediaAsset& a, const QString& path, const std::atomic<bool>& cancel, const std::function<void(double)>& progress = {});

signals:
    void ready(const QString& mediaPath, const QString& proxyPath);
    void progressChanged(int waiting, double current); ///< how many are left, and how far the current one is; 0 when all are done

private:
    QThreadPool m_pool; ///< one at a time, so that the program stays quick meanwhile
    std::shared_ptr<std::atomic<bool>> m_cancel = std::make_shared<std::atomic<bool>>(false);
    QSet<QString> m_waiting; ///< by path of the video
    QSet<QString> m_failed;
};

} // namespace fw
