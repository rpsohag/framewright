#include "core/LibraryStore.h"

#include "core/Log.h"

#include <QBuffer>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <atomic>

namespace fw {
namespace {

constexpr int kSchemaVersion = 1;

/// QSqlDatabase connections belong to one thread, so each operation opens its own and closes it on scope exit.
class Connection {
public:
    explicit Connection(const QString& path)
    {
        static std::atomic<quint64> counter{0};
        m_name = QStringLiteral("fw-library-%1").arg(counter++);
        m_db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_name);
        m_db.setDatabaseName(path);
        m_db.setConnectOptions(QStringLiteral("QSQLITE_BUSY_TIMEOUT=3000"));
        if (!m_db.open()) qCWarning(lcProject) << "Library database:" << m_db.lastError().text();
    }
    ~Connection()
    {
        m_db.close();
        m_db = {};
        QSqlDatabase::removeDatabase(m_name);
    }
    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;

    [[nodiscard]] bool isOpen() const { return m_db.isOpen(); }
    [[nodiscard]] QSqlQuery run(const QString& sql, const QVariantList& args = {}) const
    {
        QSqlQuery q(m_db);
        bool ok = q.prepare(sql);
        for (const auto& a : args) q.addBindValue(a);
        ok = ok && q.exec();
        if (!ok) qCWarning(lcProject) << "Library query failed:" << q.lastError().text() << sql.left(60);
        return q;
    }

private:
    QString m_name;
    QSqlDatabase m_db;
};

} // namespace

LibraryStore::LibraryStore(QString databasePath) : m_path(std::move(databasePath))
{
    if (m_path.isEmpty()) m_path = dataDirectory() + QStringLiteral("/library.db");
    const Connection c(m_path);
    if (!c.isOpen()) return;
    int version = 0;
    if (auto q = c.run(QStringLiteral("PRAGMA user_version")); q.next()) version = q.value(0).toInt();
    if (version != kSchemaVersion) {
        for (const char* sql : {"DROP TABLE IF EXISTS asset_cache", "DROP TABLE IF EXISTS peak_cache"}) (void)c.run(QLatin1String(sql));
        (void)c.run(QStringLiteral("PRAGMA user_version = %1").arg(kSchemaVersion));
    }
    (void)c.run(QStringLiteral("PRAGMA journal_mode = WAL"));
    (void)c.run(QStringLiteral("CREATE TABLE IF NOT EXISTS recent_projects("
                               "path TEXT PRIMARY KEY COLLATE NOCASE, name TEXT NOT NULL, opened INTEGER NOT NULL)"));
    (void)c.run(QStringLiteral(
        "CREATE TABLE IF NOT EXISTS asset_cache(path TEXT PRIMARY KEY COLLATE NOCASE, size INTEGER, modified INTEGER, name TEXT, kind INTEGER,"
        "duration INTEGER, width INTEGER, height INTEGER, fps REAL, has_audio INTEGER, video_codec TEXT, audio_codec TEXT,"
        "sample_rate INTEGER, channels INTEGER, thumbnail BLOB)"));
    (void)c.run(QStringLiteral("CREATE TABLE IF NOT EXISTS peak_cache("
                               "path TEXT PRIMARY KEY COLLATE NOCASE, size INTEGER, modified INTEGER, peaks BLOB)"));
    m_ok = true;
}

void LibraryStore::addRecent(const QString& path, const QString& name) const
{
    if (!m_ok) return;
    (void)Connection(m_path).run(QStringLiteral("INSERT OR REPLACE INTO recent_projects VALUES(?,?,?)"),
                                 {path, name, QDateTime::currentMSecsSinceEpoch()});
}

void LibraryStore::removeRecent(const QString& path) const
{
    if (m_ok) (void)Connection(m_path).run(QStringLiteral("DELETE FROM recent_projects WHERE path=?"), {path});
}

QList<LibraryStore::RecentProject> LibraryStore::recents(int limit) const
{
    QList<RecentProject> out;
    if (!m_ok) return out;
    const Connection c(m_path);
    auto q = c.run(QStringLiteral("SELECT path,name,opened FROM recent_projects ORDER BY opened DESC LIMIT ?"), {limit});
    while (q.next()) out.append({q.value(0).toString(), q.value(1).toString(), QDateTime::fromMSecsSinceEpoch(q.value(2).toLongLong())});
    return out;
}

std::optional<LibraryStore::CachedAsset> LibraryStore::findAsset(const QString& path, std::int64_t size, std::int64_t modified) const
{
    if (!m_ok) return std::nullopt;
    const Connection c(m_path);
    auto q = c.run(QStringLiteral("SELECT name,kind,duration,width,height,fps,has_audio,video_codec,audio_codec,sample_rate,channels,thumbnail "
                                  "FROM asset_cache WHERE path=? AND size=? AND modified=?"),
                   {path, qint64(size), qint64(modified)});
    if (!q.next()) return std::nullopt;
    CachedAsset r;
    auto& a = r.asset;
    a.path = path;
    a.fileSize = size;
    a.modified = modified;
    a.name = q.value(0).toString();
    a.kind = MediaKind(q.value(1).toInt());
    a.duration = q.value(2).toLongLong();
    a.width = q.value(3).toInt();
    a.height = q.value(4).toInt();
    a.fps = q.value(5).toDouble();
    a.hasAudio = q.value(6).toBool();
    a.videoCodec = q.value(7).toString();
    a.audioCodec = q.value(8).toString();
    a.sampleRate = q.value(9).toInt();
    a.channels = q.value(10).toInt();
    r.thumbnail.loadFromData(q.value(11).toByteArray());
    return r;
}

static bool isTransparent(const QImage& img)
{
    if (!img.hasAlphaChannel()) return false;
    for (int y = 0; y < img.height(); ++y)
        for (int x = 0; x < img.width(); ++x)
            if (qAlpha(img.pixel(x, y)) < 255) return true;
    return false;
}

void LibraryStore::storeAsset(const MediaAsset& a, const QImage& thumbnail) const
{
    if (!m_ok) return;
    QByteArray picture;
    if (!thumbnail.isNull()) {
        QBuffer buf(&picture);
        thumbnail.save(&buf, isTransparent(thumbnail) ? "PNG" : "JPG", isTransparent(thumbnail) ? -1 : 85); // JPEG would turn transparent parts black
    }
    (void)Connection(m_path).run(QStringLiteral("INSERT OR REPLACE INTO asset_cache VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)"),
                                 {a.path, qint64(a.fileSize), qint64(a.modified), a.name, int(a.kind), qint64(a.duration), a.width, a.height,
                                  a.fps, a.hasAudio, a.videoCodec, a.audioCodec, a.sampleRate, a.channels, picture});
}

QByteArray LibraryStore::findPeaks(const QString& path, std::int64_t size, std::int64_t modified) const
{
    if (!m_ok) return {};
    const Connection c(m_path);
    auto q = c.run(QStringLiteral("SELECT peaks FROM peak_cache WHERE path=? AND size=? AND modified=?"), {path, qint64(size), qint64(modified)});
    return q.next() ? q.value(0).toByteArray() : QByteArray();
}

void LibraryStore::storePeaks(const QString& path, std::int64_t size, std::int64_t modified, const QByteArray& peaks) const
{
    if (m_ok) (void)Connection(m_path).run(QStringLiteral("INSERT OR REPLACE INTO peak_cache VALUES(?,?,?,?)"), {path, qint64(size), qint64(modified), peaks});
}

} // namespace fw
