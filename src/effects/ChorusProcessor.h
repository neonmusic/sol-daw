#pragma once

#include "SolEffect.h"
#include "DelayLine.h"
#include "EqFilters.h"

// Chorus: da 1 a 8 voci, copie del suono un po' in ritardo con il ritardo che si muove. Quattro caratteri:
// - Classic: il chorus di sempre, morbido;
// - Ensemble: un movimento lento più uno veloce e leggero (il luccichio degli archi analogici);
// - Deep: intenso e profondo, voci più distanti tra loro, il movimento è irregolare (più evidente e creativo);
// - Vibrato: tutte le voci insieme, solo il tono che ondeggia (scegliendolo il Mix va al 100 %).
// Ogni voce ha un ritardo e una velocità un po' diversi (come cantanti veri): spessore anche con poca Depth.
// Il mono senza sorprese: ogni voce sta in un punto tra sinistra e destra con un "pan" che tiene costante la somma
// (sinistra + destra non cambia con Width e Motion): sommato in mono il coro è sempre lo stesso, niente si
// cancella. Width 0 = tutte le voci al centro. Motion: le voci si muovono da sole tra sinistra e destra.
// Feedback (positivo o negativo) da una sola voce (sempre stabile), Tone, Mix, Output. Nel cassetto: Low cut (sotto
// quella frequenza il suono resta asciutto: il basso resta solido) e Warmth (il colore analogico: acuti morbidi e un
// filo di grana). Nessun ritardo sul suono pulito.
class ChorusProcessor final : public SolEffect
{
public:
    ChorusProcessor();

    void prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock) override;
    void reset() override;
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;

    enum class Mode { classic, ensemble, deep, vibrato };
    static constexpr int numModes = 4, maxVoices = 8, numNotes = 9;
    static juce::String modeName (Mode mode);
    static juce::String noteName (int note);
    static double noteBeats (int note);
    static double syncedHz (int note, double bpm); // un giro per nota

    struct StartingPoint
    {
        juce::String name;
        std::vector<std::pair<juce::String, float>> values;
    };

    static const std::vector<StartingPoint>& startingPoints();
    void applyStartingPoint (const StartingPoint& point);

    // Ascolta in mono (sinistra e destra sommate): solo per controllare, non si salva
    void setMonoCheck (bool shouldListenInMono) { monoCheck.store (shouldListenInMono); }
    bool isMonoCheck() const { return monoCheck.load(); }

    // --- Per il pannello ---
    float getInputLevel (int channel) const  { return inputLevels[(size_t) juce::jlimit (0, 1, channel)].load(); }
    float getOutputLevel (int channel) const { return outputLevels[(size_t) juce::jlimit (0, 1, channel)].load(); }
    float getCorrelation() const { return correlation.load(); } // da -1 (in mono si cancella) a +1 (uguale)

    struct VoiceView
    {
        float pan = 0.0f, delayMs = 0.0f, presence = 0.0f; // presence: 0 spenta, 1 accesa (si accende piano)
    };

    VoiceView getVoice (int voice) const;
    double getRateHz() const { return rateNow.load(); }

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void updateFilters();

    struct Voice
    {
        double phase = 0.0, fastPhase = 0.0, motionPhase = 0.0;
        float noiseFrom = 0.0f, noiseTo = 0.0f, noisePosition = 0.0f; // Deep: il movimento irregolare
        float delay = 0.0f, pan = 0.0f, presence = 0.0f;              // ritardo (campioni) e pan di adesso
        juce::Random random;
    };

    struct Channel
    {
        DelayLine line;
        std::array<EqFilters::State, 2> lowStates {}, highStates {}; // il crossover di Low cut (LR 24 dB)
        EqFilters::State warmState {}, toneState {};
        float feedback = 0.0f;
    };

    std::atomic<float>* mode = nullptr;
    std::atomic<float>* rate = nullptr;
    std::atomic<float>* sync = nullptr;
    std::atomic<float>* note = nullptr;
    std::atomic<float>* depth = nullptr;
    std::atomic<float>* delay = nullptr;
    std::atomic<float>* voices = nullptr;
    std::atomic<float>* width = nullptr;
    std::atomic<float>* motion = nullptr;
    std::atomic<float>* feedback = nullptr;
    std::atomic<float>* tone = nullptr;
    std::atomic<float>* mix = nullptr;
    std::atomic<float>* output = nullptr;
    std::atomic<float>* lowCut = nullptr;
    std::atomic<float>* warmth = nullptr;

    double currentSampleRate = 44100.0;
    std::array<Voice, maxVoices> voiceStates;
    std::array<Channel, 2> channels;
    EqFilters::Coefficients lowPassCoefficients, highPassCoefficients, warmCoefficients, toneCoefficients;
    juce::SmoothedValue<float> smoothDelay, smoothDepth, smoothWidth, smoothMotion, smoothFeedback, smoothMix, smoothOutput;
    double meanLeftRight = 0.0, meanLeft = 0.0, meanRight = 0.0;

    std::atomic<bool> monoCheck { false };
    std::array<std::atomic<float>, 2> inputLevels {}, outputLevels {};
    std::atomic<float> correlation { 1.0f };
    std::atomic<double> rateNow { 0.5 };
    std::array<std::atomic<float>, maxVoices> viewPan {}, viewDelay {}, viewPresence {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChorusProcessor)
};
