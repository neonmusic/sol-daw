// Test della fase 3 del tempo: una battuta che cade su un taglio del video
#include "../src/CutLanding.h"
#include "TestCheck.h"

void runCutLandingTests()
{
    std::cout << "Tempo: una battuta sul taglio del video\n";

    {
        // A 120 BPM la battuta 9 (battito 32) sta a 16 s; il taglio è a 15,62 s: arriva 0,38 s tardi
        const TempoMap steady (120.0);
        check (CutLanding::nearestBar (steady, 15.62) == 9 && std::abs (CutLanding::lateness (steady, 15.62, 9) - 0.38) < 1.0e-9,
               "il taglio a 0:15.62: la battuta più vicina è la 9, arriva 0,38 s tardi");

        const auto plan = CutLanding::plan (steady, 15.62, 9, 4);
        const TempoMap landed (plan.points);
        check (plan.possible && std::abs (landed.secondsAt (32.0) - 15.62) < 1.0e-9 && std::abs (landed.secondsAt (16.0) - 8.0) < 1.0e-9
                   && std::abs (landed.bpmAt (40.0) - 120.0) < 1.0e-9 && std::abs (plan.bpm - 60.0 * 16.0 / 7.62) < 1.0e-9,
               "in 4 battute: le battute 5-8 a " + juce::String (plan.bpm, 1) + " BPM, la 9 cade sul taglio, prima e dopo resta 120");

        const auto quick = CutLanding::plan (steady, 15.62, 9, 1), gentle = CutLanding::plan (steady, 15.62, 9, 8);
        check (quick.bpm > plan.bpm && plan.bpm > gentle.bpm && gentle.bpm > 120.0, "in 1 battuta il cambio è più forte, in 8 più dolce");

        check (! CutLanding::plan (steady, 14.1, 9, 1).possible && ! CutLanding::plan (steady, 15.62, 2, 4).possible,
               "impossibile: il tempo dovrebbe andare oltre 300 BPM, o non ci sono abbastanza battute prima");
    }

    {
        // Con un cambio di tempo più avanti: resta dov'è (nei battiti), con il suo tempo
        const TempoMap withChange (std::vector<TempoMap::Point> { { 0.0, 120.0, false }, { 48.0, 100.0, true } });
        const auto plan = CutLanding::plan (withChange, 16.3, 9, 2);
        const TempoMap landed (plan.points);
        const auto kept = std::any_of (plan.points.begin(), plan.points.end(), [] (const TempoMap::Point& p)
                                       { return std::abs (p.beat - 48.0) < 1.0e-9 && std::abs (p.bpm - 100.0) < 1.0e-9 && p.ramp; });
        check (plan.possible && kept && std::abs (landed.secondsAt (32.0) - 16.3) < 1.0e-9 && std::abs (landed.bpmAt (40.0) - withChange.bpmAt (40.0)) < 1.0e-9,
               "un cambio di tempo dopo resta com'era, e la rampa verso di lui riparte dallo stesso tempo");
    }

    {
        // I tagli sul brano: i tagli di scena dentro i pezzi, e l'inizio di ogni pezzo dopo il primo
        Video::Picture picture;
        picture.file = juce::File ("/tmp/prova.mp4");
        picture.info.durationSeconds = 60.0;
        picture.info.fps = 25.0;
        picture.startSeconds = 2.0;
        picture.cuts = { 10.0, 20.0, 40.0 };
        const auto whole = CutLanding::cutsOnSong (picture);
        check (whole.size() == 3 && std::abs (whole[0] - 12.0) < 1.0e-9 && std::abs (whole[2] - 42.0) < 1.0e-9,
               "video intero da 2 s: i tagli a 12, 22 e 42 s del brano");

        picture.pieces = { { 0.0, 15.0, 2.0 }, { 30.0, 50.0, 20.0 } };
        const auto edited = CutLanding::cutsOnSong (picture);
        check (edited.size() == 3 && std::abs (edited[0] - 12.0) < 1.0e-9 && std::abs (edited[1] - 20.0) < 1.0e-9 && std::abs (edited[2] - 30.0) < 1.0e-9,
               "con il montaggio: il taglio del primo pezzo, l'inizio del secondo, il taglio dentro il secondo");

        check (CutLanding::timeText (15.62) == "0:15.62" && CutLanding::timeText (75.5) == "1:15.50", "il tempo scritto come 0:15.62");
    }
}
