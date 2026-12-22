#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "AudioEngine.h"
#include "EditCommands.h"
#include "OpenClip.h"

// La pagina Audio del pannello Dettaglio: i clip della traccia audio scelta, grandi, per lavorare preciso.
// In alto i comandi (Dividi, Taglia, Copia, Incolla, Duplica, Elimina, Al contrario, Normalizza), il volume
// del clip e lo zoom; sotto il righello delle battute e la forma d'onda.
// - Trascinando si sceglie un tratto (libero, al pixel; con Shift a sedicesimi); un clic mette il cursore (Dividi, Incolla).
// - Sul clip aperto: le maniglie delle dissolvenze in alto agli angoli e la linea del volume (doppio clic: azzera).
// - La fascia del nome di un clip è la sua maniglia: si trascina libero (Shift: a sedicesimi); sopra un altro clip,
//   nella parte in comune nasce una dissolvenza incrociata.
// - Rotella: scorre; Ctrl+rotella: zoom. Tasto destro: i comandi.
// Tutto si annulla con Ctrl+Z; i file non si toccano (Al contrario scrive un file nuovo nella cartella Audio).
class AudioClipEditor final : public juce::Component,
                              private juce::Timer,
                              private juce::ScrollBar::Listener
{
public:
    AudioClipEditor (AudioEngine& engineToShow, OpenClip& openClipToUse);
    ~AudioClipEditor() override;

    std::function<void (const Clip&)> onCopy;            // il tratto copiato va negli appunti (quelli della vista tracce)
    std::function<std::optional<Clip>()> getClipboard;
    std::function<juce::File()> getAudioFolder;          // dove scrivere i file nuovi (Al contrario)
    std::function<void (int trackId, int clipId)> onOpenClip;
    std::function<void()> onChanged;                     // i clip sono cambiati: le altre viste si ridisegnano
    std::function<void (const juce::String& title, const juce::String& message)> onWarning;

    void setEditingEnabled (bool shouldBeEnabled);

    bool canPerform (EditCommand command) const;
    void perform (EditCommand command);

    void paint (juce::Graphics& g) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent& event) override;
    void mouseDrag (const juce::MouseEvent& event) override;
    void mouseUp (const juce::MouseEvent& event) override;
    void mouseMove (const juce::MouseEvent& event) override;
    void mouseDoubleClick (const juce::MouseEvent& event) override;
    void mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override;

private:
    enum class Drag { none, select, fadeIn, fadeOut, gain, move };

    void timerCallback() override;
    void scrollBarMoved (juce::ScrollBar* bar, double newRangeStart) override;

    AudioEngine::Track* track() const; // la traccia del clip aperto, se è audio
    const Clip* clip() const;          // il clip aperto, se è audio

    void fitClip();
    void updateScrollBar();
    void zoomBy (float factor, float aroundX);

    double beatAt (float x) const;
    float xForBeat (double beat) const;
    double snapped (double beat, bool free) const;
    float yForGain (float db) const;
    Drag dragAt (juce::Point<float> point) const;

    bool hasRange() const { return rangeEnd - rangeStart > 1.0e-6; }
    const Clip* clipAt (double beat) const;
    const Clip* rangeClip() const; // il clip dove comincia il tratto (o dove sta il cursore)

    // Cambia i clip della traccia, annullabile; opened: il clip da aprire dopo (-1: quello di prima, se c'è ancora)
    void applyClips (ClipList clips, int opened = -1);

    void split();
    void copyRange();
    void removeRange();
    void paste();
    void duplicate();
    void reverse();
    void normalize();
    void showMenu();

    void paintClip (juce::Graphics& g, const Clip& shown, bool isOpen);
    void paintCrossfades (juce::Graphics& g);
    juce::Rectangle<float> clipBox (const Clip& shown) const;
    const Clip* clipWithBarAt (juce::Point<float> point) const; // la fascia del nome sotto il mouse

    AudioEngine& engine;
    OpenClip& openClip;

    juce::TextButton splitButton { "Split" }, cutButton { "Cut" }, copyButton { "Copy" }, pasteButton { "Paste" },
                     duplicateButton { "Duplicate" }, silenceButton { "Delete" }, reverseButton { "Reverse" },
                     normalizeButton { "Normalize" }, zoomOutButton { juce::String::fromUTF8 ("\xe2\x88\x92") }, zoomInButton { "+" };
    juce::ScrollBar scrollBar { false };
    juce::Rectangle<int> toolbar, gainLabelArea, ruler, waveArea;

    bool editingEnabled = true;
    double viewStart = 0.0, pixelsPerBeat = 40.0;
    float verticalZoom = 1.0f;
    int shownClipId = -1;

    double cursor = -1.0, rangeStart = 0.0, rangeEnd = 0.0, anchor = 0.0;
    Drag drag = Drag::none;
    bool dragStartedEdit = false;
    ClipList movingFrom;                 // i clip com'erano quando hai preso quello che sposti
    int movingId = -1;
    double movingStart = 0.0, movingDownBeat = 0.0;
    double lastPainted = -1.0;

    static constexpr int toolbarHeight = 28, rulerHeight = 16, scrollBarHeight = 8;
    static constexpr float minGainDb = -24.0f, maxGainDb = 12.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AudioClipEditor)
};
