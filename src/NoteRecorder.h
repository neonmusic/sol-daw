#pragma once

#include <array>
#include "MidiTrack.h"

// Costruisce le note di una registrazione dai tasti premuti e rilasciati. Solo thread della finestra.
// I tempi sono battiti "continui": negativi durante il conteggio, e non ripartono da 0
// a ogni giro del loop (è il registratore a riportarli dentro il loop).
class NoteRecorder
{
public:
    static constexpr double anticipationBeats = 0.25;   // suonata appena prima dell'inizio: va all'inizio
    static constexpr double minimumLength = 1.0 / 32.0;

    // existingNotes restano sotto le note nuove; il loop va da loopStartBeats a loopEndBeats (fine 0 = loop spento)
    void start (NoteList existingNotes, double loopStartBeats = 0.0, double loopEndBeats = 0.0);

    void noteOn (int pitch, int velocity, double beat);
    void noteOff (int pitch, double beat);
    void sustainPedal (bool isDown, double beat);

    bool hasNotes() const; // registrata o ancora premuta

    // Le note di prima più quelle registrate; le note ancora premute arrivano fino a nowBeat
    NoteList currentNotes (double nowBeat) const;

    // Chiude le note ancora premute a endBeat. Le note registrate restano selezionate.
    NoteList finish (double endBeat);

private:
    struct HeldNote
    {
        bool held = false;
        bool sustained = false; // tasto rilasciato, ma il pedale la tiene
        bool ignored = false;   // premuta durante il conteggio: non si registra
        int velocity = 0;
        double start = 0.0;
    };

    MidiNote makeNote (int pitch, const HeldNote& held, double endBeat) const;
    void endNote (int pitch, double beat);

    NoteList existing, recorded;
    std::array<HeldNote, 128> keys {};
    bool pedalDown = false;
    double loopStart = 0.0, loopEnd = 0.0;
};
