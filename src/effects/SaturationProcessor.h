#pragma once

#include <juce_dsp/juce_dsp.h>
#include "SolEffect.h"
#include "EqFilters.h"

// Saturation: dal calore sottile alla distruzione. Quattro caratteri, diversi nelle armoniche e nel modo di reagire:
// - Tube: la valvola. Curva asimmetrica (armoniche pari: calore, densità); suonando forte il punto di lavoro si
//   sposta e poi torna: il suono respira;
// - Tape: il nastro. I transienti si ammorbidiscono (una piccola compressione solo sugli attacchi), più spingi più
//   il nastro si mangia gli acuti, e un piccolo rigonfiamento sui bassi;
// - Transistor: prima di saturare i medi si alzano (e dopo tornano a posto): lo sporco sta dove l'orecchio è più
//   sensibile; ginocchio più duro, armoniche dispari evidenti; piano resta più pulito;
// - Hard: un clipper con il ginocchio controllato: tante armoniche alte, per sound design ed elettronica.
// La parte non lineare lavora a 4 volte i campioni (niente sporco digitale). Drive, Bias (l'asimmetria), Color
// (quali frequenze entrano più forti nella saturazione), Tone (il bilanciamento dopo), Mix, Output, Auto gain (il
// volume resta quello: si confronta a orecchio). Nel cassetto: Low cut (sotto quella frequenza il suono passa pulito:
// il sub del basso resta intatto) e High cut (le armoniche più brillanti).
class SaturationProcessor final : public SolEffect
{
public:
    SaturationProcessor();

    void prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock) override;
    void reset() override;
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;

    enum class Mode { tube, tape, transistor, hard };
    static constexpr int numModes = 4;
    static juce::String modeName (Mode mode);

    // La curva di ogni carattere. driveGain: quanto entra (lineare); bias: l'asimmetria (-1..1); level: quanto
    // suona adesso (per la valvola che respira). Un suono piccolo esce alzato di driveGain, le punte si piegano
    static float shape (Mode mode, float sample, float driveGain, float bias, float level) noexcept;
    static float driveGainFor (Mode mode, float drive); // da Drive (0..1) a quanto entra

    // Le armoniche che aggiunge adesso a un seno di quell'ampiezza: in dB rispetto alla fondamentale (0 = la
    // fondamentale, poi la 2ª, la 3ª... fino alla 10ª)
    std::array<float, 10> harmonics (float amplitude) const;

    struct StartingPoint
    {
        juce::String name;
        std::vector<std::pair<juce::String, float>> values;
    };

    static const std::vector<StartingPoint>& startingPoints();
    void applyStartingPoint (const StartingPoint& point);

    // --- Per il pannello ---
    float getInputLevel (int channel) const  { return inputLevels[(size_t) juce::jlimit (0, 1, channel)].load(); }
    float getOutputLevel (int channel) const { return outputLevels[(size_t) juce::jlimit (0, 1, channel)].load(); }

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void updateFilters();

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

        float exchange (float value, int delay) noexcept
        {
            data[(size_t) write] = value;
            const auto out = data[(size_t) ((write - delay) & mask)];
            write = (write + 1) & mask;
            return out;
        }
    };

    // I filtri prima e dopo la saturazione, per lato
    enum Filter { preColor, preMode, postMode, tapeLossFilter, tapeBumpFilter, postColor, toneFilter, highCutFilter, numFilters };

    struct Channel
    {
        std::array<EqFilters::State, numFilters> states {};
        Ring dry, low;
        float fast = 0.0f, slow = 0.0f, breath = 0.0f; // gli inviluppi a 4 volte i campioni
        float dcIn = 0.0f, dcOut = 0.0f;
        double meanIn = 0.0, meanOut = 0.0;            // per Auto gain
    };

    std::atomic<float>* mode = nullptr;
    std::atomic<float>* drive = nullptr;
    std::atomic<float>* bias = nullptr;
    std::atomic<float>* color = nullptr;
    std::atomic<float>* tone = nullptr;
    std::atomic<float>* mix = nullptr;
    std::atomic<float>* output = nullptr;
    std::atomic<float>* autoGain = nullptr;
    std::atomic<float>* lowCut = nullptr;
    std::atomic<float>* highCut = nullptr;

    double currentSampleRate = 44100.0;
    int maxBlock = 512, latency = 0;
    std::unique_ptr<juce::dsp::Oversampling<float>> oversampling;
    juce::dsp::LinkwitzRileyFilter<float> crossover;
    std::array<EqFilters::Coefficients, numFilters> filters;
    std::array<Channel, 2> channels;
    juce::AudioBuffer<float> dryChunk, lowChunk; // il suono pulito e i bassi di un pezzo, prima di allinearli
    juce::SmoothedValue<float> smoothDrive, smoothBias, smoothMix, smoothOutput, smoothLowCut;
    float compensation = 1.0f;

    std::array<std::atomic<float>, 2> inputLevels {}, outputLevels {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SaturationProcessor)
};
