// phone_sim: uno o più telefoni simulati che si collegano al PC come l'app Android.
// Opzioni documentate in README.md.

#include <windows.h>
// clang-format off
#include <timeapi.h>
// clang-format on

#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include "phone_simulator.hpp"

using namespace karaoke;
namespace kp = karaoke::protocol;

namespace {

void usage() {
    std::puts(
        "Uso: phone_sim [opzioni]\n"
        "  --ip <indirizzo>    IP del PC (predefinito 127.0.0.1)\n"
        "  --port <n>          porta UDP (predefinita 47820)\n"
        "  --pin <4 cifre>     PIN di sessione (predefinito 0000)\n"
        "  --name <testo>      nome del telefono (predefinito \"Simulatore\")\n"
        "  --preset <p>        unprocessed | voice | generic (predefinito unprocessed)\n"
        "  --tone <Hz>         tono sinusoidale (predefinito 440)\n"
        "  --amplitude <0..1>  ampiezza del tono (predefinita 0.3)\n"
        "  --wav <file>        WAV PCM 16 bit mono 48 kHz, ripetuto in ciclo (al posto del tono)\n"
        "  --loss <%>          percentuale di pacchetti audio persi (predefinita 0)\n"
        "  --jitter <ms>       ritardo casuale massimo per pacchetto (predefinito 0)\n"
        "  --drift <ppm>       deriva di clock del telefono, +/- (predefinita 0)\n"
        "  --seconds <n>       durata, poi BYE (predefinito: fino a Ctrl+C)\n"
        "  --count <n>         numero di telefoni simulati (predefinito 1)\n"
        "  --uuid <32 hex>     identificativo fisso (predefinito: casuale a ogni avvio); con\n"
        "                      --count l'ultimo byte cresce di 1 per ogni telefono\n"
        "  --seed <n>          seme per perdite e jitter (predefinito 1)");
}

std::atomic<bool> g_stop{false};

BOOL WINAPI onCtrl(DWORD) {
    g_stop = true;
    return TRUE;
}

kp::Uuid randomUuid() {
    std::random_device rd;
    kp::Uuid u{};
    for (auto& b : u)
        b = static_cast<std::uint8_t>(rd());
    u[6] = static_cast<std::uint8_t>((u[6] & 0x0F) | 0x40);  // UUID v4
    u[8] = static_cast<std::uint8_t>((u[8] & 0x3F) | 0x80);
    return u;
}

std::optional<kp::Uuid> parseUuid(const std::string& hex) {
    if (hex.size() != 32)
        return std::nullopt;
    kp::Uuid u{};
    for (std::size_t i = 0; i < u.size(); ++i) {
        unsigned v = 0;
        const char* first = hex.data() + 2 * i;
        const auto r = std::from_chars(first, first + 2, v, 16);
        if (r.ec != std::errc{} || r.ptr != first + 2)
            return std::nullopt;
        u[i] = static_cast<std::uint8_t>(v);
    }
    return u;
}

}  // namespace

