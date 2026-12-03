// karaoke_console: l'app PC senza finestra (rete + mix + uscita WASAPI), per provare l'uscita
// audio con il simulatore prima che ci sia la finestra. Comandi da tastiera, vedi `h`.

#include <windows.h>
// clang-format off
#include <objbase.h>
// clang-format on

#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <iostream>
#include <mutex>
#include <numbers>
#include <string>
#include <thread>

#include "audio/frame_router.hpp"
#include "audio/mixer.hpp"
#include "net/network_server.hpp"
#include "output/output_manager.hpp"
#include "util/log.hpp"

using namespace karaoke;
using namespace std::chrono_literals;
namespace kp = karaoke::protocol;

namespace {

void help() {
    std::puts(
        "Comandi (scrivi e premi Invio):\n"
        "  l        elenco delle uscite (* = attiva)\n"
        "  0        uscita predefinita di Windows\n"
        "  <n>      uscita numero n dell'elenco\n"
        "  t        tono di prova acceso/spento\n"
        "  s        stato: uscita e telefoni collegati\n"
        "  h        questo aiuto\n"
        "  q        esci");
}

void usage() {
    std::puts(
        "Uso: karaoke_console [opzioni]\n"
        "  --port <n>       porta UDP (predefinita 47820)\n"
        "  --pin <4 cifre>  PIN di sessione (predefinito 0000)\n"
        "  --tone <Hz>      tono di prova acceso all'avvio, a questa frequenza\n"
        "  --level <0..1>   ampiezza del tono (predefinita 0.2)\n"
        "  --log <file>     scrive il log anche su file");
}

const char* reasonText(net::DisconnectReason r) {
    switch (r) {
        case net::DisconnectReason::Bye:
            return "disconnesso dal telefono";
        case net::DisconnectReason::Timeout:
            return "nessun dato per 3 s";
        case net::DisconnectReason::Shutdown:
            return "chiusura del PC";
    }
    return "?";
}

}  // namespace

