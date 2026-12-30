#include "ui/VoiceDialog.h"

#include "core/Log.h"
#include "preview/AudioInput.h"
#include "ui/Controller.h"
#include "ui/Theme.h"
#include "ui/Widgets.h"

#include <QCheckBox>
#include <QDateTime>
#include <QDir>
#include <QHBoxLayout>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>
#include <QVBoxLayout>
#include <cmath>

namespace fw {

/// How loud the microphone is, on a scale of decibels.
class LevelMeter : public QWidget {
public:
    LevelMeter()
    {
        setFixedHeight(8);
        setAccessibleName("Microphone level");
        setToolTip("Speak to test the microphone. The bar should reach the middle, but not turn red.");
    }
    void add(float level)
    {
        m_level = std::max(level, m_level * 0.85f); // falls slowly, so that it can be read
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0x30, 0x33, 0x3a));
        p.drawRoundedRect(rect(), 4, 4);
        const double share = std::clamp(1 + 20 * std::log10(double(std::max(m_level, 1e-5f))) / 60, 0.0, 1.0);
        if (share <= 0) return;
        p.setBrush(m_level > 0.97f ? QColor(0xff, 0x45, 0x45) : m_level > 0.7f ? QColor(0xf0, 0xb4, 0x3c) : QColor(0x4c, 0xc3, 0x8a));
        p.drawRoundedRect(QRectF(0, 0, std::max(8.0, width() * share), height()), 4, 4);
    }

private:
    float m_level = 0;
};

QString VoiceDialog::folder()
{
    if (qEnvironmentVariableIsSet("FRAMEWRIGHT_DATA_DIR")) return dataDirectory() + "/recordings";
    return QStandardPaths::writableLocation(QStandardPaths::MusicLocation) + "/Framewright";
}

VoiceDialog::VoiceDialog(Controller* c, QWidget* parent) : QDialog(parent), m_c(c)
{
    setObjectName("voiceDialog");
    setWindowTitle("Record voice-over");
    setFixedWidth(440);
    theme::styleWindow(this);
    auto* l = new QVBoxLayout(this);
    l->setContentsMargins(16, 14, 16, 14);
    l->setSpacing(10);
    auto* hint = new QLabel("The video plays from the playhead while you speak. When you stop, your voice is put on an audio track, in time with the picture.");
    hint->setObjectName("dim");
    hint->setWordWrap(true);
    l->addWidget(hint);
    m_device = new CalmComboBox;
    m_device->setAccessibleName("Microphone");
    for (const auto& d : AudioInput::devices()) m_device->addItem(d.name, d.id);
    if (const int last = m_device->findData(QSettings().value("voice/device")); last > 0) m_device->setCurrentIndex(last);
    l->addWidget(m_device);
    m_meter = new LevelMeter;
    l->addWidget(m_meter);
    m_sound = new QCheckBox("Play the sound of the video");
    m_sound->setToolTip("Use headphones, or the microphone will pick it up");
    m_sound->setChecked(QSettings().value("voice/sound", false).toBool());
    l->addWidget(m_sound);
    m_status = new QLabel;
    m_status->setObjectName("voiceStatus");
    m_status->setWordWrap(true);
    l->addWidget(m_status);
    auto* row = new QHBoxLayout;
    row->addStretch();
    m_cancel = new QPushButton;
    m_cancel->setObjectName("voiceCancel");
    m_cancel->setAutoDefault(false);
    row->addWidget(m_cancel);
    m_record = new QPushButton;
    m_record->setObjectName("primary");
    m_record->setDefault(true);
    row->addWidget(m_record);
    l->addLayout(row);

    connect(m_record, &QPushButton::clicked, this, &VoiceDialog::press);
    connect(m_cancel, &QPushButton::clicked, this, &VoiceDialog::discard);
    connect(m_device, &QComboBox::currentIndexChanged, this, [this] {
        QSettings().setValue("voice/device", m_device->currentData());
        setState(State::Ready);
        m_recorder.listen(m_device->currentData().toString());
    });
    connect(&m_recorder, &VoiceRecorder::failed, this, [this](const QString& message) {
        if (m_state == State::Recording) {
            emit m_c->notify(Controller::Level::Warning, message.toHtmlEscaped());
            finish(); // keeps what there is
            return;
        }
        setState(State::Ready);
        m_status->setText(message);
        m_record->setEnabled(false);
    });
    m_second.setInterval(1000);
    connect(&m_second, &QTimer::timeout, this, [this] {
        --m_left;
        if (m_left > 0) setState(State::Countdown);
        else begin();
    });
    m_tick.setInterval(40);
    connect(&m_tick, &QTimer::timeout, this, &VoiceDialog::tick);
    m_tick.start();
    setState(State::Ready);
    if (m_device->count() == 0) {
        m_device->addItem("No microphone found");
        m_device->setEnabled(false);
        m_record->setEnabled(false);
        m_status->setText("Connect a microphone and open this window again.");
    } else {
        m_recorder.listen(m_device->currentData().toString());
    }
}

