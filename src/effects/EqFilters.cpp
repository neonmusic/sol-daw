#include "EqFilters.h"
#include <complex>

namespace EqFilters
{
    namespace
    {
        constexpr double pi = juce::MathConstants<double>::pi;

        struct Angle
        {
            double cosine, alpha;
        };

        Angle angleFor (double sampleRate, double frequency, double q)
        {
            const auto w = 2.0 * pi * juce::jlimit (10.0, sampleRate * 0.49, frequency) / sampleRate;
            return { std::cos (w), std::sin (w) / (2.0 * std::max (0.025, q)) };
        }

        Coefficients normalised (double b0, double b1, double b2, double a0, double a1, double a2)
        {
            return { b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0 };
        }
    }

    juce::String nameOf (Type type)
    {
        static const std::array<const char*, numTypes> names { "Low cut", "Low shelf", "Bell", "Notch", "High shelf", "High cut" };
        return names[(size_t) juce::jlimit (0, numTypes - 1, (int) type)];
    }

    bool isCut (Type type)   { return type == Type::lowCut || type == Type::highCut; }
    bool hasGain (Type type) { return type == Type::lowShelf || type == Type::bell || type == Type::highShelf; }

    double Coefficients::magnitude (double hz, double sampleRate) const
    {
        const auto w = 2.0 * pi * std::min (hz, sampleRate * 0.4999) / sampleRate;
        const auto z1 = std::polar (1.0, -w), z2 = std::polar (1.0, -2.0 * w);
        return std::abs ((b0 + b1 * z1 + b2 * z2) / (1.0 + a1 * z1 + a2 * z2));
    }

    double Design::magnitude (double hz, double sampleRate) const
    {
        auto total = 1.0;

        for (int i = 0; i < count; ++i)
            total *= stages[(size_t) i].magnitude (hz, sampleRate);

        return total;
    }

    double Design::decibels (double hz, double sampleRate) const
    {
        return 20.0 * std::log10 (std::max (1.0e-6, magnitude (hz, sampleRate)));
    }

    Coefficients lowPass (double sampleRate, double frequency, double q)
    {
        const auto [c, alpha] = angleFor (sampleRate, frequency, q);
        return normalised ((1.0 - c) / 2.0, 1.0 - c, (1.0 - c) / 2.0, 1.0 + alpha, -2.0 * c, 1.0 - alpha);
    }

    Coefficients highPass (double sampleRate, double frequency, double q)
    {
        const auto [c, alpha] = angleFor (sampleRate, frequency, q);
        return normalised ((1.0 + c) / 2.0, -(1.0 + c), (1.0 + c) / 2.0, 1.0 + alpha, -2.0 * c, 1.0 - alpha);
    }

    Coefficients bandPass (double sampleRate, double frequency, double q)
    {
        const auto [c, alpha] = angleFor (sampleRate, frequency, q);
        return normalised (alpha, 0.0, -alpha, 1.0 + alpha, -2.0 * c, 1.0 - alpha);
    }

    Coefficients peak (double sampleRate, double frequency, double gainDb, double q)
    {
        const auto [c, alpha] = angleFor (sampleRate, frequency, q);
        const auto a = std::pow (10.0, gainDb / 40.0);
        return normalised (1.0 + alpha * a, -2.0 * c, 1.0 - alpha * a, 1.0 + alpha / a, -2.0 * c, 1.0 - alpha / a);
    }

    Coefficients lowShelf (double sampleRate, double frequency, double gainDb, double q)
    {
        const auto [c, alpha] = angleFor (sampleRate, frequency, q);
        const auto a = std::pow (10.0, gainDb / 40.0);
        const auto s = 2.0 * std::sqrt (a) * alpha;
        return normalised (a * ((a + 1.0) - (a - 1.0) * c + s), 2.0 * a * ((a - 1.0) - (a + 1.0) * c), a * ((a + 1.0) - (a - 1.0) * c - s),
                           (a + 1.0) + (a - 1.0) * c + s, -2.0 * ((a - 1.0) + (a + 1.0) * c), (a + 1.0) + (a - 1.0) * c - s);
    }

    Coefficients highShelf (double sampleRate, double frequency, double gainDb, double q)
    {
        const auto [c, alpha] = angleFor (sampleRate, frequency, q);
        const auto a = std::pow (10.0, gainDb / 40.0);
        const auto s = 2.0 * std::sqrt (a) * alpha;
        return normalised (a * ((a + 1.0) + (a - 1.0) * c + s), -2.0 * a * ((a - 1.0) + (a + 1.0) * c), a * ((a + 1.0) + (a - 1.0) * c - s),
                           (a + 1.0) - (a - 1.0) * c + s, 2.0 * ((a - 1.0) - (a + 1.0) * c), (a + 1.0) - (a - 1.0) * c - s);
    }

    Design design (Type type, double sampleRate, double frequency, double gainDb, double q, int slope)
    {
        Design result;

        switch (type)
        {
            case Type::lowShelf:  result.stages[0] = lowShelf (sampleRate, frequency, gainDb, q); break;
            case Type::bell:      result.stages[0] = peak (sampleRate, frequency, gainDb, q); break;
            case Type::highShelf: result.stages[0] = highShelf (sampleRate, frequency, gainDb, q); break;

            case Type::notch:
            {
                const auto [c, alpha] = angleFor (sampleRate, frequency, q);
                result.stages[0] = normalised (1.0, -2.0 * c, 1.0, 1.0 + alpha, -2.0 * c, 1.0 - alpha);
                break;
            }

            case Type::lowCut:
            case Type::highCut:
            {
                // I Q di Butterworth per 2 e 4 stadi; il Q della banda alza (o abbassa) la punta dell'ultimo
                static const std::array<double, 2> two { 0.5412, 1.3066 };
                static const std::array<double, 4> four { 0.5098, 0.6013, 0.9000, 2.5629 };
                const auto emphasis = q / 0.7071;
                const auto make = [&] (double stageQ)
                {
                    return type == Type::lowCut ? highPass (sampleRate, frequency, stageQ) : lowPass (sampleRate, frequency, stageQ);
                };

                if (slope >= 48)
                {
                    result.count = 4;

                    for (size_t i = 0; i < 4; ++i)
                        result.stages[i] = make (four[i] * (i == 3 ? emphasis : 1.0));
                }
                else if (slope >= 24)
                {
                    result.count = 2;
                    result.stages[0] = make (two[0]);
                    result.stages[1] = make (two[1] * emphasis);
                }
                else
                {
                    result.stages[0] = make (q);
                }

                break;
            }
        }

        return result;
    }

    double hzForPosition (double position)
    {
        return lowestHz * std::pow (highestHz / lowestHz, juce::jlimit (0.0, 1.0, position));
    }

    double positionForHz (double hz)
    {
        return std::log (juce::jlimit (lowestHz, highestHz, hz) / lowestHz) / std::log (highestHz / lowestHz);
    }

    juce::String hzText (double hz)
    {
        return hz >= 1000.0 ? juce::String (hz / 1000.0, hz >= 10000.0 ? 1 : 2) + " kHz" : juce::String (juce::roundToInt (hz)) + " Hz";
    }
}
