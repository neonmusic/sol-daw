#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include "AudioSample.h"
#include "MidiTrack.h"
#include "TempoMap.h"
#include <functional>
#include <map>
#include <optional>
#include <set>

class AudioEngine;

// Il time-stretching: un clip audio che "segue il tempo" suona alla velocità del brano senza cambiare intonazione.
// - melodic (voce, basso, synth): WSOLA. Il suono si rifà a pezzettini di circa 50 millesimi che si sovrappongono;
//   ogni pezzettino si prende un po' più avanti o indietro, dove combacia meglio con quello di prima, così le onde
//   continuano senza salti e l'altezza resta quella.
// - rhythm (batteria): il suono si taglia a ogni colpo (Onsets); ogni colpo parte al suo posto nuovo, uguale
//   (l'attacco è copiato com'è), e solo quello che c'è fra un colpo e l'altro si allunga o si accorcia.
// La versione stirata di un file per un tempo si calcola in sottofondo (Worker) e si tiene pronta (played):
// finché non c'è, il clip suona com'era. I file non si toccano mai.
namespace TimeStretch
{
    enum class Mode { automatic = 0, rhythm = 1, melodic = 2 };

    // speed: quanto più veloce (1.25 = un quarto più corto). Il risultato ha la stessa frequenza e gli stessi canali
    juce::AudioBuffer<float> melodic (const juce::AudioBuffer<float>& input, double sampleRate, double speed);
    juce::AudioBuffer<float> rhythm (const juce::AudioBuffer<float>& input, double sampleRate, double speed);

    // Il suono che il clip fa sentire adesso: la versione per il tempo del brano se il clip lo segue ed è pronta,
    // se no il file com'è. Sempre del tempo del brano dove comincia il clip: un battito dura 60 / bpm secondi del suono
    // che restituisce
    std::shared_ptr<const AudioSample> played (const Clip& clip);

    // Un clip che segue il tempo sopra un cambio di tempo (rampe, salti): tutto il clip rifatto lungo la curva, dal suo
    // inizio, in secondi del brano (alla frequenza del file). Ogni battito del file cade sul suo battito del brano: i
    // colpi (rhythm) al loro posto, il resto (melodic) che accelera o rallenta piano piano. Un giro del loop alla volta
    juce::AudioBuffer<float> alongCurve (const juce::AudioBuffer<float>& input, double sampleRate, Mode mode, const Clip& clip,
                                         const TempoMap& tempo);

    // La versione lungo la curva, se il clip ne ha bisogno ed è pronta (nullptr: suona com'è o con played)
    std::shared_ptr<const AudioSample> curveVersion (const Clip& clip);

    // Il clip segue il tempo, il brano è a un altro tempo e la versione stirata non è ancora pronta
    bool isWaiting (const Clip& clip);

    // Automatico: il modo che Sol DAW ha scelto per questo file (automatic se non l'ha ancora deciso)
    Mode chosenMode (const Clip& clip);

    // Calcola le versioni che servono, in sottofondo, e avvisa le tracce quando sono pronte. Thread della finestra.
    class Worker
    {
    public:
        Worker();
        ~Worker();

        // Da chiamare spesso: segue i BPM del brano e i clip. true se il suono di qualche clip è cambiato
        // (le viste si ridisegnano)
        bool update (AudioEngine& engine);

        // Prima di un'esportazione: calcola subito quello che manca (la finestra aspetta)
        void finishNow (AudioEngine& engine);

    private:
        juce::ThreadPool pool { 1 };
        std::set<std::tuple<const AudioSample*, int, int>> queued;
        std::set<juce::String> queuedCurves;
        std::optional<TempoMap> lastTempo;
        std::shared_ptr<std::atomic<bool>> fresh = std::make_shared<std::atomic<bool>> (false);
    };
}
