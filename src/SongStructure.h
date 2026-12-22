#pragma once

#include <juce_core/juce_core.h>
#include <vector>

// La struttura del brano: una corsia (si apre se uno vuole) con le parti del pezzo una dopo l'altra, a battute intere.
// Prima si sceglie lo stile, perché le parti cambiano con il genere: una canzone ha Verse e Chorus, un brano
// elettronico Build-up e Drop, il rap Verse e Hook. Ogni stile ha i suoi modelli (Pop, Techno, Rap...) che riempiono la
// corsia con le parti tipiche. È solo un riferimento: non sposta niente nel brano. Sol la legge.
// I colori dicono il ruolo, in qualunque stile: le parti di punta (Chorus, Drop, Hook) rosse, quelle che raccontano
// (Verse, Groove) verdi, quelle che salgono (Pre-Chorus, Build-up) ambra, quelle di contrasto (Bridge, Breakdown)
// viola, l'inizio e la fine blu.
namespace SongStructure
{
    enum class Style { song, electronic, hiphop, free };
    constexpr int numStyles = 4;

    juce::String styleName (Style style);         // "Song", "Electronic", "Hip-hop", "Free"
    juce::String styleExamples (Style style);     // "pop, rock, ballad, funk"
    const juce::StringArray& partsOf (Style style); // le parti che il menu propone

    enum class Role { frame, story, rise, peak, contrast, other };
    Role roleOf (const juce::String& kind);
    juce::uint32 colourOf (const juce::String& kind);

    struct Section
    {
        int startBar = 0;      // da 0 (la battuta 1 del brano)
        int bars = 8;
        juce::String kind;     // "Drop"
        juce::String name;     // vuoto = automatico ("Drop", "Drop 2"...)
        juce::uint32 colour = 0; // 0 = quello del suo ruolo
        juce::String notes;      // gli appunti di Franco su questa parte (anche Sol li legge)

        int endBar() const { return startBar + bars; }
    };

    struct Structure
    {
        bool visible = false;
        bool styleChosen = false; // la prima volta che si apre si sceglie lo stile
        Style style = Style::song;
        std::vector<Section> sections; // in ordine, mai una sopra l'altra

        // Il nome che si vede: quello scritto, o la parte con il suo numero quando si ripete ("Chorus 2")
        juce::String displayName (int index) const;
        juce::uint32 colourAt (int index) const;
        int sectionAt (int bar) const; // la parte che contiene quella battuta, o -1
        int endBar() const;            // dove finisce l'ultima parte (0 se non ce ne sono)

        // Una parte nuova a quella battuta (se è libera): lunga bars, ma non oltre la parte dopo. Il suo numero, o -1
        int add (const juce::String& kind, int bar, int bars = 8);
        void remove (int index);

        // Spostare e allungare, a battute intere, senza mai salire sulle parti vicine
        void move (int index, int startBar);
        void setStart (int index, int startBar); // il bordo sinistro (la fine resta)
        void setEnd (int index, int endBar);     // il bordo destro

        // Una copia subito dopo: le parti che seguono si spostano avanti di altrettanto
        void duplicate (int index);

        void clear() { sections.clear(); }
    };

    // I modelli di ogni stile: un nome e le parti con le loro battute
    struct Template
    {
        juce::String name;
        std::vector<std::pair<juce::String, int>> parts;
    };

    const std::vector<Template>& templatesOf (Style style);
    void fill (Structure& structure, const Template& chosen); // sostituisce tutte le parti

    // Per Sol: lo stile e le parti con le loro battute (contate da 1), o che non c'è una struttura
    juce::String describe (const Structure& structure);
}