VoiceDialog::~VoiceDialog() { m_recorder.stop(); }

void VoiceDialog::setState(State s)
{
    m_state = s;
    m_record->setEnabled(true);
    m_record->setText(s == State::Recording ? "Stop" : "Record");
    m_record->setEnabled(s != State::Countdown);
    m_cancel->setText(s == State::Recording ? "Discard" : "Cancel");
    m_device->setEnabled(s == State::Ready);
    m_sound->setEnabled(s == State::Ready);
    if (s == State::Ready) m_status->setText(QStringLiteral("Recordings are kept in %1").arg(QDir::toNativeSeparators(folder())));
    if (s == State::Countdown) m_status->setText(QStringLiteral("Starts in %1").arg(m_left));
}

void VoiceDialog::press()
{
    if (m_state == State::Recording) {
        finish();
        return;
    }
    QSettings().setValue("voice/sound", m_sound->isChecked());
    m_c->engine.pause();
    m_c->soundPlayer.stop();
    m_left = countdown;
    if (m_left <= 0) {
        begin();
        return;
    }
    setState(State::Countdown);
    m_second.start();
}

void VoiceDialog::begin()
{
    m_second.stop();
    const QString path = QStringLiteral("%1/Voice-over %2.wav").arg(folder(), QDateTime::currentDateTime().toString("yyyy-MM-dd HH-mm-ss-zzz"));
    if (const QString error = m_recorder.record(path); !error.isEmpty()) {
        setState(State::Ready);
        m_status->setText(error);
        return;
    }
    const auto& p = m_c->session.project();
    m_start = m_c->playhead();
    m_began = AudioInput::clock();
    m_offset = m_start - m_began;
    m_wasMuted = m_c->engine.isMuted();
    if (!m_sound->isChecked()) m_c->engine.setMuted(true);
    setState(State::Recording);
    if (m_start < p.duration() - frameDuration(p.fps)) m_c->engine.play(); // else there is nothing to watch, only to record
}

void VoiceDialog::tick()
{
    m_meter->add(m_recorder.takeLevel());
    if (m_state != State::Recording) return;
    const TimeUs now = AudioInput::clock();
    // Playing starts a moment after it is asked for. What counts is which picture was shown when something was said.
    if (const TimeUs at = m_c->playhead(); m_c->engine.isPlaying() && at > m_start + kSecond / 10 && now - m_began < 3 * kSecond) m_offset = at - now;
    m_status->setText(QStringLiteral("<span style='color:#ff4545'>●</span> Recording %1").arg(formatDuration(now - m_began)));
}

void VoiceDialog::finish()
{
    m_c->engine.pause();
    m_c->engine.setMuted(m_wasMuted);
    const auto take = m_recorder.finish();
    m_state = State::Ready;
    if (!take.path.isEmpty()) {
        const Rational fps = m_c->session.project().fps;
        const TimeUs heard = take.heard + m_offset;
        TimeUs start = roundToFrame(std::max(heard, m_start), fps);
        if (start < heard) start = roundToFrame(start + frameDuration(fps), fps);
        m_c->addRecording(take.path, start, start - heard);
    }
    accept();
}

void VoiceDialog::discard()
{
    m_second.stop();
    if (m_state == State::Recording) {
        m_c->engine.pause();
        m_c->engine.setMuted(m_wasMuted);
        m_recorder.discard();
    }
    m_state = State::Ready;
    QDialog::reject();
}

void VoiceDialog::reject()
{
    if (m_state == State::Recording) finish(); // Escape or closing the window should not lose what was said
    else discard();
}

} // namespace fw
