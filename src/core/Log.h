#pragma once

#include <QLoggingCategory>
#include <QString>

namespace fw {

Q_DECLARE_LOGGING_CATEGORY(lcApp)
Q_DECLARE_LOGGING_CATEGORY(lcProject)
Q_DECLARE_LOGGING_CATEGORY(lcMedia)
Q_DECLARE_LOGGING_CATEGORY(lcRender)
Q_DECLARE_LOGGING_CATEGORY(lcPlayback)
Q_DECLARE_LOGGING_CATEGORY(lcExport)

/// Routes Qt logging to %LOCALAPPDATA%\Framewright\logs\framewright.log (rotated at 2 MB, 3 files kept) and the debugger.
void installLogging();
[[nodiscard]] QString logDirectory();
/// Root for logs, autosaves and the library database.
[[nodiscard]] QString dataDirectory();

} // namespace fw
