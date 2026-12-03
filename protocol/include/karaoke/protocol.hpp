// Protocollo Karaoke Mic, versione 1. Specifica: protocol/PROTOCOL.md.
// Header-only, condiviso tra l'app PC e il modulo NDK dell'app Android.
// Nessuna allocazione: serializzazione e parsing lavorano su buffer forniti dal chiamante.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace karaoke::protocol {

// --- Costanti ---------------------------------------------------------------------------------

inline constexpr std::uint8_t kMagic0 = 'K';
inline constexpr std::uint8_t kMagic1 = 'M';
inline constexpr std::uint8_t kVersion = 1;

inline constexpr std::uint16_t kDefaultPort = 47820;
inline constexpr int kSampleRate = 48000;
inline constexpr std::size_t kFrameSamples = 480;  // 10 ms a 48 kHz
inline constexpr int kMaxPhones = 4;

inline constexpr int kHelloIntervalMs = 500;
inline constexpr int kConnectTimeoutMs = 3000;
inline constexpr int kKeepaliveIntervalMs = 500;
inline constexpr int kSessionTimeoutMs = 3000;
inline constexpr int kReconnectIntervalMs = 1000;
inline constexpr int kMaxPinAttempts = 5;
inline constexpr int kBlockSeconds = 300;

inline constexpr std::size_t kHeaderSize = 4;
inline constexpr std::size_t kUuidSize = 16;
inline constexpr std::size_t kPinSize = 4;
inline constexpr std::size_t kMaxNameSize = 64;
inline constexpr std::size_t kHelloMinSize = kHeaderSize + kUuidSize + kPinSize + 2 + 1;
inline constexpr std::size_t kHelloMaxSize = kHeaderSize + kUuidSize + kPinSize + 2 + kMaxNameSize;
inline constexpr std::size_t kWelcomeSize = kHeaderSize + 1;
inline constexpr std::size_t kRejectSize = kHeaderSize + 3;
inline constexpr std::size_t kAudioSize = kHeaderSize + 4 + kFrameSamples * 2;
inline constexpr std::size_t kMaxPacketSize = kAudioSize;

enum class MsgType : std::uint8_t {
    Hello = 1,
    Welcome = 2,
    Reject = 3,
    Audio = 4,
    Keepalive = 5,
    Bye = 6,
};

enum class RejectReason : std::uint8_t {
    WrongPin = 1,
    ServerFull = 2,
    Blocked = 3,
    VersionMismatch = 4,
    NotConnected = 5,
};

enum class MicPreset : std::uint8_t {
    Unprocessed = 1,
    VoicePerformance = 2,
    Generic = 3,
};

using Uuid = std::array<std::uint8_t, kUuidSize>;
using Pin = std::array<char, kPinSize>;

// --- Messaggi ---------------------------------------------------------------------------------

struct Header {
    std::uint8_t version = kVersion;
    MsgType type = MsgType::Keepalive;
};

struct Hello {
    Uuid uuid{};
    Pin pin{};
    MicPreset preset = MicPreset::Generic;
    std::string_view name;  // punta nel buffer di origine dopo il parsing
};

struct Welcome {
    std::uint8_t slot = 0;
};

struct Reject {
    RejectReason reason = RejectReason::WrongPin;
    std::uint16_t retryAfterSeconds = 0;
};

struct Audio {
    std::uint32_t sequence = 0;
    // Campioni little-endian nel buffer di origine: si leggono con sampleAt() o copySamples().
    std::span<const std::uint8_t> rawSamples;

    std::int16_t sampleAt(std::size_t i) const {
        return static_cast<std::int16_t>(static_cast<std::uint16_t>(rawSamples[2 * i]) |
                                         static_cast<std::uint16_t>(rawSamples[2 * i + 1]) << 8);
    }
    void copySamples(std::span<std::int16_t, kFrameSamples> out) const {
        for (std::size_t i = 0; i < kFrameSamples; ++i)
            out[i] = sampleAt(i);
    }
};

// --- Utilità --------------------------------------------------------------------------------

