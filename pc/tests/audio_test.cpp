#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <thread>
#include <vector>

#include "audio/concealer.hpp"
#include "audio/frame_router.hpp"
#include "audio/mixer.hpp"
#include "audio/phone_channel.hpp"
#include "audio/spsc_queue.hpp"

using namespace karaoke::audio;
using karaoke::net::AudioFrame;

namespace {

constexpr double kPi = std::numbers::pi;

// Massimo salto tra campioni consecutivi. Una sinusoide a 440 Hz di ampiezza 0,5 ha salti naturali
// fino a 0,5 · 2π · 440 / 48000 ≈ 0,029: un click si vede come un salto molto più grande.
float maxStep(const std::vector<float>& s) {
    float m = 0.0f;
    for (std::size_t i = 1; i < s.size(); ++i)
        m = std::max(m, std::abs(s[i] - s[i - 1]));
    return m;
}

// Telefono simulato: sinusoide continua, un pacchetto alla volta.
struct FakePhone {
    double freq = 440.0;
    double amplitude = 0.5;
    std::uint64_t sample = 0;
    std::uint32_t seq = 0;

    AudioFrame next() {
        AudioFrame f;
        f.sequence = seq++;
        for (auto& s : f.samples) {
            s = static_cast<std::int16_t>(amplitude * 32767.0 *
                                          std::sin(2.0 * kPi * freq * sample++ / 48000.0));
        }
        return f;
    }
    std::array<float, kBlock> nextFloat() {
        const auto f = next();
        std::array<float, kBlock> out;
        for (std::size_t i = 0; i < kBlock; ++i)
            out[i] = f.samples[i] / 32768.0f;
        return out;
    }
};

}  // namespace

// --- 5.1 Coda SPSC e pre-roll ---------------------------------------------------------------

TEST(SpscQueue, ProduttoreEConsumatoreConcorrentiSenzaPerditeNeCorruzioni) {
    SpscQueue<AudioFrame, 64> q;
    constexpr std::uint32_t kCount = 200'000;
    std::thread producer([&] {
        for (std::uint32_t i = 0; i < kCount; ++i) {
            AudioFrame f;
            f.sequence = i;
            f.samples.fill(static_cast<std::int16_t>(i & 0x7FFF));
            while (!q.push(f))
                std::this_thread::yield();
        }
    });
    std::uint32_t expected = 0;
    bool corrupted = false;
    while (expected < kCount) {
        AudioFrame f;
        if (!q.pop(f)) {
            std::this_thread::yield();
            continue;
        }
        const auto want = static_cast<std::int16_t>(expected & 0x7FFF);
        if (f.sequence != expected || f.samples[0] != want || f.samples[479] != want) {
            corrupted = true;
        }
        ++expected;
    }
    producer.join();
    EXPECT_FALSE(corrupted);
    EXPECT_EQ(q.size(), 0u);
}

TEST(PhoneChannel, PreRollFinoAlRiempimentoObiettivo) {
    FrameRouter router;
    ChannelControls controls;
    PhoneChannel ch;
    FakePhone phone;
    std::array<float, kBlock> out;

    router.streamStarted(0);
    EXPECT_FALSE(ch.render(router.slot(0), controls, out.data()));  // niente audio

    router.frameReceived(0, phone.next());  // 10 ms: non basta
    EXPECT_FALSE(ch.render(router.slot(0), controls, out.data()));
    EXPECT_TRUE(std::all_of(out.begin(), out.end(), [](float s) { return s == 0.0f; }));

    router.frameReceived(0, phone.next());  // 20 ms: non basta ancora
    EXPECT_FALSE(ch.render(router.slot(0), controls, out.data()));

    router.frameReceived(0, phone.next());  // 30 ms ≥ 25 ms: parte
    EXPECT_TRUE(ch.render(router.slot(0), controls, out.data()));
    EXPECT_FALSE(ch.prebuffering());
}

