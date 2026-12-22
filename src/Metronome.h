#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <atomic>

// Click del metronomo generato dal codice: una breve sinusoide che si spegne
// in 30 ms, più acuta sul primo battito della battuta.
class Metronome
{
public:
    // Thread della finestra
    void setEnabled (bool shouldBeEnabled)  { enabled.store (shouldBeEnabled); }
    bool isEnabled() const                  { return enabled.load(); }

    // Thread audio
    void prepare (double newSampleRate);
    void trigger (bool isDownbeat, bool evenIfDisabled = false); // il conteggio suona sempre
    void render (juce::AudioBuffer<float>& buffer, int startSample, int numSamples);

private:
    std::atomic<bool> enabled { false }; // spento all'avvio: si accende solo a mano (Franco: "dà fastidio")

    double sampleRate = 44100.0;
    double phase = 0.0;
    double phaseDelta = 0.0;
    float level = 0.0f;
    float decay = 0.0f;
    int samplesLeft = 0;
};
