#include "DrumSpace.h"

namespace
{
    constexpr double twoPi = juce::MathConstants<double>::twoPi;
    constexpr float echoFeedback = 0.45f;

    // Le lunghezze delle otto linee (millesimi di secondo, tutte diverse fra loro: le code non si ripetono uguali)
    constexpr std::array<double, 8> roomLengths { 7.3, 9.1, 11.3, 12.7, 14.9, 16.1, 18.7, 21.1 };
    constexpr std::array<double, 8> plateLengths { 19.1, 23.3, 27.7, 31.3, 35.9, 38.3, 41.9, 45.7 };
    constexpr std::array<double, 4> diffuserMilliseconds { 1.3, 2.3, 3.7, 5.3 };
    constexpr std::array<double, 8> wobbleHz { 0.53, 0.61, 0.71, 0.79, 0.89, 0.97, 1.07, 1.13 };

    // La rete: ogni linea finisce un po' in tutte le altre (Hadamard, lo stesso volume)
    void mix (std::array<float, 8>& v)
    {
        for (size_t step = 1; step < 8; step *= 2)
            for (size_t i = 0; i < 8; i += step * 2)
                for (size_t j = i; j < i + step; ++j)
                {
                    const auto a = v[j], b = v[j + step];
                    v[j] = a + b;
                    v[j + step] = a - b;
                }

        for (auto& value : v)
            value *= 0.35355339f; // 1 / radice di 8
    }
}

double DrumSpace::reverbSeconds (Kind kind, float size)
{
    const auto s = (double) juce::jlimit (0.0f, 1.0f, size);
    return kind == Kind::plate ? 0.4 * std::pow (5.0 / 0.4, s) : 0.15 * std::pow (2.0 / 0.15, s);
}

double DrumSpace::echoSeconds (float size)
{
    return 0.04 * std::pow (0.5 / 0.04, (double) juce::jlimit (0.0f, 1.0f, size));
}

double DrumSpace::tailSeconds (Kind kind, float size)
{
    switch (kind)
    {
        case Kind::room:
        case Kind::plate: return reverbSeconds (kind, size) * 1.1 + 0.1;
        case Kind::echo:  return echoSeconds (size) * std::log (0.001) / std::log ((double) echoFeedback) + 0.1;
        case Kind::off:   break;
    }

    return 0.0;
}

void DrumSpace::prepare (double sampleRate)
{
    rate = sampleRate > 0.0 ? sampleRate : 44100.0;
    lineSize = (int) std::ceil (0.062 * rate) + 4;
    lines.assign ((size_t) (numLines * lineSize), 0.0f);

    for (size_t i = 0; i < diffuserLengths.size(); ++i)
        diffuserLengths[i] = std::max (1, (int) (diffuserMilliseconds[i] * 0.001 * rate));

    diffuserSize = diffuserLengths.back() + 1;
    diffusers.assign ((size_t) (4 * diffuserSize), 0.0f);

    echoSize = (int) std::ceil (0.51 * rate) + 4;
    echoLeft.assign ((size_t) echoSize, 0.0f);
    echoRight.assign ((size_t) echoSize, 0.0f);
    wobbleDepth = 0.0003 * rate;

    kind = Kind::off;
    size = -1.0f;
    clear();
}

void DrumSpace::clear()
{
    std::fill (lines.begin(), lines.end(), 0.0f);
    std::fill (diffusers.begin(), diffusers.end(), 0.0f);
    std::fill (echoLeft.begin(), echoLeft.end(), 0.0f);
    std::fill (echoRight.begin(), echoRight.end(), 0.0f);
    damping = {};
    echoDampLeft = echoDampRight = 0.0f;
    awake = false;
    quietSamples = 0;
}

void DrumSpace::configure (Kind newKind, float newSize)
{
    if (! isPrepared())
        return;

    if (newKind != kind)
    {
        clear();
        kind = newKind;
        size = -1.0f;
    }

    if (std::abs (newSize - size) > 1.0e-6f)
    {
        size = newSize;
        update();
    }
}

void DrumSpace::update()
{
    tailSamples = (juce::int64) (tailSeconds (kind, size) * rate);

    if (kind == Kind::echo)
    {
        echoDelay = juce::jlimit (1.0, (double) echoSize - 2.0, echoSeconds (size) * rate);
        dampCoefficient = (float) (1.0 - std::exp (-twoPi * 3500.0 / rate));
        return;
    }

    // La stanza è più piccola e più scura; la piastra più lunga e brillante
    const auto plate = kind == Kind::plate;
    const auto scale = plate ? 0.9 + 0.3 * size : 0.8 + 0.8 * size;
    const auto seconds = reverbSeconds (kind, size);

    for (size_t i = 0; i < (size_t) numLines; ++i)
    {
        lengths[i] = (plate ? plateLengths[i] : roomLengths[i]) * 0.001 * scale * rate;
        feedback[i] = (float) std::pow (10.0, -3.0 * lengths[i] / (seconds * rate));
    }

    dampCoefficient = (float) (1.0 - std::exp (-twoPi * (plate ? 8500.0 : 4500.0) / rate));
}

