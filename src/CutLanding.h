#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "TempoMap.h"
#include "Video.h"

// La fase 3 del tempo (15/12): far cadere una battuta su un taglio del video. Il video non si muove mai (vive in
// secondi): si cambia il tempo delle battute prima, per un po' (1, 2, 4 o 8 battute), così la battuta arriva
// esattamente sul taglio; dopo il tempo torna com'era. Nella corsia TEMPO: un salto al tempo nuovo e uno indietro.
namespace CutLanding
{
    constexpr int beatsPerBar = 4;
    constexpr std::array<int, 4> overChoices { 1, 2, 4, 8 };

    struct Plan
    {
        int bar = 0;               // la battuta che cade sul taglio (da 1)
        int overBars = 0;          // in quante battute prima cambia il tempo
        double cutSeconds = 0.0;
        double bpm = 0.0;          // il tempo di quelle battute
        bool possible = false;     // false: il tempo dovrebbe andare fuori dai limiti, o il taglio è troppo vicino
        std::vector<TempoMap::Point> points; // la corsia TEMPO nuova
    };

    // I tagli sul brano, in secondi: i tagli di scena dentro i pezzi del montaggio e l'inizio di ogni pezzo dopo il primo
    std::vector<double> cutsOnSong (const Video::Picture& picture);

    // La battuta più vicina al taglio (mai la 1: sta all'inizio del brano e non si sposta)
    int nearestBar (const TempoMap& tempo, double cutSeconds);

    // Di quanti secondi la battuta arriva dopo il taglio (negativo: prima)
    double lateness (const TempoMap& tempo, double cutSeconds, int bar);

    Plan plan (const TempoMap& tempo, double cutSeconds, int bar, int overBars);

    // Le voci del menu: il titolo con la battuta e il ritardo, poi "in 1, 2, 4, 8 battute" con il tempo che serve.
    // apply riceve la corsia TEMPO nuova
    void addToMenu (juce::PopupMenu& menu, const TempoMap& tempo, double cutSeconds, int bar, bool enabled,
                    std::function<void (std::vector<TempoMap::Point>)> apply);

    juce::String timeText (double seconds); // "0:15.62"
}
