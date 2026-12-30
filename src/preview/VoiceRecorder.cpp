#include "preview/VoiceRecorder.h"

#include "core/Log.h"
#include "media/AudioDecoder.h"
#include "preview/AudioInput.h"

#include <QDataStream>
#include <QDir>
#include <QFileInfo>
#include <cmath>
#include <windows.h>
#include <objbase.h>

namespace fw {

VoiceRecorder::~VoiceRecorder()
{
    stop();
    finish();
}

void VoiceRecorder::listen(const QString& device)
{
    stop();
    m_stop = false;
    m_level = 0;
    m_thread = std::thread([this, device, turn = m_turn] { run(device, turn); });
}

void VoiceRecorder::stop()
{
    ++m_turn;
    m_stop = true;
    if (m_thread.joinable()) m_thread.join(); // it looks at m_stop at least every 100 ms
}

void VoiceRecorder::run(const QString& device, quint64 turn)
{
    SetThreadDescription(GetCurrentThread(), L"fw-recorder");
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    QString error;
    {
        const auto input = AudioInput::open(device, &error);
        std::vector<float> samples;
        while (input && !m_stop) {
            TimeUs time = 0;
            if (!input->read(samples, time)) {
                error = QStringLiteral("The microphone stopped working. Check it, or choose another one.");
                break;
            }
            float peak = m_level;
            for (const float s : samples) peak = std::max(peak, std::abs(s));
            m_level = std::min(1.0f, peak);
            const std::lock_guard lock(m_mutex);
            if (m_file.isOpen() && !samples.empty() && !m_broken) {
                write(samples, time);
                if (m_broken) error = QStringLiteral("The recording could not be saved (%1). Free some space on the disk.").arg(m_file.errorString());
            }
            if (m_broken) break;
        }
    }
    CoUninitialize();
    if (error.isEmpty()) return;
    QMetaObject::invokeMethod(this, [this, turn, error] {
        if (turn == m_turn) emit failed(error);
    }, Qt::QueuedConnection);
}

QString VoiceRecorder::record(const QString& path)
{
    const std::lock_guard lock(m_mutex);
    QDir().mkpath(QFileInfo(path).path());
    m_file.setFileName(path);
    m_samples = m_headerAt = 0;
    m_broken = false;
    if (!m_file.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
        qCWarning(lcPlayback) << "Could not create recording" << path << m_file.errorString();
        return QStringLiteral("The recording could not be saved in %1 (%2).").arg(QDir::toNativeSeparators(QFileInfo(path).path()), m_file.errorString());
    }
    writeHeader();
    return {};
}

void VoiceRecorder::write(const std::vector<float>& samples, TimeUs time)
{
    std::vector<qint16> out;
    if (!m_samples) m_first = time;
    else if (const TimeUs gap = time - m_next; gap > kSecond / 25) out.resize(std::size_t(std::min<std::int64_t>(timeToSample(gap), 60 * kAudioRate)), 0); // sound was lost; stay in time
    m_next = time + sampleToTime(std::int64_t(samples.size()));
    out.reserve(out.size() + samples.size());
    for (const float s : samples) out.push_back(qint16(std::lround(std::clamp(s, -1.0f, 1.0f) * 32767)));
    const qint64 bytes = qint64(out.size() * sizeof(qint16));
    m_broken = m_file.write(reinterpret_cast<const char*>(out.data()), bytes) != bytes;
    m_samples += std::int64_t(out.size());
    if (m_samples - m_headerAt >= kAudioRate) writeHeader(); // so that a crash loses no more than a second
}

void VoiceRecorder::writeHeader()
{
    m_headerAt = m_samples;
    const auto bytes = quint32(std::min<std::int64_t>(m_samples * 2, 0xFFFFFF00));
    const qint64 end = m_file.pos();
    m_file.seek(0);
    QDataStream s(&m_file);
    s.setByteOrder(QDataStream::LittleEndian);
    s.writeRawData("RIFF", 4);
    s << quint32(36 + bytes);
    s.writeRawData("WAVEfmt ", 8);
    s << quint32(16) << quint16(1) << quint16(1) << quint32(kAudioRate) << quint32(kAudioRate * 2) << quint16(2) << quint16(16);
    s.writeRawData("data", 4);
    s << bytes;
    if (end > 0) m_file.seek(end);
    m_broken |= !m_file.flush();
}

VoiceRecorder::Take VoiceRecorder::finish()
{
    const std::lock_guard lock(m_mutex);
    if (!m_file.isOpen()) return {};
    writeHeader();
    m_file.close();
    if (!m_samples) {
        m_file.remove();
        return {};
    }
    return {m_file.fileName(), m_first, sampleToTime(m_samples)};
}

void VoiceRecorder::discard()
{
    const std::lock_guard lock(m_mutex);
    if (!m_file.isOpen()) return;
    m_file.close();
    m_file.remove();
}

} // namespace fw
