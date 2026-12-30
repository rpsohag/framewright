#pragma once

#include "core/Model.h"

#include <QFrame>
#include <functional>
#include <memory>

class QCheckBox;
class QFontComboBox;
class QLabel;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;
class QToolButton;
class QVBoxLayout;

namespace fw {

class CalmComboBox;
class ColorButton;
class Controller;
class SliderRow;

/// Right side: properties of the selected clip, or of the project when nothing is selected. Edits apply live.
class Inspector : public QFrame {
    Q_OBJECT
public:
    explicit Inspector(Controller* c, QWidget* parent = nullptr);
    void focusText();

protected:
    bool eventFilter(QObject* o, QEvent* e) override;

private:
    void refresh();
    [[nodiscard]] QVBoxLayout* section(const QString& title, QWidget** container);
    void buildProject();
    void buildText();
    void buildTransform();
    void buildSpeed();
    void buildCrop();
    void buildKey();
    void buildAdjust();
    void refreshFilter(const Clip& c);
    void buildEffects();
    void refreshEffect(const Block& b);
    void buildAudio();
    void buildTransition();
    /// Slider bound to one clip property.
    SliderRow* bind(SliderRow* row, const QString& label, std::function<void(Clip&, double)> set);
    void editClip(const QString& label, const std::function<void(Clip&)>& fn, bool merge = false);
    void editText(const QString& label, const std::function<void(TextStyle&)>& fn, bool merge = false);
    void setScaleTo(bool fill);
    /// Changes how the clip looks at the playhead: position, size, rotation and opacity.
    void editPose(const QString& label, const std::function<void(Clip&)>& fn, bool merge = false);
    void refreshPose();
    /// The transition being edited: the selected one, else the one on the cut before the selected clip. May be null.
    [[nodiscard]] const Transition* currentTransition(const Clip** carrier = nullptr) const;
    void refreshTransition(const Clip& c, const Transition* tr);
    void alignToCut(double part); ///< share of the transition that plays before the cut

    Controller* m_c;
    QVBoxLayout* m_body;
    QLabel *m_title, *m_subtitle;
    QWidget *m_projectBox, *m_textBox, *m_transformBox, *m_speedBox, *m_cropBox, *m_keyBox, *m_adjustBox, *m_audioBox, *m_transitionBox, *m_effectBox;

    QSpinBox *m_width, *m_height;
    CalmComboBox* m_fps;
    QLabel* m_projectInfo;

    QPlainTextEdit* m_text;
    QFontComboBox* m_font;
    SliderRow* m_size;
    QToolButton *m_bold, *m_italic, *m_align[3];
    ColorButton *m_color, *m_background;
    QCheckBox *m_shadow, *m_hasBackground, *m_capitals;
    SliderRow *m_outline, *m_glow;
    ColorButton *m_outlineColor, *m_glowColor, *m_accent;
    CalmComboBox* m_motion;
    QPushButton* m_matchCaptions;

    SliderRow *m_scale, *m_x, *m_y, *m_rotation, *m_opacity;
    QPushButton *m_fit, *m_fill;
    QToolButton* m_keyframe;
    QLabel* m_keyframeHint;
    QCheckBox* m_smooth;
    QPushButton* m_clearKeyframes;
    SliderRow* m_speed;
    std::shared_ptr<const Project> m_speedBase, m_speedLast; ///< before and after what the slider did so far
    SliderRow* m_crop[4]; ///< left, top, right, bottom
    QCheckBox* m_key;
    QWidget* m_keyDetails;
    ColorButton* m_keyColor;
    QToolButton* m_keyPick;
    SliderRow *m_keyRange, *m_keySoftness, *m_keySpill;
    CalmComboBox* m_filter;
    SliderRow* m_filterAmount;
    SliderRow *m_brightness, *m_contrast, *m_saturation;
    SliderRow *m_volume, *m_fadeIn, *m_fadeOut, *m_balance, *m_bass, *m_voice, *m_treble, *m_denoise;
    QCheckBox *m_mute, *m_duck;
    CalmComboBox* m_effect;
    SliderRow *m_effectAmount, *m_effectDuration;
    CalmComboBox* m_transition;
    SliderRow* m_transitionDuration;
    QLabel* m_transitionHint;
    QPushButton* m_transitionRemove;
    QWidget* m_cutBox;
};

} // namespace fw
