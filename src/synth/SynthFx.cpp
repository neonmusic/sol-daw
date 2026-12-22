#include "SynthFx.h"

namespace
{
    constexpr double twoPi = juce::MathConstants<double>::twoPi;
    constexpr double maxDelaySeconds = 2.9;

    // Le lunghezze delle otto linee dello SPACE (millesimi di secondo, tutte diverse: le code non si ripetono uguali)
    constexpr std::array<std::array<double, 8>, 3> spaceLengths { {
        { 7.3, 9.1, 11.3, 12.7, 14.9, 16.1, 18.7, 21.1 },    // Room
        { 19.1, 23.3, 27.7, 31.3, 35.9, 38.3, 41.9, 45.7 },  // Plate
        { 31.7, 37.1, 41.9, 47.3, 53.9, 59.1, 66.7, 73.1 },  // Hall
    } };
    constexpr std::array<double, 8> diffuserMilliseconds { 1.3, 2.3, 3.7, 5.3, 1.7, 2.9, 4.1, 5.9 };
    constexpr std::array<double, 8> wobbleHz { 0.53, 0.61, 0.71, 0.79, 0.89, 0.97, 1.07, 1.13 };
    constexpr std::array<double, 3> predelayMilliseconds { 4.0, 8.0, 22.0 };

    // Ogni linea finisce un po' in tutte le altre (Hadamard, lo stesso volume)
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

    float onePole (double hz, double rate)
    {
        return (float) (1.0 - std::exp (-twoPi * std::min (hz, rate * 0.45) / rate));
    }
}

//==============================================================================

double SynthFxSettings::delaySeconds() const
{
    const auto seconds = delaySync ? delayBeats * 60.0 / std::max (20.0, bpm) : delayMs / 1000.0;
    return juce::jlimit (0.005, maxDelaySeconds, seconds);
}

double SynthFxSettings::reverbSeconds (int type, float size)
{
    const auto s = (double) juce::jlimit (0.0f, 1.0f, size);

    switch (type)
    {
        case 0:  return 0.25 * std::pow (2.0 / 0.25, s);
        case 1:  return 0.6 * std::pow (5.0 / 0.6, s);
        default: return 1.2 * std::pow (10.0 / 1.2, s);
    }
}

double SynthFxSettings::tailSeconds() const
{
    auto tail = 0.0;

    if (chorus)
        tail = 0.05;

    if (delay)
        tail = std::max (tail, std::min (20.0, delaySeconds() * std::log (0.001) / std::log (juce::jlimit (0.01, 0.95, (double) feedback))));

    if (space)
        tail = std::max (tail, reverbSeconds (spaceType, spaceSize) * 1.2 + 0.1);

    return tail;
}

const std::vector<SynthFx::Division>& SynthFx::delayDivisions()
{
    static const std::vector<Division> divisions { { "1/2", 2.0 }, { "1/4.", 1.5 }, { "1/4", 1.0 }, { "1/4T", 2.0 / 3.0 },
                                                   { "1/8.", 0.75 }, { "1/8", 0.5 }, { "1/8T", 1.0 / 3.0 }, { "1/16", 0.25 },
                                                   { "1/16T", 1.0 / 6.0 } };
    return divisions;
}

//==============================================================================

void SynthFx::prepare (double sampleRate)
{
    rate = sampleRate > 0.0 ? sampleRate : 44100.0;

    chorusLeft.allocate ((int) (0.04 * rate));
    chorusRight.allocate ((int) (0.04 * rate));
    delayLeft.allocate ((int) ((maxDelaySeconds + 0.05) * rate));
    delayRight.allocate ((int) ((maxDelaySeconds + 0.05) * rate));

    for (auto& line : lines)
        line.allocate ((int) (0.115 * rate));

    for (size_t i = 0; i < diffusers.size(); ++i)
    {
        diffusers[i].length = std::max (1, (int) (diffuserMilliseconds[i] * 0.001 * rate));
        diffusers[i].delay.allocate (diffusers[i].length + 2);
    }

    predelayLeft.allocate ((int) (0.03 * rate));
    predelayRight.allocate ((int) (0.03 * rate));

    chorusWasOn = delayWasOn = spaceWasOn = false;
    spaceType = -1;
    delayNow = -1.0f;
}

float SynthFx::noise()
{
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return (float) seed / 2147483648.0f - 1.0f;
}

void SynthFx::process (juce::AudioBuffer<float>& buffer, const SynthFxSettings& s)
{
    if (rate <= 0.0 || ! s.anyOn())
    {
        chorusWasOn = delayWasOn = spaceWasOn = false;
        return;
    }

    auto* left = buffer.getWritePointer (0);
    auto* right = buffer.getWritePointer (buffer.getNumChannels() > 1 ? 1 : 0);
    const auto n = buffer.getNumSamples();

    if (s.tape && s.age > 0.0f)
        processAge (left, right, n, s.age);

    if (s.chorus)
        processChorus (left, right, n, s);

    chorusWasOn = s.chorus;

    if (s.delay)
        processDelay (left, right, n, s);

    delayWasOn = s.delay;

    if (s.space)
        processSpace (left, right, n, s);

    spaceWasOn = s.space;
}

