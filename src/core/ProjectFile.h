#pragma once

#include "core/Model.h"

#include <QByteArray>
#include <optional>

namespace fw {

/// Versioned JSON project format (*.fwproj). See docs/project-format.md.
class ProjectFile {
public:
    static constexpr int kFormatVersion = 2;
    static constexpr const char* kExtension = "fwproj";

    /// Paths are stored absolute, plus relative to `projectPath` so a project folder can be moved as a whole.
    [[nodiscard]] static QByteArray toJson(const Project& p, const QString& projectPath = {});
    [[nodiscard]] static std::optional<Project> fromJson(const QByteArray& json, const QString& projectPath, QString* error);

    /// Atomic: writes to a temporary file and renames it over the old one.
    static bool save(const Project& p, const QString& path, QString* error);
    [[nodiscard]] static std::optional<Project> load(const QString& path, QString* error);

    /// Re-checks which assets exist on disk. Returns true if any `missing` flag changed.
    static bool refreshMissing(Project& p);
};

} // namespace fw
