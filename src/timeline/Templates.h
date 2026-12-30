#pragma once

#include "core/Model.h"

#include <QSet>
#include <QSize>

namespace fw {

/// How a picture moves slowly while it is shown.
enum class TemplateMove { Still, ZoomIn, ZoomOut, Left, Right, Up, Down };

struct TemplateShot {
    double seconds = 2;
    TransitionType cut = TransitionType::None; ///< into it
    TemplateMove move = TemplateMove::Still;
    EffectType effect = EffectType::None;
};

/// Something shown over the pictures, from the start of one shot to the end of the same or a later one.
struct TemplateSpan {
    int shot = 0; ///< negative: counted from the last one, which is -1
    int shots = 1;
};

struct TemplateText {
    QString label; ///< what it is for
    QString words; ///< to start with
    QString style; ///< CaptionStyle that it looks like
    double size = 80; ///< as TextStyle::size
    double posY = 0;  ///< as Clip::posY
    TemplateSpan when;
};

struct TemplateSticker {
    QString id; ///< in the sticker library
    double posX = 0, posY = 0; ///< as in Clip
    double size = 0.3;         ///< of the shorter side of the canvas
    TemplateSpan when;
};

/// A ready-made video: how long to show each picture, and what goes between and over them. The user brings the pictures.
struct VideoTemplate {
    QString id;
    QString name;
    QString category;
    QString keywords; ///< other words to find it by
    QSize format;     ///< the canvas it is made for; it also works on others
    QString music;    ///< in the sound library
    QString filter;   ///< as Clip::filter
    EffectType effect = EffectType::None; ///< over all of it; then the shots have none
    /// At least three. With more pictures than this, those between the first and the last are repeated.
    QList<TemplateShot> shots;
    QList<TemplateText> texts;
    QList<TemplateSticker> stickers = {};
};

/// All of them, those of a category together.
[[nodiscard]] const QList<VideoTemplate>& videoTemplates();
[[nodiscard]] const VideoTemplate* videoTemplate(const QString& id); ///< null if there is none

/// What the user decides about a template. Everything refers to assets of the project.
struct TemplateChoices {
    QStringList media;    ///< videos and pictures, in this order; used again if there are fewer than shots
    QStringList words;    ///< one for each text; an empty one leaves that text out
    QStringList stickers; ///< one for each sticker; an empty or missing one leaves it out
    QString music;        ///< empty: none
    QSize format;         ///< of the canvas; empty: stays as it is
    double pace = 1;      ///< shots are shown this many times as long
    bool fill = true;     ///< pictures cover the canvas; else all of each can be seen, and they do not move
    bool sound = false;   ///< of the videos
};

namespace ops {
/// Builds the template after everything that is on the timeline. Returns the ids of the new clips; none if there is nothing
/// to show.
QSet<QString> addTemplate(Project& p, const VideoTemplate& t, const TemplateChoices& choices);
} // namespace ops

} // namespace fw
