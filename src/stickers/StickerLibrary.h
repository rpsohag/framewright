#pragma once

#include <QImage>
#include <QList>
#include <QString>
#include <QStringList>

namespace fw {

/// The stickers that come with the program. They are drawn on first use (see Artwork.h) and kept as transparent PNG files
/// in the data folder, so on the timeline they are ordinary pictures. A lost file can always be made again.
class StickerLibrary {
public:
    struct Sticker {
        QString id;
        QString name;
        QString category;
        QString keywords;
    };

    [[nodiscard]] static const QList<Sticker>& stickers(); ///< category by category
    [[nodiscard]] static const QStringList& categories();
    [[nodiscard]] static const Sticker* find(const QString& id);
    /// Whether every word of the query begins a word of the name, category or keywords.
    [[nodiscard]] static bool matches(const Sticker& s, const QString& query);
    [[nodiscard]] static QString filePath(const Sticker& s);
    /// The sticker a project's media path refers to, also if it was saved on another computer. Null for other files.
    [[nodiscard]] static const Sticker* fromPath(const QString& path);

    /// The drawing with its white edge and shadow, cropped, on a transparent background. Can be called on any thread.
    [[nodiscard]] static QImage render(const Sticker& s, int longestSide);
    /// Makes the file if there is none yet; takes a fraction of a second. Returns an error message, empty if all went well.
    [[nodiscard]] static QString create(const Sticker& s);
};

} // namespace fw
