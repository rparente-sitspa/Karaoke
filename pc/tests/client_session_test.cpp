// Logica di connessione del telefono (header condiviso con l'app Android), con orologio finto e
// contro il vero gestore delle sessioni del PC.

#include <gtest/gtest.h>

#include <karaoke/client_session.hpp>
#include <vector>

#include "net/session_manager.hpp"

using namespace karaoke;
using namespace std::chrono_literals;
namespace kp = karaoke::protocol;
using kp::ClientSession;
using kp::ClientState;

namespace {

struct Wire {
    std::vector<std::vector<std::uint8_t>> sent;
    ClientSession::Send fn() {
        return [this](std::span<const std::uint8_t> b) { sent.emplace_back(b.begin(), b.end()); };
    }
    int count(kp::MsgType t) const {
        int n = 0;
        for (const auto& p : sent)
            if (kp::detail::hasType(p, t))
                ++n;
        return n;
    }
};

ClientSession::Params params(std::uint8_t id = 1, kp::Pin pin = {'1', '2', '3', '4'}) {
    ClientSession::Params p;
    p.uuid.fill(id);
    p.pin = pin;
    p.preset = kp::MicPreset::VoicePerformance;
    p.name = "Pixel 7";
    return p;
}

std::vector<std::uint8_t> welcome(std::uint8_t slot) {
    std::vector<std::uint8_t> b(kp::kWelcomeSize);
    kp::writeWelcome(b, {slot});
    return b;
}

std::vector<std::uint8_t> reject(kp::RejectReason r, std::uint16_t secs = 0) {
    std::vector<std::uint8_t> b(kp::kRejectSize);
    kp::Reject m;
    m.reason = r;
    m.retryAfterSeconds = secs;
    kp::writeReject(b, m);
    return b;
}

std::vector<std::uint8_t> keepalive() {
    std::vector<std::uint8_t> b(kp::kHeaderSize);
    kp::writeKeepalive(b);
    return b;
}

const std::array<std::int16_t, kp::kFrameSamples> kSilence{};

}  // namespace

TEST(SessioneTelefono, HelloOgni500msPoiNonRaggiungibileDopo3s) {
    Wire w;
    ClientSession c(w.fn());
    ClientSession::TimePoint t{};
    c.connect(params(), t);
    EXPECT_EQ(c.state(), ClientState::Connecting);
    for (int ms = 10; ms < 3000; ms += 10)
        c.tick(t + std::chrono::milliseconds(ms));
    EXPECT_EQ(w.count(kp::MsgType::Hello), 6);  // a 0, 500, …, 2500 ms
    EXPECT_EQ(c.state(), ClientState::Connecting);
    c.tick(t + 3000ms);
    EXPECT_EQ(c.state(), ClientState::Unreachable);
    EXPECT_TRUE(kp::isTerminal(c.state()));
    // Il primo HELLO porta UUID, PIN, preset e nome.
    const auto h = kp::parseHello(w.sent.front());
    ASSERT_TRUE(h);
    EXPECT_EQ(h->name, "Pixel 7");
    EXPECT_EQ(h->preset, kp::MicPreset::VoicePerformance);
}

TEST(SessioneTelefono, RifiutiMostranoIlMotivoESiFermano) {
    const std::pair<kp::RejectReason, ClientState> cases[] = {
        {kp::RejectReason::WrongPin, ClientState::WrongPin},
        {kp::RejectReason::ServerFull, ClientState::ServerFull},
        {kp::RejectReason::Blocked, ClientState::Blocked},
        {kp::RejectReason::VersionMismatch, ClientState::VersionMismatch},
    };
    for (const auto& [reason, state] : cases) {
        Wire w;
        ClientSession c(w.fn());
        ClientSession::TimePoint t{};
        c.connect(params(), t);
        c.onPacket(reject(reason, reason == kp::RejectReason::Blocked ? 287 : 0), t + 5ms);
        EXPECT_EQ(c.state(), state);
        c.tick(t + 2s);  // nessun nuovo tentativo
        EXPECT_EQ(w.count(kp::MsgType::Hello), 1);
        if (reason == kp::RejectReason::Blocked)
            EXPECT_EQ(c.retryAfterSeconds(), 287);
    }
}

TEST(SessioneTelefono, ConnessoAudioNumeratoEKeepaliveSeMicrofonoFermo) {
    Wire w;
    ClientSession c(w.fn());
    ClientSession::TimePoint t{};
    c.connect(params(), t);
    EXPECT_FALSE(c.sendAudio(kSilence, t));  // non ancora connesso
    c.onPacket(welcome(2), t + 3ms);
    EXPECT_EQ(c.state(), ClientState::Connected);
    EXPECT_EQ(c.slot(), 2);
    for (int i = 0; i < 3; ++i)
        EXPECT_TRUE(c.sendAudio(kSilence, t + 10ms * (i + 1)));
    std::vector<std::uint32_t> seqs;
    for (const auto& p : w.sent)
        if (auto a = kp::parseAudio(p))
            seqs.push_back(a->sequence);
    EXPECT_EQ(seqs, (std::vector<std::uint32_t>{0, 1, 2}));

    // Microfono fermo, il PC manda KEEPALIVE: il telefono manda KEEPALIVE ogni 500 ms.
    for (int ms = 40; ms <= 1600; ms += 10) {
        if (ms % 500 == 0)
            c.onPacket(keepalive(), t + std::chrono::milliseconds(ms));
        c.tick(t + std::chrono::milliseconds(ms));
    }
    EXPECT_EQ(c.state(), ClientState::Connected);
    EXPECT_EQ(w.count(kp::MsgType::Keepalive), 3);
}