float DrumSpace::readLine (int line, double delay) const
{
    auto position = (double) writeIndex - delay;

    while (position < 0.0)
        position += lineSize;

    const auto index = (int) position;
    const auto fraction = (float) (position - index);
    const auto* data = lines.data() + (size_t) line * (size_t) lineSize;
    const auto a = data[index % lineSize], b = data[(index + 1) % lineSize];
    return a + (b - a) * fraction;
}

void DrumSpace::process (const float* inLeft, const float* inRight, float* left, float* right, int numSamples, bool hasInput)
{
    if (! isPrepared() || kind == Kind::off)
        return;

    if (hasInput)
    {
        awake = true;
        quietSamples = 0;
    }
    else if (! awake)
    {
        return;
    }

    if (kind == Kind::echo)
    {
        // Il colpo va a sinistra, poi rimbalza a destra, poi ancora a sinistra... sempre più piano e più scuro
        const auto delay = (int) echoDelay;

        for (int i = 0; i < numSamples; ++i)
        {
            const auto read = (echoIndex - delay + echoSize) % echoSize;
            const auto outLeft = echoLeft[(size_t) read], outRight = echoRight[(size_t) read];
            echoDampLeft += dampCoefficient * (outLeft - echoDampLeft);
            echoDampRight += dampCoefficient * (outRight - echoDampRight);
            echoLeft[(size_t) echoIndex] = (inLeft[i] + inRight[i]) * 0.5f + echoFeedback * echoDampRight;
            echoRight[(size_t) echoIndex] = echoFeedback * echoDampLeft;
            left[i] += outLeft;
            right[i] += outRight;
            echoIndex = (echoIndex + 1) % echoSize;
        }
    }
    else
    {
        const auto plate = kind == Kind::plate;
        const auto diffusion = plate ? 0.7f : 0.6f;
        std::array<double, numLines> wobble {};
        std::array<float, numLines> v {};

        for (int i = 0; i < numSamples; ++i)
        {
            // Le code si muovono appena (ogni 16 campioni): niente risonanze ferme, niente metallo
            if ((i & 15) == 0)
                for (size_t k = 0; k < (size_t) numLines; ++k)
                {
                    wobblePhase[k] += twoPi * wobbleHz[k] * 16.0 / rate;

                    if (wobblePhase[k] > twoPi)
                        wobblePhase[k] -= twoPi;

                    wobble[k] = wobbleDepth * (1.0 + std::sin (wobblePhase[k]));
                }

            // L'ingresso si scioglie nei quattro passa-tutto
            auto x = (inLeft[i] + inRight[i]) * 0.5f;

            for (size_t d = 0; d < diffuserLengths.size(); ++d)
            {
                auto& slot = diffusers[d * (size_t) diffuserSize + (size_t) diffuserIndex[d]];
                const auto delayed = slot;
                const auto w = x + diffusion * delayed;
                x = delayed - diffusion * w;
                slot = w;
                diffuserIndex[d] = (diffuserIndex[d] + 1) % diffuserLengths[d];
            }

            for (int k = 0; k < numLines; ++k)
            {
                const auto out = readLine (k, lengths[(size_t) k] + wobble[(size_t) k]);
                damping[(size_t) k] += dampCoefficient * (out - damping[(size_t) k]);
                v[(size_t) k] = damping[(size_t) k] * feedback[(size_t) k];
            }

            left[i] += (damping[0] + damping[2] + damping[4] + damping[6]) * 0.6f;
            right[i] += (damping[1] + damping[3] + damping[5] + damping[7]) * 0.6f;

            mix (v);

            for (int k = 0; k < numLines; ++k)
                lines[(size_t) k * (size_t) lineSize + (size_t) writeIndex] = v[(size_t) k] + x * ((k & 1) == 0 ? 0.6f : -0.6f);

            writeIndex = (writeIndex + 1) % lineSize;
        }
    }

    if (! hasInput)
    {
        quietSamples += numSamples;

        // La coda è finita: si addormenta, pulito
        if (quietSamples > tailSamples)
            clear();
    }
}