TEST(PhoneChannel, TelefonoScollegatoTornaInPreRoll) {
    FrameRouter router;
    ChannelControls controls;
    PhoneChannel ch;
    FakePhone phone;
    std::array<float, kBlock> out;
    router.streamStarted(1);
    for (int i = 0; i < 3; ++i)
        router.frameReceived(1, phone.next());
    EXPECT_TRUE(ch.render(router.slot(1), controls, out.data()));

    router.streamEnded(1);
    router.frameReceived(1, phone.next());  // pacchetto ritardatario del vecchio flusso
    EXPECT_FALSE(ch.render(router.slot(1), controls, out.data()));
    EXPECT_EQ(router.slot(1).queue.size(), 0u);  // svuotata

    router.streamStarted(1);
    EXPECT_FALSE(ch.render(router.slot(1), controls, out.data()));
    EXPECT_TRUE(ch.prebuffering());
}

// --- 5.2 Mascheramento delle perdite ---------------------------------------------------------

TEST(Concealer, PerditaSingola) {
    Concealer c;
    FakePhone phone;
    std::vector<float> stream;
    std::array<float, kBlock> out;
    std::array<float, kBlock> last{};
    for (int i = 0; i < 5; ++i) {
        last = phone.nextFloat();
        c.process(last.data(), out.data());
        stream.insert(stream.end(), out.begin(), out.end());
    }
    phone.nextFloat();  // il pacchetto perso
    c.process(nullptr, out.data());
    // Dopo la fusione iniziale di 2 ms, è l'ultimo blocco attenuato a 0,5.
    for (std::size_t n = Concealer::kBlendSamples; n < kBlock; ++n) {
        EXPECT_NEAR(out[n], last[n] * 0.5f, 1e-6f);
    }
    stream.insert(stream.end(), out.begin(), out.end());
    for (int i = 0; i < 3; ++i) {
        const auto in = phone.nextFloat();
        c.process(in.data(), out.data());
        stream.insert(stream.end(), out.begin(), out.end());
    }
    EXPECT_LT(maxStep(stream), 0.04f) << "click ai bordi del blocco mascherato";
}

TEST(Concealer, PerditeProlungate) {
    Concealer c;
    FakePhone phone;
    std::vector<float> stream;
    std::array<float, kBlock> out;
    for (int i = 0; i < 3; ++i) {
        const auto in = phone.nextFloat();
        c.process(in.data(), out.data());
        stream.insert(stream.end(), out.begin(), out.end());
    }
    c.process(nullptr, out.data());  // 1°: ripetizione a 0,5
    stream.insert(stream.end(), out.begin(), out.end());
    c.process(nullptr, out.data());  // 2°: sfuma a 0 entro 10 ms
    EXPECT_NEAR(out[kBlock - 1], 0.0f, 1e-6f);
    stream.insert(stream.end(), out.begin(), out.end());
    for (int i = 0; i < 3; ++i) {
        c.process(nullptr, out.data());  // poi silenzio
        EXPECT_TRUE(std::all_of(out.begin(), out.end(), [](float s) { return s == 0.0f; }));
        stream.insert(stream.end(), out.begin(), out.end());
    }
    // Ripresa: dissolvenza in entrata di 5 ms.
    const auto in = phone.nextFloat();
    c.process(in.data(), out.data());
    EXPECT_EQ(out[0], 0.0f);
    EXPECT_NEAR(out[Concealer::kFadeInSamples], in[Concealer::kFadeInSamples], 1e-6f);
    stream.insert(stream.end(), out.begin(), out.end());
    EXPECT_LT(maxStep(stream), 0.04f);
}

TEST(Concealer, SaltoNelFlussoSenzaClick) {
    Concealer c;
    FakePhone a, b;
    b.freq = 1000.0;
    std::vector<float> stream;
    std::array<float, kBlock> out;
    auto in = a.nextFloat();
    c.process(in.data(), out.data());
    stream.insert(stream.end(), out.begin(), out.end());
    b.sample = 37;  // fase diversa: senza fusione ci sarebbe un gradino
    c.markDiscontinuity();
    in = b.nextFloat();
    c.process(in.data(), out.data());
    stream.insert(stream.end(), out.begin(), out.end());
    EXPECT_LT(maxStep(stream), 0.08f);  // la sinusoide a 1 kHz da sola arriva a ~0,065
}

