#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "SynthEngine.h"
#include "SynthDesign.h"

class SolSynthProcessor;

// Il pannello di Sol Synth. In alto il suono (◀ ▶ per i suoni di fabbrica, un clic sul nome: tutti, per categoria, e i
// tuoi), l'onda di OSC 1, Load preset, Save preset ed ENGINE. Sotto le categorie (un clic: GENERATE di quella categoria),
// GENERATE, MUTATE e Amount. Poi il display dal vivo (con gli ultimi suoni, per tornarci), sette manopole grandi
// (Cutoff, Reso, Attack, Release, Fat: le copie dell'Unison, Motion: LFO 1 sul filtro, Drive) e la tastiera.
class SolSynthEditor final : public juce::AudioProcessorEditor,
                             private juce::Timer
{
public:
    explicit SolSynthEditor (SolSynthProcessor& synthProcessor);
    ~SolSynthEditor() override;

    void paint (juce::Graphics& g) override;
    void resized() override;

    void openEngine();

private:
    void timerCallback() override;
    void refreshWaves();
    void refreshHeader();
    void showSoundMenu();
    void loadPresetFile (const juce::File& file);
    void stepPreset (int direction);
    void useSound (const SynthDesign::Patch& patch, const juce::String& name, const juce::String& category);
    void generate (const juce::String& category);
    void mutate();
    void refreshHistory();
    void setMotion (float amount);

    struct Remembered
    {
        SynthDesign::Patch patch;
        juce::String name, category;
    };

    SolSynthProcessor& synth;
    juce::Label titleLabel;
    juce::TextButton previousButton { juce::String::fromUTF8 ("\xe2\x97\x80") }, nextButton { juce::String::fromUTF8 ("\xe2\x96\xb6") }, nameButton;
    std::vector<std::unique_ptr<juce::TextButton>> waveButtons, categoryButtons, historyButtons;
    SynthLook::GlowButton generateButton { "GENERATE", true }, mutateButton { "MUTATE", false };
    juce::Slider amountSlider { juce::Slider::LinearBar, juce::Slider::TextBoxLeft };
    std::unique_ptr<SynthLook::Scope> scope;
    std::vector<std::unique_ptr<SynthLook::ParamKnob>> knobs;
    juce::Slider fatSlider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
    juce::Slider motionSlider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
    juce::Label fatLabel, motionLabel;
    std::unique_ptr<SynthLook::Keyboard> keyboard;
    juce::TextButton loadPresetButton { juce::String::fromUTF8 ("Load preset \xe2\x96\xbe") }, savePresetButton { "Save preset" };
    std::unique_ptr<juce::FileChooser> fileChooser;
    SynthLook::EngineButton engineButton;
    std::unique_ptr<SynthEngineWindow> engineWindow;
    juce::Rectangle<int> knobPanel;
    bool updating = false;
    juce::String chosenCategory { "Pad" };
    std::vector<Remembered> history;
    int historyIndex = -1;
    juce::Random random;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SolSynthEditor)
};
