#include "TrackerGrid.h"

namespace TrackerGrid
{

namespace
{
    constexpr double epsilon = 1.0e-6;
    constexpr double touching = 1.0e-4;    // una nota che finisce dove inizia la successiva
    constexpr double minimumLength = 1.0 / 64.0;
    constexpr int maximumColumns = 64;

    struct Placement
    {
        int row = 0;
        int delay = 0;
    };

    int rowCount (double loopLength, double step)
    {
        return std::max (1, (int) std::ceil (loopLength / step - epsilon));
    }

    // Riga e ritardo di un inizio; un ritardo che arrotonda a 100 va alla riga dopo
    Placement placementOf (double start, double step, int numRows)
    {
        auto row = (int) std::floor (start / step + epsilon);
        auto delay = (int) std::round ((start - row * step) / step * 100.0);

        if (delay >= 100)
        {
            ++row;
            delay = 0;
        }

        if (row >= numRows)
        {
            row = numRows - 1;
            delay = 99;
        }

        return { std::max (0, row), juce::jlimit (0, 99, delay) };
    }

    bool isInLoop (const MidiNote& note, double loopLength)
    {
        return note.start > -epsilon && note.start < loopLength - epsilon;
    }

    void setEnd (MidiNote& note, double end)
    {
        note.length = std::max (minimumLength, end - note.start);
    }

    Layout layoutFor (const NoteList& notes, Position where)
    {
        return layout (notes, where.loopLength, where.step, where.column + 1);
    }

    // Toccando il clip nel tracker le colonne restano come si vedono adesso
    void pinColumns (NoteList& notes, const Layout& grid)
    {
        for (size_t i = 0; i < notes.size(); ++i)
            if (grid.columnOfNote[i] >= 0)
                notes[i].trackerColumn = grid.columnOfNote[i];
    }

    // La nota della colonna iniziata prima di time che suona ancora a time (-1 = nessuna)
    int soundingNote (const NoteList& notes, const Layout& grid, int column, double time)
    {
        auto found = -1;

        for (size_t i = 0; i < notes.size(); ++i)
            if (grid.columnOfNote[i] == column && notes[i].start < time - epsilon && notes[i].end() > time + epsilon)
                if (found < 0 || notes[i].start > notes[(size_t) found].start)
                    found = (int) i;

        return found;
    }

    // L'inizio della prima nota della colonna dopo time, oppure la fine del giro
    double nextNoteStart (const NoteList& notes, const Layout& grid, int column, double time, double loopLength)
    {
        auto next = loopLength;

        for (size_t i = 0; i < notes.size(); ++i)
            if (grid.columnOfNote[i] == column && notes[i].start > time + epsilon)
                next = std::min (next, notes[i].start);

        return next;
    }

