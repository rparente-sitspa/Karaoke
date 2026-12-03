#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <future>
#include <mutex>
#include <string>
#include <thread>

#include "output/format_converter.hpp"

namespace karaoke::output {

// Uscita WASAPI in modalità condivisa, guidata da eventi (design D4): IAudioClient3 con il periodo
// minimo del motore audio, ripiego su IAudioClient con il periodo predefinito. Il thread di uscita
// è registrato in MMCSS come "Pro Audio" e chiama la funzione di render un blocco da 10 ms alla
// volta, quando serve.
class WasapiOutput {
public:
    // Thread audio: riempie un blocco da 480 campioni (48 kHz mono). nowNs = steady_clock.
    using RenderFn = std::function<void(float* block, std::int64_t nowNs)>;

    struct Info {
        std::wstring deviceId;
        bool audioClient3 = false;
        std::uint32_t periodFrames = 0;
        std::uint32_t bufferFrames = 0;
        DeviceFormat format;

        double periodMs() const { return 1000.0 * periodFrames / format.sampleRate; }
    };

    explicit WasapiOutput(RenderFn render);
    ~WasapiOutput();
    WasapiOutput(const WasapiOutput&) = delete;
    WasapiOutput& operator=(const WasapiOutput&) = delete;

    // Apre il dispositivo (vuoto = uscita predefinita di Windows) e avvia la riproduzione.
    // Ritorna quando il dispositivo è aperto, o con false e lastError() se non si apre.
    bool start(const std::wstring& deviceId);
    void stop();

    bool isRunning() const { return thread_.joinable() && !failed_.load(); }
    // Il dispositivo si è perso durante la riproduzione (scollegato, disattivato, formato
    // cambiato): il thread si è fermato e chi gestisce l'uscita deve riaprirne una.
    bool failed() const { return failed_.load(); }

    Info info() const;
    std::string lastError() const;

private:
    void run(std::wstring deviceId, std::promise<bool>* opened);
    void setError(const std::string& what, long hr);

    RenderFn render_;
    std::thread thread_;
    std::atomic<bool> running_{false};
    std::atomic<bool> failed_{false};
    mutable std::mutex mutex_;
    Info info_;
    std::string lastError_;
};

}  // namespace karaoke::output
