// Test di muto e solo delle colonne del Tracker: quali note suonano, le note non ancora fissate
// in una colonna, M e S dal clip aperto, il brano che se li ricorda.

#include "../src/OpenClip.h"
#include "../src/ProjectFile.h"
#include "../src/TrackerGrid.h"
#include "TestCheck.h"

namespace
{
    MidiNote note (int pitch, double start, double length, int column = -1)
    {
        MidiNote n;
        n.pitch = pitch;
        n.start = start;
        n.length = length;
        n.trackerColumn = column;
        return n;
    }

    // Cassa (36) in colonna 0, rullante (38) in colonna 1, charleston (42) in colonna 2
    Clip drumClip()
    {
        Clip clip;
        clip.id = newClipId();
        clip.length = 4.0;
        clip.loopLength = 4.0;
        clip.notes = { note (36, 0.0, 1.0, 0), note (36, 2.0, 1.0, 0), note (38, 1.0, 0.5, 1), note (38, 3.0, 0.5, 1),
                       note (42, 0.0, 0.5, 2), note (42, 0.5, 0.5, 2) };
        return clip;
    }

    juce::Array<int> pitchesPlayed (const Clip& clip)
    {
        juce::Array<int> pitches;

        for (const auto& n : MidiTrack::notesOnTimeline ({ clip }))
            pitches.addIfNotAlreadyThere (n.pitch);

        pitches.sort();
        return pitches;
    }
}

void runTrackerColumnTests()
{
    std::cout << "Tracker: muto e solo delle colonne\n";
    {
        auto clip = drumClip();
        check (pitchesPlayed (clip) == juce::Array<int> { 36, 38, 42 }, "all'inizio suonano tutte le colonne");

        clip.mutedColumns = { 1 };
        check (pitchesPlayed (clip) == juce::Array<int> { 36, 42 } && clip.isColumnSilent (1) && ! clip.isColumnSilent (0),
               "la colonna 2 in muto non suona");

        clip.mutedColumns = {};
        clip.soloColumns = { 0, 2 };
        check (pitchesPlayed (clip) == juce::Array<int> { 36, 42 }, "con il solo suonano solo le colonne in solo");

        clip.mutedColumns = { 2 };
        check (pitchesPlayed (clip) == juce::Array<int> { 36 }, "una colonna in solo e in muto tace");

        // Note non fissate (scritte nel piano roll): vanno nella colonna dove le mostra il Tracker
        Clip loose;
        loose.id = newClipId();
        loose.notes = { note (60, 0.0, 1.0), note (64, 0.0, 1.0) }; // accordo: due colonne
        const auto columns = TrackerGrid::columnsOf (loose.notes, loose.loopLength, TrackerGrid::defaultStep);
        loose.mutedColumns = { columns[1] };
        check (columns[0] != columns[1] && MidiTrack::notesOnTimeline ({ loose }).size() == 1,
               "anche le note non fissate in una colonna seguono il muto");
    }

    std::cout << "Tracker: M e S dal clip aperto\n";
    {
        EditHistory history;
        MidiTrack track (1);
        Clip clip;
        clip.id = newClipId();
        clip.notes = { note (60, 0.0, 1.0), note (64, 0.0, 1.0) };
        track.setClips ({ clip });

        history.findTrack = [&] (int id) { return id == 1 ? &track : nullptr; };
        OpenClip open (history);
        open.open (1, clip.id);

        open.toggleColumn (1, false, 0.25);
        const auto& changed = track.getClips().front();
        check (changed.mutedColumns == std::vector<int> { 1 } && changed.notes[0].trackerColumn >= 0 && changed.notes[1].trackerColumn >= 0,
               "M accende il muto e fissa ogni nota nella sua colonna");
        check (track.getSnapshot()->size() == 1, "la colonna muta smette subito di suonare");

        open.toggleColumn (1, false, 0.25);
        open.toggleColumn (0, true, 0.25);
        check (track.getClips().front().mutedColumns.empty() && track.getClips().front().soloColumns == std::vector<int> { 0 },
               "di nuovo M spegne il muto; S accende il solo");
    }

    std::cout << "Tracker: muto e solo nel brano\n";
    {
        ProjectData project;
        TrackData data;
        auto clip = drumClip();
        clip.mutedColumns = { 1 };
        clip.soloColumns = { 0, 2 };
        data.clips.push_back (clip);
        project.tracks.push_back (std::move (data));

        const auto loaded = ProjectFile::fromXml (*ProjectFile::toXml (project));
        check (loaded.has_value() && loaded->tracks[0].clips[0].mutedColumns == std::vector<int> { 1 }
                   && loaded->tracks[0].clips[0].soloColumns == std::vector<int> { 0, 2 },
               "muto e solo delle colonne tornano uguali");

        auto xml = ProjectFile::toXml (project);
        xml->getChildByName ("Track")->getChildByName ("Clip")->setAttribute ("mutedColumns", "3 x 99 -1 3");
        const auto odd = ProjectFile::fromXml (*xml);
        check (odd.has_value() && odd->tracks[0].clips[0].mutedColumns == std::vector<int> { 3 }, "valori strani nel file vengono scartati");
    }
}
