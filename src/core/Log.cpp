#include "core/Log.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QMutex>
#include <QStandardPaths>
#include <QThread>

#include <windows.h>

namespace fw {

Q_LOGGING_CATEGORY(lcApp, "fw.app")
Q_LOGGING_CATEGORY(lcProject, "fw.project")
Q_LOGGING_CATEGORY(lcMedia, "fw.media")
Q_LOGGING_CATEGORY(lcRender, "fw.render")
Q_LOGGING_CATEGORY(lcPlayback, "fw.playback")
Q_LOGGING_CATEGORY(lcExport, "fw.export")

namespace {

QMutex g_mutex;
QFile g_file;

void handler(QtMsgType type, const QMessageLogContext& ctx, const QString& msg)
{
    static constexpr const char* names[] = {"DEBUG", "WARN ", "ERROR", "FATAL", "INFO "};
    const QString line = QStringLiteral("%1 %2 [%3] %4: %5\n")
                             .arg(QDateTime::currentDateTime().toString(Qt::ISODateWithMs), QLatin1String(names[type]))
                             .arg(quintptr(QThread::currentThreadId()), 5)
                             .arg(QLatin1String(ctx.category ? ctx.category : "default"), msg);
    OutputDebugStringW(reinterpret_cast<const wchar_t*>(line.utf16()));
    QMutexLocker lock(&g_mutex);
    if (g_file.isOpen()) {
        g_file.write(line.toUtf8());
        g_file.flush();
    }
}

} // namespace

QString dataDirectory()
{
    // Overridable so tests and portable setups never touch the real profile.
    QString dir = qEnvironmentVariable("FRAMEWRIGHT_DATA_DIR");
    if (dir.isEmpty()) dir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/Framewright");
    QDir().mkpath(dir);
    return dir;
}

QString logDirectory()
{
    const QString dir = dataDirectory() + QStringLiteral("/logs");
    QDir().mkpath(dir);
    return dir;
}

void installLogging()
{
    const QString base = logDirectory() + QStringLiteral("/framewright");
    const QString current = base + QStringLiteral(".log");
    if (QFileInfo(current).size() > 2 * 1024 * 1024) {
        QFile::remove(base + QStringLiteral(".2.log"));
        QFile::rename(base + QStringLiteral(".1.log"), base + QStringLiteral(".2.log"));
        QFile::rename(current, base + QStringLiteral(".1.log"));
    }
    g_file.setFileName(current);
    if (!g_file.open(QIODevice::WriteOnly | QIODevice::Append)) OutputDebugStringW(L"Framewright: cannot open the log file\n");
    qInstallMessageHandler(handler);
}

} // namespace fw
