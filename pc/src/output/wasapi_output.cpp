#include "output/wasapi_output.hpp"

#include <windows.h>
// clang-format off
#include <audioclient.h>
#include <avrt.h>
#include <mmdeviceapi.h>
#include <mmreg.h>
#include <wrl/client.h>
// clang-format on

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <karaoke/protocol.hpp>

#include "util/log.hpp"

namespace karaoke::output {

using Microsoft::WRL::ComPtr;
namespace kp = karaoke::protocol;

namespace {

std::string hrText(long hr) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "0x%08lX", static_cast<unsigned long>(hr));
    return buf;
}

std::optional<DeviceFormat> toDeviceFormat(const WAVEFORMATEX* w) {
    std::uint16_t sub = w->wFormatTag;
    if (w->wFormatTag == WAVE_FORMAT_EXTENSIBLE && w->cbSize >= 22) {
        // I GUID KSDATAFORMAT_SUBTYPE_PCM/IEEE_FLOAT hanno il tag del formato nel primo campo.
        sub = static_cast<std::uint16_t>(
            reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(w)->SubFormat.Data1);
    }
    return deviceFormatFrom(w->wFormatTag, sub, w->nChannels, static_cast<int>(w->nSamplesPerSec),
                            w->wBitsPerSample, w->nBlockAlign);
}

std::int64_t nowNs() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

// COM sul thread di uscita, liberato all'uscita dal thread.
struct ComScope {
    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ~ComScope() {
        if (SUCCEEDED(hr))
            CoUninitialize();
    }
};

}  // namespace

WasapiOutput::WasapiOutput(RenderFn render) : render_(std::move(render)) {}

WasapiOutput::~WasapiOutput() {
    stop();
}

bool WasapiOutput::start(const std::wstring& deviceId) {
    stop();
    failed_ = false;
    running_ = true;
    std::promise<bool> opened;
    auto result = opened.get_future();
    thread_ = std::thread([this, deviceId, &opened] { run(deviceId, &opened); });
    if (result.get())
        return true;
    thread_.join();
    running_ = false;
    return false;
}

void WasapiOutput::stop() {
    if (!thread_.joinable())
        return;
    running_ = false;
    thread_.join();
}

WasapiOutput::Info WasapiOutput::info() const {
    std::lock_guard lock(mutex_);
    return info_;
}

std::string WasapiOutput::lastError() const {
    std::lock_guard lock(mutex_);
    return lastError_;
}

void WasapiOutput::setError(const std::string& what, long hr) {
    const std::string text = what + " (" + hrText(hr) + ")";
    {
        std::lock_guard lock(mutex_);
        lastError_ = text;
    }
    util::log("Uscita audio: " + text);
}

