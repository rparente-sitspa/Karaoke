#include "output/format_converter.hpp"

#include <speex/speex_resampler.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <karaoke/protocol.hpp>

namespace karaoke::output {

namespace kp = karaoke::protocol;

namespace {

constexpr int kResamplerQuality = 5;  // come i canali dei telefoni
constexpr std::uint16_t kTagPcm = 1;
constexpr std::uint16_t kTagFloat = 3;
constexpr std::uint16_t kTagExtensible = 0xFFFE;

}  // namespace

int DeviceFormat::bytesPerSample() const {
    switch (type) {
        case SampleType::Int16:
            return 2;
        case SampleType::Int24:
            return 3;
        case SampleType::Float32:
        case SampleType::Int32:
            return 4;
    }
    return 4;
}

std::string DeviceFormat::toString() const {
    const char* t = "float32";
    switch (type) {
        case SampleType::Float32:
            t = "float32";
            break;
        case SampleType::Int16:
            t = "int16";
            break;
        case SampleType::Int24:
            t = "int24";
            break;
        case SampleType::Int32:
            t = "int32";
            break;
    }
    return std::to_string(sampleRate) + " Hz, " + std::to_string(channels) + " canali, " + t;
}

std::optional<DeviceFormat> deviceFormatFrom(std::uint16_t formatTag, std::uint16_t subFormatTag,
                                             int channels, int sampleRate, int bitsPerSample,
                                             int blockAlign) {
    if (channels < 1 || sampleRate < 8000 || blockAlign % channels != 0)
        return std::nullopt;
    const std::uint16_t tag = formatTag == kTagExtensible ? subFormatTag : formatTag;
    const int container = blockAlign / channels * 8;  // bit per campione in memoria
    DeviceFormat f;
    f.sampleRate = sampleRate;
    f.channels = channels;
    if (tag == kTagFloat && container == 32) {
        f.type = SampleType::Float32;
    } else if (tag == kTagPcm && container == 16 && bitsPerSample == 16) {
        f.type = SampleType::Int16;
    } else if (tag == kTagPcm && container == 24 && bitsPerSample == 24) {
        f.type = SampleType::Int24;
    } else if (tag == kTagPcm && container == 32) {
        f.type = SampleType::Int32;
    } else {
        return std::nullopt;
    }
    return f;
}

FormatConverter::FormatConverter(const DeviceFormat& format, std::uint32_t maxFrames)
    : format_(format), block_(kp::kFrameSamples) {
    // Un blocco da 10 ms in uscita dal ricampionatore, con un po' di margine.
    const std::size_t blockOut =
        static_cast<std::size_t>(kp::kFrameSamples) * format_.sampleRate / kp::kSampleRate + 32;
    fifo_.resize(maxFrames + 2 * blockOut);
    if (format_.sampleRate != kp::kSampleRate) {
        int err = 0;
        resampler_ =
            speex_resampler_init(1, kp::kSampleRate, static_cast<spx_uint32_t>(format_.sampleRate),
                                 kResamplerQuality, &err);
        speex_resampler_skip_zeros(resampler_);
    }
}

FormatConverter::~FormatConverter() {
    if (resampler_)
        speex_resampler_destroy(resampler_);
}

void FormatConverter::pullBlock(const Source& source) {
    source(block_.data());
    if (!resampler_) {
        std::copy(block_.begin(), block_.end(), fifo_.begin() + writePos_);
        writePos_ += block_.size();
        return;
    }
    std::size_t consumed = 0;
    while (consumed < block_.size()) {
        auto inLen = static_cast<spx_uint32_t>(block_.size() - consumed);
        auto outLen = static_cast<spx_uint32_t>(fifo_.size() - writePos_);
        speex_resampler_process_float(resampler_, 0, block_.data() + consumed, &inLen,
                                      fifo_.data() + writePos_, &outLen);
        consumed += inLen;
        writePos_ += outLen;
        if (inLen == 0 && outLen == 0)
            break;  // non dovrebbe succedere: spazio sempre sufficiente
    }
}

void FormatConverter::render(std::uint8_t* dst, std::uint32_t frames, const Source& source) {
    // Compatta la coda: i campioni non letti tornano all'inizio (pochi, meno di un blocco).
    if (readPos_ > 0) {
        std::copy(fifo_.begin() + readPos_, fifo_.begin() + writePos_, fifo_.begin());
        writePos_ -= readPos_;
        readPos_ = 0;
    }
    while (writePos_ < frames)
        pullBlock(source);
    writeSamples(dst, fifo_.data(), frames);
    readPos_ = frames;
}

void FormatConverter::writeSamples(std::uint8_t* dst, const float* src,
                                   std::uint32_t frames) const {
    const int ch = format_.channels;
    switch (format_.type) {
        case SampleType::Float32: {
            auto* out = reinterpret_cast<float*>(dst);
            for (std::uint32_t i = 0; i < frames; ++i)
                for (int c = 0; c < ch; ++c)
                    *out++ = src[i];
            break;
        }
        case SampleType::Int16: {
            auto* out = reinterpret_cast<std::int16_t*>(dst);
            for (std::uint32_t i = 0; i < frames; ++i) {
                const auto v = static_cast<std::int16_t>(
                    std::lround(std::clamp(src[i], -1.0f, 1.0f) * 32767.0f));
                for (int c = 0; c < ch; ++c)
                    *out++ = v;
            }
            break;
        }
        case SampleType::Int24: {
            std::uint8_t* out = dst;
            for (std::uint32_t i = 0; i < frames; ++i) {
                const auto v = static_cast<std::int32_t>(
                    std::lround(std::clamp(src[i], -1.0f, 1.0f) * 8388607.0f));
                for (int c = 0; c < ch; ++c) {
                    *out++ = static_cast<std::uint8_t>(v & 0xFF);
                    *out++ = static_cast<std::uint8_t>((v >> 8) & 0xFF);
                    *out++ = static_cast<std::uint8_t>((v >> 16) & 0xFF);
                }
            }
            break;
        }
        case SampleType::Int32: {
            auto* out = reinterpret_cast<std::int32_t*>(dst);
            for (std::uint32_t i = 0; i < frames; ++i) {
                const auto v = static_cast<std::int32_t>(std::llround(
                    std::clamp(static_cast<double>(src[i]), -1.0, 1.0) * 2147483647.0));
                for (int c = 0; c < ch; ++c)
                    *out++ = v;
            }
            break;
        }
    }
}

}  // namespace karaoke::output
