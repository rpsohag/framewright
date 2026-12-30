#include "core/Filters.h"

#include <QFileInfo>

namespace fw {

const QList<FilterInfo>& filterInfos()
{
    const auto s = [](const char* text) { return QString::fromLatin1(text); };
    static const QList<FilterInfo> list{
        {s("clear"), s("Clear"), s("Natural"), s("crisp clean fresh")},
        {s("vivid"), s("Vivid"), s("Natural"), s("bright strong colourful colorful pop food travel")},
        {s("soft"), s("Soft"), s("Natural"), s("gentle light portrait skin")},
        {s("bright"), s("Bright"), s("Natural"), s("light airy white")},
        {s("tealOrange"), s("Teal and orange"), s("Film"), s("cinema movie blockbuster hollywood")},
        {s("goldenFilm"), s("Golden film"), s("Film"), s("cinema movie analog warm yellow")},
        {s("coolFilm"), s("Cool film"), s("Film"), s("cinema movie analog green blue")},
        {s("faded"), s("Faded"), s("Film"), s("old retro vintage washed analog")},
        {s("matte"), s("Matte"), s("Film"), s("flat fashion")},
        {s("sunset"), s("Sunset"), s("Warm and cool"), s("warm orange evening summer")},
        {s("honey"), s("Honey"), s("Warm and cool"), s("warm yellow autumn cosy food")},
        {s("rose"), s("Rose"), s("Warm and cool"), s("pink romantic wedding love")},
        {s("ice"), s("Ice"), s("Warm and cool"), s("cold winter blue snow")},
        {s("sea"), s("Sea"), s("Warm and cool"), s("cold blue teal water beach")},
        {s("moonlight"), s("Moonlight"), s("Mood"), s("night dark blue")},
        {s("matrix"), s("Green code"), s("Mood"), s("hacker computer thriller")},
        {s("neon"), s("Neon"), s("Mood"), s("cyber purple party night city")},
        {s("bleak"), s("Bleak"), s("Mood"), s("bleach war drama desaturated")},
        {s("mono"), s("Mono"), s("Black and white"), s("grey gray")},
        {s("noir"), s("Noir"), s("Black and white"), s("grey gray dark dramatic contrast")},
        {s("silver"), s("Silver"), s("Black and white"), s("grey gray soft")},
        {s("sepia"), s("Sepia"), s("Black and white"), s("brown old antique")},
    };
    return list;
}

bool isFilterFile(const QString& filter) { return filter.endsWith(".cube", Qt::CaseInsensitive); }

QString filterName(const QString& filter)
{
    if (isFilterFile(filter)) return QFileInfo(filter).completeBaseName();
    for (const auto& info : filterInfos())
        if (info.id == filter) return info.name;
    return QStringLiteral("None");
}

} // namespace fw
