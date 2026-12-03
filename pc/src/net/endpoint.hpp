#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace karaoke::net {

// Indirizzo IPv4 + porta, in ordine di host.
struct Endpoint {
    std::uint32_t ip = 0;
    std::uint16_t port = 0;

    friend bool operator==(const Endpoint&, const Endpoint&) = default;

    std::string toString() const {
        return std::to_string((ip >> 24) & 0xFF) + "." + std::to_string((ip >> 16) & 0xFF) + "." +
               std::to_string((ip >> 8) & 0xFF) + "." + std::to_string(ip & 0xFF) + ":" +
               std::to_string(port);
    }
};

struct EndpointHash {
    std::size_t operator()(const Endpoint& e) const noexcept {
        return std::hash<std::uint64_t>{}(static_cast<std::uint64_t>(e.ip) << 16 | e.port);
    }
};

}  // namespace karaoke::net
