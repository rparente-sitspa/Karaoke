#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <karaoke/protocol.hpp>
#include <vector>

namespace kp = karaoke::protocol;

namespace {

kp::Hello sampleHello() {
    kp::Hello h;
    for (std::size_t i = 0; i < kp::kUuidSize; ++i)
        h.uuid[i] = static_cast<std::uint8_t>(i * 7);
    h.pin = {'0', '4', '2', '9'};
    h.preset = kp::MicPreset::VoicePerformance;
    h.name = "Pixel 7a";
    return h;
}

std::vector<std::uint8_t> encodeHello(const kp::Hello& h) {
    std::vector<std::uint8_t> buf(kp::kHelloMaxSize);
    buf.resize(kp::writeHello(buf, h));
    return buf;
}

}  // namespace

TEST(Protocol, HelloAndataERitorno) {
    const auto h = sampleHello();
    const auto buf = encodeHello(h);
    ASSERT_EQ(buf.size(), kp::kHelloMinSize - 1 + h.name.size());
    EXPECT_EQ(buf[0], 'K');
    EXPECT_EQ(buf[1], 'M');
    EXPECT_EQ(buf[2], kp::kVersion);
    EXPECT_EQ(buf[3], static_cast<std::uint8_t>(kp::MsgType::Hello));

    const auto parsed = kp::parseHello(buf);
    ASSERT_TRUE(parsed);
    EXPECT_EQ(parsed->uuid, h.uuid);
    EXPECT_EQ(parsed->pin, h.pin);
    EXPECT_EQ(parsed->preset, h.preset);
    EXPECT_EQ(parsed->name, h.name);
}

TEST(Protocol, HelloNomeLungoMassimo) {
    auto h = sampleHello();
    const std::string name(kp::kMaxNameSize, 'x');
    h.name = name;
    const auto buf = encodeHello(h);
    ASSERT_EQ(buf.size(), kp::kHelloMaxSize);
    ASSERT_TRUE(kp::parseHello(buf));

    const std::string tooLong(kp::kMaxNameSize + 1, 'x');
    h.name = tooLong;
    std::array<std::uint8_t, 200> big{};
    EXPECT_EQ(kp::writeHello(big, h), 0u);
}

TEST(Protocol, HelloConDatiNonValidiNonVieneScritto) {
    std::array<std::uint8_t, kp::kHelloMaxSize> buf{};
    auto h = sampleHello();
    h.pin = {'1', '2', 'a', '4'};
    EXPECT_EQ(kp::writeHello(buf, h), 0u);
    h = sampleHello();
    h.name = "";
    EXPECT_EQ(kp::writeHello(buf, h), 0u);
    h = sampleHello();
    std::array<std::uint8_t, 10> small{};
    EXPECT_EQ(kp::writeHello(small, h), 0u);
}

TEST(Protocol, HelloMalformatoVieneRifiutato) {
    const auto good = encodeHello(sampleHello());

    auto truncated = good;
    truncated.pop_back();
    EXPECT_FALSE(kp::parseHello(truncated));

    auto extra = good;
    extra.push_back(0);
    EXPECT_FALSE(kp::parseHello(extra));

    auto badPin = good;
    badPin[4 + kp::kUuidSize] = 'x';
    EXPECT_FALSE(kp::parseHello(badPin));

    auto badPreset = good;
    badPreset[4 + kp::kUuidSize + kp::kPinSize] = 9;
    EXPECT_FALSE(kp::parseHello(badPreset));

    auto zeroName = good;
    zeroName[4 + kp::kUuidSize + kp::kPinSize + 1] = 0;
    EXPECT_FALSE(kp::parseHello(zeroName));

    auto badMagic = good;
    badMagic[0] = 'X';
    EXPECT_FALSE(kp::parseHello(badMagic));

    auto otherVersion = good;
    otherVersion[2] = kp::kVersion + 1;
    EXPECT_FALSE(kp::parseHello(otherVersion));
    // L'intestazione resta leggibile, così il PC può rispondere "versione non compatibile".
    const auto h = kp::parseHeader(otherVersion);
    ASSERT_TRUE(h);
    EXPECT_EQ(h->version, kp::kVersion + 1);
    EXPECT_EQ(h->type, kp::MsgType::Hello);
}

TEST(Protocol, WelcomeAndataERitorno) {
    std::array<std::uint8_t, kp::kWelcomeSize> buf{};
    ASSERT_EQ(kp::writeWelcome(buf, {3}), kp::kWelcomeSize);
    const auto m = kp::parseWelcome(buf);
    ASSERT_TRUE(m);
    EXPECT_EQ(m->slot, 3);

    buf[4] = kp::kMaxPhones;  // slot fuori intervallo
    EXPECT_FALSE(kp::parseWelcome(buf));
}

