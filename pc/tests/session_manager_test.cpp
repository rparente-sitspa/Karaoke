#include "net/session_manager.hpp"

#include <gtest/gtest.h>

#include <string>
#include <vector>

using namespace karaoke::net;
using namespace std::chrono_literals;
namespace kp = karaoke::protocol;

namespace {

struct Sent {
    Endpoint to;
    std::vector<std::uint8_t> data;
};

struct RecordingSink : AudioSink {
    std::vector<int> started, ended;
    std::vector<std::pair<int, std::uint32_t>> frames;
    void streamStarted(int slot) override { started.push_back(slot); }
    void frameReceived(int slot, const AudioFrame& f) override {
        frames.emplace_back(slot, f.sequence);
    }
    void streamEnded(int slot) override { ended.push_back(slot); }
};

class SessionManagerTest : public ::testing::Test {
protected:
    SessionManagerTest()
        : mgr(
              [this](const Endpoint& to, std::span<const std::uint8_t> d) {
                  sent.push_back({to, {d.begin(), d.end()}});
              },
              &sink, kp::Pin{'1', '2', '3', '4'}) {}

    static kp::Uuid uuid(int n) {
        kp::Uuid u{};
        u[0] = static_cast<std::uint8_t>(n);
        u[15] = 0xAB;
        return u;
    }
    static Endpoint ep(int n) { return {0xC0A80100u + static_cast<std::uint32_t>(n), 40000}; }

    void hello(int phone, const char* pin, Endpoint from = {}) {
        kp::Hello h;
        h.uuid = uuid(phone);
        h.pin = {pin[0], pin[1], pin[2], pin[3]};
        h.preset = kp::MicPreset::Unprocessed;
        const std::string name = "Telefono " + std::to_string(phone);
        h.name = name;
        std::array<std::uint8_t, kp::kHelloMaxSize> buf{};
        const auto n = kp::writeHello(buf, h);
        mgr.handlePacket(from.ip ? from : ep(phone), std::span(buf.data(), n), now);
    }

    void audio(int phone, std::uint32_t seq) {
        std::array<std::int16_t, kp::kFrameSamples> s{};
        s[0] = static_cast<std::int16_t>(seq);
        std::array<std::uint8_t, kp::kAudioSize> buf{};
        kp::writeAudio(buf, seq, s);
        mgr.handlePacket(ep(phone), buf, now);
    }

    void keepalive(int phone) {
        std::array<std::uint8_t, kp::kHeaderSize> buf{};
        kp::writeKeepalive(buf);
        mgr.handlePacket(ep(phone), buf, now);
    }

    void bye(int phone) {
        std::array<std::uint8_t, kp::kHeaderSize> buf{};
        kp::writeBye(buf);
        mgr.handlePacket(ep(phone), buf, now);
    }

    // Ultima risposta mandata a quell'indirizzo, escludendo i KEEPALIVE periodici.
    const Sent* lastReplyTo(const Endpoint& to) const {
        for (auto it = sent.rbegin(); it != sent.rend(); ++it) {
            if (it->to == to && !kp::isKeepalive(it->data))
                return &*it;
        }
        return nullptr;
    }
    std::optional<kp::Reject> lastReject(int phone) const {
        const Sent* s = lastReplyTo(ep(phone));
        return s ? kp::parseReject(s->data) : std::nullopt;
    }
    std::optional<kp::Welcome> lastWelcome(int phone) const {
        const Sent* s = lastReplyTo(ep(phone));
        return s ? kp::parseWelcome(s->data) : std::nullopt;
    }

    void advance(std::chrono::milliseconds d) {
        now += d;
        mgr.tick(now);
    }

    TimePoint now{};
    std::vector<Sent> sent;
    RecordingSink sink;
    SessionManager mgr;
};

}  // namespace

// --- Connessione diretta e PIN ---------------------------------------------------------------

