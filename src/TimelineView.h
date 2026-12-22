#pragma once

// La vista sulla linea del tempo: zoom, scorrimento e griglia. Solo numeri, niente disegno:
// la usano insieme righello, griglia delle note e striscia della velocity (e poi le tracce),
// così si spostano e ingrandiscono sempre insieme.
// x = 0 è il bordo sinistro della linea del tempo nel componente che la disegna.
class TimelineView
{
public:
    static constexpr double minPixelsPerBeat = 8.0;
    static constexpr double maxPixelsPerBeat = 400.0;

    double pixelsPerBeat = 40.0;
    double firstVisibleBeat = 0.0;
    double gridStep = 0.25; // in battiti; 0 = griglia libera
    double minimumZoom = minPixelsPerBeat; // la vista tracce si allontana di più (tutto il brano in una schermata)

    float beatToX (double beat) const;
    double xToBeat (float x) const;
    double visibleBeats (int width) const { return width / pixelsPerBeat; }

    double snapFloor (double beat) const;   // alla linea della griglia a sinistra
    double snapNearest (double beat) const; // alla linea della griglia più vicina
    double editStep() const;                // come gridStep, ma 1/16 quando la griglia è libera
    double minimumLength() const;           // la nota più corta che si può disegnare

    // Ingrandisce (factor > 1) o rimpicciolisce tenendo fermo il battito che si trova ad anchorX
    void zoom (double factor, float anchorX);
    void scrollTo (double beat);
};
