#pragma once

#include <juce_core/juce_core.h>
#include <vector>

// Una linea di ritardo con la lunghezza in potenza di 2 (Reverb e Delay). La memoria si prende con allocate, fuori dal
// thread audio; dopo solo numeri. at (1) è il campione appena scritto.
struct DelayLine
{
    std::vector<float> buffer;
    int mask = 0, write = 0;

    void allocate (int samples)
    {
        buffer.assign ((size_t) juce::nextPowerOfTwo (std::max (4, samples)), 0.0f);
        mask = (int) buffer.size() - 1;
        write = 0;
    }

    void clear() { std::fill (buffer.begin(), buffer.end(), 0.0f); }

    void push (float sample) noexcept       { buffer[(size_t) write] = sample; write = (write + 1) & mask; }
    float at (int delay) const noexcept     { return buffer[(size_t) ((write - delay) & mask)]; }

    float linear (float delay) const noexcept
    {
        const auto whole = (int) delay;
        const auto part = delay - (float) whole;
        return at (whole) + part * (at (whole + 1) - at (whole));
    }

    // Quattro punti (Hermite): le linee che si muovono restano limpide, senza perdere gli acuti
    float cubic (float delay) const noexcept
    {
        const auto whole = (int) delay;
        const auto t = delay - (float) whole;
        const auto y0 = at (whole - 1), y1 = at (whole), y2 = at (whole + 1), y3 = at (whole + 2);
        const auto c1 = 0.5f * (y2 - y0);
        const auto c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const auto c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * t + c2) * t + c1) * t + y1;
    }
};

// Un "allpass": sparpaglia il suono nel tempo senza cambiarne il colore
struct AllpassLine
{
    DelayLine delay;
    int length = 1;
    float gain = 0.5f;

    float process (float input) noexcept
    {
        const auto delayed = delay.at (length);
        const auto w = input + gain * delayed;
        delay.push (w);
        return delayed - gain * w;
    }
};
