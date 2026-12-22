#pragma once

#include "MidiTrack.h"

// Il clip visto come tracker: righe (un passo di griglia ciascuna) e colonne di note,
// una nota alla volta per colonna. Separato dalla grafica così si può testare.
//
// Ogni nota ha Nota, Vel (1-127) e Ritardo (0-99: centesimi di passo dopo l'inizio
// della riga). Una nota dura fino alla nota successiva della sua colonna; se finisce
// prima, nella riga dove finisce compare OFF. Si vede solo il giro del clip.
// La colonna scelta nel tracker resta scritta nella nota (MidiNote::trackerColumn),
// così una batteria resta "un pezzo per colonna" anche dopo averla toccata nel piano roll.
namespace TrackerGrid
{
    struct Cell
    {
        enum class Kind { empty, note, off };

        Kind kind = Kind::empty;
        int pitch = 0;
        int velocity = 0;
        int delay = 0;      // 0-99
        char fx = 0;        // il comando della colonna FX (vedi TrackerFx), 0 = nessuno
        int fxValue = 0;
        int noteIndex = -1; // la nota nella lista (per OFF: la nota che finisce qui)
    };

    struct Layout
    {
        double step = 0.25;
        int numRows = 0;
        int numColumns = 1;
        std::vector<Cell> cells;       // riga per riga
        std::vector<int> columnOfNote; // per ogni nota: la sua colonna (-1 = fuori dal giro)

        const Cell& at (int row, int column) const;
    };

    constexpr double defaultStep = 0.25; // 1/16: il passo con cui si apre il Tracker

    // Righe e colonne di un clip; almeno minimumColumns colonne
    Layout layout (const NoteList& notes, double loopLength, double step, int minimumColumns = 1);

    // La colonna di ogni nota (-1 = fuori dal giro). Le note già fissate in una colonna restano lì;
    // le altre vanno dove le mette il Tracker con questo passo.
    std::vector<int> columnsOf (const NoteList& notes, double loopLength, double step);

    // Fissa ogni nota nella colonna dove si vede adesso (MidiNote::trackerColumn)
    void pinColumns (NoteList& notes, double loopLength, double step);

    // Il nome della nota come nei tracker: C-4, C#4 (60 = C-4)
    juce::String noteName (int pitch);

    // --- Modifiche (tutte nel tempo del giro, da 0 a loopLength) ---
    struct Position
    {
        double loopLength;
        double step;
        int row;
        int column;
    };

    // Su una nota: cambia nota e Vel. Su una casella vuota o su OFF: una nota nuova
    // che dura fino al prossimo evento della colonna; quella che suonava finisce qui.
    void writeNote (NoteList& notes, Position where, int pitch, int velocity);

    // La nota che suona in questa colonna finisce qui (se c'era una nota, sparisce)
    void writeOff (NoteList& notes, Position where);

    // Svuota la casella: la nota prima, se arrivava fin qui, continua al posto di quella tolta.
    // Togliendo un OFF la nota continua fino al prossimo evento.
    void clear (NoteList& notes, Position where);

    void setVelocity (NoteList& notes, Position where, int velocity);
    void setDelay (NoteList& notes, Position where, int delay); // la fine della nota resta dov'è

    // Il comando FX della nota in questa casella (fx 0 = lo toglie); la riga lunga where.step resta scritta nella nota
    void setFx (NoteList& notes, Position where, char fx, int value);
}
