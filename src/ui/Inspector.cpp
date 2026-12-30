#include "ui/Inspector.h"

#include "core/Keyframes.h"
#include "render/ClipLayout.h"
#include "ui/Controller.h"
#include "ui/Theme.h"
#include "ui/Widgets.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QFontComboBox>
#include <QHBoxLayout>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSet>
#include <QSpinBox>
#include <QVBoxLayout>

namespace fw {
namespace {

constexpr Rational kRates[] = {{24000, 1001}, {24, 1}, {25, 1}, {30000, 1001}, {30, 1}, {50, 1}, {60000, 1001}, {60, 1}};

double seconds(TimeUs t) { return double(t) / kSecond; }
TimeUs micros(double s) { return TimeUs(std::llround(s * kSecond)); }

} // namespace

Inspector::Inspector(Controller* c, QWidget* parent) : QFrame(parent), m_c(c)
{
    setObjectName("panel");
    setMinimumWidth(250);
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);
    auto* head = new QVBoxLayout;
    head->setContentsMargins(14, 11, 14, 8);
    head->setSpacing(2);
    m_title = new QLabel;
    m_title->setObjectName("panelTitle");
    m_subtitle = new QLabel;
    m_subtitle->setObjectName("dim");
    for (auto* l : {m_title, m_subtitle}) l->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred); // long names must not widen the panel
    head->addWidget(m_title);
    head->addWidget(m_subtitle);
    outer->addLayout(head);

    auto* scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* content = new QWidget;
    m_body = new QVBoxLayout(content);
    m_body->setContentsMargins(14, 0, 8, 14);
    m_body->setSpacing(0);
    scroll->setWidget(content);
    outer->addWidget(scroll, 1);

    buildProject();
    buildText();
    buildTransform();
    buildSpeed();
    buildCrop();
    buildKey();
    buildEffects();
    buildAudio();
    buildTransition();
    buildAdjust();
    m_body->addStretch();

    connect(&c->session, &EditorSession::projectChanged, this, &Inspector::refresh);
    connect(&c->session, &EditorSession::selectionChanged, this, &Inspector::refresh);
    connect(&c->engine, &PlaybackEngine::positionChanged, this, [this] {
        if (const auto* clip = m_c->selectedClip(); clip && !clip->keyframes.isEmpty()) refreshPose();
    });
    refresh();
}

bool Inspector::eventFilter(QObject* o, QEvent* e)
{
    if (e->type() == QEvent::Wheel && !static_cast<QWidget*>(o)->hasFocus()) {
        e->ignore();
        return true;
    }
    if (o == m_text && e->type() == QEvent::FocusOut) m_c->session.sealMerge();
    return QFrame::eventFilter(o, e);
}

QVBoxLayout* Inspector::section(const QString& title, QWidget** container)
{
    auto* box = new QWidget;
    auto* l = new QVBoxLayout(box);
    l->setContentsMargins(0, 10, 0, 10);
    l->setSpacing(7);
    auto* line = new QFrame;
    line->setFixedHeight(1);
    line->setStyleSheet("background: #2e3138;");
    l->addWidget(line);
    auto* t = new QLabel(title);
    t->setObjectName("sectionTitle");
    t->setContentsMargins(0, 8, 0, 0);
    l->addWidget(t);
    m_body->addWidget(box);
    *container = box;
    return l;
}

SliderRow* Inspector::bind(SliderRow* row, const QString& label, std::function<void(Clip&, double)> set)
{
    connect(row, &SliderRow::valueEdited, this, [this, label, set = std::move(set)](double v) { editClip(label, [&](Clip& c) { set(c, v); }, true); });
    connect(row, &SliderRow::editingFinished, this, [this] { m_c->session.sealMerge(); });
    return row;
}

void Inspector::editClip(const QString& label, const std::function<void(Clip&)>& fn, bool merge)
{
    const auto* c = m_c->selectedClip();
    if (!c) return;
    m_c->session.edit(label, [&, id = c->id](Project& p) {
        auto* clip = p.clip(id);
        if (!clip || p.tracks[p.trackIndexOfClip(id)].locked) return false;
        fn(*clip);
        return true;
    }, merge ? label + c->id : QString());
}

void Inspector::editText(const QString& label, const std::function<void(TextStyle&)>& fn, bool merge)
{
    editClip(label, [&](Clip& c) { if (c.type == ClipType::Text) fn(c.text); }, merge);
}

void Inspector::buildProject()
{
    auto* l = section("Project", &m_projectBox);
    auto* size = new QHBoxLayout;
    auto* sl = new QLabel("Canvas");
    sl->setObjectName("dim");
    sl->setFixedWidth(68);
    size->addWidget(sl);
    for (auto** s : {&m_width, &m_height}) {
        *s = new QSpinBox;
        (*s)->setRange(16, 7680);
        (*s)->setSingleStep(2);
        (*s)->setKeyboardTracking(false);
        (*s)->installEventFilter(this);
        connect(*s, &QSpinBox::valueChanged, this, [this] {
            const int w = m_width->value() & ~1, h = m_height->value() & ~1; // video formats need even sizes
            m_c->session.edit("Canvas size", [=](Project& p) { p.width = w; p.height = h; return true; }, "canvas");
        });
    }
    m_width->setAccessibleName("Canvas width");
    m_height->setAccessibleName("Canvas height");
    size->addWidget(m_width, 1);
    size->addWidget(new QLabel(QString::fromUtf8("×")));
    size->addWidget(m_height, 1);
    l->addLayout(size);
    auto* rate = new QHBoxLayout;
    auto* rl = new QLabel("Frame rate");
    rl->setObjectName("dim");
    rl->setFixedWidth(68);
    rate->addWidget(rl);
    m_fps = new CalmComboBox;
    m_fps->setAccessibleName("Frame rate");
    for (const auto r : kRates) m_fps->addItem(QStringLiteral("%1 fps").arg(r.value(), 0, 'g', 4));
    connect(m_fps, &QComboBox::activated, this, [this](int i) { m_c->session.edit("Frame rate", [r = kRates[i]](Project& p) { ops::setFrameRate(p, r); return true; }); });
    rate->addWidget(m_fps, 1);
    l->addLayout(rate);
    m_projectInfo = new QLabel;
    m_projectInfo->setObjectName("dim");
    m_projectInfo->setWordWrap(true);
    l->addWidget(m_projectInfo);
}

