#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include "MidiTrack.h"

// Le note con gli effetti di un colpo solo (NoteHit: i comandi FX del Tracker B O U D Y P F X) viaggiano su un canale
// MIDI tutto per loro, dal 2 al 16: prima della nota il sequencer manda su quel canale cinque controlli (reverse,
// offset, pan, tono, crush) e la rotella del pitch, poi la nota; durante la nota la rotella si muove (U, D).
// È una regola solo nostra (un po' come l'MPE): sul canale 1 arriva tutto il resto, anche la tastiera dal vivo.
// La capiscono Sol Drum e Sol Sampler (tutto) e Sol Synth (l'altezza).
namespace NoteChannel
{
    constexpr int firstFx = 2, lastFx = 16;
    constexpr double bendRange = 48.0; // semitoni della rotella sui canali degli effetti (sul canale 1 restano quelli dello strumento)

    enum Controller { reverseCc = 20, offsetCc = 21, panCc = 22, toneCc = 23, crushCc = 24 };

    // Quello che è arrivato su un canale (lo strumento lo legge quando parte la nota)
    struct State
    {
        bool reverse = false;
        float offset = 0.0f;
        float pan = 0.0f;
        bool panned = false;
        float tone = 1.0f;
        float crush = 0.0f;
        double bend = 0.0; // semitoni
    };

    using States = std::array<State, 17>; // per canale, da 1 a 16 (lo 0 non si usa)

    bool isFxChannel (int channel);

    // Aggiorna lo stato del suo canale con un controllo o la rotella; false se il messaggio non è dei nostri
    bool read (States& states, const juce::MidiMessage& message);

    int wheelFor (double semitones);    // la rotella (0-16383) per questi semitoni
    double semitonesOf (int wheelValue);

    // Prima della nota: i controlli e la rotella del colpo, sul suo canale, al campione sample
    void sendHit (juce::MidiBuffer& output, int channel, const NoteHit& hit, int sample);

    // X: il suono sporco delle vecchie macchine, meno bit (da 12 a 3) e lo stesso valore tenuto per qualche campione
    // (fino a 12). amount 0 = pulito
    struct Crusher
    {
        float amount = 0.0f;

        void reset (float newAmount) { amount = juce::jlimit (0.0f, 1.0f, newAmount); count = 0; }
        void process (float& left, float& right);

    private:
        float heldLeft = 0.0f, heldRight = 0.0f;
        int count = 0;
    };

    // F: il taglio del filtro per un colpo (tone 1 = nessun taglio, 0 = 120 Hz)
    float cutoffFor (float tone);
}
