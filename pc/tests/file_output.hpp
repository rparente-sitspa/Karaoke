#pragma once

#include <windows.h>
// clang-format off
#include <timeapi.h>
// clang-format on

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <karaoke/protocol.hpp>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "audio/mixer.hpp"

namespace karaoke::test {

namespace kp = karaoke::protocol;

// Uscita audio fittizia per i test di integrazione: al posto di WASAPI, un thread chiama
// Mixer::render ogni 10 ms (a tempo reale) e scrive il mix in un WAV PCM 16 bit mono 48 kHz.
class FileOutput {
public:
    FileOutput(audio::Mixer& mixer, std::string path) : mixer_(mixer), path_(std::move(path)) {}
    ~FileOutput() { stop(); }

    void start() {
        timeBeginPeriod(1);
        running_ = true;
        thread_ = std::thread([this] { run(); });
    }

    // Ferma il thread e scrive il file.
    void stop() {
        if (!thread_.joinable())
            return;
        running_ = false;
        thread_.join();
        timeEndPeriod(1);
        writeWav();
    }

    // Blocchi da 10 ms prodotti finora: serve per marcare l'inizio e la fine di una fase.
    std::size_t blocks() const { return blocks_.load(); }

private:
    void run() {
        using Clock = std::chrono::steady_clock;
        constexpr auto kPeriod = std::chrono::milliseconds(10);
        std::vector<float> block(kp::kFrameSamples);
        auto next = Clock::now();
        while (running_) {
            next += kPeriod;
            std::this_thread::sleep_until(next);
            const auto nowNs = std::chrono::duration_cast<std::chrono::nanoseconds>(
                                   Clock::now().time_since_epoch())
                                   .count();
            mixer_.render(block.data(), nowNs);
            std::lock_guard lock(mutex_);
            for (float s : block) {
                const float c = std::clamp(s, -1.0f, 1.0f);
                samples_.push_back(static_cast<std::int16_t>(std::lround(c * 32767.0f)));
            }
            ++blocks_;
        }
    }

    void writeWav() {
        std::lock_guard lock(mutex_);
        std::ofstream out(path_, std::ios::binary);
        auto put32 = [&](std::uint32_t v) { out.write(reinterpret_cast<const char*>(&v), 4); };
        auto put16 = [&](std::uint16_t v) { out.write(reinterpret_cast<const char*>(&v), 2); };
        const auto dataBytes = static_cast<std::uint32_t>(samples_.size() * 2);
        out.write("RIFF", 4);
        put32(36 + dataBytes);
        out.write("WAVEfmt ", 8);
        put32(16);
        put16(1);
        put16(1);
        put32(kp::kSampleRate);
        put32(kp::kSampleRate * 2);
        put16(2);
        put16(16);
        out.write("data", 4);
        put32(dataBytes);
        out.write(reinterpret_cast<const char*>(samples_.data()), dataBytes);
    }

    audio::Mixer& mixer_;
    std::string path_;
    std::thread thread_;
    std::atomic<bool> running_{false};
    std::atomic<std::size_t> blocks_{0};
    std::mutex mutex_;
    std::vector<std::int16_t> samples_;
};

}  // namespace karaoke::test
