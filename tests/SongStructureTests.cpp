// Test della struttura del brano: ogni stile ha le sue parti (niente Chorus nell'elettronica, niente Drop in una
// canzone); i modelli riempiono la corsia senza buchi; le parti che tornano si numerano (Drop, Drop 2); i colori
// seguono il ruolo; aggiungere, spostare, allungare e duplicare senza mai salire sulle vicine; il brano ricorda tutto
// (e un brano vecchio non ha la struttura), anche gli appunti delle parti; Sol la legge, appunti compresi.

#include "../src/AudioEngine.h"
#include "../src/ProjectFile.h"
#include "../src/SolBridge.h"
#include "../src/SongStructure.h"
#include "TestCheck.h"

namespace
{
    using namespace SongStructure;

    const Template* templateNamed (Style style, const juce::String& name)
    {
        for (const auto& each : templatesOf (style))
            if (each.name == name)
                return &each;

        return nullptr;
    }

    bool noOverlaps (const Structure& structure)
    {
        for (size_t i = 1; i < structure.sections.size(); ++i)
            if (structure.sections[i].startBar < structure.sections[i - 1].endBar())
                return false;

        return true;
    }
}

void runSongStructureTests()
{
    std::cout << "\nStruttura del brano\n";

    {
        const auto& song = partsOf (Style::song);
        const auto& electronic = partsOf (Style::electronic);
        const auto& hiphop = partsOf (Style::hiphop);
        check (song.contains ("Chorus") && ! song.contains ("Drop") && electronic.contains ("Drop") && electronic.contains ("Build-up")
                   && ! electronic.contains ("Chorus") && hiphop.contains ("Hook") && ! hiphop.contains ("Drop") && partsOf (Style::free).contains ("Drop")
                   && partsOf (Style::free).contains ("Chorus"),
               "Ogni stile ha le sue parti: Song il Chorus, Electronic il Drop, Hip-hop l'Hook, Free tutte");
    }

    {
        auto every = true;
        auto count = 0;

        for (int s = 0; s < numStyles; ++s)
            for (const auto& each : templatesOf ((Style) s))
            {
                Structure structure;
                fill (structure, each);
                auto bars = 0;

                for (const auto& [kind, length] : each.parts)
                {
                    bars += length;
                    every = every && partsOf ((Style) s).contains (kind);
                }

                every = every && noOverlaps (structure) && structure.sections.front().startBar == 0 && structure.endBar() == bars;
                ++count;
            }

        check (every && count == 13 && templateNamed (Style::electronic, "Liquid DnB") != nullptr
                   && templateNamed (Style::electronic, "Synthwave") != nullptr && templateNamed (Style::song, "Synthwave") != nullptr && templatesOf (Style::free).empty(),
               "Gli " + juce::String (count) + " modelli riempiono il brano dalla battuta 1, senza buchi, con le parti del loro stile");
    }

    {
        Structure structure;
        fill (structure, *templateNamed (Style::electronic, "EDM"));
        juce::StringArray names;

        for (int i = 0; i < (int) structure.sections.size(); ++i)
            names.add (structure.displayName (i));

        check (names.joinIntoString (", ") == "Intro, Build-up, Drop, Breakdown, Build-up 2, Drop 2, Outro",
               "Le parti che tornano si numerano: " + names.joinIntoString (", "));

        structure.sections[2].name = "Drop with violin";
        check (structure.displayName (2) == "Drop with violin" && structure.displayName (5) == "Drop",
               "Un nome scritto resta com'è, e non conta nella numerazione");
    }

    {
        check (colourOf ("Chorus") == colourOf ("Drop") && colourOf ("Drop") == colourOf ("Hook") && colourOf ("Verse") == colourOf ("Groove")
                   && colourOf ("Build-up") == colourOf ("Pre-Chorus") && colourOf ("Verse") != colourOf ("Chorus") && colourOf ("Intro") == colourOf ("Outro"),
               "I colori seguono il ruolo: Chorus, Drop e Hook uguali; Verse e Groove uguali; Build-up e Pre-Chorus uguali");
    }

    {
        Structure structure;
        const auto first = structure.add ("Intro", 0, 8);
        const auto second = structure.add ("Drop", 12, 8);
        const auto squeezed = structure.add ("Build-up", 8, 8);   // c'è posto solo per 4 battute
        const auto taken = structure.add ("Verse", 14);           // dentro il Drop
        check (first == 0 && second == 1 && squeezed == 1 && taken == -1 && structure.sections[1].bars == 4 && noOverlaps (structure)
                   && structure.displayName (1) == "Build-up" && structure.sectionAt (13) == 2,
               "Aggiungere: in ordine, non oltre la parte dopo, mai sopra un'altra");

        structure.move (0, 10);   // l'Intro non può salire sul Build-up
        const auto blocked = structure.sections[0].startBar == 0;
        structure.move (2, 40);   // il Drop, l'ultimo, va dove vuole
        const auto free = structure.sections[2].startBar == 40;
        structure.setEnd (1, 30); // il Build-up si allunga fino al Drop (ora a 40)
        const auto longer = structure.sections[1].endBar() == 30;
        structure.setEnd (1, 60); // ma non oltre
        const auto stopped = structure.sections[1].endBar() == 40;
        structure.setStart (1, 2); // né prima della fine dell'Intro
        const auto left = structure.sections[1].startBar == 8;
        structure.setEnd (0, -5);  // una parte è lunga almeno una battuta
        check (blocked && free && longer && stopped && left && structure.sections[0].bars == 1 && noOverlaps (structure),
               "Spostare e allungare: a battute intere, senza salire sulle vicine, almeno una battuta");
    }

    {
        Structure structure;
        fill (structure, *templateNamed (Style::song, "Pop"));
        const auto before = structure.endBar();
        const auto chorusBars = structure.sections[3].bars;
        structure.duplicate (3);
        check (structure.sections.size() == 11 && structure.sections[4].kind == "Chorus" && structure.sections[4].startBar == structure.sections[3].endBar()
                   && structure.endBar() == before + chorusBars && noOverlaps (structure),
               "Duplicare: la copia subito dopo, le parti che seguono vanno avanti");

        structure.remove (4);
        check (structure.sections.size() == 10 && structure.endBar() == before + chorusBars, "Eliminare una parte: le altre restano dove sono");
    }

    {
        ProjectData project;
        project.structure.visible = true;
        project.structure.styleChosen = true;
        project.structure.style = Style::electronic;
        fill (project.structure, *templateNamed (Style::electronic, "Techno"));
        project.structure.sections[1].name = "Main groove";
        project.structure.sections[2].colour = 0xff235a66;
        project.structure.sections[0].notes = "warm pad + vinyl, no kick\nremember the vocal sample";
        const auto xml = ProjectFile::toXml (project);
        const auto read = ProjectFile::fromXml (*xml);
        const auto& loaded = read->structure;
        check (read.has_value() && loaded.visible && loaded.styleChosen && loaded.style == Style::electronic && loaded.sections.size() == 7
                   && loaded.sections[1].name == "Main groove" && loaded.sections[2].colour == 0xff235a66u && loaded.sections[4].kind == "Drop"
                   && loaded.endBar() == project.structure.endBar() && loaded.sections[0].notes == project.structure.sections[0].notes
                   && loaded.sections[1].notes.isEmpty(),
               "Il brano ricorda la struttura: aperta, lo stile, le parti, i nomi, i colori e gli appunti (anche su più righe)");

        const auto told = describe (loaded);
        check (told.contains ("Francesco's notes on this part: warm pad + vinyl, no kick / remember the vocal sample"),
               "Sol legge gli appunti della parte (le righe separate da /)");

        // Un file con due parti una sopra l'altra: la prima si accorcia
        auto* element = xml->getChildByName ("Structure");
        element->getChildElement (1)->setAttribute ("start", 10);
        const auto fixed = ProjectFile::fromXml (*xml);
        check (fixed.has_value() && noOverlaps (fixed->structure) && fixed->structure.sections[0].bars == 10, "Due parti una sopra l'altra nel file: si sistemano");

        const auto plain = ProjectFile::fromXml (*ProjectFile::toXml (ProjectData {}));
        check (plain.has_value() && ! plain->structure.visible && ! plain->structure.styleChosen && plain->structure.sections.empty()
                   && ProjectFile::toXml (ProjectData {})->getChildByName ("Structure") == nullptr,
               "Un brano senza struttura: niente corsia, e nel file non si scrive niente");
    }

    {
        AudioEngine engine;
        engine.prepareToPlay (512, 48000.0);
        const auto without = SolBridge::describe (engine, {});
        engine.structure.styleChosen = true;
        engine.structure.style = Style::electronic;
        fill (engine.structure, *templateNamed (Style::electronic, "EDM"));
        const auto with = SolBridge::describe (engine, {});
        check (without.contains ("hasn't marked the song structure") && with.contains ("SONG STRUCTURE") && with.contains ("Electronic")
                   && with.contains ("bars 1-8 (8 bars): Intro") && with.contains ("bars 33-48 (16 bars): Breakdown") && with.contains ("Drop 2"),
               "Sol legge la struttura: lo stile e ogni parte con le sue battute");

        AudioEngine other;
        other.applyProject (engine.captureProject());
        check (other.structure.sections.size() == 7 && other.structure.style == Style::electronic, "Il motore la salva e la riapre con il brano");
    }
}