inline bool isValidPin(std::string_view pin) {
    if (pin.size() != kPinSize)
        return false;
    for (char c : pin) {
        if (c < '0' || c > '9')
            return false;
    }
    return true;
}

inline bool isValidPin(const Pin& pin) {
    return isValidPin(std::string_view(pin.data(), pin.size()));
}

inline bool isValidPreset(std::uint8_t v) {
    return v >= static_cast<std::uint8_t>(MicPreset::Unprocessed) &&
           v <= static_cast<std::uint8_t>(MicPreset::Generic);
}

// true se `a` viene dopo `b` nel flusso, tenendo conto del giro del contatore a 32 bit.
inline bool sequenceAfter(std::uint32_t a, std::uint32_t b) {
    return static_cast<std::int32_t>(a - b) > 0;
}

namespace detail {

inline void put16(std::uint8_t* p, std::uint16_t v) {
    p[0] = static_cast<std::uint8_t>(v);
    p[1] = static_cast<std::uint8_t>(v >> 8);
}
inline void put32(std::uint8_t* p, std::uint32_t v) {
    for (int i = 0; i < 4; ++i)
        p[i] = static_cast<std::uint8_t>(v >> (8 * i));
}
inline std::uint16_t get16(const std::uint8_t* p) {
    return static_cast<std::uint16_t>(p[0] | (p[1] << 8));
}
inline std::uint32_t get32(const std::uint8_t* p) {
    return static_cast<std::uint32_t>(p[0]) | static_cast<std::uint32_t>(p[1]) << 8 |
           static_cast<std::uint32_t>(p[2]) << 16 | static_cast<std::uint32_t>(p[3]) << 24;
}
inline void putHeader(std::uint8_t* p, MsgType type) {
    p[0] = kMagic0;
    p[1] = kMagic1;
    p[2] = kVersion;
    p[3] = static_cast<std::uint8_t>(type);
}

}  // namespace detail

// --- Serializzazione --------------------------------------------------------------------------
// Ogni funzione restituisce i byte scritti, oppure 0 se il buffer è troppo piccolo o i dati non
// sono validi.

inline std::size_t writeHello(std::span<std::uint8_t> out, const Hello& m) {
    if (m.name.empty() || m.name.size() > kMaxNameSize || !isValidPin(m.pin) ||
        !isValidPreset(static_cast<std::uint8_t>(m.preset))) {
        return 0;
    }
    const std::size_t size = kHelloMinSize - 1 + m.name.size();
    if (out.size() < size)
        return 0;
    std::uint8_t* p = out.data();
    detail::putHeader(p, MsgType::Hello);
    p += kHeaderSize;
    for (std::size_t i = 0; i < kUuidSize; ++i)
        *p++ = m.uuid[i];
    for (std::size_t i = 0; i < kPinSize; ++i)
        *p++ = static_cast<std::uint8_t>(m.pin[i]);
    *p++ = static_cast<std::uint8_t>(m.preset);
    *p++ = static_cast<std::uint8_t>(m.name.size());
    for (char c : m.name)
        *p++ = static_cast<std::uint8_t>(c);
    return size;
}

inline std::size_t writeWelcome(std::span<std::uint8_t> out, const Welcome& m) {
    if (out.size() < kWelcomeSize)
        return 0;
    detail::putHeader(out.data(), MsgType::Welcome);
    out[4] = m.slot;
    return kWelcomeSize;
}

inline std::size_t writeReject(std::span<std::uint8_t> out, const Reject& m) {
    if (out.size() < kRejectSize)
        return 0;
    detail::putHeader(out.data(), MsgType::Reject);
    out[4] = static_cast<std::uint8_t>(m.reason);
    detail::put16(out.data() + 5, m.retryAfterSeconds);
    return kRejectSize;
}

inline std::size_t writeAudio(std::span<std::uint8_t> out, std::uint32_t sequence,
                              std::span<const std::int16_t, kFrameSamples> samples) {
    if (out.size() < kAudioSize)
        return 0;
    std::uint8_t* p = out.data();
    detail::putHeader(p, MsgType::Audio);
    detail::put32(p + 4, sequence);
    p += 8;
    for (std::size_t i = 0; i < kFrameSamples; ++i) {
        detail::put16(p + 2 * i, static_cast<std::uint16_t>(samples[i]));
    }
    return kAudioSize;
}

