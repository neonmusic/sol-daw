#pragma once

#include "SolDrumProcessor.h"

// Render di ENGINE: il colpo di un pad diventa un file WAV (24 bit, stereo), con tutta la coda, anche lo Space.
// Suona in un Sol Drum a parte, copia di quello vero (le manopole del pad: Tune, Decay, Start, End...), ma senza
// Level, Pan e Cutoff del pad né Volume e Drive di tutta la batteria: rimesso su un pad come campione, con quelle
// manopole come erano, suona uguale. I file vanno in ~/Musica/Sol DAW/Samples/Sol Drum.
namespace DrumRender
{
    juce::File folder();

    // Un file che non c'è ancora: "Neon snare.wav", poi "Neon snare 2.wav"...
    juce::File freeFile (const juce::File& folder, const juce::String& name, const juce::String& extension = ".wav");

    // Il colpo del pad (con sound: quel suono di ENGINE al posto del suo), fino a quando tace del tutto
    juce::AudioBuffer<float> renderPad (SolDrumProcessor& drum, int pad, const DrumSounds::Custom* sound, double sampleRate);

    bool writeWav (const juce::AudioBuffer<float>& audio, double sampleRate, const juce::File& file);

    // Tutto insieme: il colpo in un file nuovo nella cartella (vuoto se non si è potuto scrivere)
    juce::File renderToFile (SolDrumProcessor& drum, int pad, const DrumSounds::Custom* sound, const juce::File& folder);

    // count versioni appena diverse (la prima com'è): per i colpi ripetuti che non suonano "a macchinetta"
    juce::Array<juce::File> renderVariations (SolDrumProcessor& drum, int pad, const DrumSounds::Custom& sound, int count,
                                              const juce::File& folder, juce::Random& random);

    // Tutti i pad che suonano, in una cartella con il nome del kit: "01 Kick.wav"...
    juce::Array<juce::File> renderKit (SolDrumProcessor& drum, const juce::File& folder);

    double sampleRateOf (const SolDrumProcessor& drum); // quella di Sol DAW (48 kHz se non suona ancora)
}
