#pragma once

#include <juce_dsp/juce_dsp.h>
#include "SolEffect.h"
#include "Sidechain.h"
#include "EffectPresets.h"

// SOL MORPH: trasforma quello che la traccia suona (una batteria, un arpeggio, una voce) in qualcos'altro, mentre suona.
// Il cuore è MORPH, che parte dal centro (il suono com'è): verso TEXTURE (in su) il suono si scioglie in un pad,
// verso RHYTHM (in giù) si taglia in un ritmo.
// TEXTURE lavora sullo spettro (2048 punti, ogni 512, 256 o 128 campioni secondo Quality):
// - Soften: gli attacchi crescono piano (lo spettro sale con calma, i colpi perdono lo schiocco);
// - Smear: ogni frequenza resta e sfuma lentamente (fino a sei secondi) e le fasi si sciolgono: il suono si spalma;
// - Tune: l'energia di ogni frequenza va sulla nota più vicina della scala (Key, Scale), in tutte le ottave, e lì
//   suona come una nota pura: il colpo diventa un accordo;
// - Freeze: lo spettro si ferma dov'è e continua a suonare.
// - GRAINS: dal suono trasformato degli ultimi quattro secondi nascono tanti piccoli pezzi (grani) che suonano uno
//   sopra l'altro: Size (quanto è lungo un grano), Density (quanti al secondo), Scatter (da quanto indietro, a caso,
//   e un po' stonati), Pitch (più su o più giù), Reverse (metà al contrario). Con Freeze i grani pescano dal suono
//   fermo. Grains dice quanto si sente la nuvola.
// MORPH porta su insieme le manopole (Soften per prima, poi Smear, Tune, per ultimi i grani): dicono fin dove arrivano.
// RHYTHM taglia il suono a tempo col brano: 16 passi (Rate: quanto è lungo un passo), sui passi accesi un colpo:
// - Gate: quanto del passo resta aperto; Decay: il colpo si spegne (da piatto a secco, come una corda pizzicata);
// - Pitch: il colpo parte più su (o più giù) e scivola sulla sua nota (un laser, un tom);
// - Chance: ogni tanto un colpo sorprende: salta, ripete il colpo prima (balbetta) o salta d'ottava.
// Scendendo con MORPH prima il suono pulsa, poi si chiude fra un colpo e l'altro, per ultimi arrivano Decay, Pitch e
// Chance. Con Freeze il suono fermo viene tagliato a tempo.
// LAB: un'altra traccia (Source B, col sidechain) entra nello spettro:
// - A <-> B: fino a 60 % il suono prende il colore di B (le sue frequenze forti e deboli), oltre suonano le frequenze di
//   B, col ritmo e il volume del suono (la batteria che canta con la voce);
// - Follow: il suono suona quando suona B (0: per conto suo, 1: solo quando B suona).
// EVOLVE: una curva lenta (Rise, Fall, Rise & fall, Wave, Drift) lunga da 1 a 32 battute, a tempo col brano, che
// sposta da sola MORPH (o A <-> B, Smear, Tune, Grains) di Amount.
// I preset: quelli pronti (per la batteria, la voce, i synth, LAB, EVOLVE) e GENERATE, che inventa un suono nuovo di uno
// stile (Pad, Choir, Cloud, Chop, Glitch, Lab, Evolving; Any ne pesca uno): dentro i confini dello stile tutto è a caso.
// Né i preset né GENERATE toccano Key, Quality e Source B (sono del brano e del computer).
// RENDER: la traccia (tutta o solo il loop) diventa audio su una traccia nuova sotto, da tagliare e spostare.
// Mix, Width (della parte trasformata), Output. Ritardo: 2048 campioni, con ogni Quality (Sol DAW lo compensa).
class MorphProcessor final : public SolEffect,
                             public Sidechain::User
{
public:
    MorphProcessor();

    void prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock) override;
    void reset() override;
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override;
    using AudioProcessor::processBlock;
    double getTailLengthSeconds() const override { return 8.0; }

    juce::AudioProcessorEditor* createEditor() override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    static constexpr int fftOrder = 11, fftSize = 1 << fftOrder, numBins = fftSize / 2 + 1, numBands = 64;

    static const juce::StringArray& keyNames();   // "C", "C#"...
    static const juce::StringArray& scaleNames(); // "Minor", "Major"...
    static int hopFor (int quality);              // Eco 512, Normal 256, High 128

    // Quanto è avanti ognuna delle tre (da MORPH e dalla manopola), e quanto suono trasformato esce
    struct Amounts
    {
        float soften = 0.0f, smear = 0.0f, tune = 0.0f, wet = 0.0f, grains = 0.0f;
    };

    static Amounts amountsFor (float morph, float soften, float smear, float tune, bool freeze, float grains = 0.0f);
    static constexpr int maxGrains = 64;

    // RHYTHM: quanto passa fra un colpo e l'altro (1 = tutto, 0 = silenzio), e quanto contano Decay, Pitch e Chance
    struct RhythmAmounts
    {
        float active = 0.0f, floor = 1.0f, late = 0.0f;
    };

    static RhythmAmounts rhythmFor (float morph);
    static constexpr int numSteps = 16, numRates = 6;
    static juce::String rateName (int rate); // "1/4", "1/8"...
    static double rateBeats (int rate);      // quanti quarti dura un passo
    static const std::vector<std::pair<juce::String, std::array<bool, numSteps>>>& rhythmPatterns();
    std::array<bool, numSteps> getSteps() const;
    void setSteps (const std::array<bool, numSteps>& steps); // si scrive nel brano (come un gesto)
    juce::String patternName() const;                        // il disegno pronto che corrisponde, o "Custom"
    void randomSteps();
    int getStepNow() const { return stepShown.load(); }      // il passo che suona (per lo schermo), -1 se fermo

    // LAB: da quale canale arriva Source B (si salva nel brano)
    Sidechain::Request request() const override;
    void setLabSource (Sidechain::Kind kind, int index);
    std::pair<Sidechain::Kind, int> getLabSource() const;

    // EVOLVE: la curva (da 0 a 1) nel punto phase (da 0 a 1) del giro cycle; i nomi per i menu
    static float evolveCurve (int shape, double phase, juce::int64 cycle = 0);
    static const juce::StringArray& evolveLengthNames(); // "1 bar"... "32 bars"
    static const juce::StringArray& evolveShapeNames();  // "Rise"...
    static const juce::StringArray& evolveTargetNames(); // "Morph"...
    static int evolveBars (int length);
    float getMorphNow() const        { return morphShown.load(); }   // MORPH con EVOLVE (per lo schermo)
    float getEvolvePhase() const     { return evolvePhaseShown.load(); } // dove è la curva, -1 se EVOLVE è spento
    bool isLabOn() const             { return labShown.load(); }         // LAB sta ascoltando B

    // I preset pronti, gli stili di GENERATE ("Any" per primo), un suono nuovo di uno stile (con un nome inventato),
    // mettere un preset (Key e Quality restano); lo stile scelto per GENERATE si salva nel brano
    static const std::vector<EffectPresets::Factory>& factoryPresets();
    static const juce::StringArray& generateStyles();
    static const juce::StringArray& presetKeeps(); // "key", "quality"
    static EffectPresets::Factory generate (const juce::String& style, juce::Random& random);
    void applyPreset (const EffectPresets::Factory& preset);
    juce::String getGenerateStyle() const;
    void setGenerateStyle (const juce::String& style);

    // RENDER: la traccia con Morph diventa audio, su una traccia nuova sotto; questa si zittisce e tiene Morph, per
    // rifarla. Lo fa Sol DAW (MainComponent): qui si chiede soltanto. wholeBars vuoto: la traccia non ha clip
    struct RenderChoice
    {
        bool onTrack = false; // false: Morph sta su un gruppo o un ritorno (o nei test)
        juce::String trackName, wholeBars, loopBars;
    };

    static inline std::function<RenderChoice (MorphProcessor&)> describeRender;
    static inline std::function<void (MorphProcessor&, bool loopOnly)> onRender;

    // Per lo schermo: lo spettro che entra e quello che esce, in 64 bande (da 40 Hz a 16 kHz), da 0 a 1
    float getBandIn (int band) const  { return bandsIn[(size_t) juce::jlimit (0, numBands - 1, band)].load(); }
    float getBandOut (int band) const { return bandsOut[(size_t) juce::jlimit (0, numBands - 1, band)].load(); }
    float getTextureNow() const       { return textureShown.load(); }

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void processFrame (int channel, const Amounts& amounts, bool frozenNow);
    void mapScale();
    float nextRandom();
    void spawnGrain();
    void grainSample (float& left, float& right);
    void startHit (int step, double stepSamples, const RhythmAmounts& amounts);
    void analyseSource();
    void colourFrame (int channel);
    void readSource();

    std::atomic<float>* morph = nullptr;
    std::atomic<float>* soften = nullptr;
    std::atomic<float>* smear = nullptr;
    std::atomic<float>* tune = nullptr;
    std::atomic<float>* key = nullptr;
    std::atomic<float>* scale = nullptr;
    std::atomic<float>* freeze = nullptr;
    std::atomic<float>* quality = nullptr;
    std::atomic<float>* mix = nullptr;
    std::atomic<float>* width = nullptr;
    std::atomic<float>* output = nullptr;
    std::atomic<float>* grains = nullptr;
    std::atomic<float>* grainSize = nullptr;
    std::atomic<float>* grainDensity = nullptr;
    std::atomic<float>* grainScatter = nullptr;
    std::atomic<float>* grainPitch = nullptr;
    std::atomic<float>* grainReverse = nullptr;
    std::atomic<float>* rhythmRate = nullptr;
    std::atomic<float>* rhythmGate = nullptr;
    std::atomic<float>* rhythmDecay = nullptr;
    std::atomic<float>* rhythmPitch = nullptr;
    std::atomic<float>* rhythmChance = nullptr;
    std::array<std::atomic<float>*, numSteps> rhythmSteps {};
    std::atomic<float>* labBlend = nullptr;
    std::atomic<float>* labFollow = nullptr;
    std::atomic<float>* evolveOn = nullptr;
    std::atomic<float>* evolveLength = nullptr;
    std::atomic<float>* evolveShape = nullptr;
    std::atomic<float>* evolveTarget = nullptr;
    std::atomic<float>* evolveAmount = nullptr;

    double sampleRate = 44100.0;
    int hop = 256, rover = 0, inLatency = fftSize - 256, mappedKey = -1, mappedScale = -1;
    float scaleFactor = 1.0f;
    juce::dsp::FFT fft { fftOrder };
    std::vector<float> window;
    std::array<std::vector<float>, 2> inFifo, outFifo, accumulator, spectrum, dryRing;
    std::array<std::vector<float>, 2> smoothed, held, phases, tunedPhases;
    std::vector<float> gathered;
    std::vector<int> targetBin;
    std::vector<float> targetAdvance; // di quanto gira la fase di una nota pura in un passo
    int dryWrite = 0;
    bool wasFrozen = false;
    juce::uint32 seed = 0x9e3779b9u;
    juce::SmoothedValue<float> smoothWet, smoothMix, smoothOutput, smoothWidth;
    Amounts amountsNow;

    // GRAINS: il suono trasformato degli ultimi secondi, i grani che suonano, quando nasce il prossimo
    struct Grain
    {
        bool active = false, reverse = false;
        double position = 0.0, step = 1.0;
        int length = 1, age = 0;
        float left = 0.7f, right = 0.7f;
    };

    std::array<std::vector<float>, 2> capture;
    int captureWrite = 0, captureMask = 0, untilGrain = 0;
    std::array<Grain, maxGrains> grainList;
    std::vector<float> grainWindow;
    juce::SmoothedValue<float> smoothGrains;

    // RHYTHM: il suono che entra (per rileggerlo: i colpi, le ripetizioni, l'altezza), il colpo che suona
    struct Hit
    {
        bool active = false;
        juce::int64 start = 0;
        double read = 0.0;
        int age = 0, length = 1;
        float pitch = 0.0f, decay = 0.0f;
    };

    std::array<std::vector<float>, 2> rhythmRing;
    juce::int64 rhythmWrite = 0, lastStepIndex = std::numeric_limits<juce::int64>::min(), lastHitStart = -1;
    int rhythmMask = 0;
    double freeBeats = 0.0;
    Hit hit;
    juce::SmoothedValue<float> smoothRhythm;
    std::atomic<int> stepShown { -1 };

    // LAB: il suono di B (in mono) per lo spettro, le sue frequenze, quanto è forte (e il massimo recente), il volume
    // che ne segue; quanto colore, quanto B, quanto Follow in questo blocco
    std::vector<float> sourceFifo, sourceData, sourceMagnitude, sourceEnvelope, sums, labMagnitude, labEnvelope, labTarget;
    float sourceLevel = 0.0f, sourcePeak = 0.0f, followGain = 1.0f;
    float labColour = 0.0f, labSwap = 0.0f, labFollowNow = 0.0f;
    bool labActive = false;
    std::atomic<int> sourceKind { (int) Sidechain::Kind::none }, sourceIndex { -1 };

    std::atomic<float> morphShown { 0.0f }, evolvePhaseShown { -1.0f };
    std::atomic<bool> labShown { false };
    std::array<std::atomic<float>, numBands> bandsIn {}, bandsOut {};
    std::atomic<float> textureShown { 0.0f };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MorphProcessor)
};
