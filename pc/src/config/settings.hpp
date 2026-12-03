#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <karaoke/protocol.hpp>
#include <map>
#include <optional>
#include <random>
#include <string>

namespace karaoke::config {

namespace kp = karaoke::protocol;

// Impostazioni di un telefono già visto, in base al suo UUID (spec pc-control-panel).
struct PhoneSettings {
    std::string name;  // vuoto = nome del modello mandato dal telefono
    float volume = 1.0f;
    bool muted = false;
    bool noiseReduction = false;

    friend bool operator==(const PhoneSettings&, const PhoneSettings&) = default;
};

struct Settings {
    std::uint16_t port = kp::kDefaultPort;
    kp::Pin pin{'0', '0', '0', '0'};
    std::string outputId;                         // UTF-8; vuoto = uscita predefinita di Windows
    std::map<std::string, PhoneSettings> phones;  // chiave: UUID in esadecimale

    friend bool operator==(const Settings&, const Settings&) = default;
};

std::string uuidToHex(const kp::Uuid& uuid);
kp::Pin randomPin(std::mt19937& rng);

// JSON <-> impostazioni. fromJson ignora i campi mancanti o non validi (restano i predefiniti).
std::string toJson(const Settings& s);
std::optional<Settings> fromJson(const std::string& text);

// %APPDATA%\KaraokeMic\settings.json
std::filesystem::path defaultSettingsPath();

// Lettura e scrittura su disco (design D9): scrittura atomica (file temporaneo + sostituzione) e al
// massimo un salvataggio al secondo. Si usa dal thread dell'interfaccia.
class SettingsStore {
public:
    using Clock = std::chrono::steady_clock;

    explicit SettingsStore(std::filesystem::path path);

    // Carica il file. Se manca o non è leggibile: impostazioni predefinite con PIN casuale
    // (primo avvio). firstRun() dice quale dei due casi.
    void load();
    bool firstRun() const { return firstRun_; }

    Settings& get() { return settings_; }
    const Settings& get() const { return settings_; }

    // Segnala una modifica: il salvataggio avverrà in poll() entro un secondo.
    void markDirty() { dirty_ = true; }
    // Salva se ci sono modifiche e dall'ultimo salvataggio è passato almeno un secondo.
    void poll(Clock::time_point now = Clock::now());
    // Salva subito se ci sono modifiche (alla chiusura).
    void flush();

    int saveCount() const { return saveCount_; }
    const std::filesystem::path& path() const { return path_; }

private:
    bool save();

    std::filesystem::path path_;
    Settings settings_;
    bool firstRun_ = false;
    bool dirty_ = false;
    std::optional<Clock::time_point> lastSave_;
    int saveCount_ = 0;
};

}  // namespace karaoke::config
