#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <optional>
#include "MidiTrack.h"

// Le misure di un suono, per la traccia di riferimento (e, dopo, per Sol): tempo e tonalità stimati,
// energia in cinque fasce (Sub, Bassi, Medi, Presenza, Aria), larghezza dello stereo e picchi.
// Il suono si guarda a finestre di 2048 campioni (FFT): per ogni finestra una FrameStats.
// Il riferimento si misura tutto in una volta (measureReference, su un thread a parte); il tuo pezzo
// a pezzi mentre suona (FrameAnalyser, con Capture che porta il suono dal thread audio alla finestra).
// Le fasce e lo stereo si calcolano allo stesso modo per tutti e due, così il confronto è giusto.
namespace Analysis
{
    constexpr int numBands = 5;
    inline const std::array<const char*, numBands> bandNames { "Sub", "Lows", "Mids", "Presence", "Air" };
    inline const std::array<double, numBands + 1> bandEdges { 20.0, 60.0, 250.0, 2000.0, 6000.0, 20000.0 }; // Hz

    // Una finestra di suono
    struct FrameStats
    {
        std::array<double, numBands> bands {}; // energia di ogni fascia (del centro, L+R)
        double mid = 0.0, side = 0.0;           // energia di quello che è uguale e diverso tra i lati
        float peak = 0.0f;                      // il campione più alto, da 0 a 1
    };

    // Le fasce, lo stereo e i picchi di un pezzo di suono, già in parole povere
    struct Balance
    {
        std::array<double, numBands> bandsDb {}; // ogni fascia rispetto a tutto, in dB (0 = tutta l'energia lì)
        double width = 0.0;                      // da 0 (mono) a 1 (i lati non hanno niente in comune)
        double peakDb = -100.0;                  // il picco più alto, in dB (0 = il massimo)
        bool valid = false;                      // false se è silenzio
    };

    Balance summarise (const std::vector<FrameStats>& frames, size_t from = 0, size_t to = SIZE_MAX);

    // Taglia il suono a finestre e ne dà le misure. Si può dare il suono a pezzi qualsiasi.
    class FrameAnalyser
    {
    public:
        FrameAnalyser (double sampleRate, int hopSize);
        ~FrameAnalyser();

        // Per tempo e tonalità: anche la "salita" (quanto il suono cambia, per trovare i colpi) e il cromagramma
        void setKeepDetails (bool shouldKeep) { keepDetails = shouldKeep; }

        void push (const float* left, const float* right, int numSamples, std::vector<FrameStats>& out);

        std::vector<float> onsetStrength;          // una per finestra (solo con i dettagli)
        std::array<double, 12> chroma {};          // quanto suona ogni nota (Do, Do#...) in tutto (solo con i dettagli)
        double framesPerSecond() const { return sampleRate / hopSize; }

    private:
        void analyseFrame (std::vector<FrameStats>& out);

        struct Fft;
        std::unique_ptr<Fft> fft;
        double sampleRate;
        int hopSize;
        bool keepDetails = false;
        std::vector<float> leftHistory, rightHistory; // le ultime 2048
        int filled = 0, sinceLastFrame = 0;
        std::vector<float> window, work, previousMagnitudes;
        std::vector<int> bandOfBin, pitchClassOfBin;
    };

    // Una tonalità: la nota (0 = Do ... 11 = Si) e se è minore
    struct Key
    {
        int tonic = 0;
        bool minor = false;
        double confidence = 0.0; // quanto stacca dalla seconda scelta (0 = per niente sicura)
    };

    juce::String keyName (const Key& key); // "A minor"
    std::optional<Key> keyOfChroma (const std::array<double, 12>& chroma);
    std::optional<Key> keyOfNotes (const std::vector<const NoteList*>& noteLists); // pesate per durata

    // Il tempo, tra 60 e 200 BPM, dalla "salita" di ogni finestra; vuoto se non c'è un ritmo chiaro
    std::optional<double> tempoOf (const std::vector<float>& onsetStrength, double framesPerSecond);

    // Parole per le misure
    juce::String widthName (double width);          // mono, stretto, medio, largo
    juce::String dynamicsName (double peakToLoudness); // molto compresso, compresso, medio, aperto

    // Tutto il riferimento (al massimo i primi 3 minuti per tempo e tonalità)
    struct Measures
    {
        std::optional<double> bpm;
        std::optional<Key> key;
        Balance balance;
    };

    Measures measureReference (const juce::AudioBuffer<float>& audio, double sampleRate, const std::function<bool()>& shouldStop = {});

    // Il suono del tuo pezzo dal thread audio alla finestra, senza blocchi (circa 2,7 secondi di spazio)
    class Capture
    {
    public:
        Capture();
        void write (const juce::AudioBuffer<float>& buffer, int numSamples); // thread audio, stereo
        int read (std::vector<float>& left, std::vector<float>& right);     // thread della finestra

    private:
        static constexpr int capacity = 1 << 17;
        juce::AbstractFifo fifo { capacity };
        juce::AudioBuffer<float> ring;
    };
}