TEST(PhoneChannel, BuchiBreviMascheratiBuchiLunghiSaltati) {
    FrameRouter router;
    ChannelControls controls;
    PhoneChannel ch;
    FakePhone phone;
    std::array<float, kBlock> out;
    router.streamStarted(0);
    for (int i = 0; i < 3; ++i)
        router.frameReceived(0, phone.next());
    ch.render(router.slot(0), controls, out.data());

    phone.next();  // perso
    for (int i = 0; i < 4; ++i) {
        router.frameReceived(0, phone.next());
        ch.render(router.slot(0), controls, out.data());
    }
    EXPECT_EQ(controls.concealedBlocks.load(), 1u);

    phone.seq += 100;  // buco di un secondo: si salta avanti, senza 100 blocchi di silenzio
    for (int i = 0; i < 3; ++i) {
        router.frameReceived(0, phone.next());
        ch.render(router.slot(0), controls, out.data());
    }
    EXPECT_LE(controls.concealedBlocks.load(), 2u);
}

// --- 5.3 Deriva del clock -------------------------------------------------------------------

namespace {

struct DriftResult {
    double minFillMsLast10s = 1e9, maxFillMsLast10s = 0;
    std::uint32_t concealedAfterStart = 0;
    std::uint32_t dropped = 0;
    double finalPpm = 0;
};

// Simula `seconds` secondi in tempo virtuale: il telefono produce a 48 kHz · (1 + ppm), quindi
// manda un pacchetto ogni 10 ms / (1 + ppm); l'uscita consuma un blocco ogni 10 ms esatti.
DriftResult simulateDrift(double ppm, int seconds) {
    FrameRouter router;
    ChannelControls controls;
    PhoneChannel ch;
    FakePhone phone;
    std::array<float, kBlock> out;
    router.streamStarted(0);

    const double periodNs = 10e6 / (1.0 + ppm / 1e6);
    auto arrival = [&](std::uint32_t seq) { return static_cast<std::int64_t>(seq * periodNs) + 1; };

    DriftResult r;
    const int blocks = seconds * 100;
    std::uint32_t concealedAtStart = 0;
    for (int b = 0; b < blocks; ++b) {
        const std::int64_t now = static_cast<std::int64_t>(b + 1) * 10'000'000;
        while (arrival(phone.seq) <= now) {
            auto f = phone.next();
            f.arrivalNs = arrival(f.sequence);
            router.frameReceived(0, f);
        }
        ch.render(router.slot(0), controls, out.data(), now);
        if (b == 100)
            concealedAtStart = controls.concealedBlocks.load();
        if (b >= blocks - 1000) {
            const double fillMs = controls.fillMs.load();
            r.minFillMsLast10s = std::min(r.minFillMsLast10s, fillMs);
            r.maxFillMsLast10s = std::max(r.maxFillMsLast10s, fillMs);
        }
    }
    r.concealedAfterStart = controls.concealedBlocks.load() - concealedAtStart;
    r.dropped = controls.droppedBlocks.load();
    r.finalPpm = controls.driftPpm.load();
    return r;
}

constexpr double kTargetMs = PhoneChannel::kTargetFill * 1000.0 / 48000.0;

}  // namespace

TEST(PhoneChannel, DerivaPositivaCompensata) {
    const auto r = simulateDrift(+200.0, 60);
    // Riempimento entro ±2 ms dall'obiettivo negli ultimi 10 s dei 60 simulati.
    EXPECT_GE(r.minFillMsLast10s, kTargetMs - 2.0);
    EXPECT_LE(r.maxFillMsLast10s, kTargetMs + 2.0);
    EXPECT_EQ(r.dropped, 0u) << "nessun reset del buffer";
    EXPECT_EQ(r.concealedAfterStart, 0u) << "nessun buco udibile";
    EXPECT_NEAR(r.finalPpm, 200.0, 30.0);
}

