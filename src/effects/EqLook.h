#pragma once

#include <juce_dsp/juce_dsp.h>
#include "FxLook.h"
#include "SpectrumTap.h"

// Quello che i due EQ disegnano allo stesso modo: il grafico (frequenze in ottave, dB), i pallini delle bande e lo
// spettro violetto con la scia che svanisce.
namespace EqLook
{
    // I colori delle bande: caldi, dal rosso al viola (niente azzurri)
    juce::Colour bandColour (int band);

    // Il grafico: da 20 Hz a 20 kHz in orizzontale, da -range a +range dB in verticale
    struct Plot
    {
        juce::Rectangle<float> area;
        float range = 12.0f;

        float x (double hz) const;
        double hz (float x) const;
        float y (float db) const;
        float db (float y) const;
    };

    void paintGrid (juce::Graphics& g, const Plot& plot);

    // Un pallino col numero: pieno se la banda è accesa, vuoto se è spenta; con un anello se è scelta
    void paintDot (juce::Graphics& g, juce::Point<float> centre, juce::Colour colour, const juce::String& label, bool on, bool selected,
                   bool hovered);

    // Il riempimento colorato sotto la curva di una banda (dalla riga dello 0)
    void paintBandGlow (juce::Graphics& g, const Plot& plot, const std::function<float (double hz)>& decibelsAt, juce::Colour colour);

    // La curva rossa che brilla, la somma di tutte le bande
    juce::Path curvePath (const Plot& plot, const std::function<float (double hz)>& decibelsAt);

    // Lo spettro del suono che esce: sale subito, scende piano; violetto, con le scie di prima che svaniscono
    class SpectrumView
    {
    public:
        SpectrumView() { levels.fill (-150.0f); }

        void update (const SpectrumTap& tap, double sampleRate); // a ogni giro del timer
        void paint (juce::Graphics& g, juce::Rectangle<float> area);

    private:
        static constexpr int order = 12, fftSize = 1 << order, points = 180;
        static constexpr float floorDb = -90.0f, topDb = 0.0f;

        juce::Path pathFor (juce::Rectangle<float> area) const;

        juce::dsp::FFT fft { order };
        std::vector<float> data = std::vector<float> ((size_t) fftSize * 2, 0.0f);
        std::array<float, points> levels {};
        bool hasSound = false;
        juce::Image trail;
        juce::Rectangle<float> lastArea;
    };
}
