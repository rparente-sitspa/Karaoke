#include "audio/mixer.hpp"

#include <algorithm>

namespace karaoke::audio {

Mixer::Mixer(FrameRouter& router) : router_(router) {
    for (auto& c : channels_)
        c = std::make_unique<PhoneChannel>();
}

void Mixer::render(float* out, std::int64_t nowNs) {
    std::fill(out, out + kBlock, 0.0f);
    std::array<float, kBlock> block;
    for (int slot = 0; slot < protocol::kMaxPhones; ++slot) {
        if (!channels_[slot]->render(router_.slot(slot), controls_[slot], block.data(), nowNs))
            continue;
        for (std::size_t i = 0; i < kBlock; ++i)
            out[i] += block[i];
    }
}

}  // namespace karaoke::audio