void Inspector::buildText()
{
    auto* l = section("Text", &m_textBox);
    m_text = new QPlainTextEdit;
    m_text->setFixedHeight(78);
    m_text->setPlaceholderText("Type your text");
    m_text->setTabChangesFocus(true);
    m_text->installEventFilter(this);
    m_text->setAccessibleName("Text content");
    connect(m_text, &QPlainTextEdit::textChanged, this, [this] { editText("Edit text", [&](TextStyle& t) { t.text = m_text->toPlainText(); }, true); });
    l->addWidget(m_text);
    m_font = new QFontComboBox;
    m_font->installEventFilter(this);
    m_font->setAccessibleName("Font");
    m_font->setMinimumWidth(80);
    m_font->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    connect(m_font, &QFontComboBox::currentFontChanged, this, [this](const QFont& f) { editText("Font", [&](TextStyle& t) { t.family = f.family(); }); });
    l->addWidget(m_font);
    m_size = new SliderRow("Size", {10, 400, 1, 80});
    bind(m_size, "Text size", [](Clip& c, double v) { c.text.size = v; });
    l->addWidget(m_size);

    auto* row = new QHBoxLayout;
    row->setSpacing(2);
    m_bold = iconButton("bold", "Bold");
    m_italic = iconButton("italic", "Italic");
    for (auto* b : {m_bold, m_italic}) b->setCheckable(true);
    connect(m_bold, &QToolButton::clicked, this, [this](bool on) { editText("Bold", [=](TextStyle& t) { t.bold = on; t.weight = 0; }); });
    connect(m_italic, &QToolButton::clicked, this, [this](bool on) { editText("Italic", [=](TextStyle& t) { t.italic = on; }); });
    row->addWidget(m_bold);
    row->addWidget(m_italic);
    row->addSpacing(8);
    auto* group = new QButtonGroup(this);
    const std::pair<const char*, const char*> aligns[] = {{"align-left", "Align left"}, {"align-center", "Align centre"}, {"align-right", "Align right"}};
    for (int i = 0; i < 3; ++i) {
        m_align[i] = iconButton(aligns[i].first, aligns[i].second);
        m_align[i]->setCheckable(true);
        group->addButton(m_align[i], i);
        row->addWidget(m_align[i]);
    }
    connect(group, &QButtonGroup::idClicked, this, [this](int i) { editText("Alignment", [=](TextStyle& t) { t.align = i; }); });
    row->addStretch();
    m_color = new ColorButton("Text colour");
    connect(m_color, &ColorButton::colorPicked, this, [this](const QColor& c) { editText("Text colour", [=](TextStyle& t) { t.color = c; }); });
    row->addWidget(m_color);
    l->addLayout(row);

    auto* extra = new QHBoxLayout;
    m_shadow = new QCheckBox("Shadow");
    connect(m_shadow, &QCheckBox::clicked, this, [this](bool on) { editText("Shadow", [=](TextStyle& t) { t.shadow = on; }); });
    m_hasBackground = new QCheckBox("Background");
    connect(m_hasBackground, &QCheckBox::clicked, this, [this](bool on) { editText("Background", [=](TextStyle& t) { t.background = on; }); });
    m_background = new ColorButton("Background colour");
    connect(m_background, &ColorButton::colorPicked, this, [this](const QColor& c) { editText("Background colour", [=](TextStyle& t) { t.backgroundColor = c; t.background = true; }); });
    extra->addWidget(m_shadow);
    extra->addSpacing(10);
    extra->addWidget(m_hasBackground);
    extra->addStretch();
    extra->addWidget(m_background);
    l->addLayout(extra);

    const auto withColour = [&](SliderRow* slider, ColorButton* colour) {
        auto* line = new QHBoxLayout;
        line->setSpacing(4);
        line->addWidget(slider, 1);
        line->addWidget(colour);
        l->addLayout(line);
    };
    m_outline = bind(new SliderRow("Outline", {0, 100, 1, 0, 0, "%"}), "Outline", [](Clip& c, double v) { c.text.outline = v / 100 * kMaxOutline; });
    m_outline->setObjectName("textOutline");
    m_outlineColor = new ColorButton("Outline colour");
    connect(m_outlineColor, &ColorButton::colorPicked, this, [this](const QColor& c) { editText("Outline colour", [=](TextStyle& t) { t.outlineColor = c; if (t.outline <= 0) t.outline = 0.07; }); });
    withColour(m_outline, m_outlineColor);
    m_glow = bind(new SliderRow("Glow", {0, 100, 1, 0, 0, "%"}), "Glow", [](Clip& c, double v) { c.text.glow = v / 100; });
    m_glow->setObjectName("textGlow");
    m_glowColor = new ColorButton("Glow colour");
    connect(m_glowColor, &ColorButton::colorPicked, this, [this](const QColor& c) { editText("Glow colour", [=](TextStyle& t) { t.glowColor = c; if (t.glow <= 0) t.glow = 0.6; }); });
    withColour(m_glow, m_glowColor);

    auto* motion = new QHBoxLayout;
    motion->setSpacing(4);
    auto* ml = new QLabel("Animation");
    ml->setObjectName("dim");
    ml->setFixedWidth(68);
    motion->addWidget(ml);
    m_motion = new CalmComboBox;
    m_motion->setObjectName("textMotion");
    m_motion->setAccessibleName("Animation");
    for (const auto& [kind, name] : {std::pair{TextMotion::None, "None"}, {TextMotion::Pop, "Pop in"}, {TextMotion::Highlight, "Highlight words"}, {TextMotion::Box, "Box behind words"},
                                     {TextMotion::Fill, "Karaoke"}, {TextMotion::Reveal, "Word after word"}, {TextMotion::OneWord, "One word at a time"}, {TextMotion::Type, "Typewriter"}})
        m_motion->addItem(name, int(kind));
    m_motion->setMinimumWidth(60);
    m_motion->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    connect(m_motion, &QComboBox::activated, this, [this](int row) { editText("Text animation", [&](TextStyle& t) { t.motion = TextMotion(m_motion->itemData(row).toInt()); }); });
    motion->addWidget(m_motion, 1);
    m_accent = new ColorButton("Colour of the current word");
    connect(m_accent, &ColorButton::colorPicked, this, [this](const QColor& c) { editText("Word colour", [=](TextStyle& t) { t.accentColor = c; }); });
    motion->addWidget(m_accent);
    l->addLayout(motion);
    m_capitals = new QCheckBox("Capital letters");
    connect(m_capitals, &QCheckBox::clicked, this, [this](bool on) { editText("Capital letters", [=](TextStyle& t) { t.capitals = on; }); });
    l->addWidget(m_capitals);
    m_matchCaptions = new QPushButton("Apply to all captions");
    m_matchCaptions->setObjectName("matchCaptions");
    m_matchCaptions->setToolTip("Give every caption this style, size and position. Their words stay.");
    connect(m_matchCaptions, &QPushButton::clicked, this, [this] {
        if (const auto* c = m_c->selectedClip()) m_c->session.edit("Apply to all captions", [id = c->id](Project& p) { return ops::matchCaptions(p, id); });
    });
    l->addWidget(m_matchCaptions);
}

