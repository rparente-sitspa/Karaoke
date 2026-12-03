#pragma once

#include <array>
#include <memory>

#include "audio/frame_router.hpp"
#include "audio/phone_channel.hpp"

namespace karaoke::audio {

// Somma i telefoni collegati e non muti in un unico segnale mono a 48 kHz float, senza limitatore
// né controllo automatico dei livelli (spec voice-mixing, "Mix senza protezioni").
class Mixer {
public:
    explicit Mixer(FrameRouter& router);

    // Thread audio: un blocco da 480 campioni (10 ms).
    void render(float* out, std::int64_t nowNs = 0);

    ChannelControls& controls(int slot) { return controls_[slot]; }
    const PhoneChannel& channel(int slot) const { return *channels_[slot]; }

private:
    FrameRouter& router_;
    std::array<std::unique_ptr<PhoneChannel>, protocol::kMaxPhones> channels_;
    std::array<ChannelControls, protocol::kMaxPhones> controls_;
};

}  // namespace karaoke::audio
