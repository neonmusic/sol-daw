#pragma once

#include "SolEffect.h"
#include "Sidechain.h"
#include "SpectrumTap.h"

// Auto Filter: un filtro che si muove da solo. Immediato a mano (Cutoff, Resonance, Drive, quattro tipi e quattro
// pendenze, Clean o Warm), ma con tre sorgenti di movimento che si accendono da sole o insieme e si sommano:
// - LFO: sei forme, a tempo col brano (o in Hz), Amount positivo o negativo, Spread (sinistra e destra sfasate: il
//   suono si allarga), Smooth (ammorbidisce gli scalini);
// - Envelope: il filtro segue il volume del suono (o di un altro canale: la cassa che apre il filtro del basso);
// - Rhythm: 16 passi disegnati, a tempo col brano, con Glide e Swing: il movimento ritmico del filtro.
// Nel cassetto: Movement range (il movimento non va oltre From e To) e Restart on play (LFO e Rhythm ripartono
// dalla battuta quando premi Play). Il filtro è uno State Variable (stabile anche quando si muove veloce), da 12 a
// 48 dB per ottava; Warm piega il suono dentro il filtro (la risonanza "canta", come un filtro analogico).
// Nessun ritardo: il suono pulito del Mix è allineato.
class AutoFilterProcessor final : public SolEffect,
                                  public Sidechain::User
{
public:
    AutoFilterProcessor();

    void prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock) override;
    void reset() override;
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override;
    using AudioProcessor::processBlock;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorEditor* createEditor() override;

    enum class Type { lowPass, highPass, bandPass, notch };
    static constexpr int numTypes = 4, numSlopes = 4, numShapes = 6, numSteps = 16;
    static juce::String typeName (Type type);
    static juce::String shapeName (int shape);

    static constexpr int numLfoNotes = 17, numRhythmNotes = 6;
    static juce::String lfoNoteName (int note);
    static double lfoNoteBeats (int note);
    static juce::String rhythmNoteName (int note);
    static double rhythmNoteBeats (int note);

    // Il valore di una forma dell'LFO (da -1 a 1) a quel punto del giro (cycles: i giri contati da zero)
    static float shapeValue (int shape, double cycles) noexcept;

    // Quanto lascia passare il filtro a quella frequenza (dB): per la curva sullo schermo e per i test
    static float magnitudeDb (Type type, int slope, float resonance, double cutoff, double hz) noexcept;

    // --- Envelope da un altro canale ---
    Sidechain::Request request() const override;
    void setEnvelopeSource (Sidechain::Kind kind, int index); // si salva nel brano
    std::pair<Sidechain::Kind, int> getEnvelopeSource() const;

    struct StartingPoint
    {
        juce::String name;
        std::vector<std::pair<juce::String, float>> values;
    };

    static const std::vector<StartingPoint>& startingPoints();
    void applyStartingPoint (const StartingPoint& point);

    // I disegni di Rhythm pronti (16 altezze da 0 a 1)
    static const std::vector<std::pair<juce::String, std::array<float, numSteps>>>& rhythmPatterns();
    void setSteps (const std::array<float, numSteps>& heights);

    // --- Per il pannello ---
    float getInputLevel (int channel) const  { return inputLevels[(size_t) juce::jlimit (0, 1, channel)].load(); }
    float getOutputLevel (int channel) const { return outputLevels[(size_t) juce::jlimit (0, 1, channel)].load(); }
    float getCurrentCutoff (int channel) const { return currentCutoff[(size_t) juce::jlimit (0, 1, channel)].load(); }
    int getCurrentStep() const { return currentStep.load(); }
    const SpectrumTap& getSpectrum() const { return spectrum; }

    // Dove è stato il taglio (sinistra), 120 punti al secondo: per la striscia MOVEMENT
    static constexpr int movementSize = 512, movementRate = 120;
    float getMovement (int index) const noexcept; // dal più vecchio (0) al più nuovo (movementSize - 1)

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void readSource();

    // Un pezzo di filtro a 2 poli (Cytomic SVF): ic1 e ic2 sono i suoi due "ricordi"
    struct Stage
    {
        float ic1 = 0.0f, ic2 = 0.0f;
    };

    struct Channel
    {
        std::array<Stage, numSlopes> stages {};
        float lfoSmoothed = 0.0f, logCutoff = 10.0f;
        double meanIn = 0.0, meanOut = 0.0; // per Auto gain
    };

    float filterSample (Channel& channel, float x, float g, Type type, int stageCount, const std::array<float, numSlopes>& damping,
                        bool warm) noexcept;

    std::atomic<float>* type = nullptr;
    std::atomic<float>* slope = nullptr;
    std::atomic<float>* cutoff = nullptr;
    std::atomic<float>* resonance = nullptr;
    std::atomic<float>* drive = nullptr;
    std::atomic<float>* character = nullptr;
    std::atomic<float>* lfoOn = nullptr;
    std::atomic<float>* lfoShape = nullptr;
    std::atomic<float>* lfoSync = nullptr;
    std::atomic<float>* lfoNote = nullptr;
    std::atomic<float>* lfoHz = nullptr;
    std::atomic<float>* lfoAmount = nullptr;
    std::atomic<float>* lfoSpread = nullptr;
    std::atomic<float>* lfoSmooth = nullptr;
    std::atomic<float>* envOn = nullptr;
    std::atomic<float>* envAmount = nullptr;
    std::atomic<float>* envAttack = nullptr;
    std::atomic<float>* envRelease = nullptr;
    std::atomic<float>* envSense = nullptr;
    std::atomic<float>* rhythmOn = nullptr;
    std::atomic<float>* rhythmNote = nullptr;
    std::atomic<float>* rhythmGlide = nullptr;
    std::atomic<float>* rhythmAmount = nullptr;
    std::atomic<float>* rhythmSwing = nullptr;
    std::array<std::atomic<float>*, numSteps> steps {};
    std::atomic<float>* rangeFrom = nullptr;
    std::atomic<float>* rangeTo = nullptr;
    std::atomic<float>* restart = nullptr;
    std::atomic<float>* mix = nullptr;
    std::atomic<float>* output = nullptr;
    std::atomic<float>* autoGain = nullptr;

    double currentSampleRate = 44100.0;
    std::array<Channel, 2> channels;
    juce::SmoothedValue<float> smoothCutoff, smoothDrive, smoothMix, smoothOutput;
    float follower = 0.0f, rhythmValue = 1.0f, compensation = 1.0f;
    double freeBeats = 0.0, lfoCycles = 0.0; // il tempo quando il brano è fermo (o senza Restart), i giri in Hz
    bool wasPlaying = false;
    int movementCountdown = 0;

    std::atomic<int> sourceKind { (int) Sidechain::Kind::none }, sourceIndex { -1 };
    std::array<std::atomic<float>, 2> inputLevels {}, outputLevels {}, currentCutoff {};
    std::atomic<int> currentStep { 0 };
    std::array<std::atomic<float>, movementSize> movement {};
    std::atomic<int> movementWrite { 0 };
    SpectrumTap spectrum;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AutoFilterProcessor)
};
