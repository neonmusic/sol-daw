#pragma once

#include <juce_core/juce_core.h>
#include <array>

// I filtri degli EQ (EQ e Channel EQ): le formule classiche dei filtri a due poli ("biquad"), calcolate in double
// (i bassi a 48 kHz restano puliti). Un filtro ha fino a 4 stadi in fila: i tagli a 24 e 48 dB per ottava.
namespace EqFilters
{
    enum class Type { lowCut, lowShelf, bell, notch, highShelf, highCut };
    constexpr int numTypes = 6;

    juce::String nameOf (Type type);   // "Low cut", "Bell"...
    bool isCut (Type type);            // Low cut e High cut: niente Gain, ma la pendenza
    bool hasGain (Type type);          // shelf e Bell: il pallino si alza e si abbassa

    struct Coefficients
    {
        double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;

        double magnitude (double hz, double sampleRate) const; // 1 = il suono passa uguale
    };

    struct Design
    {
        std::array<Coefficients, 4> stages {};
        int count = 1;

        double magnitude (double hz, double sampleRate) const;
        double decibels (double hz, double sampleRate) const;
    };

    // slope: 12, 24 o 48 dB per ottava (solo per i tagli)
    Design design (Type type, double sampleRate, double frequency, double gainDb, double q, int slope = 12);

    Coefficients lowPass (double sampleRate, double frequency, double q);
    Coefficients highPass (double sampleRate, double frequency, double q);
    Coefficients bandPass (double sampleRate, double frequency, double q);
    Coefficients peak (double sampleRate, double frequency, double gainDb, double q);
    Coefficients lowShelf (double sampleRate, double frequency, double gainDb, double q);
    Coefficients highShelf (double sampleRate, double frequency, double gainDb, double q);

    // La memoria di un canale in uno stadio
    struct State
    {
        double z1 = 0.0, z2 = 0.0;

        float process (const Coefficients& c, float input) noexcept
        {
            const auto x = (double) input;
            const auto y = c.b0 * x + z1;
            z1 = c.b1 * x - c.a1 * y + z2;
            z2 = c.b2 * x - c.a2 * y;
            return (float) y;
        }

        void reset() noexcept { z1 = z2 = 0.0; }
    };

    // Tutti gli stadi di un filtro, per un canale
    struct Chain
    {
        std::array<State, 4> states {};

        float process (const Design& d, float input) noexcept
        {
            for (int i = 0; i < d.count; ++i)
                input = states[(size_t) i].process (d.stages[(size_t) i], input);

            return input;
        }

        void reset() noexcept
        {
            for (auto& state : states)
                state.reset();
        }
    };

    // Le frequenze sul grafico: da 20 Hz a 20 kHz, in proporzione alle ottave
    constexpr double lowestHz = 20.0, highestHz = 20000.0;
    double hzForPosition (double position); // 0..1
    double positionForHz (double hz);
    juce::String hzText (double hz);        // "150 Hz", "2.60 kHz"
}