TEST(PhoneChannel, DerivaNegativaCompensata) {
    const auto r = simulateDrift(-200.0, 60);
    EXPECT_GE(r.minFillMsLast10s, kTargetMs - 2.0);
    EXPECT_LE(r.maxFillMsLast10s, kTargetMs + 2.0);
    EXPECT_EQ(r.dropped, 0u);
    EXPECT_EQ(r.concealedAfterStart, 0u);
    EXPECT_NEAR(r.finalPpm, -200.0, 30.0);
}

TEST(PhoneChannel, TelefonoInRitardoNonPerdePacchetti) {
    // Il pacchetto atteso arriva un blocco dopo: si maschera un blocco, poi il pacchetto viene
    // suonato e il flusso prosegue senza altri buchi (non va scartato come "tardivo").
    FrameRouter router;
    ChannelControls controls;
    PhoneChannel ch;
    FakePhone phone;
    std::array<float, kBlock> out;
    router.streamStarted(0);
    for (int i = 0; i < 3; ++i)
        router.frameReceived(0, phone.next());
    for (int b = 0; b < 3; ++b)
        ch.render(router.slot(0), controls, out.data());  // svuota la coda
    ch.render(router.slot(0), controls, out.data());      // coda vuota: un blocco mascherato
    const auto concealed = controls.concealedBlocks.load();
    EXPECT_GE(concealed, 1u);
    for (int b = 0; b < 50; ++b) {
        router.frameReceived(0, phone.next());
        ch.render(router.slot(0), controls, out.data());
    }
    EXPECT_LE(controls.concealedBlocks.load(), concealed + 1);
}

TEST(PhoneChannel, SalvaguardiaControLEccesso) {
    FrameRouter router;
    ChannelControls controls;
    PhoneChannel ch;
    FakePhone phone;
    std::array<float, kBlock> out;
    router.streamStarted(0);
    for (int i = 0; i < 2; ++i)
        router.frameReceived(0, phone.next());
    ch.render(router.slot(0), controls, out.data());
    for (int i = 0; i < 20; ++i)
        router.frameReceived(0, phone.next());  // raffica dopo un blocco
    ch.render(router.slot(0), controls, out.data());
    EXPECT_EQ(controls.droppedBlocks.load(), 1u);
    EXPECT_LE(ch.fillSamples(), PhoneChannel::kTargetFill + kBlock);
}

// --- 5.4 Riduzione rumore -------------------------------------------------------------------

TEST(PhoneChannel, RiduzioneRumoreSpentaPerUnTelefonoNuovo) {
    ChannelControls controls;
    EXPECT_FALSE(controls.noiseReduction.load());
}

TEST(PhoneChannel, AttivazioneEDisattivazioneSenzaDiscontinuita) {
    FrameRouter router;
    ChannelControls controls;
    PhoneChannel ch;
    FakePhone phone;
    phone.amplitude = 0.3;
    std::array<float, kBlock> out;
    std::vector<float> stream;
    router.streamStarted(0);
    for (int i = 0; i < 2; ++i)
        router.frameReceived(0, phone.next());
    for (int b = 0; b < 300; ++b) {
        if (b == 100)
            controls.noiseReduction = true;
        if (b == 200)
            controls.noiseReduction = false;
        router.frameReceived(0, phone.next());
        ch.render(router.slot(0), controls, out.data());
        stream.insert(stream.end(), out.begin(), out.end());
    }
    EXPECT_EQ(controls.concealedBlocks.load(), 0u);
    // Salto massimo ai passaggi non molto più grande di quello naturale della sinusoide (≈0,017).
    std::vector<float> around;
    for (int b : {100, 200}) {
        around.assign(stream.begin() + (b - 1) * kBlock, stream.begin() + (b + 2) * kBlock);
        EXPECT_LT(maxStep(around), 0.06f) << "discontinuità al blocco " << b;
    }
}

// --- 5.5 Volume, muto, livelli, mix --------------------------------------------------------

