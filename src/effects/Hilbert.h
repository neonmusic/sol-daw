#pragma once

#include <array>
#include <utility>

// Due versioni dello stesso suono sfasate di 90 gradi l'una dall'altra, da 15 Hz a 20 kHz (le due catene di filtri
// "passa-tutto" di Olli Niemitalo): servono a spostare tutte le frequenze di tanti Hz (Frequency shift) e a tenere
// una sola banda laterale della modulazione ad anello. Niente ritardo.
class Hilbert
{
public:
    // La parte "in fase" e quella "in quadratura" di x
    std::pair<float, float> process (float x) noexcept
    {
        auto a = x, b = x;

        for (size_t i = 0; i < 4; ++i)
        {
            a = first[i].process (a, firstCoefficients[i]);
            b = second[i].process (b, secondCoefficients[i]);
        }

        const auto inPhase = delayed;
        delayed = a;
        return { inPhase, b };
    }

    void reset() noexcept
    {
        for (auto* chain : { &first, &second })
            for (auto& stage : *chain)
                stage = {};

        delayed = 0.0f;
    }

private:
    struct Stage
    {
        float x1 = 0.0f, x2 = 0.0f, y1 = 0.0f, y2 = 0.0f;

        float process (float x, float a) noexcept
        {
            const auto y = a * (x + y2) - x2;
            x2 = x1;
            x1 = x;
            y2 = y1;
            y1 = y;
            return y;
        }
    };

    static constexpr std::array<float, 4> firstCoefficients { 0.6923878f * 0.6923878f, 0.9360654322959f * 0.9360654322959f,
                                                              0.9882295226860f * 0.9882295226860f, 0.9987488452737f * 0.9987488452737f };
    static constexpr std::array<float, 4> secondCoefficients { 0.4021921162426f * 0.4021921162426f, 0.8561710882420f * 0.8561710882420f,
                                                               0.9722909545651f * 0.9722909545651f, 0.9952884791278f * 0.9952884791278f };
    std::array<Stage, 4> first {}, second {};
    float delayed = 0.0f;
};
