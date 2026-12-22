#pragma once

#include "AudioEngine.h"

// Suonare il brano "di nascosto" e scriverlo in file: Converti in audio (una traccia, prima del volume) ed
// Esporta audio (il mix dopo il Master, oppure una traccia per file). Il motore suona più veloce del tempo
// reale con AudioEngine::OfflineSession; si può fare su un thread a parte, con la barra e Annulla.
namespace OfflineRender
{
    enum class Format { wav16, wav24, wav32, flac16, flac24, ogg, mp3 };

    juce::String formatName (Format format);      // "WAV 24 bit"...
    juce::String extensionOf (Format format);     // ".wav", ".flac", ".ogg", ".mp3"
    juce::File lameProgram();                     // l'MP3 lo scrive il programma lame, se c'è; altrimenti un File vuoto

    // Dove finisce il brano: la fine dell'ultimo clip (0 se non ci sono clip). Con trackId, solo quella traccia
    double songEnd (const AudioEngine& engine, int trackId = -1);
    double songStart (const AudioEngine& engine, int trackId); // l'inizio della battuta del primo clip della traccia

    struct Output
    {
        juce::File file;
        int trackId = -1; // -1 = il mix
    };

    struct Job
    {
        double startBeat = 0.0, endBeat = 0.0;
        double sampleRate = 48000.0;
        Format format = Format::wav24;
        bool withTail = true;   // dopo la fine, finché il suono non si spegne (al massimo 10 secondi)
        bool preFader = false;  // le tracce prima del volume (Converti in audio) o dopo volume e pan (le tracce dell'esportazione)
        bool dither = true;     // nei formati a 16 bit un rumore piccolissimo (TPDF) al posto del taglio dei bit
        std::vector<Output> outputs;
    };

    struct Progress
    {
        std::atomic<float> done { 0.0f };       // da 0 a 1
        std::atomic<bool> cancelled { false };  // Annulla: i file a metà si cancellano
    };

    // Il dithering serve solo dove il file ha 16 bit (WAV 16, FLAC 16 e l'MP3, che lame riceve a 16 bit)
    bool needsDither (Format format);
    // TPDF: ±1 bit di 16, la differenza di due numeri a caso; il suono non cambia, il fruscio granuloso del taglio sparisce
    void addDither (juce::AudioBuffer<float>& audio, int length, juce::Random& random);

    // Suona e scrive. Errore (con il motivo in italiano) se un file non si scrive o se si annulla
    juce::Result render (AudioEngine& engine, const Job& job, Progress& progress);
}
