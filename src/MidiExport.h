#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include "MidiTrack.h"
#include "TempoMap.h"

// Export MIDI: le note delle tracce MIDI (o di un clip) in un file .mid, con i cambi di tempo del brano, così il pezzo
// si apre giusto anche in un altro programma. Nei file MIDI le rampe non esistono: diventano scalini fitti (uno ogni
// ottavo di battito), ognuno lungo esattamente quanto dura quel tratto, così ogni battito cade nello stesso istante.
// 960 tick per battito, 4/4. La prima traccia del file ha solo il tempo, poi una traccia per parte
namespace MidiExport
{
    constexpr int ticksPerBeat = 960;
    constexpr double rampStep = 0.125;

    // Una parte: una traccia del file, con il suo nome e le note sulla linea del tempo (battiti del brano)
    struct Part
    {
        juce::String name;
        NoteList notes;
        int channel = 1; // Sol Drum: 10, come vuole il General MIDI
    };

    // I cambi di tempo da fromBeat (tick 0) a toBeat: il tempo all'inizio, poi i salti e le rampe a scalini
    juce::MidiMessageSequence tempoEvents (const TempoMap& tempo, double fromBeat, double toBeat);

    // Il file: le note da fromBeat a toBeat (quelle che cominciano prima restano fuori, quelle che finiscono dopo si accorciano)
    juce::MidiFile make (const std::vector<Part>& parts, const TempoMap& tempo, double fromBeat, double toBeat);

    bool write (const juce::MidiFile& file, const juce::File& destination);
}
