#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "IntroSound.h"
#include "SamplePreview.h"

// L'introduzione all'avvio (Franco, 13/12: "niente di invasivo"), sopra tutta la finestra: prima 2,5 secondi di calma
// (14/12: "troppo immediata"), lo schermo scuro e un bagliore violetto che sale piano dove nascerà il sole; poi
// le barre del logo ballano come i meter del mixer sull'alba sonora (lo spettro vero del suono), si fermano nella forma
// del sole, appare SOL DAW e sotto "This is your sound", poi il logo vola piccolo al suo posto nella riga del menu
// mentre la DAW appare dietro. Un clic o un tasto la salta. Si spegne in Impostazioni, Generale
class IntroOverlay final : public juce::Component, private juce::Timer
{
public:
    // logoTarget: dove sta il logo vero (coordinate di questo componente); onFinished arriva dopo, mai da dentro un clic
    IntroOverlay (SamplePreview& preview, bool withSound, bool withVoice, std::function<juce::Rectangle<float>()> logoTarget,
                  std::function<void()> onFinished);
    ~IntroOverlay() override;

    void finish(); // subito (anche il suono si ferma)
    bool isFinished() const { return finished; }

    static constexpr double calm = 2.5;    // secondi di calma, senza suono, prima dell'alba
    static constexpr double length = 3.35; // secondi dall'alba alla fine

    void paint (juce::Graphics& g) override;
    void mouseDown (const juce::MouseEvent&) override { finish(); }
    bool keyPressed (const juce::KeyPress&) override { finish(); return true; }

private:
    void timerCallback() override;
    double seconds() const;

    SamplePreview& preview;
    const bool withSound;
    std::function<juce::Rectangle<float>()> logoTarget;
    std::function<void()> onFinished;

    IntroSound::Sound sound;
    int bars = 8;
    std::vector<float> shown, peaks; // le barre come sui meter: salgono subito, scendono piano; il trattino resta su
    double shownAt = -1.0, soundAskedAt = -1.0, startedAt = -1.0;
    bool soundStarted = false, finished = false;
};
