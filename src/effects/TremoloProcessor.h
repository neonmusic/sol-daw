#pragma once

#include "MotionEffect.h"

// SOL TREMOLO: il volume pulsa a tempo, il suono respira. Quattro caratteri:
// - Vintage: morbido, come un amplificatore valvolare (non si spegne mai del tutto: al massimo -24 dB);
// - Optical: la fotocellula, sale in fretta e torna giù lenta (organico, meno meccanico);
// - Hard: interruzioni nette;
// - Chop: tagli secchi, il suono acceso per una parte del giro (Symmetry: quanta), per elettronica.
// Depth, Symmetry (salita e discesa), Smooth, Stereo (la destra sfasata: a 180 il volume va da un lato all'altro),
// Offset (dove parte). Mai scatti: anche Hard e Chop hanno i fronti ammorbiditi (1.5 e 0.7 ms). Nel cassetto Low
// keep: sotto quella frequenza il basso non pulsa.
class TremoloProcessor final : public MotionEffect
{
public:
    TremoloProcessor();

    juce::AudioProcessorEditor* createEditor() override;
    const std::vector<StartingPoint>& startingPoints() const override;

    enum class Mode { vintage, optical, hard, chop };
    static constexpr int numModes = 4;
    static juce::String modeName (Mode mode);

protected:
    void readParameters (double secondsPerCycle) override;
    void resetState() override;
    void processFrame (float& left, float& right, double cycles, std::array<float, 2>& shown) noexcept override;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    std::atomic<float>* mode = nullptr;
    std::atomic<float>* symmetry = nullptr;
    std::atomic<float>* stereo = nullptr;

    juce::SmoothedValue<float> smoothDepth, smoothSymmetry, smoothStereo;
    std::array<float, 2> gains { 1.0f, 1.0f };
    float rise = 1.0f, fall = 1.0f;
    Mode current = Mode::vintage;
    int form = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TremoloProcessor)
};
