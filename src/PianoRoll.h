#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "EditCommands.h"
#include "OpenClip.h"
#include "PianoKeyboard.h"
#include "TimelineRuler.h"
#include "TimelineView.h"
#include "Transport.h"
#include "VelocityLane.h"

// Editor delle note del clip aperto. I pezzi: tastierina a sinistra (PianoKeyboard),
// righello in alto (TimelineRuler), striscia della velocity in basso (VelocityLane).
// Questa classe disegna la griglia con le note, gestisce mouse e tasti sulle note
// e tiene insieme zoom e scorrimento di tutti i pezzi. Le posizioni sono nel tempo del clip:
// la battuta 1 è l'inizio del contenuto del clip.
// Clic crea una nota, doppio clic la cancella, trascinando su uno spazio vuoto
// si selezionano più note; tasto destro apre la tendina delle operazioni.
class PianoRoll final : public juce::Component,
                        private juce::Timer,
                        private juce::ScrollBar::Listener
{
public:
    PianoRoll (OpenClip& clipToEdit, Transport& transportToFollow);
    ~PianoRoll() override;

    // Per far sentire una nota mentre la disegni o clicchi la tastiera
    std::function<void (int pitch, bool isNoteOn)> onPreviewNote;

    // Da chiamare quando si apre un altro clip (o si carica un brano): mostra il suo inizio
    void refresh();

    // Durante la registrazione le note si guardano ma non si modificano
    void setEditingEnabled (bool shouldBeEnabled);

    void paint (juce::Graphics& g) override;
    void resized() override;

    void mouseDown (const juce::MouseEvent& event) override;
    void mouseDrag (const juce::MouseEvent& event) override;
    void mouseUp (const juce::MouseEvent& event) override;
    void mouseDoubleClick (const juce::MouseEvent& event) override;
    void mouseMove (const juce::MouseEvent& event) override;
    void mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override;

    // Chiamata dalla finestra principale, che ha il focus della tastiera
    bool keyPressed (const juce::KeyPress& key) override;

    // Menu Modifica, sulle note scelte
    bool canPerform (EditCommand command) const;
    void perform (EditCommand command);

private:
    enum class DragMode { none, pendingClick, rectangle, move, resize };

    void timerCallback() override;
    void scrollBarMoved (juce::ScrollBar* scrollBar, double newRangeStart) override;

    // Disegno
    void paintGrid (juce::Graphics& g);
    void paintNotes (juce::Graphics& g);

    // Vista
    void zoom (double factor, float anchorX); // anchorX nelle coordinate del piano roll
    void updateScrollBars();
    void clampScroll();
    double timelineLength() const;
    juce::Range<double> clipWindow() const; // il giro del clip: da 0 alla sua lunghezza
    double playheadInClip() const;          // la posizione nel tempo del clip (negativa = fuori dal clip)

    // Geometria della griglia, nelle coordinate del piano roll
    float beatToX (double beat) const     { return (float) gridArea.getX() + view.beatToX (beat); }
    double xToBeat (float x) const        { return view.xToBeat (x - (float) gridArea.getX()); }
    float pitchToY (int pitch) const      { return (float) gridArea.getY() + rows.pitchToY (pitch); }
    int yToPitch (float y) const          { return rows.yToPitch (y - (float) gridArea.getY()); }

    juce::Rectangle<float> noteBounds (const MidiNote& note) const;
    int noteIndexAt (juce::Point<float> position) const;
    bool isOnRightEdge (int index, juce::Point<float> position) const;

    // Modifiche alle note
    void editNotes (const std::function<void (NoteList&)>& change); // annullabile
    void changeSelection (const std::function<void (NoteList&)>& change); // non annullabile
    void selectOnly (int index);
    void createNoteAt (juce::Point<float> position);
    void deleteNote (int index);

    void undo();
    void redo();
    void copySelection();
    void cutSelection();
    void pasteClipboard();
    void duplicateSelection();
    void deleteSelection();
    void transposeSelection (int semitones);
    void nudgeSelection (int steps);
    void quantizeSelection();
    double pastePosition() const;

    void showContextMenu();

    // Ascolto
    void startPreview (int pitch);
    void stopPreview();
    void previewBriefly (int pitch);

    OpenClip& clip;
    Transport& transport;

    TimelineView view;
    PitchRows rows;

    TimelineRuler ruler { view, transport };
    PianoKeyboard keyboard { rows };
    VelocityLane velocityLane { clip, view };

    juce::Label gridLabel;
    juce::ComboBox gridBox;
    juce::Label clipLabel;
    juce::Label zoomLabel;
    juce::TextButton zoomOutButton { juce::String::fromUTF8 ("\xe2\x88\x92") }; // segno meno
    juce::TextButton zoomInButton { "+" };
    juce::ScrollBar horizontalScroll { false };
    juce::ScrollBar verticalScroll { true };

    juce::Rectangle<int> gridArea, velocityLabelArea;

    static constexpr int keyboardWidth = 56;
    static constexpr int rulerHeight = 20;
    static constexpr int toolbarHeight = 26;
    static constexpr int scrollBarSize = 8;
    static constexpr int velocityHeight = 48;

    // Trascinamento in corso
    DragMode dragMode = DragMode::none;
    NoteList dragOriginal;       // le note com'erano all'inizio del trascinamento
    int dragIndex = -1;          // la nota sotto il mouse all'inizio
    juce::Point<float> dragStart;
    bool dragChanged = false;    // il primo cambiamento apre un passo di annullamento
    bool rectangleAdds = false;  // Shift: il rettangolo aggiunge alla selezione
    juce::Rectangle<float> selectionRectangle;

    NoteList clipboard;

    int previewPitch = -1;
    int previewToken = 0;
    double lastLength = 0.25;
    double lastPaintedPosition = -1.0;
    bool editingEnabled = true;
    int shownClipId = -1; // aprendo un altro clip la vista torna al suo inizio
    bool loopDragStarted = false; // il primo cambio del giro apre un passo di annullamento

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PianoRoll)
};