void Inspector::buildTransform()
{
    auto* l = section("Position and size", &m_transformBox);
    // With keyframes, what is set belongs to the moment at the playhead.
    const auto bind = [this](SliderRow* row, const QString& label, void (*set)(Clip&, double)) {
        connect(row, &SliderRow::valueEdited, this, [this, label, set](double v) { editPose(label, [&](Clip& c) { set(c, v); }, true); });
        connect(row, &SliderRow::editingFinished, this, [this] { m_c->session.sealMerge(); });
        return row;
    };
    m_scale = bind(new SliderRow("Scale", {5, 400, 1, 100, 0, "%"}), "Scale", [](Clip& c, double v) { c.scale = v / 100; });
    m_x = bind(new SliderRow("X", {-100, 100, 0.5, 0, 1, "%"}), "Position X", [](Clip& c, double v) { c.posX = v / 100; });
    m_y = bind(new SliderRow("Y", {-100, 100, 0.5, 0, 1, "%"}), "Position Y", [](Clip& c, double v) { c.posY = v / 100; });
    m_rotation = bind(new SliderRow("Rotation", {-180, 180, 1, 0, 0, QString::fromUtf8("°")}), "Rotation", [](Clip& c, double v) { c.rotation = v; });
    m_opacity = bind(new SliderRow("Opacity", {0, 100, 1, 100, 0, "%"}), "Opacity", [](Clip& c, double v) { c.opacity = v / 100; });
    for (auto* r : {m_scale, m_x, m_y, m_rotation, m_opacity}) l->addWidget(r);
    auto* row = new QHBoxLayout;
    m_fit = new QPushButton("Fit");
    m_fit->setToolTip("Show the whole picture inside the canvas");
    m_fill = new QPushButton("Fill");
    m_fill->setToolTip("Cover the whole canvas, cropping what does not fit");
    auto* reset = new QPushButton("Reset");
    reset->setToolTip("Back to the original position, size, rotation and opacity");
    connect(m_fit, &QPushButton::clicked, this, [this] { setScaleTo(false); });
    connect(m_fill, &QPushButton::clicked, this, [this] { setScaleTo(true); });
    connect(reset, &QPushButton::clicked, this, [this] {
        editPose("Reset transform", [](Clip& c) { c.posX = c.posY = c.rotation = 0; c.scale = c.opacity = 1; });
    });
    for (auto* b : {m_fit, m_fill, reset}) row->addWidget(b, 1);
    l->addLayout(row);

    auto* keys = new QHBoxLayout;
    keys->setSpacing(2);
    auto* name = new QLabel("Keyframes");
    name->setObjectName("dim");
    name->setFixedWidth(68);
    keys->addWidget(name);
    keys->addWidget(actionButton(m_c->actions.previousKeyframe));
    m_keyframe = iconButton("keyframe", m_c->actions.keyframe->toolTip());
    m_keyframe->setObjectName("keyframe");
    connect(m_keyframe, &QToolButton::clicked, m_c->actions.keyframe, &QAction::trigger);
    keys->addWidget(m_keyframe);
    keys->addWidget(actionButton(m_c->actions.nextKeyframe));
    keys->addStretch();
    m_clearKeyframes = new QPushButton("Remove all");
    m_clearKeyframes->setObjectName("clearKeyframes");
    m_clearKeyframes->setToolTip("Stop the movement and keep the clip as it looks now");
    connect(m_clearKeyframes, &QPushButton::clicked, this, [this] { editClip("Remove keyframes", [t = m_c->playhead()](Clip& c) { c = posedAt(c, t); }); });
    keys->addWidget(m_clearKeyframes);
    l->addLayout(keys);
    m_smooth = new QCheckBox("Smooth movement");
    m_smooth->setObjectName("smoothKeyframes");
    m_smooth->setToolTip("Start and stop gently at each keyframe instead of moving at an even pace");
    connect(m_smooth, &QCheckBox::clicked, this, [this](bool on) { editClip("Smooth movement", [=](Clip& c) { for (auto& k : c.keyframes) k.smooth = on; }); });
    l->addWidget(m_smooth);
    m_keyframeHint = new QLabel("To animate the clip, press the diamond, move the playhead, and change the position, size, rotation or opacity.");
    m_keyframeHint->setObjectName("dim");
    m_keyframeHint->setWordWrap(true);
    l->addWidget(m_keyframeHint);
}

