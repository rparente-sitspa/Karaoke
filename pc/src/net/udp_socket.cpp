#include "udp_socket.hpp"

// winsock2.h deve precedere gli altri header di rete.
#include <winsock2.h>

#include <mstcpip.h>
#include <ws2tcpip.h>

#ifndef SIO_UDP_CONNRESET
#define SIO_UDP_CONNRESET _WSAIOW(IOC_VENDOR, 12)
#endif

#include <mutex>

namespace karaoke::net {

namespace {

constexpr std::uintptr_t kInvalid = static_cast<std::uintptr_t>(INVALID_SOCKET);

void ensureWinsock() {
    static std::once_flag once;
    std::call_once(once, [] {
        WSADATA data;
        WSAStartup(MAKEWORD(2, 2), &data);
    });
}

SOCKET sock(std::uintptr_t h) {
    return static_cast<SOCKET>(h);
}

sockaddr_in toSockaddr(const Endpoint& e) {
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(e.ip);
    a.sin_port = htons(e.port);
    return a;
}

}  // namespace

UdpSocket::UdpSocket() : handle_(kInvalid) {
    ensureWinsock();
}

UdpSocket::~UdpSocket() {
    close();
}

SocketError UdpSocket::open(std::uint16_t port) {
    close();
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) {
        lastError_ = "socket() fallita: " + std::to_string(WSAGetLastError());
        return SocketError::Other;
    }
    BOOL exclusive = TRUE;
    setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&exclusive),
               sizeof(exclusive));
    // Su Windows un ICMP "porta irraggiungibile" fa fallire la recvfrom successiva con
    // WSAECONNRESET: con UDP non ha senso, si disattiva.
    BOOL noReset = FALSE;
    DWORD bytes = 0;
    WSAIoctl(s, SIO_UDP_CONNRESET, &noReset, sizeof(noReset), nullptr, 0, &bytes, nullptr, nullptr);

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(port);
    if (bind(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == SOCKET_ERROR) {
        const int err = WSAGetLastError();
        closesocket(s);
        if (err == WSAEADDRINUSE || err == WSAEACCES) {
            lastError_ = "porta " + std::to_string(port) + " già in uso";
            return SocketError::PortInUse;
        }
        lastError_ = "bind() fallita: " + std::to_string(err);
        return SocketError::Other;
    }
    handle_ = static_cast<std::uintptr_t>(s);
    lastError_.clear();
    return SocketError::None;
}

void UdpSocket::close() {
    if (handle_ != kInvalid) {
        closesocket(sock(handle_));
        handle_ = kInvalid;
    }
}

bool UdpSocket::isOpen() const {
    return handle_ != kInvalid;
}

std::uint16_t UdpSocket::localPort() const {
    if (!isOpen())
        return 0;
    sockaddr_in a{};
    int len = sizeof(a);
    if (getsockname(sock(handle_), reinterpret_cast<sockaddr*>(&a), &len) != 0)
        return 0;
    return ntohs(a.sin_port);
}

std::optional<std::size_t> UdpSocket::receive(std::span<std::uint8_t> buffer, Endpoint& from,
                                              std::chrono::milliseconds timeout) {
    if (!isOpen())
        return std::nullopt;
    WSAPOLLFD pfd{};
    pfd.fd = sock(handle_);
    pfd.events = POLLRDNORM;
    const int ready = WSAPoll(&pfd, 1, static_cast<INT>(timeout.count()));
    if (ready <= 0)
        return std::nullopt;

    sockaddr_in a{};
    int len = sizeof(a);
    const int n =
        recvfrom(sock(handle_), reinterpret_cast<char*>(buffer.data()),
                 static_cast<int>(buffer.size()), 0, reinterpret_cast<sockaddr*>(&a), &len);
    if (n == SOCKET_ERROR) {
        // WSAEMSGSIZE: datagramma più grande del buffer, quindi non è un pacchetto valido.
        return std::nullopt;
    }
    from.ip = ntohl(a.sin_addr.s_addr);
    from.port = ntohs(a.sin_port);
    return static_cast<std::size_t>(n);
}

bool UdpSocket::send(const Endpoint& to, std::span<const std::uint8_t> data) {
    if (!isOpen() || data.empty())
        return false;
    const sockaddr_in a = toSockaddr(to);
    const int n =
        sendto(sock(handle_), reinterpret_cast<const char*>(data.data()),
               static_cast<int>(data.size()), 0, reinterpret_cast<const sockaddr*>(&a), sizeof(a));
    return n == static_cast<int>(data.size());
}

std::optional<Endpoint> parseIpv4(const std::string& ip, std::uint16_t port) {
    in_addr a{};
    if (inet_pton(AF_INET, ip.c_str(), &a) != 1)
        return std::nullopt;
    return Endpoint{ntohl(a.s_addr), port};
}

}  // namespace karaoke::net
