#pragma once

#include "preview/VoiceRecorder.h"

#include <QDialog>
#include <QTimer>

class QCheckBox;
class QLabel;
class QPushButton;

namespace fw {

class CalmComboBox;
class Controller;
class LevelMeter;

/// Records a voice while the video plays, and puts it on the timeline where it was spoken.
class VoiceDialog : public QDialog {
    Q_OBJECT
public:
    explicit VoiceDialog(Controller* c, QWidget* parent = nullptr);
    ~VoiceDialog() override;
    void reject() override;

    /// Where recordings are kept: they are the user's own files, not something to be cleaned up with the program's data.
    [[nodiscard]] static QString folder();

    inline static int countdown = 3; ///< seconds

private:
    enum class State { Ready, Countdown, Recording };
    void setState(State s);
    void press();
    void begin();
    void finish();
    void discard();
    void tick();

    Controller* m_c;
    VoiceRecorder m_recorder;
    State m_state = State::Ready;
    int m_left = 0;       ///< seconds until it starts
    TimeUs m_start = 0;   ///< on the timeline
    TimeUs m_began = 0;   ///< on AudioInput::clock()
    TimeUs m_offset = 0;  ///< what to add to AudioInput::clock() for the time on the timeline
    bool m_wasMuted = false;
    QTimer m_tick, m_second;
    CalmComboBox* m_device;
    LevelMeter* m_meter;
    QCheckBox* m_sound;
    QLabel* m_status;
    QPushButton *m_record, *m_cancel;
};

} // namespace fw
