#pragma once

#include "core/Model.h"

#include <QDateTime>
#include <QLockFile>
#include <QObject>
#include <QTimer>
#include <memory>
#include <optional>

namespace fw {

class EditorSession;

/// Writes a recovery copy of unsaved work every few seconds. The user's own project file is never touched by autosave;
/// recovery copies live in %LOCALAPPDATA%\Framewright\autosave and are removed once the work is saved or discarded.
class Autosave : public QObject {
    Q_OBJECT
public:
    struct Recovery {
        QString file;
        QString originalPath;
        QDateTime saved;
        Project project;
    };

    explicit Autosave(EditorSession* session, QObject* parent = nullptr);
    ~Autosave() override;

    /// Recovery copies left behind by a crash; ones in use by another running instance are skipped.
    [[nodiscard]] static QList<Recovery> findRecoveries();
    static void discard(const Recovery& r);

    void saveNow();
    /// Drops the current recovery copy: the work was saved, or the user chose to discard it.
    void clear();

signals:
    void autosaved();
    void autosaveFailed(const QString& message);

private:
    void onDocumentState();

    EditorSession* m_session;
    QTimer m_timer;
    quint64 m_savedRevision = 0;
    QString m_file;
    std::unique_ptr<QLockFile> m_lock;
    bool m_failed = false;
};

} // namespace fw
