#include "NoteRecorder.h"

#include <algorithm>
#include <cmath>

void NoteRecorder::start (NoteList existingNotes, double loopStartBeats, double loopEndBeats)
{
    existing = std::move (existingNotes);

    for (auto& note : existing)
        note.selected = false;

    recorded.clear();
    keys = {};
    pedalDown = false;
    loopStart = loopStartBeats;
    loopEnd = loopEndBeats > loopStartBeats ? loopEndBeats : 0.0;
}

void NoteRecorder::noteOn (int pitch, int velocity, double beat)
{
    if (pitch < 0 || pitch > 127)
        return;

    auto& key = keys[(size_t) pitch];

    if (beat < 0.0)
    {
        if (beat < -anticipationBeats)
        {
            key.ignored = true;
            return;
        }

        beat = 0.0;
    }

    if (key.held)
        endNote (pitch, beat); // stessa nota ripetuta mentre il pedale tiene la precedente

    key = { true, false, false, velocity, beat };
}

void NoteRecorder::noteOff (int pitch, double beat)
{
    if (pitch < 0 || pitch > 127)
        return;

    auto& key = keys[(size_t) pitch];
    key.ignored = false;

    if (! key.held)
        return;

    if (pedalDown)
        key.sustained = true;
    else
        endNote (pitch, beat);
}

void NoteRecorder::sustainPedal (bool isDown, double beat)
{
    pedalDown = isDown;

    if (isDown)
        return;

    for (int pitch = 0; pitch < 128; ++pitch)
        if (keys[(size_t) pitch].held && keys[(size_t) pitch].sustained)
            endNote (pitch, beat);
}

bool NoteRecorder::hasNotes() const
{
    return ! recorded.empty()
        || std::any_of (keys.begin(), keys.end(), [] (const HeldNote& key) { return key.held; });
}

NoteList NoteRecorder::currentNotes (double nowBeat) const
{
    auto notes = existing;
    notes.insert (notes.end(), recorded.begin(), recorded.end());

    for (int pitch = 0; pitch < 128; ++pitch)
        if (keys[(size_t) pitch].held)
            notes.push_back (makeNote (pitch, keys[(size_t) pitch], nowBeat));

    return notes;
}

NoteList NoteRecorder::finish (double endBeat)
{
    for (int pitch = 0; pitch < 128; ++pitch)
        if (keys[(size_t) pitch].held)
            endNote (pitch, endBeat);

    pedalDown = false;

    auto notes = existing;
    notes.insert (notes.end(), recorded.begin(), recorded.end());
    return notes;
}

MidiNote NoteRecorder::makeNote (int pitch, const HeldNote& held, double endBeat) const
{
    MidiNote note;
    note.pitch = pitch;
    note.velocity = std::clamp (held.velocity, 1, 127);
    note.start = held.start;
    note.length = endBeat - held.start;
    note.selected = true;

    // Nel loop ogni giro torna sopra lo stesso tratto; una nota tenuta oltre la fine si ferma lì
    if (loopEnd > 0.0)
    {
        if (note.start >= loopEnd)
            note.start = loopStart + std::fmod (note.start - loopStart, loopEnd - loopStart);

        note.length = std::min (note.length, loopEnd - note.start);
    }

    note.length = std::max (note.length, minimumLength);
    return note;
}

void NoteRecorder::endNote (int pitch, double beat)
{
    auto& key = keys[(size_t) pitch];
    recorded.push_back (makeNote (pitch, key, beat));
    key.held = false;
    key.sustained = false;
}
