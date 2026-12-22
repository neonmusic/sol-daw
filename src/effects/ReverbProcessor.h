#pragma once

#include <juce_dsp/juce_dsp.h>
#include "SolEffect.h"
#include "EqFilters.h"
#include "DelayLine.h"

// Reverb: il riverbero di Sol DAW. Dentro c'è una rete di 16 linee di ritardo che si passano il suono a vicenda (una
// "feedback delay network"): ogni giro il suono si mescola fra tutte le linee e si spegne piano, i bassi e gli acuti
// con i loro tempi (Low ×, High ×). Le linee (lunghe un numero primo di campioni) si muovono un poco (MOD), ognuna al
// suo passo: le risonanze non restano mai ferme, la coda è morbida, mai metallica.
// Davanti: il Low cut e l'High cut (solo sul riverbero), il Pre-delay (anche a tempo col brano), le prime riflessioni
// (Early) e la diffusione che sparpaglia il suono prima che entri nella rete.
// Sette modi, ognuno con le sue misure e il suo carattere:
// - Room, Chamber, Hall: stanza, camera d'eco, sala da concerto;
// - Plate: la lastra, densa e brillante subito, bella sulla voce;
// - Space: enorme, code lunghissime e mosse;
// - Shimmer: nella coda gira anche il suono un'ottava sopra, che sale e sale;
// - Bloom: il riverbero cresce piano, come un'onda, prima di spegnersi.
// Color: Now (pulito), 80s (più scuro, un po' di grana digitale), 70s (ancora più scuro e più mosso).
// Freeze: la coda resta ferma per sempre (il suono nuovo non entra più).
// Nel cassetto:
// - Drive: un po' di sporco caldo, Tape (nastro, morbido), Tube (valvola, armoniche pari) o Fuzz (ruvido), prima del
//   riverbero (Pre) o sulla coda (Post); un suono piccolo resta uguale, si arrotondano le punte;
// - Duck: la coda si abbassa mentre il suono che entra suona (la voce) e torna su nelle pause;
// - Gate: la coda si chiude di colpo quando il suono che entra scende sotto la soglia, dopo Hold (il rullante anni '80).
class ReverbProcessor final : public SolEffect
{
public:
    ReverbProcessor();

