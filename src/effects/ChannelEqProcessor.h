#pragma once

#include <juce_dsp/juce_dsp.h>
#include "SolEffect.h"
#include "EqFilters.h"
#include "SpectrumTap.h"

// Channel EQ: il musicale, per i ritocchi veloci. Pochi comandi: Low cut (80 Hz, toglie il rimbombo), Low (i bassi,
// shelf a 100 Hz), Mid (i medi, con la sua frequenza da 120 Hz a 7.5 kHz), High (gli acuti, shelf a 7 kHz) e Output.
// Il suo carattere:
// - curve adattive: un ritocco leggero è largo e morbido, un intervento forte si stringe e diventa deciso;
// - shelf "analogici": quando spingi, accanto alla salita c'è una piccola spalla nell'altro verso (come gli EQ a
//   valvole): gli acuti diventano aria, i bassi restano pieni senza impastare.
class ChannelEqProcessor final : public SolEffect
{
public:
    ChannelEqProcessor();

    void prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock) override;
    void reset() override;
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;

    static constexpr float lowCutHz = 80.0f, lowHz = 100.0f, highHz = 7000.0f;

    // Le curve adattive: il Q di ogni banda secondo quanto alzi o abbassi
    static float shelfQ (float gainDb);
    static float midQ (float gainDb);

    // I filtri con i valori di adesso (anche per disegnare le curve): 0 Low cut, 1 Low, 2 Mid, 3 High
    EqFilters::Design designOf (int part) const;
    float totalDecibels (double hz) const;

    // --- Per il pannello ---
    float getLevel (int channel) const { return levels[(size_t) juce::jlimit (0, 1, channel)].load(); }
    const SpectrumTap& getSpectrum() const { return spectrum; }
    double getSampleRate() const { return currentSampleRate; }

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    std::atomic<float>* lowCut = nullptr;
    std::atomic<float>* low = nullptr;
    std::atomic<float>* midFrequency = nullptr;
    std::atomic<float>* mid = nullptr;
    std::atomic<float>* high = nullptr;
    std::atomic<float>* output = nullptr;

    juce::SmoothedValue<float> smoothLow, smoothMid, smoothHigh, lowCutAmount, outputGain;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> smoothMidFrequency;
    EqFilters::Design lowCutDesign;
    std::array<EqFilters::Coefficients, 3> bandFilters;          // Low, Mid, High
    std::array<std::array<EqFilters::State, 2>, 3> bandStates {};
    std::array<EqFilters::Chain, 2> lowCutChains;
    bool needsDesign = true;
    double currentSampleRate = 44100.0;

    std::array<std::atomic<float>, 2> levels {};
    SpectrumTap spectrum;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChannelEqProcessor)
};
