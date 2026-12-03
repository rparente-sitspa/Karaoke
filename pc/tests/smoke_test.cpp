#include <gtest/gtest.h>
#include <rnnoise.h>
#include <speex/speex_resampler.h>

TEST(Smoke, DipendenzeAudioSiCollegano) {
    DenoiseState* st = rnnoise_create(nullptr);
    ASSERT_NE(st, nullptr);
    EXPECT_EQ(rnnoise_get_frame_size(), 480);
    float frame[480];
    for (int i = 0; i < 480; ++i)
        frame[i] = (i % 48 < 24) ? 1000.0f : -1000.0f;
    const float vad = rnnoise_process_frame(st, frame, frame);
    EXPECT_GE(vad, 0.0f);
    EXPECT_LE(vad, 1.0f);
    rnnoise_destroy(st);

    int err = 0;
    SpeexResamplerState* rs = speex_resampler_init(1, 48000, 48000, 3, &err);
    ASSERT_NE(rs, nullptr);
    speex_resampler_destroy(rs);
}
