#include "Loudness.h"

namespace Loudness
{
    // I due filtri della norma, ricalcolati per qualsiasi frequenza (le formule di libebur128)
    void KFilter::prepare (double sampleRate)
    {
        {
            const auto f0 = 1681.974450955533, gain = 3.999843853973347, q = 0.7071752369554196;
            const auto k = std::tan (juce::MathConstants<double>::pi * f0 / sampleRate);
            const auto vh = std::pow (10.0, gain / 20.0);
            const auto vb = std::pow (vh, 0.4996667741545416);
            const auto a0 = 1.0 + k / q + k * k;

            shelf.b0 = (vh + vb * k / q + k * k) / a0;
            shelf.b1 = 2.0 * (k * k - vh) / a0;
            shelf.b2 = (vh - vb * k / q + k * k) / a0;
            shelf.a1 = 2.0 * (k * k - 1.0) / a0;
            shelf.a2 = (1.0 - k / q + k * k) / a0;
        }

        {
            const auto f0 = 38.13547087602444, q = 0.5003270373238773;
            const auto k = std::tan (juce::MathConstants<double>::pi * f0 / sampleRate);
            const auto a0 = 1.0 + k / q + k * k;

            highPass.b0 = 1.0;
            highPass.b1 = -2.0;
            highPass.b2 = 1.0;
            highPass.a1 = 2.0 * (k * k - 1.0) / a0;
            highPass.a2 = (1.0 - k / q + k * k) / a0;
        }

        reset();
    }

    std::optional<double> integrated (const std::vector<double>& stepPowers)
    {
        constexpr auto stepsPerBlock = 4;

        if ((int) stepPowers.size() < stepsPerBlock)
            return std::nullopt;

        const auto lufs = [] (double power) { return -0.691 + 10.0 * std::log10 (power); };

        // Blocchi da 400 ms che si sovrappongono per tre quarti
        std::vector<double> blocks;

        for (size_t i = 0; i + stepsPerBlock <= stepPowers.size(); ++i)
        {
            const auto power = (stepPowers[i] + stepPowers[i + 1] + stepPowers[i + 2] + stepPowers[i + 3]) / stepsPerBlock;

            if (power > 0.0 && lufs (power) > -70.0) // sotto i -70: silenzio
                blocks.push_back (power);
        }

        if (blocks.empty())
            return std::nullopt;

        auto mean = 0.0;

        for (auto power : blocks)
            mean += power;

        mean /= (double) blocks.size();

        // Restano i blocchi non più piani di 10 dB rispetto alla media
        const auto threshold = lufs (mean) - 10.0;
        auto sum = 0.0;
        auto count = 0;

        for (auto power : blocks)
        {
            if (lufs (power) > threshold)
            {
                sum += power;
                ++count;
            }
        }

        return count > 0 ? std::optional<double> (lufs (sum / count)) : std::nullopt;
    }

    std::vector<double> stepsOf (const juce::AudioBuffer<float>& audio, double sampleRate, const std::function<bool()>& shouldStop)
    {
        std::vector<double> steps;
        const auto numChannels = std::min (audio.getNumChannels(), 2);

        if (numChannels == 0 || sampleRate <= 0.0)
            return steps;

        std::array<KFilter, 2> filters;

        for (auto& filter : filters)
            filter.prepare (sampleRate);

        const auto stepLength = std::max (1, (int) std::round (sampleRate * stepSeconds));
        const auto length = audio.getNumSamples();

        for (int start = 0; start + stepLength <= length; start += stepLength)
        {
            if (shouldStop != nullptr && shouldStop())
                break;

            auto sum = 0.0;

            for (int side = 0; side < 2; ++side)
            {
                const auto* data = audio.getReadPointer (std::min (side, numChannels - 1));
                auto& filter = filters[(size_t) side];

                for (int i = start; i < start + stepLength; ++i)
                {
                    const auto y = (double) filter.process (data[i]);
                    sum += y * y;
                }
            }

            steps.push_back (sum / stepLength);
        }

        return steps;
    }

    void Meter::prepare (double sampleRate)
    {
        for (auto& filter : filters)
            filter.prepare (sampleRate);

        stepLength = std::max (1, (int) std::round (sampleRate * stepSeconds));
        sum = 0.0;
        counted = 0;
    }

    void Meter::process (const juce::AudioBuffer<float>& buffer, int numSamples)
    {
        const auto numChannels = std::min (buffer.getNumChannels(), 2);

        if (numChannels == 0)
            return;

        const auto* left = buffer.getReadPointer (0);
        const auto* right = buffer.getReadPointer (numChannels - 1);

        for (int i = 0; i < numSamples; ++i)
        {
            const auto l = (double) filters[0].process (left[i]);
            const auto r = (double) filters[1].process (right[i]);
            sum += l * l + r * r;

            if (++counted >= stepLength)
            {
                // Se la finestra non li prende (è piena), il pezzo si perde: non è grave per una media
                if (fifo.getFreeSpace() > 0)
                {
                    const auto scope = fifo.write (1);
                    steps[(size_t) (scope.blockSize1 > 0 ? scope.startIndex1 : scope.startIndex2)] = sum / stepLength;
                }

                sum = 0.0;
                counted = 0;
            }
        }
    }

    void Meter::takeSteps (std::vector<double>& into)
    {
        const auto scope = fifo.read (fifo.getNumReady());

        for (int i = 0; i < scope.blockSize1; ++i)
            into.push_back (steps[(size_t) (scope.startIndex1 + i)]);

        for (int i = 0; i < scope.blockSize2; ++i)
            into.push_back (steps[(size_t) (scope.startIndex2 + i)]);
    }
}
