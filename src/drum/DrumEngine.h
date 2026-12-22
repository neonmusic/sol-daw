#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "SolDrumProcessor.h"
#include "DrumDesign.h"
#include "../ZoomHost.h"
#include <deque>
#include <map>

// Sol Drum ENGINE: il laboratorio dove si costruisce un suono di batteria da zero, nascosto dietro il pulsante ENGINE
// di Sol Drum. Lavora sul pad scelto, dal vivo: ogni manopola cambia subito il suono del pad (DrumSounds::Custom sul
// pad, salvato con il kit e con il brano). In alto il display: il colpo disegnato con la luce viola e le scie delle
// versioni di prima, con la curva di ogni strato. Sotto i quattro strati (Tone 1, Tone 2, Noise, Click), ognuno con la
// sua lucina per accenderlo e spegnerlo, la catena (Hands, Filter con il pettine, Drive, Space, Out con Width) e le due
// modulazioni viola (MOD 1 e MOD 2: un LFO o un inviluppo che muove una manopola): la vista Avanzata. La vista Semplice
// ha solo il display e sette manopole grandi (Pitch, Punch, Decay, Tone, Snap, Drive, Width). Sopra, per tutte e due: la
// famiglia (Kick, Snare...), GENERATE (un suono nuovo di quella famiglia), MUTATE (lo sposta di Amount) e, sul
// display, gli ultimi suoni per tornarci. Save sound mette il suono nella tua libreria (tasto destro su un pad →
// Sound → Mine); il cassetto LIBRARY li mostra tutti (i tuoi e quelli di Sol Drum), da provare con un clic o da
// trascinare su un pad. RENDER fa del colpo un file WAV (anche sul pad come campione, in quattro versioni, o tutto il
// kit): il file compare sul display, da trascinare dove serve. Si apre in una finestra sua, che si sposta e si
// ridimensiona.
class DrumEngineView final : public juce::Component,
                             public juce::DragAndDropContainer,
                             private juce::Timer
{
public:
    DrumEngineView (SolDrumProcessor& drumToEdit, int pad);
    ~DrumEngineView() override;

    std::function<void (int pad)> onPadChosen; // scelto un altro pad dal menu in alto: anche Sol Drum lo sceglie

    void setPad (int pad); // Sol Drum ha scelto un altro pad
    int getPad() const { return pad; }

    void paint (juce::Graphics& g) override;
    void resized() override;

    class Knob;
    class Module;
    class Scope;
    class GlowButton;
    class ModModule;
    class RenderedChip;
    class LibraryDrawer;

    // Trascinato fuori da Sol DAW (nella cartella, in un altro programma): il file WAV
    bool shouldDropFilesWhenDraggedExternally (const juce::DragAndDropTarget::SourceDetails& details, juce::StringArray& files,
                                               bool& canMoveFiles) override;

    // --- Usati dai moduli ---
    DrumSounds::Custom& sound() { return current; }
    void changed (bool play);  // una manopola o un pulsante ha cambiato il suono: sul pad, e lo si vede
    void played();             // lasciata la manopola: se Auto-play è acceso, il colpo suona
    SolDrumProcessor& drum;

private:
    void timerCallback() override;
    void load();               // il suono del pad scelto (quello di ENGINE, o un punto di partenza)
    void refreshControls();
    void renderShape();
    juce::String padSignature() const;
    void saveSound();
    void revert();

    void setSimple (bool shouldBeSimple);
    void generateSound();
    void mutateSound();
    void useSound (DrumSounds::Custom sound, bool remember); // un suono nuovo sul pad (GENERATE, MUTATE, gli ultimi)
    void refreshToolbar();

    void showRenderMenu();
    void renderToWav (const DrumSounds::Custom& sound);    // anche un suono della libreria
    void showRendered (juce::Array<juce::File> files);    // il file (o i file) sul display, da trascinare
    void renderFailed();
    void setLibraryOpen (bool open);

    int pad = 0;
    DrumSounds::Custom current;
    bool applied = false;      // il suono è già sul pad (al primo cambio ci va)
    std::unique_ptr<juce::XmlElement> startState; // il kit com'era quando hai aperto il pad: "Undo all"
    juce::String lastSignature;
    bool shapeDirty = true;
    std::array<float, 6> shownKnobs {};       // le manopole del pad che cambiano la forma (Decay, Tune...)
    std::map<juce::String, float> remembered; // il livello di uno strato spento, per quando si riaccende

    std::unique_ptr<Scope> scope;
    std::vector<std::unique_ptr<Module>> layers, chain;
    std::vector<std::unique_ptr<ModModule>> mods;

    // GENERATE, MUTATE e gli ultimi suoni (al massimo 8, il primo è quello da cui sei partito)
    bool simple = true;
    static bool lastSimple;
    juce::String family;
    juce::Random random;
    std::vector<DrumSounds::Custom> history;
    int historyIndex = -1;

    // Le macro della vista Semplice: cambiano il suono partendo da base (quello di prima delle macro)
    DrumDesign::Macros macros;
    DrumSounds::Custom base;
    bool macroChange = false;

    juce::TextButton simpleButton { "SIMPLE" }, advancedButton { "ADVANCED" };
    std::vector<std::unique_ptr<juce::TextButton>> familyButtons, historyButtons;
    std::unique_ptr<GlowButton> generateButton, mutateButton;
    juce::Slider amountSlider { juce::Slider::LinearBar, juce::Slider::TextBoxLeft };
    std::vector<std::unique_ptr<Knob>> macroKnobs;
    juce::Rectangle<int> macroPanel;

    juce::Label titleLabel, nameLabel;
    juce::ComboBox padBox;
    juce::TextButton playButton { juce::String::fromUTF8 ("\xe2\x96\xb6 Play") }, revertButton { "Undo all" }, saveButton { "Save sound" };
    std::unique_ptr<GlowButton> renderButton;
    std::unique_ptr<RenderedChip> renderedChip;
    juce::TextButton libraryButton { "LIBRARY" };
    std::unique_ptr<LibraryDrawer> library;
    juce::ToggleButton autoPlay { "Auto-play" };
    std::unique_ptr<juce::AlertWindow> nameWindow;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DrumEngineView)
};

// La finestra di ENGINE: si sposta, si ridimensiona, resta sopra le altre (e ricorda dov'era finché Sol DAW è aperto)
class DrumEngineWindow final : public juce::DocumentWindow
{
public:
    DrumEngineWindow (SolDrumProcessor& drum, int pad, juce::Component& placeNear);
    ~DrumEngineWindow() override;

    std::function<void()> onCloseRequested;
    void closeButtonPressed() override;

    DrumEngineView& getView() { return view; }

private:
    DrumEngineView view;
    ZoomHost zoom;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DrumEngineWindow)
};
