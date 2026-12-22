#pragma once

#include "MotionEffect.h"

// SOL AUTOPAN: il suono si muove tra sinistra e destra. Con l'LFO (quattro forme) o con un Pattern di 16 passi a
// tempo (ogni passo dura una nota di Rate: sinistra, centro, destra o in mezzo; Smooth lo fa scivolare). Pan a
// potenza costante (al centro il suono non cala). Depth: quanto si sposta; Width: quanto un suono stereo resta
// largo mentre viaggia (a 0 diventa un punto); Phase: dove parte il movimento nella battuta. Nel cassetto Bass
// center: sotto quella frequenza il basso resta al centro.
class AutopanProcessor final : public MotionEffect
{
public:
    AutopanProcessor();

    juce::AudioProcessorEditor* createEditor() override;
    const std::vector<StartingPoint>& startingPoints() const override;

    static constexpr int numSteps = 16;
    static const std::vector<std::pair<juce::String, std::array<float, numSteps>>>& patterns(); // -1 sinistra, 1 destra
    void setSteps (const std::array<float, numSteps>& positions);
    int getCurrentStep() const { return currentStep.load(); }

protected:
    void readParameters (double secondsPerCycle) override;
    void resetState() override;
    void processFrame (float& left, float& right, double cycles, std::array<float, 2>& shown) noexcept override;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    std::atomic<float>* width = nullptr;
    std::atomic<float>* pattern = nullptr;
    std::array<std::atomic<float>*, numSteps> steps {};

    juce::SmoothedValue<float> smoothDepth, smoothWidth;
    std::array<float, numSteps> stepValues {};
    float position = 0.0f, follow = 1.0f;
    int form = 0;
    bool usePattern = false;
    std::atomic<int> currentStep { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AutopanProcessor)
};