void Inspector::editPose(const QString& label, const std::function<void(Clip&)>& fn, bool merge)
{
    const auto* clip = m_c->selectedClip();
    if (clip && !clip->keyframes.isEmpty()) m_c->engine.pause();
    editClip(label, [&, t = m_c->playhead(), fps = m_c->session.project().fps](Clip& c) {
        Clip pose = posedAt(c, t);
        fn(pose);
        setPoseAt(c, pose, t, fps);
    }, merge);
}

void Inspector::refreshPose()
{
    const auto* clip = m_c->selectedClip();
    if (!clip) return;
    const Clip c = posedAt(*clip, m_c->playhead());
    m_scale->setValue(c.scale * 100);
    m_x->setValue(c.posX * 100);
    m_y->setValue(c.posY * 100);
    m_rotation->setValue(c.rotation);
    m_opacity->setValue(c.opacity * 100);
    m_keyframe->setIcon(keyframeAt(*clip, m_c->playhead(), m_c->session.project().fps) >= 0 ? theme::icon("keyframe-on", theme::kAccent) : theme::icon("keyframe"));
}

void Inspector::setScaleTo(bool fill)
{
    editPose(fill ? "Fill canvas" : "Fit canvas", [&, p = m_c->session.snapshot()](Clip& c) { fitToCanvas(*p, c, fill); });
}

void Inspector::buildSpeed()
{
    auto* l = section("Speed", &m_speedBox);
    m_speed = new SliderRow("Speed", {kMinSpeed, kMaxSpeed, 0.05, 1, 2, QString::fromUtf8("×")});
    m_speed->setObjectName("clipSpeed");
    m_speed->setToolTip("Above 1 is faster, below 1 is slow motion. Voices keep their pitch.");
    connect(m_speed, &SliderRow::valueEdited, this, [this](double v) {
        const auto* c = m_c->selectedClip();
        if (!c) return;
        // Always from where the slider began, or rounding to frames would add up along the way.
        if (m_c->session.snapshot() != m_speedLast) m_speedBase = m_c->session.snapshot();
        m_c->session.edit("Clip speed", [&, id = c->id](Project& p) {
            Project next = *m_speedBase;
            if (!ops::setSpeed(next, id, v) && next == p) return false;
            p = std::move(next);
            return true;
        }, "speed" + c->id);
        m_speedLast = m_c->session.snapshot();
    });
    connect(m_speed, &SliderRow::editingFinished, this, [this] {
        m_c->session.sealMerge();
        m_speedBase.reset();
        m_speedLast.reset();
    });
    l->addWidget(m_speed);
    auto* row = new QHBoxLayout;
    row->setSpacing(4);
    for (const double s : {0.25, 0.5, 1.0, 1.5, 2.0, 4.0}) {
        auto* b = new QPushButton(QStringLiteral("%1×").arg(s));
        b->setMinimumWidth(30);
        b->setStyleSheet("padding-left: 2px; padding-right: 2px;");
        connect(b, &QPushButton::clicked, this, [this, s] { m_c->setSpeed(s); });
        row->addWidget(b, 1);
    }
    l->addLayout(row);
}

void Inspector::buildCrop()
{
    auto* l = section("Crop", &m_cropBox);
    static constexpr std::tuple<const char*, double Clip::*, double Clip::*> kSides[] = {
        {"Left", &Clip::cropLeft, &Clip::cropRight}, {"Top", &Clip::cropTop, &Clip::cropBottom}, {"Right", &Clip::cropRight, &Clip::cropLeft}, {"Bottom", &Clip::cropBottom, &Clip::cropTop}};
    for (int i = 0; i < 4; ++i) {
        const auto [name, side, opposite] = kSides[i];
        m_crop[i] = bind(new SliderRow(name, {0, 90, 0.5, 0, 1, "%"}), QStringLiteral("Crop %1").arg(QString::fromLatin1(name).toLower()),
                         [side, opposite](Clip& c, double v) { c.*side = std::clamp(v / 100, 0.0, kMaxCrop - c.*opposite); });
        m_crop[i]->setObjectName(QStringLiteral("crop") + name);
        l->addWidget(m_crop[i]);
    }
    auto* hint = new QLabel("Press Fill above to make what is left cover the canvas.");
    hint->setObjectName("dim");
    hint->setWordWrap(true);
    l->addWidget(hint);
    auto* reset = new QPushButton("Reset");
    reset->setToolTip("Show the whole picture again");
    connect(reset, &QPushButton::clicked, this, [this] { editClip("Reset crop", [](Clip& c) { c.cropLeft = c.cropTop = c.cropRight = c.cropBottom = 0; }); });
    l->addWidget(reset);
}

void Inspector::buildKey()
{
    auto* l = section("Green screen", &m_keyBox);
    m_key = new QCheckBox("Remove a background colour");
    m_key->setObjectName("keyOn");
    m_key->setToolTip("Makes one colour transparent, so that what lies on the tracks below shows through");
    connect(m_key, &QCheckBox::clicked, m_c, &Controller::setKeyOn);
    l->addWidget(m_key);
    m_keyDetails = new QWidget;
    auto* d = new QVBoxLayout(m_keyDetails);
    d->setContentsMargins(0, 0, 0, 0);
    d->setSpacing(7);
    auto* row = new QHBoxLayout;
    row->setSpacing(4);
    auto* name = new QLabel("Colour");
    name->setObjectName("dim");
    name->setFixedWidth(68);
    row->addWidget(name);
    m_keyColor = new ColorButton("Background colour to remove");
    connect(m_keyColor, &ColorButton::colorPicked, this, [this](const QColor& colour) { editClip("Screen colour", [=](Clip& c) { c.key.color = QColor::fromRgb(colour.rgb()); }); });
    row->addWidget(m_keyColor);
    m_keyPick = iconButton("pipette", "Pick the colour with a click in the preview");
    m_keyPick->setObjectName("keyPick");
    m_keyPick->setCheckable(true);
    connect(m_keyPick, &QToolButton::clicked, m_c, &Controller::setPicking);
    connect(m_c, &Controller::pickingChanged, m_keyPick, &QToolButton::setChecked);
    row->addWidget(m_keyPick);
    row->addStretch();
    d->addLayout(row);
    m_keyRange = bind(new SliderRow("Range", {0, 100, 1, ChromaKey().range * 100, 0, "%"}), "Screen range", [](Clip& c, double v) { c.key.range = v / 100; });
    m_keyRange->setObjectName("keyRange");
    m_keyRange->setToolTip("Raise it if some of the background is left, lower it if parts of the subject disappear");
    m_keySoftness = bind(new SliderRow("Softness", {0, 100, 1, ChromaKey().softness * 100, 0, "%"}), "Screen softness", [](Clip& c, double v) { c.key.softness = v / 100; });
    m_keySoftness->setToolTip("Soft edges keep hair and motion blur; hard ones hide leftovers");
    m_keySpill = bind(new SliderRow("Clean up", {0, 100, 1, ChromaKey().spill * 100, 0, "%"}), "Screen clean-up", [](Clip& c, double v) { c.key.spill = v / 100; });
    m_keySpill->setToolTip("Takes the light of the screen off skin, hair and edges");
    for (auto* r : {m_keyRange, m_keySoftness, m_keySpill}) d->addWidget(r);
    l->addWidget(m_keyDetails);
}

