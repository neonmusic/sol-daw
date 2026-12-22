#pragma once

#include "../AudioSample.h"
#include "../MidiTrack.h"

// Le Fette del Sol Sampler: dove comincia ogni pezzo del campione, da 0 (inizio) a 1 (fine).
// La prima fetta comincia sempre a 0 e ognuna finisce dove comincia la successiva (l'ultima alla fine).
// La fetta 1 suona sul C-3, la 2 sul C#3 e così via.
namespace Slices
{
    constexpr int maxSlices = 64;
    constexpr int firstNote = 48; // C-3

    using List = std::vector<float>;

    // In ordine, senza doppioni, tra 0 e 1, con la prima a 0, al massimo maxSlices
    List tidy (List slices);

    List equal (int count);                                            // parti uguali
    List fromOnsets (const AudioSample& sample, float sensitivity);    // dai colpi (i più netti, se sono troppi)

    // Da e verso il testo dello stato: "0 0.25 0.5"
    juce::String toText (const List& slices);
    List fromText (const juce::String& text);

    // Un clip che suona le fette nell'ordine del campione, al tempo del brano: il campione si sente com'era.
    // Una nota per fetta (nella prima colonna del Tracker); il clip è lungo battute intere e si apre nel Tracker.
    Clip makeClip (const List& slices, double sampleSeconds, double bpm, const juce::String& name);
}
