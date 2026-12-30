#pragma once

#include <QList>
#include <QString>

namespace fw {

/// A ready-made look for the colours of a clip. The colours themselves are in render/ColorTable.cpp.
struct FilterInfo {
    QString id; ///< in project files
    QString name;
    QString category;
    QString keywords; ///< other words to find it by
};

/// Every built-in filter, category by category.
[[nodiscard]] const QList<FilterInfo>& filterInfos();
/// Clip::filter is the id of one of these or the path of a .cube file.
[[nodiscard]] bool isFilterFile(const QString& filter);
[[nodiscard]] QString filterName(const QString& filter);

} // namespace fw
