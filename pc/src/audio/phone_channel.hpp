#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <optional>

#include "audio/concealer.hpp"
#include "audio/drift_controller.hpp"
#include "audio/frame_router.hpp"

struct SpeexResamplerState_;
struct DenoiseState;

namespace karaoke::audio {

// Parametri e misure di un telefono, condivisi tra interfaccia e thread audio tramite atomici.
struct ChannelControls {
    std::atomic<float> volume{1.0f};  // lineare, 0..2
    std::atomic<bool> muted{false};
    std::atomic<bool> noiseReduction{false};  // spenta per i telefoni nuovi (spec voice-mixing)

    // Misure scritte dal thread audio.
    std::atomic<float> peakDb{-120.0f};  // picco dell'ultimo blocco, dopo il volume
    std::atomic<float> fillMs{0.0f};
    std::atomic<float> driftPpm{0.0f};
    std::atomic<std::uint32_t> concealedBlocks{0};
    std::atomic<std::uint32_t> droppedBlocks{0};
};

enum class LevelColor { Green, Yellow, Red };

// Soglie del vu-meter (design D7): verde sotto −12 dBFS, giallo sotto −3 dBFS, rosso oltre.
inline LevelColor levelColor(float peakDb) {
    if (peakDb < -12.0f)
        return LevelColor::Green;
    if (peakDb < -3.0f)
        return LevelColor::Yellow;
    return LevelColor::Red;
}

float toDb(float linearPeak);

// Catena di un telefono sul thread audio (design D7):
// coda → PLC → ricampionatore (deriva) → RNNoise (opz.) → volume/muto → misura del livello.
// Nessuna allocazione né lock in render(): tutto è preallocato nel costruttore.
class PhoneChannel {
public:
    // Obiettivo del riempimento continuo, misurato subito prima di consumare un blocco: 25 ms.
    // Sottraendo il blocco in consumo (10 ms) e il mezzo pacchetto medio non ancora arrivato,
    // l'attesa media nel buffer è ~15 ms (design D5), con ~5 ms di margine sul jitter prima che la
    // coda si svuoti. Con un obiettivo più basso, a certe fasi di arrivo dei pacchetti la coda si
    // svuoterebbe anche senza jitter.
    static constexpr std::size_t kTargetFill = 1200;
    static constexpr std::size_t kMaxFill = 3 * kTargetFill;
    static constexpr std::uint32_t kMaxConcealedGap = 3;  // oltre, si salta avanti

    PhoneChannel();
    ~PhoneChannel();
    PhoneChannel(const PhoneChannel&) = delete;
    PhoneChannel& operator=(const PhoneChannel&) = delete;

    // Produce un blocco di 480 campioni a 48 kHz. Restituisce false (e zeri) se il telefono non è
    // collegato o è ancora in pre-roll. `nowNs` è l'istante attuale sullo stesso orologio di
    // AudioFrame::arrivalNs; con 0 il riempimento si misura solo a pacchetti interi.
    bool render(FrameRouter::Slot& slot, ChannelControls& controls, float* out,
                std::int64_t nowNs = 0);

    // Campioni in attesa davanti al ricampionatore: coda locale + blocco corrente.
    std::size_t fillSamples() const;

    // Riempimento continuo: fillSamples() più i campioni che il telefono ha già prodotto ma non
    // ancora spedito (il tempo trascorso dall'ultimo arrivo, al massimo un pacchetto). Senza
    // questa correzione una deriva di 200 ppm resterebbe invisibile per ~50 s e poi apparirebbe
    // di colpo come un pacchetto in più o in meno.
    double continuousFill(std::int64_t nowNs) const;
    bool prebuffering() const { return prebuffering_; }

private:
    void reset();
    void drainQueue(FrameRouter::Queue& q);
    void nextInputFrame(float* out);
    void dropExcess();
    void setRatio(double ppm);

    static constexpr std::size_t kLocalFrames = 64;

    // Coda locale ordinata (i pacchetti arrivano già senza duplicati né tardivi).
    std::array<net::AudioFrame, kLocalFrames> local_{};
    std::size_t localHead_ = 0, localCount_ = 0;
    std::optional<std::uint32_t> nextSeq_;
    std::int64_t lastArrivalNs_ = 0;
    // Blocchi mascherati perché la coda era vuota (telefono in ritardo, non pacchetto perso): se
    // poi arriva un buco di sequenza, quei blocchi lo hanno già coperto.
    std::uint32_t underrunBlocks_ = 0;

    std::array<float, kBlock> pending_{};  // blocco in ingresso al ricampionatore
    std::size_t pendingPos_ = kBlock;      // kBlock = vuoto

    Concealer concealer_;
    DriftController drift_{static_cast<double>(kTargetFill)};
    SpeexResamplerState_* resampler_ = nullptr;
    DenoiseState* denoiser_ = nullptr;
    double appliedPpm_ = 0.0;

    std::uint32_t generation_ = 0;
    bool wasActive_ = false;
    bool prebuffering_ = true;
    bool holdDrift_ = false;

    float nrMix_ = 0.0f;  // 0 = senza riduzione rumore, 1 = con
    float gain_ = 1.0f;   // guadagno applicato al blocco precedente
};

}  // namespace karaoke::audio