void WasapiOutput::run(std::wstring deviceId, std::promise<bool>* opened) {
    ComScope com;
    HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    ComPtr<IMMDeviceEnumerator> enumerator;
    ComPtr<IMMDevice> device;
    ComPtr<IAudioClient> client;
    ComPtr<IAudioRenderClient> renderClient;
    WAVEFORMATEX* mixFormat = nullptr;
    Info info;

    // --- Apertura ------------------------------------------------------------------------------
    auto open = [&]() -> bool {
        HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                      IID_PPV_ARGS(&enumerator));
        if (FAILED(hr))
            return setError("MMDeviceEnumerator non disponibile", hr), false;
        hr = deviceId.empty() ? enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device)
                              : enumerator->GetDevice(deviceId.c_str(), &device);
        if (FAILED(hr))
            return setError("dispositivo di uscita non trovato", hr), false;
        LPWSTR id = nullptr;
        if (SUCCEEDED(device->GetId(&id))) {
            info.deviceId = id;
            CoTaskMemFree(id);
        }

        // IAudioClient3: periodo minimo del motore audio di Windows (bassa latenza).
        ComPtr<IAudioClient3> client3;
        hr = device->Activate(__uuidof(IAudioClient3), CLSCTX_ALL, nullptr, &client3);
        if (SUCCEEDED(hr)) {
            hr = client3->GetMixFormat(&mixFormat);
            if (FAILED(hr))
                return setError("formato del dispositivo non leggibile", hr), false;
            UINT32 def = 0, fundamental = 0, minPeriod = 0, maxPeriod = 0;
            hr = client3->GetSharedModeEnginePeriod(mixFormat, &def, &fundamental, &minPeriod,
                                                    &maxPeriod);
            if (SUCCEEDED(hr))
                hr = client3->InitializeSharedAudioStream(AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
                                                          minPeriod, mixFormat, nullptr);
            if (SUCCEEDED(hr)) {
                client = client3;
                info.audioClient3 = true;
                info.periodFrames = minPeriod;
            } else {
                util::log("Uscita audio: IAudioClient3 non utilizzabile (" + hrText(hr) +
                          "), ripiego su IAudioClient");
            }
        }

        // Ripiego: IAudioClient con il periodo predefinito (di solito 10 ms).
        if (!client) {
            hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &client);
            if (FAILED(hr))
                return setError("IAudioClient non disponibile", hr), false;
            if (!mixFormat) {
                hr = client->GetMixFormat(&mixFormat);
                if (FAILED(hr))
                    return setError("formato del dispositivo non leggibile", hr), false;
            }
            hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK, 0,
                                    0, mixFormat, nullptr);
            if (FAILED(hr))
                return setError("apertura del dispositivo non riuscita", hr), false;
            REFERENCE_TIME defPeriod = 0, minPeriod = 0;
            client->GetDevicePeriod(&defPeriod, &minPeriod);
            info.periodFrames =
                static_cast<std::uint32_t>(defPeriod * mixFormat->nSamplesPerSec / 10'000'000);
        }

        const auto format = toDeviceFormat(mixFormat);
        if (!format)
            return setError("formato del dispositivo non supportato", E_FAIL), false;
        info.format = *format;

        hr = client->SetEventHandle(event);
        if (SUCCEEDED(hr))
            hr = client->GetBufferSize(&info.bufferFrames);
        if (SUCCEEDED(hr))
            hr = client->GetService(IID_PPV_ARGS(&renderClient));
        if (FAILED(hr))
            return setError("preparazione del dispositivo non riuscita", hr), false;
        if (info.periodFrames == 0 || info.periodFrames > info.bufferFrames)
            info.periodFrames = info.bufferFrames / 2;
        return true;
    };

    const bool ok = SUCCEEDED(com.hr) && event && open();
    if (ok) {
        std::lock_guard lock(mutex_);
        info_ = info;
        lastError_.clear();
    }
    opened->set_value(ok);  // da qui `opened` non è più valido
    if (!ok) {
        if (mixFormat)
            CoTaskMemFree(mixFormat);
        if (event)
            CloseHandle(event);
        return;
    }

    // --- Riproduzione ---------------------------------------------------------------------------
    DWORD taskIndex = 0;
    HANDLE mmcss = AvSetMmThreadCharacteristicsW(L"Pro Audio", &taskIndex);

    // Riempimento obiettivo del buffer del dispositivo: due periodi. Riempirlo tutto
    // aggiungerebbe ritardo inutile quando il buffer è molto più grande del periodo.
    const UINT32 target = std::min(info.bufferFrames, 2 * info.periodFrames);
    FormatConverter converter(info.format, info.bufferFrames);
    const FormatConverter::Source source = [this](float* block) { render_(block, nowNs()); };

    char line[256];
    std::snprintf(line, sizeof line,
                  "Uscita audio: %s, periodo %u frame (%.2f ms), buffer %u frame, riempimento "
                  "%u frame, %s, MMCSS %s",
                  info.audioClient3 ? "IAudioClient3" : "IAudioClient", info.periodFrames,
                  info.periodMs(), info.bufferFrames, target, info.format.toString().c_str(),
                  mmcss ? "Pro Audio" : "non disponibile");
    util::log(line);

    HRESULT hr = client->Start();
    if (FAILED(hr)) {
        setError("avvio della riproduzione non riuscito", hr);
        failed_ = true;
    }
    while (running_ && !failed_) {
        WaitForSingleObject(event,
                            200);  // anche senza eventi si controlla lo stato del dispositivo
        if (!running_)
            break;
        UINT32 padding = 0;
        hr = client->GetCurrentPadding(&padding);
        if (FAILED(hr)) {
            setError(hr == AUDCLNT_E_DEVICE_INVALIDATED ? "dispositivo scollegato o cambiato"
                                                        : "errore del dispositivo",
                     hr);
            failed_ = true;
            break;
        }
        if (padding >= target)
            continue;
        const UINT32 frames = target - padding;
        BYTE* data = nullptr;
        hr = renderClient->GetBuffer(frames, &data);
        if (FAILED(hr)) {
            setError("buffer del dispositivo non disponibile", hr);
            failed_ = true;
            break;
        }
        converter.render(data, frames, source);
        renderClient->ReleaseBuffer(frames, 0);
    }

    client->Stop();
    if (mmcss)
        AvRevertMmThreadCharacteristics(mmcss);
    CoTaskMemFree(mixFormat);
    CloseHandle(event);
}

}  // namespace karaoke::output