inline std::size_t writeKeepalive(std::span<std::uint8_t> out) {
    if (out.size() < kHeaderSize)
        return 0;
    detail::putHeader(out.data(), MsgType::Keepalive);
    return kHeaderSize;
}

inline std::size_t writeBye(std::span<std::uint8_t> out) {
    if (out.size() < kHeaderSize)
        return 0;
    detail::putHeader(out.data(), MsgType::Bye);
    return kHeaderSize;
}

// --- Parsing ----------------------------------------------------------------------------------

// Controlla magic e tipo. Non controlla la versione: il chiamante decide (un HELLO con versione
// diversa riceve REJECT, gli altri messaggi si scartano).
inline std::optional<Header> parseHeader(std::span<const std::uint8_t> in) {
    if (in.size() < kHeaderSize || in[0] != kMagic0 || in[1] != kMagic1)
        return std::nullopt;
    const std::uint8_t type = in[3];
    if (type < static_cast<std::uint8_t>(MsgType::Hello) ||
        type > static_cast<std::uint8_t>(MsgType::Bye)) {
        return std::nullopt;
    }
    return Header{in[2], static_cast<MsgType>(type)};
}

namespace detail {
inline bool hasType(std::span<const std::uint8_t> in, MsgType t) {
    const auto h = parseHeader(in);
    return h && h->version == kVersion && h->type == t;
}
}  // namespace detail

inline std::optional<Hello> parseHello(std::span<const std::uint8_t> in) {
    if (!detail::hasType(in, MsgType::Hello) || in.size() < kHelloMinSize)
        return std::nullopt;
    const std::uint8_t* p = in.data() + kHeaderSize;
    Hello m;
    for (std::size_t i = 0; i < kUuidSize; ++i)
        m.uuid[i] = *p++;
    for (std::size_t i = 0; i < kPinSize; ++i)
        m.pin[i] = static_cast<char>(*p++);
    const std::uint8_t preset = *p++;
    const std::size_t nameLen = *p++;
    if (!isValidPin(m.pin) || !isValidPreset(preset) || nameLen == 0 || nameLen > kMaxNameSize ||
        in.size() != kHelloMinSize - 1 + nameLen) {
        return std::nullopt;
    }
    m.preset = static_cast<MicPreset>(preset);
    m.name = std::string_view(reinterpret_cast<const char*>(p), nameLen);
    return m;
}

inline std::optional<Welcome> parseWelcome(std::span<const std::uint8_t> in) {
    if (!detail::hasType(in, MsgType::Welcome) || in.size() != kWelcomeSize)
        return std::nullopt;
    if (in[4] >= kMaxPhones)
        return std::nullopt;
    return Welcome{in[4]};
}

inline std::optional<Reject> parseReject(std::span<const std::uint8_t> in) {
    if (!detail::hasType(in, MsgType::Reject) || in.size() != kRejectSize)
        return std::nullopt;
    const std::uint8_t r = in[4];
    if (r < static_cast<std::uint8_t>(RejectReason::WrongPin) ||
        r > static_cast<std::uint8_t>(RejectReason::NotConnected)) {
        return std::nullopt;
    }
    return Reject{static_cast<RejectReason>(r), detail::get16(in.data() + 5)};
}

inline std::optional<Audio> parseAudio(std::span<const std::uint8_t> in) {
    if (!detail::hasType(in, MsgType::Audio) || in.size() != kAudioSize)
        return std::nullopt;
    return Audio{detail::get32(in.data() + 4), in.subspan(8, kFrameSamples * 2)};
}

inline bool isKeepalive(std::span<const std::uint8_t> in) {
    return detail::hasType(in, MsgType::Keepalive) && in.size() == kHeaderSize;
}

inline bool isBye(std::span<const std::uint8_t> in) {
    return detail::hasType(in, MsgType::Bye) && in.size() == kHeaderSize;
}

}  // namespace karaoke::protocol