TEST_F(SessionManagerTest, ConnessioneConDatiCorretti) {
    hello(1, "1234");
    const auto w = lastWelcome(1);
    ASSERT_TRUE(w);
    EXPECT_EQ(w->slot, 0);
    EXPECT_EQ(mgr.connectedCount(), 1);
    ASSERT_EQ(sink.started, std::vector<int>{0});

    const auto events = mgr.takeEvents();
    ASSERT_EQ(events.size(), 1u);
    EXPECT_EQ(events[0].kind, SessionEvent::Kind::Connected);
    EXPECT_EQ(events[0].name, "Telefono 1");
    EXPECT_EQ(events[0].preset, kp::MicPreset::Unprocessed);
}

TEST_F(SessionManagerTest, PinErrato) {
    hello(1, "0000");
    const auto r = lastReject(1);
    ASSERT_TRUE(r);
    EXPECT_EQ(r->reason, kp::RejectReason::WrongPin);
    EXPECT_EQ(mgr.connectedCount(), 0);
    EXPECT_TRUE(mgr.takeEvents().empty());
}

TEST_F(SessionManagerTest, VersioneNonCompatibile) {
    kp::Hello h;
    h.uuid = uuid(1);
    h.pin = {'1', '2', '3', '4'};
    h.name = "x";
    std::array<std::uint8_t, kp::kHelloMaxSize> buf{};
    const auto n = kp::writeHello(buf, h);
    buf[2] = kp::kVersion + 1;
    mgr.handlePacket(ep(1), std::span(buf.data(), n), now);
    const auto r = lastReject(1);
    ASSERT_TRUE(r);
    EXPECT_EQ(r->reason, kp::RejectReason::VersionMismatch);
}

TEST_F(SessionManagerTest, CambioPinNonDisconnetteITelefoniCollegati) {
    hello(1, "1234");
    mgr.setPin({'9', '9', '9', '9'});
    EXPECT_EQ(mgr.connectedCount(), 1);

    hello(2, "1234");
    EXPECT_EQ(lastReject(2)->reason, kp::RejectReason::WrongPin);
    hello(3, "9999");
    EXPECT_TRUE(lastWelcome(3));

    // Il telefono già collegato che rimanda HELLO con il vecchio PIN resta collegato.
    hello(1, "1234");
    EXPECT_TRUE(lastWelcome(1));
    EXPECT_EQ(mgr.connectedCount(), 2);
}

// --- Blocco dopo tentativi errati -------------------------------------------------------------

TEST_F(SessionManagerTest, QuintoPinErratoBloccaIlTelefono) {
    for (int i = 0; i < 4; ++i) {
        hello(1, "0000");
        EXPECT_EQ(lastReject(1)->reason, kp::RejectReason::WrongPin);
    }
    hello(1, "0000");
    auto r = lastReject(1);
    EXPECT_EQ(r->reason, kp::RejectReason::Blocked);
    EXPECT_EQ(r->retryAfterSeconds, 300);

    // Anche con il PIN giusto viene rifiutato finché dura il blocco.
    advance(60s);
    hello(1, "1234");
    r = lastReject(1);
    EXPECT_EQ(r->reason, kp::RejectReason::Blocked);
    EXPECT_EQ(r->retryAfterSeconds, 240);
    EXPECT_EQ(mgr.connectedCount(), 0);
}

TEST_F(SessionManagerTest, TentativiErratiNonConsecutiviNonBloccano) {
    for (int i = 0; i < 4; ++i)
        hello(1, "0000");
    hello(1, "1234");
    ASSERT_TRUE(lastWelcome(1));
    bye(1);
    for (int i = 0; i < 4; ++i)
        hello(1, "0000");
    EXPECT_EQ(lastReject(1)->reason, kp::RejectReason::WrongPin);
}

TEST_F(SessionManagerTest, AltriTelefoniNonCoinvolti) {
    for (int i = 0; i < 5; ++i)
        hello(1, "0000");
    ASSERT_EQ(lastReject(1)->reason, kp::RejectReason::Blocked);
    hello(2, "1234");
    EXPECT_TRUE(lastWelcome(2));
}

