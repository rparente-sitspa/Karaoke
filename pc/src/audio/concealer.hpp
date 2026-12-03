#pragma once

#include <array>
#include <cstddef>
#include <karaoke/protocol.hpp>

namespace karaoke::audio {

inline constexpr std::size_t kBlock = protocol::kFrameSamples;  // 480 campioni = 10 ms

// Mascheramento dei pacchetti persi (spec voice-mixing, design D6), a blocchi da 10 ms:
// - primo blocco mancante: ripete l'ultimo blocco ricevuto con guadagno 0,5;
// - secondo blocco mancante consecutivo: stesso blocco, sfumato da 0,5 a 0 entro 10 ms;
// - dal terzo in poi: silenzio;
// - alla ripresa: dissolvenza in entrata di 5 ms.
// A ogni cambio di sorgente (reale → mascherato, mascherato → mascherato, salto nel flusso) i primi
// 2 ms partono dall'ultimo campione suonato, così non ci sono gradini udibili (click).
class Concealer {
public:
    static constexpr float kRepeatGain = 0.5f;
    static constexpr std::size_t kBlendSamples = 96;    // 2 ms
    static constexpr std::size_t kFadeInSamples = 240;  // 5 ms

    void reset();

    // `in` = blocco reale, oppure nullptr se il blocco manca.
    void process(const float* in, float* out);

    // Il prossimo blocco reale non segue il precedente (blocchi scartati o salto di sequenza).
    void markDiscontinuity() { discontinuity_ = true; }

    int consecutiveMissing() const { return missing_; }

private:
    void blendFromLast(float* out) const;

    std::array<float, kBlock> lastReal_{};
    bool haveReal_ = false;
    int missing_ = 0;
    bool discontinuity_ = false;
    float lastOut_ = 0.0f;
};

}  // namespace karaoke::audio
