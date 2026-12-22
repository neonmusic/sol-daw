#pragma once

#include "AudioSample.h"

// La traccia di riferimento: un brano di un artista che ti piace, per confrontare il suono con il tuo pezzo.
// Segue il brano: alla battuta 1 suona dal punto scelto (startSeconds), e va avanti con la linea di
// riproduzione (anche nel Loop). Con A/B si sente o il tuo pezzo (A) o il riferimento (B), mai insieme:
// il passaggio dura 20 ms, senza scatti. Da fermo si sente sempre il tuo pezzo (la tastiera MIDI suona).
// Non passa dal mixer; il volume lo pareggia la finestra con setGainDecibels.
class ReferencePlayer
{
public:
    // Un tratto del blocco audio in cui la linea di riproduzione va dritta (il Loop ne fa due)
    struct Segment
    {
        int offset = 0, length = 0;
        double startBeat = 0.0, beatsPerSample = 0.0;
        double startSeconds = 0.0; // i secondi del brano a startBeat (con i cambi di tempo)
    };

    // --- Thread della finestra ---
    // Il file che il brano vuole (anche se manca o si sta ancora leggendo) e da dove parte
    void setFile (const juce::File& file)       { wantedFile = file; }
    juce::File getFile() const                   { return wantedFile; }
    void setStartSeconds (double seconds)        { startSeconds.store (std::max (0.0, seconds)); }
    double getStartSeconds() const               { return startSeconds.load(); }

    // Il suono letto (nullptr = nessuno)
    void setSample (std::shared_ptr<const AudioSample> sample);
    std::shared_ptr<const AudioSample> getSample() const { return sample; }

    void setListening (bool listenToReference)   { listening.store (listenToReference); } // B
    bool isListening() const                     { return listening.load(); }
    void setGainDecibels (float decibels)        { gainDecibels.store (decibels); }
    float getGainDecibels() const                { return gainDecibels.load(); }

    // Dove sta suonando il riferimento, in secondi (-1 = fermo o fuori dal file)
    double getPositionSeconds() const            { return position.load(); }

    // --- Thread audio ---
    void prepare (double outputSampleRate, int maximumBlockSize);

    // mix è il tuo pezzo (2 canali, dopo il Master): ci finisce dentro il riferimento al posto suo, con B
    void render (juce::AudioBuffer<float>& mix, int numSamples, const Segment* segments, int numSegments,
                 double sampleRate, bool transportPlaying);

private:
    juce::File wantedFile;
    std::shared_ptr<const AudioSample> sample;             // per la finestra
    std::shared_ptr<const AudioSample> published;          // con std::atomic_load / atomic_store
    std::vector<std::shared_ptr<const AudioSample>> kept;  // liberati qui, mai dal thread audio
    std::atomic<double> startSeconds { 0.0 }, position { -1.0 };
    std::atomic<bool> listening { false };
    std::atomic<float> gainDecibels { 0.0f };

    // Solo thread audio
    double outputRate = 44100.0;
    float mixToReference = 0.0f; // 0 = A, 1 = B
    juce::SmoothedValue<float> gain { 1.0f };
    juce::AudioBuffer<float> buffer;
};
