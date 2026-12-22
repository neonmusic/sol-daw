#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <memory>
#include <vector>
#include "TempoMap.h"

// Orologio musicale di Sol DAW: conta il tempo in battiti dentro il thread audio,
// campione per campione, così resta preciso qualunque cosa faccia la finestra.
class Transport
{
public:
    static constexpr int beatsPerBar = 4; // 4/4 fisso, per ora

    // --- Thread della finestra ---

    // fromBeat negativo = conteggio prima dell'inizio (per esempio -8 per due battute)
    void play (double fromBeat = 0.0)
    {
        startBeat.store (fromBeat);
        resetPending.store (true);
        playing.store (true);
    }

    // Fermando si torna al punto di partenza (dove hai cliccato sul righello; all'inizio, 0)
    void stop()
    {
        playing.store (false);
        startBeat.store (cue.load());
        resetPending.store (true);
    }

    // Il punto da cui parte Play (clic sul righello). Se sta suonando, salta lì subito
    void setCue (double beat)
    {
        cue.store (std::max (0.0, beat));
        startBeat.store (cue.load());
        resetPending.store (true);
    }

    double getCue() const { return cue.load(); }

    bool isPlaying() const              { return playing.load(); }

    // Il tempo di adesso (dove suona, o dove è fermo): con la corsia TEMPO cambia mentre suona.
    // setBpm senza cambi di tempo mette quello; con i cambi sposta tutta la linea di quanti BPM servono
    void setBpm (double newBpm)
    {
        const auto map = getTempoMap();
        setTempoMap (map->isConstant() ? TempoMap (newBpm) : map->shifted (newBpm - getBpm()));
    }

    double getBpm() const               { return bpm.load(); }

    // La corsia TEMPO (thread della finestra). Il thread audio la legge a ogni blocco
    std::shared_ptr<const TempoMap> getTempoMap() const { return std::atomic_load (&tempo); }

    void setTempoMap (TempoMap map)
    {
        bpm.store (map.bpmAt (positionInBeats.load()));
        retiredTempo.push_back (std::atomic_load (&tempo));
        std::atomic_store (&tempo, std::make_shared<const TempoMap> (std::move (map)));

        // Una copia tenuta solo da qui non è più usata dal thread audio
        retiredTempo.erase (std::remove_if (retiredTempo.begin(), retiredTempo.end(), [] (const auto& m) { return m.use_count() == 1; }),
                            retiredTempo.end());
    }

    double tempoAt (double beat) const       { return getTempoMap()->bpmAt (beat); }
    double secondsAt (double beat) const     { return getTempoMap()->secondsAt (beat); }
    double beatAt (double seconds) const     { return getTempoMap()->beatAt (seconds); }
    double getPositionInBeats() const   { return positionInBeats.load(); }

    // Il loop va da getLoopStart() per lengthInBeats battiti (l'inizio resta dov'è)
    void setLoop (bool shouldLoop, double lengthInBeats)
    {
        loopLengthBeats.store (lengthInBeats);
        loopEnabled.store (shouldLoop);
    }

    // Sposta l'inizio del loop; la lunghezza resta quella
    void setLoopStart (double beat)     { loopStartBeats.store (std::max (0.0, beat)); }

    bool isLooping() const              { return loopEnabled.load(); }
    double getLoopStart() const         { return loopStartBeats.load(); }
    double getLoopLengthBeats() const   { return loopLengthBeats.load(); }
    double getLoopEnd() const           { return getLoopStart() + getLoopLengthBeats(); }

    // --- Thread audio ---

    // Avanza di numSamples. Il blocco viene diviso in segmenti di tempo continuo
    // (più di uno solo quando il loop torna al suo inizio) e per ognuno chiama
    // onSegment (inizioNelBlocco, numeroCampioni, battitoIniziale, battitoFinale, battitiPerCampione).
    // Gli eventi di un segmento sono quelli in [battitoIniziale, battitoFinale).
    template <typename SegmentCallback>
    void advance (int numSamples, double sampleRate, SegmentCallback&& onSegment)
    {
        if (resetPending.exchange (false))
            beats = startBeat.load();

        const auto map = std::atomic_load (&tempo);

        if (playing.load())
        {
            const auto loopStart = loopStartBeats.load();
            const auto loopEnd = loopEnabled.load() ? loopStart + loopLengthBeats.load() : 0.0;
            int done = 0;

            while (done < numSamples)
            {
                // Il loop torna indietro solo quando lo attraversi: partendo da dopo la sua fine (un clic sul
                // righello) il brano suona dritto
                // Con i cambi di tempo i battiti del blocco vengono dai secondi; dentro un blocco (qualche millesimo)
                // la velocità è la media
                const auto remaining = numSamples - done;
                auto length = remaining;
                auto endBeat = map->isConstant() ? beats + remaining * map->bpmAt (0.0) / 60.0 / sampleRate
                                                 : map->beatAt (map->secondsAt (beats) + remaining / sampleRate);
                const auto beatsPerSample = (endBeat - beats) / remaining;
                const auto wraps = loopEnd > 0.0 && beats < loopEnd && endBeat > loopEnd;

                if (wraps)
                {
                    length = std::clamp ((int) std::ceil ((loopEnd - beats) / beatsPerSample), 1, remaining);
                    endBeat = loopEnd;
                }

                onSegment (done, length, beats, endBeat, beatsPerSample);

                beats = wraps ? loopStart : endBeat;
                done += length;
            }
        }

        positionInBeats.store (beats);
        bpm.store (map->bpmAt (beats));
    }

private:
    std::atomic<bool> playing { false };
    std::atomic<bool> resetPending { true };
    std::atomic<double> startBeat { 0.0 };
    std::atomic<double> cue { 0.0 };
    std::atomic<double> bpm { 120.0 };                                         // quello di adesso
    std::shared_ptr<const TempoMap> tempo = std::make_shared<const TempoMap>(); // con std::atomic_load / atomic_store
    std::vector<std::shared_ptr<const TempoMap>> retiredTempo;                  // solo thread della finestra
    std::atomic<double> positionInBeats { 0.0 };
    std::atomic<bool> loopEnabled { true };
    std::atomic<double> loopStartBeats { 0.0 };
    std::atomic<double> loopLengthBeats { 16.0 };

    // Usato solo dal thread audio
    double beats = 0.0;
};
