#include "audio/concealer.hpp"

#include <algorithm>

namespace karaoke::audio {

void Concealer::reset() {
    lastReal_.fill(0.0f);
    haveReal_ = false;
    missing_ = 0;
    discontinuity_ = false;
    lastOut_ = 0.0f;
}

void Concealer::blendFromLast(float* out) const {
    for (std::size_t n = 0; n < kBlendSamples; ++n) {
        const float w = static_cast<float>(n) / kBlendSamples;
        out[n] = lastOut_ * (1.0f - w) + out[n] * w;
    }
}

void Concealer::process(const float* in, float* out) {
    if (in) {
        const bool resuming = missing_ > 0;
        std::copy(in, in + kBlock, out);
        if (resuming) {
            for (std::size_t n = 0; n < kFadeInSamples; ++n) {
                out[n] *= static_cast<float>(n) / kFadeInSamples;
            }
        }
        if (resuming || discontinuity_)
            blendFromLast(out);
        std::copy(in, in + kBlock, lastReal_.begin());
        haveReal_ = true;
        missing_ = 0;
        discontinuity_ = false;
    } else {
        ++missing_;
        if (!haveReal_ || missing_ > 2) {
            std::fill(out, out + kBlock, 0.0f);
        } else {
            for (std::size_t n = 0; n < kBlock; ++n) {
                const float gain = missing_ == 1
                                       ? kRepeatGain
                                       : kRepeatGain * (1.0f - static_cast<float>(n + 1) / kBlock);
                out[n] = lastReal_[n] * gain;
            }
        }
        blendFromLast(out);
    }
    lastOut_ = out[kBlock - 1];
}

}  // namespace karaoke::audio
