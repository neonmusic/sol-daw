#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

// La base degli effetti di Sol DAW: un AudioProcessor stereo (lo stesso formato dei plugin, quindi nella catena sono
// intercambiabili con quelli esterni) con i parametri in un AudioProcessorValueTreeState: si salvano nel brano e si
// automatizzano. Ogni effetto mette il suo suono in processBlock e il suo pannello in createEditor.
class SolEffect : public juce::AudioProcessor
{
public:
    SolEffect (const juce::String& effectName, juce::AudioProcessorValueTreeState::ParameterLayout layout);

    const juce::String getName() const override { return effectName; }

    void releaseResources() override {}
    double getTailLengthSeconds() const override { return 0.0; }
    bool acceptsMidi() const override            { return false; }
    bool producesMidi() const override           { return false; }
    bool hasEditor() const override              { return true; }

    int getNumPrograms() override                               { return 1; }
    int getCurrentProgram() override                            { return 0; }
    void setCurrentProgram (int) override                       {}
    const juce::String getProgramName (int) override            { return {}; }
    void changeProgramName (int, const juce::String&) override  {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState parameters;

private:
    const juce::String effectName;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SolEffect)
};
