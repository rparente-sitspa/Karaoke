#pragma once

#include <array>
#include <optional>
#include <string>

#include "audio/mixer.hpp"
#include "config/settings.hpp"
#include "net/session_manager.hpp"

namespace karaoke::ui {

// Righe della lista dei telefoni (spec pc-control-panel): unisce gli eventi della rete, le
// impostazioni salvate per UUID e i controlli del mixer. Nessuna dipendenza dalla grafica.
class PhoneRoster {
public:
    struct Row {
        protocol::Uuid uuid{};
        std::string key;        // UUID in esadecimale, chiave nelle impostazioni
        std::string modelName;  // mandato dal telefono
        protocol::MicPreset preset = protocol::MicPreset::Generic;
        std::string address;
    };

    PhoneRoster(audio::Mixer& mixer, config::SettingsStore& settings);

    // Telefono collegato: riga nuova con le impostazioni salvate (o predefinite: nome del
    // modello, volume 100%, muto e riduzione rumore spenti). Telefono scollegato: riga tolta.
    void onEvent(const net::SessionEvent& e);

    const std::optional<Row>& row(int slot) const { return rows_[slot]; }
    int count() const;

    std::string displayName(int slot) const;
    const config::PhoneSettings& phoneSettings(int slot) const;

    void rename(int slot, const std::string& name);  // vuoto = torna al nome del modello
    void setVolume(int slot, float volume);          // 0..2
    void setMuted(int slot, bool muted);
    void setNoiseReduction(int slot, bool on);

private:
    config::PhoneSettings& settingsFor(int slot);
    void apply(int slot);

    audio::Mixer& mixer_;
    config::SettingsStore& store_;
    std::array<std::optional<Row>, protocol::kMaxPhones> rows_;
};

// Testi in italiano per il preset del microfono.
const char* presetLabel(protocol::MicPreset p);

}  // namespace karaoke::ui