    bool isValid (const Layout& grid, Position where)
    {
        return juce::isPositiveAndBelow (where.row, grid.numRows) && juce::isPositiveAndBelow (where.column, maximumColumns);
    }
}

const Cell& Layout::at (int row, int column) const
{
    static const Cell emptyCell;

    if (! juce::isPositiveAndBelow (row, numRows) || ! juce::isPositiveAndBelow (column, numColumns))
        return emptyCell;

    return cells[(size_t) (row * numColumns + column)];
}

std::vector<int> columnsOf (const NoteList& notes, double loopLength, double step)
{
    return layout (notes, loopLength, step).columnOfNote;
}

void pinColumns (NoteList& notes, double loopLength, double step)
{
    pinColumns (notes, layout (notes, loopLength, step));
}

Layout layout (const NoteList& notes, double loopLength, double step, int minimumColumns)
{
    Layout result;
    result.step = step;
    result.numRows = rowCount (loopLength, step);
    result.columnOfNote.assign (notes.size(), -1);

    std::vector<Placement> placements (notes.size());
    std::vector<size_t> order;

    for (size_t i = 0; i < notes.size(); ++i)
    {
        if (isInLoop (notes[i], loopLength))
        {
            placements[i] = placementOf (notes[i].start, step, result.numRows);
            order.push_back (i);
        }
    }

    // Riga per riga; nella stessa riga prima le note che hanno già una colonna
    std::sort (order.begin(), order.end(), [&] (size_t a, size_t b)
    {
        const auto keyA = std::make_tuple (placements[a].row, notes[a].trackerColumn < 0, notes[a].start, notes[a].pitch, a);
        const auto keyB = std::make_tuple (placements[b].row, notes[b].trackerColumn < 0, notes[b].start, notes[b].pitch, b);
        return keyA < keyB;
    });

    struct ColumnState
    {
        double end = -1.0;
        int lastRow = -1;
        std::vector<size_t> notes;
    };

    std::vector<ColumnState> columns;

    // Una colonna è libera se la sua ultima nota è in una riga prima ed è già finita
    auto isFree = [&] (int column, size_t noteIndex)
    {
        const auto& state = columns[(size_t) column];
        return state.lastRow < placements[noteIndex].row && state.end <= notes[noteIndex].start + epsilon;
    };

    for (auto i : order)
    {
        auto chosen = -1;
        const auto wanted = notes[i].trackerColumn;

        if (juce::isPositiveAndBelow (wanted, maximumColumns))
        {
            if ((int) columns.size() <= wanted)
                columns.resize ((size_t) wanted + 1);

            if (isFree (wanted, i))
                chosen = wanted;
        }

        for (int column = 0; chosen < 0 && column < (int) columns.size(); ++column)
            if (isFree (column, i))
                chosen = column;

        if (chosen < 0)
        {
            chosen = (int) columns.size();
            columns.emplace_back();
        }

        auto& state = columns[(size_t) chosen];
        state.end = notes[i].end();
        state.lastRow = placements[i].row;
        state.notes.push_back (i);
        result.columnOfNote[i] = chosen;
    }

    result.numColumns = std::max ({ 1, minimumColumns, (int) columns.size() });
    result.cells.assign ((size_t) (result.numRows * result.numColumns), Cell {});

    auto cellAt = [&result] (int row, int column) -> Cell& { return result.cells[(size_t) (row * result.numColumns + column)]; };

    for (int column = 0; column < (int) columns.size(); ++column)
    {
        const auto& columnNotes = columns[(size_t) column].notes;

        for (size_t k = 0; k < columnNotes.size(); ++k)
        {
            const auto i = columnNotes[k];
            const auto& note = notes[i];
            const auto row = placements[i].row;

            auto& cell = cellAt (row, column);
            cell.kind = Cell::Kind::note;
            cell.pitch = note.pitch;
            cell.velocity = note.velocity;
            cell.delay = placements[i].delay;
            cell.fx = note.fx;
            cell.fxValue = note.fxValue;
            cell.noteIndex = (int) i;

            // Finisce prima della nota successiva (o della fine del giro): OFF dove finisce
            const auto hasNext = k + 1 < columnNotes.size();
            const auto boundary = hasNext ? notes[columnNotes[k + 1]].start : loopLength;
            const auto rowLimit = hasNext ? placements[columnNotes[k + 1]].row : result.numRows;

            if (note.end() < boundary - touching)
            {
                const auto offRow = std::max (row + 1, (int) std::round (note.end() / step));

                if (offRow < rowLimit)
                {
                    auto& offCell = cellAt (offRow, column);
                    offCell.kind = Cell::Kind::off;
                    offCell.noteIndex = (int) i;
                }
            }
        }
    }

    return result;
}

juce::String noteName (int pitch)
{
    static const char* const names[] = { "C-", "C#", "D-", "D#", "E-", "F-", "F#", "G-", "G#", "A-", "A#", "B-" };
    return juce::String (names[juce::jlimit (0, 127, pitch) % 12]) + juce::String (pitch / 12 - 1);
}

void writeNote (NoteList& notes, Position where, int pitch, int velocity)
{
    const auto grid = layoutFor (notes, where);

    if (! isValid (grid, where))
        return;

    pinColumns (notes, grid);
    const auto& cell = grid.at (where.row, where.column);

    if (cell.kind == Cell::Kind::note)
    {
        auto& note = notes[(size_t) cell.noteIndex];
        note.pitch = juce::jlimit (0, 127, pitch);
        note.velocity = juce::jlimit (1, 127, velocity);
        return;
    }

    const auto start = where.row * where.step;

    // Su un OFF: la nota che finiva lì finisce comunque non dopo l'inizio di quella nuova
    if (cell.kind == Cell::Kind::off)
    {
        auto& ended = notes[(size_t) cell.noteIndex];

        if (ended.end() > start)
            setEnd (ended, start);
    }

    // La nota nuova dura fino al prossimo evento: la nota successiva, oppure l'OFF
    // della nota che suonava fin qui (che adesso finisce dove inizia quella nuova)
    auto end = nextNoteStart (notes, grid, where.column, start, where.loopLength);
    const auto sounding = soundingNote (notes, grid, where.column, start);

    if (sounding >= 0)
    {
        end = std::min (end, notes[(size_t) sounding].end());
        setEnd (notes[(size_t) sounding], start);
    }

    MidiNote note;
    note.pitch = juce::jlimit (0, 127, pitch);
    note.velocity = juce::jlimit (1, 127, velocity);
    note.start = start;
    note.trackerColumn = where.column;
    setEnd (note, std::min (end, where.loopLength));
    notes.push_back (note);
}

void writeOff (NoteList& notes, Position where)
{
    auto grid = layoutFor (notes, where);

    if (! isValid (grid, where))
        return;

    pinColumns (notes, grid);
    const auto& cell = grid.at (where.row, where.column);

    if (cell.kind == Cell::Kind::note)
    {
        notes.erase (notes.begin() + cell.noteIndex);
        grid = layoutFor (notes, where);
    }

    const auto time = where.row * where.step;
    const auto sounding = soundingNote (notes, grid, where.column, time);

    if (sounding >= 0)
        setEnd (notes[(size_t) sounding], time);
}

void clear (NoteList& notes, Position where)
{
    const auto grid = layoutFor (notes, where);

    if (! isValid (grid, where))
        return;

    pinColumns (notes, grid);
    const auto& cell = grid.at (where.row, where.column);

    if (cell.kind == Cell::Kind::note)
    {
        const auto removed = notes[(size_t) cell.noteIndex];

        // La nota prima, se finiva dove iniziava quella tolta, prende il suo posto
        for (size_t i = 0; i < notes.size(); ++i)
            if (grid.columnOfNote[i] == where.column && (int) i != cell.noteIndex
                && notes[i].start < removed.start && std::abs (notes[i].end() - removed.start) < touching)
                setEnd (notes[i], removed.end());

        notes.erase (notes.begin() + cell.noteIndex);
    }
    else if (cell.kind == Cell::Kind::off)
    {
        auto& ended = notes[(size_t) cell.noteIndex];
        setEnd (ended, nextNoteStart (notes, grid, where.column, ended.start, where.loopLength));
    }
}

void setVelocity (NoteList& notes, Position where, int velocity)
{
    const auto grid = layoutFor (notes, where);
    const auto& cell = grid.at (where.row, where.column);

    if (cell.kind == Cell::Kind::note)
    {
        pinColumns (notes, grid);
        notes[(size_t) cell.noteIndex].velocity = juce::jlimit (1, 127, velocity);
    }
}

void setFx (NoteList& notes, Position where, char fx, int value)
{
    const auto grid = layoutFor (notes, where);
    const auto& cell = grid.at (where.row, where.column);

    if (cell.kind != Cell::Kind::note)
        return;

    pinColumns (notes, grid);

    auto& note = notes[(size_t) cell.noteIndex];
    note.fx = fx;
    note.fxValue = fx != 0 ? juce::jlimit (0, 99, value) : 0;
    note.fxRow = where.step;
}

void setDelay (NoteList& notes, Position where, int delay)
{
    const auto grid = layoutFor (notes, where);
    const auto& cell = grid.at (where.row, where.column);

    if (cell.kind != Cell::Kind::note)
        return;

    pinColumns (notes, grid);

    auto& note = notes[(size_t) cell.noteIndex];
    const auto oldStart = note.start;
    const auto end = note.end();
    const auto newStart = (where.row + juce::jlimit (0, 99, delay) / 100.0) * where.step;

    // La nota prima, se arrivava fin qui, continua ad arrivare fin qui
    for (size_t i = 0; i < notes.size(); ++i)
        if (grid.columnOfNote[i] == where.column && (int) i != cell.noteIndex
            && notes[i].start < oldStart && std::abs (notes[i].end() - oldStart) < touching)
            setEnd (notes[i], newStart);

    note.start = newStart;
    setEnd (note, end);
}

}
