#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <optional>
#include "TempoMap.h"

// Una registrazione audio su una traccia, mentre la fai: il thread audio scrive quello che entra dalla scheda
// in un file WAV a 24 bit (su un thread a parte, senza fermarsi), la finestra ne disegna la forma d'onda e alla
// fine ne fa il clip. Con il loop acceso ogni giro è una "passata" del file; il clip è l'ultima passata.
class AudioTake
{
public:
    static constexpr int samplesPerPeak = 512;   // una colonna della forma d'onda dal vivo
    static constexpr int maxPeaks = 1 << 17;     // circa 23 minuti a 48 kHz
    static constexpr int maxPasses = 256;

    // latencySamples: quanto arriva in ritardo quello che suoni rispetto a quello che senti (tolto alla fine)
    AudioTake (const juce::File& file, int numChannels, double sampleRate, int latencySamples, juce::TimeSliceThread& writerThread);
    ~AudioTake(); // chiude il file (aspetta che sia scritto tutto)

    bool isOpen() const { return writer != nullptr; }

    // --- Thread audio ---
    // numSamples campioni dal battito startBeat. Un battito che torna indietro (il loop riparte) apre una passata nuova.
    void write (const float* const* channels, int numSamples, double startBeat, double beatsPerSample);

    // --- Finestra ---
    const juce::File file;
    const int numChannels;
    const double sampleRate;
    const int latency;

    juce::int64 getNumWritten() const { return written.load (std::memory_order_acquire); }
    int getNumPeaks() const { return numPeaks.load (std::memory_order_acquire); }
    float getPeak (int index) const { return peaks[(size_t) index].load (std::memory_order_relaxed); }

    struct Pass
    {
        juce::int64 fileStart; // il primo campione della passata nel file
        double beat;           // dove comincia sulla linea del tempo
    };

    std::vector<Pass> getPasses() const;

    // Il clip da fare, chiuso il file: la passata buona (l'ultima, se è lunga almeno un battito), senza il ritardo;
    // gli altri giri sono le take.
    // Vuoto se non c'è niente di abbastanza lungo.
    struct Result
    {
        double start, offset, length; // in battiti: sulla linea del tempo, nel file, lunghezza

        // Con il loop: tutti i giri che coprono il clip (dall'inizio del clip: punto nel file e lunghezza, in
        // battiti) e quale è quello scelto. Vuoto con un giro solo
        std::vector<std::pair<double, double>> takes;
        int take = 0;
    };

    std::optional<Result> result (const TempoMap& tempo) const;
    std::optional<Result> result (double bpm) const { return result (TempoMap (bpm)); }

private:
    std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> writer;

    std::atomic<juce::int64> written { 0 };
    std::unique_ptr<std::atomic<float>[]> peaks;
    std::atomic<int> numPeaks { 0 };
    std::array<std::atomic<juce::int64>, maxPasses> passStarts;
    std::array<std::atomic<double>, maxPasses> passBeats;
    std::atomic<int> numPasses { 0 };

    // Solo thread audio
    float currentPeak = 0.0f;
    int samplesInPeak = 0;
    double lastEndBeat = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AudioTake)
};
