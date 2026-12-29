#include "core/Autosave.h"

#include "core/EditorSession.h"
#include "core/Log.h"
#include "core/ProjectFile.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace fw {
namespace {

QString directory()
{
    const QString d = dataDirectory() + QStringLiteral("/autosave");
    QDir().mkpath(d);
    return d;
}

} // namespace

Autosave::Autosave(EditorSession* session, QObject* parent) : QObject(parent), m_session(session)
{
    m_timer.setInterval(10'000);
    connect(&m_timer, &QTimer::timeout, this, &Autosave::saveNow);
    connect(session, &EditorSession::documentStateChanged, this, &Autosave::onDocumentState);
    m_timer.start();
}

Autosave::~Autosave() = default;

void Autosave::onDocumentState()
{
    if (!m_session->isDirty()) clear();
}

void Autosave::saveNow()
{
    if (!m_session->isDirty() || m_session->isPreviewing() || m_session->revision() == m_savedRevision) return;
    const QString file = directory() + QLatin1Char('/') + m_session->project().id + QStringLiteral(".autosave");
    if (file != m_file) {
        clear();
        m_file = file;
        m_lock = std::make_unique<QLockFile>(file + QStringLiteral(".lock"));
        m_lock->setStaleLockTime(0); // stale only once the owning process is gone
        m_lock->tryLock(100);
    }
    const QJsonObject wrapper{{"originalPath", m_session->path()},
                              {"saved", QDateTime::currentDateTimeUtc().toString(Qt::ISODate)},
                              {"project", QJsonDocument::fromJson(ProjectFile::toJson(m_session->project())).object()}};
    QSaveFile f(file);
    if (!f.open(QIODevice::WriteOnly) || f.write(QJsonDocument(wrapper).toJson(QJsonDocument::Compact)) < 0 || !f.commit()) {
        qCWarning(lcProject) << "Autosave failed:" << file << f.errorString();
        if (!std::exchange(m_failed, true)) emit autosaveFailed(f.errorString());
        return;
    }
    m_failed = false;
    m_savedRevision = m_session->revision();
    emit autosaved();
}

void Autosave::clear()
{
    if (m_file.isEmpty()) return;
    QFile::remove(m_file);
    m_lock.reset();
    m_file.clear();
}

QList<Autosave::Recovery> Autosave::findRecoveries()
{
    QList<Recovery> out;
    for (const auto& info : QDir(directory()).entryInfoList({QStringLiteral("*.autosave")}, QDir::Files, QDir::Time)) {
        QLockFile lock(info.filePath() + QStringLiteral(".lock"));
        lock.setStaleLockTime(0);
        if (!lock.tryLock(0)) continue;
        QFile f(info.filePath());
        if (!f.open(QIODevice::ReadOnly)) continue;
        const auto o = QJsonDocument::fromJson(f.readAll()).object();
        QString error;
        auto p = ProjectFile::fromJson(QJsonDocument(o["project"].toObject()).toJson(), {}, &error);
        if (!p) {
            qCWarning(lcProject) << "Unreadable autosave" << info.filePath() << error;
            continue;
        }
        out.append({info.filePath(), o["originalPath"].toString(), info.lastModified(), std::move(*p)});
    }
    return out;
}

void Autosave::discard(const Recovery& r) { QFile::remove(r.file); }

} // namespace fw
