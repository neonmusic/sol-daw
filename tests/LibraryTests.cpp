// Test della Libreria: quali file si vedono, i brani, la ricerca e i plugin.
// Tutto in una cartella temporanea, cancellata alla fine.

#include "../src/LibraryFiles.h"
#include "TestCheck.h"

namespace
{
    juce::File makeFile (const juce::File& folder, const juce::String& path)
    {
        auto file = folder.getChildFile (path);
        file.getParentDirectory().createDirectory();
        file.replaceWithText ("prova");
        return file;
    }

    juce::StringArray namesOf (const juce::Array<juce::File>& files)
    {
        juce::StringArray names;

        for (const auto& file : files)
            names.add (file.getFileName());

        return names;
    }
}

void runLibraryTests()
{
    const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory)
                            .getNonexistentChildFile ("SolDawLibreria", "", false);
    folder.createDirectory();

    std::cout << "Libreria: cartelle e brani\n";
    {
        makeFile (folder, "Batteria/Loop 2.wav");
        makeFile (folder, "Batteria/Loop 10.wav");
        makeFile (folder, "Batteria/.nascosta/Segreto.wav");
        makeFile (folder, "Amen break.WAV");
        makeFile (folder, "giro.mid");
        makeFile (folder, "appunti.txt");
        makeFile (folder, ".nascosto.wav");
        folder.getChildFile ("Archivio").createDirectory();

        const auto names = namesOf (LibraryFiles::childrenOf (folder));
        check (names.joinIntoString ("|") == "Archivio|Batteria|Amen break.WAV|giro.mid",
               "prima le cartelle, poi audio e MIDI; niente file nascosti né di altri tipi");

        const auto drums = namesOf (LibraryFiles::childrenOf (folder.getChildFile ("Batteria")));
        check (drums.joinIntoString ("|") == "Loop 2.wav|Loop 10.wav", "i numeri nei nomi sono in ordine naturale (2 prima di 10)");

        check (LibraryFiles::kindOf (folder.getChildFile ("Amen break.WAV")) == LibraryFiles::Kind::audio
                 && LibraryFiles::kindOf (folder.getChildFile ("giro.mid")) == LibraryFiles::Kind::midi
                 && LibraryFiles::kindOf (folder.getChildFile ("Batteria")) == LibraryFiles::Kind::folder,
               "il tipo di ogni file viene riconosciuto");
    }
    {
        const auto songs = folder.getChildFile ("Brani");
        auto old = makeFile (songs, "Vecchio.soldaw");
        auto recent = makeFile (songs, "Nuovo.soldaw");
        makeFile (songs, "Nuovo.soldaw.bak");
        makeFile (songs, ".autosave.soldaw");

        old.setLastModificationTime (juce::Time::getCurrentTime() - juce::RelativeTime::days (2));
        recent.setLastModificationTime (juce::Time::getCurrentTime() - juce::RelativeTime::hours (1));

        check (namesOf (LibraryFiles::songsIn (songs)).joinIntoString ("|") == "Nuovo.soldaw|Vecchio.soldaw",
               "i brani sono in ordine dal più recente, senza autosave e copie .bak");
    }

    std::cout << "Libreria: ricerca\n";
    {
        const auto loops = namesOf (LibraryFiles::search ({ folder }, "loop", 100));
        check (loops.joinIntoString ("|") == "Loop 2.wav|Loop 10.wav",
               "la ricerca trova i file anche nelle sottocartelle, ma non in quelle nascoste");

        check (LibraryFiles::search ({ folder }, "AMEN", 100).size() == 1, "maiuscole e minuscole non contano");
        check (LibraryFiles::search ({ folder }, "appunti", 100).isEmpty(), "i file di altri tipi non si trovano");
        check (LibraryFiles::search ({ folder }, "   ", 100).isEmpty(), "una ricerca vuota non trova niente");
        check (LibraryFiles::search ({ folder }, "o", 2).size() == 2, "la ricerca si ferma al numero massimo di risultati");
        check (LibraryFiles::search ({ folder }, "loop", 100, [] { return true; }).isEmpty(), "la ricerca si può interrompere");
    }

    std::cout << "Libreria: plugin\n";
    {
        const auto vst3 = folder.getChildFile ("plugin/vst3");
        const auto lv2 = folder.getChildFile ("plugin/lv2");
        makeFile (vst3, "Riverbero.vst3/Contents/x86_64-linux/Riverbero.so");
        makeFile (vst3, "Produttore/Delay.vst3/Contents/x86_64-linux/Delay.so");
        makeFile (lv2, "Compressore.lv2/manifest.ttl");
        makeFile (lv2, "Riverbero.lv2/manifest.ttl");
        makeFile (folder, "plugin/copia/Riverbero.vst3/Contents/x86_64-linux/Riverbero.so");

        const auto plugins = LibraryFiles::findPlugins ({ vst3, lv2, folder.getChildFile ("plugin/copia"), folder.getChildFile ("non esiste") });
        juce::StringArray found;

        for (const auto& plugin : plugins)
            found.add (plugin.name + " " + plugin.format);

        check (found.joinIntoString ("|") == "Compressore LV2|Delay VST3|Riverbero LV2|Riverbero VST3",
               "VST3 e LV2 trovati anche nelle sottocartelle, in ordine, senza doppioni");
    }

    folder.deleteRecursively();
}
