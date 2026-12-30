#pragma once

#include "speech/SpeechRecognizer.h"

#include <QDialog>

class QCheckBox;
class QLabel;
class QProgressBar;
class QPushButton;

namespace fw {

class CalmComboBox;
class Controller;

/// Makes captions from what is said in the video.
class SpeechDialog : public QDialog {
    Q_OBJECT
public:
    explicit SpeechDialog(Controller* c, QWidget* parent = nullptr);
    void reject() override; ///< stops first if it is at work

private:
    void refresh();
    void begin();
    [[nodiscard]] const SpeechRecognizer::Model& model() const;

    Controller* m_c;
    SpeechRecognizer m_recognizer;
    CalmComboBox *m_model, *m_language;
    QCheckBox* m_replace;
    QLabel* m_status;
    QProgressBar* m_bar;
    QPushButton *m_start, *m_cancel;
};

} // namespace fw
