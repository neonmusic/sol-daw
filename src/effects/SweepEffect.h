#pragma once

#include <complex>
#include "SolEffect.h"
#include "EqFilters.h"

// La famiglia Phaser / Flanger: due effetti diversi con lo stesso motore di modulazione (l'idea di Franco: "un motore
// comune di modulazione, due algoritmi DSP indipendenti, due interfacce dedicate").
// Il motore muove un "controllo" (circa da -1 a 1) che ogni effetto trasforma nel suo valore (il Phaser in Hz, il
// Flanger in ms):
// - LFO: tre forme (Sine, Triangle, Random che scivola), Rate in Hz o a tempo col brano (con il brano che suona segue
//   la battuta), Depth, Stereo (0° = lo stesso movimento sui due lati, 180° = opposto), Phase (dove parte);
// - Envelope: il movimento segue il volume, morbido (Sense, Attack, Release, Amount);
// - Endless Rise / Fall: la spirale infinita. Tre copie dell'effetto scorrono sfasate di un terzo; ognuna entra
//   piano dal basso e sfuma prima della cima (i pesi sin² sommano sempre uguale): le tacche salgono (o scendono) per
//   sempre e l'orecchio non sente mai il ritorno. Rate = la velocità, Depth = quanto è larga la scansione.
// Intorno: Low cut (sotto la frequenza il suono resta asciutto), Warmth, Mix (pulito e effetto a pari volume a 50 %,
// nessuno scatto: a 0 il suono passa identico), Output, Auto gain (lento), Mono check (non si salva), la
// correlazione per la barra MONO. Sicurezza: niente salti (tutto ammorbidito, Endless entra e esce in dissolvenza),
// via la continua, il feedback piegato (non può crescere all'infinito).
class SweepEffect : public SolEffect
{
public:
    SweepEffect (const juce::String& nameToShow, juce::AudioProcessorValueTreeState::ParameterLayout layout);

    void prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock) final;
    void reset() final;
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) final;
    using AudioProcessor::processBlock;

    // I parametri del motore (ogni effetto li aggiunge ai suoi)
    static void addSharedParameters (juce::AudioProcessorValueTreeState::ParameterLayout& layout, int defaultNote, float defaultDepth);

    enum class Endless { off, rise, fall };
    static constexpr int numShapes = 3, numNotes = 9, numCores = 4; // la copia 0 per l'LFO, 1-3 per Endless
    static juce::String shapeName (int shape);
    static juce::String noteName (int note);
    static double noteBeats (int note);
    static float shapeValue (int shape, double cycles) noexcept;

    // --- Quello che ogni effetto dice di sé (per il pannello) ---
    struct Look
    {
        juce::String title;                          // "SOL PHASER"
        std::array<juce::String, 3> knobIds, knobTitles; // la manopola grande e le due piccole
        juce::String bigLabel;                        // "NOTCHES"
        bool throughZero = false;                     // il pulsante Through zero
    };

    virtual Look look() const = 0;
    virtual juce::String bigNumber() const = 0;     // "4", "2.4"
    virtual juce::String statusText() const = 0;    // "800 Hz", "T. ZERO"
    virtual float responseDb (double hz, double value) const = 0; // la curva sullo schermo (con Feedback e Mix)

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
    float getCoreValue (int core, int channel) const;   // il valore di adesso (Hz o ms) di una copia, per lato
    float getCoreWeight (int core) const;               // quanto si sente (0..1)
    float getLfoPhase() const { return lfoPhase.load(); }        // da 0 a 1 nel giro dell'LFO
    float getEndlessPhase() const { return endlessPhase.load(); } // da 0 a 1 nella scansione

protected:
    // Quello che fa ogni effetto
    virtual void prepareCores (double sampleRate, int maximumExpectedSamplesPerBlock) = 0;
    virtual void resetCores() = 0;
    virtual void beginBlock() = 0;                                        // legge i suoi parametri
    virtual void nextSample() noexcept {}                                 // una volta per campione, prima delle copie
    virtual double valueFor (float control) const noexcept = 0;           // dal controllo a Hz o ms
    virtual float processCore (int core, int channel, float input, double value) noexcept = 0;
    virtual float alignDry (int channel, float input) noexcept { (void) channel; return input; } // Through zero
    virtual int latencyNow() const { return 0; }

    float mixNow() const { return currentMix; }
    double sampleRate = 44100.0;

private:
    std::atomic<float>* lfoOn = nullptr;
    std::atomic<float>* shape = nullptr;
    std::atomic<float>* sync = nullptr;
    std::atomic<float>* note = nullptr;
    std::atomic<float>* rate = nullptr;
    std::atomic<float>* depth = nullptr;
    std::atomic<float>* stereo = nullptr;
    std::atomic<float>* phase = nullptr;
    std::atomic<float>* endless = nullptr;
    std::atomic<float>* envOn = nullptr;
    std::atomic<float>* envAmount = nullptr;
    std::atomic<float>* envSense = nullptr;
    std::atomic<float>* envAttack = nullptr;
    std::atomic<float>* envRelease = nullptr;
    std::atomic<float>* mix = nullptr;
    std::atomic<float>* output = nullptr;
    std::atomic<float>* lowCut = nullptr;
    std::atomic<float>* warmth = nullptr;
    std::atomic<float>* autoGain = nullptr;

    struct Channel
    {
        std::array<EqFilters::State, 2> lowStates {}, highStates {};
        EqFilters::State warmState {};
        std::array<float, numCores> control {};
        float dcIn = 0.0f, dcOut = 0.0f;
    };

    std::array<Channel, 2> channels;
    EqFilters::Coefficients lowPassCoefficients, highPassCoefficients, warmCoefficients;
    juce::SmoothedValue<float> smoothDepth, smoothMix, smoothOutput, smoothStereo;
    float follower = 0.0f, endlessWeight = 0.0f, compensation = 1.0f, currentMix = 0.5f;
    double freeBeats = 0.0, lfoCycles = 0.0, endlessCycles = 0.0, meanIn = 0.0, meanOut = 0.0;
    double meanLeftRight = 0.0, meanLeft = 0.0, meanRight = 0.0;
    bool wasPlaying = false;

    std::atomic<bool> monoCheck { false };
    std::array<std::atomic<float>, 2> inputLevels {}, outputLevels {};
    std::array<std::array<std::atomic<float>, 2>, numCores> coreValues {};
    std::array<std::atomic<float>, numCores> coreWeights {};
    std::atomic<float> correlation { 1.0f }, lfoPhase { 0.0f }, endlessPhase { 0.0f };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SweepEffect)
};
