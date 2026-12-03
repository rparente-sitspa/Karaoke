#include "phone_simulator.hpp"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <numbers>
#include <random>

namespace karaoke::sim {

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

const char* toString(SimState s) {
    switch (s) {
        case SimState::Idle:
            return "Disconnesso";
        case SimState::Connecting:
            return "Connessione…";
        case SimState::Connected:
            return "Connesso";
        case SimState::Reconnecting:
            return "Riconnessione…";
        case SimState::Rejected:
            return "Rifiutato";
        case SimState::Unreachable:
            return "PC non raggiungibile: controlla firewall e rete ospiti";
        case SimState::Stopped:
            return "Fermato";
    }
    return "?";
}

const char* toString(kp::RejectReason r) {
    switch (r) {
        case kp::RejectReason::WrongPin:
            return "PIN errato";
        case kp::RejectReason::ServerFull:
            return "Server pieno";
        case kp::RejectReason::Blocked:
            return "Bloccato, riprova tra qualche minuto";
        case kp::RejectReason::VersionMismatch:
            return "Versione non compatibile, aggiorna l'app";
        case kp::RejectReason::NotConnected:
            return "Sessione non attiva";
    }
    return "?";
}

PhoneSimulator::PhoneSimulator(SimConfig config) : config_(std::move(config)) {}

PhoneSimulator::~PhoneSimulator() {
    stopThread(false);
}

bool PhoneSimulator::start() {
    stopThread(false);
    socket_ = std::make_unique<net::UdpSocket>();
    if (socket_->open(0) != net::SocketError::None)
        return false;
    framesSent_ = 0;
    framesLost_ = 0;
    slot_ = -1;
    {
        std::lock_guard lock(mutex_);
        lastReject_.reset();
    }
    state_ = SimState::Connecting;
    running_ = true;
    thread_ = std::thread([this] { run(); });
    return true;
}

void PhoneSimulator::disconnect() {
    stopThread(true);
}

void PhoneSimulator::vanish() {
    stopThread(false);
}

void PhoneSimulator::stopThread(bool sendBye) {
    if (!thread_.joinable())
        return;
    sendByeOnStop_ = sendBye;
    running_ = false;
    thread_.join();
    socket_.reset();
    state_ = SimState::Stopped;
}

std::optional<kp::RejectReason> PhoneSimulator::lastReject() const {
    std::lock_guard lock(mutex_);
    return lastReject_;
}

bool PhoneSimulator::waitFor(SimState s, std::chrono::milliseconds timeout) const {
    const auto until = Clock::now() + timeout;
    while (Clock::now() < until) {
        if (state_.load() == s)
            return true;
        std::this_thread::sleep_for(5ms);
    }
    return state_.load() == s;
}

void PhoneSimulator::run() {
    std::mt19937 rng(config_.seed);
    std::uniform_real_distribution<double> uniform(0.0, 1.0);

    const auto framePeriod = std::chrono::duration_cast<Clock::duration>(
        std::chrono::duration<double, std::milli>(10.0 / (1.0 + config_.driftPpm / 1e6)));

    std::uint64_t sampleIndex = 0;
    std::uint32_t sequence = 0;
    auto nextSample = [&]() -> std::int16_t {
        if (!config_.samples.empty()) {
            return config_.samples[sampleIndex++ % config_.samples.size()];
        }
        const double t = static_cast<double>(sampleIndex++) / kp::kSampleRate;
        return static_cast<std::int16_t>(config_.amplitude * 32767.0 *
                                         std::sin(2.0 * std::numbers::pi * config_.toneHz * t));
    };

    struct Pending {
        Clock::time_point sendAt;
        std::array<std::uint8_t, kp::kAudioSize> bytes;
    };
    std::vector<Pending> pending;

    auto sendHello = [&] {
        kp::Hello h;
        h.uuid = config_.uuid;
        h.pin = config_.pin;
        h.preset = config_.preset;
        h.name = config_.name;
        std::array<std::uint8_t, kp::kHelloMaxSize> buf{};
        socket_->send(config_.server, std::span(buf.data(), kp::writeHello(buf, h)));
    };

    auto now = Clock::now();
    auto connectStarted = now;
    auto lastHello = now;
    auto lastReceived = now;
    auto nextFrame = now;
    sendHello();

    // Ritmo dei pacchetti con un timer ad alta risoluzione: le attese di Winsock (e sleep_for)
    // durano un tick di Windows (~15,6 ms) e farebbero partire i pacchetti a raffiche, mentre un
    // telefono vero invia ogni 10 ms. Il socket si legge senza attendere.
    HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                          TIMER_ALL_ACCESS);
    auto waitUntil = [timer](Clock::time_point t) {
        const auto dt = t - Clock::now();
        if (dt <= Clock::duration::zero())
            return;
        if (!timer) {
            std::this_thread::sleep_for(dt);
            return;
        }
        LARGE_INTEGER due;
        due.QuadPart = -std::max<long long>(
            1, std::chrono::duration_cast<std::chrono::nanoseconds>(dt).count() / 100);
        SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE);
        WaitForSingleObject(timer, INFINITE);
    };

    std::array<std::uint8_t, kp::kMaxPacketSize + 1> rx{};
    bool stop = false;
    while (running_ && !stop) {
        net::Endpoint from;
        std::optional<std::size_t> n;
        while (!stop && (n = socket_->receive(rx, from, 0ms))) {
            if (from != config_.server)
                continue;
            now = Clock::now();
            const SimState st = state_.load();
            const std::span<const std::uint8_t> msg(rx.data(), *n);
            lastReceived = now;
            if (const auto w = kp::parseWelcome(msg)) {
                if (st != SimState::Connected) {
                    // Nuova sessione (o ripresa): il flusso riparte dalla sequenza 0.
                    sequence = 0;
                    pending.clear();
                    nextFrame = now;
                }
                slot_ = w->slot;
                state_ = SimState::Connected;
            } else if (const auto r = kp::parseReject(msg)) {
                {
                    std::lock_guard lock(mutex_);
                    lastReject_ = r->reason;
                }
                retryAfter_ = r->retryAfterSeconds;
                if (r->reason == kp::RejectReason::NotConnected) {
                    if (st == SimState::Connected) {
                        state_ = SimState::Reconnecting;
                        sendHello();
                        lastHello = now;
                    }
                } else if (st == SimState::Connecting || st == SimState::Reconnecting) {
                    state_ = SimState::Rejected;  // come l'app: mostra il motivo e si ferma
                    stop = true;
                }
            }
            // I KEEPALIVE del PC servono solo ad aggiornare lastReceived.
        }
        if (stop)
            break;
        now = Clock::now();

        switch (state_.load()) {
            case SimState::Connecting:
                if (now - connectStarted >= std::chrono::milliseconds(kp::kConnectTimeoutMs)) {
                    state_ = SimState::Unreachable;
                    running_ = false;
                } else if (now - lastHello >= std::chrono::milliseconds(kp::kHelloIntervalMs)) {
                    sendHello();
                    lastHello = now;
                }
                break;
            case SimState::Reconnecting:
                if (now - lastHello >= std::chrono::milliseconds(kp::kReconnectIntervalMs)) {
                    sendHello();
                    lastHello = now;
                }
                break;
            case SimState::Connected: {
                if (now - lastReceived >= std::chrono::milliseconds(kp::kSessionTimeoutMs)) {
                    state_ = SimState::Reconnecting;  // il PC è sparito
                    sendHello();
                    lastHello = now;
                    break;
                }
                while (nextFrame <= now) {
                    std::array<std::int16_t, kp::kFrameSamples> s;
                    for (auto& v : s)
                        v = nextSample();
                    const std::uint32_t seq = sequence++;
                    const auto frameTime = nextFrame;
                    nextFrame += framePeriod;
                    if (uniform(rng) * 100.0 < config_.lossPercent) {
                        ++framesLost_;
                        continue;
                    }
                    Pending p;
                    p.sendAt = frameTime + std::chrono::duration_cast<Clock::duration>(
                                               std::chrono::duration<double, std::milli>(
                                                   uniform(rng) * config_.jitterMs));
                    kp::writeAudio(p.bytes, seq, s);
                    pending.push_back(p);
                }
                // Invio in ordine di orario: con il jitter i pacchetti possono scambiarsi.
                std::sort(pending.begin(), pending.end(),
                          [](const Pending& a, const Pending& b) { return a.sendAt < b.sendAt; });
                auto it = pending.begin();
                for (; it != pending.end() && it->sendAt <= now; ++it) {
                    socket_->send(config_.server, it->bytes);
                    ++framesSent_;
                }
                pending.erase(pending.begin(), it);
                break;
            }
            default:
                break;
        }

        // Prossimo risveglio: il prossimo blocco o invio in attesa, comunque entro 2 ms per
        // leggere le risposte del PC.
        auto wake = Clock::now() + 2ms;
        if (state_.load() == SimState::Connected) {
            wake = std::min(wake, nextFrame);
            if (!pending.empty())
                wake = std::min(wake, pending.front().sendAt);
        }
        waitUntil(wake);
    }
    if (timer)
        CloseHandle(timer);

    if (sendByeOnStop_ && socket_) {
        std::array<std::uint8_t, kp::kHeaderSize> bye{};
        socket_->send(config_.server, std::span(bye.data(), kp::writeBye(bye)));
    }
}

