#pragma once

#include "SweepEffect.h"

// SOL PHASER: tacche morbide, movimento fluido, profondità e respiro. Una catena di "allpass" (da 2 a 12, due per
// tacca) che sposta la fase del suono; sommata al suono pulito scava le tacche. Center: dove lavora; Notches: quante
// tacche (da 1 a 6, si passa dall'una all'altra in dissolvenza); Feedback (positivo o negativo): tacche più profonde
// e picchi più risonanti, con un carattere diverso. Il motore di modulazione (LFO, Envelope, Endless) è quello
// comune della famiglia (SweepEffect).
class PhaserProcessor final : public SweepEffect
{
public:
    PhaserProcessor();

    juce::AudioProcessorEditor* createEditor() override;

    static constexpr int maxNotches = 6, maxStages = maxNotches * 2;

    Look look() const override;
    juce::String bigNumber() const override;
    juce::String statusText() const override;
    float responseDb (double hz, double value) const override;
    const std::vector<StartingPoint>& startingPoints() const override;

    // La curva del Phaser (per lo schermo e per i test): notches tacche a center Hz, con quel Feedback e quel Mix
    static float curveDb (int notches, float feedbackAmount, float mixAmount, double center, double hz, double sampleRate = 48000.0) noexcept;

protected:
    void prepareCores (double sampleRate, int maximumExpectedSamplesPerBlock) override;
    void resetCores() override;
    void beginBlock() override;
    void nextSample() noexcept override;
    double valueFor (float control) const noexcept override;
    float processCore (int core, int channel, float input, double value) noexcept override;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    struct Core
    {
        std::array<float, maxStages> memory {};
        float last = 0.0f;
    };

    std::array<std::array<Core, 2>, numCores> cores {};
    std::atomic<float>* center = nullptr;
    std::atomic<float>* notches = nullptr;
    std::atomic<float>* feedback = nullptr;

    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> smoothCenter;
    juce::SmoothedValue<float> smoothFeedback;
    float centerNow = 800.0f, feedbackNow = 0.0f, levelNow = 1.0f, tapFade = 1.0f, fadeStep = 0.001f;
    int notchesNow = 4, notchesBefore = 4;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PhaserProcessor)
};
