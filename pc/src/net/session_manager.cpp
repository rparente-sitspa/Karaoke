#include "session_manager.hpp"

#include <algorithm>

namespace karaoke::net {

namespace {

constexpr auto kSessionTimeout = std::chrono::milliseconds(kp::kSessionTimeoutMs);
constexpr auto kKeepaliveInterval = std::chrono::milliseconds(kp::kKeepaliveIntervalMs);
constexpr auto kBlockDuration = std::chrono::seconds(kp::kBlockSeconds);
// Al massimo una risposta "sessione non attiva" ogni 500 ms per indirizzo: l'audio arriva a
// 100 pacchetti al secondo e non serve rispondere a ognuno.
constexpr auto kNotConnectedReplyInterval = std::chrono::milliseconds(500);

}  // namespace

SessionManager::SessionManager(SendFn send, AudioSink* sink, const kp::Pin& pin)
    : send_(std::move(send)), sink_(sink), pin_(pin) {}

void SessionManager::handlePacket(const Endpoint& from, std::span<const std::uint8_t> bytes,
                                  TimePoint now) {
    const auto header = kp::parseHeader(bytes);
    if (!header)
        return;

    if (header->type == kp::MsgType::Hello) {
        handleHello(from, bytes, now);
        return;
    }
    if (header->version != kp::kVersion)
        return;

    const int slot = findByEndpoint(from);
    if (slot < 0) {
        if (header->type == kp::MsgType::Audio || header->type == kp::MsgType::Keepalive) {
            replyNotConnected(from, now);
        }
        return;
    }

    switch (header->type) {
        case kp::MsgType::Audio:
            if (!kp::parseAudio(bytes))
                return;
            sessions_[slot].lastReceived = now;
            handleAudio(slot, bytes, now);
            break;
        case kp::MsgType::Keepalive:
            if (!kp::isKeepalive(bytes))
                return;
            sessions_[slot].lastReceived = now;
            break;
        case kp::MsgType::Bye:
            if (!kp::isBye(bytes))
                return;
            endSession(slot, DisconnectReason::Bye);
            break;
        default:
            break;  // WELCOME e REJECT non sono attesi dal PC
    }
}

void SessionManager::handleHello(const Endpoint& from, std::span<const std::uint8_t> bytes,
                                 TimePoint now) {
    const auto header = kp::parseHeader(bytes);
    if (header->version != kp::kVersion) {
        sendReject(from, kp::RejectReason::VersionMismatch);
        return;
    }
    const auto hello = kp::parseHello(bytes);
    if (!hello)
        return;

    auto& fail = failures_[hello->uuid];
    if (fail.blockedUntil) {
        if (now < *fail.blockedUntil) {
            const auto left =
                std::chrono::ceil<std::chrono::seconds>(*fail.blockedUntil - now).count();
            sendReject(from, kp::RejectReason::Blocked, static_cast<std::uint16_t>(left));
            return;
        }
        fail = {};  // blocco scaduto: si riparte da zero
    }

    // Telefono già collegato che rimanda HELLO (riconnessione dal suo lato, magari da un nuovo
    // indirizzo): resta collegato anche se nel frattempo il PIN è cambiato.
    if (const int existing = findByUuid(hello->uuid); existing >= 0) {
        auto& s = sessions_[existing];
        s.info.endpoint = from;
        s.info.preset = hello->preset;
        s.lastReceived = now;
        s.lastSequence.reset();  // il telefono riparte dalla sequenza 0
        if (sink_)
            sink_->streamStarted(existing);
        sendWelcome(from, existing);
        return;
    }

    if (hello->pin != pin_) {
        if (++fail.consecutive >= kp::kMaxPinAttempts) {
            fail.blockedUntil = now + kBlockDuration;
            sendReject(from, kp::RejectReason::Blocked, kp::kBlockSeconds);
        } else {
            sendReject(from, kp::RejectReason::WrongPin);
        }
        return;
    }

    const int slot = findFreeSlot();
    if (slot < 0) {
        sendReject(from, kp::RejectReason::ServerFull);
        return;
    }

    failures_.erase(hello->uuid);
    // Se un'altra sessione usava lo stesso indirizzo (telefono reinstallato con nuovo UUID),
    // quella sessione è sicuramente morta.
    if (const int stale = findByEndpoint(from); stale >= 0) {
        endSession(stale, DisconnectReason::Timeout);
    }

    auto& s = sessions_[slot];
    s = {};
    s.active = true;
    s.info.uuid = hello->uuid;
    s.info.name = std::string(hello->name);
    s.info.preset = hello->preset;
    s.info.endpoint = from;
    s.lastReceived = now;
    s.lastKeepaliveSent = now;
    if (sink_)
        sink_->streamStarted(slot);
    sendWelcome(from, slot);

    SessionEvent ev;
    ev.kind = SessionEvent::Kind::Connected;
    ev.slot = slot;
    ev.uuid = s.info.uuid;
    ev.name = s.info.name;
    ev.preset = s.info.preset;
    ev.endpoint = from;
    events_.push_back(std::move(ev));
}

void SessionManager::handleAudio(int slot, std::span<const std::uint8_t> bytes, TimePoint now) {
    const auto audio = kp::parseAudio(bytes);
    auto& s = sessions_[slot];
    if (s.lastSequence && !kp::sequenceAfter(audio->sequence, *s.lastSequence)) {
        ++s.info.framesDiscarded;  // duplicato o arrivato dopo un pacchetto successivo
        return;
    }
    s.lastSequence = audio->sequence;
    ++s.info.framesReceived;
    if (sink_) {
        AudioFrame frame;
        frame.sequence = audio->sequence;
        frame.arrivalNs =
            std::chrono::duration_cast<std::chrono::nanoseconds>(now.time_since_epoch()).count();
        audio->copySamples(frame.samples);
        sink_->frameReceived(slot, frame);
    }
}

void SessionManager::tick(TimePoint now) {
    for (int slot = 0; slot < kp::kMaxPhones; ++slot) {
        auto& s = sessions_[slot];
        if (!s.active)
            continue;
        if (now - s.lastReceived >= kSessionTimeout) {
            endSession(slot, DisconnectReason::Timeout);
            continue;
        }
        if (now - s.lastKeepaliveSent >= kKeepaliveInterval) {
            std::array<std::uint8_t, kp::kHeaderSize> buf{};
            send_(s.info.endpoint, std::span(buf.data(), kp::writeKeepalive(buf)));
            s.lastKeepaliveSent = now;
        }
    }
    std::erase_if(notConnectedReplies_,
                  [now](const auto& e) { return now - e.second > std::chrono::seconds(5); });
    std::erase_if(failures_, [now](const auto& e) {
        return e.second.blockedUntil && now >= *e.second.blockedUntil;
    });
}

void SessionManager::disconnectAll() {
    for (int slot = 0; slot < kp::kMaxPhones; ++slot) {
        if (!sessions_[slot].active)
            continue;
        // Il telefono se ne accorge subito invece di aspettare il proprio timeout di 3 s.
        sendReject(sessions_[slot].info.endpoint, kp::RejectReason::NotConnected);
        endSession(slot, DisconnectReason::Shutdown);
    }
}

std::vector<SessionEvent> SessionManager::takeEvents() {
    std::vector<SessionEvent> out;
    out.swap(events_);
    return out;
}

int SessionManager::connectedCount() const {
    return static_cast<int>(std::count_if(sessions_.begin(), sessions_.end(),
                                          [](const Session& s) { return s.active; }));
}

std::optional<SessionInfo> SessionManager::session(int slot) const {
    if (slot < 0 || slot >= kp::kMaxPhones || !sessions_[slot].active)
        return std::nullopt;
    return sessions_[slot].info;
}

void SessionManager::replyNotConnected(const Endpoint& from, TimePoint now) {
    auto it = notConnectedReplies_.find(from);
    if (it != notConnectedReplies_.end() && now - it->second < kNotConnectedReplyInterval)
        return;
    notConnectedReplies_[from] = now;
    sendReject(from, kp::RejectReason::NotConnected);
}

void SessionManager::sendWelcome(const Endpoint& to, int slot) {
    std::array<std::uint8_t, kp::kWelcomeSize> buf{};
    send_(to, std::span(buf.data(), kp::writeWelcome(buf, {static_cast<std::uint8_t>(slot)})));
}

void SessionManager::sendReject(const Endpoint& to, kp::RejectReason reason,
                                std::uint16_t seconds) {
    std::array<std::uint8_t, kp::kRejectSize> buf{};
    send_(to, std::span(buf.data(), kp::writeReject(buf, {reason, seconds})));
}

void SessionManager::endSession(int slot, DisconnectReason reason) {
    auto& s = sessions_[slot];
    if (!s.active)
        return;
    s.active = false;
    if (sink_)
        sink_->streamEnded(slot);

    SessionEvent ev;
    ev.kind = SessionEvent::Kind::Disconnected;
    ev.slot = slot;
    ev.uuid = s.info.uuid;
    ev.name = s.info.name;
    ev.preset = s.info.preset;
    ev.endpoint = s.info.endpoint;
    ev.reason = reason;
    events_.push_back(std::move(ev));
}

int SessionManager::findByEndpoint(const Endpoint& e) const {
    for (int i = 0; i < kp::kMaxPhones; ++i) {
        if (sessions_[i].active && sessions_[i].info.endpoint == e)
            return i;
    }
    return -1;
}

int SessionManager::findByUuid(const kp::Uuid& uuid) const {
    for (int i = 0; i < kp::kMaxPhones; ++i) {
        if (sessions_[i].active && sessions_[i].info.uuid == uuid)
            return i;
    }
    return -1;
}

int SessionManager::findFreeSlot() const {
    for (int i = 0; i < kp::kMaxPhones; ++i) {
        if (!sessions_[i].active)
            return i;
    }
    return -1;
}

}  // namespace karaoke::net
