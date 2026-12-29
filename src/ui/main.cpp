#include "core/Log.h"
#include "media/Ffmpeg.h"
#include "ui/MainWindow.h"
#include "ui/Theme.h"

#include <QApplication>
#include <QTimer>

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("Framewright"));
    QApplication::setApplicationName(QStringLiteral("Framewright"));
    QApplication::setApplicationVersion(QStringLiteral(FRAMEWRIGHT_VERSION));
    fw::installLogging();
    fw::ff::installLogging();
    qCInfo(fw::lcApp).noquote() << "Framewright" << FRAMEWRIGHT_VERSION << "Qt" << qVersion() << "FFmpeg" << fw::ff::versionString() << QSysInfo::prettyProductName();
    fw::theme::apply(app);

    fw::MainWindow window;
    window.show();
    const QStringList args = QApplication::arguments().mid(1);
    QTimer::singleShot(0, &window, [&] {
        if (args.isEmpty()) window.offerRecovery();
        else if (args.first().endsWith(QStringLiteral(".fwproj"), Qt::CaseInsensitive)) window.openProject(args.first());
        else window.controller().importFiles(args);
    });
    return QApplication::exec();
}
