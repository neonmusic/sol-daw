#pragma once

#include "SolEffect.h"
#include "Sidechain.h"
#include "PitchShifter.h"
#include "Hilbert.h"

// SOL PITCH: tre moduli, da soli o insieme, per voci, synth, bassi, texture e trasformazioni estreme:
// - Pitch: sposta la nota (±24 semitoni e i cents) tenendo l'armonia; Keep formants tiene la voce naturale, Formant
//   la colora; Poly (accordi, mix interi) o Mono (una voce, un basso); Quality da Eco a Ultra. Ha un ritardo
//   (dichiarato: Sol lo compensa);
// - Freq Shift: sposta ogni frequenza della stessa quantità in Hz (l'armonia si rompe: metallico, alieno), Up o
//   Down, con la portata (±50, ±500, ±5000 Hz), Fine, Stereo (sinistra e destra diverse) e Feedback (il suono
//   rientra e si sposta ancora, protetto);
// - Ring Mod: moltiplica il suono per un oscillatore (Sine, Triangle, Square, Saw; a tempo col brano con Sync; con
//   un LFO che ne muove la frequenza) o per un altro canale (Key); Depth, Balance (quale delle due bande laterali:
//   sotto, tutte e due, sopra), Spread (sinistra e destra sfasate).
// Routing: Serial (Pitch > Shift > Ring), Parallel (ognuno sul suono originale, poi insieme), Custom (l'ordine si
// sceglie). Ogni modulo ha il suo Mix; poi Mix e Output di tutto, e la protezione dai picchi.
class PitchProcessor final : public SolEffect,
                             public Sidechain::User
{
public:
    PitchProcessor();

    void prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock) override;
    void reset() override;
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override;
    using AudioProcessor::processBlock;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorEditor* createEditor() override;

    enum class Module { pitch, shift, ring };
    enum class Routing { serial, parallel, custom };
    enum class Wave { sine, triangle, square, saw };
    static constexpr int numModules = 3, numOrders = 6, numWaves = 4, numRanges = 3, numNotes = 10;
    static juce::String moduleName (Module module);
    static juce::String onId (Module module);
    static juce::String waveName (Wave wave);
    static std::array<Module, numModules> orderOf (int order);
    static int orderFor (const std::array<Module, numModules>& modules);
    static juce::String orderName (int order);
    static float rangeHz (int range);   // ±50, ±500, ±5000
    static juce::String noteName (int note);
    static double noteBeats (int note);

    // Dove va adesso: la nota (2 = un'ottava su) e lo spostamento in Hz dei due lati
    float pitchRatio() const;
    float shiftHz (int channel) const;
    std::array<Module, numModules> chain() const; // l'ordine che vale adesso (Serial: sempre Pitch > Shift > Ring)

    // --- Key da un altro canale (Ring Mod) ---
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

    // --- Per il pannello ---
    static constexpr int tapSize = 2048;
    float getInputSample (int index) const noexcept;   // gli ultimi campioni che entrano, dal più vecchio
    float getOutputSample (int index) const noexcept;  // e quelli che escono
    float getFeedbackHeld() const { return feedbackHeld.load(); } // il Feedback è stato tenuto a bada (1 = adesso)
    float getClipHeld() const { return clipHeld.load(); }         // un picco è stato arrotondato (1 = adesso)

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout (PitchProcessor* owner);
    void readSource();
    void processPitch (float* left, float* right, int numSamples) noexcept;
    void processShift (float* left, float* right, int numSamples) noexcept;
    void processRing (float* left, float* right, int numSamples, const float* keyLeft, const float* keyRight) noexcept;
    float oscillator (Wave wave, double phase, double increment) const noexcept;

    struct Line
    {
        std::vector<float> data;
        int mask = 0, write = 0;

        void allocate (int samples)
        {
            data.assign ((size_t) juce::nextPowerOfTwo (std::max (8, samples + 1)), 0.0f);
            mask = (int) data.size() - 1;
            write = 0;
        }

        void clear() { std::fill (data.begin(), data.end(), 0.0f); }

        float exchange (float value, int delay) noexcept
        {
            data[(size_t) write] = value;
            const auto out = data[(size_t) ((write - delay) & mask)];
            write = (write + 1) & mask;
            return out;
        }

        float read (int delay) const noexcept { return data[(size_t) ((write - 1 - delay) & mask)]; }
        void push (float value) noexcept { data[(size_t) write] = value; write = (write + 1) & mask; }
    };

    std::array<std::atomic<float>*, numModules> moduleOn {};
    std::atomic<float>* routing = nullptr;
    std::atomic<float>* order = nullptr;
    std::atomic<float>* semitones = nullptr;
    std::atomic<float>* cents = nullptr;
    std::atomic<float>* formant = nullptr;
    std::atomic<float>* keepFormants = nullptr;
    std::atomic<float>* pitchMode = nullptr;
    std::atomic<float>* quality = nullptr;
    std::atomic<float>* pitchMix = nullptr;
    std::atomic<float>* range = nullptr; // anche per scrivere i valori in Hz (dipendono dalla portata)
    std::atomic<float>* shift = nullptr;
    std::atomic<float>* direction = nullptr;
    std::atomic<float>* shiftFine = nullptr;
    std::atomic<float>* shiftStereo = nullptr;
    std::atomic<float>* feedback = nullptr;
    std::atomic<float>* shiftMix = nullptr;
    std::atomic<float>* ringFrequency = nullptr;
    std::atomic<float>* wave = nullptr;
    std::atomic<float>* source = nullptr;
    std::atomic<float>* sync = nullptr;
    std::atomic<float>* syncNote = nullptr;
    std::atomic<float>* depth = nullptr;
    std::atomic<float>* balance = nullptr;
    std::atomic<float>* spread = nullptr;
    std::atomic<float>* lfoRate = nullptr;
    std::atomic<float>* lfoAmount = nullptr;
    std::atomic<float>* ringMix = nullptr;
    std::atomic<float>* mix = nullptr;
    std::atomic<float>* output = nullptr;

    double currentSampleRate = 44100.0;
    int maxBlock = 512;
    PitchShifter shifter;

    std::array<Line, 2> pitchDry, feedbackLines, globalDry;
    std::array<std::array<Line, 2>, numModules> align;          // Parallel: gli altri rami aspettano il Pitch
    juce::AudioBuffer<float> dryBlock, pitchBlock, scratch;
    std::array<juce::AudioBuffer<float>, numModules> branches;
    std::array<Hilbert, 2> shiftHilbert, ringHilbert, modulatorHilbert;
    std::array<double, 2> shiftPhase {};
    double ringPhase = 0.0, lfoPhase = 0.0;
    int feedbackDelay = 480;
    bool shiftHeld = false;

    juce::SmoothedValue<float> smoothShiftLeft, smoothShiftRight, smoothRingHz, smoothPitchMix, smoothShiftMix, smoothRingMix, smoothMix, smoothOutput;

    std::atomic<int> sourceKind { (int) Sidechain::Kind::none }, sourceIndex { -1 };
    std::atomic<bool> receivingKey { false };
    std::array<std::atomic<float>, tapSize> inputTap {}, outputTap {};
    std::atomic<int> tapWrite { 0 };
    std::atomic<float> feedbackHeld { 0.0f }, clipHeld { 0.0f };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PitchProcessor)
};
