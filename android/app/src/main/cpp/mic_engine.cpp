#include "mic_engine.h"

#include <android/log.h>
#include <android/multinetwork.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <pthread.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <unistd.h>

#include <chrono>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "KaraokeMic", __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, "KaraokeMic", __VA_ARGS__)

namespace karaoke::android {

namespace {

using Clock = kp::ClientSession::Clock;

const char* presetName(kp::MicPreset p) {
    switch (p) {
        case kp::MicPreset::Unprocessed:
            return "Unprocessed";
        case kp::MicPreset::VoicePerformance:
            return "VoicePerformance";
        case kp::MicPreset::Generic:
            return "Generic";
    }
    return "?";
}

oboe::InputPreset toOboe(kp::MicPreset p) {
    switch (p) {
        case kp::MicPreset::Unprocessed:
            return oboe::InputPreset::Unprocessed;
        case kp::MicPreset::VoicePerformance:
            return oboe::InputPreset::VoicePerformance;
        case kp::MicPreset::Generic:
            return oboe::InputPreset::Generic;
    }
    return oboe::InputPreset::Generic;
}

}  // namespace

MicEngine::~MicEngine() {
    stop();
}

int MicEngine::start(const StartParams& p) {
    stop();
    params_ = p;
    sockaddr_in addr{};
    if (inet_pton(AF_INET, p.host.c_str(), &addr.sin_addr) != 1 || p.port < 1 || p.port > 65535)
        return kErrorAddress;
    if (!openSocket(p.networkHandle))
        return kErrorSocket;
    if (!openStream(p.firstPreset)) {
        closeSocket();
        return kErrorMicrophone;
    }
    state_ = kp::ClientState::Connecting;
    running_ = true;
    thread_ = std::thread([this] { run(); });
    return 0;
}

void MicEngine::stop() {
    if (thread_.joinable()) {
        running_ = false;  // il thread manda BYE prima di uscire
        thread_.join();
    }
    closeStream();
    closeSocket();
    state_ = kp::ClientState::Disconnected;
}

void MicEngine::networkChanged(std::int64_t networkHandle) {
    pendingNetwork_ = networkHandle;
}

bool MicEngine::openSocket(std::int64_t networkHandle) {
    socket_ = ::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (socket_ < 0)
        return false;
    // Legato alla rete Wi-Fi: se il Wi-Fi non ha Internet Android potrebbe preferire la rete
    // mobile, da cui il PC di casa non è raggiungibile.
    if (networkHandle != 0 &&
        android_setsocknetwork(static_cast<net_handle_t>(networkHandle), socket_) != 0)
        LOGW("Socket non legato alla rete Wi-Fi (errore %d)", errno);
    fcntl(socket_, F_SETFL, fcntl(socket_, F_GETFL) | O_NONBLOCK);
    // Pacchetti audio prioritari sul Wi-Fi (WMM "voce").
    const int tos = 0xB8;  // DSCP EF
    setsockopt(socket_, IPPROTO_IP, IP_TOS, &tos, sizeof tos);
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<std::uint16_t>(params_.port));
    inet_pton(AF_INET, params_.host.c_str(), &addr.sin_addr);
    // connect(): send() senza indirizzo e recv() solo dal PC.
    if (::connect(socket_, reinterpret_cast<sockaddr*>(&addr), sizeof addr) != 0) {
        LOGW("connect() fallita (errore %d): riprovo al prossimo cambio di rete", errno);
    }
    return true;
}

void MicEngine::closeSocket() {
    if (socket_ >= 0)
        ::close(socket_);
    socket_ = -1;
}

