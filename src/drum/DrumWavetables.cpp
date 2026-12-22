#include "DrumWavetables.h"

#include <atomic>
#include <cmath>
#include <vector>

namespace DrumWavetables
{
    namespace
    {
        constexpr int maxHarmonics = 256;
        constexpr double pi = juce::MathConstants<double>::pi;

        std::vector<float>& data()
        {
            static std::vector<float> values;
            return values;
        }

        std::atomic<bool> ready { false };

        size_t indexOf (int table, int frame, int level)
        {
            return ((size_t) ((table * numFrames + frame) * numLevels + level)) * (size_t) frameSize;
        }

        // Una armonica di una forma: quanto forte, e se parte come coseno (le onde a impulso) o come seno
        struct Partial
        {
            double amount = 0.0;
            bool cosine = false;
        };

        bool isSquare (int h)
        {
            const auto root = juce::roundToInt (std::sqrt ((double) h));
            return root * root == h;
        }

        // Le vocali, come due picchi fra le armoniche (a, e, i, o, u): la posizione passa dall'una all'altra
        double vowel (int h, double f)
        {
            static const double peaks[5][2] { { 6.0, 9.0 }, { 4.0, 15.0 }, { 2.0, 20.0 }, { 4.0, 7.0 }, { 3.0, 6.0 } };
            const auto where = f * 4.0;
            const auto from = std::min (3, (int) where);
            const auto t = where - from;
            const auto first = peaks[from][0] + (peaks[from + 1][0] - peaks[from][0]) * t;
            const auto second = peaks[from][1] + (peaks[from + 1][1] - peaks[from][1]) * t;
            return (std::exp (-std::pow (h - first, 2.0) / 8.0) + 0.7 * std::exp (-std::pow (h - second, 2.0) / 12.0) + 0.08) / std::sqrt ((double) h);
        }

        // Le 8 tabelle, armonica per armonica; f va da 0 (la prima forma) a 1 (l'ultima)
        Partial partial (int table, int h, double f)
        {
            switch (table)
            {
                case 0: // Analog: dalla sinusoide al dente di sega
                    return { h == 1 ? 1.0 : f / h };

                case 1: // Pulse: l'onda quadra che si stringe
                {
                    const auto duty = 0.5 - 0.45 * f;
                    return { 2.0 / (pi * h) * std::sin (pi * h * duty), true };
                }

                case 2: // Vocal: a, e, i, o, u
                    return { vowel (h, f) };

                case 3: // Metal: poche armoniche lontane, che si allontanano ancora
                {
                    static const double ratios[] { 1.0, 2.76, 5.4, 8.93, 13.34, 18.64 };
                    auto amount = 0.0;

                    for (int i = 0; i < 6; ++i)
                        if (juce::roundToInt (ratios[i] * (1.0 + 1.5 * f)) == h)
                            amount += 1.0 / std::pow (i + 1.0, 0.7);

                    return { amount };
                }

                case 4: // Bell: le parti di una campana, sempre più chiare
                {
                    static const int partials[] { 1, 2, 3, 4, 6, 8, 11 };
                    static const double weights[] { 1.0, 0.5, 0.6, 0.8, 0.4, 0.3, 0.2 };

                    for (int i = 0; i < 7; ++i)
                        if (partials[i] == h)
                            return { weights[i] * (h > 3 ? 0.2 + 1.5 * f : 1.0) * (i % 2 == 0 ? 1.0 : -1.0) };

                    return {};
                }

                case 5: // Digital: armoniche a salti, dure
                {
                    const auto step = 2 + juce::roundToInt (6.0 * f);
                    return { (h - 1) % step == 0 ? 1.0 / std::sqrt ((double) h) : 0.0 };
                }

                case 6: // Glass: solo le armoniche quadrate (1, 4, 9, 16...), cristalline
                    return { isSquare (h) ? 1.0 / std::pow ((double) h, 0.5 - 0.4 * f) : 0.0 };

                case 7: // Grit: dispari che si fanno sentire, e un ronzio
                default:
                    return { (h % 2 == 1 ? std::pow (1.0 / h, 2.0 - 1.6 * f) : 0.0) + (h % 13 == 0 ? 0.25 * f : 0.0) };
            }
        }
    }

