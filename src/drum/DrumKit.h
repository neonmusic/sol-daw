#pragma once

#include <juce_core/juce_core.h>

// I 16 pad di Sol Drum: su quale nota stanno, che suono 808 hanno all'inizio e con quali valori (gli altri suoni e i kit
// già pronti sono in DrumSounds).
// I pad vanno sui 16 tasti di fila dal C-2 (nota 36); i suoni 808 stanno dove li mette il General MIDI
// (cassa 36, rullante 38, charleston chiuso 42...), così i file MIDI di batteria suonano giusti.
namespace DrumKit
{
    constexpr int numPads = 16;
    constexpr int firstNote = 36; // C-2
    constexpr int numChokeGroups = 4;

    constexpr float maxDecaySeconds = 4.0f; // per i campioni, al massimo: nessuna sfumatura, suona tutto
    constexpr float maxReleaseSeconds = 4.0f; // al massimo: "One shot", il colpo suona fino alla fine anche lasciando il tasto
    constexpr float maxFadeOutSeconds = 2.0f;

    // sample: un campione scelto da te al posto del suono 808; synth: un suono fatto con una ricetta (DrumSounds)
    enum class Sound { none, kick, rimshot, snare, clap, lowTom, midTom, highTom, closedHat, openHat, cymbal, cowbell, claves, sample, synth };

    struct Pad
    {
        Sound sound;
        const char* name;       // nel pannello
        const char* shortName;  // nel Tracker, 3 lettere
        const char* character;  // il nome della quarta manopola
        float decaySeconds;     // decadimento iniziale
        int chokeGroup;         // 0 = nessuno
    };

    inline const Pad& pad (int index)
    {
        static const std::array<Pad, numPads> pads {{
            { Sound::kick,      "Kick",         "KCK", "Punch",        0.6f,  0 }, // 36 C-2
            { Sound::rimshot,   "Rimshot",      "RIM", "Tone",         0.05f, 0 }, // 37
            { Sound::snare,     "Snare",        "SNR", "Snappy",       0.25f, 0 }, // 38
            { Sound::clap,      "Clap",         "CLP", "Hands",        0.3f,  0 }, // 39
            { Sound::synth,     "Low conga",    "LCG", "Tone",         0.22f, 0 }, // 40
            { Sound::lowTom,    "Low tom",      "LT ", "Pitch drop",   0.45f, 0 }, // 41
            { Sound::closedHat, "Closed HH",    "CHH", "Brightness",   0.06f, 1 }, // 42
            { Sound::synth,     "Maracas",      "MRC", "Brightness",   0.05f, 0 }, // 43
            { Sound::synth,     "Mid conga",    "MCG", "Tone",         0.2f,  0 }, // 44
            { Sound::midTom,    "Mid tom",      "MT ", "Pitch drop",   0.4f,  0 }, // 45
            { Sound::openHat,   "Open HH",      "OHH", "Brightness",   0.45f, 1 }, // 46
            { Sound::synth,     "High conga",   "HCG", "Tone",         0.18f, 0 }, // 47
            { Sound::highTom,   "High tom",     "HT ", "Pitch drop",   0.35f, 0 }, // 48
            { Sound::cymbal,    "Cymbal",       "CYM", "Brightness",   1.6f,  0 }, // 49
            { Sound::cowbell,   "Cowbell",      "COW", "Tone",         0.3f,  0 }, // 50
            { Sound::claves,    "Claves",       "CLV", "Tone",         0.05f, 0 }  // 51
        }};

        return pads[(size_t) juce::jlimit (0, numPads - 1, index)];
    }

    // Il pad di una nota (-1 = nessun pad)
    inline int padForNote (int note) { return juce::isPositiveAndBelow (note - firstNote, numPads) ? note - firstNote : -1; }

    // Il nome di un parametro di un pad: "pad3_level"
    inline juce::String parameterId (int index, const char* name) { return "pad" + juce::String (index) + "_" + name; }
}
