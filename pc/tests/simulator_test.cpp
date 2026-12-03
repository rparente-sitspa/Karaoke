// Task 6.1: il simulatore viene accettato dal gestore delle sessioni e i suoi blocchi arrivano
// nella coda dello slot.

#include <gtest/gtest.h>

#include <chrono>
#include <cstdio>
#include <fstream>
#include <thread>

#include "audio/frame_router.hpp"
#include "net/network_server.hpp"
#include "phone_simulator.hpp"

using namespace karaoke;
using namespace std::chrono_literals;
namespace kp = karaoke::protocol;

namespace {

constexpr kp::Pin kPin{'4', '2', '4', '2'};

// Porta libera scelta dal sistema: apre e chiude un socket su porta 0.
std::uint16_t freePort() {
    net::UdpSocket s;
    s.open(0);
    return s.localPort();
}

sim::SimConfig phoneConfig(std::uint16_t port, std::uint8_t id) {
    sim::SimConfig c;
    c.server = *net::parseIpv4("127.0.0.1", port);
    c.pin = kPin;
    c.uuid.fill(id);
    c.name = "Sim " + std::to_string(id);
    c.preset = kp::MicPreset::VoicePerformance;
    return c;
}

}  // namespace

TEST(Simulatore, ConnessoEBlocchiInCoda) {
    audio::FrameRouter router;
    net::NetworkServer server(&router);
    const auto port = freePort();
    ASSERT_EQ(server.start(port, kPin), net::SocketError::None);

    auto cfg = phoneConfig(port, 7);
    cfg.toneHz = 1000.0;
    sim::PhoneSimulator phone(cfg);
    ASSERT_TRUE(phone.start());
    ASSERT_TRUE(phone.waitFor(sim::SimState::Connected, 2000ms));
    EXPECT_EQ(phone.slot(), 0);

    // L'evento di connessione riporta nome e preset del telefono.
    bool sawConnect = false;
    for (const auto& e : server.takeEvents()) {
        if (e.kind == net::SessionEvent::Kind::Connected) {
            EXPECT_EQ(e.slot, 0);
            EXPECT_EQ(e.name, "Sim 7");
            EXPECT_EQ(e.preset, kp::MicPreset::VoicePerformance);
            sawConnect = true;
        }
    }
    EXPECT_TRUE(sawConnect);

    // Circa 300 ms di audio: i blocchi arrivano in ordine e con il tono (non silenzio).
    auto& slot = router.slot(0);
    std::vector<net::AudioFrame> frames;
    const auto until = std::chrono::steady_clock::now() + 2s;
    while (frames.size() < 30 && std::chrono::steady_clock::now() < until) {
        net::AudioFrame f;
        while (slot.queue.pop(f))
            frames.push_back(f);
        std::this_thread::sleep_for(5ms);
    }
    ASSERT_GE(frames.size(), 30u);
    EXPECT_TRUE(slot.active.load());
    for (std::size_t i = 0; i < frames.size(); ++i) {
        EXPECT_EQ(frames[i].sequence, i);
    }
    int peak = 0;
    for (auto s : frames[5].samples)
        peak = std::max(peak, std::abs(static_cast<int>(s)));
    EXPECT_GT(peak, 5000);

    // Il simulatore resta connesso grazie ai KEEPALIVE del PC anche oltre il timeout di 3 s?
    // Lo verifica il test di integrazione (6.2); qui basta il BYE.
    phone.disconnect();
    const auto byeUntil = std::chrono::steady_clock::now() + 1s;
    while (slot.active.load() && std::chrono::steady_clock::now() < byeUntil)
        std::this_thread::sleep_for(5ms);
    EXPECT_FALSE(slot.active.load());
    server.stop();
}

TEST(Simulatore, PerditeSaltanoSequenze) {
    audio::FrameRouter router;
    net::NetworkServer server(&router);
    const auto port = freePort();
    ASSERT_EQ(server.start(port, kPin), net::SocketError::None);

    auto cfg = phoneConfig(port, 9);
    cfg.lossPercent = 30.0;
    cfg.jitterMs = 15.0;
    sim::PhoneSimulator phone(cfg);
    ASSERT_TRUE(phone.start());
    ASSERT_TRUE(phone.waitFor(sim::SimState::Connected, 2000ms));

    std::this_thread::sleep_for(500ms);
    phone.disconnect();
    std::this_thread::sleep_for(50ms);

    auto& slot = router.slot(0);
    std::vector<std::uint32_t> seqs;
    net::AudioFrame f;
    while (slot.queue.pop(f))
        seqs.push_back(f.sequence);
    ASSERT_GT(seqs.size(), 10u);
    EXPECT_GT(phone.framesLost(), 0u);
    // Il gestore delle sessioni scarta i tardivi: in coda le sequenze sono strettamente crescenti,
    // con buchi dove il simulatore ha "perso" pacchetti.
    bool gap = false;
    for (std::size_t i = 1; i < seqs.size(); ++i) {
        EXPECT_GT(seqs[i], seqs[i - 1]);
        if (seqs[i] > seqs[i - 1] + 1)
            gap = true;
    }
    EXPECT_TRUE(gap);
    server.stop();
}

TEST(Simulatore, PinErratoRifiutato) {
    audio::FrameRouter router;
    net::NetworkServer server(&router);
    const auto port = freePort();
    ASSERT_EQ(server.start(port, kPin), net::SocketError::None);

    auto cfg = phoneConfig(port, 3);
    cfg.pin = {'0', '0', '0', '0'};
    sim::PhoneSimulator phone(cfg);
    ASSERT_TRUE(phone.start());
    ASSERT_TRUE(phone.waitFor(sim::SimState::Rejected, 2000ms));
    EXPECT_EQ(phone.lastReject(), kp::RejectReason::WrongPin);
    EXPECT_FALSE(router.slot(0).active.load());
    server.stop();
}

TEST(Simulatore, PcAssenteNonRaggiungibile) {
    auto cfg = phoneConfig(freePort(), 1);  // nessuno ascolta
    sim::PhoneSimulator phone(cfg);
    ASSERT_TRUE(phone.start());
    EXPECT_FALSE(phone.waitFor(sim::SimState::Unreachable, 2500ms));
    EXPECT_TRUE(phone.waitFor(sim::SimState::Unreachable, 1500ms));
}

TEST(Simulatore, LeggeWavMono48k) {
    const std::string path = testing::TempDir() + "sim_test.wav";
    {
        std::ofstream out(path, std::ios::binary);
        auto put32 = [&](std::uint32_t v) { out.write(reinterpret_cast<const char*>(&v), 4); };
        auto put16 = [&](std::uint16_t v) { out.write(reinterpret_cast<const char*>(&v), 2); };
        out.write("RIFF", 4);
        put32(36 + 6);
        out.write("WAVEfmt ", 8);
        put32(16);
        put16(1);
        put16(1);
        put32(48000);
        put32(96000);
        put16(2);
        put16(16);
        out.write("data", 4);
        put32(6);
        put16(1);
        put16(0xFFFF);
        put16(1000);
    }
    std::string error;
    const auto s = sim::readWav48kMono(path, error);
    ASSERT_TRUE(s.has_value()) << error;
    EXPECT_EQ(*s, (std::vector<std::int16_t>{1, -1, 1000}));
    std::remove(path.c_str());
}
