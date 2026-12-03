#include "network_server.hpp"

#include <array>

namespace karaoke::net {

NetworkServer::NetworkServer(AudioSink* sink) : sink_(sink) {}

NetworkServer::~NetworkServer() {
    stop();
}

SocketError NetworkServer::start(std::uint16_t port, const kp::Pin& pin) {
    stop();
    const SocketError err = socket_.open(port);
    {
        std::lock_guard lock(mutex_);
        lastError_ = socket_.lastErrorText();
    }
    if (err != SocketError::None)
        return err;

    port_ = socket_.localPort();
    sessions_ = std::make_unique<SessionManager>(
        [this](const Endpoint& to, std::span<const std::uint8_t> data) { socket_.send(to, data); },
        sink_, pin);
    running_ = true;
    thread_ = std::thread([this] { run(); });
    return SocketError::None;
}

void NetworkServer::stop() {
    if (!thread_.joinable())
        return;
    running_ = false;
    thread_.join();
    // Il thread è fermo: si può usare il gestore delle sessioni da qui.
    sessions_->disconnectAll();
    {
        std::lock_guard lock(mutex_);
        for (auto& e : sessions_->takeEvents())
            events_.push_back(std::move(e));
    }
    socket_.close();  // libera la porta
    sessions_.reset();
}

std::string NetworkServer::lastErrorText() const {
    std::lock_guard lock(mutex_);
    return lastError_;
}

void NetworkServer::setPin(const kp::Pin& pin) {
    std::lock_guard lock(mutex_);
    pendingPin_ = pin;
}

std::vector<SessionEvent> NetworkServer::takeEvents() {
    std::lock_guard lock(mutex_);
    std::vector<SessionEvent> out;
    out.swap(events_);
    return out;
}

void NetworkServer::run() {
    std::array<std::uint8_t, kp::kMaxPacketSize + 1> buffer{};
    while (running_) {
        Endpoint from;
        const auto n = socket_.receive(buffer, from, std::chrono::milliseconds(20));
        const auto now = Clock::now();
        if (n)
            sessions_->handlePacket(from, std::span(buffer.data(), *n), now);
        sessions_->tick(now);

        std::lock_guard lock(mutex_);
        if (pendingPin_) {
            sessions_->setPin(*pendingPin_);
            pendingPin_.reset();
        }
        for (auto& e : sessions_->takeEvents())
            events_.push_back(std::move(e));
    }
}

}  // namespace karaoke::net