bool MicEngine::openStream(kp::MicPreset first) {
    std::lock_guard lock(streamMutex_);
    // Ripiego dei preset (spec android-mic-client, "Cattura senza filtri con ripiego").
    const kp::MicPreset order[] = {kp::MicPreset::Unprocessed, kp::MicPreset::VoicePerformance,
                                   kp::MicPreset::Generic};
    bool started = false;
    for (auto preset : order) {
        if (static_cast<int>(preset) < static_cast<int>(first))
            continue;
        oboe::AudioStreamBuilder b;
        b.setDirection(oboe::Direction::Input)
            ->setPerformanceMode(oboe::PerformanceMode::LowLatency)
            ->setSharingMode(oboe::SharingMode::Exclusive)
            ->setFormat(oboe::AudioFormat::I16)
            ->setChannelCount(oboe::ChannelCount::Mono)
            ->setSampleRate(kp::kSampleRate)
            ->setSampleRateConversionQuality(oboe::SampleRateConversionQuality::Medium)
            ->setInputPreset(toOboe(preset))
            ->setDataCallback(this)
            ->setErrorCallback(this);
        const auto r = b.openStream(stream_);
        if (r != oboe::Result::OK) {
            LOGW("Preset %s non disponibile: %s", presetName(preset), oboe::convertToText(r));
            continue;
        }
        if (stream_->requestStart() != oboe::Result::OK) {
            stream_->close();
            stream_.reset();
            continue;
        }
        preset_ = preset;
        LOGI("Microfono: preset %s, %d Hz, burst %d frame, %s, %s", presetName(preset),
             stream_->getSampleRate(), stream_->getFramesPerBurst(),
             stream_->getSharingMode() == oboe::SharingMode::Exclusive ? "esclusivo" : "condiviso",
             stream_->getPerformanceMode() == oboe::PerformanceMode::LowLatency
                 ? "bassa latenza"
                 : "latenza normale");
        started = true;
        break;
    }
    return started;
}

void MicEngine::closeStream() {
    std::lock_guard lock(streamMutex_);
    if (stream_) {
        stream_->stop();
        stream_->close();
        stream_.reset();
    }
}

oboe::DataCallbackResult MicEngine::onAudioReady(oboe::AudioStream*, void* data, int32_t frames) {
    ring_.write(static_cast<const std::int16_t*>(data), static_cast<std::size_t>(frames));
    return oboe::DataCallbackResult::Continue;
}

void MicEngine::onErrorAfterClose(oboe::AudioStream*, oboe::Result error) {
    // Es. cuffie collegate o scollegate: il flusso si chiude e va riaperto (dal thread di invio).
    LOGW("Microfono chiuso (%s): lo riapro", oboe::convertToText(error));
    restartStream_ = true;
}

void MicEngine::run() {
    pthread_setname_np(pthread_self(), "KaraokeMicSend");
    setpriority(PRIO_PROCESS, 0, -16);  // come i thread audio di Android; se non concesso, pazienza

    kp::ClientSession session([this](std::span<const std::uint8_t> b) {
        if (socket_ >= 0)
            ::send(socket_, b.data(), b.size(), MSG_DONTWAIT);
    });
    kp::ClientSession::Params cp;
    cp.uuid = params_.uuid;
    cp.pin = params_.pin;
    cp.preset = preset_.load();
    cp.name = params_.name;
    session.connect(cp, Clock::now());
    LOGI("Connessione a %s:%d come \"%s\"", params_.host.c_str(), params_.port,
         params_.name.c_str());

    std::array<std::uint8_t, 1500> rx{};
    std::array<std::int16_t, kp::kFrameSamples> block{};
    kp::ClientState last = session.state();
    while (running_) {
        const auto now = Clock::now();

        if (const auto net = pendingNetwork_.exchange(-1); net >= 0) {
            LOGI("Rete cambiata: riapro il socket");
            closeSocket();
            openSocket(net);
            session.networkChanged(now);
        }
        if (restartStream_.exchange(false)) {
            closeStream();
            if (!openStream(preset_.load()))
                LOGW("Microfono non riaperto");
        }

        for (;;) {
            const auto n = ::recv(socket_, rx.data(), rx.size(), MSG_DONTWAIT);
            if (n <= 0)
                break;
            session.onPacket(std::span(rx.data(), static_cast<std::size_t>(n)), now);
        }

        const auto st = session.state();
        if (st != last) {
            if (st == kp::ClientState::Connected) {
                ring_.clear();  // niente audio vecchio accumulato durante l'aggancio
                LOGI("Connesso, slot %d", session.slot() + 1);
            } else {
                LOGI("Stato %d", static_cast<int>(st));
            }
            last = st;
        }

        while (ring_.available() >= kp::kFrameSamples) {
            ring_.read(block.data(), block.size());
            session.sendAudio(block, now);
        }
        session.tick(now);

        state_ = session.state();
        retryAfter_ = session.retryAfterSeconds();
        slot_ = session.slot();
        usleep(1000);
    }
    session.disconnect();  // BYE
    LOGI("Disconnesso");
}

}  // namespace karaoke::android
