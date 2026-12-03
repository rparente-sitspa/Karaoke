#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <karaoke/protocol.hpp>

#include "audio/spsc_queue.hpp"
#include "net/session_manager.hpp"

namespace karaoke::audio {

// Ponte tra il thread di rete (produttore) e il thread audio (consumatore): una coda SPSC per
// slot. I pacchetti arrivano già filtrati da SessionManager (niente duplicati né tardivi).
class FrameRouter final : public net::AudioSink {
public:
    // 64 blocchi = 640 ms: ben oltre il buffer di lavoro, assorbe un blocco del thread audio.
    using Queue = SpscQueue<net::AudioFrame, 64>;

    struct Slot {
        Queue queue;
        // Cambia a ogni nuovo flusso: il thread audio, vedendolo cambiare, svuota la coda e
        // azzera il proprio stato (buffer, PLC, ricampionatore) per quello slot.
        std::atomic<std::uint32_t> generation{0};
        std::atomic<bool> active{false};
        std::atomic<std::uint64_t> overflows{0};
    };

    void streamStarted(int slot) override {
        auto& s = slots_[slot];
        s.generation.fetch_add(1, std::memory_order_release);
        s.active.store(true, std::memory_order_release);
    }

    void frameReceived(int slot, const net::AudioFrame& frame) override {
        auto& s = slots_[slot];
        if (!s.queue.push(frame))
            s.overflows.fetch_add(1, std::memory_order_relaxed);
    }

    void streamEnded(int slot) override {
        slots_[slot].active.store(false, std::memory_order_release);
    }

    Slot& slot(int i) { return slots_[i]; }

private:
    std::array<Slot, protocol::kMaxPhones> slots_;
};

}  // namespace karaoke::audio