int main(int argc, char** argv) {
    long port = kp::kDefaultPort;
    std::string pin = "0000";
    double toneHz = 440.0;
    bool toneAtStart = false;
    float level = 0.2f;
    std::string logFile;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto next = [&]() -> std::string {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "Manca il valore di %s\n", a.c_str());
                std::exit(2);
            }
            return argv[++i];
        };
        if (a == "--port") {
            port = std::strtol(next().c_str(), nullptr, 10);
        } else if (a == "--pin") {
            pin = next();
        } else if (a == "--tone") {
            toneHz = std::strtod(next().c_str(), nullptr);
            toneAtStart = true;
        } else if (a == "--level") {
            level = static_cast<float>(std::strtod(next().c_str(), nullptr));
        } else if (a == "--log") {
            logFile = next();
        } else {
            usage();
            return a == "--help" || a == "-h" ? 0 : 2;
        }
    }
    if (!kp::isValidPin(pin) || port < 1 || port > 65535) {
        std::fprintf(stderr, "PIN (4 cifre) o porta non validi\n");
        return 2;
    }
    kp::Pin kpPin;
    std::copy(pin.begin(), pin.end(), kpPin.begin());

    SetConsoleOutputCP(CP_UTF8);
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    util::setLogSink([](const std::string& line) { std::printf("%s\n", line.c_str()); });
    if (!logFile.empty())
        util::setLogFile(std::wstring(logFile.begin(), logFile.end()));

    audio::FrameRouter router;
    audio::Mixer mixer(router);
    net::NetworkServer server(&router);

    // Tono di prova sommato al mix: verifica uscita, altezza (conversione di frequenza) e
    // convivenza con le altre app anche senza telefoni.
    std::atomic<bool> toneOn{toneAtStart};
    double phase = 0.0;  // solo thread audio
    const double step = 2.0 * std::numbers::pi * toneHz / kp::kSampleRate;
    output::OutputManager output([&](float* block, std::int64_t nowNs) {
        mixer.render(block, nowNs);
        if (!toneOn.load(std::memory_order_relaxed))
            return;
        for (std::size_t i = 0; i < kp::kFrameSamples; ++i) {
            block[i] += level * static_cast<float>(std::sin(phase));
            phase = std::fmod(phase + step, 2.0 * std::numbers::pi);
        }
    });

    if (server.start(static_cast<std::uint16_t>(port), kpPin) != net::SocketError::None) {
        std::printf("Porta %ld non disponibile: %s\n", port, server.lastErrorText().c_str());
    } else {
        std::printf("In ascolto sulla porta %ld, PIN %s\n", port, pin.c_str());
    }
    if (!output.start(L""))
        std::printf("Nessuna uscita audio: %s\n", output.lastError().c_str());
    help();

    std::mutex inputMutex;
    std::deque<std::string> input;
    std::thread([&] {
        std::string line;
        while (std::getline(std::cin, line)) {
            // Via spazi, a capo di Windows e un eventuale BOM UTF-8 (input da pipe).
            if (line.size() >= 3 && static_cast<unsigned char>(line[0]) == 0xEF &&
                static_cast<unsigned char>(line[1]) == 0xBB &&
                static_cast<unsigned char>(line[2]) == 0xBF)
                line.erase(0, 3);
            while (!line.empty() && std::isspace(static_cast<unsigned char>(line.back())))
                line.pop_back();
            while (!line.empty() && std::isspace(static_cast<unsigned char>(line.front())))
                line.erase(0, 1);
            std::lock_guard lock(inputMutex);
            input.push_back(line);
        }
        std::lock_guard lock(inputMutex);
        input.push_back("q");
    }).detach();

    auto printDevices = [&] {
        const auto active = output.activeInfo().deviceId;
        std::printf("  0  %s uscita predefinita di Windows\n",
                    output.selectedId().empty() ? "[scelta]" : "        ");
        int n = 1;
        for (const auto& d : output.devices()) {
            std::printf("  %d %s %s%s\n", n++, d.id == active ? "*" : " ", d.name.c_str(),
                        d.id == output.selectedId() ? "  [scelta]" : "");
        }
    };

    bool quit = false;
    while (!quit) {
        std::deque<std::string> lines;
        {
            std::lock_guard lock(inputMutex);
            lines.swap(input);
        }
        for (const auto& cmd : lines) {
            if (cmd == "q") {
                quit = true;
            } else if (cmd == "h") {
                help();
            } else if (cmd == "l") {
                printDevices();
            } else if (cmd == "t") {
                toneOn = !toneOn;
                std::printf("Tono di prova %s (%.0f Hz)\n", toneOn ? "acceso" : "spento", toneHz);
            } else if (cmd == "s") {
                const auto info = output.activeInfo();
                std::printf("Uscita: %s, %s, periodo %.2f ms, %s\n",
                            output.isPlaying() ? output.activeName().c_str() : "nessuna",
                            info.format.toString().c_str(), info.periodMs(),
                            info.audioClient3 ? "IAudioClient3" : "IAudioClient");
                for (int slot = 0; slot < kp::kMaxPhones; ++slot) {
                    if (!router.slot(slot).active.load())
                        continue;
                    auto& c = mixer.controls(slot);
                    std::printf(
                        "  Telefono %d: picco %.1f dBFS, buffer %.1f ms, deriva %+.0f ppm, "
                        "mascherati %u, scartati %u\n",
                        slot + 1, c.peakDb.load(), c.fillMs.load(), c.driftPpm.load(),
                        c.concealedBlocks.load(), c.droppedBlocks.load());
                }
            } else if (!cmd.empty() && std::isdigit(static_cast<unsigned char>(cmd[0]))) {
                const int n = std::atoi(cmd.c_str());
                if (n == 0) {
                    output.select(L"");
                } else if (n <= static_cast<int>(output.devices().size())) {
                    output.select(output.devices()[n - 1].id);
                } else {
                    std::puts("Numero non valido: vedi `l`");
                }
            } else if (!cmd.empty()) {
                help();
            }
        }

        for (const auto& e : server.takeEvents()) {
            if (e.kind == net::SessionEvent::Kind::Connected) {
                std::printf("Telefono %d collegato: %s (%s)\n", e.slot + 1, e.name.c_str(),
                            e.endpoint.toString().c_str());
            } else {
                std::printf("Telefono %d scollegato: %s\n", e.slot + 1, reasonText(e.reason));
            }
        }
        if (output.poll()) {
            std::puts("Uscite aggiornate:");
            printDevices();
        }
        std::this_thread::sleep_for(50ms);
    }

    output.stop();
    server.stop();
    util::setLogSink(nullptr);
    CoUninitialize();
    return 0;
}
