#pragma once

#include <memory>
#include <string>
#include <vector>

namespace karaoke::output {

struct OutputDevice {
    std::wstring id;
    std::string name;  // nome mostrato da Windows, UTF-8
};

// Dispositivi di uscita attivi e notifiche di Windows (IMMNotificationClient): collegamento,
// scollegamento, cambio di stato e cambio dell'uscita predefinita. Va usato da un solo thread
// (quello dell'interfaccia), con COM già inizializzato.
class DeviceDirectory {
public:
    DeviceDirectory();
    ~DeviceDirectory();
    DeviceDirectory(const DeviceDirectory&) = delete;
    DeviceDirectory& operator=(const DeviceDirectory&) = delete;

    std::vector<OutputDevice> list() const;
    std::wstring defaultId() const;

    // true se da quando è stato chiamato l'ultima volta Windows ha segnalato un cambiamento.
    bool takeChanged();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace karaoke::output
