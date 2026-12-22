#pragma once

#include <juce_core/juce_core.h>
#include <vector>

// Il tempo del brano, che può cambiare: la corsia TEMPO. Una lista di punti (battito, BPM); il primo sta sempre al
// battito 0 ed è il tempo dell'inizio, e un brano senza cambi ha solo quello. Da un punto al seguente il tempo resta
// fermo e al punto salta (jump), oppure ci arriva piano piano (ramp sul punto d'arrivo: i BPM salgono o scendono dritti,
// battito dopo battito). Dopo l'ultimo punto resta quello.
// Le battute stanno ferme (tutto il brano è scritto in battiti); i secondi si piegano: secondsAt e beatAt passano da
// uno all'altro. Il video vive in secondi, quindi non si muove mai.
class TempoMap
{
public:
    static constexpr double minimumBpm = 20.0, maximumBpm = 300.0;

    struct Point
    {
        double beat = 0.0;
        double bpm = 120.0;
        bool ramp = false; // ci si arriva piano piano dal punto prima (false: un salto)

        bool operator== (const Point& other) const
        {
            return juce::exactlyEqual (beat, other.beat) && juce::exactlyEqual (bpm, other.bpm) && ramp == other.ramp;
        }
    };

    explicit TempoMap (double bpm = 120.0);
    explicit TempoMap (std::vector<Point> points); // si mettono in ordine (vedi tidy)

    const std::vector<Point>& getPoints() const { return points; }
    bool isConstant() const { return points.size() == 1; } // nessun cambio di tempo

    double bpmAt (double beat) const;
    double secondsAt (double beat) const;  // dal battito 0 (prima, negativo, al tempo dell'inizio)
    double beatAt (double seconds) const;
    double secondsBetween (double fromBeat, double toBeat) const { return secondsAt (toBeat) - secondsAt (fromBeat); }
    double beatsAfter (double fromBeat, double seconds) const { return beatAt (secondsAt (fromBeat) + seconds) - fromBeat; }

    // Il tempo cambia fra i due battiti (un salto dentro, o una rampa che ci passa)? Un clip audio che segue il tempo
    // lì va rifatto lungo la curva
    bool changesBetween (double fromBeat, double toBeat) const;

    // Tutti i punti più veloci o più lenti di delta BPM (la casella BPM quando il tempo cambia)
    TempoMap shifted (double delta) const;

    bool operator== (const TempoMap& other) const { return points == other.points; }
    bool operator!= (const TempoMap& other) const { return ! (*this == other); }

private:
    // In ordine, BPM fra minimo e massimo, il primo a 0 (e mai a salire), due punti mai sullo stesso battito
    void tidy();

    std::vector<Point> points;
    std::vector<double> secondsAtPoint; // i secondi a ogni punto, calcolati una volta
};
