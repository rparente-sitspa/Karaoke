// Task 6.2: rete e catena audio del PC (con uscita fittizia su file) e telefoni simulati.
// Scenari: flusso audio, BYE, timeout, PIN errato e blocco, quinto telefono, riavvio del PC.

#include <gtest/gtest.h>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <memory>
#include <thread>
#include <vector>

#include "audio/frame_router.hpp"
#include "audio/mixer.hpp"
#include "file_output.hpp"
#include "net/network_server.hpp"
#include "phone_simulator.hpp"

using namespace karaoke;
using namespace std::chrono_literals;
namespace kp = karaoke::protocol;
using Clock = std::chrono::steady_clock;

namespace {

constexpr kp::Pin kPin{'4', '8', '2', '1'};

std::uint16_t freePort() {
    net::UdpSocket s;
    s.open(0);
    return s.localPort();
}

// PC completo senza finestra: rete → code → mixer → file.
struct PcRig {
    audio::FrameRouter router;
    net::NetworkServer server{&router};
    audio::Mixer mixer{router};
    std::string wavPath;
    test::FileOutput output;
    std::uint16_t port = freePort();
    std::vector<net::SessionEvent> events;

    explicit PcRig(const std::string& name)
        : wavPath(testing::TempDir() + name + ".wav"), output(mixer, wavPath) {}

    ~PcRig() {
        output.stop();
        server.stop();
        std::remove(wavPath.c_str());
    }

    void start() {
        ASSERT_EQ(server.start(port, kPin), net::SocketError::None);
        output.start();
    }

    sim::SimConfig phone(std::uint8_t id, double toneHz = 440.0) const {
        sim::SimConfig c;
        c.server = *net::parseIpv4("127.0.0.1", port);
        c.pin = kPin;
        c.uuid.fill(id);
        c.name = "Telefono " + std::to_string(id);
        c.toneHz = toneHz;
        c.seed = id;
        return c;
    }

    // Attende un evento di disconnessione per lo slot; restituisce il motivo.
    std::optional<net::DisconnectReason> waitDisconnect(int slot, std::chrono::milliseconds max) {
        const auto until = Clock::now() + max;
        do {
            for (auto& e : server.takeEvents())
                events.push_back(e);
            for (const auto& e : events) {
                if (e.kind == net::SessionEvent::Kind::Disconnected && e.slot == slot)
                    return e.reason;
            }
            std::this_thread::sleep_for(10ms);
        } while (Clock::now() < until);
        return std::nullopt;
    }
};

double rms(const std::vector<std::int16_t>& s, std::size_t fromBlock, std::size_t toBlock) {
    const std::size_t a = fromBlock * kp::kFrameSamples;
    const std::size_t b = std::min(toBlock * kp::kFrameSamples, s.size());
    if (b <= a)
        return 0.0;
    double sum = 0.0;
    for (std::size_t i = a; i < b; ++i)
        sum += static_cast<double>(s[i]) * s[i];
    return std::sqrt(sum / static_cast<double>(b - a)) / 32768.0;
}

}  // namespace

TEST(Integrazione, AudioNelMixPoiByeETimeout) {
    PcRig pc("integrazione_flusso");
    pc.start();

    sim::PhoneSimulator a(pc.phone(1, 440.0));
    sim::PhoneSimulator b(pc.phone(2, 660.0));
    ASSERT_TRUE(a.start());
    ASSERT_TRUE(a.waitFor(sim::SimState::Connected, 2000ms));
    ASSERT_TRUE(b.start());
    ASSERT_TRUE(b.waitFor(sim::SimState::Connected, 2000ms));
    EXPECT_EQ(a.slot(), 0);
    EXPECT_EQ(b.slot(), 1);

    // Dopo l'avvio del buffer, due toni da 0,3 nel mix: RMS atteso ≈ 0,3.
    std::this_thread::sleep_for(500ms);
    const auto talkFrom = pc.output.blocks();
    std::this_thread::sleep_for(1000ms);
    const auto talkTo = pc.output.blocks();
    EXPECT_GT(pc.mixer.controls(0).peakDb.load(), -20.0f);
    EXPECT_GT(pc.mixer.controls(1).peakDb.load(), -20.0f);

    // BYE: il PC libera subito lo slot.
    a.disconnect();
    EXPECT_EQ(pc.waitDisconnect(0, 500ms), net::DisconnectReason::Bye);
    EXPECT_FALSE(pc.router.slot(0).active.load());

    // Il telefono sparisce senza BYE: il PC lo chiude dopo 3 s di silenzio.
    const auto vanished = Clock::now();
    b.vanish();
    EXPECT_EQ(pc.waitDisconnect(1, 4500ms), net::DisconnectReason::Timeout);
    const auto waited = Clock::now() - vanished;
    EXPECT_GE(waited, 2900ms);
    EXPECT_LE(waited, 3600ms);
    EXPECT_FALSE(pc.router.slot(1).active.load());

    // Nessun telefono: il mix torna al silenzio.
    std::this_thread::sleep_for(200ms);
    const auto quietFrom = pc.output.blocks();
    std::this_thread::sleep_for(300ms);
    const auto quietTo = pc.output.blocks();
    pc.output.stop();

    std::string error;
    const auto wav = sim::readWav48kMono(pc.wavPath, error);
    ASSERT_TRUE(wav.has_value()) << error;
    const double talk = rms(*wav, talkFrom, talkTo);
    EXPECT_GT(talk, 0.2) << "mix con due telefoni";
    EXPECT_LT(talk, 0.45);
    EXPECT_LT(rms(*wav, quietFrom, quietTo), 0.001) << "mix senza telefoni";
}

