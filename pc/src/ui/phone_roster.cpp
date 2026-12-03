#include "ui/phone_roster.hpp"

#include <algorithm>

#include "util/log.hpp"

namespace karaoke::ui {

const char* presetLabel(protocol::MicPreset p) {
    switch (p) {
        case protocol::MicPreset::Unprocessed:
            return "Senza filtri";
        case protocol::MicPreset::VoicePerformance:
            return "Voce/esibizione";
        case protocol::MicPreset::Generic:
            return "Generico";
    }
    return "?";
}

PhoneRoster::PhoneRoster(audio::Mixer& mixer, config::SettingsStore& settings)
    : mixer_(mixer), store_(settings) {}

void PhoneRoster::onEvent(const net::SessionEvent& e) {
    if (e.slot < 0 || e.slot >= protocol::kMaxPhones)
        return;
    if (e.kind == net::SessionEvent::Kind::Disconnected) {
        rows_[e.slot].reset();
        return;
    }
    Row r;
    r.uuid = e.uuid;
    r.key = config::uuidToHex(e.uuid);
    r.modelName = e.name;
    r.preset = e.preset;
    r.address = e.endpoint.toString();
    rows_[e.slot] = r;
    auto& phones = store_.get().phones;
    if (phones.find(r.key) == phones.end()) {
        phones[r.key] = config::PhoneSettings{};  // telefono nuovo: lo si ricorda da subito
        store_.markDirty();
    }
    apply(e.slot);
    util::log("Telefono " + std::to_string(e.slot + 1) + " collegato: " + displayName(e.slot) +
              " (" + r.address + ", preset " + presetLabel(r.preset) + ")");
}

int PhoneRoster::count() const {
    return static_cast<int>(
        std::count_if(rows_.begin(), rows_.end(), [](const auto& r) { return r.has_value(); }));
}

std::string PhoneRoster::displayName(int slot) const {
    if (!rows_[slot])
        return {};
    const auto& s = phoneSettings(slot);
    return s.name.empty() ? rows_[slot]->modelName : s.name;
}

const config::PhoneSettings& PhoneRoster::phoneSettings(int slot) const {
    static const config::PhoneSettings kDefault;
    if (!rows_[slot])
        return kDefault;
    const auto& phones = store_.get().phones;
    const auto it = phones.find(rows_[slot]->key);
    return it == phones.end() ? kDefault : it->second;
}

config::PhoneSettings& PhoneRoster::settingsFor(int slot) {
    return store_.get().phones[rows_[slot]->key];
}

void PhoneRoster::apply(int slot) {
    const auto& s = phoneSettings(slot);
    auto& c = mixer_.controls(slot);
    c.volume.store(s.volume);
    c.muted.store(s.muted);
    c.noiseReduction.store(s.noiseReduction);
}

void PhoneRoster::rename(int slot, const std::string& name) {
    if (!rows_[slot])
        return;
    std::string n = name;
    // Nome uguale a quello del modello: si salva vuoto, così segue il modello.
    if (n == rows_[slot]->modelName)
        n.clear();
    auto& s = settingsFor(slot);
    if (s.name == n)
        return;
    s.name = n;
    store_.markDirty();
}

void PhoneRoster::setVolume(int slot, float volume) {
    if (!rows_[slot])
        return;
    settingsFor(slot).volume = std::clamp(volume, 0.0f, 2.0f);
    apply(slot);
    store_.markDirty();
}

void PhoneRoster::setMuted(int slot, bool muted) {
    if (!rows_[slot])
        return;
    settingsFor(slot).muted = muted;
    apply(slot);
    store_.markDirty();
}

void PhoneRoster::setNoiseReduction(int slot, bool on) {
    if (!rows_[slot])
        return;
    settingsFor(slot).noiseReduction = on;
    apply(slot);
    store_.markDirty();
}

}  // namespace karaoke::ui
