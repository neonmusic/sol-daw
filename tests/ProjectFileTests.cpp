// Test del file di progetto .soldaw: salvataggio, rilettura, copia di sicurezza, file non validi.

#include "../src/ProjectFile.h"
#include "TestCheck.h"

void runProjectFileTests()
{
    // Tutto in una cartella temporanea, cancellata alla fine
    const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory)
                            .getNonexistentChildFile ("SolDawTests", "", false);
    folder.createDirectory();
    const auto file = folder.getChildFile ("Prova.soldaw");

    std::cout << "Progetto: salva e riapri\n";
    {
        ProjectData original;
        original.bpm = 97.0;
        original.loopEnabled = false;
        original.loopLengthBeats = 32.0;
        original.loopStartBeats = 8.0;
        original.metronomeEnabled = false;
        original.selectedTrack = 1;
        original.armedTrack = -1;

        TrackData bass;
        bass.name = "Basso";
        bass.colour = 0xffe0844f;
        Clip clip;
        clip.name = "Giro";
        clip.start = 8.0;
        clip.length = 6.0;
        clip.loopLength = 4.0;
        clip.offset = 2.0;
        clip.colour = 0xff6fcf6f;
        clip.notes = { { 60, 0.0, 0.25, 100 }, { 64, 1.5, 0.125, 90 }, { 67, 3.0, 2.0, 127 } };
        clip.notes[1].trackerColumn = 2;
        clip.showInTracker = true;
        bass.clips.push_back (clip);
        bass.instrumentState = std::make_unique<juce::XmlElement> ("SolSynth1");
        bass.instrumentState->setAttribute ("prova", 42);

        TrackData empty;
        empty.name = "Vuota";

        original.tracks.push_back (std::move (bass));
        original.tracks.push_back (std::move (empty));

        check (ProjectFile::save (*ProjectFile::toXml (original), file, true), "il file viene scritto");

        const auto xml = ProjectFile::load (file);
        const auto loaded = xml != nullptr ? ProjectFile::fromXml (*xml) : std::optional<ProjectData>();
        check (loaded.has_value(), "il file viene riletto");

        if (loaded.has_value())
        {
            check (juce::exactlyEqual (loaded->bpm, 97.0), "BPM uguale");
            check (! loaded->loopEnabled && juce::exactlyEqual (loaded->loopLengthBeats, 32.0) && juce::exactlyEqual (loaded->loopStartBeats, 8.0),
                   "loop uguale (anche dove comincia)");
            check (! loaded->metronomeEnabled, "metronomo uguale");

            check (loaded->tracks.size() == 2 && loaded->selectedTrack == 1 && loaded->armedTrack == -1,
                   "2 tracce, scelta la seconda, nessuna armata");

            if (loaded->tracks.size() == 2)
            {
                const auto& loadedBass = loaded->tracks[0];
                check (loadedBass.name == "Basso" && loadedBass.colour == 0xffe0844f && loaded->tracks[1].name == "Vuota"
                         && loaded->tracks[1].clips.empty(),
                       "nomi, colori e traccia vuota uguali");

                const auto& a = original.tracks[0].clips[0];
                const auto& b = loadedBass.clips.size() == 1 ? loadedBass.clips[0] : Clip {};
                check (b.name == "Giro" && juce::exactlyEqual (b.start, a.start) && juce::exactlyEqual (b.length, a.length)
                         && juce::exactlyEqual (b.offset, a.offset) && juce::exactlyEqual (b.loopLength, a.loopLength)
                         && b.colour == a.colour,
                       "il clip ha nome, colore, posizione, lunghezza, giro e inizio uguali");

                auto sameNotes = b.notes.size() == a.notes.size();

                for (size_t i = 0; sameNotes && i < a.notes.size(); ++i)
                    sameNotes = a.notes[i].pitch == b.notes[i].pitch && a.notes[i].velocity == b.notes[i].velocity
                             && juce::exactlyEqual (a.notes[i].start, b.notes[i].start)
                             && juce::exactlyEqual (a.notes[i].length, b.notes[i].length);

                check (sameNotes, "le 3 note del clip sono identiche");
                check (b.showInTracker && b.notes.size() == 3 && b.notes[0].trackerColumn == -1 && b.notes[1].trackerColumn == 2,
                       "il clip si riapre nel Tracker e le note restano nelle loro colonne");
                check (loadedBass.instrumentState != nullptr && loadedBass.instrumentState->getIntAttribute ("prova") == 42, "stato del synth uguale");
            }
        }
    }

    std::cout << "Progetto: copia di sicurezza\n";
    {
        ProjectData second;
        second.bpm = 140.0;
        check (ProjectFile::save (*ProjectFile::toXml (second), file, true), "secondo salvataggio");

        const auto backup = file.withFileExtension ("soldaw.bak");
        const auto backupXml = ProjectFile::load (backup);
        const auto backupProject = backupXml != nullptr ? ProjectFile::fromXml (*backupXml) : std::optional<ProjectData>();

        check (backupProject.has_value() && juce::exactlyEqual (backupProject->bpm, 97.0), "il .bak contiene la versione precedente (97 BPM)");
    }

    std::cout << "Progetto: file non validi\n";
    {
        check (! ProjectFile::fromXml (juce::XmlElement ("AltroFormato")).has_value(), "un XML qualsiasi viene rifiutato");

        juce::XmlElement future ("SolDawProject");
        future.setAttribute ("version", ProjectFile::currentVersion + 1);
        check (! ProjectFile::fromXml (future).has_value(), "un progetto di una versione futura viene rifiutato");

        juce::XmlElement wild ("SolDawProject");
        wild.setAttribute ("version", 2);
        wild.createNewChildElement ("Transport")->setAttribute ("bpm", 9999.0);
        auto* wildClip = wild.createNewChildElement ("Track")->createNewChildElement ("Clip");
        wildClip->setAttribute ("start", -10.0);
        wildClip->setAttribute ("length", -3.0);
        auto* note = wildClip->createNewChildElement ("Note");
        note->setAttribute ("pitch", 500);
        note->setAttribute ("length", -3.0);
        const auto fixed = ProjectFile::fromXml (wild);
        const auto* fixedClip = fixed.has_value() && fixed->tracks.size() == 1 && fixed->tracks[0].clips.size() == 1
                                  ? &fixed->tracks[0].clips[0] : nullptr;

        check (fixed.has_value() && juce::exactlyEqual (fixed->bpm, 300.0) && fixedClip != nullptr
                 && fixedClip->start >= 0.0 && fixedClip->length > 0.0
                 && fixedClip->notes.size() == 1 && fixedClip->notes[0].pitch == 127 && fixedClip->notes[0].length > 0.0,
               "valori assurdi vengono riportati nei limiti");
    }

    std::cout << "Progetto: file della versione 1\n";
    {
        // Com'erano i brani prima dei clip: le note direttamente nella traccia
        juce::XmlElement old ("SolDawProject");
        old.setAttribute ("version", 1);
        auto* track = old.createNewChildElement ("Track");

        for (const auto& [pitch, start] : { std::pair { 60, 0.0 }, std::pair { 64, 5.0 } })
        {
            auto* element = track->createNewChildElement ("Note");
            element->setAttribute ("pitch", pitch);
            element->setAttribute ("start", start);
            element->setAttribute ("length", 1.0);
        }

        old.createNewChildElement ("Instrument")->createNewChildElement ("SolSynth1")->setAttribute ("prova", 7);
        const auto converted = ProjectFile::fromXml (old);
        const auto* clip = converted.has_value() && converted->tracks.size() == 1 && converted->tracks[0].clips.size() == 1
                             ? &converted->tracks[0].clips[0] : nullptr;

        check (clip != nullptr && clip->notes.size() == 2 && juce::exactlyEqual (clip->start, 0.0)
                 && juce::exactlyEqual (clip->length, 8.0),
               "un brano della versione 1 diventa una traccia con un clip di 2 battute");
        check (converted.has_value() && ! converted->tracks.empty() && converted->tracks[0].instrumentState != nullptr
                 && converted->tracks[0].instrumentState->getIntAttribute ("prova") == 7,
               "il suono del synth del brano vecchio resta");
    }

    folder.deleteRecursively();
}
