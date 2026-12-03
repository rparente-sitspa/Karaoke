// Gruppo 7: conversione dal mix al formato del dispositivo, e apertura reale dell'uscita WASAPI.

#include <windows.h>
// clang-format off
#include <objbase.h>
// clang-format on

#include <gtest/gtest.h>

#include <atomic>
#include <cmath>
#include <cstring>
#include <numbers>
#include <thread>
#include <vector>

#include "output/format_converter.hpp"
#include "output/output_manager.hpp"
#include "output/wasapi_output.hpp"

using namespace karaoke;
using namespace std::chrono_literals;
using output::DeviceFormat;
using output::FormatConverter;
using output::SampleType;

namespace {

// Sorgente: tono a 48 kHz, conta i blocchi chiesti.
struct ToneSource {
    double hz;
    double phase = 0.0;
    int blocks = 0;
    void operator()(float* b) {
        ++blocks;
        for (int i = 0; i < 480; ++i) {
            b[i] = 0.5f * static_cast<float>(std::sin(phase));
            phase += 2.0 * std::numbers::pi * hz / 48000.0;
        }
    }
};

// Frequenza stimata dagli attraversamenti dello zero (in salita).
double estimateHz(const std::vector<float>& s, int rate) {
    int crossings = 0;
    std::size_t first = 0, last = 0;
    for (std::size_t i = 1; i < s.size(); ++i) {
        if (s[i - 1] < 0.0f && s[i] >= 0.0f) {
            if (crossings == 0)
                first = i;
            last = i;
            ++crossings;
        }
    }
    return (crossings - 1) * static_cast<double>(rate) / static_cast<double>(last - first);
}

// Converte `seconds` di tono e restituisce il canale `ch` come float.
std::vector<float> convertTone(const DeviceFormat& f, double hz, double seconds, int ch,
                               std::uint32_t chunk, int* blocks = nullptr) {
    FormatConverter conv(f, chunk);
    ToneSource tone{hz};
    FormatConverter::Source src = [&](float* b) { tone(b); };
    const auto total = static_cast<std::uint32_t>(seconds * f.sampleRate);
    std::vector<std::uint8_t> buf(static_cast<std::size_t>(chunk) * f.bytesPerFrame());
    std::vector<float> out;
    for (std::uint32_t done = 0; done < total; done += chunk) {
        conv.render(buf.data(), chunk, src);
        for (std::uint32_t i = 0; i < chunk; ++i) {
            const std::uint8_t* p = buf.data() + (i * f.channels + ch) * f.bytesPerSample();
            float v = 0.0f;
            switch (f.type) {
                case SampleType::Float32:
                    std::memcpy(&v, p, 4);
                    break;
                case SampleType::Int16: {
                    std::int16_t x;
                    std::memcpy(&x, p, 2);
                    v = x / 32767.0f;
                    break;
                }
                case SampleType::Int24: {
                    std::int32_t x = p[0] | p[1] << 8 | p[2] << 16;
                    if (x & 0x800000)
                        x |= ~0xFFFFFF;
                    v = x / 8388607.0f;
                    break;
                }
                case SampleType::Int32: {
                    std::int32_t x;
                    std::memcpy(&x, p, 4);
                    v = static_cast<float>(x / 2147483647.0);
                    break;
                }
            }
            out.push_back(v);
        }
    }
    if (blocks)
        *blocks = tone.blocks;
    return out;
}

}  // namespace

TEST(FormatoUscita, RiconosceIFormatiDelMixerDiWindows) {
    const auto f = output::deviceFormatFrom(0xFFFE, 3, 2, 48000, 32, 8);
    ASSERT_TRUE(f);
    EXPECT_EQ(f->type, SampleType::Float32);
    EXPECT_EQ(f->channels, 2);
    EXPECT_EQ(output::deviceFormatFrom(1, 1, 2, 44100, 16, 4)->type, SampleType::Int16);
    EXPECT_EQ(output::deviceFormatFrom(0xFFFE, 1, 2, 48000, 24, 6)->type, SampleType::Int24);
    EXPECT_EQ(output::deviceFormatFrom(0xFFFE, 1, 6, 48000, 32, 24)->type, SampleType::Int32);
    EXPECT_FALSE(output::deviceFormatFrom(0xFFFE, 7, 2, 48000, 8, 2));  // mu-law: no
}

TEST(FormatoUscita, StessaFrequenzaStereoCopiaIlMonoSuEntrambiICanali) {
    DeviceFormat f{48000, 2, SampleType::Float32};
    FormatConverter conv(f, 480);
    int n = 0;
    FormatConverter::Source src = [&](float* b) {
        for (int i = 0; i < 480; ++i)
            b[i] = static_cast<float>(n++) / 1000.0f;
    };
    std::vector<float> out(480 * 2);
    // Periodo diverso dal blocco: 3 ms alla volta.
    std::vector<float> all;
    for (int k = 0; k < 10; ++k) {
        conv.render(reinterpret_cast<std::uint8_t*>(out.data()), 144, src);
        all.insert(all.end(), out.begin(), out.begin() + 288);
    }
    for (int i = 0; i < 1440; ++i) {
        ASSERT_FLOAT_EQ(all[2 * i], static_cast<float>(i) / 1000.0f);
        ASSERT_FLOAT_EQ(all[2 * i + 1], all[2 * i]);
    }
    EXPECT_LT(conv.buffered(), 480u);  // al massimo un blocco di ritardo
}

