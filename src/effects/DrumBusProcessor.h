#pragma once

#include <juce_dsp/juce_dsp.h>
#include "SolEffect.h"
#include "EqFilters.h"
#include "SaturationProcessor.h"

// SOL DRUM BUS: lega cassa, rullante, charleston e percussioni in un'unica sezione ritmica, più compatta e potente,
// senza perdere il groove. In un solo effetto il lavoro di tre o quattro:
// - Glue: una manopola sola che dosa la compressione di gruppo: abbassa la soglia e insieme porta su il Ratio e
//   ammorbidisce il ginocchio (nel cassetto Ratio, Attack, Release, Knee, Makeup, Peak/RMS e Key HPF, il filtro che
//   toglie i bassi a quello che il compressore ascolta: la cassa non lo fa "pompare");
// - Punch e Body: il transient shaper. Punch alza (o abbassa) l'inizio dei colpi, Body la parte che resta; tutti e
//   due ascoltano il suono che entra (come il Glue), quindi non si pestano i piedi e un suono fermo non cambia;
// - Drive: la saturazione (le curve della Saturation, a 4 volte i campioni);
// - Boom (la botta bassa della cassa, accordata con Boom tune), Air (la brillantezza), Width (i bassi restano al
//   centro), Mix (parallelo), Output, Auto gain (il volume resta quello: si confronta a orecchio);
// - tre caratteri, che cambiano il modo di lavorare e non le manopole: Clean (coesione, pulito), Punch (attacchi
//   più decisi, saturazione più dura), Vintage (più morbido, saturazione calda, alti arrotondati).
// Per il pannello tiene i livelli, la riduzione, quello che fanno Punch, Body e Drive, i colpi e la storia (120 punti
// al secondo).
class DrumBusProcessor final : public SolEffect
{
public:
    DrumBusProcessor();

    void prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock) override;
    void reset() override;
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;

    enum class Character { clean, punch, vintage };
    static constexpr int numCharacters = 3;
    static juce::String characterName (Character character);
    static SaturationProcessor::Mode saturationFor (Character character);

    // Il compressore che c'è dietro Glue: la soglia, il ratio e il ginocchio di adesso
    struct Glue
    {
        float thresholdDb = 0.0f, ratio = 1.0f, kneeDb = 0.0f;
    };

    static Glue glueFor (float glue, float ratio, float kneeDb, Character character) noexcept;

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
    float getReductionDb() const  { return reductionDb.load(); }   // quanto toglie Glue adesso (positivo)
    float getPunchDb() const      { return punchDb.load(); }       // quanto alza (o abbassa) Punch adesso
    float getBodyDb() const       { return bodyDb.load(); }        // quanto alza (o abbassa) Body adesso
    float getSaturation() const   { return saturation.load(); }    // quanto sporca il Drive adesso (0..1)
    int getHitCount() const       { return hitCount.load(); }      // i colpi sentiti finora (il pannello pulsa)
    float getLastHit() const      { return lastHit.load(); }       // quanto forte era l'ultimo (0..1)

    static constexpr int historySize = 512, historyRate = 120;

    struct Point
    {
        float in = 0.0f, out = 0.0f, reductionDb = 0.0f;
        bool hit = false;
    };

    Point getHistory (int index) const noexcept; // dal più vecchio (0) al più nuovo (historySize - 1)

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void updateFilters();

    std::atomic<float>* character = nullptr;
    std::atomic<float>* glue = nullptr;
    std::atomic<float>* punch = nullptr;
    std::atomic<float>* body = nullptr;
    std::atomic<float>* drive = nullptr;
    std::atomic<float>* boom = nullptr;
    std::atomic<float>* boomTune = nullptr;
    std::atomic<float>* air = nullptr;
    std::atomic<float>* width = nullptr;
    std::atomic<float>* mix = nullptr;
    std::atomic<float>* output = nullptr;
    std::atomic<float>* autoGain = nullptr;
    std::atomic<float>* ratio = nullptr;
    std::atomic<float>* attack = nullptr;
    std::atomic<float>* release = nullptr;
    std::atomic<float>* autoRelease = nullptr;
    std::atomic<float>* knee = nullptr;
    std::atomic<float>* makeup = nullptr;
    std::atomic<float>* detector = nullptr;
    std::atomic<float>* keyHpf = nullptr;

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

    // I filtri dopo la saturazione (per lato) e il Key HPF (sul suono che il compressore ascolta)
    enum Filter { vintageHigh, vintageLow, boomFilter, airFilter, numFilters };

    struct Channel
    {
        std::array<EqFilters::State, numFilters> states {};
        std::array<EqFilters::State, 2> key {};
        Ring dry;
        float dcIn = 0.0f, dcOut = 0.0f;
    };

    double currentSampleRate = 44100.0;
    int maxBlock = 512, latency = 0;
    std::unique_ptr<juce::dsp::Oversampling<float>> oversampling;
    std::array<EqFilters::Coefficients, numFilters> filters;
    EqFilters::Coefficients keyFilter;
    bool keyFiltered = false;
    std::array<Channel, 2> channels;
    juce::AudioBuffer<float> dryChunk;

    // Gli inviluppi: Punch (veloce contro lento nell'attacco), Body (veloce contro lento nella coda), i colpi
    float held = 0.0f, punchFast = 0.0f, punchSlow = 0.0f, bodyFast = 0.0f, bodySlow = 0.0f, shapeDb = 0.0f;
    int heldLeft = 0;
    bool hitArmed = true;

    // Il compressore
    float fastReduction = 0.0f, slowReduction = 0.0f, meanSquare = 0.0f;

    float sideLow = 0.0f;                         // Width: i bassi del lato, che restano al centro
    double meanIn = 0.0, meanOut = 0.0;           // Auto gain
    float compensation = 1.0f;
    juce::SmoothedValue<float> smoothDrive, smoothMix, smoothOutput, smoothMakeup, smoothWidth;

    int historyCountdown = 0;
    float historyIn = 0.0f, historyOut = 0.0f, historyReduction = 0.0f;
    bool historyHit = false;

    std::array<std::atomic<float>, 2> inputLevels {}, outputLevels {};
    std::atomic<float> reductionDb { 0.0f }, punchDb { 0.0f }, bodyDb { 0.0f }, saturation { 0.0f }, lastHit { 0.0f };
    std::atomic<int> hitCount { 0 };
    std::array<std::array<std::atomic<float>, 4>, historySize> history {};
    std::atomic<int> historyWrite { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DrumBusProcessor)
};