TEST(Levels, SoglieDelVuMeter) {
    EXPECT_EQ(levelColor(-40.0f), LevelColor::Green);
    EXPECT_EQ(levelColor(-12.01f), LevelColor::Green);
    EXPECT_EQ(levelColor(-12.0f), LevelColor::Yellow);
    EXPECT_EQ(levelColor(-3.01f), LevelColor::Yellow);
    EXPECT_EQ(levelColor(-3.0f), LevelColor::Red);
    EXPECT_EQ(levelColor(2.0f), LevelColor::Red);
    EXPECT_NEAR(toDb(1.0f), 0.0f, 1e-5f);
    EXPECT_NEAR(toDb(0.5f), -6.0206f, 1e-3f);
    EXPECT_EQ(toDb(0.0f), -120.0f);
}

namespace {

// Fa girare il mixer finché i flussi sono a regime, poi restituisce un blocco e i picchi.
struct MixRun {
    std::array<float, kBlock> out{};
};

void feedAndRender(FrameRouter& router, Mixer& mixer, std::array<FakePhone, 4>& phones,
                   int activeCount, int blocks, std::array<float, kBlock>& out) {
    for (int b = 0; b < blocks; ++b) {
        for (int p = 0; p < activeCount; ++p)
            router.frameReceived(p, phones[p].next());
        mixer.render(out.data());
    }
}

}  // namespace

TEST(Mixer, SommaCorrettaDiPiuTelefoni) {
    FrameRouter router;
    Mixer mixer(router);
    std::array<FakePhone, 4> phones;
    phones[0].freq = 300;
    phones[1].freq = 300;  // stessa fase: la somma raddoppia
    std::array<float, kBlock> out;
    for (int p = 0; p < 2; ++p) {
        router.streamStarted(p);
        router.frameReceived(p, phones[p].next());
    }
    feedAndRender(router, mixer, phones, 2, 50, out);
    const float p0 = std::pow(10.0f, mixer.controls(0).peakDb.load() / 20.0f);
    const float mixPeak = *std::max_element(
        out.begin(), out.end(), [](float a, float b) { return std::abs(a) < std::abs(b); });
    EXPECT_NEAR(std::abs(mixPeak), 2.0f * p0, 0.02f);
    EXPECT_GT(std::abs(mixPeak), 0.9f);  // nessun limitatore: due voci a 0,5 arrivano a ~1
}

TEST(Mixer, MutoEsclusoDalMix) {
    FrameRouter router;
    Mixer mixer(router);
    std::array<FakePhone, 4> phones;
    std::array<float, kBlock> out;
    router.streamStarted(0);
    router.frameReceived(0, phones[0].next());
    mixer.controls(0).muted = true;
    feedAndRender(router, mixer, phones, 1, 10, out);
    EXPECT_TRUE(std::all_of(out.begin(), out.end(), [](float s) { return s == 0.0f; }));
    EXPECT_EQ(mixer.controls(0).peakDb.load(), -120.0f);
}

TEST(Mixer, VolumeAgisceSoloSulSuoTelefono) {
    FrameRouter router;
    Mixer mixer(router);
    std::array<FakePhone, 4> phones;
    std::array<float, kBlock> out;
    for (int p = 0; p < 2; ++p) {
        router.streamStarted(p);
        router.frameReceived(p, phones[p].next());
    }
    feedAndRender(router, mixer, phones, 2, 20, out);
    const float before0 = mixer.controls(0).peakDb.load();
    const float before1 = mixer.controls(1).peakDb.load();
    mixer.controls(0).volume = 0.5f;
    feedAndRender(router, mixer, phones, 2, 5, out);
    EXPECT_NEAR(mixer.controls(0).peakDb.load(), before0 - 6.02f, 0.1f);
    EXPECT_NEAR(mixer.controls(1).peakDb.load(), before1, 0.1f);
}

TEST(Mixer, NessunTelefonoSilenzio) {
    FrameRouter router;
    Mixer mixer(router);
    std::array<float, kBlock> out;
    out.fill(1.0f);
    mixer.render(out.data());
    EXPECT_TRUE(std::all_of(out.begin(), out.end(), [](float s) { return s == 0.0f; }));
}
