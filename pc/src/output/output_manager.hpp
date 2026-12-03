#pragma once

#include <chrono>
#include <string>
#include <vector>

#include "output/device_directory.hpp"
#include "output/wasapi_output.hpp"

namespace karaoke::output {

// Uscita scelta dall'utente (spec voice-mixing, "Cambio uscita al volo" e "Ripiego se l'uscita
// sparisce"; spec pc-control-panel, "Scelta dell'uscita audio"). Si usa dal thread
// dell'interfaccia, con COM inizializzato; poll() va chiamato spesso (es. ogni 50 ms).
//
// Id vuoto = "uscita predefinita di Windows", che segue i cambi della predefinita. Se l'uscita
// scelta sparisce, si passa alla predefinita e la scelta diventa quella. La rete e le sessioni
// non sono toccate: durante il cambio i telefoni restano collegati e la loro coda si riassesta.
class OutputManager {
public:
    explicit OutputManager(WasapiOutput::RenderFn render);
    ~OutputManager();

    // Prima apertura: l'uscita salvata se c'è ancora, altrimenti la predefinita.
    bool start(const std::wstring& preferredId);
    // Cambio dall'interfaccia. false se non si apre né quella né la predefinita.
    bool select(const std::wstring& id);
    void stop();

    // Gestisce notifiche di Windows ed errori del dispositivo. true se elenco o uscita attiva
    // sono cambiati (l'interfaccia aggiorna il menu).
    bool poll();

    const std::vector<OutputDevice>& devices() const { return devices_; }
    const std::wstring& selectedId() const { return selected_; }
    bool isPlaying() const { return output_.isRunning(); }
    WasapiOutput::Info activeInfo() const { return output_.info(); }
    std::string activeName() const;
    std::string lastError() const { return lastError_; }

private:
    bool contains(const std::wstring& id) const;
    bool openSelected();

    DeviceDirectory directory_;
    WasapiOutput output_;
    std::vector<OutputDevice> devices_;
    std::wstring selected_;
    std::string lastError_;
    std::chrono::steady_clock::time_point retryAt_{};
    bool started_ = false;
};

}  // namespace karaoke::output
