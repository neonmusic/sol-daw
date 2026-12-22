#pragma once

#include <juce_dsp/juce_dsp.h>
#include "SolEffect.h"
#include "EqFilters.h"
#include "SpectrumTap.h"

// EQ: il preciso, per pulire e correggere. 8 bande, ognuna con il suo tipo (Low cut, Low shelf, Bell, Notch, High
// shelf, High cut), Freq, Gain e Q; i tagli hanno la pendenza a scelta (12, 24, 48 dB per ottava). Ogni banda lavora
// dove vuoi: sui due lati (Stereo), solo a sinistra o a destra, solo al centro (Mid) o solo sui lati (Side).
// Pulito e trasparente: niente colore, è lo strumento per correggere. Tutto scorre morbido, anche quando accendi o
// spegni una banda. "Listen" fa sentire solo la fascia di una banda, per trovare il suono che dà fastidio.
class EqProcessor final : public SolEffect
{
public:
    static constexpr int numBands = 8;

    EqProcessor();

    void prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock) override;
    void reset() override;
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;

    enum class Where { stereo, left, right, mid, side };
    static juce::String whereName (Where where);   // "Stereo", "Left"...
    static juce::String whereShort (Where where);  // "", "L", "R", "M", "S"

    // Gli id dei parametri di una banda (0..7): "freq3", "gain3"...
    static juce::String id (const char* name, int band) { return juce::String (name) + juce::String (band + 1); }

    // I valori di adesso di una banda (letti dai parametri)
    struct BandSettings
    {
        bool on = false;
        EqFilters::Type type = EqFilters::Type::bell;
        float frequency = 1000.0f, gain = 0.0f, q = 0.71f;
        int slope = 12;
        Where where = Where::stereo;
    };

    BandSettings settingsOf (int band) const;
    float bandDecibels (int band, double hz) const;   // quanto alza o abbassa la banda a quella frequenza
    float totalDecibels (double hz) const;            // tutte le bande accese insieme

    // Listen: solo la fascia di una banda (-1 = niente); non si salva nel brano
    void setListenBand (int band) { listenBand.store (band); }
    int getListenBand() const { return listenBand.load(); }

    // --- Per il pannello ---
    float getLevel (int channel) const { return levels[(size_t) juce::jlimit (0, 1, channel)].load(); }
    const SpectrumTap& getSpectrum() const { return spectrum; }
    double getSampleRate() const { return currentSampleRate; }

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    struct Band
    {
        std::atomic<float>* on = nullptr;
        std::atomic<float>* type = nullptr;
        std::atomic<float>* frequency = nullptr;
        std::atomic<float>* gain = nullptr;
        std::atomic<float>* q = nullptr;
        std::atomic<float>* slope = nullptr;
        std::atomic<float>* where = nullptr;

        juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> smoothFrequency, smoothQ;
        juce::SmoothedValue<float> smoothGain, amount;
        EqFilters::Design design;
        std::array<EqFilters::Chain, 2> chains;
        int currentType = -1, currentSlope = -1, currentWhere = -1;
    };

    void processBand (Band& band, float* left, float* right, int count);

    std::array<Band, numBands> bands;
    std::atomic<float>* output = nullptr;
    juce::SmoothedValue<float> outputGain;
    double currentSampleRate = 44100.0;

    std::atomic<int> listenBand { -1 };
    int currentListen = -1;
    EqFilters::Coefficients listenFilter;
    std::array<EqFilters::State, 2> listenStates {};

    std::array<std::atomic<float>, 2> levels {};
    SpectrumTap spectrum;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EqProcessor)
};