TEST(SessioneTelefono, PcSparitoRiconnessioneOgniSecondoESequenzaDaZero) {
    Wire w;
    ClientSession c(w.fn());
    ClientSession::TimePoint t{};
    c.connect(params(), t);
    c.onPacket(welcome(0), t);
    for (int i = 0; i < 100; ++i)
        c.sendAudio(kSilence, t + 10ms * i);
    EXPECT_EQ(c.nextSequence(), 100u);

    // Nessun pacchetto dal PC per 3 s.
    c.tick(t + 2999ms);
    EXPECT_EQ(c.state(), ClientState::Connected);
    c.tick(t + 3000ms);
    EXPECT_EQ(c.state(), ClientState::Reconnecting);
    const int hellos = w.count(kp::MsgType::Hello);
    for (int ms = 3010; ms <= 6000; ms += 10)
        c.tick(t + std::chrono::milliseconds(ms));
    EXPECT_EQ(w.count(kp::MsgType::Hello), hellos + 3);  // ogni secondo, senza arrendersi
    EXPECT_FALSE(kp::isTerminal(c.state()));

    c.onPacket(welcome(1), t + 6500ms);
    EXPECT_EQ(c.state(), ClientState::Connected);
    EXPECT_EQ(c.nextSequence(), 0u);
}

TEST(SessioneTelefono, RejectSessioneNonAttivaRimandaSubitoHello) {
    Wire w;
    ClientSession c(w.fn());
    ClientSession::TimePoint t{};
    c.connect(params(), t);
    c.onPacket(welcome(0), t);
    c.onPacket(reject(kp::RejectReason::NotConnected), t + 1s);
    EXPECT_EQ(c.state(), ClientState::Reconnecting);
    EXPECT_EQ(w.count(kp::MsgType::Hello), 2);
}

TEST(SessioneTelefono, DisconnettiMandaByeENonRiprova) {
    Wire w;
    ClientSession c(w.fn());
    ClientSession::TimePoint t{};
    c.connect(params(), t);
    c.onPacket(welcome(0), t);
    c.disconnect();
    EXPECT_EQ(c.state(), ClientState::Disconnected);
    EXPECT_EQ(w.count(kp::MsgType::Bye), 1);
    c.tick(t + 10s);
    c.onPacket(welcome(0), t + 10s);  // risposte tardive ignorate
    EXPECT_EQ(c.state(), ClientState::Disconnected);
    EXPECT_EQ(w.count(kp::MsgType::Hello), 1);
}

TEST(SessioneTelefono, CambioReteRimandaHello) {
    Wire w;
    ClientSession c(w.fn());
    ClientSession::TimePoint t{};
    c.connect(params(), t);
    c.onPacket(welcome(0), t);
    c.networkChanged(t + 1s);
    EXPECT_EQ(c.state(), ClientState::Reconnecting);
    EXPECT_EQ(w.count(kp::MsgType::Hello), 2);
}

// Contro il vero SessionManager del PC: PIN sbagliato, poi giusto, audio, BYE.
TEST(SessioneTelefono, ControIlGestoreDelPc) {
    std::vector<std::vector<std::uint8_t>> toPhone;
    net::SessionManager pc(
        [&](const net::Endpoint&, std::span<const std::uint8_t> b) {
            toPhone.emplace_back(b.begin(), b.end());
        },
        nullptr, {'4', '8', '2', '1'});
    const net::Endpoint phoneAddr{0xC0A80105, 40000};
    net::TimePoint t{};

    ClientSession c([&](std::span<const std::uint8_t> b) { pc.handlePacket(phoneAddr, b, t); });
    auto deliver = [&] {
        for (const auto& p : toPhone)
            c.onPacket(p, t);
        toPhone.clear();
    };

    c.connect(params(1, {'0', '0', '0', '0'}), t);
    deliver();
    EXPECT_EQ(c.state(), ClientState::WrongPin);

    c.connect(params(1, {'4', '8', '2', '1'}), t);
    deliver();
    ASSERT_EQ(c.state(), ClientState::Connected);
    for (int i = 0; i < 5; ++i)
        c.sendAudio(kSilence, t);
    EXPECT_EQ(pc.session(0)->framesReceived, 5u);
    c.disconnect();
    EXPECT_FALSE(pc.session(0).has_value());
}
