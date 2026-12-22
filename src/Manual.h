#pragma once

#include <juce_core/juce_core.h>
#include <vector>

// Il manuale (Aiuto → Manuale, F1): i capitoli sono file di testo in manual/it, messi dentro l'app quando si compila.
// index.txt dice i gruppi e i capitoli in ordine ("# Gruppo", poi "id | Titolo"); ogni capitolo scritto è id.txt.
// Un capitolo nell'indice senza il suo file non è ancora scritto: si vede in grigio.
//
// Come si scrive un capitolo:
//   in cima "titolo: ...", "dove: ..." (dove si trova nella DAW) e "vedi: id, id" (i capitoli vicini)
//   "## " un sottotitolo, "- " una voce di elenco, "> " un riquadro (per esempio "> *Prova:* ...")
//   le righe di seguito fanno un paragrafo, una riga vuota lo chiude; "// " è una nota che non si vede
//   dentro il testo: [Esc] è un tasto, *parola* è in grassetto, {Sol Drum|drum} porta a un altro capitolo
// "shortcuts" come collegamento apre la finestra Keyboard shortcuts.
namespace Manual
{
    struct Span
    {
        enum class Kind { text, bold, key, link };
        Kind kind = Kind::text;
        juce::String text;
        juce::String target; // solo per i collegamenti
    };

    struct Block
    {
        enum class Kind { heading, paragraph, bullet, tip };
        Kind kind = Kind::paragraph;
        std::vector<Span> spans;
    };

    struct Chapter
    {
        juce::String id, title, group;
        juce::String shortTitle;   // il nome nell'indice: "Tracker" (il titolo è "The Tracker")
        juce::String place;        // "Bottom panel → Tracker"
        juce::StringArray seeAlso; // id dei capitoli vicini
        std::vector<Block> blocks;
        bool written = false;
    };

    inline const juce::String shortcutsLink { "shortcuts" };

    // Dove si trova Franco quando preme F1
    enum class Place { arrangement, pianoRoll, tracker, sequencer, synth, sampler, drum, mixer, reference, library, settings, sol };
    juce::String chapterFor (Place place);

    std::vector<Span> parseSpans (const juce::String& text);
    Chapter parseChapter (const juce::String& id, const juce::String& text);

    // L'indice e i capitoli: chapterText dà il testo di un capitolo, vuoto se non è ancora scritto
    std::vector<Chapter> parseManual (const juce::String& index, const std::function<juce::String (const juce::String& id)>& chapterText);

    // Il manuale dentro l'app (letto una volta sola)
    const std::vector<Chapter>& chapters();
    const Chapter* find (const juce::String& id);
    juce::String firstChapter(); // "getting-started"

    // Il testo semplice di un capitolo, senza segni: per la ricerca (e, più avanti, per Sol)
    juce::String plainText (const Chapter& chapter);

    // Le parole cercate, almeno di 2 lettere
    juce::StringArray searchWords (const juce::String& query);

    // I capitoli scritti che hanno tutte le parole cercate, nell'ordine dell'indice
    juce::StringArray search (const std::vector<Chapter>& manual, const juce::String& query);
}