    const juce::StringArray& names()
    {
        static const juce::StringArray list { "Analog", "Pulse", "Vocal", "Metal", "Bell", "Digital", "Glass", "Grit" };
        return list;
    }

    void prepare()
    {
        if (ready.load())
            return;

        auto& values = data();
        values.assign ((size_t) (numTables * numFrames * numLevels * frameSize), 0.0f);

        // Un giro di seno, letto a salti di h per l'armonica h
        std::vector<double> sine ((size_t) frameSize);

        for (int n = 0; n < frameSize; ++n)
            sine[(size_t) n] = std::sin (2.0 * pi * n / frameSize);

        std::vector<double> sum ((size_t) frameSize);

        for (int table = 0; table < numTables; ++table)
        {
            for (int frame = 0; frame < numFrames; ++frame)
            {
                const auto f = (double) frame / (numFrames - 1);
                std::fill (sum.begin(), sum.end(), 0.0);

                // Le armoniche si aggiungono in ordine: a 1, 2, 4... 256 la forma diventa una versione con quelle
                for (int h = 1; h <= maxHarmonics; ++h)
                {
                    if (const auto p = partial (table, h, f); std::abs (p.amount) > 1.0e-9)
                    {
                        const auto offset = p.cosine ? frameSize / 4 : 0;

                        for (int n = 0; n < frameSize; ++n)
                            sum[(size_t) n] += p.amount * sine[(size_t) ((h * n + offset) % frameSize)];
                    }

                    if ((h & (h - 1)) == 0) // una potenza di due
                    {
                        const auto level = numLevels - 1 - juce::roundToInt (std::log2 ((double) h));
                        auto* out = values.data() + indexOf (table, frame, level);

                        for (int n = 0; n < frameSize; ++n)
                            out[n] = (float) sum[(size_t) n];
                    }
                }

                // Tutte le versioni della forma con lo stesso volume: quello che porta la più ricca a 1
                const auto* full = values.data() + indexOf (table, frame, 0);
                auto peak = 0.0f;

                for (int n = 0; n < frameSize; ++n)
                    peak = std::max (peak, std::abs (full[n]));

                const auto scale = peak > 1.0e-6f ? 1.0f / peak : 1.0f;

                for (int level = 0; level < numLevels; ++level)
                {
                    auto* out = values.data() + indexOf (table, frame, level);

                    for (int n = 0; n < frameSize; ++n)
                        out[n] *= scale;
                }
            }
        }

        ready.store (true);
    }

    namespace
    {
        float read (const float* frame, double phase)
        {
            const auto position = (phase - std::floor (phase)) * frameSize;
            const auto index = (int) position;
            const auto t = (float) (position - index);
            const auto a = frame[index % frameSize], b = frame[(index + 1) % frameSize];
            return a + (b - a) * t;
        }
    }

    float sample (int table, float position, double phase, double frequency, double sampleRate)
    {
        if (! ready.load (std::memory_order_acquire))
            return 0.0f;

        table = juce::jlimit (0, numTables - 1, table);

        // La versione con più armoniche che stanno sotto metà della frequenza di campionamento
        const auto allowed = 0.45 * sampleRate / std::max (1.0, std::abs (frequency));
        const auto level = allowed >= maxHarmonics ? 0 : juce::jlimit (0, numLevels - 1, (int) std::ceil (std::log2 (maxHarmonics / std::max (1.0, allowed))));

        const auto where = juce::jlimit (0.0f, 1.0f, position) * (numFrames - 1);
        const auto first = std::min (numFrames - 2, (int) where);
        const auto t = where - (float) first;
        const auto& values = data();
        const auto a = read (values.data() + indexOf (table, first, level), phase);
        const auto b = read (values.data() + indexOf (table, first + 1, level), phase);
        return a + (b - a) * t;
    }

    void frameAt (int table, float position, float* out)
    {
        prepare();
        table = juce::jlimit (0, numTables - 1, table);
        const auto where = juce::jlimit (0.0f, 1.0f, position) * (numFrames - 1);
        const auto first = std::min (numFrames - 2, (int) where);
        const auto t = where - (float) first;
        const auto* a = data().data() + indexOf (table, first, 0);
        const auto* b = data().data() + indexOf (table, first + 1, 0);

        for (int n = 0; n < frameSize; ++n)
            out[n] = a[n] + (b[n] - a[n]) * t;
    }
}