void Inspector::buildAdjust()
{
    auto* l = section("Colour", &m_adjustBox);
    auto* row = new QHBoxLayout;
    row->setSpacing(4);
    auto* name = new QLabel("Filter");
    name->setObjectName("dim");
    name->setFixedWidth(68);
    row->addWidget(name);
    m_filter = new CalmComboBox;
    m_filter->setObjectName("filterType");
    m_filter->setAccessibleName("Filter");
    m_filter->setMaxVisibleItems(18);
    m_filter->setMinimumWidth(60);
    m_filter->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    connect(m_filter, &QComboBox::activated, this, [this](int row) {
        const auto value = m_filter->itemData(row);
        if (value.isNull()) {
            if (const auto* c = m_c->selectedClip()) refreshFilter(*c); // in case nothing is chosen
            m_c->chooseFilterFile();
        } else if (const auto* c = m_c->selectedClip()) m_c->setFilter({c->id}, value.toString());
    });
    row->addWidget(m_filter, 1);
    l->addLayout(row);
    m_filterAmount = bind(new SliderRow("Strength", {0, 100, 1, 100, 0, "%"}), "Filter strength", [](Clip& c, double v) { c.filterAmount = v / 100; });
    m_filterAmount->setObjectName("filterAmount");
    l->addWidget(m_filterAmount);
    m_brightness = bind(new SliderRow("Brightness", {-100, 100, 1, 0}), "Brightness", [](Clip& c, double v) { c.brightness = v / 100; });
    m_contrast = bind(new SliderRow("Contrast", {-100, 100, 1, 0}), "Contrast", [](Clip& c, double v) { c.contrast = v / 100; });
    m_saturation = bind(new SliderRow("Saturation", {-100, 100, 1, 0}), "Saturation", [](Clip& c, double v) { c.saturation = v / 100; });
    for (auto* r : {m_brightness, m_contrast, m_saturation}) l->addWidget(r);
}

void Inspector::refreshFilter(const Clip& c)
{
    // Built again each time, because files come and go.
    const QSignalBlocker block(m_filter);
    m_filter->clear();
    m_filter->addItem("None", QString());
    QString category;
    for (const auto& info : filterInfos()) {
        if (std::exchange(category, info.category) != info.category) m_filter->insertSeparator(m_filter->count());
        m_filter->addItem(info.name, info.id);
    }
    m_filter->insertSeparator(m_filter->count());
    auto files = Controller::recentFilterFiles();
    if (isFilterFile(c.filter) && !files.contains(c.filter)) files.prepend(c.filter);
    for (const auto& f : files) m_filter->addItem(filterName(f), f);
    m_filter->addItem(QString::fromUtf8("Import LUT…"));
    m_filter->setCurrentIndex(std::max(0, m_filter->findData(c.filter)));
    m_filterAmount->setVisible(!c.filter.isEmpty());
    m_filterAmount->setValue(c.filterAmount * 100);
}

void Inspector::buildEffects()
{
    auto* l = section("Effect", &m_effectBox);
    m_effect = new CalmComboBox;
    m_effect->setObjectName("effectType");
    m_effect->setAccessibleName("Effect");
    QString category;
    for (const auto& info : effectInfos()) {
        if (!category.isEmpty() && info.category != category) m_effect->insertSeparator(m_effect->count());
        category = info.category;
        m_effect->addItem(info.name, int(info.type));
    }
    connect(m_effect, &QComboBox::activated, this, [this](int row) { m_c->setEffectType(m_c->session.selectedEffect(), EffectType(m_effect->itemData(row).toInt())); });
    l->addWidget(m_effect);
    m_effectAmount = new SliderRow("Strength", {0, 100, 1, 100, 0, "%"});
    m_effectAmount->setObjectName("effectAmount");
    connect(m_effectAmount, &SliderRow::valueEdited, this, [this](double v) {
        const QString id = m_c->session.selectedEffect();
        m_c->session.edit("Effect strength", [&](Project& p) { return ops::setEffectAmount(p, id, v / 100); }, "ea" + id);
    });
    m_effectDuration = new SliderRow("Length", {0.1, 60, 0.1, double(ops::kDefaultEffect) / kSecond, 1, " s"});
    m_effectDuration->setObjectName("effectLength");
    connect(m_effectDuration, &SliderRow::valueEdited, this, [this](double v) {
        const QString id = m_c->session.selectedEffect();
        const TimeUs end = m_c->session.project().block(id).start + micros(v);
        m_c->session.edit("Effect length", [&](Project& p) { return ops::trimBlock(p, id, ops::Edge::End, end); }, "el" + id);
    });
    for (auto* row : {m_effectAmount, m_effectDuration}) {
        connect(row, &SliderRow::editingFinished, this, [this] { m_c->session.sealMerge(); });
        l->addWidget(row);
    }
    auto* hint = new QLabel("Drag the block on the timeline to move it, and its edges to change how long it lasts.");
    hint->setObjectName("dim");
    hint->setWordWrap(true);
    l->addWidget(hint);
    auto* remove = new QPushButton("Remove effect");
    connect(remove, &QPushButton::clicked, m_c->actions.remove, &QAction::trigger);
    l->addWidget(remove);
}