// Age: il nastro vecchio. Un po' saturo, più scuro, il fruscio che segue il suono (nel silenzio tace), ogni tanto un calo
void SynthFx::processAge (float* left, float* right, int n, float age)
{
    const auto lowpass = onePole (20000.0 * std::pow (2.0, -2.6 * age), rate);
    const auto drive = 1.0f + age * 1.5f;
    const auto release = (float) std::exp (-1.0 / (0.3 * rate));
    const auto dropChance = std::max (0.0f, age - 0.4f) * 0.6f;

    for (int i = 0; i < n; ++i)
    {
        // Il calo: ogni tanto (più spesso con più Age) il nastro si stacca un attimo dalla testina
        if (--dropCountdown <= 0)
        {
            dropCountdown = (int) (rate * (0.15 + 0.45 * (noise() * 0.5f + 0.5f)));
            dropTarget = noise() * 0.5f + 0.5f < dropChance ? 0.5f + 0.35f * (noise() * 0.5f + 0.5f) : 1.0f;
        }

        dropNow += (dropTarget - dropNow) * 0.002f;
        ageFollower = std::max (std::max (std::abs (left[i]), std::abs (right[i])), ageFollower * release);

        for (size_t c = 0; c < 2; ++c)
        {
            auto& sample = c == 0 ? left[i] : right[i];
            auto x = std::tanh (sample * drive) / drive;
            ageLow[c * 2] += lowpass * (x - ageLow[c * 2]);
            ageLow[c * 2 + 1] += lowpass * (ageLow[c * 2] - ageLow[c * 2 + 1]);
            sample = (ageLow[c * 2 + 1] + noise() * ageFollower * age * 0.04f) * dropNow;
        }
    }
}

// Il chorus: il suono e una sua copia appena ritardata, con il ritardo che va su e giù (a sinistra al contrario che a
// destra: si apre). I e II lenti, I+II veloce e leggero, WIDE più lungo e largo
void SynthFx::processChorus (float* left, float* right, int n, const SynthFxSettings& s)
{
    if (! chorusWasOn)
    {
        chorusLeft.clear();
        chorusRight.clear();
    }

    static constexpr std::array<double, 4> baseMs { 7.0, 6.0, 5.0, 14.0 }, depthMs { 2.0, 3.2, 0.9, 3.0 }, rateScale { 1.0, 1.6, 1.0, 0.8 };
    const auto mode = (size_t) juce::jlimit (0, 3, s.chorusMode);
    const auto base = baseMs[mode] * 0.001 * rate;
    const auto depth = depthMs[mode] * 0.001 * rate * s.chorusDepth;
    const auto step = (double) s.chorusRate * rateScale[mode] / rate;
    const auto damp = onePole (8500.0, rate);
    const auto dry = 1.0f - 0.4f * s.chorusMix, wet = 0.8f * s.chorusMix;

    auto triangle = [] (double p) { return (float) (p < 0.5 ? 4.0 * p - 1.0 : 3.0 - 4.0 * p); };

    for (int i = 0; i < n; ++i)
    {
        chorusPhase += step;
        chorusPhase -= std::floor (chorusPhase);
        chorusPhase2 += step * 5.7;
        chorusPhase2 -= std::floor (chorusPhase2);

        float l = 0.0f, r = 0.0f;

        switch (mode)
        {
            case 0:
            case 1:  l = triangle (chorusPhase); r = -l; break;
            case 2:  l = 0.6f * triangle (chorusPhase) + 0.4f * (float) std::sin (twoPi * chorusPhase2); r = -l; break;
            default: l = (float) std::sin (twoPi * chorusPhase); r = (float) std::cos (twoPi * chorusPhase); break;
        }

        chorusLeft.push (left[i]);
        chorusRight.push (right[i]);
        chorusDamp[0] += damp * (chorusLeft.cubic ((float) (base + depth * l)) - chorusDamp[0]);
        chorusDamp[1] += damp * (chorusRight.cubic ((float) (base + depth * r)) - chorusDamp[1]);
        left[i] = left[i] * dry + chorusDamp[0] * wet;
        right[i] = right[i] * dry + chorusDamp[1] * wet;
    }
}

