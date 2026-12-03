// Gruppo 8: impostazioni (8.5), scelta dell'IP (8.2) e lista dei telefoni (8.4), senza finestra.

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <thread>

#include "audio/frame_router.hpp"
#include "audio/mixer.hpp"
#include "config/settings.hpp"
#include "net/network_info.hpp"
#include "net/udp_socket.hpp"
#include "ui/phone_roster.hpp"

using namespace karaoke;
namespace kp = karaoke::protocol;
namespace fs = std::filesystem;

namespace {

fs::path tempSettings(const char* name) {
    const auto dir = fs::path(testing::TempDir()) / "karaoke_settings" / name;
    fs::remove_all(dir);
    return dir / "settings.json";
}

net::SessionEvent connected(int slot, std::uint8_t id, const std::string& model,
                            kp::MicPreset preset = kp::MicPreset::Unprocessed) {
    net::SessionEvent e;
    e.kind = net::SessionEvent::Kind::Connected;
    e.slot = slot;
    e.uuid.fill(id);
    e.name = model;
    e.preset = preset;
    e.endpoint = {0xC0A80105, 50000};
    return e;
}

net::SessionEvent disconnected(int slot) {
    net::SessionEvent e;
    e.kind = net::SessionEvent::Kind::Disconnected;
    e.slot = slot;
    return e;
}

}  // namespace

// --- Impostazioni ---------------------------------------------------------------------------

TEST(Impostazioni, AndataERitornoJson) {
    config::Settings s;
    s.port = 50123;
    s.pin = {'0', '7', '3', '9'};
    s.outputId = "{0.0.0.00000000}.{abc-èé}";
    s.phones["00ff"] = {"Mic di Giulia", 1.5f, true, true};
    s.phones["0102"] = {"", 0.25f, false, false};
    const auto back = config::fromJson(config::toJson(s));
    ASSERT_TRUE(back);
    EXPECT_EQ(*back, s);
}

TEST(Impostazioni, CampiNonValidiRestanoPredefiniti) {
    const auto s = config::fromJson(
        R"({"port": 70000, "pin": "12a4", "phones": {"x": {"volume": 9, "muted": "no"}}})");
    ASSERT_TRUE(s);
    EXPECT_EQ(s->port, kp::kDefaultPort);
    EXPECT_EQ(s->pin, (kp::Pin{'0', '0', '0', '0'}));
    EXPECT_FLOAT_EQ(s->phones.at("x").volume, 2.0f);
    EXPECT_FALSE(config::fromJson("non è json"));
}

TEST(Impostazioni, PrimoAvvioPinCasualeESalvataggio) {
    const auto path = tempSettings("primo");
    config::SettingsStore a(path);
    a.load();
    EXPECT_TRUE(a.firstRun());
    EXPECT_TRUE(kp::isValidPin(a.get().pin));
    EXPECT_EQ(a.get().port, kp::kDefaultPort);
    a.poll();  // il PIN casuale si salva subito
    EXPECT_TRUE(fs::exists(path));

    config::SettingsStore b(path);
    b.load();
    EXPECT_FALSE(b.firstRun());
    EXPECT_EQ(b.get().pin, a.get().pin);
}

TEST(Impostazioni, AlMassimoUnSalvataggioAlSecondo) {
    const auto path = tempSettings("ritmo");
    config::SettingsStore st(path);
    st.load();
    const auto t0 = config::SettingsStore::Clock::now();
    st.poll(t0);
    EXPECT_EQ(st.saveCount(), 1);
    for (int i = 1; i <= 9; ++i) {  // 10 modifiche in 900 ms: nessun salvataggio in più
        st.get().phones["aa"].volume = 0.1f * i;
        st.markDirty();
        st.poll(t0 + std::chrono::milliseconds(100 * i));
    }
    EXPECT_EQ(st.saveCount(), 1);
    st.poll(t0 + std::chrono::milliseconds(1000));
    EXPECT_EQ(st.saveCount(), 2);
    st.poll(t0 + std::chrono::milliseconds(3000));  // niente di nuovo: niente da salvare
    EXPECT_EQ(st.saveCount(), 2);

    config::SettingsStore back(path);
    back.load();
    EXPECT_FLOAT_EQ(back.get().phones.at("aa").volume, 0.9f);
    EXPECT_FALSE(fs::exists(fs::path(path).concat(".tmp")));
}

TEST(Impostazioni, FileRovinatoRipartenzaPulita) {
    const auto path = tempSettings("rovinato");
    fs::create_directories(path.parent_path());
    std::ofstream(path) << "{ troncato";
    config::SettingsStore st(path);
    st.load();
    EXPECT_TRUE(st.firstRun());
    EXPECT_TRUE(kp::isValidPin(st.get().pin));
}

// --- IP principale --------------------------------------------------------------------------