    void prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock) override;
    void reset() override;
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override;
    using AudioProcessor::processBlock;

    double getTailLengthSeconds() const override { return 30.0; }
    juce::AudioProcessorEditor* createEditor() override;

    enum class Mode { room, chamber, hall, plate, space, shimmer, bloom };
    static constexpr int numModes = 7;
    static juce::String modeName (Mode mode);

    enum class Color { now, eighties, seventies };
    enum class Drive { tape, tube, fuzz };

    // Una saturazione: un suono piccolo esce uguale, le punte si arrotondano (amount da 0 a 1)
    static float saturate (Drive type, float sample, float amount);

    // I punti di partenza (tasto destro sul pannello): un nome e i valori dei parametri
    struct StartingPoint
    {
        juce::String name;
        std::vector<std::pair<juce::String, float>> values;
    };

    static const std::vector<StartingPoint>& startingPoints();
    void applyStartingPoint (const StartingPoint& point);

    // Il Pre-delay in millisecondi, come lo sente adesso (con Sync: dalla nota e dal tempo del brano)
    float preDelayMs() const;
    static juce::String noteName (int note);

    // --- Per il pannello ---
    float getLevel (int channel) const { return levels[(size_t) juce::jlimit (0, 1, channel)].load(); }
    float getTailLevel() const { return tailLevel.load(); } // quanto suona la coda adesso (0..1 circa)

    // La storia degli ultimi 4 secondi (60 punti al secondo, in dB, dal più vecchio): la coda che esce, la coda
    // senza Duck e Gate, il suono che entra (quello che Duck e Gate ascoltano)
    static constexpr int historySize = 240;
    enum class History { tail, untouched, input };
    float getHistory (History which, int index) const;
    double getSampleRate() const { return currentSampleRate; }

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    using Delay = DelayLine;
    using Allpass = AllpassLine;

    // Uno shelf a un polo (per i tempi dei bassi e degli acuti in ogni linea)
    struct Shelf
    {
        float b0 = 1.0f, b1 = 0.0f, a1 = 0.0f, z = 0.0f;

        float process (float input) noexcept
        {
            const auto y = b0 * input + z;
            z = b1 * input - a1 * y;
            return y;
        }
    };

    struct Line
    {
        Delay delay;
        Allpass diffuser;            // dentro il giro: più densità
        Shelf lowShelf, highShelf;
        float gain = 0.5f, colorState = 0.0f, lfoPhase = 0.0f, lfoPhase2 = 0.0f, lfoSpeed = 1.0f;
    };

    struct ModeShape;
    static const ModeShape& shapeOf (Mode mode);

    void configureMode (Mode mode);
    void updateLoop (float decaySeconds, float sizeScale);
    void updateFilters();

    // I parametri
    std::atomic<float>* mode = nullptr;
    std::atomic<float>* color = nullptr;
    std::atomic<float>* freeze = nullptr;
    std::atomic<float>* modAmount = nullptr;
    std::atomic<float>* modRate = nullptr;
    std::atomic<float>* lowCut = nullptr;
    std::atomic<float>* highCut = nullptr;
    std::atomic<float>* preDelay = nullptr;
    std::atomic<float>* preSync = nullptr;
    std::atomic<float>* preNote = nullptr;
    std::atomic<float>* diffusion = nullptr;
    std::atomic<float>* size = nullptr;
    std::atomic<float>* width = nullptr;
    std::atomic<float>* mix = nullptr;
    std::atomic<float>* early = nullptr;
    std::atomic<float>* decay = nullptr;
    std::atomic<float>* lowMult = nullptr;
    std::atomic<float>* lowFreq = nullptr;
    std::atomic<float>* highMult = nullptr;
    std::atomic<float>* highFreq = nullptr;
    std::atomic<float>* output = nullptr;
    std::atomic<float>* driveOn = nullptr;
    std::atomic<float>* driveAmount = nullptr;
    std::atomic<float>* driveType = nullptr;
    std::atomic<float>* drivePost = nullptr;
    std::atomic<float>* duckOn = nullptr;
    std::atomic<float>* duckAmount = nullptr;
    std::atomic<float>* duckRelease = nullptr;
    std::atomic<float>* gateOn = nullptr;
    std::atomic<float>* gateThreshold = nullptr;
    std::atomic<float>* gateHold = nullptr;

    double currentSampleRate = 44100.0;
    int currentMode = -1, pendingMode = -1;
    float fade = 1.0f; // cambiando modo la coda sfuma via, si rifà tutto e poi torna

    // Davanti al riverbero
    std::array<EqFilters::Coefficients, 2> inputFilters;     // Low cut, High cut
    std::array<std::array<EqFilters::State, 2>, 2> inputStates {};
    float currentLowCut = -1.0f, currentHighCut = -1.0f;
    std::array<Delay, 2> preDelayLines;
    juce::SmoothedValue<float> smoothPreDelay;

    // Le prime riflessioni
    std::array<Delay, 2> earlyLines;
    struct Tap { int left = 1, right = 1; float gain = 0.0f; };
    std::vector<Tap> taps;
    std::array<float, 2> earlySoften {};

    // La diffusione davanti alla rete (e, in Bloom, le onde lunghe)
    std::array<std::array<Allpass, 4>, 2> inputDiffusers;
    std::array<std::array<Allpass, 6>, 2> bloomDiffusers;

    // La rete
    static constexpr int numLines = 16;
    std::array<Line, numLines> lines;
    std::array<float, numLines> baseLengths {}; // in campioni, con Size = 1
    float maxModulation = 0.0f;                  // campioni, con MOD al 100 %

    // Shimmer: l'ottava sopra, che gira nella coda
    Delay shimmerLine;
    float shimmerPhase = 0.0f, shimmerSoften = 0.0f;

    juce::SmoothedValue<float> smoothSize, smoothMix, smoothWidth, smoothEarly, smoothOutput, smoothFreeze;
    float colorCoefficient = 1.0f;   // il passa-basso del colore nel giro (1 = niente)
    float modulationScale = 1.0f;    // 80s e 70s si muovono di più
    bool grain = false;              // 80s: un po' di grana digitale sul suono che entra

    // Il cassetto
    juce::SmoothedValue<float> smoothDrive;
    std::array<float, 2> dcIn {}, dcOut {};
    float duckEnvelope = 0.0f, duckGain = 1.0f, gateGain = 1.0f;
    int gateHoldLeft = 0;

    std::array<std::array<std::atomic<float>, historySize>, 3> history {};
    std::atomic<int> historyWrite { 0 };
    int historyCount = 0;
    std::array<float, 3> historyPeak {};

    std::array<std::atomic<float>, 2> levels {};
    std::atomic<float> tailLevel { 0.0f };
    std::atomic<double> songBpm { 120.0 }; // dal brano (per il Pre-delay a tempo)

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ReverbProcessor)
};
