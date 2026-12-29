#include "preview/AudioOutput.h"

#include "core/Log.h"
#include "media/AudioDecoder.h"
#include "render/D3D.h"

#include <cstring>

namespace fw {

std::unique_ptr<AudioOutput> AudioOutput::open(QString* error)
{
    std::unique_ptr<AudioOutput> o(new AudioOutput);
    ComPtr<IMMDeviceEnumerator> enumerator;
    ComPtr<IMMDevice> device;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&enumerator));
    if (SUCCEEDED(hr)) hr = enumerator->GetDefaultAudioEndpoint(eRender, eMultimedia, &device);
    if (SUCCEEDED(hr)) hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(o->m_client.GetAddressOf()));
    if (SUCCEEDED(hr)) {
        WAVEFORMATEX f{};
        f.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
        f.nChannels = kAudioChannels;
        f.nSamplesPerSec = kAudioRate;
        f.wBitsPerSample = 32;
        f.nBlockAlign = WORD(f.nChannels * 4);
        f.nAvgBytesPerSec = f.nSamplesPerSec * f.nBlockAlign;
        // Windows converts to whatever the device runs at.
        hr = o->m_client->Initialize(AUDCLNT_SHAREMODE_SHARED,
                                     AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
                                     1'500'000 /* 150 ms */, 0, &f, nullptr);
    }
    if (SUCCEEDED(hr)) {
        o->m_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        hr = o->m_event ? o->m_client->SetEventHandle(o->m_event) : E_OUTOFMEMORY;
    }
    if (SUCCEEDED(hr)) hr = o->m_client->GetBufferSize(&o->m_bufferFrames);
    if (SUCCEEDED(hr)) hr = o->m_client->GetService(IID_PPV_ARGS(&o->m_render));
    if (SUCCEEDED(hr)) hr = o->m_client->GetService(IID_PPV_ARGS(&o->m_clock));
    if (SUCCEEDED(hr)) hr = o->m_clock->GetFrequency(&o->m_frequency);
    if (FAILED(hr)) {
        qCWarning(lcPlayback) << "Audio output unavailable" << hresultString(hr);
        if (error) *error = QStringLiteral("No audio device is available, so playback is silent. Connect or enable one and press play again.");
        return nullptr;
    }
    return o;
}

AudioOutput::~AudioOutput()
{
    if (m_client) m_client->Stop();
    if (m_event) CloseHandle(m_event);
}

bool AudioOutput::start() { return SUCCEEDED(m_client->Start()); }

void AudioOutput::stop()
{
    m_client->Stop();
    m_client->Reset();
}

int AudioOutput::writable() const
{
    UINT32 padding = 0;
    return FAILED(m_client->GetCurrentPadding(&padding)) ? -1 : int(m_bufferFrames - padding);
}

bool AudioOutput::write(const float* samples, int frames)
{
    BYTE* dst = nullptr;
    if (FAILED(m_render->GetBuffer(UINT32(frames), &dst))) return false;
    std::memcpy(dst, samples, std::size_t(frames) * kAudioChannels * sizeof(float));
    return SUCCEEDED(m_render->ReleaseBuffer(UINT32(frames), 0));
}

double AudioOutput::playedSeconds() const
{
    UINT64 pos = 0;
    return FAILED(m_clock->GetPosition(&pos, nullptr)) ? 0.0 : double(pos) / double(m_frequency);
}

} // namespace fw
