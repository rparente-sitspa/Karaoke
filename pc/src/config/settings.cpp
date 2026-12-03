#include "config/settings.hpp"

#include <windows.h>
// clang-format off
#include <shlobj.h>
// clang-format on

#include <algorithm>
#include <fstream>
#include <nlohmann/json.hpp>
#include <sstream>

#include "util/log.hpp"

namespace karaoke::config {

using nlohmann::json;

std::string uuidToHex(const kp::Uuid& uuid) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(32);
    for (auto b : uuid) {
        out.push_back(kHex[b >> 4]);
        out.push_back(kHex[b & 0x0F]);
    }
    return out;
}

kp::Pin randomPin(std::mt19937& rng) {
    std::uniform_int_distribution<int> digit(0, 9);
    kp::Pin pin;
    for (auto& c : pin)
        c = static_cast<char>('0' + digit(rng));
    return pin;
}

std::string toJson(const Settings& s) {
    json j;
    j["version"] = 1;
    j["port"] = s.port;
    j["pin"] = std::string(s.pin.begin(), s.pin.end());
    j["output"] = s.outputId;
    json phones = json::object();
    for (const auto& [uuid, p] : s.phones) {
        phones[uuid] = {{"name", p.name},
                        {"volume", p.volume},
                        {"muted", p.muted},
                        {"noiseReduction", p.noiseReduction}};
    }
    j["phones"] = phones;
    return j.dump(2);
}

std::optional<Settings> fromJson(const std::string& text) {
    const json j = json::parse(text, nullptr, false);
    if (j.is_discarded() || !j.is_object())
        return std::nullopt;
    Settings s;
    if (auto it = j.find("port"); it != j.end() && it->is_number_unsigned()) {
        const auto port = it->get<std::uint64_t>();
        if (port >= 1 && port <= 65535)
            s.port = static_cast<std::uint16_t>(port);
    }
    if (auto it = j.find("pin"); it != j.end() && it->is_string()) {
        const auto pin = it->get<std::string>();
        if (kp::isValidPin(pin))
            std::copy(pin.begin(), pin.end(), s.pin.begin());
    }
    if (auto it = j.find("output"); it != j.end() && it->is_string())
        s.outputId = it->get<std::string>();
    if (auto it = j.find("phones"); it != j.end() && it->is_object()) {
        for (const auto& [uuid, p] : it->items()) {
            if (!p.is_object())
                continue;
            // Lettura con controllo del tipo: un file modificato a mano non deve far chiudere
            // l'app.
            PhoneSettings ps;
            if (auto f = p.find("name"); f != p.end() && f->is_string())
                ps.name = f->get<std::string>();
            if (auto f = p.find("volume"); f != p.end() && f->is_number())
                ps.volume = std::clamp(f->get<float>(), 0.0f, 2.0f);
            if (auto f = p.find("muted"); f != p.end() && f->is_boolean())
                ps.muted = f->get<bool>();
            if (auto f = p.find("noiseReduction"); f != p.end() && f->is_boolean())
                ps.noiseReduction = f->get<bool>();
            s.phones[uuid] = ps;
        }
    }
    return s;
}

std::filesystem::path defaultSettingsPath() {
    PWSTR appData = nullptr;
    std::filesystem::path base;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &appData)))
        base = appData;
    CoTaskMemFree(appData);
    return base / L"KaraokeMic" / L"settings.json";
}

SettingsStore::SettingsStore(std::filesystem::path path) : path_(std::move(path)) {}

void SettingsStore::load() {
    std::ifstream in(path_, std::ios::binary);
    if (in) {
        std::stringstream buf;
        buf << in.rdbuf();
        if (auto s = fromJson(buf.str())) {
            settings_ = *s;
            firstRun_ = false;
            return;
        }
        util::log("Impostazioni non leggibili: si riparte dai valori predefiniti");
    }
    // Primo avvio (o file rovinato): PIN casuale, da salvare subito.
    std::random_device rd;
    std::mt19937 rng(rd());
    settings_ = Settings{};
    settings_.pin = randomPin(rng);
    firstRun_ = true;
    dirty_ = true;
}

void SettingsStore::poll(Clock::time_point now) {
    if (!dirty_)
        return;
    if (lastSave_ && now - *lastSave_ < std::chrono::seconds(1))
        return;
    if (save()) {
        dirty_ = false;
        lastSave_ = now;
    }
}

void SettingsStore::flush() {
    if (dirty_ && save())
        dirty_ = false;
}

bool SettingsStore::save() {
    std::error_code ec;
    std::filesystem::create_directories(path_.parent_path(), ec);
    // Scrittura atomica: file temporaneo nella stessa cartella, poi sostituzione. Se l'app si
    // chiude a metà resta il file precedente, intero.
    auto tmp = path_;
    tmp += L".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out)
            return false;
        out << toJson(settings_);
        out.flush();
        if (!out)
            return false;
    }
    if (!MoveFileExW(tmp.c_str(), path_.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        util::log("Salvataggio delle impostazioni non riuscito");
        return false;
    }
    ++saveCount_;
    return true;
}

}  // namespace karaoke::config
