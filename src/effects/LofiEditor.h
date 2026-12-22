#pragma once

#include "LofiProcessor.h"
#include "FxLook.h"

// Il pannello del Lo-fi: lo schermo è la catena. I tre motori sono tre schede nell'ordine in cui lavorano, ognuna con
// la sua luce (clic: acceso o spento) e il suo disegno vivo (Redux l'onda a gradini, Vinyl i solchi, l'ondeggiare e
// la polvere, Erosion la zona che rosicchia); clic su una scheda: sotto compaiono le sue manopole; le frecce sotto la
// scheda scelta cambiano l'ordine. A destra il display dei punti di partenza (dal Retronaut, nel nostro viola) con
// le frecce, Auto gain, e TONE, LOW CUT, HIGH CUT, MIX, OUTPUT. Le righe orizzontali dentro le schede: il tocco
// synthwave. Tasto destro: tutti i comandi.
class LofiEditor final : public juce::AudioProcessorEditor,
                         public juce::SettableTooltipClient,
                         private juce::Timer
{
public:
    explicit LofiEditor (LofiProcessor& processorToShow);
    ~LofiEditor() override;

    static constexpr int editorWidth = 820, editorHeight = 236;

    void paint (juce::Graphics& g) override;
    void resized() override;

    void mouseMove (const juce::MouseEvent& event) override;
    void mouseDown (const juce::MouseEvent& event) override;

    void showMenu();
    void select (LofiProcessor::Engine engine);
    LofiProcessor::Engine selected() const { return chosen; }

private:
    using Engine = LofiProcessor::Engine;

    void timerCallback() override;
    void updateButtons();
    void paintCard (juce::Graphics& g, int slot, Engine engine);
    void paintRedux (juce::Graphics& g, juce::Rectangle<float> area, float light);
    void paintVinyl (juce::Graphics& g, juce::Rectangle<float> area, float light);
    void paintErosion (juce::Graphics& g, juce::Rectangle<float> area, float light);
    void paintPresets (juce::Graphics& g);
    juce::String summary (Engine engine) const;

    juce::Rectangle<float> cardArea (int slot) const;
    int slotOf (Engine engine) const;
    bool isOn (Engine engine) const;
    void setOn (Engine engine, bool shouldBeOn);
    void move (Engine engine, int direction);
    void stepPreset (int direction);
    void setValue (const juce::String& id, float plainValue);
    float value (const juce::String& id) const { return lofi.parameters.getRawParameterValue (id)->load(); }

    LofiProcessor& lofi;
    FxLook::Knob tone, lowCut, highCut, mix, output;
    FxLook::Knob bits, rate, jitter, aliasing, crush, reduxMix;
    FxLook::Knob noise, crackle, dust, wow, flutter, wear, age, stereo, vinylMix;
    FxLook::Knob erosionNoise, modulation, frequency, width, depth, texture, erosionMix;
    FxLook::Toggle autoGain;
    std::array<juce::TextButton, LofiProcessor::numTypes> typeButtons;
    Engine chosen = Engine::vinyl;

    juce::Rectangle<int> screenArea, presetArea;

    struct Spark
    {
        juce::Point<float> at;
        float life = 0.0f;
        bool big = false;
    };

    std::vector<Spark> sparks;
    juce::Random random { 5 };
    int seenCrackles = 0, seenDust = 0;
    float time = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LofiEditor)
};
