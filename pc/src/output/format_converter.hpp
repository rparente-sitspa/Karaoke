#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

struct SpeexResamplerState_;

namespace karaoke::output {

// Formati di campione che il mixer di Windows usa in modalità condivisa.
enum class SampleType {
    Float32,
    Int16,
    Int24,  // 3 byte impacchettati
    Int32,  // anche "24 bit in contenitore da 32": si scrive a 32 bit pieni
};

struct DeviceFormat {
    int sampleRate = 48000;
    int channels = 2;
    SampleType type = SampleType::Float32;

    int bytesPerSample() const;
    int bytesPerFrame() const { return bytesPerSample() * channels; }
    std::string toString() const;
};

// Ricava il formato da un WAVEFORMATEX(TENSIBLE), passato per campi per non dipendere da Windows.
// `subFormatTag` è il tag del sottoformato di WAVEFORMATEXTENSIBLE (1 = PCM, 3 = float), oppure
// lo stesso `formatTag` per i formati semplici. nullopt se il formato non è supportato.
std::optional<DeviceFormat> deviceFormatFrom(std::uint16_t formatTag, std::uint16_t subFormatTag,
                                             int channels, int sampleRate, int bitsPerSample,
                                             int blockAlign);

// Adatta il mix (blocchi da 480 campioni, 48 kHz mono float) al dispositivo: frequenza
// (speexdsp), canali (mono copiato su tutti) e formato del campione. Tiene una piccola coda per
// passare dai blocchi da 10 ms al periodo del dispositivo: al massimo un blocco di ritardo in più
// (design N6). Gira sul thread audio: nessuna allocazione dopo il costruttore.
class FormatConverter {
public:
    // Chiamata per avere il blocco successivo del mix.
    using Source = std::function<void(float* block)>;

    // `maxFrames`: il massimo di frame chiesti in una render() (la dimensione del buffer WASAPI).
    FormatConverter(const DeviceFormat& format, std::uint32_t maxFrames);
    ~FormatConverter();
    FormatConverter(const FormatConverter&) = delete;
    FormatConverter& operator=(const FormatConverter&) = delete;

    // Scrive `frames` frame nel formato del dispositivo in `dst`.
    void render(std::uint8_t* dst, std::uint32_t frames, const Source& source);

    // Campioni già convertiti in frequenza e in attesa: il ritardo aggiunto dall'adattatore.
    std::size_t buffered() const { return writePos_ - readPos_; }

    const DeviceFormat& format() const { return format_; }

private:
    void pullBlock(const Source& source);
    void writeSamples(std::uint8_t* dst, const float* src, std::uint32_t frames) const;

    DeviceFormat format_;
    SpeexResamplerState_* resampler_ = nullptr;
    std::vector<float> block_;
    std::vector<float> fifo_;  // mono, alla frequenza del dispositivo
    std::size_t readPos_ = 0;
    std::size_t writePos_ = 0;
};

}  // namespace karaoke::output
