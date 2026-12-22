#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_data_structures/juce_data_structures.h>
#include "SamplePreview.h"

// Il riquadro del preascolto, in fondo alla Libreria: nome del campione, durata e formato,
// forma d'onda con la linea che scorre, Play/Stop e "Ascolto automatico" (suona appena lo scegli).
// Un clic sulla forma d'onda suona da quel punto. Il campione si legge in sottofondo.
class PreviewBox final : public juce::Component,
                         private juce::Timer
{
public:
    PreviewBox (SamplePreview& player, juce::ApplicationProperties& appSettings);
    ~PreviewBox() override;

    // "Ascolto automatico" dalle impostazioni (da chiamare quando le impostazioni sono pronte)
    void loadSettings();

    // Un campione scelto nella Libreria: si legge e, con l'ascolto automatico, suona
    void showFile (const juce::File& file, bool allowAutoPlay = true);

    void play();     // dall'inizio (aspetta la lettura, se serve)
    void stop();

    void paint (juce::Graphics& g) override;
    void paintOverChildren (juce::Graphics& g) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent& event) override;

    static constexpr int preferredHeight = 112;

private:
    void timerCallback() override;
    void updatePlayButton();

    SamplePreview& preview;
    juce::ApplicationProperties& settings;
    AudioSample::Loader loader;

    juce::File file;
    std::shared_ptr<const AudioSample> sample;
    juce::String message;       // "Reading...", oppure perché il file non si legge
    bool playWhenLoaded = false;
    bool wasPlaying = false;

    juce::TextButton playButton, autoButton { "Auto preview" };
    juce::Rectangle<int> nameArea, infoArea, waveArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PreviewBox)
};
