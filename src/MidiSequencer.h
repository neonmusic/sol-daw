#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include "MidiTrack.h"

// Trasforma le note della traccia in messaggi MIDI, al campione giusto,
// per ogni segmento di tempo che il Transport fa avanzare. Solo thread audio.
// Le note con gli effetti di un colpo (NoteHit) vanno sui canali 2-16, uno per nota (vedi NoteChannel).
class MidiSequencer
{
public:
    void render (const NoteList& notes,
                 int offset, int length,
                 double startBeat, double endBeat, double beatsPerSample,
                 juce::MidiBuffer& output);

    // Spegne le note che sta suonando (stop, salto o ritorno del loop)
    void allNotesOff (juce::MidiBuffer& output, int sampleOffset);

private:
    static constexpr int midiChannel = 1;
    static constexpr int bendStepSamples = 128; // la rotella si muove ogni tanti campioni (U, D)

    // Mentre la nota suona: il volume che cambia (V), il gate (Q) e la rotella (U, D)
    void moveWhilePlaying (int pitch, double fromBeat, double toBeat, int offset, int length, double startBeat,
                           double beatsPerSample, juce::MidiBuffer& output);

    std::array<bool, 128> active {};
    std::array<double, 128> activeEnd {};
    double lastEndBeat = -1.0;

    // Per ogni nota che suona: il suo canale, dove comincia, quanto dura, la forza, e i suoi effetti
    std::array<int, 128> activeChannel {};
    std::array<double, 128> activeStart {}, activeLength {};
    std::array<int, 128> activeVelocity {}, activeEndVelocity {}, sentPressure {}, sentWheel {};
    std::array<NoteHit, 128> activeHit {};
    int nextChannel = 2;
};
