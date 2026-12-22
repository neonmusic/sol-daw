#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <set>
#include "OpenClip.h"
#include "TrackerGrid.h"
#include "Transport.h"

// Il clip aperto visto come tracker, nella pagina Tracker del pannello Dettaglio.
// Le stesse note del piano roll: quello che cambi qui lo vedi là e viceversa.
// Una riga per passo (1/8, 1/16, 1/32), colonne di note con Nota, Vel, Ritardo e FX (i comandi dei tracker: R04...,
// vedi TrackerFx; il tasto destro li elenca a parole, la riga sotto la griglia spiega quello sotto il cursore).
//
// Frecce, PagSu/PagGiù (una battuta), Inizio/Fine spostano il cursore.
// Esc (o il pulsante Scrivi) attiva la scrittura, con il bordo rosso:
// Z S X D C... e Q 2 W 3 E... sono un pianoforte (ottava scelta in alto),
// A scrive OFF, Canc svuota la casella, i numeri scrivono Vel e Ritardo.
// Anche la tastiera MIDI scrive le note nel cursore; un accordo va in colonne vicine.
class TrackerView final : public juce::Component,
                          private juce::Timer,
                          private juce::ScrollBar::Listener
{
public:
    TrackerView (OpenClip& clipToEdit, Transport& transportToFollow);
    ~TrackerView() override;

    // Per far sentire una nota mentre la scrivi
    std::function<void (int pitch, bool isNoteOn)> onPreviewNote;

    // Il nome da scrivere al posto della nota, di 3 lettere (Sol Drum: "CAS", "RUL"...); vuoto = la nota ("C-4")
    std::function<juce::String (int pitch)> nameForNote;

    // T nella colonna FX: un cambio di tempo del brano al battito beat della timeline (remember: un passo di Annulla),
    // o tolto. Vivono nella corsia TEMPO: il Tracker li mostra soltanto
    std::function<void (double beat, double bpm, bool remember)> onSetTempo;
    std::function<void (double beat)> onRemoveTempo;

    // Da chiamare quando si apre un altro clip (o si carica un brano)
    void refresh();

    // Durante la registrazione le note si guardano ma non si modificano
    void setEditingEnabled (bool shouldBeEnabled);

    bool isWriting() const { return writing && editingEnabled && clip.isOpen(); }

    // Dalla tastiera MIDI, con la scrittura attiva (thread della finestra)
    void midiNoteOn (int pitch, int velocity);
    void midiNoteOff (int pitch);

    void paint (juce::Graphics& g) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent& event) override;
    void mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override;

    // Chiamata dalla finestra principale, che ha il focus della tastiera
    bool keyPressed (const juce::KeyPress& key) override;

private:
    enum class Field { note, velocity, delay, fx };
    static constexpr int numFields = 4;

    void timerCallback() override;
    void scrollBarMoved (juce::ScrollBar* scrollBar, double newRangeStart) override;

    TrackerGrid::Layout currentLayout() const;
    int numColumnsShown() const;
    int rowsPerBeat() const;
    double playheadInClip() const; // negativa = fuori dal clip

    // Geometria
    int columnWidth() const;
    int visibleRows() const;
    int visibleColumns() const;
    juce::Rectangle<int> cellBounds (int row, int column) const;
    juce::Rectangle<int> fieldBounds (int row, int column, Field field) const;
    juce::Rectangle<int> columnButtonBounds (int column, bool solo) const; // M e S in testa alla colonna

    void paintRows (juce::Graphics& g, const TrackerGrid::Layout& grid, int playRow);
    void paintCell (juce::Graphics& g, const TrackerGrid::Cell& cell, int row, int column, const juce::String& tempoText);
    void paintHint (juce::Graphics& g, const TrackerGrid::Layout& grid);

    // T: il cambio di tempo che cade in questa riga (il primo giro del clip); nessuno = beat negativo.
    // Si vede nella colonna FX della prima colonna che non ha già un comando
    struct RowTempo { double beat = -1.0; double bpm = 0.0; bool ramp = false; };
    RowTempo tempoInRow (int row) const;
    double timelineBeatOfRow (int row) const; // negativo: la riga non suona nel clip
    int tempoColumn (const TrackerGrid::Layout& grid, int row) const;
    void paintHeader (juce::Graphics& g);

    // Cursore e scorrimento
    void moveCursor (int rows, bool wrap = false);
    void moveField (int steps);
    void setCursor (int row, int column, Field field);
    void scrollToCursor();
    void clampScroll();
    void updateScrollBars();

    // Modifiche (annullabili)
    void edit (const std::function<void (NoteList&, TrackerGrid::Position)>& change, int row, int column);
    TrackerGrid::Position positionOf (int row, int column) const;
    void writeNoteAtCursor (int pitch);
    void typeDigit (int digit);
    void typeFxDigit (int digit);
    void setFxAtCursor (juce::juce_wchar command); // con il suo valore di partenza (R04, V20... T = il tempo di lì)
    void clearFxAtCursor();
    void showCellMenu (int row, int column, Field field);
    void showFxList (juce::Rectangle<int> screenArea); // la lista di tutti i comandi: un clic scrive quello scelto
    void addColumn();
    void removeColumn();
    void setWriting (bool shouldWrite);
    void setStep (double newStep);

    void previewBriefly (int pitch);

    OpenClip& clip;
    Transport& transport;

    juce::Label stepLabel, octaveLabel, octaveValue, clipLabel;
    juce::ComboBox stepBox;
    juce::TextButton octaveDownButton { juce::String::fromUTF8 ("\xe2\x88\x92") }; // segno meno
    juce::TextButton octaveUpButton { "+" };
    juce::TextButton writeButton { "Write" };
    juce::TextButton addColumnButton { "+ Column" };
    juce::TextButton removeColumnButton { juce::String::fromUTF8 ("\xe2\x88\x92 Column") };
    juce::TextButton fxListButton { "FX list" };
    juce::ScrollBar horizontalScroll { false };
    juce::ScrollBar verticalScroll { true };

    juce::Rectangle<int> headerArea, gutterArea, gridArea, hintArea;
    juce::FontOptions font;
    int charWidth = 8;

    double step = 0.25;
    int octave = 4;
    bool writing = false;
    bool editingEnabled = true;

    int cursorRow = 0, cursorColumn = 0;
    Field cursorField = Field::note;
    int firstRow = 0, firstColumn = 0;

    // Colonne aggiunte con "+ Colonna", per clip (le altre le decidono le note)
    std::map<int, int> chosenColumns;
    int shownClipId = -1;

    // Numeri di Vel e Ritardo scritti una cifra alla volta
    int entryValue = 0, entryDigits = 0;
    bool entryActive = false;

    // Accordi dalla tastiera MIDI: le note premute insieme vanno in colonne vicine
    std::set<int> heldMidiNotes;
    int chordRow = 0, chordColumn = 0, chordCount = 0;

    int previewToken = 0;
    int lastPaintedPlayRow = -2;

    static constexpr int toolbarHeight = 26;
    static constexpr int headerHeight = 36; // due righe: numero con M e S, poi Nota Vel Rit FX
    static constexpr int hintHeight = 18;   // sotto la griglia: il comando FX sotto il cursore, a parole
    static constexpr int rowHeight = 15;
    static constexpr int gutterWidth = 40;
    static constexpr int scrollBarSize = 8;
    static constexpr int defaultVelocity = 100;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TrackerView)
};
