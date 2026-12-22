#pragma once

#include "AudioSample.h"
#include "MidiTrack.h"
#include <optional>

// "Converti in MIDI": da un file audio (un loop di batteria, un giro di synth) a un clip di note.
// - guess: ascolta il file e consiglia cosa farne (batteria, una voce sola o più note insieme) e stima il tempo.
// - drums: trova i colpi (Onsets) e li riconosce dall'energia nelle bande: cassa (bassi), charleston
//   (quasi niente corpo sotto i 1000 Hz; aperto se la coda è lunga), rullante (rumore con un corpo),
//   tom e altri colpi intonati su un pad a parte. Il confine tra charleston e rullante lo trova in ogni file:
//   dove i colpi si dividono in due gruppi (provato sul loop synthwave di Francesco, dove i charleston hanno
//   gli acuti sopra i 5000 Hz solo a metà, ma il corpo sotto l'1%).
//   Le note sono quelle dei pad di Sol Drum (C2 cassa, D2 rullante, F#2 e A#2 charleston, F2 tom).
// - melody: un suono a una voce (basso, synth, voce) diventa note. Ogni 12 millesimi misura l'altezza (YIN:
//   di quanto il suono si ripete uguale), poi fa una nota dove l'altezza resta ferma: una nota nuova quando
//   l'altezza cambia di almeno un semitono, quando il suono si ferma o quando riparte con un colpo (le note
//   ripetute di un basso). Sente le note da E1 (41 Hz) a circa F#6; con più suoni insieme prende il più forte.
// - harmony: gli accordi. In ogni battito somma le note per nome (tutte le ottave insieme) e cerca l'accordo
//   maggiore o minore che somiglia di più; le scrive vicine, ognuna nel rivolto più vicino a quella prima.
// I tempi del file diventano battiti con il tempo del file, se si capisce: così il ritmo cade sulle battute
// del brano anche se il loop era più lento o più veloce. Il file non si tocca.
namespace AudioToMidi
{
    enum class Kind { drums, melody, harmony };

    struct Guess
    {
        Kind suggested = Kind::drums;
        std::optional<double> bpm;  // il tempo del file, se c'è un ritmo chiaro
        double noisiness = 0.0;     // da 0 (suono intonato, puro) a 1 (rumore): la batteria sta in alto
        double periodic = 0.0;      // da 0 a 1: quanto del suono forte ha un'altezza (note, accordi)
        double polyphony = 0.0;     // da 0 a 1: quanto del suono forte ha più note insieme
    };

    Guess guess (const AudioSample& sample);

    // Le note dei pad di Sol Drum per ogni colpo riconosciuto
    constexpr int kickNote = 36, snareNote = 38, tomNote = 41, closedHatNote = 42, openHatNote = 46;

    struct Result
    {
        NoteList notes;      // in battiti dall'inizio del file
        double lengthBeats = 0.0; // battute intere
        double bpmUsed = 120.0;
        double shiftBeats = 0.0;  // di quanto i colpi sono stati spostati indietro per mettere le casse sui battiti
    };

    // bpm: il tempo con cui leggere il file (quello stimato, o quello del brano se non si capisce).
    // alignToBeats: sposta i colpi per mettere le casse sui battiti (un file nuovo; un clip registrato è già a tempo)
    Result drums (const AudioSample& sample, double bpm, bool alignToBeats = true);

    // bpm come per drums. Le note sono quelle del suono, arrotondate al semitono più vicino
    Result melody (const AudioSample& sample, double bpm);

    // Gli accordi (maggiori e minori) battito per battito, tre note vicine intorno al Do centrale; i battiti
    // uguali di fila diventano un accordo solo. bpm come per drums
    Result harmony (const AudioSample& sample, double bpm);

    // Il clip da mettere sulla traccia, dalla battuta in cui è stato lasciato il file
    Clip clipOf (const Result& result, const juce::String& name, double startBeat, bool showInTracker);

    // L'accordatore: l'altezza di quello che suona adesso (gli ultimi decimi di secondo, in mono), in semitoni con i
    // decimali (69 = A4 a 440 Hz), con lo stesso orecchio della melodia. Vuoto se è silenzio o non ha un'altezza chiara
    std::optional<double> pitchNow (const std::vector<float>& mono, double rate);

    // "Trasforma in MIDI" su una traccia audio: il tempo del file di un clip audio (quello del brano quando è stato
    // messo) e il clip di note che va sopra il clip audio, nello stesso posto: le note di quello che il clip fa
    // sentire (da offset, ripetute se il clip è più lungo del file). result: letto con bpmOf, senza spostare i colpi
    double bpmOf (const Clip& audioClip);
    Clip clipOver (const Result& result, const Clip& audioClip, bool showInTracker);
}