int main(int argc, char** argv) {
    std::string ip = "127.0.0.1";
    long port = kp::kDefaultPort;
    std::string pin = "0000";
    std::string wav;
    double seconds = 0;
    int count = 1;
    std::optional<kp::Uuid> fixedUuid;
    sim::SimConfig base;

    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto next = [&]() -> std::string {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "Manca il valore di %s\n", a.c_str());
                std::exit(2);
            }
            return argv[++i];
        };
        if (a == "--ip") {
            ip = next();
        } else if (a == "--port") {
            port = std::strtol(next().c_str(), nullptr, 10);
        } else if (a == "--pin") {
            pin = next();
        } else if (a == "--name") {
            base.name = next();
        } else if (a == "--preset") {
            const auto p = next();
            if (p == "unprocessed") {
                base.preset = kp::MicPreset::Unprocessed;
            } else if (p == "voice") {
                base.preset = kp::MicPreset::VoicePerformance;
            } else if (p == "generic") {
                base.preset = kp::MicPreset::Generic;
            } else {
                std::fprintf(stderr, "Preset sconosciuto: %s\n", p.c_str());
                return 2;
            }
        } else if (a == "--tone") {
            base.toneHz = std::strtod(next().c_str(), nullptr);
        } else if (a == "--amplitude") {
            base.amplitude = std::strtod(next().c_str(), nullptr);
        } else if (a == "--wav") {
            wav = next();
        } else if (a == "--loss") {
            base.lossPercent = std::strtod(next().c_str(), nullptr);
        } else if (a == "--jitter") {
            base.jitterMs = std::strtod(next().c_str(), nullptr);
        } else if (a == "--drift") {
            base.driftPpm = std::strtod(next().c_str(), nullptr);
        } else if (a == "--seconds") {
            seconds = std::strtod(next().c_str(), nullptr);
        } else if (a == "--count") {
            count = static_cast<int>(std::strtol(next().c_str(), nullptr, 10));
        } else if (a == "--seed") {
            base.seed = static_cast<std::uint32_t>(std::strtoul(next().c_str(), nullptr, 10));
        } else if (a == "--uuid") {
            const auto h = next();
            fixedUuid = parseUuid(h);
            if (!fixedUuid) {
                std::fprintf(stderr, "UUID non valido (servono 32 cifre esadecimali): %s\n",
                             h.c_str());
                return 2;
            }
        } else if (a == "--help" || a == "-h") {
            usage();
            return 0;
        } else {
            std::fprintf(stderr, "Opzione sconosciuta: %s\n", a.c_str());
            usage();
            return 2;
        }
    }

    if (!kp::isValidPin(pin)) {
        std::fprintf(stderr, "Il PIN deve avere 4 cifre\n");
        return 2;
    }
    std::copy(pin.begin(), pin.end(), base.pin.begin());
    if (port < 1 || port > 65535) {
        std::fprintf(stderr, "Porta non valida\n");
        return 2;
    }
    const auto server = net::parseIpv4(ip, static_cast<std::uint16_t>(port));
    if (!server) {
        std::fprintf(stderr, "Indirizzo IPv4 non valido: %s\n", ip.c_str());
        return 2;
    }
    base.server = *server;
    if (!wav.empty()) {
        std::string error;
        auto samples = sim::readWav48kMono(wav, error);
        if (!samples) {
            std::fprintf(stderr, "WAV: %s\n", error.c_str());
            return 2;
        }
        base.samples = std::move(*samples);
    }
    if (count < 1)
        count = 1;

    timeBeginPeriod(1);  // invio ogni 10 ms: serve la risoluzione del timer a 1 ms
    SetConsoleCtrlHandler(onCtrl, TRUE);

    std::vector<std::unique_ptr<sim::PhoneSimulator>> phones;
    for (int i = 0; i < count; ++i) {
        auto cfg = base;
        if (fixedUuid) {
            cfg.uuid = *fixedUuid;
            cfg.uuid.back() = static_cast<std::uint8_t>(cfg.uuid.back() + i);
        } else {
            cfg.uuid = randomUuid();
        }
        cfg.seed = base.seed + static_cast<std::uint32_t>(i);
        if (count > 1)
            cfg.name = base.name + " " + std::to_string(i + 1);
        cfg.toneHz = base.toneHz * (1.0 + 0.25 * i);  // toni diversi per distinguerli a orecchio
        phones.push_back(std::make_unique<sim::PhoneSimulator>(cfg));
        if (!phones.back()->start()) {
            std::fprintf(stderr, "Impossibile aprire il socket UDP\n");
            return 1;
        }
    }

    const auto started = std::chrono::steady_clock::now();
    std::vector<sim::SimState> last(phones.size(), sim::SimState::Idle);
    while (!g_stop) {
        for (std::size_t i = 0; i < phones.size(); ++i) {
            const auto s = phones[i]->state();
            if (s == last[i])
                continue;
            last[i] = s;
            std::printf("[telefono %zu] %s", i + 1, sim::toString(s));
            if (s == sim::SimState::Connected)
                std::printf(" (slot %d)", phones[i]->slot() + 1);
            if (s == sim::SimState::Rejected) {
                if (const auto r = phones[i]->lastReject())
                    std::printf(": %s", sim::toString(*r));
                if (phones[i]->retryAfterSeconds() > 0)
                    std::printf(" (%u s)", phones[i]->retryAfterSeconds());
            }
            std::printf("\n");
            std::fflush(stdout);
        }
        bool allDone = true;
        for (const auto& p : phones) {
            const auto s = p->state();
            if (s != sim::SimState::Rejected && s != sim::SimState::Unreachable)
                allDone = false;
        }
        if (allDone)
            break;
        if (seconds > 0 &&
            std::chrono::steady_clock::now() - started >= std::chrono::duration<double>(seconds))
            break;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }

    int exitCode = 0;
    for (std::size_t i = 0; i < phones.size(); ++i) {
        const auto s = phones[i]->state();
        if (s == sim::SimState::Rejected || s == sim::SimState::Unreachable)
            exitCode = 1;
        phones[i]->disconnect();
        std::printf("[telefono %zu] inviati %llu blocchi, persi di proposito %llu\n", i + 1,
                    static_cast<unsigned long long>(phones[i]->framesSent()),
                    static_cast<unsigned long long>(phones[i]->framesLost()));
    }
    timeEndPeriod(1);
    return exitCode;
}
