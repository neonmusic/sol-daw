#include "PadWavetables.h"

#include <atomic>
#include <mutex>
#include <cmath>
#include <vector>

namespace PadWavetables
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

        double bump (double h, double centre, double width)
        {
            return std::exp (-std::pow (h - centre, 2.0) / (2.0 * width * width));
        }

        // Le vocali come picchi fra le armoniche (per una nota di un Do basso): oo, ah, ee
        double choir (int h, double f, double darkness)
        {
            static const double formants[3][2] { { 2.3, 6.7 }, { 5.6, 8.4 }, { 2.1, 17.6 } };
            const auto where = f * 2.0;
            const auto from = std::min (1, (int) where);
            const auto t = where - from;
            const auto first = formants[from][0] + (formants[from + 1][0] - formants[from][0]) * t;
            const auto second = formants[from][1] + (formants[from + 1][1] - formants[from][1]) * t;
            const auto body = bump (h, first, 1.2) + 0.7 * bump (h, second, 1.6) + 0.3 / std::pow ((double) h, 1.2);
            return body * std::exp (-h / darkness);
        }

        // Un numero a caso, sempre lo stesso per la stessa armonica e lo stesso seme
        double fixedRandom (int h, int seed)
        {
            auto x = (juce::uint32) h * 747796405u + (juce::uint32) seed * 2891336453u;
            x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16;
            return (x & 0xffffff) / (double) 0xffffff;
        }

        // Le 12 tabelle, armonica per armonica (quanto forte; negativo = rovesciata); f va da 0 (la prima forma) a 1
        double partial (int table, int h, double f)
        {
            const auto hd = (double) h;

            switch (table)
            {
                case 0: // Ghosts: un picco che sale fra le armoniche, come una voce lontana che apre la bocca
                    return bump (hd, 2.0 + 14.0 * f, 1.5 + 2.0 * f) / std::pow (hd, 0.7) + (h == 1 ? 0.6 : 0.25 / std::pow (hd, 1.5));

                case 1: // Abyss: dispari e scure, si aprono appena
                    return (h % 2 == 1 ? 1.0 : 0.15) / std::pow (hd, 2.2 - 1.0 * f) * std::exp (-hd / (3.0 + 30.0 * f));

                case 2: // Glass Choir: oo, ah, ee, con un filo di vetro in alto
                    return choir (h, f, 40.0) + (h >= 24 && h <= 32 ? 0.08 * f : 0.0);

                case 3: // Cold Organ: i registri di un organo che si aprono
                {
                    static const int bars[] { 1, 2, 3, 4, 6, 8, 10, 12, 16 };
                    static const double closed[] { 1.0, 0.6, 0.0, 0.3, 0.0, 0.0, 0.0, 0.0, 0.0 };
                    static const double open[] { 0.8, 0.8, 0.6, 0.6, 0.4, 0.5, 0.3, 0.2, 0.3 };

                    for (int i = 0; i < 9; ++i)
                        if (bars[i] == h)
                            return closed[i] + (open[i] - closed[i]) * f;

                    return 0.0;
                }

                case 4: // Dead Signal: due spettri a caso, uno sfuma nell'altro
                {
                    if (h > 64)
                        return 0.0;

                    const auto a = std::pow (fixedRandom (h, 1), 3.0), b = std::pow (fixedRandom (h, 2), 3.0);
                    return (a + (b - a) * f) / std::pow (hd, 0.8);
                }

                case 5: // Ash Bells: grappoli di armoniche lontane che crescono
                {
                    auto amount = h == 1 ? 1.0 : 0.0;

                    for (const auto centre : { 5.0, 9.0, 14.0, 20.0 })
                        amount += (0.15 + 0.6 * f) * bump (hd, centre, 0.6) / std::sqrt (centre);

                    return amount;
                }

                case 6: // Drowned Choir: il coro sott'acqua
                    return choir (h, f, 4.0 + 8.0 * f);

                case 7: // Iron Lung: l'impulso che si stringe, il respiro di una macchina
                {
                    const auto duty = 0.5 - 0.45 * f;
                    return 2.0 / (pi * hd) * std::sin (pi * hd * duty);
                }

                case 8: // Night Ferry: dalla sinusoide al dente di sega, piano piano
                    return 1.0 / hd / (1.0 + std::exp ((hd - (1.0 + 60.0 * f)) / 2.0));

                case 9: // Sea of Glass: le armoniche pari che luccicano
                    return (h == 1 ? 1.0 : (h % 2 == 0 ? 0.7 : 0.15)) / std::pow (hd, 1.3 - 0.6 * f);

                case 10: // Static Saints: tante armoniche con un buco che scorre (come un phaser)
                    return 1.0 / std::pow (hd, 0.9) * (0.5 + 0.5 * std::cos (2.0 * pi * hd * (0.05 + 0.25 * f)));

                case 11: // Void Strings: il dente di sega degli archi, con le valli che si muovono
                default:
                    return 1.0 / hd * (0.35 + 0.65 * std::abs (std::cos (pi * hd / (3.0 + 9.0 * f))));
            }
        }

        float read (const float* frame, double phase)
        {
            const auto position = (phase - std::floor (phase)) * frameSize;
            const auto index = (int) position;
            const auto t = (float) (position - index);
            const auto a = frame[index & (frameSize - 1)], b = frame[(index + 1) & (frameSize - 1)];
            return a + (b - a) * t;
        }
    }

    const juce::StringArray& names()
    {
        static const juce::StringArray list { "Ghosts", "Abyss", "Glass Choir", "Cold Organ", "Dead Signal", "Ash Bells",
                                              "Drowned Choir", "Iron Lung", "Night Ferry", "Sea of Glass", "Static Saints",
                                              "Void Strings" };
        return list;
    }

    void prepare()
    {
        static std::mutex preparing;
        const std::scoped_lock lock (preparing);

        if (ready.load())
            return;

        auto& values = data();
        values.assign ((size_t) (numTables * numFrames * numLevels * frameSize), 0.0f);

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
                    if (const auto amount = partial (table, h, f); std::abs (amount) > 1.0e-7)
                        for (int n = 0; n < frameSize; ++n)
                            sum[(size_t) n] += amount * sine[(size_t) ((h * n) % frameSize)];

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

        ready.store (true, std::memory_order_release);
    }

    int levelFor (double frequency, double sampleRate)
    {
        const auto harmonics = sampleRate * 0.5 / std::max (1.0, frequency);
        auto level = 0;

        while (level < numLevels - 1 && (double) (maxHarmonics >> level) > harmonics)
            ++level;

        return level;
    }

    float sample (int table, float position, double phase, int level)
    {
        if (! ready.load (std::memory_order_acquire))
            return 0.0f;

        table = juce::jlimit (0, numTables - 1, table);
        level = juce::jlimit (0, numLevels - 1, level);
        const auto where = juce::jlimit (0.0f, 1.0f, position) * (numFrames - 1);
        const auto first = std::min ((int) where, numFrames - 2);
        const auto t = where - (float) first;
        const auto& values = data();
        const auto a = read (values.data() + indexOf (table, first, level), phase);
        const auto b = read (values.data() + indexOf (table, first + 1, level), phase);
        return a + (b - a) * t;
    }

    void frameAt (int table, float position, float* out)
    {
        prepare();

        for (int n = 0; n < frameSize; ++n)
            out[n] = sample (table, position, (double) n / frameSize, 0);
    }
}
