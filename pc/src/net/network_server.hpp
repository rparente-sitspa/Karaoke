#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "session_manager.hpp"
#include "udp_socket.hpp"

namespace karaoke::net {

// Thread di rete (design D3): riceve i pacchetti, gestisce le sessioni e passa l'audio alla catena
// audio tramite AudioSink. I metodi pubblici si chiamano dal thread dell'interfaccia.
class NetworkServer {
public:
    explicit NetworkServer(AudioSink* sink);
    ~NetworkServer();

    // Apre la porta e avvia il thread. Se è già avviato, chiude le sessioni e riparte sulla
    // nuova porta (cambio porta dalla finestra).
    SocketError start(std::uint16_t port, const kp::Pin& pin);
    void stop();
    bool isRunning() const { return running_.load(); }
    std::uint16_t port() const { return port_; }
    std::string lastErrorText() const;

    void setPin(const kp::Pin& pin);

    std::vector<SessionEvent> takeEvents();

private:
    void run();

    AudioSink* sink_;
    UdpSocket socket_;
    std::unique_ptr<SessionManager> sessions_;
    std::thread thread_;
    std::atomic<bool> running_{false};
    std::uint16_t port_ = 0;

    mutable std::mutex mutex_;  // protegge i campi seguenti
    std::optional<kp::Pin> pendingPin_;
    std::vector<SessionEvent> events_;
    std::string lastError_;
};

}  // namespace karaoke::net
