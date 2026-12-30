#include "preview/AudioInput.h"

#include "core/Log.h"
#include "media/AudioDecoder.h"
#include "render/D3D.h"

// In this order: the property keys need the others.
#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <propsys.h>
#include <initguid.h>
#include <functiondiscoverykeys_devpkey.h>
#include <wrl/client.h>

namespace fw {
namespace {

using Microsoft::WRL::ComPtr;

/// Shared-mode WASAPI stream.
class Microphone : public AudioInput {
public:
    ~Microphone() override
    {
        if (m_client) m_client->Stop();
        if (m_event) CloseHandle(m_event);
    }

    HRESULT start(const QString& id)
    {
        ComPtr<IMMDeviceEnumerator> enumerator;
        ComPtr<IMMDevice> device;
        HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&enumerator));
        if (SUCCEEDED(hr) && !id.isEmpty()) hr = enumerator->GetDevice(reinterpret_cast<LPCWSTR>(id.utf16()), &device);
        else if (SUCCEEDED(hr)) hr = enumerator->GetDefaultAudioEndpoint(eCapture, eConsole, &device);
        if (SUCCEEDED(hr)) hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(m_client.GetAddressOf()));
        if (SUCCEEDED(hr)) {
            WAVEFORMATEX f{};
            f.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
            f.nChannels = 1;
            f.nSamplesPerSec = kAudioRate;
            f.wBitsPerSample = 32;
            f.nBlockAlign = 4;
            f.nAvgBytesPerSec = f.nSamplesPerSec * f.nBlockAlign;
            hr = m_client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
                                      5'000'000 /* 500 ms, so that a busy moment loses nothing */, 0, &f, nullptr);
        }
        if (SUCCEEDED(hr)) {
            m_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
            hr = m_event ? m_client->SetEventHandle(m_event) : E_OUTOFMEMORY;
        }
        if (SUCCEEDED(hr)) hr = m_client->GetService(IID_PPV_ARGS(&m_capture));
        if (SUCCEEDED(hr)) hr = m_client->Start();
        return hr;
    }

    bool read(std::vector<float>& samples, TimeUs& time) override
    {
        samples.clear();
        WaitForSingleObject(m_event, 100);
        for (;;) {
            UINT32 frames = 0;
            HRESULT hr = m_capture->GetNextPacketSize(&frames);
            if (FAILED(hr)) return false;
            if (!frames) return true;
            BYTE* data = nullptr;
            DWORD flags = 0;
            UINT64 heard = 0; // 100 ns, on the performance counter
            hr = m_capture->GetBuffer(&data, &frames, &flags, nullptr, &heard);
            if (FAILED(hr)) return false;
            if (samples.empty()) time = flags & AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR || !heard ? clock() - TimeUs(frames) * kSecond / kAudioRate : TimeUs(heard / 10);
            if (flags & AUDCLNT_BUFFERFLAGS_SILENT) samples.resize(samples.size() + frames, 0.0f);
            else samples.insert(samples.end(), reinterpret_cast<const float*>(data), reinterpret_cast<const float*>(data) + frames);
            m_capture->ReleaseBuffer(frames);
        }
    }

private:
    ComPtr<IAudioClient> m_client;
    ComPtr<IAudioCaptureClient> m_capture;
    HANDLE m_event = nullptr;
};

} // namespace

QList<AudioInput::Device> AudioInput::devices()
{
    if (substitute) return {{"test", "Test microphone"}};
    QList<Device> out;
    ComPtr<IMMDeviceEnumerator> enumerator;
    ComPtr<IMMDeviceCollection> all;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&enumerator))) || FAILED(enumerator->EnumAudioEndpoints(eCapture, DEVICE_STATE_ACTIVE, &all))) return out;
    const auto idOf = [](IMMDevice* d) {
        LPWSTR id = nullptr;
        if (FAILED(d->GetId(&id))) return QString();
        const QString s = QString::fromWCharArray(id);
        CoTaskMemFree(id);
        return s;
    };
    QString usual;
    if (ComPtr<IMMDevice> d; SUCCEEDED(enumerator->GetDefaultAudioEndpoint(eCapture, eConsole, &d))) usual = idOf(d.Get());
    UINT count = 0;
    all->GetCount(&count);
    for (UINT i = 0; i < count; ++i) {
        ComPtr<IMMDevice> d;
        ComPtr<IPropertyStore> properties;
        if (FAILED(all->Item(i, &d)) || FAILED(d->OpenPropertyStore(STGM_READ, &properties))) continue;
        PROPVARIANT name;
        PropVariantInit(&name);
        properties->GetValue(PKEY_Device_FriendlyName, &name);
        const Device device{idOf(d.Get()), name.vt == VT_LPWSTR ? QString::fromWCharArray(name.pwszVal) : QStringLiteral("Microphone")};
        PropVariantClear(&name);
        if (device.id == usual) out.prepend(device);
        else out.append(device);
    }
    return out;
}

std::unique_ptr<AudioInput> AudioInput::open(const QString& id, QString* error)
{
    if (substitute) return substitute();
    auto m = std::make_unique<Microphone>();
    const HRESULT hr = m->start(id);
    if (SUCCEEDED(hr)) return m;
    qCWarning(lcPlayback) << "Microphone unavailable" << hresultString(hr);
    if (error)
        *error = hr == E_ACCESSDENIED ? QStringLiteral("Windows does not let programs use the microphone. Allow it in Settings > Privacy & security > Microphone, including \"Let desktop apps access your microphone\".")
            : hr == AUDCLNT_E_DEVICE_IN_USE ? QStringLiteral("Another program is using this microphone on its own. Close it and try again.")
                                            : QStringLiteral("The microphone could not be opened. Check that it is connected and enabled, or choose another one.");
    return nullptr;
}

TimeUs AudioInput::clock()
{
    LARGE_INTEGER t, rate;
    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&rate);
    return t.QuadPart / rate.QuadPart * kSecond + t.QuadPart % rate.QuadPart * kSecond / rate.QuadPart;
}

} // namespace fw
