#pragma once

#include "ProjectFile.h"

// File → New from template: un brano nuovo per un genere (Synthwave, Techno, House, Drum and bass...), che suona appena
// premi Play. Il tempo e lo swing del genere, la scala, la corsia STRUCTURE già divisa in parti, e da 4 a 5 tracce
// (Drums, Bass, Chords, Arp, Lead...) ognuna con il suo suono (un kit di Sol Drum o un suono di fabbrica di Sol Synth),
// un pattern del Sol Sequencer fatto con Generate nello stile del genere, il volume, le mandate ai ritorni (A: Reverb,
// B: Delay) e i suoi effetti. Solo suoni che sono dentro Sol DAW: i template vanno anche nella versione da distribuire.
// seed: ogni volta pattern diversi
namespace SongTemplates
{
    struct Genre
    {
        juce::String name;
        double bpm = 120.0;
        juce::String description; // una riga, nel menu
    };

    const std::vector<Genre>& genres();

    // Il brano del genere (index in genres()); vuoto se l'indice non c'è
    ProjectData make (int index, juce::uint32 seed);
}
