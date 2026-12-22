#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "AudioSample.h"

// Il disegno della forma d'onda di un campione, uguale nel Sol Sampler e in Sol Drum.
// Si vede un tratto del campione: da viewStart, lungo viewLength (frazioni da 0 a 1); così si ingrandisce.
namespace WaveformDrawing
{
    // Una colonna per pixel; fuori dal tratto che suona (da start a end) è più scura. Da lontano usa le punte
    // già pronte, da vicino legge i campioni veri; vicinissimo disegna una linea che passa per ogni campione.
    void paintWave (juce::Graphics& g, const AudioSample& sample, juce::Rectangle<float> area,
                    double viewStart, double viewLength, float start, float end);

    // La barretta sotto la forma d'onda: tutto il campione, con la parte che si vede in rosso
    void paintStrip (juce::Graphics& g, juce::Rectangle<int> strip, double viewStart, double viewLength);
}
