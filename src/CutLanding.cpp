#include "CutLanding.h"

namespace CutLanding
{
    std::vector<double> cutsOnSong (const Video::Picture& picture)
    {
        std::vector<double> cuts;

        if (picture.isEmpty())
            return cuts;

        const auto pieces = picture.effectivePieces();

        for (size_t p = 0; p < pieces.size(); ++p)
        {
            const auto& piece = pieces[p];

            if (p > 0)
                cuts.push_back (piece.at);

            for (auto cut : picture.cuts)
                if (cut > piece.in && cut < piece.out)
                    cuts.push_back (piece.at + (cut - piece.in) / piece.speed);
        }

        std::sort (cuts.begin(), cuts.end());
        cuts.erase (std::unique (cuts.begin(), cuts.end(), [] (double a, double b) { return std::abs (a - b) < 1.0e-4; }), cuts.end());
        return cuts;
    }

    int nearestBar (const TempoMap& tempo, double cutSeconds)
    {
        return std::max (2, (int) std::round (tempo.beatAt (cutSeconds) / beatsPerBar) + 1);
    }

    double lateness (const TempoMap& tempo, double cutSeconds, int bar)
    {
        return tempo.secondsAt ((bar - 1) * (double) beatsPerBar) - cutSeconds;
    }

    Plan plan (const TempoMap& tempo, double cutSeconds, int bar, int overBars)
    {
        Plan result;
        result.bar = bar;
        result.overBars = overBars;
        result.cutSeconds = cutSeconds;

        const auto landing = (bar - 1) * (double) beatsPerBar;
        const auto from = landing - overBars * (double) beatsPerBar;

        if (bar < 2 || overBars < 1 || from < 0.0)
            return result;

        // Prima di "from" resta tutto; a "from" un salto al tempo nuovo, a "landing" un salto indietro al tempo che
        // c'era lì; i cambi di prima in mezzo vanno via, quelli dopo restano
        std::vector<TempoMap::Point> points;

        for (const auto& point : tempo.getPoints())
            if (point.beat < from - 1.0e-9)
                points.push_back (point);

        auto after = tempo.bpmAt (landing);
        std::vector<TempoMap::Point> later;

        for (const auto& point : tempo.getPoints())
        {
            if (std::abs (point.beat - landing) < 1.0e-9)
                after = point.bpm;
            else if (point.beat > landing)
                later.push_back (point);
        }

        // Il tempo nuovo non cambia quando arriva "from" (prima c'è un salto): si misura con un valore qualsiasi
        auto build = [&] (double bpm)
        {
            auto all = points;
            all.push_back ({ from, bpm, false });
            all.push_back ({ landing, after, false });
            all.insert (all.end(), later.begin(), later.end());
            return all;
        };

        const auto fromSeconds = TempoMap (build (120.0)).secondsAt (from);
        const auto available = cutSeconds - fromSeconds;

        if (available <= 1.0e-6)
            return result;

        result.bpm = 60.0 * (landing - from) / available;
        result.points = build (result.bpm);

        // Un tempo fuori dai limiti la corsia lo taglierebbe: la battuta non cadrebbe sul taglio
        result.possible = result.bpm >= TempoMap::minimumBpm && result.bpm <= TempoMap::maximumBpm
                          && std::abs (TempoMap (result.points).secondsAt (landing) - cutSeconds) < 1.0e-6;
        return result;
    }

    juce::String timeText (double seconds)
    {
        const auto minutes = (int) (seconds / 60.0);
        return juce::String (minutes) + ":" + juce::String (seconds - minutes * 60.0, 2).paddedLeft ('0', 5);
    }

    void addToMenu (juce::PopupMenu& menu, const TempoMap& tempo, double cutSeconds, int bar, bool enabled,
                    std::function<void (std::vector<TempoMap::Point>)> apply)
    {
        const auto late = lateness (tempo, cutSeconds, bar);
        const auto when = std::abs (late) < 0.0005 ? juce::String ("already on it")
                        : juce::String (std::abs (late), 2) + " s " + (late > 0.0 ? "late" : "early");
        menu.addSectionHeader ("Cut at " + timeText (cutSeconds) + ": bar " + juce::String (bar) + " arrives " + when);

        for (auto over : overChoices)
        {
            const auto landing = plan (tempo, cutSeconds, bar, over);
            const auto words = over == 1 ? juce::String ("Land bar ") + juce::String (bar) + " on the cut, over 1 bar"
                             : over == 4 ? juce::String ("over 4 bars (gentle)")
                             : over == 8 ? juce::String ("over 8 bars (very gentle)")
                                         : "over " + juce::String (over) + " bars";
            const auto bpm = landing.possible ? "    " + juce::String (landing.bpm, 1) + " BPM" : juce::String ("    (not possible)");

            menu.addItem (words + bpm, enabled && landing.possible && std::abs (late) >= 0.0005, false,
                          [apply, points = landing.points] { if (apply != nullptr) apply (points); });
        }
    }
}
