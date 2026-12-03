#pragma once

#include <oboe/Oboe.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <karaoke/client_session.hpp>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace karaoke::android {

namespace kp = karaoke::protocol;

// Coda lock-free tra la callback di Oboe (produttore) e il thread di invio (consumatore).
class SampleRing {
public:
    static constexpr std::size_t kCapacity = 16384;  // ~340 ms a 48 kHz, potenza di 2

    // Callback audio: mai bloccante. Se la coda è piena (thread di invio fermo) si perde l'audio.
    void write(const std::int16_t* data, std::size_t n) {
        const auto w = write_.load(std::memory_order_relaxed);
        const auto r = read_.load(std::memory_order_acquire);
        if (kCapacity - (w - r) < n) {
            overflows_.fetch_add(1, std::memory_order_relaxed);
            return;
        }
        for (std::size_t i = 0; i < n; ++i)
            buf_[(w + i) & (kCapacity - 1)] = data[i];
        write_.store(w + n, std::memory_order_release);
    }

    std::size_t available() const {
        return write_.load(std::memory_order_acquire) - read_.load(std::memory_order_relaxed);
    }

    void read(std::int16_t* out, std::size_t n) {
        const auto r = read_.load(std::memory_order_relaxed);
        for (std::size_t i = 0; i < n; ++i)
            out[i] = buf_[(r + i) & (kCapacity - 1)];
        read_.store(r + n, std::memory_order_release);
    }

    void clear() { read_.store(write_.load(std::memory_order_acquire)); }

    std::uint64_t overflows() const { return overflows_.load(); }

private:
    std::array<std::int16_t, kCapacity> buf_{};
    std::atomic<std::uint64_t> write_{0};
    std::atomic<std::uint64_t> read_{0};
    std::atomic<std::uint64_t> overflows_{0};
};

struct StartParams {
    std::string host;  // IPv4 del PC
    int port = kp::kDefaultPort;
    kp::Uuid uuid{};
    kp::Pin pin{};
    std::string name;
    kp::MicPreset firstPreset = kp::MicPreset::Unprocessed;  // primo da provare
    std::int64_t networkHandle = 0;  // rete Wi-Fi a cui legare il socket (0 = predefinita)
};

// Microfono + trasmissione (design D10): cattura Oboe a bassa latenza, 48 kHz, mono, int16, con
// ripiego dei preset Unprocessed → VoicePerformance → Generic; thread nativo che numera i
// blocchi da 480 campioni e li invia, e gestisce la sessione con il PC (ClientSession).
class MicEngine : public oboe::AudioStreamDataCallback, public oboe::AudioStreamErrorCallback {
public:
    ~MicEngine() override;

    // 0 se avviato, altrimenti un codice di errore negativo (vedi kError*).
    int start(const StartParams& p);
    // "Disconnetti": BYE, poi chiude microfono e socket.
    void stop();

    // Nuova rete Wi-Fi (ConnectivityManager): socket riaperto su quella rete e HELLO subito.
    void networkChanged(std::int64_t networkHandle);

    kp::ClientState state() const { return state_.load(); }
    std::uint16_t retryAfterSeconds() const { return retryAfter_.load(); }
    int slot() const { return slot_.load(); }
    kp::MicPreset preset() const { return preset_.load(); }

    static constexpr int kErrorAddress = -1;
    static constexpr int kErrorSocket = -2;
    static constexpr int kErrorMicrophone = -3;

    // Oboe
    oboe::DataCallbackResult onAudioReady(oboe::AudioStream* stream, void* data,
                                          int32_t frames) override;
    void onErrorAfterClose(oboe::AudioStream* stream, oboe::Result error) override;

private:
    bool openStream(kp::MicPreset first);
    void closeStream();
    bool openSocket(std::int64_t networkHandle);
    void closeSocket();
    void run();

    StartParams params_;
    std::shared_ptr<oboe::AudioStream> stream_;
    SampleRing ring_;
    int socket_ = -1;
    std::thread thread_;
    std::atomic<bool> running_{false};
    std::atomic<bool> restartStream_{false};
    std::atomic<std::int64_t> pendingNetwork_{-1};
    std::atomic<kp::ClientState> state_{kp::ClientState::Disconnected};
    std::atomic<std::uint16_t> retryAfter_{0};
    std::atomic<int> slot_{-1};
    std::atomic<kp::MicPreset> preset_{kp::MicPreset::Generic};
    std::mutex streamMutex_;
};

}  // namespace karaoke::android
