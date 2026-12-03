#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <optional>

#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4324)  // padding voluto: head e tail su linee di cache diverse
#endif

namespace karaoke::audio {

// Coda lock-free a produttore singolo e consumatore singolo, a capacità fissa (design D3).
// Nessuna allocazione dopo la costruzione: adatta al thread audio.
template <typename T, std::size_t Capacity>
class SpscQueue {
    static_assert(Capacity >= 2 && (Capacity & (Capacity - 1)) == 0,
                  "la capacità deve essere una potenza di 2");

public:
    // Solo produttore. false se la coda è piena (l'elemento non viene inserito).
    bool push(const T& item) {
        const std::size_t head = head_.load(std::memory_order_relaxed);
        const std::size_t tail = tail_.load(std::memory_order_acquire);
        if (head - tail == Capacity)
            return false;
        slots_[head & (Capacity - 1)] = item;
        head_.store(head + 1, std::memory_order_release);
        return true;
    }

    // Solo consumatore.
    bool pop(T& out) {
        const std::size_t tail = tail_.load(std::memory_order_relaxed);
        const std::size_t head = head_.load(std::memory_order_acquire);
        if (head == tail)
            return false;
        out = slots_[tail & (Capacity - 1)];
        tail_.store(tail + 1, std::memory_order_release);
        return true;
    }

    // Approssimato se letto da un thread diverso da produttore e consumatore.
    std::size_t size() const {
        return head_.load(std::memory_order_acquire) - tail_.load(std::memory_order_acquire);
    }

    static constexpr std::size_t capacity() { return Capacity; }

private:
    std::array<T, Capacity> slots_{};
    alignas(64) std::atomic<std::size_t> head_{0};
    alignas(64) std::atomic<std::size_t> tail_{0};
};

}  // namespace karaoke::audio

#ifdef _MSC_VER
#pragma warning(pop)
#endif
