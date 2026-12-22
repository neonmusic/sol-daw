// Test dei menu: l'elenco dei brani recenti (ordine, doppioni, al massimo 10, file spariti), Incolla dei clip
// (posto giusto, numero nuovo, copre quello che c'era, si annulla) e l'elenco delle scorciatoie di Aiuto.
// I file vanno in una cartella temporanea, cancellata alla fine.

#include <set>
#include "../src/AudioEngine.h"
#include "../src/ClipEditing.h"
#include "../src/RecentProjects.h"
#include "../src/Shortcuts.h"
#include "TestCheck.h"

void runMenuTests()
{
    std::cout << "Menu: brani recenti\n";
    {
        const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory)
                                .getNonexistentChildFile ("SolDawRecenti", "", false);
        folder.createDirectory();

        juce::Array<juce::File> songs;

        for (int i = 0; i < 12; ++i)
        {
            songs.add (folder.getChildFile ("brano" + juce::String (i) + ".soldaw"));
            songs.getLast().replaceWithText ("prova");
        }

        juce::String saved;
        saved = RecentProjects::add (saved, songs[0]);
        saved = RecentProjects::add (saved, songs[1]);
        saved = RecentProjects::add (saved, songs[0]);
        auto recent = RecentProjects::existing (saved);
        check (recent.size() == 2 && recent[0] == songs[0] && recent[1] == songs[1],
               "il brano aperto per ultimo va in cima, senza doppioni");

        for (const auto& song : songs)
            saved = RecentProjects::add (saved, song);

        recent = RecentProjects::existing (saved);
        check (recent.size() == RecentProjects::maxProjects && recent[0] == songs[11] && ! recent.contains (songs[0]),
               "al massimo 10 brani: i più vecchi escono dall'elenco");

        songs[11].deleteFile();
        recent = RecentProjects::existing (saved);
        check (recent.size() == RecentProjects::maxProjects - 1 && recent[0] == songs[10],
               "un brano cancellato non compare più");

        check (RecentProjects::existing ({}).isEmpty() && RecentProjects::existing ("non/un/percorso\n\n").isEmpty(),
               "un elenco vuoto o rovinato non dà brani");

        folder.deleteRecursively();
    }

    std::cout << "Menu: incolla dei clip\n";
    {
        AudioEngine engine;
        auto& track = engine.getTrack (0).midi;

        Clip original;
        original.id = newClipId();
        original.start = 0.0;
        original.length = 8.0;
        original.loopLength = 8.0;
        original.notes = { { 60, 0.0, 1.0, 100 }, { 64, 2.0, 1.0, 90 } };

        Clip other = original;
        other.id = newClipId();
        other.start = 16.0;
        other.notes = { { 48, 0.0, 4.0, 80 } };
        track.setClips ({ original, other });

        const auto pastedId = newClipId();
        engine.history.beginEdit (track);
        track.setClips (ClipEditing::paste (track.getClips(), original, 16.0, pastedId));

        const auto* pasted = ClipEditing::find (track.getClips(), pastedId);
        check (pasted != nullptr && std::abs (pasted->start - 16.0) < 1.0e-9 && pasted->notes.size() == 2
                   && ClipEditing::find (track.getClips(), original.id) != nullptr,
               "Incolla mette una copia con le stesse note dove si vuole, l'originale resta");
        check (ClipEditing::find (track.getClips(), other.id) == nullptr,
               "il clip incollato copre quello che c'era nello stesso punto");

        engine.history.undo();
        check (ClipEditing::find (track.getClips(), pastedId) == nullptr && ClipEditing::find (track.getClips(), other.id) != nullptr,
               "Annulla toglie il clip incollato e rimette quello di prima");

        const auto clamped = ClipEditing::paste ({}, original, -3.0, newClipId());
        check (clamped.size() == 1 && std::abs (clamped[0].start) < 1.0e-9, "non si incolla prima dell'inizio del brano");
    }

    std::cout << "Menu: scorciatoie di Aiuto\n";
    {
        const auto& all = Shortcuts::all();
        auto complete = ! all.empty();
        std::set<std::string> groupsSeen, actions;
        auto contiguous = true;

        for (size_t i = 0; i < all.size(); ++i)
        {
            complete = complete && *all[i].group != 0 && *all[i].action != 0 && *all[i].keys != 0;

            if (i == 0 || std::string (all[i].group) != all[i - 1].group)
                contiguous = contiguous && groupsSeen.insert (all[i].group).second;

            actions.insert (std::string (all[i].group) + "/" + all[i].action);
        }

        check (complete && contiguous && actions.size() == all.size(),
               "ogni scorciatoia ha gruppo, azione e tasti; ogni gruppo sta tutto insieme, senza doppioni ("
                   + juce::String ((int) all.size()) + " scorciatoie)");
    }
}
