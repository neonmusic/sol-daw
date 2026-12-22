#pragma once

#include "SolEffect.h"
#include "EqFilters.h"

// SOL LO-FI: trasforma un suono pulito in qualcosa di caldo, consumato, granuloso, nostalgico o distrutto. Tre motori
// in fila, ognuno si accende da solo e l'ordine si sceglie:
// - Redux: la degradazione digitale vera. I campioni si tengono fermi (Rate) e si arrotondano (Bits), come un vecchio
//   campionatore; Jitter fa tremare l'orologio; Aliasing decide quanto passano le frequenze "sbagliate" (0 = filtrato,
//   100 % = crudo); Crush porta Bits e Rate dal suono pulito ai valori scelti (una manopola da automatizzare);
// - Vinyl: il disco. Noise (fruscio), Crackle (crepitio), Dust (i colpi della polvere), Wow (la velocità che ondeggia
//   piano), Flutter (che trema), Wear (il consumo: via gli alti, un po' di sporco), Age (il colore d'epoca, quasi
//   mono), Stereo (quanto è largo il rumore). I rumori si sommano dopo il Mix: alzarli non rovina il suono;
// - Erosion: un rumore (White, Pink, Digital a gradini, Metallic risuonante) chiuso nella zona di Freq e Width che
//   rosicchia il suono: Depth quanto, Texture come (Fine = in ampiezza, Rough = nel tempo, a grani in mezzo), Mod lo
//   fa muovere, Noise lo fa anche sentire (segue il suono).
// Dopo: Tone, Low cut, High cut, Mix, Output, Auto gain. Nessun ritardo dichiarato (Wow e Flutter ondeggiano di
// qualche millisecondo: sono l'effetto).
class LofiProcessor final : public SolEffect
{
public:
    LofiProcessor();

