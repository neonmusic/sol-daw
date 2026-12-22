#include "NoteEditing.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace NoteEditing
{

bool hasSelection (const NoteList& notes)
{
    return std::any_of (notes.begin(), notes.end(), [] (const MidiNote& note) { return note.selected; });
}

void selectAll (NoteList& notes, bool shouldBeSelected)
{
    for (auto& note : notes)
        note.selected = shouldBeSelected;
}

void removeSelected (NoteList& notes)
{
    notes.erase (std::remove_if (notes.begin(), notes.end(), [] (const MidiNote& note) { return note.selected; }),
                 notes.end());
}

void shiftSelected (NoteList& notes, double beats)
{
    if (! hasSelection (notes))
        return;

    auto earliest = std::numeric_limits<double>::max();

    for (const auto& note : notes)
        if (note.selected)
            earliest = std::min (earliest, note.start);

    beats = std::max (beats, -earliest);

    for (auto& note : notes)
        if (note.selected)
            note.start += beats;
}

void transposeSelected (NoteList& notes, int semitones)
{
    auto lowest = 127, highest = 0;
    auto any = false;

    for (const auto& note : notes)
    {
        if (note.selected)
        {
            lowest = std::min (lowest, note.pitch);
            highest = std::max (highest, note.pitch);
            any = true;
        }
    }

    if (! any)
        return;

    semitones = std::clamp (semitones, -lowest, 127 - highest);

    for (auto& note : notes)
        if (note.selected)
            note.pitch += semitones;
}

NoteList copySelected (const NoteList& notes)
{
    NoteList copied;

    for (const auto& note : notes)
        if (note.selected)
            copied.push_back (note);

    if (copied.empty())
        return copied;

    const auto earliest = std::min_element (copied.begin(), copied.end(),
                                            [] (const MidiNote& a, const MidiNote& b) { return a.start < b.start; })->start;

    for (auto& note : copied)
    {
        note.start -= earliest;
        note.selected = false;
    }

    return copied;
}

void paste (NoteList& notes, const NoteList& clipboard, double atBeat)
{
    selectAll (notes, false);

    for (auto note : clipboard)
    {
        note.start += std::max (0.0, atBeat);
        note.selected = true;
        notes.push_back (note);
    }
}

void duplicateSelected (NoteList& notes, double gridStep)
{
    const auto copied = copySelected (notes);

    if (copied.empty())
        return;

    auto earliest = std::numeric_limits<double>::max();
    auto latestEnd = 0.0;

    for (const auto& note : notes)
    {
        if (note.selected)
        {
            earliest = std::min (earliest, note.start);
            latestEnd = std::max (latestEnd, note.end());
        }
    }

    auto span = latestEnd - earliest;

    if (gridStep > 0.0)
        span = std::ceil (span / gridStep - 1.0e-9) * gridStep;

    paste (notes, copied, earliest + span);
}

void quantizeSelected (NoteList& notes, double gridStep)
{
    if (gridStep <= 0.0)
        return;

    for (auto& note : notes)
        if (note.selected)
            note.start = std::max (0.0, std::round (note.start / gridStep) * gridStep);
}

}
