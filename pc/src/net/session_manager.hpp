#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <functional>
#include <karaoke/protocol.hpp>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

#include "endpoint.hpp"

namespace karaoke::net {

namespace kp = karaoke::protocol;

using Clock = std::chrono::steady_clock;
using TimePoint = Clock::time_point;

struct AudioFrame {
    std::uint32_t sequence = 0;
    // Istante di arrivo sul PC (steady_clock, ns). Serve alla catena audio per misurare il
    // riempimento del buffer in modo continuo e non a scatti di un pacchetto (design D5).
    std::int64_t arrivalNs = 0;
    std::array<std::int16_t, kp::kFrameSamples> samples{};
};

// Destinatario dell'audio dei telefoni (la catena audio). Chiamato dal thread di rete.
class AudioSink {
public:
    virtual ~AudioSink() = default;
    // Nuova sessione sullo slot, o flusso ripartito da capo (HELLO di un telefono già collegato).
    virtual void streamStarted(int slot) = 0;
    // Pacchetto in ordine: duplicati e tardivi sono già stati scartati.
    virtual void frameReceived(int slot, const AudioFrame& frame) = 0;
    virtual void streamEnded(int slot) = 0;
};

enum class DisconnectReason { Bye, Timeout, Shutdown };

struct SessionEvent {
    enum class Kind { Connected, Disconnected };
    Kind kind = Kind::Connected;
    int slot = -1;
    kp::Uuid uuid{};
    std::string name;
    kp::MicPreset preset = kp::MicPreset::Generic;
    Endpoint endpoint;
    DisconnectReason reason = DisconnectReason::Bye;  // solo per Disconnected
};

struct SessionInfo {
    kp::Uuid uuid{};
    std::string name;
    kp::MicPreset preset = kp::MicPreset::Generic;
    Endpoint endpoint;
    std::uint64_t framesReceived = 0;
    std::uint64_t framesDiscarded = 0;  // duplicati o tardivi
};

// Gestione delle sessioni dei telefoni (spec phone-connection, design D2 e D8).
// Logica pura, a thread singolo, con orologio passato dal chiamante: si testa senza rete.
class SessionManager {
public:
    using SendFn = std::function<void(const Endpoint&, std::span<const std::uint8_t>)>;

    SessionManager(SendFn send, AudioSink* sink, const kp::Pin& pin);

    // Il nuovo PIN vale per le nuove connessioni; le sessioni attive restano (spec
    // pc-control-panel).
    void setPin(const kp::Pin& pin) { pin_ = pin; }
    const kp::Pin& pin() const { return pin_; }

    void handlePacket(const Endpoint& from, std::span<const std::uint8_t> bytes, TimePoint now);

    // Da chiamare spesso (es. ogni 100 ms): timeout delle sessioni e KEEPALIVE periodici.
    void tick(TimePoint now);

    // Chiude tutte le sessioni (chiusura dell'app o cambio porta).
    void disconnectAll();

    std::vector<SessionEvent> takeEvents();

    int connectedCount() const;
    std::optional<SessionInfo> session(int slot) const;

private:
    struct Session {
        bool active = false;
        SessionInfo info;
        TimePoint lastReceived{};
        TimePoint lastKeepaliveSent{};
        std::optional<std::uint32_t> lastSequence;
    };

    struct PinFailures {
        int consecutive = 0;
        std::optional<TimePoint> blockedUntil;
    };

    void handleHello(const Endpoint& from, std::span<const std::uint8_t> bytes, TimePoint now);
    void handleAudio(int slot, std::span<const std::uint8_t> bytes, TimePoint now);
    void replyNotConnected(const Endpoint& from, TimePoint now);
    void sendWelcome(const Endpoint& to, int slot);
    void sendReject(const Endpoint& to, kp::RejectReason reason, std::uint16_t seconds = 0);
    void endSession(int slot, DisconnectReason reason);
    int findByEndpoint(const Endpoint& e) const;
    int findByUuid(const kp::Uuid& uuid) const;
    int findFreeSlot() const;

    SendFn send_;
    AudioSink* sink_;
    kp::Pin pin_;
    std::array<Session, kp::kMaxPhones> sessions_{};
    std::map<kp::Uuid, PinFailures> failures_;
    std::unordered_map<Endpoint, TimePoint, EndpointHash> notConnectedReplies_;
    std::vector<SessionEvent> events_;
};

}  // namespace karaoke::net
