#include "PadFx.h"

namespace PadFx
{
    namespace
    {
        constexpr double twoPi = juce::MathConstants<double>::twoPi;
        constexpr std::array<double, 8> lineMilliseconds { 37.1, 41.3, 47.9, 53.7, 61.1, 67.3, 73.9, 79.7 };
        constexpr std::array<double, 8> wobbleHz { 0.11, 0.13, 0.17, 0.19, 0.23, 0.29, 0.31, 0.37 };

        float onePole (double hertz, double rate)
        {
            return (float) (1.0 - std::exp (-twoPi * hertz / rate));
        }

        int powerOfTwoAbove (int value)
        {
            auto size = 1;

            while (size < value)
                size <<= 1;

            return size;
        }
    }

    //==============================================================================

    void Cloud::prepare (double sampleRate)
    {
        rate = sampleRate;
        const auto size = powerOfTwoAbove ((int) (0.2 * rate));
        mask = size - 1;

        for (size_t k = 0; k < (size_t) numLines; ++k)
        {
            lines[k].assign ((size_t) size, 0.0f);
            lengths[k] = (float) (lineMilliseconds[k] * 1.5 * 0.001 * rate);
        }

        clear();
        set (4.0, 0.5f, false);
    }

    void Cloud::clear()
    {
        for (auto& line : lines)
            std::fill (line.begin(), line.end(), 0.0f);

        writes = {};
        damp = {};
    }

    void Cloud::set (double seconds, float damping, bool endless)
    {
        for (size_t k = 0; k < (size_t) numLines; ++k)
            gains[k] = endless ? 1.0f : (float) std::pow (10.0, -3.0 * lengths[k] / (std::max (0.1, seconds) * rate));

        dampCoefficient = endless ? 1.0f : onePole (16000.0 * std::pow (2.0, -3.5 * juce::jlimit (0.0f, 1.0f, damping)), rate);
    }

    void Cloud::process (float inLeft, float inRight, float& outLeft, float& outRight)
    {
        std::array<float, numLines> v {};
        const auto depth = 0.0004 * rate;

        for (size_t k = 0; k < (size_t) numLines; ++k)
        {
            wobble[k] += wobbleHz[k] / rate;

            if (wobble[k] >= 1.0)
                wobble[k] -= 1.0;

            const auto delay = lengths[k] + depth * (1.0 + std::sin (twoPi * wobble[k]));
            const auto position = (double) writes[k] - delay;
            const auto index = (int) std::floor (position);
            const auto t = (float) (position - index);
            const auto& line = lines[k];
            const auto a = line[(size_t) (index & mask)], b = line[(size_t) ((index + 1) & mask)];
            damp[k] += dampCoefficient * (a + (b - a) * t - damp[k]);
            v[k] = damp[k] * gains[k];
        }

        outLeft = (damp[0] + damp[2] + damp[4] + damp[6]) * 0.5f;
        outRight = (damp[1] + damp[3] + damp[5] + damp[7]) * 0.5f;

        // Householder: ogni linea dà un po' a tutte le altre, senza perdere niente
        auto sum = 0.0f;

        for (auto value : v)
            sum += value;

        for (size_t k = 0; k < (size_t) numLines; ++k)
        {
            const auto in = ((k & 1) == 0 ? inLeft : inRight) * ((k & 2) == 0 ? 0.5f : -0.5f);
            lines[k][(size_t) writes[k]] = v[k] - sum * 0.25f + in;
            writes[k] = (writes[k] + 1) & mask;
        }
    }

    //==============================================================================

    void Shimmer::prepare (double sampleRate)
    {
        rate = sampleRate;
        window = 0.06 * rate;
        cloud.prepare (rate);

        for (auto& line : shiftBuffers)
            line.assign ((size_t) powerOfTwoAbove ((int) (window * 2.0 + 8.0)), 0.0f);

        shiftWrite = {};
        loop = {};
        highPass = {};
        amountNow = 0.0f;
        sounding = false;
    }

