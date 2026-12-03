#include "output/output_manager.hpp"

#include <algorithm>

#include "util/log.hpp"

namespace karaoke::output {

using Clock = std::chrono::steady_clock;

namespace {
constexpr auto kRetryInterval = std::chrono::seconds(2);
}

OutputManager::OutputManager(WasapiOutput::RenderFn render) : output_(std::move(render)) {}

OutputManager::~OutputManager() {
    stop();
}

bool OutputManager::start(const std::wstring& preferredId) {
    devices_ = directory_.list();
    directory_.takeChanged();
    selected_ = preferredId;
    if (!selected_.empty() && !contains(selected_)) {
        util::log("Uscita salvata non collegata: uso l'uscita predefinita di Windows");
        selected_.clear();
    }
    started_ = true;
    return openSelected();
}

bool OutputManager::select(const std::wstring& id) {
    selected_ = id;
    started_ = true;
    return openSelected();
}

void OutputManager::stop() {
    started_ = false;
    output_.stop();
}

bool OutputManager::poll() {
    if (!started_)
        return false;
    bool changed = false;
    bool restart = false;

    if (directory_.takeChanged()) {
        devices_ = directory_.list();
        changed = true;
        if (!selected_.empty() && !contains(selected_)) {
            util::log("L'uscita scelta è stata scollegata: passo all'uscita predefinita");
            selected_.clear();
            restart = true;
        } else if (selected_.empty() && directory_.defaultId() != output_.info().deviceId) {
            util::log("L'uscita predefinita di Windows è cambiata: la seguo");
            restart = true;
        }
    }
    if (output_.failed()) {
        // Il dispositivo si è perso (la notifica di Windows può arrivare dopo): si riapre la
        // scelta, e se non c'è più openSelected() ripiega sulla predefinita.
        restart = true;
    } else if (!output_.isRunning() && Clock::now() >= retryAt_) {
        restart = true;  // nessuna uscita aperta: si riprova ogni tanto
    }
    if (restart) {
        openSelected();
        changed = true;
    }
    return changed;
}

std::string OutputManager::activeName() const {
    const auto id = output_.info().deviceId;
    for (const auto& d : devices_)
        if (d.id == id)
            return d.name;
    return {};
}

bool OutputManager::contains(const std::wstring& id) const {
    return std::any_of(devices_.begin(), devices_.end(),
                       [&](const OutputDevice& d) { return d.id == id; });
}

bool OutputManager::openSelected() {
    output_.stop();
    if (output_.start(selected_)) {
        lastError_.clear();
        util::log("Uscita audio attiva: " + (activeName().empty() ? "?" : activeName()) +
                  (selected_.empty() ? " (predefinita di Windows)" : ""));
        return true;
    }
    if (!selected_.empty()) {
        util::log("L'uscita scelta non si apre: passo all'uscita predefinita");
        selected_.clear();
        if (output_.start(selected_)) {
            lastError_.clear();
            util::log("Uscita audio attiva: " + activeName() + " (predefinita di Windows)");
            return true;
        }
    }
    lastError_ = output_.lastError();
    retryAt_ = Clock::now() + kRetryInterval;
    return false;
}

}  // namespace karaoke::output
