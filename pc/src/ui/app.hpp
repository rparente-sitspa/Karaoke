#pragma once

#include <array>
#include <chrono>
#include <optional>
#include <string>

#include "audio/frame_router.hpp"
#include "audio/mixer.hpp"
#include "config/settings.hpp"
#include "net/network_info.hpp"
#include "net/network_server.hpp"
#include "output/output_manager.hpp"
#include "ui/phone_roster.hpp"

namespace karaoke::ui {

// L'app PC senza la finestra: tiene insieme impostazioni, rete, mix e uscita, e disegna il
// pannello con ImGui. Tutto si usa dal thread dell'interfaccia, con COM inizializzato.
class App {
public:
    explicit App(std::filesystem::path settingsPath = config::defaultSettingsPath());
    ~App();

    // Lavoro periodico, a ogni frame: eventi della rete, uscite, impostazioni, log.
    void tick();
    // Disegna il pannello a tutta finestra.
    void draw(float dt);
    // Chiusura: disconnette i telefoni, libera la porta, salva le impostazioni.
    void shutdown();

private:
    void startListening(std::uint16_t port);
    void refreshNetwork();
    void drawConnection();
    void drawOutput();
    void drawPhones(float dt);

    config::SettingsStore settings_;
    audio::FrameRouter router_;
    audio::Mixer mixer_{router_};
    net::NetworkServer server_{&router_};
    output::OutputManager output_;
    PhoneRoster roster_;
    bool shutDown_ = false;

    // Stato dell'interfaccia.
    int portInput_ = 0;
    std::string pinInput_;
    std::string portError_;
    std::string pinMessage_;
    bool listening_ = false;
    net::PrimaryNetwork network_;
    std::optional<bool> publicNetwork_;
    std::array<std::string, protocol::kMaxPhones> nameEdit_;
    std::array<bool, protocol::kMaxPhones> nameEditing_{};
    std::array<float, protocol::kMaxPhones> meterDb_{};
    std::chrono::steady_clock::time_point lastNetworkCheck_{};
    std::chrono::steady_clock::time_point lastStats_{};
};

}  // namespace karaoke::ui
