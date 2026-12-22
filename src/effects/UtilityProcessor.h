#pragma once

#include <juce_dsp/juce_dsp.h>
#include "SolEffect.h"

// Utility: volume, pan, larghezza dello stereo, mono, fase di ogni lato e "bassi al centro" (sotto una frequenza il
// suono diventa mono: i bassi restano compatti e potenti anche con un synth molto largo). Tutto scorre morbido, senza
// scatti. Per il pannello tiene da parte gli ultimi campioni (l'immagine dello stereo) e il livello in uscita.
class UtilityProcessor final : public SolEffect
{
public:
    UtilityProcessor();

    void prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock) override;
    void reset() override;
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;

    // --- Per il pannello ---
    static constexpr int scopeSize = 1024;
    std::pair<float, float> getScopePoint (int index) const; // dal più vecchio (0) al più nuovo
    float getLevel (int channel) const { return levels[(size_t) juce::jlimit (0, 1, channel)].load(); }

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    std::atomic<float>* gainParameter = nullptr;
    std::atomic<float>* panParameter = nullptr;
    std::atomic<float>* widthParameter = nullptr;
    std::atomic<float>* monoParameter = nullptr;
    std::atomic<float>* phaseLeftParameter = nullptr;
    std::atomic<float>* phaseRightParameter = nullptr;
    std::atomic<float>* bassParameter = nullptr;

    juce::SmoothedValue<float> leftGain, rightGain, width;
    juce::dsp::LinkwitzRileyFilter<float> sideHighPass, midAllPass;
    float currentBass = -1.0f;
    double currentSampleRate = 44100.0;

    std::array<std::atomic<float>, scopeSize * 2> scope {};
    std::atomic<int> scopeWrite { 0 };
    int scopeSkip = 0;
    std::array<std::atomic<float>, 2> levels {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (UtilityProcessor)
};
