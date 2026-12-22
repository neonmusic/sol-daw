// Test della vista sulla linea del tempo: posizioni, griglia e zoom.

#include <cmath>
#include "../src/TimelineView.h"
#include "TestCheck.h"

namespace
{
    bool near (double a, double b, double tolerance = 1.0e-9) { return std::abs (a - b) < tolerance; }
}

void runTimelineViewTests()
{
    std::cout << "Linea del tempo: posizioni e griglia\n";

    TimelineView view;
    view.pixelsPerBeat = 40.0;
    view.firstVisibleBeat = 4.0;

    check (near (view.beatToX (4.0), 0.0) && near (view.beatToX (6.0), 80.0), "il primo battito visibile sta a sinistra, 40 pixel per battito");
    check (near (view.xToBeat (view.beatToX (7.3)), 7.3, 1.0e-4), "da battito a pixel e ritorno si torna allo stesso battito");

    view.gridStep = 0.25;
    check (near (view.snapFloor (1.4), 1.25) && near (view.snapNearest (1.4), 1.5),
           "con griglia 1/16 si aggancia alla linea a sinistra o a quella piu' vicina");
    check (near (view.editStep(), 0.25) && near (view.minimumLength(), 0.25), "con griglia 1/16 la nota piu' corta e' 1/16");

    view.gridStep = 0.0;
    check (near (view.snapFloor (1.37), 1.37) && near (view.snapNearest (1.37), 1.37), "con griglia libera niente aggancio");
    check (near (view.editStep(), 0.25) && near (view.minimumLength(), 1.0 / 16.0),
           "con griglia libera le frecce spostano di 1/16 e la nota piu' corta e' 1/64");

    std::cout << "Linea del tempo: zoom\n";

    view.pixelsPerBeat = 40.0;
    view.firstVisibleBeat = 8.0;
    const auto anchorBeat = view.xToBeat (200.0f);
    view.zoom (2.0, 200.0f);
    check (near (view.pixelsPerBeat, 80.0) && near (view.xToBeat (200.0f), anchorBeat),
           "lo zoom tiene fermo il battito sotto il mouse");

    view.zoom (100.0, 0.0f);
    check (near (view.pixelsPerBeat, TimelineView::maxPixelsPerBeat), "lo zoom ha un limite massimo");

    view.firstVisibleBeat = 0.5;
    view.zoom (0.001, 500.0f);
    check (near (view.pixelsPerBeat, TimelineView::minPixelsPerBeat) && view.firstVisibleBeat >= 0.0,
           "lo zoom ha un limite minimo e non va prima del battito 0");

    // La vista tracce si allontana molto di più: un brano di 400 battute in 844 pixel
    TimelineView tracks;
    tracks.minimumZoom = 0.5;
    tracks.zoom (0.001, 0.0f);
    check (near (tracks.pixelsPerBeat, 0.5) && tracks.visibleBeats (844) / 4.0 > 400.0, "la vista tracce arriva a più di 400 battute in una schermata");
}