    void prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock) override;
    void reset() override;
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;

    enum class Engine { redux, vinyl, erosion };
    enum class NoiseType { white, pink, digital, metallic };
    static constexpr int numEngines = 3, numOrders = 6, numTypes = 4;
    static juce::String engineName (Engine engine);
    static juce::String typeName (NoiseType type);
    static std::array<Engine, numEngines> orderOf (int order);  // i sei ordini possibili
    static int orderFor (const std::array<Engine, numEngines>& engines);
    static juce::String orderName (int order);                  // "Redux > Vinyl > Erosion"
    static juce::String onId (Engine engine);                   // "reduxOn"...

    // Quello che fa Redux adesso, con il Crush: i bit e i campioni al secondo
    float effectiveBits() const;
    float effectiveRate() const;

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
    int getCrackles() const       { return crackles.load(); }      // i crepitii finora
    int getDust() const           { return dusts.load(); }         // i colpi di polvere finora
    float getWowPhase() const     { return shownWow.load(); }      // dove è l'ondeggiare (0..1)
    float getErosionHz() const    { return shownErosionHz.load(); } // dove rosicchia adesso (con Mod)
    float getGrain() const        { return shownGrain.load(); }    // quanto passa il grano adesso (0..1)

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void updateFilters();

    struct Random
    {
        juce::uint32 state = 22222;

        float next() noexcept // da -1 a 1
        {
            state ^= state << 13;
            state ^= state >> 17;
            state ^= state << 5;
            return (float) state * (2.0f / 4294967295.0f) - 1.0f;
        }

        float unit() noexcept { return 0.5f * (next() + 1.0f); } // da 0 a 1
    };

    struct Line
    {
        std::vector<float> data;
        int mask = 0, write = 0;

        void allocate (int samples)
        {
            data.assign ((size_t) juce::nextPowerOfTwo (std::max (8, samples)), 0.0f);
            mask = (int) data.size() - 1;
            write = 0;
        }

        void clear() { std::fill (data.begin(), data.end(), 0.0f); }
        void push (float value) noexcept { data[(size_t) write] = value; write = (write + 1) & mask; }

        // Il valore di delay campioni fa (0 = l'ultimo scritto), dritto fra un campione e l'altro
        float readLinear (float delay) const noexcept
        {
            const auto whole = (int) delay;
            const auto t = delay - (float) whole;
            const auto y0 = data[(size_t) ((write - 1 - whole) & mask)], y1 = data[(size_t) ((write - 2 - whole) & mask)];
            return y0 + (y1 - y0) * t;
        }

        // Con la curva di Hermite (serve delay >= 1: guarda anche il campione dopo)
        float read (float delay) const noexcept
        {
            const auto whole = (int) delay;
            const auto t = delay - (float) whole;
            const auto at = [this, whole] (int offset) { return data[(size_t) ((write - 1 - whole - offset) & mask)]; };
            const auto ym1 = at (-1), y0 = at (0), y1 = at (1), y2 = at (2);
            const auto c1 = 0.5f * (y1 - ym1), c2 = ym1 - 2.5f * y0 + 2.0f * y1 - 0.5f * y2, c3 = 0.5f * (y2 - ym1) + 1.5f * (y0 - y1);
            return ((c3 * t + c2) * t + c1) * t + y0;
        }
    };

    // Un colpo del disco (crepitio o polvere): rumore che si spegne
    struct Burst
    {
        float level = 0.0f, fall = 0.0f, tone = 0.0f, smooth = 0.0f;
    };

    enum Filter { reduxPre1, reduxPre2, reduxPre3, reduxPre4, reduxPost1, reduxPost2, wearFilter, ageLow, ageMid, ageHigh, erosionBand,
                  toneFilter, lowCut1, lowCut2, highCut1, highCut2, numFilters };

    struct Channel
    {
        std::array<EqFilters::State, numFilters> states {};
        float rawHold = 0.0f, filteredHold = 0.0f;   // Redux
        Line wobble;                                 // Vinyl: Wow e Flutter
        float hiss = 0.0f;
        Burst crackle, dust;
        std::array<float, 3> pink {};                // Erosion
        float digital = 0.0f;
        Line comb, erosion;
        float follower = 0.0f, noisePower = 1.0e-4f;
        Random random;
    };

    void processRedux (std::array<float, 2>& frame) noexcept;
    void processVinyl (std::array<float, 2>& frame) noexcept;
    void processErosion (std::array<float, 2>& frame) noexcept;

    std::array<std::atomic<float>*, numEngines> engineOn {};
    std::atomic<float>* order = nullptr;
    std::atomic<float>* bits = nullptr;
    std::atomic<float>* rate = nullptr;
    std::atomic<float>* jitter = nullptr;
    std::atomic<float>* aliasing = nullptr;
    std::atomic<float>* crush = nullptr;
    std::atomic<float>* reduxMix = nullptr;
    std::atomic<float>* noise = nullptr;
    std::atomic<float>* crackle = nullptr;
    std::atomic<float>* dust = nullptr;
    std::atomic<float>* wow = nullptr;
    std::atomic<float>* flutter = nullptr;
    std::atomic<float>* wear = nullptr;
    std::atomic<float>* age = nullptr;
    std::atomic<float>* stereo = nullptr;
    std::atomic<float>* vinylMix = nullptr;
    std::atomic<float>* erosionType = nullptr;
    std::atomic<float>* erosionNoise = nullptr;
    std::atomic<float>* modulation = nullptr;
    std::atomic<float>* frequency = nullptr;
    std::atomic<float>* width = nullptr;
    std::atomic<float>* depth = nullptr;
    std::atomic<float>* texture = nullptr;
    std::atomic<float>* erosionMix = nullptr;
    std::atomic<float>* tone = nullptr;
    std::atomic<float>* lowCut = nullptr;
    std::atomic<float>* highCut = nullptr;
    std::atomic<float>* mix = nullptr;
    std::atomic<float>* output = nullptr;
    std::atomic<float>* autoGain = nullptr;

    double currentSampleRate = 44100.0;
    std::array<EqFilters::Coefficients, numFilters> filters;
    std::array<Channel, 2> channels;
    Random shared;

    // Redux
    float holdPhase = 1.0f, holdStep = 1.0f, quantum = 0.0f, aliasAmount = 1.0f, reduxJitter = 0.0f;

    // Vinyl
    double wowPhase = 0.0, flutterPhase1 = 0.0, flutterPhase2 = 0.0;
    float wowDrift = 0.0f, wowSamples = 0.0f, flutterSamples = 0.0f, wearDrive = 1.0f, ageSide = 1.0f;
    float hissLevel = 0.0f, crackleChance = 0.0f, dustChance = 0.0f, spread = 0.0f;

    // Erosion
    NoiseType type = NoiseType::white;
    float lfo = 0.0f, lfoTarget = 0.0f, lfoStep = 0.0f, grain = 1.0f, grainSmooth = 1.0f, grainAmount = 0.0f;
    int grainLeft = 0, bandCountdown = 0, digitalLeft = 0, lfoLeft = 0;
    float erosionHz = 1000.0f, baseErosionHz = 1000.0f, bandQ = 1.0f, erosionDepth = 0.0f, amAmount = 1.0f, erosionNoiseLevel = 0.0f;
    float modulationAmount = 0.0f, maxErosionDelay = 1.0f;
    float grainFollow = 0.0f, powerFollow = 0.0f, followAttack = 0.0f, followRelease = 0.0f;

    double meanIn = 0.0, meanOut = 0.0;
    float compensation = 1.0f;
    juce::SmoothedValue<float> smoothMix, smoothOutput, smoothReduxMix, smoothVinylMix, smoothErosionMix;

    std::array<std::atomic<float>, 2> inputLevels {}, outputLevels {};
    std::atomic<int> crackles { 0 }, dusts { 0 };
    std::atomic<float> shownWow { 0.0f }, shownErosionHz { 1000.0f }, shownGrain { 1.0f };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LofiProcessor)
};
