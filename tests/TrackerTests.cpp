// Test del Tracker: dalle note alle righe (ritardo, OFF, colonne) e le modifiche
// fatte nelle caselle (scrivere, OFF, svuotare, Vel, Ritardo).

#include "../src/TrackerGrid.h"
#include "TestCheck.h"

namespace
{
    using TrackerGrid::Cell;

    MidiNote note (int pitch, double start, double length, int velocity = 100)
    {
        MidiNote n;
        n.pitch = pitch;
        n.start = start;
        n.length = length;
        n.velocity = velocity;
        return n;
    }

    bool near (double a, double b)
    {
        return std::abs (a - b) < 1.0e-9;
    }

    bool isNote (const Cell& cell, int pitch)
    {
        return cell.kind == Cell::Kind::note && cell.pitch == pitch;
    }

    const MidiNote* findNote (const NoteList& notes, int pitch)
    {
        for (const auto& n : notes)
            if (n.pitch == pitch)
                return &n;

        return nullptr;
    }

    // Un giro di 4 battiti a passi di 1/16
    TrackerGrid::Position at (int row, int column, double step = 0.25)
    {
        return { 4.0, step, row, column };
    }
}

void runTrackerTests()
{
    std::cout << "Tracker: dalle note alle righe\n";
    {
        // Cassa sui battiti, ognuna lunga fino alla successiva: nessun OFF
        NoteList notes { note (36, 0.0, 1.0), note (36, 1.0, 1.0), note (36, 2.0, 1.0), note (36, 3.0, 1.0) };
        const auto grid = TrackerGrid::layout (notes, 4.0, 0.25);

        check (grid.numRows == 16 && grid.numColumns == 1, "un giro di 4 battiti a 1/16 ha 16 righe e una colonna");
        check (isNote (grid.at (0, 0), 36) && isNote (grid.at (4, 0), 36) && isNote (grid.at (12, 0), 36)
                 && grid.at (1, 0).kind == Cell::Kind::empty,
               "le note sulla griglia stanno nelle loro righe");

        auto offs = 0;
        for (int row = 0; row < grid.numRows; ++row)
            offs += grid.at (row, 0).kind == Cell::Kind::off ? 1 : 0;

        check (offs == 0, "una nota che dura fino alla successiva non mostra OFF");
    }
    {
        NoteList notes { note (38, 1.125, 0.125, 90) };
        const auto grid = TrackerGrid::layout (notes, 4.0, 0.25);
        const auto& cell = grid.at (4, 0);

        check (isNote (cell, 38) && cell.delay == 50 && cell.velocity == 90,
               "una nota a metà passo sta nella riga con Ritardo 50");
        check (grid.at (5, 0).kind == Cell::Kind::off && grid.at (5, 0).noteIndex == 0,
               "una nota che finisce prima della fine del giro mostra OFF dove finisce");
    }
    {
        NoteList notes { note (60, 0.0, 0.25), note (64, 0.0, 0.25), note (67, 0.0, 0.25), note (60, 0.5, 0.25) };
        const auto grid = TrackerGrid::layout (notes, 4.0, 0.25);

        check (grid.numColumns == 3 && isNote (grid.at (0, 0), 60) && isNote (grid.at (0, 1), 64) && isNote (grid.at (0, 2), 67),
               "un accordo occupa una colonna per nota");
        check (grid.at (1, 0).kind == Cell::Kind::off && isNote (grid.at (2, 0), 60),
               "dopo l'accordo la colonna 1 si riusa");
    }
    {
        NoteList notes { note (60, 0.0, 2.0), note (64, 1.0, 1.0) };
        const auto grid = TrackerGrid::layout (notes, 4.0, 0.25);

        check (grid.numColumns == 2 && isNote (grid.at (4, 1), 64),
               "una nota che parte mentre un'altra suona va nella colonna accanto");
    }
    {
        NoteList notes { note (36, 0.0, 0.25), note (42, 0.5, 0.25) };
        notes[1].trackerColumn = 2;
        const auto grid = TrackerGrid::layout (notes, 4.0, 0.25);

        check (grid.numColumns == 3 && isNote (grid.at (2, 2), 42) && grid.at (2, 0).kind == Cell::Kind::empty,
               "una nota resta nella colonna scelta nel tracker");
    }
    {
        // Il giro è di 2 battiti: la nota al battito 3 è nascosta
        NoteList notes { note (60, 0.0, 0.5), note (62, 3.0, 0.5) };
        const auto grid = TrackerGrid::layout (notes, 2.0, 0.25);

        check (grid.numRows == 8 && grid.columnOfNote[0] == 0 && grid.columnOfNote[1] == -1,
               "si vedono solo le note dentro il giro del clip");
    }
    {
        NoteList notes { note (60, 0.5, 0.5), note (62, 1.0625, 0.25) };
        const auto eighths = TrackerGrid::layout (notes, 4.0, 0.5);
        const auto thirtySeconds = TrackerGrid::layout (notes, 4.0, 0.125);

        check (eighths.numRows == 8 && isNote (eighths.at (1, 0), 60) && isNote (eighths.at (2, 0), 62)
                 && eighths.at (2, 0).delay == 13,
               "a passi di 1/8: 8 righe, il Ritardo è in centesimi dell'ottavo");
        check (thirtySeconds.numRows == 32 && isNote (thirtySeconds.at (4, 0), 60) && isNote (thirtySeconds.at (8, 0), 62)
                 && thirtySeconds.at (8, 0).delay == 50,
               "a passi di 1/32: 32 righe, il Ritardo è in centesimi del trentaduesimo");
    }
    {
        check (TrackerGrid::noteName (60) == "C-4" && TrackerGrid::noteName (61) == "C#4" && TrackerGrid::noteName (35) == "B-1",
               "i nomi delle note sono come nei tracker: C-4, C#4");
    }

    std::cout << "Tracker: scrivere nelle caselle\n";
    {
        NoteList notes;
        TrackerGrid::writeNote (notes, at (0, 0), 36, 110);
        TrackerGrid::writeNote (notes, at (8, 0), 38, 100);

        check (notes.size() == 2 && near (notes[0].start, 0.0) && near (notes[0].length, 2.0) && notes[0].velocity == 110,
               "una nota scritta dura fino alla nota successiva della colonna");
        check (near (notes[1].start, 2.0) && near (notes[1].length, 2.0) && notes[1].trackerColumn == 0,
               "l'ultima nota dura fino alla fine del giro e ricorda la sua colonna");

        TrackerGrid::writeNote (notes, at (8, 0), 40, 80);
        check (notes.size() == 2 && notes[1].pitch == 40 && notes[1].velocity == 80 && near (notes[1].start, 2.0),
               "scrivendo su una nota si cambiano nota e Vel");
    }
    {
        NoteList notes;
        TrackerGrid::writeNote (notes, at (0, 0), 60, 100);
        TrackerGrid::writeOff (notes, at (2, 0));
        check (notes.size() == 1 && near (notes[0].length, 0.5), "OFF fa finire la nota che suona in quella riga");

        TrackerGrid::writeNote (notes, at (1, 0), 62, 100);
        const auto* first = findNote (notes, 60);
        const auto* second = findNote (notes, 62);
        check (first != nullptr && second != nullptr && near (first->length, 0.25)
                 && near (second->start, 0.25) && near (second->length, 0.25),
               "una nota scritta prima di un OFF finisce all'OFF, quella di prima finisce dove inizia");

        TrackerGrid::writeNote (notes, at (2, 0), 64, 100);
        const auto* third = findNote (notes, 64);
        check (third != nullptr && near (third->start, 0.5) && near (third->length, 3.5),
               "scrivendo sopra un OFF la nota dura fino alla fine del giro");
    }
    {
        NoteList notes;
        TrackerGrid::writeNote (notes, at (0, 0), 60, 100);
        TrackerGrid::writeNote (notes, at (4, 0), 62, 100);
        TrackerGrid::writeNote (notes, at (8, 0), 64, 100);

        TrackerGrid::clear (notes, at (4, 0));
        const auto* first = findNote (notes, 60);
        check (notes.size() == 2 && first != nullptr && near (first->length, 2.0),
               "svuotando una nota, quella prima continua fino alla successiva");

        TrackerGrid::writeOff (notes, at (2, 0));
        TrackerGrid::clear (notes, at (2, 0));
        first = findNote (notes, 60);
        check (first != nullptr && near (first->length, 2.0), "togliendo un OFF la nota continua fino alla successiva");

        TrackerGrid::writeOff (notes, at (8, 0));
        first = findNote (notes, 60);
        check (notes.size() == 1 && first != nullptr && near (first->length, 2.0),
               "OFF sopra una nota la toglie: la nota prima finisce lì");
    }
    {
        NoteList notes;
        TrackerGrid::writeNote (notes, at (0, 0), 60, 100);
        TrackerGrid::writeNote (notes, at (4, 0), 62, 100);

        TrackerGrid::setVelocity (notes, at (4, 0), 200);
        TrackerGrid::setDelay (notes, at (4, 0), 40);
        const auto* first = findNote (notes, 60);
        const auto* second = findNote (notes, 62);

        check (second != nullptr && second->velocity == 127, "la Vel resta tra 1 e 127");
        check (second != nullptr && near (second->start, 1.1) && near (second->end(), 4.0)
                 && first != nullptr && near (first->end(), 1.1),
               "il Ritardo sposta l'inizio senza spostare la fine; la nota prima arriva ancora fin lì");

        const auto grid = TrackerGrid::layout (notes, 4.0, 0.25);
        check (isNote (grid.at (4, 0), 62) && grid.at (4, 0).delay == 40, "dopo il Ritardo la nota resta nella sua riga");
    }
    {
        // Batteria: cassa in colonna 1, charleston in colonna 2, scritte nella stessa riga
        NoteList notes;
        TrackerGrid::writeNote (notes, at (0, 1), 42, 90);
        TrackerGrid::writeNote (notes, at (0, 0), 36, 120);
        const auto grid = TrackerGrid::layout (notes, 4.0, 0.25);

        check (isNote (grid.at (0, 0), 36) && isNote (grid.at (0, 1), 42),
               "due note nella stessa riga restano nelle colonne dove le hai scritte");
    }
    {
        NoteList notes;
        TrackerGrid::writeNote (notes, at (31, 0, 0.125), 60, 100);
        TrackerGrid::writeNote (notes, at (16, 0, 0.125), 62, 100);

        check (notes.size() == 2 && near (notes[0].start, 3.875) && near (notes[0].length, 0.125)
                 && near (notes[1].start, 2.0) && near (notes[1].length, 1.875),
               "a passi di 1/32 la scrittura usa righe di un trentaduesimo");

        TrackerGrid::writeNote (notes, at (40, 0, 0.125), 64, 100);
        check (notes.size() == 2, "fuori dal giro non si scrive niente");
    }
}