TEST_F(SessionManagerTest, FineDelBlocco) {
    for (int i = 0; i < 5; ++i)
        hello(1, "0000");
    advance(299s);
    hello(1, "1234");
    EXPECT_EQ(lastReject(1)->reason, kp::RejectReason::Blocked);
    advance(1s);
    hello(1, "1234");
    EXPECT_TRUE(lastWelcome(1));
}

TEST_F(SessionManagerTest, DopoLaFineDelBloccoIContatoriRipartonoDaZero) {
    for (int i = 0; i < 5; ++i)
        hello(1, "0000");
    advance(300s);
    hello(1, "0000");
    EXPECT_EQ(lastReject(1)->reason, kp::RejectReason::WrongPin);
}

// --- Limite di quattro telefoni ------------------------------------------------------------

TEST_F(SessionManagerTest, QuintoTelefonoRifiutato) {
    for (int p = 1; p <= 4; ++p) {
        hello(p, "1234");
        EXPECT_EQ(lastWelcome(p)->slot, p - 1);
    }
    hello(5, "1234");
    EXPECT_EQ(lastReject(5)->reason, kp::RejectReason::ServerFull);
    EXPECT_EQ(mgr.connectedCount(), 4);

    bye(2);
    hello(5, "1234");
    EXPECT_EQ(lastWelcome(5)->slot, 1);  // riusa il posto liberato
}

// --- Identificativo univoco ----------------------------------------------------------------

TEST_F(SessionManagerTest, TelefonoGiaCollegatoDaNuovoIndirizzo) {
    hello(1, "1234");
    const Endpoint newAddr{0x0A000005, 50000};
    hello(1, "1234", newAddr);
    EXPECT_EQ(mgr.connectedCount(), 1);
    EXPECT_EQ(mgr.session(0)->endpoint, newAddr);
    // Una sola connessione segnalata alla finestra.
    EXPECT_EQ(mgr.takeEvents().size(), 1u);
}

TEST_F(SessionManagerTest, NuovoIdentificativoDallaStessaReteEUnTelefonoNuovo) {
    hello(1, "1234");
    // Reinstallazione: nuovo UUID dallo stesso indirizzo.
    kp::Hello h;
    h.uuid = uuid(42);
    h.pin = {'1', '2', '3', '4'};
    h.name = "Reinstallato";
    std::array<std::uint8_t, kp::kHelloMaxSize> buf{};
    const auto n = kp::writeHello(buf, h);
    mgr.handlePacket(ep(1), std::span(buf.data(), n), now);

    EXPECT_EQ(mgr.connectedCount(), 1);
    const auto events = mgr.takeEvents();
    ASSERT_EQ(events.size(), 3u);  // connesso, vecchio scollegato, nuovo connesso
    EXPECT_EQ(events[1].kind, SessionEvent::Kind::Disconnected);
    EXPECT_EQ(events[2].kind, SessionEvent::Kind::Connected);
    EXPECT_EQ(events[2].uuid, uuid(42));
}

// --- Segnale di vita e timeout -----------------------------------------------------------------

TEST_F(SessionManagerTest, TelefonoSparito) {
    hello(1, "1234");
    mgr.takeEvents();
    advance(2999ms);
    EXPECT_EQ(mgr.connectedCount(), 1);
    advance(1ms);
    EXPECT_EQ(mgr.connectedCount(), 0);
    EXPECT_EQ(sink.ended, std::vector<int>{0});
    const auto events = mgr.takeEvents();
    ASSERT_EQ(events.size(), 1u);
    EXPECT_EQ(events[0].kind, SessionEvent::Kind::Disconnected);
    EXPECT_EQ(events[0].reason, DisconnectReason::Timeout);

    hello(2, "1234");  // il posto è libero
    EXPECT_EQ(lastWelcome(2)->slot, 0);
}

