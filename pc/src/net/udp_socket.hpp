#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <span>
#include <string>

#include "endpoint.hpp"

namespace karaoke::net {

enum class SocketError { None, PortInUse, Other };

// Socket UDP IPv4 (Winsock). Inizializza Winsock alla prima istanza.
class UdpSocket {
public:
    UdpSocket();
    ~UdpSocket();
    UdpSocket(const UdpSocket&) = delete;
    UdpSocket& operator=(const UdpSocket&) = delete;

    // Ascolta su tutte le interfacce. La porta è in uso esclusivo: se un'altra applicazione la
    // usa già, restituisce PortInUse (spec pc-control-panel, "Porta occupata").
    // port = 0 sceglie una porta libera (utile per test e simulatore).
    SocketError open(std::uint16_t port);
    void close();
    bool isOpen() const;
    std::uint16_t localPort() const;
    std::string lastErrorText() const { return lastError_; }

    // Attende al massimo `timeout`. Restituisce i byte ricevuti, oppure nullopt se scade il tempo,
    // il socket è chiuso o c'è un errore.
    std::optional<std::size_t> receive(std::span<std::uint8_t> buffer, Endpoint& from,
                                       std::chrono::milliseconds timeout);
    bool send(const Endpoint& to, std::span<const std::uint8_t> data);

private:
    std::uintptr_t handle_;
    std::string lastError_;
};

// Converte "192.168.1.10" in Endpoint. nullopt se l'indirizzo non è IPv4 valido.
std::optional<Endpoint> parseIpv4(const std::string& ip, std::uint16_t port);

}  // namespace karaoke::net