std::optional<std::vector<std::int16_t>> readWav48kMono(const std::string& path,
                                                        std::string& error) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        error = "impossibile aprire " + path;
        return std::nullopt;
    }
    auto read32 = [&in] {
        std::uint8_t b[4]{};
        in.read(reinterpret_cast<char*>(b), 4);
        return static_cast<std::uint32_t>(b[0] | b[1] << 8 | b[2] << 16 | b[3] << 24);
    };
    auto read16 = [&in] {
        std::uint8_t b[2]{};
        in.read(reinterpret_cast<char*>(b), 2);
        return static_cast<std::uint16_t>(b[0] | b[1] << 8);
    };
    char tag[4];
    in.read(tag, 4);
    read32();
    char wave[4];
    in.read(wave, 4);
    if (std::string(tag, 4) != "RIFF" || std::string(wave, 4) != "WAVE") {
        error = "non è un file WAV";
        return std::nullopt;
    }
    bool formatOk = false;
    while (in) {
        char id[4];
        in.read(id, 4);
        const std::uint32_t size = read32();
        if (!in)
            break;
        const std::string chunk(id, 4);
        if (chunk == "fmt ") {
            const auto format = read16();
            const auto channels = read16();
            const auto rate = read32();
            read32();
            read16();
            const auto bits = read16();
            if (size > 16)
                in.ignore(size - 16);
            formatOk = format == 1 && channels == 1 && rate == 48000 && bits == 16;
            if (!formatOk) {
                error = "serve PCM 16 bit, mono, 48 kHz";
                return std::nullopt;
            }
        } else if (chunk == "data") {
            if (!formatOk)
                break;
            std::vector<std::int16_t> samples(size / 2);
            for (auto& s : samples)
                s = static_cast<std::int16_t>(read16());
            return samples;
        } else {
            in.ignore(size + (size & 1));
        }
    }
    error = "WAV senza dati audio validi";
    return std::nullopt;
}

}  // namespace karaoke::sim
