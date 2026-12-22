#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

// Un campione audio letto tutto in memoria (stereo: un file mono ha i due lati uguali),
// con la sua frequenza e le "punte" già calcolate per disegnare la forma d'onda.
// Lo usano il preascolto della Libreria e, dopo, il Sol Sampler. Non cambia mai dopo la lettura.
struct AudioSample
{
    static constexpr int numPeaks = 1024;     // quante colonne ha almeno la forma d'onda già pronta
    static constexpr int samplesPerColumn = 128; // un file lungo: una colonna ogni tanti campioni
    static constexpr double maxSeconds = 600; // oltre i 10 minuti si legge solo l'inizio

    juce::File file;
    juce::AudioBuffer<float> audio;
    double sampleRate = 44100.0;
    int fileChannels = 0;          // quanti canali ha il file (1 = mono, 2 = stereo...)
    bool shortened = false;        // il file era più lungo di maxSeconds

    // Per ogni colonna: il valore più basso e più alto dei due lati, da -1 a 1
    std::vector<std::pair<float, float>> peaks;
    float loudest = 0.0f; // il punto più forte del file (1 = 0 dB)

    double lengthInSeconds() const { return audio.getNumSamples() / sampleRate; }

    // Il valore tra due campioni (position con la virgola), con un'interpolazione cubica:
    // più pulita di una linea dritta. Fuori dal file vale 0.
    static float valueAt (const float* data, int length, double position)
    {
        const auto index = (int) std::floor (position);
        const auto t = (float) (position - index);

        auto at = [data, length] (int i) { return i >= 0 && i < length ? data[i] : 0.0f; };

        const auto y0 = at (index - 1), y1 = at (index), y2 = at (index + 1), y3 = at (index + 2);
        const auto c1 = 0.5f * (y2 - y0);
        const auto c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const auto c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * t + c2) * t + c1) * t + y1;
    }

    // I formati che Sol DAW sa leggere: wav, aiff, flac, ogg, mp3
    static void registerFormats (juce::AudioFormatManager& formats);

    // Legge il file; nullptr se non è un audio leggibile (error dice perché).
    // shouldStop permette di interrompere la lettura di un file lungo.
    static std::shared_ptr<const AudioSample> load (const juce::File& file, juce::AudioFormatManager& formats,
                                                    juce::String* error = nullptr,
                                                    const std::function<bool()>& shouldStop = {});

    // Un suono fatto da Sol DAW (stirato, al contrario...): con le punte e il punto più forte già pronti
    static std::shared_ptr<const AudioSample> fromBuffer (const juce::File& file, juce::AudioBuffer<float> audio, double sampleRate);

    // "2,4 s · 44,1 kHz · stereo"
    juce::String describe() const;

    // Legge i campioni su un thread a parte, così la finestra non si blocca con i file lunghi.
    // Si chiede un file alla volta: una nuova richiesta prende il posto di quella in corso.
    class Loader final : private juce::Thread
    {
    public:
        Loader();
        ~Loader() override;

        void request (const juce::File& file); // thread della finestra
        void cancel();

        // Thread della finestra: vero una volta sola per ogni richiesta finita.
        // sample è nullptr se il file non si legge (error dice perché).
        bool takeResult (juce::File& file, std::shared_ptr<const AudioSample>& sample, juce::String& error);

    private:
        void run() override;

        juce::AudioFormatManager formats;
        juce::CriticalSection lock;
        juce::File wanted, loadedFile;
        std::shared_ptr<const AudioSample> loaded;
        juce::String loadError;
        bool finished = false;
    };
};
