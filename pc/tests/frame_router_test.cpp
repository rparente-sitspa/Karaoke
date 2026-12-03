#include "audio/frame_router.hpp"

#include <gtest/gtest.h>

#include "net/session_manager.hpp"

using namespace karaoke;
namespace kp = karaoke::protocol;

TEST(FrameRouter, SequenzeFuoriOrdineArrivanoInCodaFiltrate) {
    audio::FrameRouter router;
    net::SessionManager mgr([](const net::Endpoint&, std::span<const std::uint8_t>) {}, &router,
                            {'1', '2', '3', '4'});
    const net::Endpoint phone{0x7F000001, 5000};
    kp::Hello h;
    h.pin = {'1', '2', '3', '4'};
    h.name = "x";
    std::array<std::uint8_t, kp::kHelloMaxSize> hb{};
    mgr.handlePacket(phone, std::span(hb.data(), kp::writeHello(hb, h)), {});
    auto& slot = router.slot(0);
    EXPECT_TRUE(slot.active.load());
    EXPECT_EQ(slot.generation.load(), 1u);

    for (std::uint32_t seq : {0u, 2u, 1u, 2u, 5u, 3u, 6u}) {
        std::array<std::int16_t, kp::kFrameSamples> s{};
        s.fill(static_cast<std::int16_t>(seq));
        std::array<std::uint8_t, kp::kAudioSize> ab{};
        kp::writeAudio(ab, seq, s);
        mgr.handlePacket(phone, ab, {});
    }

    std::vector<std::uint32_t> got;
    net::AudioFrame f;
    while (slot.queue.pop(f)) {
        EXPECT_EQ(f.samples[0], static_cast<std::int16_t>(f.sequence));
        EXPECT_EQ(f.samples[479], static_cast<std::int16_t>(f.sequence));
        got.push_back(f.sequence);
    }
    EXPECT_EQ(got, (std::vector<std::uint32_t>{0, 2, 5, 6}));

    std::array<std::uint8_t, kp::kHeaderSize> bye{};
    kp::writeBye(bye);
    mgr.handlePacket(phone, bye, {});
    EXPECT_FALSE(slot.active.load());
}

TEST(FrameRouter, CodaPienaContaGliStraripamenti) {
    audio::FrameRouter router;
    router.streamStarted(2);
    net::AudioFrame f;
    for (std::size_t i = 0; i < audio::FrameRouter::Queue::capacity() + 3; ++i) {
        f.sequence = static_cast<std::uint32_t>(i);
        router.frameReceived(2, f);
    }
    EXPECT_EQ(router.slot(2).overflows.load(), 3u);
    EXPECT_EQ(router.slot(2).queue.size(), audio::FrameRouter::Queue::capacity());
}
