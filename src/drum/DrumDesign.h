#pragma once

#include "DrumSounds.h"

// Le idee di ENGINE: GENERATE inventa un suono nuovo di una famiglia (Kick, Snare, Clap, Hat, Tom, Perc, FX)
// pescando gli ingredienti dentro i confini di quella famiglia, così una cassa resta una cassa; MUTATE prende il suono
// che hai e lo sposta un po' (Amount: dal ritocco al quasi nuovo), senza accendere strati spenti. Tutti e due rifanno
// il volume: ogni suono nuovo arriva forte come gli altri. Le sei manopole della vista Semplice (macro) cambiano il
// suono partendo da quello di prima: tornando al centro, torna com'era.
namespace DrumDesign
{
    const juce::StringArray& families(); // "Kick", "Snare", "Clap", "Hat", "Tom", "Perc", "FX"

    DrumSounds::Custom generate (const juce::String& family, juce::Random& random);
    DrumSounds::Custom mutate (const DrumSounds::Custom& sound, float amount, juce::Random& random);

    // Le macro, da -1 a 1 (0: com'era): Pitch (in semitoni, da -24 a 24), Punch, Tone, Snap, Drive. Il Decay della
    // vista Semplice è il Decay del pad (lo fa la finestra)
    struct Macros
    {
        float pitch = 0.0f, punch = 0.0f, tone = 0.0f, snap = 0.0f, drive = 0.0f;
    };

    DrumSounds::Custom withMacros (const DrumSounds::Custom& base, const Macros& macros);

    // Il volume: Level (balance) tale che il colpo arrivi a circa 0,85
    void normaliseLevel (DrumSounds::Custom& sound);
}
