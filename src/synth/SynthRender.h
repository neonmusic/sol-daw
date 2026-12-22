#pragma once

#include "SynthDesign.h"

// Render di Sol Synth: il suono di adesso diventa un file WAV (24 bit, stereo), con tutta la coda (Delay, Space).
// Suona in un Sol Synth a parte, copia di quello vero (anche l'arpeggiatore: un accordo con ARP acceso diventa il suo
// giro). Le note si tengono per due secondi, poi si aspetta che tutto taccia. I file vanno in
// ~/Musica/Sol DAW/Samples/Sol Synth, che la Libreria mostra come "Sol Synth renders".
namespace SynthRender
{
    juce::File folder();

    constexpr double holdSeconds = 2.0;

    // Le note (tenute holdSeconds) fino a quando il suono tace del tutto. serial: da dove pescano Drift e CHAOS
    juce::AudioBuffer<float> render (SolSynthProcessor& synth, const juce::Array<int>& notes, double sampleRate,
                                     juce::uint32 serial = 0, const SynthDesign::Patch* patch = nullptr);

    // Il nome di una nota come sulla tastiera di Sol DAW: 60 è "C3"
    juce::String noteName (int note);

    // In un file nuovo nella cartella: "Rusty Music Box C3.wav", "Rusty Music Box chord.wav" (vuoto se non riesce)
    juce::File renderToFile (SolSynthProcessor& synth, const juce::Array<int>& notes, const juce::File& folder);

    // count versioni della stessa nota, ognuna appena diversa (e con Drift e CHAOS pescati di nuovo): per le note
    // ripetute che non suonano "a macchinetta"
    juce::Array<juce::File> renderVariations (SolSynthProcessor& synth, int note, int count, const juce::File& folder,
                                              juce::Random& random);

    double sampleRateOf (const SolSynthProcessor& synth); // quella di Sol DAW (48 kHz se non suona ancora)
}
