#include "audio/phone_channel.hpp"

#include <rnnoise.h>
#include <speex/speex_resampler.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace karaoke::audio {

namespace kp = karaoke::protocol;

namespace {

constexpr int kResamplerQuality = 3;  // qualità medio-bassa: latenza e CPU minime (design D5)
constexpr float kInt16Scale = 32768.0f;

}  // namespace

float toDb(float linearPeak) {
    if (linearPeak <= 1e-6f)
        return -120.0f;
    return 20.0f * std::log10(linearPeak);
}

PhoneChannel::PhoneChannel() {
    int err = 0;
    resampler_ = speex_resampler_init(1, kp::kSampleRate, kp::kSampleRate, kResamplerQuality, &err);
    denoiser_ = rnnoise_create(nullptr);
    if (!resampler_ || !denoiser_)
        throw std::runtime_error("inizializzazione della catena audio");
    reset();
}

PhoneChannel::~PhoneChannel() {
    if (resampler_)
        speex_resampler_destroy(resampler_);
    if (denoiser_)
        rnnoise_destroy(denoiser_);
}

void PhoneChannel::reset() {
    localHead_ = localCount_ = 0;
    nextSeq_.reset();
    pendingPos_ = kBlock;
    concealer_.reset();
    drift_.reset();
    speex_resampler_reset_mem(resampler_);
    appliedPpm_ = 1.0;  // forza l'impostazione del rapporto
    setRatio(0.0);
    rnnoise_init(denoiser_, nullptr);
    prebuffering_ = true;
    holdDrift_ = false;
    lastArrivalNs_ = 0;
    underrunBlocks_ = 0;
}

std::size_t PhoneChannel::fillSamples() const {
    return localCount_ * kBlock + (kBlock - pendingPos_);
}

double PhoneChannel::continuousFill(std::int64_t nowNs) const {
    double fill = static_cast<double>(fillSamples());
    if (nowNs > 0 && lastArrivalNs_ > 0 && nowNs > lastArrivalNs_) {
        const double sinceArrival =
            static_cast<double>(nowNs - lastArrivalNs_) * kp::kSampleRate / 1e9;
        fill += std::min(sinceArrival, static_cast<double>(kBlock));
    }
    return fill;
}

void PhoneChannel::setRatio(double ppm) {
    if (std::abs(ppm - appliedPpm_) < 1.0)
        return;
    appliedPpm_ = ppm;
    // Rapporto ingresso/uscita = 1 + ppm/1e6: con ppm > 0 si consuma più ingresso per lo stesso
    // numero di campioni in uscita, quindi il buffer si svuota. Denominatore 65536: speexdsp
    // moltiplica tra loro numeratore e denominatore in 32 bit, con valori più grandi va in overflow
    // (NaN in uscita). Risoluzione risultante: circa 15 ppm.
    constexpr double kDen = 65536.0;
    const auto num = static_cast<spx_uint32_t>(std::lround(kDen * (1.0 + ppm / 1e6)));
    speex_resampler_set_rate_frac(resampler_, num, static_cast<spx_uint32_t>(kDen), kp::kSampleRate,
                                  kp::kSampleRate);
}

void PhoneChannel::drainQueue(FrameRouter::Queue& q) {
    net::AudioFrame f;
    while (q.pop(f)) {
        if (localCount_ == kLocalFrames) {  // non dovrebbe succedere: dropExcess interviene prima
            localHead_ = (localHead_ + 1) % kLocalFrames;
            --localCount_;
        }
        local_[(localHead_ + localCount_) % kLocalFrames] = f;
        ++localCount_;
        lastArrivalNs_ = std::max(lastArrivalNs_, f.arrivalNs);
    }
}

void PhoneChannel::dropExcess() {
    // Salvaguardia (design D5): dopo un blocco della rete il buffer può riempirsi di colpo; invece
    // di accumulare ritardo si scarta l'eccesso, con una breve dissolvenza al punto di salto.
    std::uint32_t dropped = 0;
    while (localCount_ > 0 && fillSamples() > kTargetFill + kBlock / 2) {
        localHead_ = (localHead_ + 1) % kLocalFrames;
        --localCount_;
        ++dropped;
    }
    if (dropped > 0) {
        nextSeq_.reset();
        concealer_.markDiscontinuity();
        drift_.reset();
        holdDrift_ = true;
    }
}

void PhoneChannel::nextInputFrame(float* out) {
    for (;;) {
        if (localCount_ == 0) {
            // Coda vuota: il pacchetto atteso non è (ancora) arrivato. Si maschera ma non si
            // avanza nella sequenza: se il telefono è solo in ritardo, il pacchetto arriverà e
            // verrà suonato; se invece è perso, il buco di sequenza lo rivelerà.
            concealer_.process(nullptr, out);
            ++underrunBlocks_;
            holdDrift_ = true;
            return;
        }
        const net::AudioFrame& f = local_[localHead_];
        if (nextSeq_ && kp::sequenceAfter(*nextSeq_, f.sequence)) {
            localHead_ = (localHead_ + 1) % kLocalFrames;  // arrivato dopo il suo turno
            --localCount_;
            continue;
        }
        if (nextSeq_ && f.sequence != *nextSeq_ && underrunBlocks_ > 0) {
            // Buco già coperto (in tutto o in parte) dai blocchi mascherati a coda vuota.
            const std::uint32_t covered = std::min(f.sequence - *nextSeq_, underrunBlocks_);
            *nextSeq_ += covered;
            underrunBlocks_ -= covered;
        }
        if (nextSeq_ && f.sequence != *nextSeq_) {
            if (f.sequence - *nextSeq_ <= kMaxConcealedGap) {
                concealer_.process(nullptr, out);  // buco breve: si maschera, il tempo resta
                ++*nextSeq_;
                holdDrift_ = true;
                return;
            }
            concealer_.markDiscontinuity();  // buco lungo: si salta avanti
            holdDrift_ = true;
        }
        std::array<float, kBlock> in;
        for (std::size_t i = 0; i < kBlock; ++i)
            in[i] = f.samples[i] / kInt16Scale;
        nextSeq_ = f.sequence + 1;
        underrunBlocks_ = 0;
        localHead_ = (localHead_ + 1) % kLocalFrames;
        --localCount_;
        concealer_.process(in.data(), out);
        return;
    }
}

