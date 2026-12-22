#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "SolPadVoice.h"
#include "../synth/SynthFx.h"
#include "PadDesign.h"
#include "PadFx.h"

// Sol Pad: lo strumento per i pad profondi e scuri. Quattro strati (A WAVE le tabelle d'onda, B ANALOG le onde di una
// volta che ondeggiano, C TEXTURE l'aria intorno, D DEPTH il tappeto sotto) mescolati dal quadrato BLEND (che può
// girare da solo), l'Unison per A e B, il filtro, l'inviluppo lungo, CHORD (un tasto suona un accordo) e HOLD (le
// note restano), due LFO lenti che muovono quello che vuoi (anche a battute del brano), e dopo gli effetti di Sol
// Synth (Chorus, Delay, Space con la Hall grande). Come gli altri strumenti di Sol DAW è un AudioProcessor: tutti i
// parametri si automatizzano e il brano salva lo stato.
class SolPadProcessor final : public juce::AudioProcessor
{
public:
    static constexpr int numVoices = 16;
    static constexpr int scopeSize = 4096;

    SolPadProcessor();

    const juce::String getName() const override { return "Sol Pad"; }

    void prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock) override;
    void releaseResources() override {}
    void reset() override;
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override;
    using AudioProcessor::processBlock;

    double getTailLengthSeconds() const override;
    bool acceptsMidi() const override  { return true; }
    bool producesMidi() const override { return false; }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    int getNumPrograms() override                               { return 1; }
    int getCurrentProgram() override                            { return 0; }
    void setCurrentProgram (int) override                       {}
    const juce::String getProgramName (int) override            { return {}; }
    void changeProgramName (int, const juce::String&) override  {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    std::unique_ptr<juce::XmlElement> getStateXml();
    bool setStateXml (const juce::XmlElement& state); // false se non è uno stato di Sol Pad
    bool isAtDefaults() const;

    // I suoni di fabbrica: un nome, uno stile e i parametri che cambiano rispetto al suono di partenza
    struct FactorySound
    {
        juce::String name, style;
        std::vector<std::pair<juce::String, float>> values;
    };

    static const std::vector<FactorySound>& factorySounds();
    void useFactorySound (int index); // come se lo girasse la mano (si annulla, l'automazione lo vede)

    // Un suono intero: tutti i parametri tornano a come appena creati, poi questi valori; e il suo nome
    void applyValues (const PadDesign::Values& values, const juce::String& name);
    PadDesign::Values currentValues() const;

    // GENERATE (un pad nuovo dello stile scelto) e MUTATE (lo stesso, spostato di Amount); gli ultimi 8 suoni per
    // tornarci (il primo è quello da cui sei partito). Solo thread della finestra
    void generate();
    void mutate (float amount);
    juce::String getGenerateStyle() const;
    void setGenerateStyle (const juce::String& style);

    struct Remembered
    {
        juce::String name;
        PadDesign::Values values;
    };

    const std::vector<Remembered>& getHistory() const { return history; }
    void recall (int index);
    juce::String getSoundName() const;
    void setSoundName (const juce::String& name);
    int factoryIndex() const; // -1 se il suono non è uno di fabbrica

    // I nomi delle scelte (per i menu della finestra)
    static const juce::StringArray& targetNames();
    static const juce::StringArray& chordNames();
    static const juce::StringArray& divisionNames();
    static const juce::StringArray& lfoShapeNames();
    static const juce::StringArray& evolveLengthNames(); // "4 bars"... "64 bars"
    static const juce::StringArray& evolveShapeNames();  // "Rise", "Fall", "Rise & fall", "Wave"

    // Le 8 macro (id del parametro e nome): Dark, Depth, Motion, Drift, Air, Space partono dal centro; Shimmer e Freeze da 0
    static const std::vector<std::pair<juce::String, juce::String>>& macros();

    // EVOLVE: il valore della curva in un punto del viaggio (da 0 a 1), da 0 a 1
    static float evolveShape (int shape, double progress);
    float getEvolveProgress() const { return evolveProgressShown.load(); } // dove sei nel viaggio, da 0 a 1

    // Il valore di un LFO in un punto del suo giro (da 0 a 1), da -1 a 1 (anche per disegnarlo)
    static float lfoShape (int shape, double phase, float heldFrom = 0.0f, float heldTo = 0.0f);

    PadSettings currentSettings() const;
    SynthFxSettings fxSettings() const;

    // Per la finestra: le ultime uscite (mono), dove sono gli LFO e il punto di BLEND, le note che suonano, le voci
    bool copyScope (float* destination, int count) const;
    float getLfoPhase (int lfo) const   { return lfoPhaseShown[(size_t) lfo].load(); }
    float getLfoValue (int lfo) const   { return lfoValueShown[(size_t) lfo].load(); }
    juce::Point<float> getBlendPoint() const { return { blendShownX.load(), blendShownY.load() }; }
    float getPositionNow() const        { return positionShown.load(); }
    bool isShimmerSounding() const      { return shimmer.isSounding(); }
    bool isFreezeSounding() const       { return freeze.isSounding(); }
    bool isNoteSounding (int note) const;
    int getActiveVoices() const         { return activeVoices.load(); }
    float getOutputLevel (int channel) const { return outputLevel[(size_t) juce::jlimit (0, 1, channel)].load(); }

    // Le rotelle sullo schermo: l'altezza (torna al centro da sola) e la modulazione (apre il filtro)
    void setPitchWheel (float amount) { wheelPitch.store (amount); }
    void setModWheel (float amount)   { wheelMod.store (amount); }
    float getModWheel() const         { return std::max (wheelMod.load(), ccMod.load()); }

    juce::AudioProcessorValueTreeState parameters;
    juce::MidiKeyboardState keyboard; // la tastiera sullo schermo

    // "Write BLEND" dal quadrato: Sol DAW apre le corsie Blend X e Blend Y della traccia di questo Sol Pad e le mette a
    // scrivere insieme (lo imposta la finestra principale; vuoto nei test)
    static inline std::function<void (SolPadProcessor&)> onWriteBlend;

private:
    // Poly come sempre; Mono una voce sola che scivola da una nota all'altra (i tasti tenuti si ricordano)
    class Engine final : public juce::Synthesiser
    {
    public:
        explicit Engine (std::atomic<float>*& modeParameter) : mode (modeParameter) {}
        void noteOn (int midiChannel, int midiNoteNumber, float velocity) override;
        void noteOff (int midiChannel, int midiNoteNumber, float velocity, bool allowTailOff) override;

    private:
        bool mono() const { return mode != nullptr && mode->load() >= 0.5f; }
        std::atomic<float>*& mode;
        juce::Array<int> held;
        float lastVelocity = 1.0f;
        juce::uint32 serial = 0;
    };

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    float value (const char* id) const;
    void chordAndHold (const juce::MidiBuffer& input, int numSamples);
    void releaseLatched (int samplePosition);
    void advanceLfos (PadSettings& settings, int numSamples);

    std::atomic<float>* voiceModeParameter = nullptr;
    Engine synth { voiceModeParameter };
    SynthFx fx;
    PadFx::Shimmer shimmer;
    PadFx::Freeze freeze;
    juce::SmoothedValue<float> outputGain;

    // Le macro adesso (anche mosse da EVOLVE e dagli LFO) per gli effetti dopo le voci; EVOLVE: quanti quarti sono
    // passati dall'ultimo accordo nuovo, e la deriva lenta della macro Drift
    std::atomic<float> macroSpace { 0.0f }, macroShimmer { 0.0f }, macroFreeze { 0.0f };
    double evolveBeats = 0.0, driftPhase = 0.0;
    std::atomic<float> evolveProgressShown { 0.0f };
    double preparedRate = 44100.0, tempoBpm = 120.0, tempoPpq = 0.0;
    bool tempoPlaying = false;

    // CHORD e HOLD: le note che ogni tasto ha acceso, quante volte suona ogni nota, i tasti tenuti davvero
    juce::MidiBuffer voiced;
    std::array<std::array<int, 8>, 128> chordOf {};
    std::array<int, 128> chordSize {}, soundingCount {};
    std::array<int, 128> keyChannel {};
    std::array<bool, 128> keyDown {};
    bool holding = false;
    int lastChord = 0;

    // Gli LFO (fase, i due valori a caso di S&H fra cui scivola), il giro di BLEND, la rotella del pitch
    struct LfoParameters
    {
        std::atomic<float>* shape = nullptr, *sync = nullptr, *rate = nullptr, *division = nullptr, *amount = nullptr, *target = nullptr;
    };

    std::array<LfoParameters, 2> lfoParameters;
    std::array<std::atomic<float>*, 4> evolveTargets {}, evolveAmounts {};
    std::array<double, 2> lfoPhases {};
    std::array<float, 2> heldFrom {}, heldTo {};
    double orbitPhase = 0.0;
    int lastWheel = 8192;
    std::atomic<float> wheelPitch { 0.0f }, wheelMod { 0.0f }, ccMod { 0.0f };
    juce::Random dice;

    std::array<std::atomic<float>, 2> lfoPhaseShown {}, lfoValueShown {};
    std::atomic<float> blendShownX { 0.5f }, blendShownY { 0.5f }, positionShown { 0.0f };
    std::array<std::atomic<juce::uint64>, 2> soundingNotes {};
    std::atomic<int> activeVoices { 0 };
    std::array<std::atomic<float>, 2> outputLevel {};

    void rememberStart();
    std::vector<Remembered> history;
    juce::Random designDice;

    std::array<float, scopeSize> scope {};
    std::atomic<int> scopeWrite { 0 };
    std::atomic<juce::uint32> lastSoundTime { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SolPadProcessor)
};
