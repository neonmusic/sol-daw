#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

// Trova dove partono i colpi in un suono (cassa, rullante, charleston, note staccate).
// Divide il suono in tre bande (bassi, medi, acuti) e guarda, ogni 5 millesimi, di quanto sale
// l'energia di ciascuna: un colpo è una salita forte e improvvisa. La sensibilità (da 0 a 1)
// decide quanto deve essere forte la salita: più è alta, più colpi trova.
// Lo usano le Fette del Sol Sampler e, dopo, "Converti batteria in MIDI".
namespace Onsets
{
    struct Onset
    {
        int sample = 0;        // dove parte, in campioni (un millesimo prima dell'attacco: non lo taglia)
        float strength = 0.0f; // quanto è netto il colpo (più grande = più netto)
    };

    // I colpi in ordine di tempo, almeno minimumGapSeconds l'uno dall'altro
    std::vector<Onset> find (const juce::AudioBuffer<float>& audio, double sampleRate, float sensitivity,
                             double minimumGapSeconds = 0.05);
}