bool PhoneChannel::render(FrameRouter::Slot& slot, ChannelControls& controls, float* out,
                          std::int64_t nowNs) {
    std::fill(out, out + kBlock, 0.0f);

    const bool active = slot.active.load(std::memory_order_acquire);
    if (!active) {
        net::AudioFrame discard;
        while (slot.queue.pop(discard)) {
        }
        if (wasActive_)
            reset();
        wasActive_ = false;
        controls.peakDb.store(-120.0f, std::memory_order_relaxed);
        controls.fillMs.store(0.0f, std::memory_order_relaxed);
        return false;
    }
    const std::uint32_t gen = slot.generation.load(std::memory_order_acquire);
    if (gen != generation_ || !wasActive_) {
        generation_ = gen;
        reset();
        gain_ = controls.muted.load() ? 0.0f : controls.volume.load();
        nrMix_ = controls.noiseReduction.load() ? 1.0f : 0.0f;
    }
    wasActive_ = true;

    drainQueue(slot.queue);
    std::size_t fill = fillSamples();
    controls.fillMs.store(static_cast<float>(continuousFill(nowNs)) * 1000.0f / kp::kSampleRate,
                          std::memory_order_relaxed);

    if (prebuffering_) {
        // Stessa misura del controllore: si parte già sull'obiettivo invece che ~10 ms sopra
        // (che il controllore, a 1000 ppm al massimo, smaltirebbe in ~10 s).
        if (continuousFill(nowNs) < kTargetFill)
            return false;
        prebuffering_ = false;
    }
    if (fill > kMaxFill) {
        dropExcess();
        controls.droppedBlocks.fetch_add(1, std::memory_order_relaxed);
    }

    setRatio(drift_.update(continuousFill(nowNs), holdDrift_));
    holdDrift_ = false;
    controls.driftPpm.store(static_cast<float>(drift_.ppm()), std::memory_order_relaxed);

    // Ricampionatore: produce esattamente un blocco in uscita, consumando l'ingresso necessario.
    std::array<float, kBlock> dry;
    std::size_t produced = 0;
    while (produced < kBlock) {
        if (pendingPos_ == kBlock) {
            const int before = concealer_.consecutiveMissing();
            nextInputFrame(pending_.data());
            if (concealer_.consecutiveMissing() > before) {
                controls.concealedBlocks.fetch_add(1, std::memory_order_relaxed);
            }
            pendingPos_ = 0;
        }
        spx_uint32_t inLen = static_cast<spx_uint32_t>(kBlock - pendingPos_);
        spx_uint32_t outLen = static_cast<spx_uint32_t>(kBlock - produced);
        speex_resampler_process_float(resampler_, 0, pending_.data() + pendingPos_, &inLen,
                                      dry.data() + produced, &outLen);
        pendingPos_ += inLen;
        produced += outLen;
    }

    // RNNoise gira sempre, così è già "caldo" quando l'utente lo attiva; il passaggio tra segnale
    // diretto e filtrato avviene con una dissolvenza incrociata di 10 ms (un blocco).
    std::array<float, kBlock> wet;
    for (std::size_t i = 0; i < kBlock; ++i)
        wet[i] = dry[i] * kInt16Scale;
    rnnoise_process_frame(denoiser_, wet.data(), wet.data());
    const float nrTarget = controls.noiseReduction.load(std::memory_order_relaxed) ? 1.0f : 0.0f;
    const float nrStart = nrMix_;

    // Volume e muto con rampa su tutto il blocco: nessun click al cambio.
    const float gainTarget =
        controls.muted.load(std::memory_order_relaxed)
            ? 0.0f
            : std::clamp(controls.volume.load(std::memory_order_relaxed), 0.0f, 2.0f);
    const float gainStart = gain_;

    float peak = 0.0f;
    for (std::size_t i = 0; i < kBlock; ++i) {
        const float t = static_cast<float>(i + 1) / kBlock;
        const float mix = nrStart + (nrTarget - nrStart) * t;
        const float gain = gainStart + (gainTarget - gainStart) * t;
        const float s = (dry[i] * (1.0f - mix) + wet[i] / kInt16Scale * mix) * gain;
        out[i] = s;
        peak = std::max(peak, std::abs(s));
    }
    nrMix_ = nrTarget;
    gain_ = gainTarget;
    controls.peakDb.store(toDb(peak), std::memory_order_relaxed);
    return true;
}

}  // namespace karaoke::audio