    float Shimmer::shift (int channel, float input)
    {
        auto& line = shiftBuffers[(size_t) channel];
        const auto mask = (int) line.size() - 1;
        auto& write = shiftWrite[(size_t) channel];
        line[(size_t) write] = input;

        // Due teste che leggono sempre più vicino a dove si scrive (il doppio della velocità: un'ottava su), a metà
        // giro l'una dall'altra, ognuna con la sua campana: insieme fanno sempre 1
        auto out = 0.0f;

        for (const auto offset : { 0.0, 0.5 })
        {
            auto phase = shiftPhase + offset;
            phase -= std::floor (phase);
            const auto position = (double) write - (2.0 + phase * window);
            const auto index = (int) std::floor (position);
            const auto t = (float) (position - index);
            const auto a = line[(size_t) (index & mask)], b = line[(size_t) ((index + 1) & mask)];
            const auto bell = (float) std::sin (juce::MathConstants<double>::pi * phase);
            out += (a + (b - a) * t) * bell * bell;
        }

        write = (write + 1) & mask;
        return out;
    }

    void Shimmer::process (juce::AudioBuffer<float>& buffer, float amount)
    {
        amount = juce::jlimit (0.0f, 1.0f, amount);

        if (amount <= 0.0f && amountNow < 1.0e-4f && ! sounding)
        {
            amountNow = 0.0f;
            return;
        }

        cloud.set (2.5 + 5.0 * amount, 0.45f, false);
        auto* left = buffer.getWritePointer (0);
        auto* right = buffer.getWritePointer (buffer.getNumChannels() > 1 ? 1 : 0);
        const auto smoothing = onePole (20.0, rate);
        const auto highPassCoefficient = onePole (180.0, rate);
        auto energy = 0.0f;

        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            amountNow += (amount - amountNow) * smoothing;
            const auto feedback = 0.45f * amountNow;
            std::array<float, 2> shifted {};

            for (int c = 0; c < 2; ++c)
            {
                const auto dry = c == 0 ? left[i] : right[i];
                auto value = shift (c, dry * 0.5f * amountNow + loop[(size_t) c] * feedback);
                highPass[(size_t) c] += (value - highPass[(size_t) c]) * highPassCoefficient;
                shifted[(size_t) c] = value - highPass[(size_t) c];
            }

            shiftPhase -= 1.0 / window;
            shiftPhase -= std::floor (shiftPhase);

            float wetLeft, wetRight;
            cloud.process (shifted[0], shifted[1], wetLeft, wetRight);
            loop = { wetLeft, wetRight };
            left[i] += wetLeft * 0.8f;
            right[i] += wetRight * 0.8f;
            energy += std::abs (wetLeft) + std::abs (wetRight);
        }

        quiet = energy < 1.0e-4f ? quiet + 1 : 0;
        sounding = quiet < 8;

        if (! sounding && amount <= 0.0f)
        {
            cloud.clear();
            loop = {};
        }
    }

    //==============================================================================

    void Freeze::prepare (double sampleRate)
    {
        rate = sampleRate;
        cloud.prepare (rate);
        amountNow = 0.0f;
        inputNow = 1.0f;
        sounding = false;
    }

    void Freeze::process (juce::AudioBuffer<float>& buffer, float amount)
    {
        amount = juce::jlimit (0.0f, 1.0f, amount);

        if (amount <= 0.0f && amountNow < 1.0e-4f && ! sounding)
        {
            amountNow = 0.0f;
            return;
        }

        // In cima la nuvola non finisce più; prima è una coda che si allunga
        const auto endless = amount >= 0.97f;
        cloud.set (1.5 + 40.0 * std::pow ((double) amount, 3.0), 0.35f, endless);
        auto* left = buffer.getWritePointer (0);
        auto* right = buffer.getWritePointer (buffer.getNumChannels() > 1 ? 1 : 0);
        const auto smoothing = onePole (8.0, rate);
        const auto closing = onePole (0.6, rate), opening = onePole (10.0, rate);
        auto energy = 0.0f;

        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            amountNow += (amount - amountNow) * smoothing;
            const auto open = std::max (0.0f, 1.0f - std::pow (amountNow, 1.5f));
            inputNow += (open - inputNow) * (open < inputNow ? closing : opening);
            const auto input = inputNow * std::min (1.0f, amountNow * 4.0f) * 0.5f;
            float wetLeft, wetRight;
            cloud.process (left[i] * input, right[i] * input, wetLeft, wetRight);
            left[i] += wetLeft * amountNow;
            right[i] += wetRight * amountNow;
            energy += std::abs (wetLeft) + std::abs (wetRight);
        }

        quiet = energy < 1.0e-4f ? quiet + 1 : 0;
        sounding = quiet < 8;

        if (! sounding && amount <= 0.0f)
            cloud.clear();
    }
}
