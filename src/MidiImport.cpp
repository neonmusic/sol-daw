#include "MidiImport.h"
#include "Transport.h"

namespace MidiImport
{

NoteList notesFrom (const juce::MidiFile& file)
{
    NoteList notes;

    // Di solito il tempo è in "tick" per semiminima; nei rari file a tempo SMPTE è in secondi (a 120 BPM)
    auto source = file;
    auto unitsPerBeat = (double) file.getTimeFormat();

    if (unitsPerBeat <= 0.0)
    {
        source.convertTimestampTicksToSeconds();
        unitsPerBeat = 0.5;
    }

    for (int t = 0; t < source.getNumTracks(); ++t)
    {
        juce::MidiMessageSequence sequence (*source.getTrack (t));
        sequence.updateMatchedPairs();

        for (int i = 0; i < sequence.getNumEvents(); ++i)
        {
            const auto* event = sequence.getEventPointer (i);

            if (! event->message.isNoteOn())
                continue;

            MidiNote note;
            note.pitch = event->message.getNoteNumber();
            note.velocity = juce::jlimit (1, 127, (int) event->message.getVelocity());
            note.start = std::max (0.0, event->message.getTimeStamp() / unitsPerBeat);

            const auto end = event->noteOffObject != nullptr ? event->noteOffObject->message.getTimeStamp() / unitsPerBeat
                                                             : note.start + 0.25;
            note.length = std::max (1.0 / 64.0, end - note.start);
            notes.push_back (note);
        }
    }

    std::stable_sort (notes.begin(), notes.end(), [] (const MidiNote& a, const MidiNote& b)
    {
        return a.start < b.start || (juce::exactlyEqual (a.start, b.start) && a.pitch < b.pitch);
    });

    return notes;
}

std::optional<NoteList> readNotes (const juce::File& file)
{
    juce::FileInputStream stream (file);
    juce::MidiFile midiFile;

    if (! stream.openedOk() || ! midiFile.readFrom (stream))
        return std::nullopt;

    return notesFrom (midiFile);
}

std::optional<double> tempoOf (const juce::MidiFile& file)
{
    juce::MidiMessageSequence tempos;
    file.findAllTempoEvents (tempos);

    if (tempos.getNumEvents() == 0)
        return std::nullopt;

    const auto secondsPerBeat = tempos.getEventPointer (0)->message.getTempoSecondsPerQuarterNote();

    if (secondsPerBeat <= 0.0)
        return std::nullopt;

    return juce::jlimit (20.0, 400.0, 60.0 / secondsPerBeat);
}

std::vector<TempoMap::Point> tempoChangesOf (const juce::MidiFile& file)
{
    juce::MidiMessageSequence tempos;
    file.findAllTempoEvents (tempos);
    const auto ticksPerBeat = file.getTimeFormat();
    std::vector<TempoMap::Point> steps;

    for (int i = 0; i < tempos.getNumEvents(); ++i)
    {
        const auto& message = tempos.getEventPointer (i)->message;
        const auto secondsPerBeat = message.getTempoSecondsPerQuarterNote();

        if (secondsPerBeat <= 0.0)
            continue;

        // Nei file a tempo SMPTE conta solo il primo
        const auto beat = ticksPerBeat > 0 ? message.getTimeStamp() / ticksPerBeat : 0.0;
        const auto bpm = juce::jlimit (TempoMap::minimumBpm, TempoMap::maximumBpm, 60.0 / secondsPerBeat);

        if (! steps.empty() && beat - steps.back().beat < 1.0e-6)
            steps.back().bpm = bpm; // sullo stesso battito vince l'ultimo
        else if (steps.empty() || std::abs (bpm - steps.back().bpm) > 1.0e-6)
            steps.push_back ({ steps.empty() ? 0.0 : beat, bpm, false });
    }

    // Le scalette fitte tornano rampe: dal primo scalino all'ultimo
    std::vector<TempoMap::Point> points;
    const auto direction = [&steps] (size_t i) { return steps[i + 1].bpm > steps[i].bpm ? 1 : -1; };

    for (size_t i = 0; i < steps.size();)
    {
        auto last = i;

        while (last + 1 < steps.size() && steps[last + 1].beat - steps[last].beat <= 1.0 + 1.0e-9 && direction (last) == direction (i))
            ++last;

        if (last - i >= 3)
        {
            // Ogni scalino è il tempo a metà del suo tratto: la rampa parte mezzo scalino prima
            auto start = steps[i];
            start.bpm = juce::jlimit (TempoMap::minimumBpm, TempoMap::maximumBpm, start.bpm - (steps[i + 1].bpm - start.bpm) * 0.5);
            points.push_back (start);
            points.push_back ({ steps[last].beat, steps[last].bpm, true });
            i = last + 1;
        }
        else
        {
            points.push_back (steps[i]);
            ++i;
        }
    }

    return points;
}

TempoMap placedTempo (const TempoMap& song, const std::vector<TempoMap::Point>& fileChanges, double startBeat)
{
    std::vector<TempoMap::Point> points;

    for (const auto& point : song.getPoints())
        if (point.beat < startBeat - 1.0e-6 || point.beat < 1.0e-9)
            points.push_back (point);

    for (auto point : fileChanges)
    {
        point.beat += startBeat;
        point.ramp = point.ramp && point.beat > startBeat + 1.0e-9; // dove comincia il file il tempo salta
        points.push_back (point);
    }

    return TempoMap (std::move (points));
}

std::vector<TempoMap::Point> readTempoChanges (const juce::File& file)
{
    juce::FileInputStream stream (file);
    juce::MidiFile midiFile;

    if (! stream.openedOk() || ! midiFile.readFrom (stream))
        return {};

    return tempoChangesOf (midiFile);
}

std::optional<double> readTempo (const juce::File& file)
{
    juce::FileInputStream stream (file);
    juce::MidiFile midiFile;

    if (! stream.openedOk() || ! midiFile.readFrom (stream))
        return std::nullopt;

    return tempoOf (midiFile);
}

Clip makeClip (NoteList notes, const juce::String& name, double startBeat)
{
    const auto bar = (double) Transport::beatsPerBar;
    auto lastEnd = 0.0;

    for (const auto& note : notes)
        lastEnd = std::max (lastEnd, note.end());

    Clip clip;
    clip.id = newClipId();
    clip.name = name.substring (0, 100);
    clip.start = std::max (0.0, startBeat);
    clip.length = std::max (bar, std::ceil (lastEnd / bar - 1.0e-9) * bar);
    clip.loopLength = clip.length;
    clip.notes = std::move (notes);
    return clip;
}

}
