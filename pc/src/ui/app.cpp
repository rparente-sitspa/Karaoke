#include "ui/app.hpp"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <cstdio>
#include <random>

#include "audio/channel_stats.hpp"
#include "util/log.hpp"

namespace karaoke::ui {

namespace kp = karaoke::protocol;
using Clock = std::chrono::steady_clock;

namespace {

constexpr auto kNetworkCheckInterval = std::chrono::seconds(3);
constexpr auto kStatsInterval = std::chrono::seconds(5);

const ImVec4 kRed{0.90f, 0.25f, 0.25f, 1.0f};
const ImVec4 kGreen{0.30f, 0.80f, 0.35f, 1.0f};
const ImVec4 kYellow{0.95f, 0.75f, 0.20f, 1.0f};
const ImVec4 kGrey{0.65f, 0.65f, 0.65f, 1.0f};

const char* reasonText(net::DisconnectReason r) {
    switch (r) {
        case net::DisconnectReason::Bye:
            return "disconnesso dal telefono";
        case net::DisconnectReason::Timeout:
            return "nessun dato per 3 secondi";
        case net::DisconnectReason::Shutdown:
            return "chiusura dell'ascolto";
    }
    return "?";
}

void sectionTitle(const char* text) {
    ImGui::Spacing();
    ImGui::SeparatorText(text);
}

}  // namespace

App::App(std::filesystem::path settingsPath)
    : settings_(std::move(settingsPath)),
      output_([this](float* block, std::int64_t nowNs) { mixer_.render(block, nowNs); }),
      roster_(mixer_, settings_) {
    settings_.load();
    auto& s = settings_.get();
    if (settings_.firstRun())
        util::log("Primo avvio: PIN generato a caso");
    pinInput_.assign(s.pin.begin(), s.pin.end());
    startListening(s.port);
    if (!output_.start(util::fromUtf8(s.outputId)))
        util::log("Nessuna uscita audio disponibile: " + output_.lastError());
    if (util::toUtf8(output_.selectedId()) != s.outputId) {
        s.outputId = util::toUtf8(output_.selectedId());  // uscita salvata non più presente
        settings_.markDirty();
    }
    refreshNetwork();
}

App::~App() {
    shutdown();
}

void App::shutdown() {
    if (shutDown_)
        return;
    shutDown_ = true;
    output_.stop();
    server_.stop();  // REJECT "sessione non attiva" ai telefoni, poi chiude la porta
    settings_.flush();
    util::log("Chiusura");
}

void App::startListening(std::uint16_t port) {
    const auto& pin = settings_.get().pin;
    const auto err = server_.start(port, pin);
    portInput_ = port;
    if (err == net::SocketError::None) {
        listening_ = true;
        portError_.clear();
        util::log("In ascolto sulla porta " + std::to_string(port));
        return;
    }
    listening_ = false;
    portError_ = err == net::SocketError::PortInUse
                     ? "La porta " + std::to_string(port) +
                           " è già usata da un'altra applicazione: scegline un'altra."
                     : "Impossibile aprire la porta " + std::to_string(port) + ": " +
                           server_.lastErrorText();
    util::log(portError_);
}

void App::refreshNetwork() {
    network_ = net::primaryNetwork();
    publicNetwork_ = net::isPublicNetwork(network_.adapterId);
    lastNetworkCheck_ = Clock::now();
}

void App::tick() {
    const auto now = Clock::now();
    for (const auto& e : server_.takeEvents()) {
        if (e.kind == net::SessionEvent::Kind::Disconnected) {
            util::log("Telefono " + std::to_string(e.slot + 1) +
                      " scollegato: " + reasonText(e.reason));
        }
        roster_.onEvent(e);
    }
    if (output_.poll()) {
        const auto id = util::toUtf8(output_.selectedId());
        if (id != settings_.get().outputId) {
            settings_.get().outputId = id;
            settings_.markDirty();
        }
    }
    if (now - lastNetworkCheck_ >= kNetworkCheckInterval)
        refreshNetwork();
    if (now - lastStats_ >= kStatsInterval) {
        audio::logChannelStats(mixer_, router_);
        lastStats_ = now;
    }
    settings_.poll(now);
}

void App::draw(float dt) {
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(vp->WorkSize);
    ImGui::Begin("Karaoke Mic", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);
    drawConnection();
    drawOutput();
    drawPhones(dt);
    ImGui::End();
}

void App::drawConnection() {
    sectionTitle("Dati per collegare i telefoni");

    if (ImGui::BeginTable("collegamento", 2, ImGuiTableFlags_SizingFixedFit)) {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextUnformatted("Indirizzo IP");
        ImGui::TableNextColumn();
        if (network_.ip.empty()) {
            ImGui::TextColored(kRed, "Nessuna rete Wi-Fi o LAN collegata");
        } else {
            ImGui::Text("%s", network_.ip.c_str());
            ImGui::SameLine();
            ImGui::TextColored(kGrey, "(%s)", network_.adapter.c_str());
        }

        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Porta");
        ImGui::TableNextColumn();
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 7);
        ImGui::InputInt("##porta", &portInput_, 0, 0);
        ImGui::SameLine();
        const bool portValid = portInput_ >= 1 && portInput_ <= 65535;
        ImGui::BeginDisabled(!portValid || (listening_ && portInput_ == settings_.get().port));
        if (ImGui::Button("Applica##porta")) {
            startListening(static_cast<std::uint16_t>(portInput_));
            if (listening_) {
                settings_.get().port = static_cast<std::uint16_t>(portInput_);
                settings_.markDirty();
            }
        }
        ImGui::EndDisabled();
        if (!portValid) {
            ImGui::SameLine();
            ImGui::TextColored(kRed, "La porta va da 1 a 65535");
        }

        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("PIN");
        ImGui::TableNextColumn();
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 7);
        ImGui::InputText("##pin", &pinInput_, ImGuiInputTextFlags_CharsDecimal);
        const auto& pin = settings_.get().pin;
        const bool pinChanged = pinInput_ != std::string(pin.begin(), pin.end());
        ImGui::SameLine();
        ImGui::BeginDisabled(!pinChanged);
        if (ImGui::Button("Applica##pin")) {
            if (kp::isValidPin(pinInput_)) {
                std::copy(pinInput_.begin(), pinInput_.end(), settings_.get().pin.begin());
                server_.setPin(settings_.get().pin);
                settings_.markDirty();
                pinMessage_ = "PIN cambiato: i telefoni già collegati restano collegati.";
                util::log("PIN cambiato");
            } else {
                pinMessage_ = "Il PIN deve avere esattamente 4 cifre.";
            }
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Nuovo PIN casuale")) {
            std::random_device rd;
            std::mt19937 rng(rd());
            const auto p = config::randomPin(rng);
            pinInput_.assign(p.begin(), p.end());
            pinMessage_.clear();
        }
        if (!pinMessage_.empty()) {
            ImGui::TextColored(pinMessage_.rfind("Il PIN", 0) == 0 ? kRed : kGrey, "%s",
                               pinMessage_.c_str());
        }
        ImGui::EndTable();
    }

    if (listening_) {
        ImGui::TextColored(kGreen, "In ascolto sulla porta %u", settings_.get().port);
    } else {
        ImGui::TextColored(kRed, "Il PC non è in ascolto.");
        ImGui::TextWrapped("%s", portError_.c_str());
    }

    if (publicNetwork_.value_or(false)) {
        ImGui::PushStyleColor(ImGuiCol_Text, kYellow);
        ImGui::TextWrapped(
            "Attenzione: Windows considera questa rete \"Pubblica\" e i telefoni potrebbero non "
            "raggiungere il PC. Imposta la rete come \"Privata\" (Impostazioni > Rete e Internet "
            "> Wi-Fi o Ethernet > Tipo di profilo di rete) oppure consenti Karaoke Mic nel "
            "firewall di Windows anche per le reti pubbliche.");
        ImGui::PopStyleColor();
    }
}

