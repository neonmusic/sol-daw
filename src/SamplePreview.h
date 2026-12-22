#pragma once

#include "AudioSample.h"

// Il preascolto della Libreria: suona un campione dall'inizio alla fine, una volta, a volume pieno.
// Esce direttamente dalle casse, dopo il Master (come il metronomo): il mixer non lo cambia.
// Se la scheda audio va a un'altra frequenza, il campione viene ricampionato (suona alla sua altezza).
class SamplePreview
{
public:
    // --- Thread della finestra ---
    // Dall'inizio (o dal punto indicato, da 0 a 1), anche se stava già suonando
    void play (std::shared_ptr<const AudioSample> sample, double startProportion = 0.0);
    void stop();                                          // si spegne in pochi millesimi, senza scatti
    bool isPlaying() const { return finishedCount.load() != playCount.load(); }

    // Dove è arrivato, da 0 (inizio) a 1 (fine); per la linea sulla forma d'onda
    double getPosition() const { return position.load(); }

    // --- Thread audio ---
    void prepare (double outputSampleRate);
    void render (juce::AudioBuffer<float>& buffer, int startSample, int numSamples);

private:
    // Ogni play ha un numero: il thread audio dice quale ha finito, la finestra quale fermare.
    // Così nessuno dei due cancella per sbaglio un play appena chiesto dall'altro.
    std::shared_ptr<const AudioSample> published;          // con std::atomic_load / atomic_store
    std::vector<std::shared_ptr<const AudioSample>> kept;  // liberati qui, mai dal thread audio
    std::atomic<int> playCount { 0 }, finishedCount { 0 }, stopCount { 0 };
    std::atomic<double> position { 0.0 }, startPosition { 0.0 };

    // Solo thread audio
    std::shared_ptr<const AudioSample> current;
    int seenPlayCount = 0;
    double readPosition = 0.0; // in campioni del file
    double outputRate = 44100.0;
    float fade = 1.0f;         // scende a 0 dopo uno stop
};
