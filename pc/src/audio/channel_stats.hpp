#pragma once

#include <cstdio>
#include <string>

#include "audio/frame_router.hpp"
#include "audio/mixer.hpp"
#include "util/log.hpp"

namespace karaoke::audio {

// Una riga di log per ogni telefono collegato: riempimento del buffer, deriva, blocchi mascherati
// e scartati. Serve a controllare nel tempo che il ritardo non cresca (task 8.6, 10.3).
inline void logChannelStats(Mixer& mixer, FrameRouter& router) {
    for (int slot = 0; slot < protocol::kMaxPhones; ++slot) {
        if (!router.slot(slot).active.load())
            continue;
        auto& c = mixer.controls(slot);
        char line[200];
        std::snprintf(line, sizeof line,
                      "Statistiche telefono %d: buffer %.1f ms, deriva %+.0f ppm, mascherati %u, "
                      "scartati %u, picco %.1f dBFS",
                      slot + 1, c.fillMs.load(), c.driftPpm.load(), c.concealedBlocks.load(),
                      c.droppedBlocks.load(), c.peakDb.load());
        util::log(line);
    }
}

}  // namespace karaoke::audio