void App::drawOutput() {
    sectionTitle("Uscita audio");
    const auto& devices = output_.devices();
    const auto& selected = output_.selectedId();
    std::string current = "Uscita predefinita di Windows";
    if (selected.empty()) {
        const auto active = output_.activeName();
        if (!active.empty())
            current += " (" + active + ")";
    } else {
        for (const auto& d : devices)
            if (d.id == selected)
                current = d.name;
    }
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::BeginCombo("##uscita", current.c_str())) {
        if (ImGui::Selectable("Uscita predefinita di Windows", selected.empty()))
            output_.select(L"");
        for (const auto& d : devices) {
            if (ImGui::Selectable(d.name.c_str(), d.id == selected))
                output_.select(d.id);
        }
        ImGui::EndCombo();
    }
    if (!output_.isPlaying()) {
        ImGui::TextColored(kRed, "Nessuna uscita audio attiva: %s", output_.lastError().c_str());
    }
}

void App::drawPhones(float dt) {
    char title[64];
    std::snprintf(title, sizeof title, "Telefoni collegati (%d di %d)", roster_.count(),
                  kp::kMaxPhones);
    sectionTitle(title);

    if (roster_.count() == 0) {
        ImGui::TextColored(kGrey,
                           "Nessun telefono collegato. Sul telefono apri Karaoke Mic e inserisci "
                           "l'indirizzo IP, la porta e il PIN mostrati qui sopra.");
        return;
    }

    const ImGuiTableFlags flags =
        ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp;
    if (!ImGui::BeginTable("telefoni", 6, flags))
        return;
    ImGui::TableSetupColumn("Nome", ImGuiTableColumnFlags_WidthStretch, 3.0f);
    ImGui::TableSetupColumn("Microfono", ImGuiTableColumnFlags_WidthStretch, 1.6f);
    ImGui::TableSetupColumn("Livello", ImGuiTableColumnFlags_WidthStretch, 2.0f);
    ImGui::TableSetupColumn("Volume", ImGuiTableColumnFlags_WidthStretch, 2.2f);
    ImGui::TableSetupColumn("Muto", ImGuiTableColumnFlags_WidthFixed);
    ImGui::TableSetupColumn("Riduzione rumore", ImGuiTableColumnFlags_WidthFixed);
    ImGui::TableHeadersRow();

    for (int slot = 0; slot < kp::kMaxPhones; ++slot) {
        const auto& row = roster_.row(slot);
        if (!row) {
            nameEditing_[slot] = false;
            meterDb_[slot] = -120.0f;
            continue;
        }
        ImGui::PushID(slot);
        ImGui::TableNextRow();
        const auto& ps = roster_.phoneSettings(slot);

        // Nome, rinominabile: si salva quando si esce dal campo.
        ImGui::TableNextColumn();
        if (!nameEditing_[slot])
            nameEdit_[slot] = roster_.displayName(slot);
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::InputText("##nome", &nameEdit_[slot]);
        nameEditing_[slot] = ImGui::IsItemActive();
        if (ImGui::IsItemDeactivatedAfterEdit())
            roster_.rename(slot, nameEdit_[slot]);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s – %s", row->modelName.c_str(), row->address.c_str());

        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(presetLabel(row->preset));

        // Vu-meter: picco con discesa lenta (30 dB/s), da −60 a 0 dBFS.
        ImGui::TableNextColumn();
        const float peak = mixer_.controls(slot).peakDb.load(std::memory_order_relaxed);
        meterDb_[slot] = std::max(peak, meterDb_[slot] - 30.0f * dt);
        const float frac = std::clamp((meterDb_[slot] + 60.0f) / 60.0f, 0.0f, 1.0f);
        const auto color = audio::levelColor(meterDb_[slot]);
        ImGui::PushStyleColor(ImGuiCol_PlotHistogram, color == audio::LevelColor::Red ? kRed
                                                      : color == audio::LevelColor::Yellow
                                                          ? kYellow
                                                          : kGreen);
        ImGui::ProgressBar(frac, ImVec2(-FLT_MIN, 0), "");
        ImGui::PopStyleColor();

        ImGui::TableNextColumn();
        float volume = ps.volume * 100.0f;
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::SliderFloat("##volume", &volume, 0.0f, 200.0f, "%.0f%%"))
            roster_.setVolume(slot, volume / 100.0f);

        ImGui::TableNextColumn();
        bool muted = ps.muted;
        if (ImGui::Checkbox("##muto", &muted))
            roster_.setMuted(slot, muted);

        ImGui::TableNextColumn();
        bool nr = ps.noiseReduction;
        if (ImGui::Checkbox("##nr", &nr))
            roster_.setNoiseReduction(slot, nr);

        ImGui::PopID();
    }
    ImGui::EndTable();
}

}  // namespace karaoke::ui