TEST(IpPrincipale, IgnoraVpnESchedeVirtuali) {
    net::AdapterInfo wifi{"{1}", "Intel(R) Wi-Fi 6 AX201", "Wi-Fi", 71, true, true,
                          35,    {"192.168.1.20"}};
    net::AdapterInfo vpn{"{2}", "WireGuard Tunnel", "Ufficio", 53, true, true, 5, {"10.8.0.2"}};
    net::AdapterInfo vpnEth{
        "{3}",        "Cisco AnyConnect Virtual Miniport Adapter", "Ethernet 3", 6, true, true, 1,
        {"10.10.0.5"}};
    net::AdapterInfo hyperv{
        "{4}",         "Hyper-V Virtual Ethernet Adapter", "vEthernet (WSL)", 6, true, false, 5000,
        {"172.20.0.1"}};
    net::AdapterInfo hypervGw{"{5}",
                              "Hyper-V Virtual Ethernet Adapter #2",
                              "vEthernet (Default)",
                              6,
                              true,
                              true,
                              1,
                              {"172.21.0.1"}};
    const auto p = net::choosePrimaryAdapter({vpn, vpnEth, hyperv, hypervGw, wifi});
    ASSERT_TRUE(p);
    EXPECT_EQ(p->ipv4.front(), "192.168.1.20");
}

TEST(IpPrincipale, CavoPreferitoAlWifiPerMetrica) {
    net::AdapterInfo wifi{"{1}", "Realtek Wi-Fi", "Wi-Fi", 71, true, true, 35, {"192.168.1.20"}};
    net::AdapterInfo lan{"{2}", "Intel Ethernet I219", "Ethernet", 6, true, true,
                         25,    {"192.168.1.21"}};
    net::AdapterInfo down{"{3}", "Intel Ethernet", "Ethernet 2", 6, false, true, 1, {"1.2.3.4"}};
    EXPECT_EQ(net::choosePrimaryAdapter({wifi, lan, down})->ipv4.front(), "192.168.1.21");
    EXPECT_FALSE(net::choosePrimaryAdapter({down}));
}

TEST(IpPrincipale, SuQuestoPcRestituisceUnIpv4ONiente) {
    const auto n = net::primaryNetwork();  // dipende dal PC: si verifica solo il formato
    if (n.ip.empty())
        GTEST_SKIP() << "nessuna rete";
    EXPECT_TRUE(net::parseIpv4(n.ip, 1).has_value());
}

// --- Lista dei telefoni ---------------------------------------------------------------------

TEST(ListaTelefoni, NuovoTelefonoNomeDelModelloERiconnessioneRicordata) {
    audio::FrameRouter router;
    audio::Mixer mixer(router);
    config::SettingsStore st(tempSettings("lista"));
    st.load();
    ui::PhoneRoster roster(mixer, st);

    roster.onEvent(connected(0, 1, "Pixel 7", kp::MicPreset::VoicePerformance));
    ASSERT_TRUE(roster.row(0));
    EXPECT_EQ(roster.displayName(0), "Pixel 7");
    EXPECT_EQ(roster.count(), 1);
    EXPECT_STREQ(ui::presetLabel(roster.row(0)->preset), "Voce/esibizione");

    roster.rename(0, "Mic di Anna");
    roster.setVolume(0, 1.4f);
    roster.setMuted(0, true);
    roster.setNoiseReduction(0, true);
    EXPECT_EQ(roster.displayName(0), "Mic di Anna");
    EXPECT_FLOAT_EQ(mixer.controls(0).volume.load(), 1.4f);
    EXPECT_TRUE(mixer.controls(0).muted.load());
    EXPECT_TRUE(mixer.controls(0).noiseReduction.load());

    roster.onEvent(disconnected(0));
    EXPECT_FALSE(roster.row(0));
    EXPECT_EQ(roster.count(), 0);

    // Lo stesso telefono torna su un altro slot, dopo un riavvio dell'app.
    st.flush();
    config::SettingsStore st2(st.path());
    st2.load();
    audio::Mixer mixer2(router);
    ui::PhoneRoster roster2(mixer2, st2);
    roster2.onEvent(connected(2, 1, "Pixel 7"));
    EXPECT_EQ(roster2.displayName(2), "Mic di Anna");
    EXPECT_FLOAT_EQ(mixer2.controls(2).volume.load(), 1.4f);
    EXPECT_TRUE(mixer2.controls(2).muted.load());
    EXPECT_TRUE(mixer2.controls(2).noiseReduction.load());

    // Un telefono mai visto parte dai valori predefiniti.
    roster2.onEvent(connected(1, 9, "Galaxy A54"));
    EXPECT_EQ(roster2.displayName(1), "Galaxy A54");
    EXPECT_FLOAT_EQ(mixer2.controls(1).volume.load(), 1.0f);
    EXPECT_FALSE(mixer2.controls(1).muted.load());
    EXPECT_FALSE(mixer2.controls(1).noiseReduction.load());
}

TEST(ListaTelefoni, NomeVuotoTornaAlModello) {
    audio::FrameRouter router;
    audio::Mixer mixer(router);
    config::SettingsStore st(tempSettings("nome"));
    st.load();
    ui::PhoneRoster roster(mixer, st);
    roster.onEvent(connected(0, 4, "Redmi Note 12"));
    roster.rename(0, "Cantante");
    roster.rename(0, "");
    EXPECT_EQ(roster.displayName(0), "Redmi Note 12");
}
