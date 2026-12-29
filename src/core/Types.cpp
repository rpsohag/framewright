#include "core/Types.h"

#include <QLocale>
#include <algorithm>

namespace fw {

QString formatTimecode(TimeUs t, Rational fps)
{
    const std::int64_t rate = std::max<std::int64_t>(1, std::llround(fps.value()));
    const std::int64_t frame = std::max<std::int64_t>(0, frameAt(std::max<TimeUs>(0, t), fps));
    const std::int64_t s = frame / rate;
    return QStringLiteral("%1:%2:%3:%4")
        .arg(s / 3600, 2, 10, QLatin1Char('0'))
        .arg(s / 60 % 60, 2, 10, QLatin1Char('0'))
        .arg(s % 60, 2, 10, QLatin1Char('0'))
        .arg(frame % rate, 2, 10, QLatin1Char('0'));
}

QString formatDuration(TimeUs t)
{
    const std::int64_t s = std::max<std::int64_t>(0, (t + kSecond / 2) / kSecond);
    if (s >= 3600)
        return QStringLiteral("%1:%2:%3").arg(s / 3600).arg(s / 60 % 60, 2, 10, QLatin1Char('0')).arg(s % 60, 2, 10, QLatin1Char('0'));
    return QStringLiteral("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0'));
}

QString formatFileSize(std::int64_t bytes) { return QLocale().formattedDataSize(bytes, 1, QLocale::DataSizeTraditionalFormat); }

} // namespace fw
