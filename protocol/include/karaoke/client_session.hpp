#pragma once

// Lato telefono del protocollo (PROTOCOL.md): aggancio, rifiuti, KEEPALIVE, timeout e
// riconnessione. Header-only e senza socket né thread: chi lo usa passa il tempo e una funzione
// di invio. Lo usa il modulo NDK dell'app Android; i test girano sul PC con un orologio finto.

#include <chrono>
#include <cstdint>
#include <functional>
#include <span>
#include <string>

#include "karaoke/protocol.hpp"

namespace karaoke::protocol {

enum class ClientState : std::uint8_t {
    Disconnected = 0,     // "Disconnesso"
    Connecting = 1,       // "Connessione…"
    Connected = 2,        // "Connesso"
    Reconnecting = 3,     // "Riconnessione…"
    WrongPin = 4,         // "PIN errato"
    ServerFull = 5,       // "Server pieno"
    Blocked = 6,          // "Bloccato, riprova tra qualche minuto"
    VersionMismatch = 7,  // "Versione non compatibile, aggiorna l'app"
    Unreachable = 8,      // "PC non raggiungibile: controlla firewall e rete ospiti"
};

// true per gli stati in cui il telefono ha smesso di provare (serve un nuovo "Connetti").
inline bool isTerminal(ClientState s) {
    return s == ClientState::Disconnected || s >= ClientState::WrongPin;
}

class ClientSession {
public:
    using Clock = std::chrono::steady_clock;
    using TimePoint = Clock::time_point;
    using Send = std::function<void(std::span<const std::uint8_t>)>;

    struct Params {
        Uuid uuid{};
        Pin pin{};
        MicPreset preset = MicPreset::Unprocessed;
        std::string name;  // nome del modello, troncato a 64 byte
    };

    explicit ClientSession(Send send) : send_(std::move(send)) {}

    // "Connetti": manda HELLO e aspetta una risposta per al massimo 3 s.
    void connect(const Params& p, TimePoint now) {
        params_ = p;
        if (params_.name.empty())
            params_.name = "Telefono";
        if (params_.name.size() > kMaxNameSize)
            params_.name.resize(kMaxNameSize);
        state_ = ClientState::Connecting;
        attemptStarted_ = now;
        lastReceived_ = now;
        retryAfter_ = 0;
        slot_ = -1;
        sendHello(now);
    }

    // "Disconnetti": BYE se c'era una sessione (o un tentativo), poi nessun nuovo tentativo.
    void disconnect() {
        if (state_ == ClientState::Connected || state_ == ClientState::Reconnecting ||
            state_ == ClientState::Connecting) {
            std::array<std::uint8_t, kHeaderSize> buf{};
            send_(std::span(buf.data(), writeBye(buf)));
        }
        state_ = ClientState::Disconnected;
    }

    // Pacchetto arrivato dal PC (l'indirizzo è già stato controllato da chi chiama).
    void onPacket(std::span<const std::uint8_t> bytes, TimePoint now) {
        if (isTerminal(state_))
            return;
        if (!parseHeader(bytes))
            return;
        lastReceived_ = now;
        if (const auto w = parseWelcome(bytes)) {
            if (state_ != ClientState::Connected) {
                sequence_ = 0;  // sessione nuova o ripresa: si riparte da 0 (PROTOCOL.md)
                lastSent_ = now;
            }
            slot_ = w->slot;
            state_ = ClientState::Connected;
            return;
        }
        if (const auto r = parseReject(bytes)) {
            retryAfter_ = r->retryAfterSeconds;
            if (r->reason == RejectReason::NotConnected) {
                // Il PC ha chiuso la sessione (timeout o riavvio): si rimanda subito HELLO.
                if (state_ == ClientState::Connected) {
                    state_ = ClientState::Reconnecting;
                    sendHello(now);
                }
                return;
            }
            if (state_ == ClientState::Connected)
                return;  // rifiuto vecchio, ignorato
            switch (r->reason) {
                case RejectReason::WrongPin:
                    state_ = ClientState::WrongPin;
                    break;
                case RejectReason::ServerFull:
                    state_ = ClientState::ServerFull;
                    break;
                case RejectReason::Blocked:
                    state_ = ClientState::Blocked;
                    break;
                case RejectReason::VersionMismatch:
                    state_ = ClientState::VersionMismatch;
                    break;
                case RejectReason::NotConnected:
                    break;
            }
        }
        // KEEPALIVE: basta l'aggiornamento di lastReceived_.
    }

    // Da chiamare spesso (ogni pochi ms): ripetizioni di HELLO, timeout, KEEPALIVE.
    void tick(TimePoint now) {
        using std::chrono::milliseconds;
        switch (state_) {
            case ClientState::Connecting:
                if (now - attemptStarted_ >= milliseconds(kConnectTimeoutMs)) {
                    state_ = ClientState::Unreachable;
                } else if (now - lastHello_ >= milliseconds(kHelloIntervalMs)) {
                    sendHello(now);
                }
                break;
            case ClientState::Reconnecting:
                if (now - lastHello_ >= milliseconds(kReconnectIntervalMs))
                    sendHello(now);
                break;
            case ClientState::Connected:
                if (now - lastReceived_ >= milliseconds(kSessionTimeoutMs)) {
                    state_ = ClientState::Reconnecting;  // il PC è sparito
                    sendHello(now);
                } else if (now - lastSent_ >= milliseconds(kKeepaliveIntervalMs)) {
                    // Nessun AUDIO da un po' (microfono fermo): KEEPALIVE.
                    std::array<std::uint8_t, kHeaderSize> buf{};
                    send_(std::span(buf.data(), writeKeepalive(buf)));
                    lastSent_ = now;
                }
                break;
            default:
                break;
        }
    }

    // La rete del telefono è cambiata (ConnectivityManager): durante una sessione si rimanda
    // subito HELLO, così il PC sposta la sessione sul nuovo indirizzo senza aspettare.
    void networkChanged(TimePoint now) {
        if (state_ == ClientState::Connected || state_ == ClientState::Reconnecting) {
            if (state_ == ClientState::Connected)
                state_ = ClientState::Reconnecting;
            sendHello(now);
        }
    }

    // Invia un blocco da 10 ms se connessi. false se non connessi (il blocco si scarta).
    bool sendAudio(std::span<const std::int16_t, kFrameSamples> samples, TimePoint now) {
        if (state_ != ClientState::Connected)
            return false;
        std::array<std::uint8_t, kAudioSize> buf{};
        writeAudio(buf, sequence_++, samples);
        send_(buf);
        lastSent_ = now;
        return true;
    }

    ClientState state() const { return state_; }
    std::uint16_t retryAfterSeconds() const { return retryAfter_; }
    int slot() const { return slot_; }
    std::uint32_t nextSequence() const { return sequence_; }

private:
    void sendHello(TimePoint now) {
        Hello h;
        h.uuid = params_.uuid;
        h.pin = params_.pin;
        h.preset = params_.preset;
        h.name = params_.name;
        std::array<std::uint8_t, kHelloMaxSize> buf{};
        send_(std::span(buf.data(), writeHello(buf, h)));
        lastHello_ = now;
    }

    Send send_;
    Params params_;
    ClientState state_ = ClientState::Disconnected;
    TimePoint attemptStarted_{};
    TimePoint lastHello_{};
    TimePoint lastReceived_{};
    TimePoint lastSent_{};
    std::uint32_t sequence_ = 0;
    std::uint16_t retryAfter_ = 0;
    int slot_ = -1;
};

}  // namespace karaoke::protocol