TEST(Integrazione, PinErratoPoiBlocco) {
    PcRig pc("integrazione_pin");
    pc.start();

    auto wrong = pc.phone(5);
    wrong.pin = {'0', '0', '0', '0'};
    sim::PhoneSimulator phone(wrong);
    for (int attempt = 1; attempt < kp::kMaxPinAttempts; ++attempt) {
        ASSERT_TRUE(phone.start());
        ASSERT_TRUE(phone.waitFor(sim::SimState::Rejected, 2000ms)) << "tentativo " << attempt;
        EXPECT_EQ(phone.lastReject(), kp::RejectReason::WrongPin);
    }
    // Quinto errore consecutivo: blocco per 300 s.
    ASSERT_TRUE(phone.start());
    ASSERT_TRUE(phone.waitFor(sim::SimState::Rejected, 2000ms));
    EXPECT_EQ(phone.lastReject(), kp::RejectReason::Blocked);
    EXPECT_EQ(phone.retryAfterSeconds(), kp::kBlockSeconds);

    // Bloccato anche con il PIN giusto.
    sim::PhoneSimulator sameRight(pc.phone(5));
    ASSERT_TRUE(sameRight.start());
    ASSERT_TRUE(sameRight.waitFor(sim::SimState::Rejected, 2000ms));
    EXPECT_EQ(sameRight.lastReject(), kp::RejectReason::Blocked);
    EXPECT_GT(sameRight.retryAfterSeconds(), 0);
    EXPECT_LE(sameRight.retryAfterSeconds(), kp::kBlockSeconds);

    // Gli altri telefoni non sono toccati.
    sim::PhoneSimulator other(pc.phone(6));
    ASSERT_TRUE(other.start());
    EXPECT_TRUE(other.waitFor(sim::SimState::Connected, 2000ms));
}

TEST(Integrazione, QuintoTelefonoRifiutato) {
    PcRig pc("integrazione_pieno");
    pc.start();

    std::vector<std::unique_ptr<sim::PhoneSimulator>> phones;
    for (std::uint8_t id = 1; id <= kp::kMaxPhones; ++id) {
        phones.push_back(std::make_unique<sim::PhoneSimulator>(pc.phone(id)));
        ASSERT_TRUE(phones.back()->start());
        ASSERT_TRUE(phones.back()->waitFor(sim::SimState::Connected, 2000ms));
        EXPECT_EQ(phones.back()->slot(), id - 1);
    }

    sim::PhoneSimulator fifth(pc.phone(9));
    ASSERT_TRUE(fifth.start());
    ASSERT_TRUE(fifth.waitFor(sim::SimState::Rejected, 2000ms));
    EXPECT_EQ(fifth.lastReject(), kp::RejectReason::ServerFull);

    // Gli altri quattro restano connessi; liberato uno slot, il quinto entra al suo posto.
    for (const auto& p : phones)
        EXPECT_EQ(p->state(), sim::SimState::Connected);
    phones[2]->disconnect();
    ASSERT_EQ(pc.waitDisconnect(2, 500ms), net::DisconnectReason::Bye);
    ASSERT_TRUE(fifth.start());
    ASSERT_TRUE(fifth.waitFor(sim::SimState::Connected, 2000ms));
    EXPECT_EQ(fifth.slot(), 2);
}

TEST(Integrazione, TelefonoRestaConnessoERiprendeDopoRiavvioPc) {
    PcRig pc("integrazione_riavvio");
    pc.start();

    sim::PhoneSimulator phone(pc.phone(3));
    ASSERT_TRUE(phone.start());
    ASSERT_TRUE(phone.waitFor(sim::SimState::Connected, 2000ms));

    // Oltre il timeout di 3 s: i KEEPALIVE e l'audio tengono viva la sessione da entrambi i lati.
    std::this_thread::sleep_for(3500ms);
    EXPECT_EQ(phone.state(), sim::SimState::Connected);
    EXPECT_FALSE(pc.waitDisconnect(0, 10ms).has_value());

    // Il PC si ferma: il telefono lo sa subito (REJECT NotConnected) e prova a ricollegarsi.
    pc.server.stop();
    ASSERT_TRUE(phone.waitFor(sim::SimState::Reconnecting, 1000ms));

    // Il PC riparte sulla stessa porta: il telefono rientra da solo entro ~1 s.
    ASSERT_EQ(pc.server.start(pc.port, kPin), net::SocketError::None);
    EXPECT_TRUE(phone.waitFor(sim::SimState::Connected, 2500ms));
    EXPECT_TRUE(pc.router.slot(0).active.load());
}