TEST(FormatoUscita, Tono1kHzA441kHzHaLAltezzaGiusta) {
    DeviceFormat f{44100, 2, SampleType::Int16};
    int blocks = 0;
    const auto right = convertTone(f, 1000.0, 2.0, 1, 441, &blocks);
    EXPECT_NEAR(estimateHz(right, 44100), 1000.0, 2.0);
    // 2 s a 44,1 kHz consumano 2 s di mix: 200 blocchi da 10 ms (± quelli in coda).
    EXPECT_NEAR(blocks, 200, 2);
}

TEST(FormatoUscita, Tono440HzA96kHzE24Bit) {
    DeviceFormat f{96000, 2, SampleType::Int24};
    const auto left = convertTone(f, 440.0, 2.0, 0, 960);
    EXPECT_NEAR(estimateHz(left, 96000), 440.0, 1.0);
    float peak = 0;
    for (float v : left)
        peak = std::max(peak, std::abs(v));
    EXPECT_NEAR(peak, 0.5f, 0.02f);
}

TEST(FormatoUscita, Multicanale32BitInteri) {
    DeviceFormat f{48000, 6, SampleType::Int32};
    const auto c5 = convertTone(f, 1000.0, 1.0, 5, 480);
    EXPECT_NEAR(estimateHz(c5, 48000), 1000.0, 1.0);
}

TEST(FormatoUscita, Int16SaturaInvecediRibaltarsi) {
    DeviceFormat f{48000, 1, SampleType::Int16};
    FormatConverter conv(f, 480);
    FormatConverter::Source src = [](float* b) {
        for (int i = 0; i < 480; ++i)
            b[i] = (i % 2) ? 1.7f : -1.7f;
    };
    std::vector<std::int16_t> out(480);
    conv.render(reinterpret_cast<std::uint8_t*>(out.data()), 480, src);
    EXPECT_EQ(out[0], -32767);
    EXPECT_EQ(out[1], 32767);
}

// Apre davvero l'uscita predefinita e la fa girare in silenzio: verifica l'avvio di WASAPI, il
// thread e il ritmo con cui viene chiesto il mix. Saltato se il PC non ha uscite audio.
TEST(UscitaWasapi, PredefinitaChiedeIlMixAlRitmoGiusto) {
    std::atomic<int> blocks{0};
    output::WasapiOutput out([&](float* b, std::int64_t) {
        std::fill(b, b + 480, 0.0f);
        ++blocks;
    });
    if (!out.start(L""))
        GTEST_SKIP() << "nessuna uscita audio: " << out.lastError();
    const auto info = out.info();
    EXPECT_FALSE(info.deviceId.empty());
    EXPECT_GT(info.periodFrames, 0u);
    EXPECT_LE(info.periodMs(), 25.0);
    std::this_thread::sleep_for(100ms);  // avvio
    const int before = blocks.load();
    std::this_thread::sleep_for(1000ms);
    const int perSecond = blocks.load() - before;
    EXPECT_TRUE(out.isRunning());
    out.stop();
    EXPECT_NEAR(perSecond, 100, 5) << "il mix va chiesto ogni 10 ms";
}

TEST(UscitaWasapi, ElencoECambioUscitaSenzaFermarsi) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    {
        std::atomic<int> blocks{0};
        output::OutputManager mgr([&](float* b, std::int64_t) {
            std::fill(b, b + 480, 0.0f);
            ++blocks;
        });
        if (!mgr.start(L"id-che-non-esiste"))
            GTEST_SKIP() << "nessuna uscita audio";
        // Uscita salvata assente: si usa la predefinita.
        EXPECT_TRUE(mgr.selectedId().empty());
        EXPECT_FALSE(mgr.devices().empty());
        EXPECT_FALSE(mgr.activeName().empty());

        // Scelta esplicita di un dispositivo dell'elenco, poi ritorno alla predefinita.
        const auto start = std::chrono::steady_clock::now();
        ASSERT_TRUE(mgr.select(mgr.devices().back().id));
        EXPECT_LT(std::chrono::steady_clock::now() - start, 1s);
        EXPECT_EQ(mgr.activeInfo().deviceId, mgr.devices().back().id);
        std::this_thread::sleep_for(200ms);
        EXPECT_TRUE(mgr.isPlaying());
        mgr.poll();
        ASSERT_TRUE(mgr.select(L""));
        EXPECT_TRUE(mgr.selectedId().empty());
        const int before = blocks.load();
        std::this_thread::sleep_for(200ms);
        EXPECT_GT(blocks.load(), before);
        mgr.stop();
    }
    CoUninitialize();
}
