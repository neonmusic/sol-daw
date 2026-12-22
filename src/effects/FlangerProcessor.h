#pragma once

#include "SweepEffect.h"
#include "DelayLine.h"

// SOL FLANGER: tacche fitte, risonanza, movimento aggressivo ed effetto jet. Una copia del suono con un ritardo
// cortissimo che si muove (Delay), il Feedback (positivo: picchi sulle armoniche; negativo: un suono vuoto, con
// i picchi tra una e l'altra) passa per Damp (un passa-basso: il jet più scuro). Through zero: il suono pulito
// viene ritardato di 6 ms, così la copia può raggiungerlo e superarlo (passa per lo "zero": il buco profondo di
// due nastri che si incrociano). Con Through zero l'effetto è in ritardo di 6 ms (dichiarato). Il motore di
// modulazione (LFO, Envelope, Endless) è quello comune della famiglia (SweepEffect).
class FlangerProcessor final : public SweepEffect
{
public:
    FlangerProcessor();

    juce::AudioProcessorEditor* createEditor() override;

    Look look() const override;
    juce::String bigNumber() const override;
    juce::String statusText() const override;
    float responseDb (double hz, double value) const override;
    const std::vector<StartingPoint>& startingPoints() const override;

    // La curva del Flanger con un ritardo (relativo al pulito) di delayMs
    static float curveDb (float feedbackAmount, float mixAmount, double delayMs, double hz) noexcept;

    double getZeroMs() const { return zeroMs; } // il ritardo del pulito con Through zero

protected:
    void prepareCores (double sampleRate, int maximumExpectedSamplesPerBlock) override;
    void resetCores() override;
    void beginBlock() override;
    void nextSample() noexcept override;
    double valueFor (float control) const noexcept override;
    float processCore (int core, int channel, float input, double value) noexcept override;
    float alignDry (int channel, float input) noexcept override;
    int latencyNow() const override;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    struct Core
    {
        DelayLine line;
        float damped = 0.0f;
    };

    std::array<std::array<Core, 2>, numCores> cores;
    std::array<DelayLine, 2> dryLines;
    std::atomic<float>* delay = nullptr;
    std::atomic<float>* damp = nullptr;
    std::atomic<float>* feedback = nullptr;
    std::atomic<float>* throughZero = nullptr;

    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> smoothDelay;
    juce::SmoothedValue<float> smoothFeedback, smoothDamp;
    float delayNow = 2.0f, feedbackNow = 0.0f, levelNow = 1.0f, dampNow = 1.0f, zeroWeight = 0.0f, zeroTarget = 0.0f, zeroFade = 0.001f;
    int zeroSamples = 288, lineSamples = 2048;
    double zeroMs = 6.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FlangerProcessor)
};
