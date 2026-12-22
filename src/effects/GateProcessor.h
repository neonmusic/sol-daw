#pragma once

#include "SolEffect.h"
#include "Sidechain.h"
#include "EqFilters.h"

// SOL GATE: abbassa (o toglie) il suono quando scende sotto la soglia, senza tagliare quello che deve restare:
// - due soglie: si apre sopra Threshold e si chiude solo sotto Threshold - Hysteresis (le code non "balbettano");
// - Attack (quanto ci mette ad aprirsi), Hold (quanto resta aperto prima di chiudersi), Release (quanto ci mette a
//   chiudersi: in dB, come una coda vera), Range (quanto abbassa da chiuso: -80 dB è il silenzio);
// - tre modi: Gate (chiusura netta), Expand (abbassa a poco a poco sotto la soglia, col suo Ratio), Duck (al
//   contrario: abbassa quando il suono c'è);
// - Soft (aperture e chiusure con la curva morbida, il ginocchio dell'Expand) o Hard (netto);
// - Key: chi apre il gate, il suono stesso o un altro canale (il sidechain), con Low cut e High cut per scegliere
//   su che frequenze ascolta (il rullante sì, il charleston no) e Listen per sentirlo;
// - Lookahead: il suono arriva un attimo dopo, così il gate è già aperto sull'attacco (il ritardo è dichiarato);
// - Rhythm: 16 passi a tempo col brano, il gate si apre solo sui passi accesi (con la soglia in fondo: trance gate).
// Per il pannello tiene la storia di quello che sente, di quello che esce e di cosa fa (120 punti al secondo).
class GateProcessor final : public SolEffect,
                            public Sidechain::User
{
public:
    GateProcessor();

    void prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock) override;
    void reset() override;
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override;
    using AudioProcessor::processBlock;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorEditor* createEditor() override;

    enum class Mode { gate, expand, duck };
    enum class State { closed, closing, holding, open };
    static constexpr int numModes = 3, numSteps = 16, numNotes = 6, numLookaheads = 6;
    static juce::String modeName (Mode mode);
    static juce::String noteName (int note);
    static double noteBeats (int note);
    static double lookaheadMs (int choice);

    // Quello che esce (dB) per un suono fermo a inputDb, a gate aperto (opening) o chiuso: la curva sullo schermo
    static float curveDb (Mode mode, bool soft, float inputDb, float threshold, float hysteresis, float range, float ratio, bool opening) noexcept;

    // --- Key da un altro canale ---
    Sidechain::Request request() const override;
    void setKeySource (Sidechain::Kind kind, int index); // si salva nel brano
    std::pair<Sidechain::Kind, int> getKeySource() const;
    bool isReceivingKey() const { return receivingKey.load(); }

    struct StartingPoint
    {
        juce::String name;
        std::vector<std::pair<juce::String, float>> values;
    };

    static const std::vector<StartingPoint>& startingPoints();
    void applyStartingPoint (const StartingPoint& point);

    // I disegni di Rhythm pronti (16 passi accesi o spenti)
    static const std::vector<std::pair<juce::String, std::array<bool, numSteps>>>& rhythmPatterns();
    void setSteps (const std::array<bool, numSteps>& lit);

    // --- Per il pannello ---
    float getInputLevel (int channel) const  { return inputLevels[(size_t) juce::jlimit (0, 1, channel)].load(); }
    float getOutputLevel (int channel) const { return outputLevels[(size_t) juce::jlimit (0, 1, channel)].load(); }
    float getReductionDb() const { return reductionDb.load(); }    // quanto abbassa adesso (0 o negativo)
    float getKeyDb() const { return keyDb.load(); }                // quanto forte sente il key adesso
    State getState() const { return (State) shownState.load(); }
    int getCurrentStep() const { return currentStep.load(); }

    static constexpr int historySize = 512, historyRate = 120;

    struct Point
    {
        float keyDb = -100.0f, outDb = -100.0f, gainDb = 0.0f;
        State state = State::closed;
    };

    Point getHistory (int index) const noexcept; // dal più vecchio (0) al più nuovo (historySize - 1)

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void readSource();
    float nextGainDb (float levelDb, bool allowed) noexcept;

    std::atomic<float>* threshold = nullptr;
    std::atomic<float>* hysteresis = nullptr;
    std::atomic<float>* range = nullptr;
    std::atomic<float>* attack = nullptr;
    std::atomic<float>* hold = nullptr;
    std::atomic<float>* release = nullptr;
    std::atomic<float>* ratio = nullptr;
    std::atomic<float>* mode = nullptr;
    std::atomic<float>* character = nullptr;
    std::atomic<float>* listen = nullptr;
    std::atomic<float>* keyLow = nullptr;
    std::atomic<float>* keyHigh = nullptr;
    std::atomic<float>* lookahead = nullptr;
    std::atomic<float>* rhythm = nullptr;
    std::atomic<float>* note = nullptr;
    std::array<std::atomic<float>*, numSteps> steps {};
    std::atomic<float>* mix = nullptr;
    std::atomic<float>* output = nullptr;

    double sampleRate = 44100.0;

    // Il key: filtrato, poi il picco più alto degli ultimi 15 ms (un'onda di basso non lo fa ricadere fra un giro e
    // l'altro), che quando cala scende morbido (3 ms)
    std::array<std::array<EqFilters::State, 2>, 2> lowStates {}, highStates {};
    EqFilters::Coefficients lowCoefficients, highCoefficients;
    std::vector<float> windowValues;
    std::vector<juce::int64> windowTimes;
    int windowFront = 0, windowCount = 0, windowLength = 1;
    juce::int64 sampleCount = 0;
    float peak = 0.0f, peakFall = 0.0f;
    float detect (float level) noexcept;

    // Il gate: lo stato, il tempo di Hold che resta, e il viaggio del guadagno (da dove parte, quanto ne ha fatto)
    State state = State::closed;
    int holdLeft = 0;
    float gainDb = -80.0f, fromDb = -80.0f, progress = 1.0f;
    bool travelOpening = false;

    // Il ritardo del Lookahead (il suono, non il key)
    juce::AudioBuffer<float> delay;
    int delayWrite = 0;

    juce::SmoothedValue<float> smoothMix, smoothOutput;
    double freeBeats = 0.0;
    int historyCountdown = 0;
    float historyKey = -100.0f, historyOut = -100.0f;

    std::atomic<int> sourceKind { (int) Sidechain::Kind::none }, sourceIndex { -1 };
    std::atomic<bool> receivingKey { false };
    std::array<std::atomic<float>, 2> inputLevels {}, outputLevels {};
    std::atomic<float> reductionDb { 0.0f }, keyDb { -100.0f };
    std::atomic<int> shownState { 0 }, currentStep { 0 };
    std::array<std::array<std::atomic<float>, 4>, historySize> history {};
    std::atomic<int> historyWrite { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GateProcessor)
};
