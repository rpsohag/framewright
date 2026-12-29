#pragma once

#include <QString>
#include <memory>

#include <audioclient.h>
#include <mmdeviceapi.h>
#include <windows.h>
#include <wrl/client.h>

namespace fw {

/// Shared-mode WASAPI stream on the default device, 48 kHz stereo float. Used from the audio thread only.
class AudioOutput {
public:
    [[nodiscard]] static std::unique_ptr<AudioOutput> open(QString* error);
    ~AudioOutput();
    AudioOutput(const AudioOutput&) = delete;
    AudioOutput& operator=(const AudioOutput&) = delete;

    bool start();
    /// Stops and discards queued audio; the played position returns to zero.
    void stop();
    /// Frames that can be written now, or -1 if the device was lost.
    [[nodiscard]] int writable() const;
    bool write(const float* samples, int frames);
    /// Seconds of audio that have reached the speakers since start().
    [[nodiscard]] double playedSeconds() const;
    /// Waits until the device wants more data.
    void wait(DWORD ms) const { WaitForSingleObject(m_event, ms); }

private:
    AudioOutput() = default;
    template <typename T> using ComPtr = Microsoft::WRL::ComPtr<T>;
    ComPtr<IAudioClient> m_client;
    ComPtr<IAudioRenderClient> m_render;
    ComPtr<IAudioClock> m_clock;
    HANDLE m_event = nullptr;
    UINT32 m_bufferFrames = 0;
    UINT64 m_frequency = 1;
};

} // namespace fw
