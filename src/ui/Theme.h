#pragma once

#include <QColor>
#include <QIcon>
#include <QString>

class QApplication;
class QWidget;

namespace fw::theme {

// Neutral charcoal with one warm accent. Clip colours are muted so the accent always reads as "selected" or "now".
inline const QColor kSurround(0x12, 0x13, 0x16);
inline const QColor kPanel(0x1a, 0x1b, 0x1f);
inline const QColor kRaised(0x24, 0x26, 0x2b);
inline const QColor kHover(0x30, 0x33, 0x3a);
inline const QColor kLine(0x2e, 0x31, 0x38);
inline const QColor kText(0xe9, 0xea, 0xed);
inline const QColor kTextDim(0xa3, 0xa7, 0xb2);
inline const QColor kTextFaint(0x7d, 0x82, 0x8e);
inline const QColor kAccent(0xff, 0x7a, 0x47);
inline const QColor kAccentText(0x24, 0x0f, 0x06);
inline const QColor kError(0xff, 0x6b, 0x7d);
inline const QColor kWarning(0xf2, 0xc1, 0x4e);

inline const QColor kClipVideo(0x33, 0x4a, 0x66);
inline const QColor kClipAudio(0x24, 0x5c, 0x53);
inline const QColor kClipText(0x5d, 0x4a, 0x8c);
inline const QColor kClipTransition(0x9c, 0x46, 0x62);
inline const QColor kClipEffect(0x9a, 0x6a, 0x1c);
inline const QColor kClipMissing(0x6b, 0x2c, 0x38);
inline const QColor kWave(0x6f, 0xc9, 0xb6);

void apply(QApplication& app);
/// Dark native title bar.
void styleWindow(QWidget* window);

/// Vector icon by name; drawn at any scale factor, tinted by state (accent when checked, faint when disabled).
[[nodiscard]] QIcon icon(const char* name, QColor color = kText);
[[nodiscard]] QIcon appIcon();
/// Fixed-width digits for timecodes.
[[nodiscard]] QFont timecodeFont(int pixelSize);

} // namespace fw::theme