TEST(Protocol, RejectAndataERitorno) {
    for (auto reason :
         {kp::RejectReason::WrongPin, kp::RejectReason::ServerFull, kp::RejectReason::Blocked,
          kp::RejectReason::VersionMismatch, kp::RejectReason::NotConnected}) {
        std::array<std::uint8_t, kp::kRejectSize> buf{};
        ASSERT_EQ(kp::writeReject(buf, {reason, 287}), kp::kRejectSize);
        const auto m = kp::parseReject(buf);
        ASSERT_TRUE(m);
        EXPECT_EQ(m->reason, reason);
        EXPECT_EQ(m->retryAfterSeconds, 287);
    }
    std::array<std::uint8_t, kp::kRejectSize> buf{};
    kp::writeReject(buf, {kp::RejectReason::WrongPin, 0});
    buf[4] = 0;
    EXPECT_FALSE(kp::parseReject(buf));
    buf[4] = 6;
    EXPECT_FALSE(kp::parseReject(buf));
}

TEST(Protocol, AudioAndataERitorno) {
    std::array<std::int16_t, kp::kFrameSamples> samples{};
    for (std::size_t i = 0; i < samples.size(); ++i) {
        samples[i] = static_cast<std::int16_t>((static_cast<int>(i) * 137) % 65536 - 32768);
    }
    samples[0] = -32768;
    samples[1] = 32767;
    samples[2] = -1;

    std::array<std::uint8_t, kp::kAudioSize> buf{};
    ASSERT_EQ(kp::writeAudio(buf, 0xDEADBEEF, samples), kp::kAudioSize);
    EXPECT_EQ(kp::kAudioSize, 968u);

    const auto m = kp::parseAudio(buf);
    ASSERT_TRUE(m);
    EXPECT_EQ(m->sequence, 0xDEADBEEFu);
    std::array<std::int16_t, kp::kFrameSamples> out{};
    m->copySamples(out);
    EXPECT_EQ(out, samples);
}

TEST(Protocol, AudioLittleEndian) {
    std::array<std::int16_t, kp::kFrameSamples> samples{};
    samples[0] = 0x1234;
    std::array<std::uint8_t, kp::kAudioSize> buf{};
    kp::writeAudio(buf, 0x01020304, samples);
    EXPECT_EQ(buf[4], 0x04);
    EXPECT_EQ(buf[7], 0x01);
    EXPECT_EQ(buf[8], 0x34);
    EXPECT_EQ(buf[9], 0x12);
}

TEST(Protocol, AudioDiLunghezzaErrataVieneRifiutato) {
    std::array<std::int16_t, kp::kFrameSamples> samples{};
    std::vector<std::uint8_t> buf(kp::kAudioSize);
    kp::writeAudio(buf, 1, samples);
    buf.pop_back();
    EXPECT_FALSE(kp::parseAudio(buf));
    buf.resize(kp::kAudioSize + 1);
    EXPECT_FALSE(kp::parseAudio(buf));
}

TEST(Protocol, KeepaliveEBye) {
    std::array<std::uint8_t, kp::kHeaderSize> buf{};
    ASSERT_EQ(kp::writeKeepalive(buf), kp::kHeaderSize);
    EXPECT_TRUE(kp::isKeepalive(buf));
    EXPECT_FALSE(kp::isBye(buf));
    ASSERT_EQ(kp::writeBye(buf), kp::kHeaderSize);
    EXPECT_TRUE(kp::isBye(buf));
    EXPECT_FALSE(kp::isKeepalive(buf));

    const std::array<std::uint8_t, 5> longer{'K', 'M', kp::kVersion, 6, 0};
    EXPECT_FALSE(kp::isBye(longer));
}

TEST(Protocol, IntestazioneNonValida) {
    EXPECT_FALSE(kp::parseHeader(std::array<std::uint8_t, 3>{'K', 'M', 1}));
    EXPECT_FALSE(kp::parseHeader(std::array<std::uint8_t, 4>{'K', 'M', 1, 0}));
    EXPECT_FALSE(kp::parseHeader(std::array<std::uint8_t, 4>{'K', 'M', 1, 7}));
    EXPECT_FALSE(kp::parseHeader(std::array<std::uint8_t, 4>{'K', 'X', 1, 5}));
    EXPECT_FALSE(kp::parseHeader(std::span<const std::uint8_t>{}));
}

TEST(Protocol, ConfrontoSequenzeConGiroDelContatore) {
    EXPECT_TRUE(kp::sequenceAfter(2, 1));
    EXPECT_FALSE(kp::sequenceAfter(1, 1));
    EXPECT_FALSE(kp::sequenceAfter(1, 2));
    EXPECT_TRUE(kp::sequenceAfter(0, 0xFFFFFFFF));
    EXPECT_TRUE(kp::sequenceAfter(5, 0xFFFFFFF0));
    EXPECT_FALSE(kp::sequenceAfter(0xFFFFFFF0, 5));
}

TEST(Protocol, ValidazionePin) {
    EXPECT_TRUE(kp::isValidPin("0000"));
    EXPECT_TRUE(kp::isValidPin("9876"));
    EXPECT_FALSE(kp::isValidPin("123"));
    EXPECT_FALSE(kp::isValidPin("12345"));
    EXPECT_FALSE(kp::isValidPin("12a4"));
    EXPECT_FALSE(kp::isValidPin(""));
}