void Inspector::refreshEffect(const Block& b)
{
    const auto& p = m_c->session.project();
    const auto* info = effectInfo(b.effect->type);
    if (!info) return;
    m_effectBox->setEnabled(!p.tracks[p.trackIndexOfClip(b.clip->id)].locked);
    m_effect->setCurrentIndex(m_effect->findData(int(info->type)));
    m_effectAmount->setMeaning(info->amountName, info->amount * 100);
    m_effectAmount->setValue(b.effect->amount * 100);
    m_effectDuration->setValue(seconds(b.duration));
}

void Inspector::buildAudio()
{
    auto* l = section("Audio", &m_audioBox);
    m_volume = bind(new SliderRow("Volume", {0, kMaxVolume * 100, 1, 100, 0, "%"}), "Volume", [](Clip& c, double v) { c.volume = v / 100; });
    m_fadeIn = bind(new SliderRow("Fade in", {0, 10, 0.1, 0, 1, " s"}), "Fade in", [](Clip& c, double v) { c.fadeIn = std::clamp<TimeUs>(micros(v), 0, c.duration - std::min(c.fadeOut, c.duration)); });
    m_fadeOut = bind(new SliderRow("Fade out", {0, 10, 0.1, 0, 1, " s"}), "Fade out", [](Clip& c, double v) { c.fadeOut = std::clamp<TimeUs>(micros(v), 0, c.duration - std::min(c.fadeIn, c.duration)); });
    m_balance = bind(new SliderRow("Balance", {-100, 100, 1, 0}), "Balance", [](Clip& c, double v) { c.balance = v / 100; });
    m_balance->setToolTip("Left to right");
    m_denoise = bind(new SliderRow("Denoise", {0, 100, 1, 0, 0, "%"}), "Reduce noise", [](Clip& c, double v) { c.denoise = v / 100; });
    m_denoise->setObjectName("audioDenoise");
    m_denoise->setToolTip("Takes out steady background noise such as hiss, fans and hum. Start at about 50%; too much can make voices sound thin.");
    for (auto* r : {m_volume, m_fadeIn, m_fadeOut, m_balance, m_denoise}) l->addWidget(r);
    m_mute = new QCheckBox("Mute this clip");
    connect(m_mute, &QCheckBox::clicked, this, [this](bool on) { editClip(on ? "Mute clip" : "Unmute clip", [=](Clip& c) { c.muted = on; }); });
    l->addWidget(m_mute);
    m_duck = new QCheckBox("Lower under other sound");
    m_duck->setToolTip("For background music: turns this clip down while speech or other clips can be heard");
    connect(m_duck, &QCheckBox::clicked, this, [this](bool on) { editClip("Lower under other sound", [=](Clip& c) { c.duck = on; }); });
    l->addWidget(m_duck);
    auto* tone = new QLabel("Equalizer");
    tone->setObjectName("sectionTitle");
    tone->setContentsMargins(0, 6, 0, 0);
    l->addWidget(tone);
    m_bass = bind(new SliderRow("Bass", {-12, 12, 0.5, 0, 1, " dB"}), "Bass", [](Clip& c, double v) { c.bass = v; });
    m_voice = bind(new SliderRow("Voice", {-12, 12, 0.5, 0, 1, " dB"}), "Voice", [](Clip& c, double v) { c.voice = v; });
    m_voice->setToolTip("Raise it to make speech clearer, lower it to keep music out of the way of speech");
    m_treble = bind(new SliderRow("Treble", {-12, 12, 0.5, 0, 1, " dB"}), "Treble", [](Clip& c, double v) { c.treble = v; });
    for (auto* r : {m_bass, m_voice, m_treble}) l->addWidget(r);
    auto* row = new QHBoxLayout;
    auto* normalize = new QPushButton("Normalize");
    normalize->setToolTip(m_c->actions.normalize->toolTip());
    connect(normalize, &QPushButton::clicked, m_c->actions.normalize, &QAction::trigger);
    auto* reset = new QPushButton("Reset");
    reset->setToolTip("Back to the original sound");
    connect(reset, &QPushButton::clicked, this, [this] {
        editClip("Reset audio", [](Clip& c) {
            c.volume = 1;
            c.fadeIn = c.fadeOut = 0;
            c.balance = c.bass = c.voice = c.treble = c.denoise = 0;
            c.muted = c.duck = false;
        });
    });
    for (auto* b : {normalize, reset}) row->addWidget(b, 1);
    l->addLayout(row);
}

