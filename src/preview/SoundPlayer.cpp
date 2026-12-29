#include "preview/SoundPlayer.h"

#include "media/AudioDecoder.h"
#include "preview/AudioOutput.h"

#include <vector>

namespace fw {

void SoundPlayer::play(const QString& path)
{
    stop();
    m_stop = false;
    m_position = 0;
    m_thread = std::thread([this, path, turn = m_turn] { run(path, turn); });
}

void SoundPlayer::stop()
{
    ++m_turn;
    m_stop = true;
    if (m_thread.joinable()) m_thread.join(); // it looks at m_stop at least every 20 ms
}

void SoundPlayer::run(const QString& path, quint64 turn)
{
    SetThreadDescription(GetCurrentThread(), L"fw-sound-preview");
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    QString error;
    {
        const auto decoder = AudioDecoder::open(path, &error);
        const auto output = decoder ? AudioOutput::open(&error) : nullptr;
        if (output) {
            const std::int64_t length = timeToSample(decoder->duration());
            std::vector<float> block;
            std::int64_t sample = 0;
            const auto feed = [&] {
                const int room = output->writable();
                if (room <= 0) return room == 0;
                block.resize(std::size_t(room) * kAudioChannels);
                decoder->read(sample, room, block.data()); // silence after the end
                const float gain = m_volume;
                for (float& s : block) s *= gain;
                sample += room;
                return output->write(block.data(), room);
            };
            bool alive = feed() && output->start();
            while (alive && !m_stop && m_position * kAudioRate < double(length)) {
                output->wait(20);
                alive = feed();
                m_position = output->playedSeconds();
            }
            if (!alive) error = QStringLiteral("The audio device stopped working. Check it and try again.");
            output->stop();
        }
    }
    CoUninitialize();
    if (m_stop) return;
    QMetaObject::invokeMethod(this, [this, turn, error] {
        if (turn != m_turn) return;
        if (error.isEmpty()) emit finished();
        else emit failed(error);
    }, Qt::QueuedConnection);
}

} // namespace fw