// Il delay: le ripetizioni, sempre più piano e (con Tone basso) più scure. Ping-pong: la prima a sinistra, poi a
// destra, poi ancora a sinistra. Cambiando il tempo scivola, come un nastro (niente scatti)
void SynthFx::processDelay (float* left, float* right, int n, const SynthFxSettings& s)
{
    if (! delayWasOn)
    {
        delayLeft.clear();
        delayRight.clear();
        delayDamp = {};
    }

    const auto target = (float) juce::jlimit (2.0, (double) delayLeft.mask - 4.0, s.delaySeconds() * rate);

    if (delayNow < 0.0f || ! delayWasOn)
        delayNow = target;

    const auto damp = onePole (600.0 * std::pow (2.0, 4.5 * s.tone), rate);
    const auto feedback = juce::jlimit (0.0f, 0.95f, s.feedback);

    for (int i = 0; i < n; ++i)
    {
        delayNow += (target - delayNow) * 0.0008f;
        const auto l = delayLeft.cubic (delayNow), r = delayRight.cubic (delayNow);
        delayDamp[0] += damp * (l - delayDamp[0]);
        delayDamp[1] += damp * (r - delayDamp[1]);

        if (s.pingPong)
        {
            delayLeft.push ((left[i] + right[i]) * 0.5f + feedback * delayDamp[1]);
            delayRight.push (feedback * delayDamp[0]);
        }
        else
        {
            delayLeft.push (left[i] + feedback * delayDamp[0]);
            delayRight.push (right[i] + feedback * delayDamp[1]);
        }

        left[i] += l * s.delayMix;
        right[i] += r * s.delayMix;
    }
}

// Lo SPACE: otto linee che si passano il suono, con le code che si muovono appena (niente metallo). Room piccola e
// scura, Plate brillante, Hall grande con il suo predelay. Damp scurisce la coda
void SynthFx::processSpace (float* left, float* right, int n, const SynthFxSettings& s)
{
    const auto type = juce::jlimit (0, 2, s.spaceType);

    if (! spaceWasOn || type != spaceType)
    {
        for (auto& line : lines)
            line.clear();

        for (auto& diffuser : diffusers)
            diffuser.delay.clear();

        predelayLeft.clear();
        predelayRight.clear();
        lineDamp = {};
    }

    if (type != spaceType || ! juce::exactlyEqual (s.spaceSize, spaceSize) || ! juce::exactlyEqual (s.spaceDamp, spaceDamp))
    {
        spaceType = type;
        spaceSize = s.spaceSize;
        spaceDamp = s.spaceDamp;
        const auto size = juce::jlimit (0.0f, 1.0f, spaceSize);
        const auto scale = type == 0 ? 0.8 + 0.8 * size : type == 1 ? 0.9 + 0.3 * size : 0.9 + 0.5 * size;
        const auto seconds = SynthFxSettings::reverbSeconds (type, size);

        for (size_t k = 0; k < (size_t) numLines; ++k)
        {
            lineLength[k] = (float) (spaceLengths[(size_t) type][k] * 0.001 * scale * rate);
            lineFeedback[k] = (float) std::pow (10.0, -3.0 * lineLength[k] / (seconds * rate));
        }

        const auto bright = type == 1 ? 1.6 : type == 0 ? 0.8 : 1.0;
        spaceDampCoefficient = onePole (16000.0 * bright * std::pow (2.0, -3.7 * spaceDamp), rate);
        predelay = std::max (1, (int) (predelayMilliseconds[(size_t) type] * 0.001 * rate));

        for (auto& diffuser : diffusers)
            diffuser.gain = type == 1 ? 0.7f : 0.6f;
    }

    const auto wobbleDepth = 0.0003 * rate;
    const auto dry = 1.0f - 0.5f * s.spaceMix, wet = s.spaceMix;
    std::array<float, numLines> v {};
    std::array<double, numLines> wobble {};

    for (int i = 0; i < n; ++i)
    {
        if ((i & 15) == 0)
            for (size_t k = 0; k < (size_t) numLines; ++k)
            {
                wobblePhase[k] += twoPi * wobbleHz[k] * 16.0 / rate;

                if (wobblePhase[k] > twoPi)
                    wobblePhase[k] -= twoPi;

                wobble[k] = wobbleDepth * (1.0 + std::sin (wobblePhase[k]));
            }

        // Il predelay, poi i passa-tutto che sciolgono il suono (quattro per lato)
        predelayLeft.push (left[i]);
        predelayRight.push (right[i]);
        auto inLeft = predelayLeft.at (predelay), inRight = predelayRight.at (predelay);

        for (size_t d = 0; d < 4; ++d)
        {
            inLeft = diffusers[d].process (inLeft);
            inRight = diffusers[d + 4].process (inRight);
        }

        for (size_t k = 0; k < (size_t) numLines; ++k)
        {
            const auto out = lines[k].linear ((float) (lineLength[k] + wobble[k]));
            lineDamp[k] += spaceDampCoefficient * (out - lineDamp[k]);
            v[k] = lineDamp[k] * lineFeedback[k];
        }

        const auto outLeft = (lineDamp[0] + lineDamp[2] + lineDamp[4] + lineDamp[6]) * 0.6f;
        const auto outRight = (lineDamp[1] + lineDamp[3] + lineDamp[5] + lineDamp[7]) * 0.6f;
        mix (v);

        for (size_t k = 0; k < (size_t) numLines; ++k)
            lines[k].push (v[k] + ((k & 1) == 0 ? inLeft : inRight) * ((k & 2) == 0 ? 0.6f : -0.6f));

        left[i] = left[i] * dry + outLeft * wet;
        right[i] = right[i] * dry + outRight * wet;
    }
}