void Inspector::buildTransition()
{
    auto* l = section("Transition", &m_transitionBox);
    m_transition = new CalmComboBox;
    m_transition->setAccessibleName("Transition");
    m_transition->setMaxVisibleItems(18);
    m_transition->addItem(transitionName(TransitionType::None), int(TransitionType::None));
    for (const auto& group : transitionGroups()) {
        m_transition->insertSeparator(m_transition->count());
        for (const auto type : group.types) m_transition->addItem(transitionName(type), int(type));
    }
    connect(m_transition, &QComboBox::activated, this, [this](int row) {
        const auto type = TransitionType(m_transition->itemData(row).toInt());
        if (const auto* tr = currentTransition()) m_c->session.edit("Transition", [&, id = tr->id](Project& p) { return ops::setTransitionType(p, id, type); });
        else if (const auto* c = m_c->selectedClip(); c && type != TransitionType::None)
            m_c->session.edit("Transition", [&, id = c->id](Project& p) { return !ops::addTransitionAtCut(p, id, type).isEmpty(); });
    });
    l->addWidget(m_transition);
    m_transitionDuration = new SliderRow("Length", {0.1, 5, 0.1, 0.5, 1, " s"});
    connect(m_transitionDuration, &SliderRow::valueEdited, this, [this](double v) {
        const Clip* c = nullptr;
        if (const auto* tr = currentTransition(&c))
            m_c->session.edit("Transition length", [&, id = tr->id, end = c->start + tr->offset + micros(v)](Project& p) { return ops::trimBlock(p, id, ops::Edge::End, end); }, "tl" + tr->id);
    });
    connect(m_transitionDuration, &SliderRow::editingFinished, this, [this] { m_c->session.sealMerge(); });
    l->addWidget(m_transitionDuration);
    m_cutBox = new QWidget;
    auto* cutRow = new QHBoxLayout(m_cutBox);
    cutRow->setContentsMargins(0, 0, 0, 0);
    const std::tuple<const char*, const char*, double> places[] = {{"Before cut", "End exactly on the cut", 1.0}, {"Centred", "Half before and half after the cut", 0.5}, {"After cut", "Start exactly on the cut", 0.0}};
    for (const auto& [name, tip, part] : places) {
        auto* b = new QPushButton(name);
        b->setToolTip(tip);
        connect(b, &QPushButton::clicked, this, [this, part] { alignToCut(part); });
        cutRow->addWidget(b, 1);
    }
    l->addWidget(m_cutBox);
    m_transitionHint = new QLabel;
    m_transitionHint->setObjectName("dim");
    m_transitionHint->setWordWrap(true);
    l->addWidget(m_transitionHint);
    m_transitionRemove = new QPushButton("Remove transition");
    connect(m_transitionRemove, &QPushButton::clicked, m_c->actions.remove, &QAction::trigger);
    l->addWidget(m_transitionRemove);
}

const Transition* Inspector::currentTransition(const Clip** carrier) const
{
    if (const auto* tr = m_c->session.project().transition(m_c->session.selectedTransition(), carrier)) return tr;
    const auto* c = m_c->selectedClip();
    if (carrier) *carrier = c;
    return c ? ops::cutTransition(*c) : nullptr;
}

void Inspector::alignToCut(double part)
{
    const Clip* c = nullptr;
    if (const auto* tr = currentTransition(&c))
        m_c->session.edit("Move transition", [&, id = tr->id, start = c->start - TimeUs(double(tr->duration) * part)](Project& p) { return ops::moveBlock(p, id, start); });
}

void Inspector::refreshTransition(const Clip& c, const Transition* tr)
{
    const auto& p = m_c->session.project();
    const auto& track = p.tracks[p.trackIndexOfClip(c.id)];
    m_transition->setCurrentIndex(m_transition->findData(int(tr ? tr->type : TransitionType::None)));
    m_transitionDuration->setVisible(tr);
    m_transitionHint->setVisible(tr);
    m_transitionRemove->setVisible(!m_c->session.selectedTransition().isEmpty());
    m_transitionBox->setEnabled(!track.locked);
    m_cutBox->setVisible(false);
    if (!tr) return;
    m_transitionDuration->setValue(seconds(tr->duration));
    int index = 0;
    while (track.clips[index].id != c.id) ++index;
    const auto sides = ops::transitionSides(track, index, *tr);
    m_cutBox->setVisible(sides.from && sides.to == &c && sides.from != &c);
    // These only decide which picture shows where, so between two identical pictures nothing can be seen.
    static const QSet<TransitionType> needsTwo{TransitionType::Dissolve, TransitionType::WipeLeft, TransitionType::WipeRight, TransitionType::WipeUp, TransitionType::WipeDown,
                                               TransitionType::WipeDiagonal, TransitionType::Clock, TransitionType::Blinds, TransitionType::Split, TransitionType::Iris,
                                               TransitionType::Diamond, TransitionType::Checker};
    if (sides.from == sides.to)
        m_transitionHint->setText(needsTwo.contains(tr->type)
                                      ? QStringLiteral("<span style='color:#f2c14e'>%1 cannot be seen in the middle of a clip, because both sides show the same picture.</span> "
                                                       "Move it to a cut, or pick a kind that works here, such as Glitch, Flash, Blur or Spin.").arg(transitionName(tr->type))
                                      : QStringLiteral("Plays as an effect inside %1.").arg(p.clipLabel(c).toHtmlEscaped()));
    else if (sides.from && sides.to) m_transitionHint->setText(QStringLiteral("From %1 to %2.").arg(p.clipLabel(*sides.from), p.clipLabel(*sides.to)).toHtmlEscaped());
    else m_transitionHint->setText(sides.from ? "The clip ends with it." : "The clip starts with it.");
}

void Inspector::focusText()
{
    m_text->setFocus();
    m_text->selectAll();
}

