#include "ui/Theme.h"

#include <QApplication>
#include <QHash>
#include <QIconEngine>
#include <QPainter>
#include <QPixmap>
#include <QStyleFactory>
#include <QSvgRenderer>
#include <QToolTip>
#include <QWidget>

#include <dwmapi.h>

// The resources live in a static library, so they have to be registered explicitly, from outside any namespace.
static void registerResources() { Q_INIT_RESOURCE(theme); }

namespace fw::theme {
namespace {

/// Framewright's own icon set: 24-unit grid, 1.7-unit round strokes. "F:" marks filled shapes.
const QHash<QByteArray, QByteArray>& glyphs()
{
    static const QHash<QByteArray, QByteArray> g{
        {"import", R"(<path d="M12 4v11M7.5 10.5 12 15l4.5-4.5M4 16v2.5A1.5 1.5 0 0 0 5.5 20h13a1.5 1.5 0 0 0 1.5-1.5V16"/>)"},
        {"media", R"(<rect x="3.5" y="5" width="17" height="14" rx="2"/><path d="M8 5v14M16 5v14M3.5 9.7H8M3.5 14.3H8M16 9.7h4.5M16 14.3h4.5"/>)"},
        {"text", R"(<path d="M5 7.5V5h14v2.500M12 5v14M9 19h6"/>)"},
        {"sticker", R"(<path d="M20 13V7.500A3.500 3.500 0 0 0 16.500 4h-9A3.500 3.500 0 0 0 4 7.500v9A3.500 3.500 0 0 0 7.500 20H13zM20 13h-3.500a3.500 3.500 0 0 0-3.500 3.500V20M9 9v.8M14.500 9v.8M8.500 13q1.500 1.700 3.500 1.500"/>)"},
        {"effect", R"(<path d="M4 20 14.500 9.500M13 4v3M11.500 5.500h3M19 10v3M17.500 11.500h3M18.500 3.500v2M17.500 4.500h2M6 5v2M5 6h2M12.500 7.500l4 4"/>)"},
        {"transition", R"(<path d="M4 6v12l7-6zM20 6v12l-7-6z"/>)"},
        {"template", R"(<rect x="4" y="4.500" width="16" height="15" rx="2"/><path d="M4 13h16M11 13v6.500"/><path d="m10.500 6.800 3.500 2-3.500 2z"/>)"},
        {"undo", R"(<path d="M8.500 5 4 9.500 8.500 14M4.500 9.500H14a5 5 0 0 1 0 10h-3"/>)"},
        {"redo", R"(<path d="M15.500 5 20 9.500 15.500 14M19.500 9.500H10a5 5 0 0 0 0 10h3"/>)"},
        {"split", R"(<path d="M12 3v18M8.500 7H5a1 1 0 0 0-1 1v8a1 1 0 0 0 1 1h3.500M15.500 7H19a1 1 0 0 1 1 1v8a1 1 0 0 1-1 1h-3.500"/>)"},
        {"trim-left", R"(<path d="M10 4v16M14 7h5a1 1 0 0 1 1 1v8a1 1 0 0 1-1 1h-5"/><path stroke-dasharray="1.500 3" d="M6.500 7H4v10h2.500"/>)"},
        {"trim-right", R"(<path d="M14 4v16M10 7H5a1 1 0 0 0-1 1v8a1 1 0 0 0 1 1h5"/><path stroke-dasharray="1.500 3" d="M17.500 7H20v10h-2.500"/>)"},
        {"delete", R"(<path d="M4.500 7h15M9.500 7V4.500h5V7M6.500 7l.8 12a1 1 0 0 0 1 1h7.400a1 1 0 0 0 1-1l.8-12M10.300 11v5M13.700 11v5"/>)"},
        {"snap", R"(<path d="M6 4v8a6 6 0 0 0 12 0V4h-3.600v8a2.400 2.400 0 0 1-4.800 0V4zM6 8h3.600M14.400 8H18"/>)"},
        {"zoom-in", R"(<circle cx="10.500" cy="10.500" r="6"/><path d="m15 15 5 5M10.500 8v5M8 10.500h5"/>)"},
        {"zoom-out", R"(<circle cx="10.500" cy="10.500" r="6"/><path d="m15 15 5 5M8 10.500h5"/>)"},
        {"fit", R"(<path d="M4 5v14M20 5v14M7.500 12h9M10 9l-3 3 3 3M14 9l3 3-3 3"/>)"},
        {"play", R"(F:<path d="M8 5.200v13.600a.8.8 0 0 0 1.200.7l10.600-6.800a.8.8 0 0 0 0-1.400L9.200 4.500A.8.8 0 0 0 8 5.200z"/>)"},
        {"pause", R"(F:<rect x="6.500" y="5" width="3.800" height="14" rx="1"/><rect x="13.700" y="5" width="3.800" height="14" rx="1"/>)"},
        {"prev-frame", R"(<path d="M15 6.500 9 12l6 5.500"/>)"},
        {"next-frame", R"(<path d="m9 6.500 6 5.500-6 5.500"/>)"},
        {"to-start", R"(<path d="M6 6v12M18 6.500 11 12l7 5.500z"/>)"},
        {"to-end", R"(<path d="M18 6v12M6 6.500 13 12l-7 5.500z"/>)"},
        {"volume", R"(<path d="M4 9.500v5h3.500L12 18.500v-13L7.500 9.500zM15.500 9a4.200 4.200 0 0 1 0 6M18 6.500a7.700 7.700 0 0 1 0 11"/>)"},
        {"mute", R"(<path d="M4 9.500v5h3.500L12 18.500v-13L7.500 9.500zM16 9.700l4.600 4.600M20.600 9.700 16 14.300"/>)"},
        {"eye", R"(<path d="M3 12s3.300-6 9-6 9 6 9 6-3.300 6-9 6-9-6-9-6z"/><circle cx="12" cy="12" r="2.600"/>)"},
        {"eye-off", R"(<path d="M5.500 8.500A15 15 0 0 0 3 12s3.300 6 9 6a9 9 0 0 0 3.600-.7M9 6.500a9 9 0 0 1 3-.5c5.700 0 9 6 9 6a15 15 0 0 1-2.600 3.300M4 4l16 16"/>)"},
        {"lock", R"(<rect x="5.500" y="10.500" width="13" height="9" rx="1.800"/><path d="M8.500 10.500V8a3.500 3.500 0 0 1 7 0v2.500"/>)"},
        {"unlock", R"(<rect x="5.500" y="10.500" width="13" height="9" rx="1.800"/><path d="M8.500 10.500V8a3.500 3.500 0 0 1 6.700-1.400"/>)"},
        {"add", R"(<path d="M12 5v14M5 12h14"/>)"},
        {"add-track", R"(<path d="M4 7h16M4 12h8M4 17h8M17.500 11.500v7M14 15h7"/>)"},
        {"search", R"(<circle cx="10.500" cy="10.500" r="6"/><path d="m15 15 5 5"/>)"},
        {"close", R"(<path d="m6.500 6.500 11 11M17.500 6.500l-11 11"/>)"},
        {"warning", R"(<path d="M12 4.500 3.500 19h17zM12 10.500v4M12 16.700v.1"/>)"},
        {"audio", R"(<path d="M9 18V6l10-2v12"/><circle cx="6.500" cy="18" r="2.500"/><circle cx="16.500" cy="16" r="2.500"/>)"},
        {"image", R"(<rect x="4" y="5" width="16" height="14" rx="2"/><circle cx="9" cy="10" r="1.600"/><path d="m4.500 17 4.500-4 3.500 3 3-2.500 4 3.500"/>)"},
        {"export", R"(<path d="M12 15V4M7.500 8.500 12 4l4.500 4.500M4 14v4.500A1.500 1.500 0 0 0 5.500 20h13a1.500 1.500 0 0 0 1.500-1.500V14"/>)"},
        {"align-left", R"(<path d="M4 6h16M4 10h10M4 14h16M4 18h10"/>)"},
        {"align-center", R"(<path d="M4 6h16M7 10h10M4 14h16M7 18h10"/>)"},
        {"align-right", R"(<path d="M4 6h16M10 10h10M4 14h16M10 18h10"/>)"},
        {"bold", R"(<path stroke-width="2.400" d="M7.500 5h5a3.400 3.400 0 0 1 0 6.900h-5zM7.500 11.900h6a3.500 3.500 0 0 1 0 7h-6z"/>)"},
        {"italic", R"(<path d="M10 5h7M7 19h7M14 5l-4 14"/>)"},
        {"reset", R"(<path d="M5 5v5h5M5.500 10A7.500 7.500 0 1 1 4.700 14"/>)"},
        {"pipette", R"(<path d="M4 20l1-4 8.500-8.500 3 3L8 19zM12 6l6 6M15 8.500l2.500-2.500a2.100 2.100 0 0 0-3-3"/>)"},
        {"filter", R"(<circle cx="12" cy="8.500" r="5"/><circle cx="8" cy="15" r="5"/><circle cx="16" cy="15" r="5"/>)"},
        {"speed", R"(<path d="M4.500 17.500a9 9 0 1 1 15 0M12 13.500l4-5"/><circle cx="12" cy="13.500" r="1.200"/>)"},
        {"mic", R"(<rect x="9" y="3.500" width="6" height="11" rx="3"/><path d="M5.500 11.500a6.500 6.500 0 0 0 13 0M12 18v3"/>)"},
        {"silence", R"(<path d="M4 9.500v5M7 6v12M17 6v12M20 9.500v5M10.300 12h.1M13.600 12h.1"/>)"},
        {"keyframe", R"(<path d="M12 4.500 19.500 12 12 19.500 4.500 12z"/>)"},
        {"keyframe-on", R"(F:<path d="M12 4.500 19.500 12 12 19.500 4.500 12z"/>)"},
        {"canvas", R"(<rect x="3.500" y="7.500" width="17" height="9" rx="1.500"/><path stroke-dasharray="2 2.400" d="M8 4h8v16H8z"/>)"},
        {"fullscreen", R"(<path d="M4.500 9V4.500H9M15 4.500h4.500V9M19.500 15v4.500H15M9 19.500H4.500V15"/>)"},
        {"fullscreen-exit", R"(<path d="M9 4.500V9H4.500M19.500 9H15V4.500M15 19.500V15h4.500M4.500 15H9v4.500"/>)"},
        {"pop-out", R"(<path d="M11 5.500H6A1.500 1.500 0 0 0 4.500 7v11A1.500 1.500 0 0 0 6 19.500h11a1.500 1.500 0 0 0 1.500-1.500v-5M14.500 4.500h5v5M19 5l-7.500 7.500"/>)"},
        {"film", R"(<rect x="3.500" y="6" width="17" height="12" rx="2"/><path d="m10.300 9.500 4 2.500-4 2.500z"/>)"},
        {"caption", R"(<rect x="3.500" y="5.500" width="17" height="13" rx="2"/><path d="M7 11h2.500M12.500 11H17M7 14.800h5M15 14.800h2"/>)"},
        {"check", R"(<path d="m5 12.500 4.500 4.500L19 7.500"/>)"},
        {"chevron-down", R"(<path d="m7 10 5 5 5-5"/>)"},
    };
    return g;
}

QByteArray svg(const QByteArray& name, const QColor& color)
{
    QByteArray body = glyphs().value(name);
    Q_ASSERT_X(!body.isEmpty(), "theme::icon", name.constData());
    const QByteArray c = color.name().toLatin1();
    const bool filled = body.startsWith("F:");
    if (filled) body.remove(0, 2);
    return "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' stroke-width='1.7' stroke-linecap='round' stroke-linejoin='round' "
        + (filled ? "fill='" + c + "' stroke='none'>" : "fill='none' stroke='" + c + "'>") + body + "</svg>";
}

class GlyphEngine : public QIconEngine {
public:
    GlyphEngine(QByteArray name, QColor color) : m_name(std::move(name)), m_color(color) {}
    void paint(QPainter* p, const QRect& rect, QIcon::Mode mode, QIcon::State state) override
    {
        const QColor c = mode == QIcon::Disabled ? QColor(0x55, 0x59, 0x63) : state == QIcon::On ? kAccent : m_color;
        QSvgRenderer(svg(m_name, c)).render(p, QRectF(rect));
    }
    QPixmap pixmap(const QSize& size, QIcon::Mode mode, QIcon::State state) override
    {
        QPixmap pm(size);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        paint(&p, QRect(QPoint(0, 0), size), mode, state);
        return pm;
    }
    [[nodiscard]] QIconEngine* clone() const override { return new GlyphEngine(m_name, m_color); }

private:
    QByteArray m_name;
    QColor m_color;
};

const char* const kStyle = R"css(
* { outline: none; }
QWidget { background: transparent; color: #e9eaed; font-size: 12px; }
QMainWindow, QDialog, QMessageBox { background: #121316; }
QDialog, QMessageBox { background: #1a1b1f; }
QToolTip { background: #30333a; color: #e9eaed; border: 1px solid #444852; padding: 4px 6px; }

#panel { background: #1a1b1f; border-radius: 8px; }
#panelTitle { font-size: 13px; font-weight: 600; }
#dim { color: #a3a7b2; }
#sectionTitle { color: #e9eaed; font-weight: 600; }
#emptyTitle { font-size: 15px; font-weight: 600; }
#headerBar { background: #121316; }

#player { background: #000000; }
#playerBar { background: #1a1b1f; }

QSplitter::handle { background: transparent; }
QSplitter::handle:hover { background: #ff7a47; border-radius: 2px; }

QMenuBar { background: transparent; spacing: 0; }
QMenuBar::item { padding: 6px 10px; border-radius: 5px; color: #c9ccd4; }
QMenuBar::item:selected { background: #30333a; color: #ffffff; }
QMenu { background: #24262b; border: 1px solid #3a3d46; padding: 5px; }
QMenu::item { padding: 6px 26px 6px 12px; border-radius: 4px; }
QMenu::item:selected { background: #383b44; }
QMenu::item:disabled { color: #6b6f7a; }
QMenu::separator { height: 1px; background: #3a3d46; margin: 5px 6px; }
QMenu::icon { padding-left: 8px; }

QPushButton { background: #2d3037; border: 1px solid #3a3d46; border-radius: 6px; padding: 6px 14px; }
QPushButton:hover { background: #383b44; }
QPushButton:pressed { background: #282a30; }
QPushButton:focus { border-color: #ff7a47; }
QPushButton:disabled { color: #6b6f7a; background: #212328; border-color: #2a2c32; }
QPushButton#primary { background: #ff7a47; color: #240f06; border: 1px solid #ff7a47; font-weight: 600; }
QPushButton#primary:hover { background: #ff8f63; }
QPushButton#primary:pressed { background: #e96a39; }
QPushButton#primary:focus { border-color: #ffd9c9; }
QPushButton#primary:disabled { background: #4a342b; color: #9c8379; border-color: #4a342b; }
QPushButton#link { background: transparent; border: none; color: #ff9a72; padding: 4px 6px; }
QPushButton#link:hover { color: #ffb699; }
QPushButton#preset { text-align: left; }

QToolButton { background: transparent; border: 1px solid transparent; border-radius: 6px; padding: 4px; }
QToolButton:hover { background: #30333a; }
QToolButton:pressed { background: #282a30; }
QToolButton:checked { background: #3b2a23; }
QToolButton::menu-indicator { image: none; }
QToolButton#rail { border-radius: 8px; padding: 1px 2px; color: #a3a7b2; font-size: 11px; }
QToolButton#rail:checked { background: #2a2320; color: #ff9a72; }

QToolButton#segment { background: #24262b; color: #a3a7b2; padding: 6px 4px; }
QToolButton#segment:hover { background: #30333a; }
QToolButton#segment:checked { background: #3b2a23; color: #ff9a72; }
QToolButton#segment:focus { border-color: #ff7a47; }

QToolButton#chip { background: #24262b; color: #c9ccd4; padding: 2px 6px; border-radius: 10px; }
QToolButton#chip:hover { background: #30333a; }
QToolButton#chip:checked { background: #3b2a23; color: #ff9a72; }
QToolButton#chip:focus { border-color: #ff7a47; }

QLineEdit, QPlainTextEdit, QAbstractSpinBox, QComboBox {
    background: #121316; border: 1px solid #33363e; border-radius: 5px; padding: 4px 7px; selection-background-color: #a9502f; min-height: 18px; }
QLineEdit:hover, QPlainTextEdit:hover, QAbstractSpinBox:hover, QComboBox:hover { border-color: #4a4e59; }
QLineEdit:focus, QPlainTextEdit:focus, QAbstractSpinBox:focus, QComboBox:focus { border-color: #ff7a47; }
QLineEdit:disabled, QAbstractSpinBox:disabled, QComboBox:disabled { color: #6b6f7a; }
QLineEdit#projectName { background: transparent; border-color: transparent; font-weight: 600; }
QLineEdit#projectName:hover { border-color: #33363e; }
QLineEdit#projectName:focus { background: #1a1b1f; border-color: #ff7a47; }
QAbstractSpinBox::up-button, QAbstractSpinBox::down-button { width: 0; border: none; }
QComboBox::drop-down { border: none; width: 22px; }
QComboBox::down-arrow { image: url(:/theme/chevron-down.svg); width: 14px; height: 14px; }
QPlainTextEdit { min-height: 62px; }
QComboBox QAbstractItemView { background: #24262b; border: 1px solid #3a3d46; selection-background-color: #383b44; padding: 4px; }

QSlider { min-height: 20px; }
QSlider::groove:horizontal { height: 4px; border-radius: 2px; background: #353841; }
QSlider::sub-page:horizontal { background: #b9623f; border-radius: 2px; }
QSlider::handle:horizontal { width: 12px; height: 12px; margin: -4px 0; border-radius: 6px; background: #e9eaed; }
QSlider::handle:horizontal:hover { background: #ffffff; }
QSlider::handle:horizontal:focus { background: #ff9a72; }
QSlider::sub-page:horizontal:disabled, QSlider::groove:horizontal:disabled { background: #2a2c32; }
QSlider::handle:horizontal:disabled { background: #555963; }

QCheckBox { spacing: 7px; }
QCheckBox::indicator { width: 14px; height: 14px; border-radius: 4px; border: 1px solid #555a66; background: #121316; }
QCheckBox::indicator:hover, QCheckBox::indicator:focus { border-color: #ff7a47; }
QCheckBox::indicator:checked { background: #ff7a47; border-color: #ff7a47; image: url(:/theme/check.svg); }

QScrollBar:vertical { width: 10px; background: transparent; margin: 2px; }
QScrollBar:horizontal { height: 10px; background: transparent; margin: 2px; }
QScrollBar::handle { background: #3a3d46; border-radius: 3px; min-height: 28px; min-width: 28px; }
QScrollBar::handle:hover { background: #555a66; }
QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; }
QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }

QListView { background: transparent; border: none; }
QScrollArea { border: none; }
QProgressBar { background: #2d3037; border: none; border-radius: 3px; max-height: 6px; min-height: 6px; }
QProgressBar::chunk { background: #ff7a47; border-radius: 3px; }

#banner { background: #2e2a20; border: 1px solid #59502f; border-radius: 7px; }
#banner[level="error"] { background: #33212a; border-color: #6e3645; }
)css";

} // namespace

QIcon icon(const char* name, QColor color) { return QIcon(new GlyphEngine(name, color)); }

QIcon appIcon()
{
    // Two offset picture frames meeting at a cut.
    static const QByteArray mark = R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64">
<rect width="64" height="64" rx="14" fill="#1f2025"/>
<path d="M13 41V20a5 5 0 0 1 5-5h22" fill="none" stroke="#e9eaed" stroke-width="6" stroke-linecap="round"/>
<path d="M51 23v21a5 5 0 0 1-5 5H24" fill="none" stroke="#ff7a47" stroke-width="6" stroke-linecap="round"/>
<path d="M27 25.500v13l11.500-6.500z" fill="#ff7a47" stroke="#ff7a47" stroke-width="3" stroke-linejoin="round"/></svg>)";
    QIcon out;
    QSvgRenderer r(mark);
    for (const int s : {16, 20, 24, 32, 40, 48, 64, 128, 256}) {
        QPixmap pm(s, s);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        r.render(&p);
        p.end();
        out.addPixmap(pm);
    }
    return out;
}

QFont timecodeFont(int pixelSize)
{
    QFont f(QStringList{QStringLiteral("Cascadia Mono"), QStringLiteral("Consolas")});
    f.setPixelSize(pixelSize);
    return f;
}

void apply(QApplication& app)
{
    registerResources();
    app.setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
    QFont f(QStringList{QStringLiteral("Segoe UI Variable Text"), QStringLiteral("Segoe UI")});
    f.setPixelSize(12);
    app.setFont(f);
    QPalette p;
    p.setColor(QPalette::Window, kPanel);
    p.setColor(QPalette::WindowText, kText);
    p.setColor(QPalette::Base, kSurround);
    p.setColor(QPalette::AlternateBase, kRaised);
    p.setColor(QPalette::Text, kText);
    p.setColor(QPalette::PlaceholderText, kTextFaint);
    p.setColor(QPalette::Button, kRaised);
    p.setColor(QPalette::ButtonText, kText);
    p.setColor(QPalette::Highlight, QColor(0xa9, 0x50, 0x2f));
    p.setColor(QPalette::HighlightedText, Qt::white);
    p.setColor(QPalette::ToolTipBase, kHover);
    p.setColor(QPalette::ToolTipText, kText);
    p.setColor(QPalette::Link, QColor(0xff, 0x9a, 0x72));
    app.setPalette(p);
    app.setStyleSheet(QString::fromLatin1(kStyle));
    app.setWindowIcon(appIcon());
}

void styleWindow(QWidget* window)
{
    const BOOL dark = TRUE;
    DwmSetWindowAttribute(reinterpret_cast<HWND>(window->winId()), 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof dark);
}

} // namespace fw::theme
