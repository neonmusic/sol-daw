#pragma once

#include <juce_dsp/juce_dsp.h>
#include "SolEffect.h"
#include "EqFilters.h"

// SOL AMP: un amplificatore da chitarra (o da basso) con la sua cassa.
// - L'amp, a 4 volte i campioni: il taglio dei bassi all'ingresso e il "bright" del modello, poi 2 o 3 valvole in fila
//   (ognuna una curva tanh un po' storta, con i filtri fra una e l'altra), il volume rimesso a posto (un suono a
//   -20 dB esce più o meno uguale a qualunque Gain: Gain cambia la sporcizia, non il volume); i toni Bass, Middle,
//   Treble; Power (il finale: si piega e "si siede" sulle note forti) e Presence. Sette modelli: Clean, Boost,
//   Blues, Rock, Lead, Heavy, Bass;
// - la cassa: niente risposte all'impulso registrate, ma la forma di un altoparlante fatta di filtri (la risonanza
//   in basso, le punte e i buchi del cono, il taglio sopra i 3-5 kHz): 1x8 Small, 1x12 Open, 2x12 Open, 4x12 Closed,
//   4x10 Bass, 1x15 Bass. Il microfono: Dynamic, Ribbon, Condenser; Position (dal centro del cono, brillante, al
//   bordo, scuro) e Distance (vicino: più bassi; lontano: meno bassi e un po' di stanza);
// - Mix (il pulito aspetta il ritardo del sovracampionamento), Output.
class AmpProcessor final : public SolEffect
{
public:
    AmpProcessor();

    void prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock) override;
    void reset() override;
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;

    static constexpr int numModels = 7, numCabinets = 6, numMics = 3, maxStages = 3, maxCabinetFilters = 12;

    static juce::String modelName (int model);
    static juce::String cabinetName (int cabinet);
    static juce::String micName (int mic);
    static int tubesOf (int model);                // 2 o 3 valvole in fila
    static int speakersOf (int cabinet);           // quanti coni si disegnano
    static float speakerInches (int cabinet);

    // La curva delle valvole (senza filtri), con il volume già rimesso a posto: il pannello la disegna
    static float curve (int model, float gain, float x) noexcept;

    struct StartingPoint
    {
        juce::String name;
        std::vector<std::pair<juce::String, float>> values;
    };

    static const std::vector<StartingPoint>& startingPoints();
    void applyStartingPoint (const StartingPoint& point);

    // --- Per il pannello ---
    float getInputPeak() const { return inputPeak.load(); }
    float getOutputPeak() const { return outputPeak.load(); }
    float getSag() const { return sagShown.load(); }  // quanto il finale "si siede" adesso (0..1)

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void design();

    std::atomic<float>* model = nullptr;
    std::atomic<float>* gain = nullptr;
    std::atomic<float>* bass = nullptr;
    std::atomic<float>* middle = nullptr;
    std::atomic<float>* treble = nullptr;
    std::atomic<float>* presence = nullptr;
    std::atomic<float>* power = nullptr;
    std::atomic<float>* cabinetOn = nullptr;
    std::atomic<float>* cabinet = nullptr;
    std::atomic<float>* mic = nullptr;
    std::atomic<float>* position = nullptr;
    std::atomic<float>* distance = nullptr;
    std::atomic<float>* mix = nullptr;
    std::atomic<float>* output = nullptr;

    struct Ring
    {
        std::vector<float> data;
        int mask = 0, write = 0;

        void allocate (int samples)
        {
            data.assign ((size_t) juce::nextPowerOfTwo (std::max (4, samples + 1)), 0.0f);
            mask = (int) data.size() - 1;
            write = 0;
        }

        void clear() { std::fill (data.begin(), data.end(), 0.0f); }

        float push (float value) noexcept
        {
            data[(size_t) write] = value;
            write = (write + 1) & mask;
            return value;
        }

        float read (int delay) const noexcept { return data[(size_t) ((write - 1 - delay) & mask)]; }

        float exchange (float value, int delay) noexcept
        {
            push (value);
            return read (delay);
        }
    };

    // I filtri dell'amp (a 4 volte i campioni) e della cassa (ai campioni normali)
    enum AmpFilter { inputCut, brightFilter, bassFilter, middleFilter, trebleFilter, presenceFilter, numAmpFilters };

    struct Channel
    {
        std::array<EqFilters::State, numAmpFilters> amp {};
        std::array<EqFilters::State, maxCabinetFilters> cabinet {};
        std::array<float, maxStages> lowPass {}, dcIn {}, dcOut {};
        float sagEnvelope = 0.0f, powerDcIn = 0.0f, powerDcOut = 0.0f;
        Ring dry, room;
    };

    double currentSampleRate = 44100.0;
    int maxBlock = 512, latency = 0;
    std::unique_ptr<juce::dsp::Oversampling<float>> oversampling;
    std::array<Channel, 2> channels;
    juce::AudioBuffer<float> dryChunk;

    std::array<EqFilters::Coefficients, numAmpFilters> ampFilters;
    std::array<EqFilters::Coefficients, maxCabinetFilters> cabinetFilters;
    int numCabinetFilters = 0;
    float cabinetGain = 1.0f, stageLowPass = 0.5f, dcCoefficient = 0.999f, powerDrive = 1.0f, powerMakeup = 1.0f, sagAmount = 0.0f;
    std::array<int, 3> roomDelays {};
    std::array<float, 3> roomGains {};
    float roomNormal = 1.0f;
    std::array<float, 14> designed {};

    juce::SmoothedValue<float> smoothGain, smoothMix, smoothOutput;

    std::atomic<float> inputPeak { 0.0f }, outputPeak { 0.0f }, sagShown { 0.0f };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AmpProcessor)
};