void Inspector::refresh()
{
    const auto& p = m_c->session.project();
    const auto count = m_c->session.selection().size();
    const auto* c = m_c->selectedClip();
    const auto setTitle = [this](const QString& title, const QString& subtitle) {
        m_title->setText(title);
        m_title->setToolTip(title);
        m_subtitle->setText(subtitle);
    };
    const Clip* carrier = nullptr;
    if (const auto* tr = p.transition(m_c->session.selectedTransition(), &carrier)) {
        for (auto* w : {m_projectBox, m_textBox, m_transformBox, m_speedBox, m_cropBox, m_keyBox, m_adjustBox, m_audioBox, m_effectBox}) w->setVisible(false);
        m_transitionBox->setVisible(true);
        m_subtitle->setWordWrap(false);
        setTitle(transitionName(tr->type), QStringLiteral("Transition on %1, at %2").arg(p.trackLabel(p.trackIndexOfClip(carrier->id)), formatTimecode(carrier->start + tr->offset, p.fps)));
        refreshTransition(*carrier, tr);
        return;
    }
    const auto block = p.block(m_c->session.selectedBlock());
    m_effectBox->setVisible(block.effect);
    if (block.effect) {
        for (auto* w : {m_projectBox, m_textBox, m_transformBox, m_speedBox, m_cropBox, m_keyBox, m_adjustBox, m_audioBox, m_transitionBox}) w->setVisible(false);
        m_subtitle->setWordWrap(false);
        setTitle(effectInfo(block.effect->type)->name, QStringLiteral("Effect on %1, at %2").arg(p.trackLabel(p.trackIndexOfClip(block.clip->id)), formatTimecode(block.start, p.fps)));
        refreshEffect(block);
        return;
    }
    const bool visual = c && clipHasVideo(p, *c) && p.tracks[p.trackIndexOfClip(c->id)].kind == TrackKind::Video;
    const bool text = c && c->type == ClipType::Text;
    m_projectBox->setVisible(count == 0);
    m_textBox->setVisible(text);
    m_transformBox->setVisible(visual);
    m_transitionBox->setVisible(visual);
    m_adjustBox->setVisible(visual && !text);
    m_cropBox->setVisible(visual && !text);
    m_keyBox->setVisible(visual && !text);
    m_audioBox->setVisible(c && clipHasAudio(p, *c));
    m_speedBox->setVisible(c && m_c->hasSpeed(*c));

    if (count == 0) {
        setTitle(p.name, "Select a clip to edit it");
        const QSignalBlocker a(m_width), b(m_height);
        m_width->setValue(p.width);
        m_height->setValue(p.height);
        for (int i = 0; i < int(std::size(kRates)); ++i)
            if (kRates[i] == p.fps) m_fps->setCurrentIndex(i);
        int clips = 0;
        for (const auto& t : p.tracks) clips += int(t.clips.size());
        m_projectInfo->setText(QStringLiteral("%1 clips on %2 tracks, %3 long").arg(clips).arg(p.tracks.size()).arg(formatDuration(p.duration())));
        return;
    }
    if (!c) {
        setTitle(QStringLiteral("%1 clips selected").arg(count), "Move, copy or delete them together, or select one clip to edit its properties.");
        m_subtitle->setWordWrap(true);
        return;
    }
    m_subtitle->setWordWrap(false);
    const int ti = p.trackIndexOfClip(c->id);
    const bool locked = p.tracks[ti].locked;
    setTitle(p.clipLabel(*c), QStringLiteral("%1 on %2, %3 s%4").arg(isCaption(*c) ? "Caption" : text ? "Text" : visual ? "Clip" : "Audio", p.trackLabel(ti)).arg(seconds(c->duration), 0, 'f', 2)
                                  .arg(locked ? ", track locked" : ""));
    for (auto* w : {m_textBox, m_transformBox, m_speedBox, m_cropBox, m_keyBox, m_adjustBox, m_audioBox, m_transitionBox}) w->setEnabled(!locked);

    if (text) {
        const auto& t = c->text;
        const QSignalBlocker a(m_text), b(m_font);
        if (m_text->toPlainText() != t.text) m_text->setPlainText(t.text); // resetting would move the cursor while typing
        if (m_font->currentFont().family() != t.family) m_font->setCurrentFont(QFont(t.family));
        m_size->setValue(t.size);
        m_bold->setChecked(t.weight > 0 ? t.weight >= QFont::DemiBold : t.bold);
        m_italic->setChecked(t.italic);
        m_align[std::clamp(t.align, 0, 2)]->setChecked(true);
        m_color->setColor(t.color);
        m_background->setColor(t.backgroundColor);
        m_shadow->setChecked(t.shadow);
        m_hasBackground->setChecked(t.background);
        m_outline->setValue(t.outline / kMaxOutline * 100);
        m_outlineColor->setColor(t.outlineColor);
        m_glow->setValue(t.glow * 100);
        m_glowColor->setColor(t.glowColor);
        m_capitals->setChecked(t.capitals);
        m_motion->setCurrentIndex(m_motion->findData(int(t.motion)));
        m_accent->setColor(t.accentColor);
        m_accent->setVisible(t.motion == TextMotion::Highlight || t.motion == TextMotion::Box || t.motion == TextMotion::Fill);
        qsizetype captions = 0;
        for (const auto& track : p.tracks) captions += std::count_if(track.clips.cbegin(), track.clips.cend(), isCaption);
        m_matchCaptions->setVisible(isCaption(*c) && captions > 1);
    }
    m_fit->setVisible(!text);
    m_fill->setVisible(!text);
    refreshPose();
    m_keyframeHint->setVisible(c->keyframes.isEmpty());
    m_clearKeyframes->setVisible(!c->keyframes.isEmpty());
    m_smooth->setVisible(c->keyframes.size() > 1);
    m_smooth->setChecked(std::all_of(c->keyframes.cbegin(), c->keyframes.cend(), [](const Keyframe& k) { return k.smooth; }));
    for (const auto& [row, value] : {std::pair{m_crop[0], c->cropLeft}, {m_crop[1], c->cropTop}, {m_crop[2], c->cropRight}, {m_crop[3], c->cropBottom}}) row->setValue(value * 100);
    if (visual && !text) refreshFilter(*c);
    m_key->setChecked(c->key.on);
    m_keyDetails->setVisible(c->key.on);
    m_keyColor->setColor(c->key.color);
    m_keyRange->setValue(c->key.range * 100);
    m_keySoftness->setValue(c->key.softness * 100);
    m_keySpill->setValue(c->key.spill * 100);
    m_brightness->setValue(c->brightness * 100);
    m_contrast->setValue(c->contrast * 100);
    m_saturation->setValue(c->saturation * 100);
    m_speed->setValue(c->speed);
    m_volume->setValue(c->volume * 100);
    m_fadeIn->setValue(seconds(c->fadeIn));
    m_fadeOut->setValue(seconds(c->fadeOut));
    m_balance->setValue(c->balance * 100);
    m_bass->setValue(c->bass);
    m_voice->setValue(c->voice);
    m_treble->setValue(c->treble);
    m_denoise->setValue(c->denoise * 100);
    m_mute->setChecked(c->muted);
    m_duck->setChecked(c->duck);
    if (visual) refreshTransition(*c, currentTransition());
}

} // namespace fw
