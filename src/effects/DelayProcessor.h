#pragma once

#include <juce_dsp/juce_dsp.h>
#include "SolEffect.h"
#include "EqFilters.h"
#include "DelayLine.h"

// Delay: le ripetizioni. Il tempo va a tempo col brano (Sync: 1/16, 1/8, 1/4, 1/2, anche puntato o terzinato) o in
// millisecondi; destra e sinistra insieme (Link) o ognuna col suo. Ogni ripetizione rientra nel giro (Feedback)
// passando per il Low cut e l'High cut, il Drive e il consumo (Wear): a ogni giro perde un po' di bassi e di acuti e
// si arrotonda. Quattro caratteri:
// - Clean: digitale, ripetizioni pulite;
// - Tape: il nastro, che ondeggia (Wow, con un tremolio più veloce) e consuma le ripetizioni;
// - Analog: i vecchi delay a pedale, più scuri e caldi da subito, con un leggero chorus;
// - Cloud: ogni ripetizione passa per una diffusione e diventa una nuvola.
// Mono, Stereo o Ping-pong (le ripetizioni rimbalzano fra sinistra e destra). Duck: le ripetizioni si fanno da parte
// mentre il suono entra. Freeze: le ripetizioni che ci sono girano per sempre, il suono nuovo non entra.
// Spostando il tempo le testine scivolano, come un nastro (Clean più in fretta).
class DelayProcessor final : public SolEffect
{
public:
    DelayProcessor();

    void prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock) override;
    void reset() override;
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override;
    using AudioProcessor::processBlock;

    double getTailLengthSeconds() const override { return 20.0; }
    juce::AudioProcessorEditor* createEditor() override;

    enum class Mode { clean, tape, analog, cloud };
    static constexpr int numModes = 4;
    static juce::String modeName (Mode mode);

    enum class Stereo { mono, stereo, pingPong };

    // Le note: 4 lunghezze (1/16, 1/8, 1/4, 1/2) per 3 modi (dritta, puntata, terzina) = 12 scelte
    static constexpr int numNotes = 12;
    static juce::String noteName (int note);     // "1/8 D"
    static double noteBeats (int note);          // in battiti (un battito = un quarto)

    // Il tempo di adesso, in millisecondi (con Sync: dalla nota e dal tempo del brano)
    float timeMs (bool right) const;
    double getSongBpm() const { return songBpm.load(); }

    // I punti di partenza (tasto destro sul pannello)
    struct StartingPoint
    {
        juce::String name;
        std::vector<std::pair<juce::String, float>> values;
    };

    static const std::vector<StartingPoint>& startingPoints();
    void applyStartingPoint (const StartingPoint& point);

    // --- Per il pannello ---
    float getLevel (int channel) const { return levels[(size_t) juce::jlimit (0, 1, channel)].load(); }
    float getEchoLevel() const { return echoLevel.load(); } // quanto suonano le ripetizioni adesso (0..1 circa)
    double getSampleRate() const { return currentSampleRate; }

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void updateFilters();

    std::atomic<float>* mode = nullptr;
    std::atomic<float>* sync = nullptr;
    std::atomic<float>* noteLeft = nullptr;
    std::atomic<float>* noteRight = nullptr;
    std::atomic<float>* timeLeft = nullptr;
    std::atomic<float>* timeRight = nullptr;
    std::atomic<float>* link = nullptr;
    std::atomic<float>* feedback = nullptr;
    std::atomic<float>* lowCut = nullptr;
    std::atomic<float>* highCut = nullptr;
    std::atomic<float>* wow = nullptr;
    std::atomic<float>* wear = nullptr;
    std::atomic<float>* drive = nullptr;
    std::atomic<float>* mix = nullptr;
    std::atomic<float>* width = nullptr;
    std::atomic<float>* stereo = nullptr;
    std::atomic<float>* duckOn = nullptr;
    std::atomic<float>* duckAmount = nullptr;
    std::atomic<float>* freeze = nullptr;
    std::atomic<float>* output = nullptr;

    double currentSampleRate = 44100.0;
    std::array<DelayLine, 2> lines;
    std::array<std::array<AllpassLine, 4>, 2> clouds;
    juce::SmoothedValue<float> smoothTimeLeft, smoothTimeRight; // in campioni
    juce::SmoothedValue<float> smoothFeedback, smoothMix, smoothWidth, smoothOutput, smoothFreeze;

    // Nel giro
    std::array<EqFilters::Coefficients, 2> loopFilters;           // Low cut, High cut
    std::array<std::array<EqFilters::State, 2>, 2> loopStates {};
    std::array<float, 2> wearState {};                            // il passa-basso del consumo
    float wearCoefficient = 1.0f;
    float currentLowCut = -1.0f, currentHighCut = -1.0f, currentWear = -1.0f;
    int currentMode = -1;

    // Il nastro che ondeggia
    float wowPhase = 0.0f, flutterPhase = 0.0f, chorusPhase = 0.0f, drift = 0.0f, driftTarget = 0.0f;
    juce::Random random;

    float duckEnvelope = 0.0f, duckGain = 1.0f;
    std::array<std::atomic<float>, 2> levels {};
    std::atomic<float> echoLevel { 0.0f };
    std::atomic<double> songBpm { 120.0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DelayProcessor)
};