TEST_F(SessionManagerTest, BreveCaloDiRete) {
    hello(1, "1234");
    advance(2500ms);
    keepalive(1);
    advance(2500ms);
    audio(1, 0);
    advance(2500ms);
    EXPECT_EQ(mgr.connectedCount(), 1);
    EXPECT_TRUE(sink.ended.empty());
}

TEST_F(SessionManagerTest, IlPcMandaKeepalivePeriodici) {
    hello(1, "1234");
    sent.clear();
    for (int i = 0; i < 10; ++i) {
        advance(100ms);
        keepalive(1);
    }
    int keepalives = 0;
    for (const auto& s : sent)
        keepalives += kp::isKeepalive(s.data) && s.to == ep(1);
    EXPECT_EQ(keepalives, 2);  // ogni 500 ms
}

TEST_F(SessionManagerTest, PacchettiDaChiNonECollegatoRicevonoSessioneNonAttiva) {
    audio(1, 0);
    EXPECT_EQ(lastReject(1)->reason, kp::RejectReason::NotConnected);
    sent.clear();
    audio(1, 1);  // limitato: niente seconda risposta subito
    EXPECT_TRUE(sent.empty());
    advance(500ms);
    keepalive(1);
    EXPECT_EQ(lastReject(1)->reason, kp::RejectReason::NotConnected);
    sent.clear();
    bye(1);  // BYE da sconosciuto: ignorato
    EXPECT_TRUE(sent.empty());
}

TEST_F(SessionManagerTest, ByeChiudeSubito) {
    hello(1, "1234");
    mgr.takeEvents();
    bye(1);
    EXPECT_EQ(mgr.connectedCount(), 0);
    const auto events = mgr.takeEvents();
    ASSERT_EQ(events.size(), 1u);
    EXPECT_EQ(events[0].reason, DisconnectReason::Bye);
}

TEST_F(SessionManagerTest, DisconnectAllAvvisaITelefoni) {
    hello(1, "1234");
    hello(2, "1234");
    mgr.disconnectAll();
    EXPECT_EQ(mgr.connectedCount(), 0);
    EXPECT_EQ(lastReject(1)->reason, kp::RejectReason::NotConnected);
    EXPECT_EQ(lastReject(2)->reason, kp::RejectReason::NotConnected);
}

// --- Pacchetti audio numerati ------------------------------------------------------------------

TEST_F(SessionManagerTest, PacchettiDuplicatiOTardiviScartati) {
    hello(1, "1234");
    for (std::uint32_t s : {0u, 1u, 1u, 3u, 2u, 4u, 0u, 10u, 9u})
        audio(1, s);
    const std::vector<std::pair<int, std::uint32_t>> expected{
        {0, 0}, {0, 1}, {0, 3}, {0, 4}, {0, 10}};
    EXPECT_EQ(sink.frames, expected);
    EXPECT_EQ(mgr.session(0)->framesReceived, 5u);
    EXPECT_EQ(mgr.session(0)->framesDiscarded, 4u);
}

TEST_F(SessionManagerTest, SequenzaCheFaIlGiroDelContatore) {
    hello(1, "1234");
    for (std::uint32_t s : {0xFFFFFFFEu, 0xFFFFFFFFu, 0u, 1u, 0xFFFFFFFFu})
        audio(1, s);
    ASSERT_EQ(sink.frames.size(), 4u);
    EXPECT_EQ(sink.frames.back().second, 1u);
}

TEST_F(SessionManagerTest, RiconnessioneRipartendoDaZero) {
    hello(1, "1234");
    audio(1, 500);
    hello(1, "1234");  // il telefono si è riconnesso e riparte dalla sequenza 0
    audio(1, 0);
    ASSERT_EQ(sink.frames.size(), 2u);
    EXPECT_EQ(sink.frames[1].second, 0u);
    EXPECT_EQ(sink.started, (std::vector<int>{0, 0}));
}
