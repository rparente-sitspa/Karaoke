#pragma once

#include <algorithm>

namespace karaoke::audio {

// Controllore PI sul riempimento del buffer (design D5). A ogni blocco riceve il riempimento in
// campioni e restituisce la correzione del rapporto di ricampionamento in ppm: positiva = consumare
// più in fretta (buffer troppo pieno, clock del telefono più veloce di quello dell'uscita).
class DriftController {
public:
    static constexpr double kMaxPpm = 1000.0;

    explicit DriftController(double targetSamples) : target_(targetSamples) {}

    void reset() {
        average_ = target_;
        integral_ = 0.0;
        ppm_ = 0.0;
        primed_ = false;
    }

    // `hold` = non aggiornare l'integrale (pre-roll, perdite, salti): il riempimento in quei
    // momenti non dice nulla sulla deriva.
    double update(double fillSamples, bool hold) {
        if (!primed_) {
            average_ = fillSamples;
            primed_ = true;
        }
        // Media mobile esponenziale: smussa l'arrivo a scatti dei pacchetti.
        average_ += kAlpha * (fillSamples - average_);
        const double error = average_ - target_;
        const double unclamped = kKp * error + integral_;
        // Anti-windup: l'integrale non cresce quando l'uscita è già al limite nella stessa
        // direzione.
        const bool saturated =
            (unclamped >= kMaxPpm && error > 0) || (unclamped <= -kMaxPpm && error < 0);
        if (!hold && !saturated) {
            integral_ = std::clamp(integral_ + kKi * error, -kMaxPpm, kMaxPpm);
        }
        ppm_ = std::clamp(kKp * error + integral_, -kMaxPpm, kMaxPpm);
        return ppm_;
    }

    double ppm() const { return ppm_; }
    double averageFill() const { return average_; }

private:
    // Modello: il riempimento cambia di 480 · (deriva − correzione) / 1e6 campioni per blocco.
    // Con questi guadagni il sistema chiuso ha pulsazione propria ~1/400 blocchi e smorzamento
    // ~0,8: assesta una deriva di 200 ppm in circa 20 s senza oscillazioni udibili del ritardo.
    static constexpr double kAlpha = 0.05;  // media mobile su ~20 blocchi (200 ms)
    static constexpr double kKp = 8.0;      // ppm per campione di errore
    static constexpr double kKi = 0.013;    // ppm per campione di errore, per blocco

    double target_;
    double average_ = 0.0;
    double integral_ = 0.0;
    double ppm_ = 0.0;
    bool primed_ = false;
};

}  // namespace karaoke::audio
