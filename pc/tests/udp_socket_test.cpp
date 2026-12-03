#include "net/udp_socket.hpp"
#include "net/network_server.hpp"

#include <gtest/gtest.h>

#include <array>
#include <thread>

using namespace karaoke::net;
using namespace std::chrono_literals;
namespace kp = karaoke::protocol;

TEST(UdpSocket, PortaOccupata) {
    UdpSocket a;
    ASSERT_EQ(a.open(0), SocketError::None);
    const auto port = a.localPort();
    ASSERT_NE(port, 0);

    UdpSocket b;
    EXPECT_EQ(b.open(port), SocketError::PortInUse);
    EXPECT_FALSE(b.isOpen());

    a.close();
    EXPECT_EQ(b.open(port), SocketError::None);  // dopo la chiusura la porta è di nuovo libera
}

TEST(UdpSocket, InvioERicezioneLocale) {
    UdpSocket server, client;
    ASSERT_EQ(server.open(0), SocketError::None);
    ASSERT_EQ(client.open(0), SocketError::None);
    const auto to = parseIpv4("127.0.0.1", server.localPort());
    ASSERT_TRUE(to);

    const std::array<std::uint8_t, 3> msg{1, 2, 3};
    ASSERT_TRUE(client.send(*to, msg));
    std::array<std::uint8_t, 16> buf{};
    Endpoint from;
    const auto n = server.receive(buf, from, 1000ms);
    ASSERT_TRUE(n);
    EXPECT_EQ(*n, 3u);
    EXPECT_EQ(from.port, client.localPort());
    EXPECT_EQ(from.toString(), "127.0.0.1:" + std::to_string(client.localPort()));
}

TEST(UdpSocket, RicezioneConTimeout) {
    UdpSocket s;
    ASSERT_EQ(s.open(0), SocketError::None);
    std::array<std::uint8_t, 16> buf{};
    Endpoint from;
    EXPECT_FALSE(s.receive(buf, from, 10ms));
}

TEST(UdpSocket, IndirizziNonValidi) {
    EXPECT_FALSE(parseIpv4("", 1));
    EXPECT_FALSE(parseIpv4("300.1.1.1", 1));
    EXPECT_FALSE(parseIpv4("pc-di-casa", 1));
    EXPECT_EQ(parseIpv4("192.168.1.10", 7)->ip, 0xC0A8010Au);
}

TEST(NetworkServer, AccettaUnTelefonoELiberaLaPortaAllaChiusura) {
    NetworkServer server(nullptr);
    ASSERT_EQ(server.start(0, {'1', '2', '3', '4'}), SocketError::None);
    const auto port = server.port();

    UdpSocket phone;
    ASSERT_EQ(phone.open(0), SocketError::None);
    kp::Hello h;
    h.pin = {'1', '2', '3', '4'};
    h.name = "Test";
    std::array<std::uint8_t, kp::kHelloMaxSize> out{};
    const auto n = kp::writeHello(out, h);
    ASSERT_TRUE(phone.send(*parseIpv4("127.0.0.1", port), std::span(out.data(), n)));

    std::array<std::uint8_t, 64> in{};
    Endpoint from;
    const auto got = phone.receive(in, from, 1000ms);
    ASSERT_TRUE(got);
    EXPECT_TRUE(kp::parseWelcome(std::span(in.data(), *got)));

    // L'evento arriva al thread dell'interfaccia.
    std::vector<SessionEvent> events;
    for (int i = 0; i < 50 && events.empty(); ++i) {
        events = server.takeEvents();
        std::this_thread::sleep_for(10ms);
    }
    ASSERT_EQ(events.size(), 1u);
    EXPECT_EQ(events[0].name, "Test");

    server.stop();
    UdpSocket again;
    EXPECT_EQ(again.open(port), SocketError::None);
}

TEST(NetworkServer, PortaOccupataSegnalata) {
    UdpSocket other;
    ASSERT_EQ(other.open(0), SocketError::None);
    NetworkServer server(nullptr);
    EXPECT_EQ(server.start(other.localPort(), {'1', '2', '3', '4'}), SocketError::PortInUse);
    EXPECT_FALSE(server.isRunning());
    EXPECT_FALSE(server.lastErrorText().empty());
}
