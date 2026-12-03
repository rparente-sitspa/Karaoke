#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <karaoke/protocol.hpp>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "net/endpoint.hpp"
#include "net/udp_socket.hpp"

namespace karaoke::sim {

namespace kp = karaoke::protocol;

struct SimConfig {
    net::Endpoint server;
    kp::Pin pin{'0', '0', '0', '0'};
    kp::Uuid uuid{};
    std::string name = "Simulatore";
    kp::MicPreset preset = kp::MicPreset::Unprocessed;

    // Sorgente: tono sinusoidale, oppure campioni (48 kHz mono) ripetuti in ciclo se non vuoti.
    double toneHz = 440.0;
    double amplitude = 0.3;  // 0..1
    std::vector<std::int16_t> samples;

    // Disturbi di rete e di clock.
    double lossPercent = 0.0;  // pacchetti audio non inviati (la sequenza avanza comunque)
    double jitterMs = 0.0;     // ritardo casuale 0..jitter su ogni pacchetto (può riordinarli)
    double driftPpm = 0.0;     // clock del "telefono" più veloce (+) o più lento (−)
    std::uint32_t seed = 1;
};

enum class SimState {
    Idle,
    Connecting,    // "Connessione…"
    Connected,     // "Connesso"
    Reconnecting,  // "Riconnessione…"
    Rejected,      // PIN errato, server pieno, bloccato, versione
    Unreachable,   // "PC non raggiungibile…"
    Stopped,
};

const char* toString(SimState s);
const char* toString(kp::RejectReason r);

// Telefono simulato: parla il protocollo come l'app Android, su un proprio thread.
class PhoneSimulator {
public:
    explicit PhoneSimulator(SimConfig config);
    ~PhoneSimulator();
    PhoneSimulator(const PhoneSimulator&) = delete;
    PhoneSimulator& operator=(const PhoneSimulator&) = delete;

    // Apre un socket su una porta libera e inizia a collegarsi. false se il socket non si apre.
    bool start();
    // "Disconnetti": manda BYE e si ferma.
    void disconnect();
    // Il telefono sparisce senza BYE (Wi-Fi spento, batteria): si ferma in silenzio.
    void vanish();

    SimState state() const { return state_.load(); }
    std::optional<kp::RejectReason> lastReject() const;
    std::uint16_t retryAfterSeconds() const { return retryAfter_.load(); }
    int slot() const { return slot_.load(); }
    std::uint64_t framesSent() const { return framesSent_.load(); }
    std::uint64_t framesLost() const { return framesLost_.load(); }

    // Attende che lo stato diventi `s`, al massimo `timeout`.
    bool waitFor(SimState s, std::chrono::milliseconds timeout) const;

private:
    void run();
    void stopThread(bool sendBye);

    SimConfig config_;
    std::thread thread_;
    std::atomic<bool> running_{false};
    std::atomic<bool> sendByeOnStop_{false};
    std::atomic<SimState> state_{SimState::Idle};
    std::atomic<std::uint16_t> retryAfter_{0};
    std::atomic<int> slot_{-1};
    std::atomic<std::uint64_t> framesSent_{0};
    std::atomic<std::uint64_t> framesLost_{0};
    mutable std::mutex mutex_;
    std::optional<kp::RejectReason> lastReject_;
    std::unique_ptr<net::UdpSocket> socket_;
};

// Legge un WAV PCM 16 bit mono a 48 kHz. nullopt (con messaggio) se il formato non è questo.
std::optional<std::vector<std::int16_t>> readWav48kMono(const std::string& path,
                                                        std::string& error);

}  // namespace karaoke::sim
