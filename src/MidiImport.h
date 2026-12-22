#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <optional>
#include "MidiTrack.h"
#include "TempoMap.h"

// File MIDI (.mid) trascinati dalla Libreria su una traccia: diventano un clip.
// Le note di tutte le tracce del file finiscono nello stesso clip.
namespace MidiImport
{
    // Le note del file in battiti (un battito = una semiminima), in ordine di tempo
    NoteList notesFrom (const juce::MidiFile& file);

    // nullopt se il file non si legge o non è un file MIDI
    std::optional<NoteList> readNotes (const juce::File& file);

    // Il tempo scritto nel file (il primo), in BPM; nullopt se il file non lo dice
    std::optional<double> tempoOf (const juce::MidiFile& file);
    std::optional<double> readTempo (const juce::File& file);

    // Tutti i cambi di tempo del file, in battiti dall'inizio del file (il primo a 0). Le scalette fitte (almeno quattro
    // scalini a meno di un battito l'uno dall'altro, sempre in su o sempre in giù: è come gli altri programmi, ed Export
    // MIDI, scrivono le rampe) tornano rampe. Vuoto se il file non dice il tempo
    std::vector<TempoMap::Point> tempoChangesOf (const juce::MidiFile& file);
    std::vector<TempoMap::Point> readTempoChanges (const juce::File& file);

    // Il tempo del brano con i cambi del file da startBeat in poi (prima resta com'era)
    TempoMap placedTempo (const TempoMap& song, const std::vector<TempoMap::Point>& fileChanges, double startBeat);

    // Un clip che parte da startBeat e dura battute intere, almeno una (il giro è lungo quanto il clip)
    Clip makeClip (NoteList notes, const juce::String& name, double startBeat);
}
