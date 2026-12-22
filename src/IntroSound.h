#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <vector>

// Il suono dell'introduzione di Sol DAW (Franco ha scelto l'alba "C - First Light" fatta con Sol Synth, 13/12) e quanto
// ballano le barre del logo su quel suono, fotogramma per fotogramma. Solo conti, senza finestre: si prova nei test.
// La voce ("Sol DAW! This is your sound!") è di Sol Voice: c'è solo nella versione personale di Franco
namespace IntroSound
{
    constexpr double voiceStart = 0.3;  // la voce entra dopo il primo slancio dell'alba
    constexpr int framesPerSecond = 60;

    bool hasVoice();

    struct Sound
    {
        juce::AudioBuffer<float> audio; // stereo e piano: il punto più forte resta sotto 0,8
        double sampleRate = 48000.0;
        std::vector<std::vector<float>> levels; // per fotogramma, l'altezza di ogni barra da 0 a 1 (dai bassi agli acuti)
    };

    // L'alba, con la voce sopra se withVoice (e se c'è); bars barre per fotogramma
    Sound make (bool withVoice, int bars);

    // Quanto è alta ogni barra in ogni fotogramma (framesPerSecond al secondo): lo spettro del suono in bars fasce,
    // dai 60 Hz ai 12 kHz, con gli acuti un po' alzati come su un analizzatore
    std::vector<std::vector<float>> levelsOf (const juce::AudioBuffer<float>& audio, double sampleRate, int bars);
}
