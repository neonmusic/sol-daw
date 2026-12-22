#pragma once

#include "SolEffect.h"
#include "EqFilters.h"

// La famiglia Autopan / Tremolo: due effetti diversi (l'Autopan muove il suono, il Tremolo lo fa respirare) con lo
// stesso motore LFO (l'idea di Franco). Il motore: quattro forme (Sine, Triangle, Square, Random che scivola),
// Symmetry (salita e discesa diverse), Rate in Hz o a tempo col brano (da 4 battute a 1/32, terzine e puntati: con
// il brano che suona segue la battuta), Phase / Offset (dove parte), Mix, Output, il basso che resta fermo sotto una
// frequenza (Low cut con un crossover LR 24 dB), Mono check (non si salva), la correlazione per la barra MONO e lo
// storico di quello che fa (120 punti al secondo) per lo schermo. Ogni effetto mette il suo in processFrame.
class MotionEffect : public SolEffect
{
public:
    enum class Kind { autopan, tremolo };

    MotionEffect (const juce::String& nameToShow, juce::AudioProcessorValueTreeState::ParameterLayout layout, Kind kindOfEffect);

    void prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock) final;
    void reset() final;
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) final;
    using AudioProcessor::processBlock;

    static void addSharedParameters (juce::AudioProcessorValueTreeState::ParameterLayout& layout, int defaultNote, float defaultDepth,
                                     float defaultLowKeep);

    static constexpr int numShapes = 4, numNotes = 16;
    static juce::String shapeName (int shape);
    static juce::String noteName (int note);
    static double noteBeats (int note);

    // Il valore di una forma (da -1 a 1) a quel punto del giro; symmetry (-1..1) sposta la cima: salita e discesa
    // diverse
    static float shapeValue (int shape, double cycles, float symmetry = 0.0f) noexcept;

    Kind kind() const { return effectKind; }

    struct StartingPoint
    {
        juce::String name;
        std::vector<std::pair<juce::String, float>> values;
    };

    virtual const std::vector<StartingPoint>& startingPoints() const = 0;
    void applyStartingPoint (const StartingPoint& point);

    void setMonoCheck (bool shouldListenInMono) { monoCheck.store (shouldListenInMono); }
    bool isMonoCheck() const { return monoCheck.load(); }

    // --- Per il pannello ---
    float getInputLevel (int channel) const  { return inputLevels[(size_t) juce::jlimit (0, 1, channel)].load(); }
    float getOutputLevel (int channel) const { return outputLevels[(size_t) juce::jlimit (0, 1, channel)].load(); }
    float getCorrelation() const { return correlation.load(); }

    // Quello che l'effetto fa, per lato (l'Autopan: dove sta, da -1 sinistra a 1 destra; il Tremolo: il volume, da
    // 0 a 1), 120 punti al secondo
    static constexpr int historySize = 512, historyRate = 120;
    float getHistory (int index, int channel) const noexcept; // dal più vecchio (0) al più nuovo (historySize - 1)
    double getSecondsPerCycle() const { return cycleSeconds.load(); } // quanto dura un giro (o un passo) adesso

protected:
    virtual void readParameters (double secondsPerCycle) = 0;  // a ogni pezzo
    virtual void resetState() = 0;
    // Il suono sopra Low cut di un campione, per lato; cycles: i giri dell'LFO (con Phase); shown: per lo schermo
    virtual void processFrame (float& left, float& right, double cycles, std::array<float, 2>& shown) noexcept = 0;

    double sampleRate = 44100.0;
    std::atomic<float>* shape = nullptr;
    std::atomic<float>* depth = nullptr;
    std::atomic<float>* smooth = nullptr;

private:
    const Kind effectKind;
    std::atomic<float>* sync = nullptr;
    std::atomic<float>* note = nullptr;
    std::atomic<float>* rate = nullptr;
    std::atomic<float>* phase = nullptr;
    std::atomic<float>* mix = nullptr;
    std::atomic<float>* output = nullptr;
    std::atomic<float>* lowKeep = nullptr;

    struct Channel
    {
        std::array<EqFilters::State, 2> lowStates {}, highStates {};
    };

    std::array<Channel, 2> channels;
    EqFilters::Coefficients lowPassCoefficients, highPassCoefficients;
    juce::SmoothedValue<float> smoothMix, smoothOutput;
    double freeBeats = 0.0, freeCycles = 0.0, meanLeftRight = 0.0, meanLeft = 0.0, meanRight = 0.0;
    bool wasPlaying = false;
    int historyCountdown = 0;

    std::atomic<bool> monoCheck { false };
    std::array<std::atomic<float>, 2> inputLevels {}, outputLevels {};
    std::atomic<float> correlation { 1.0f };
    std::atomic<double> cycleSeconds { 0.5 };
    std::array<std::array<std::atomic<float>, 2>, historySize> history {};
    std::atomic<int> historyWrite { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MotionEffect)
};
