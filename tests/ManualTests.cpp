// Test del manuale: i segni dentro il testo (tasti, grassetto, collegamenti), i pezzi di un capitolo,
// l'indice con i capitoli da scrivere, la ricerca, e il manuale vero dentro l'app: ogni capitolo scritto
// (tutti, dall'indice) ha titolo e testo, i collegamenti portano a capitoli dell'indice, F1 trova sempre un capitolo.

#include "../src/Manual.h"
#include "TestCheck.h"

void runManualTests()
{
    using Span = Manual::Span;
    using Block = Manual::Block;

    std::cout << "Manuale: i segni nel testo\n";
    {
        const auto spans = Manual::parseSpans ("Premi [Esc], poi *forte* e {Sol Drum|drum}.");
        check (spans.size() == 7, "testo, tasto, testo, grassetto, testo, collegamento, testo");
        check (spans.size() == 7 && spans[1].kind == Span::Kind::key && spans[1].text == "Esc", "[Esc] è un tasto");
        check (spans.size() == 7 && spans[2].text == ", poi ", "la virgola resta attaccata dopo il tasto");
        check (spans.size() == 7 && spans[3].kind == Span::Kind::bold && spans[3].text == "forte", "*forte* è in grassetto");
        check (spans.size() == 7 && spans[5].kind == Span::Kind::link && spans[5].text == "Sol Drum" && spans[5].target == "drum",
               "{Sol Drum|drum} porta al capitolo drum");

        const auto open = Manual::parseSpans ("3 * 4 e [non chiuso");
        check (open.size() == 1 && open[0].text == "3 * 4 e [non chiuso", "un segno senza chiusura resta testo");
        check (Manual::parseSpans ("[]").size() == 1, "le parentesi vuote restano testo");
    }

    std::cout << "Manuale: un capitolo\n";
    {
        const auto chapter = Manual::parseChapter ("prova",
            "title: Prova\n"
            "where: Pannello in basso\n"
            "see: tracker, drum\n"
            "\n"
            "// una nota che non si vede\n"
            "Prima riga\n"
            "e seconda riga.\n"
            "\n"
            "## Sottotitolo\n"
            "- una voce\n"
            "- un'altra voce\n"
            "> *Prova:* fai\n"
            "> questo.\n"
            "Dopo il riquadro.\n");

        check (chapter.title == "Prova" && chapter.place == "Pannello in basso" && chapter.written, "titolo e dove");
        check (chapter.seeAlso == juce::StringArray ("tracker", "drum"), "vedi anche: tracker e drum");
        check (chapter.blocks.size() == 6, "paragrafo, sottotitolo, due voci, riquadro, paragrafo");

        if (chapter.blocks.size() == 6)
        {
            check (chapter.blocks[0].kind == Block::Kind::paragraph && chapter.blocks[0].spans.size() == 1
                       && chapter.blocks[0].spans[0].text == "Prima riga e seconda riga.",
                   "le righe di seguito fanno un paragrafo; la nota con // non c'è");
            check (chapter.blocks[1].kind == Block::Kind::heading, "## è un sottotitolo");
            check (chapter.blocks[2].kind == Block::Kind::bullet && chapter.blocks[3].kind == Block::Kind::bullet, "- è una voce di elenco");
            check (chapter.blocks[4].kind == Block::Kind::tip && chapter.blocks[4].spans.size() == 2
                       && chapter.blocks[4].spans[1].text == " fai questo.",
                   "le righe > fanno un solo riquadro");
            check (chapter.blocks[5].kind == Block::Kind::paragraph, "dopo il riquadro torna il paragrafo");
        }
    }

    std::cout << "Manuale: l'indice\n";
    {
        const auto manual = Manual::parseManual ("// nota\n# Uno\na | Capitolo A\nb | Capitolo B\n\n# Due\nc | Capitolo C\n",
                                                 [] (const juce::String& id) { return id == "b" ? juce::String ("Testo con la parola Ottava.") : juce::String(); });

        check (manual.size() == 3 && manual[0].group == "Uno" && manual[2].group == "Due", "tre capitoli in due gruppi");
        check (manual.size() == 3 && ! manual[0].written && manual[1].written && manual[1].title == "Capitolo B",
               "senza file non è scritto; il titolo viene dall'indice se il capitolo non lo dice");
        check (Manual::search (manual, "ottava") == juce::StringArray ("b"), "la ricerca non guarda le maiuscole");
        check (Manual::search (manual, "capitolo") == juce::StringArray ("b"), "i capitoli da scrivere non si trovano");
        check (Manual::search (manual, "parola assente").isEmpty(), "servono tutte le parole cercate");
        check (Manual::search (manual, " a ").isEmpty() && Manual::searchWords ("a bb \"cc\"") == juce::StringArray ("bb", "cc"),
               "le parole di una lettera non contano");
    }

    std::cout << "Manuale: i capitoli dentro l'app\n";
    {
        const auto& manual = Manual::chapters();
        check (manual.size() >= 10, "l'indice ha tutti i capitoli");

        for (const auto& chapter : manual)
            check (chapter.written && chapter.title.isNotEmpty() && chapter.shortTitle.isNotEmpty() && chapter.blocks.size() > 5,
                   "il capitolo " + chapter.id + " è scritto");

        check (Manual::find (Manual::firstChapter()) != nullptr, "Primi passi c'è");

        auto linksOk = true;
        juce::String broken;

        for (const auto& chapter : manual)
        {
            auto links = chapter.seeAlso;

            for (const auto& block : chapter.blocks)
                for (const auto& span : block.spans)
                    if (span.kind == Span::Kind::link)
                        links.add (span.target);

            for (const auto& link : links)
            {
                if (link != Manual::shortcutsLink && Manual::find (link) == nullptr)
                {
                    linksOk = false;
                    broken << chapter.id << " -> " << link << " ";
                }
            }
        }

        check (linksOk, "ogni collegamento porta a un capitolo dell'indice " + broken);

        auto placesOk = true;

        for (auto place : { Manual::Place::arrangement, Manual::Place::pianoRoll, Manual::Place::tracker, Manual::Place::sequencer, Manual::Place::synth,
                            Manual::Place::sampler, Manual::Place::drum, Manual::Place::mixer, Manual::Place::reference, Manual::Place::library, Manual::Place::settings, Manual::Place::sol })
            placesOk = placesOk && Manual::find (Manual::chapterFor (place)) != nullptr;

        check (placesOk, "F1 trova un capitolo da ogni parte della DAW");
        check (Manual::search (manual, "kick").contains ("drum"), "cercando \"kick\" si trova Sol Drum");
    }
}
