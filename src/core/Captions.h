#pragma once

#include "core/Model.h"

#include <QByteArray>
#include <vector>

namespace fw {

/// A ready-made look for captions. `look.text` holds words to start with.
struct CaptionStyle {
    QString id; ///< written to project files
    QString name;
    QString category;
    QString keywords; ///< more words to find it by
    TextStyle look;
};

/// All of them, those of a category together.
[[nodiscard]] const QList<CaptionStyle>& captionStyles();
/// Null if there is none with this id.
[[nodiscard]] const CaptionStyle* captionStyle(const QString& id);
/// Gives the text that look. The words stay.
void applyCaptionStyle(TextStyle& text, const CaptionStyle& style);
[[nodiscard]] inline bool isCaption(const Clip& c) { return c.type == ClipType::Text && !c.text.caption.isEmpty(); }

/// Where a word is in a text.
struct TextWord {
    qsizetype start = 0;
    qsizetype length = 0;
};
[[nodiscard]] QList<TextWord> textWords(const QString& text);
/// When a word's turn comes, if the words share the time according to their length. With i = words.size(), the end.
[[nodiscard]] TimeUs wordStart(const QList<TextWord>& words, qsizetype i, TimeUs duration);
/// Whether the words have their turn one after another.
[[nodiscard]] bool followsWords(TextMotion motion);

/// A caption still without a look.
struct CaptionLine {
    TimeUs start = 0;
    TimeUs duration = 0;
    QString text;
    bool operator==(const CaptionLine&) const = default;
};
/// Reads SubRip (.srt) and WebVTT (.vtt) files. The result is in order and without overlaps; empty if there is nothing to read.
[[nodiscard]] QList<CaptionLine> readSubtitles(const QByteArray& file);
[[nodiscard]] bool isSubtitleFile(const QString& path);
/// The captions that can be seen, in the order they appear.
[[nodiscard]] QList<CaptionLine> captionsOf(const Project& p);
/// The contents of a WebVTT file if the name ends in .vtt, else of a SubRip file.
[[nodiscard]] QByteArray writeSubtitles(const QList<CaptionLine>& lines, const QString& path);
/// Makes captions from single words and when they were heard, ending them where a sentence or a line does. The times of the
/// words may be rough: `levels` says how loud the sound is, that many times a second, and captions begin and end with the
/// voice. Words where it is quieter than `silence` were not really said.
[[nodiscard]] QList<CaptionLine> captionsFromWords(const QList<CaptionLine>& words, const std::vector<float>& levels, int levelsPerSecond, double silence);
/// Makes captions from written text: one for each line, more for a long line, each as long as it takes to read.
[[nodiscard]] QList<CaptionLine> captionsFromText(const QString& text, TimeUs start);

} // namespace fw
