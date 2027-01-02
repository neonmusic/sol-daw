#include "PianoRoll.h"
#include "NoteEditing.h"
#include "SolColours.h"

namespace
{
    bool isMultipleOf (double value, double step)
    {
        const auto ratio = value / step;
        return std::abs (ratio - std::round (ratio)) < 1.0e-6;
    }

    // Voci del menu "Griglia" e durata in battiti (0 = libero)
    const std::array<std::pair<const char*, double>, 5> gridChoices {{
        { "1/4", 1.0 }, { "1/8", 0.5 }, { "1/16", 0.25 }, { "1/32", 0.125 }, { "Free", 0.0 }
    }};

    constexpr float dragThreshold = 4.0f; // pixel prima che un clic diventi un trascinamento
}

PianoRoll::PianoRoll (OpenClip& clipToEdit, Transport& transportToFollow)
    : clip (clipToEdit), transport (transportToFollow)
{
    ruler.getRegion = [this] { return clipWindow(); };
    ruler.getPlayhead = [this] { return playheadInClip(); };

    // Trascinando la fine della zona colorata cambia la lunghezza del giro, a battiti interi
    ruler.onRegionEndDragStarted = [this] { loopDragStarted = false; };
    ruler.onRegionEndDragged = [this] (double beat)
    {
        const auto* openClip = clip.getClip();
        const auto loopLength = std::max (1.0, std::round (beat));

        if (openClip == nullptr || juce::exactlyEqual (loopLength, openClip->loopLength))
            return;

        if (! loopDragStarted)
        {
            clip.beginEdit();
            loopDragStarted = true;
        }

        clip.setLoopLength (loopLength);
        updateScrollBars();
        repaint();
    };
    ruler.setTooltip ("Drag the end of the coloured zone to change the loop length");
    addAndMakeVisible (ruler);

    keyboard.onPitchPressed = [this] (int pitch) { startPreview (pitch); };
    keyboard.onReleased = [this] { stopPreview(); };
    addAndMakeVisible (keyboard);

    velocityLane.onNotesChanged = [this] { repaint(); };
    velocityLane.getPlayhead = [this] { return playheadInClip(); };
    addAndMakeVisible (velocityLane);

    // Nessun controllo prende il focus: la barra spaziatrice resta a Play/Stop
    gridLabel.setText ("Grid", juce::dontSendNotification);
    addAndMakeVisible (gridLabel);

    for (size_t i = 0; i < gridChoices.size(); ++i)
        gridBox.addItem (gridChoices[i].first, (int) i + 1);

    gridBox.setWantsKeyboardFocus (false);
    gridBox.onChange = [this]
    {
        const auto index = gridBox.getSelectedId() - 1;
        view.gridStep = juce::isPositiveAndBelow (index, (int) gridChoices.size()) ? gridChoices[(size_t) index].second : 0.25;
        repaint();
    };
    gridBox.setSelectedId (3, juce::dontSendNotification); // 1/16, come view.gridStep all'inizio
    addAndMakeVisible (gridBox);

    clipLabel.setColour (juce::Label::textColourId, SolColours::textDim);
    addAndMakeVisible (clipLabel);

    zoomLabel.setText ("Zoom", juce::dontSendNotification);
    addAndMakeVisible (zoomLabel);

    zoomOutButton.setTooltip ("Zoom out (also Ctrl + mouse wheel)");
    zoomInButton.setTooltip ("Zoom in (also Ctrl + mouse wheel)");
    zoomOutButton.onClick = [this] { zoom (1.0 / 1.5, (float) gridArea.getCentreX()); };
    zoomInButton.onClick  = [this] { zoom (1.5, (float) gridArea.getCentreX()); };

    for (auto* button : { &zoomOutButton, &zoomInButton })
    {
        button->setWantsKeyboardFocus (false);
        addAndMakeVisible (*button);
    }

    for (auto* scrollBar : { &horizontalScroll, &verticalScroll })
    {
        scrollBar->setAutoHide (false);
        scrollBar->setWantsKeyboardFocus (false);
        scrollBar->addListener (this);
        addAndMakeVisible (*scrollBar);
    }

    startTimerHz (30);
}

PianoRoll::~PianoRoll()
{
    stopTimer();
    horizontalScroll.removeListener (this);
    verticalScroll.removeListener (this);
}

void PianoRoll::refresh()
{
    const auto* openClip = clip.getClip();
    const auto* openTrack = clip.getTrack();

    clipLabel.setText (openClip != nullptr && openTrack != nullptr
                           ? "Clip of " + openTrack->name + (openClip->name.isNotEmpty() ? ": " + openClip->name : juce::String())
                           : juce::String ("No clip open: double-click on a track to create one"),
                       juce::dontSendNotification);

    stopPreview();
    dragMode = DragMode::none;
    dragIndex = -1;
    dragOriginal.clear();

    if (clip.getClipId() != shownClipId)
    {
        shownClipId = clip.getClipId();
        ruler.setMarker (0.0);
        view.scrollTo (0.0);

        // In verticale: le note del clip in vista, con la più alta vicino al bordo di sopra
        const auto& notes = clip.getNotes();

        if (! notes.empty())
        {
            const auto highest = std::max_element (notes.begin(), notes.end(),
                                                   [] (const MidiNote& a, const MidiNote& b) { return a.pitch < b.pitch; })->pitch;
            rows.firstVisibleRow = 127.0 - highest - 3.0;
            clampScroll();
        }
    }

    updateScrollBars();
    repaint();
}

void PianoRoll::setEditingEnabled (bool shouldBeEnabled)
{
    if (editingEnabled == shouldBeEnabled)
        return;

    editingEnabled = shouldBeEnabled;
    ruler.setEnabled (shouldBeEnabled);
    velocityLane.setEnabled (shouldBeEnabled);

    stopPreview();
    dragMode = DragMode::none;
    dragIndex = -1;
    dragOriginal.clear();
    repaint();
}

//==============================================================================
// Geometria

juce::Range<double> PianoRoll::clipWindow() const
{
    if (const auto* openClip = clip.getClip())
        return { 0.0, openClip->loopLength };

    return {};
}

double PianoRoll::playheadInClip() const
{
    const auto* openClip = clip.getClip();
    const auto position = transport.getPositionInBeats();

    if (openClip == nullptr || ! transport.isPlaying() || ! openClip->contains (position))
        return -1.0;

    return openClip->toClipTime (position);
}

double PianoRoll::timelineLength() const
{
    auto end = clipWindow().getEnd();

    for (const auto& note : clip.getNotes())
        end = std::max (end, note.end());

    return std::max (32.0 * Transport::beatsPerBar, end + 8.0 * Transport::beatsPerBar);
}

juce::Rectangle<float> PianoRoll::noteBounds (const MidiNote& note) const
{
    const auto x = beatToX (note.start);
    const auto width = std::max (3.0f, (float) (note.length * view.pixelsPerBeat));
    return { x, pitchToY (note.pitch) + 1.0f, width, (float) PitchRows::rowHeight - 1.0f };
}

int PianoRoll::noteIndexAt (juce::Point<float> position) const
{
    const auto& notes = clip.getNotes();

    // Dall'ultima alla prima: vince la nota disegnata sopra
    for (int i = (int) notes.size() - 1; i >= 0; --i)
        if (noteBounds (notes[(size_t) i]).contains (position))
            return i;

    return -1;
}

bool PianoRoll::isOnRightEdge (int index, juce::Point<float> position) const
{
    const auto bounds = noteBounds (clip.getNotes()[(size_t) index]);
    return position.x >= bounds.getRight() - std::min (6.0f, bounds.getWidth() / 3.0f);
}

//==============================================================================
// Disegno (righello, tastierina e velocity si disegnano da soli)

void PianoRoll::paint (juce::Graphics& g)
{
    g.fillAll (SolColours::panel);

    {
        juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (gridArea);
        paintGrid (g);
        paintNotes (g);
        TimelineRuler::paintPlayhead (g, view, playheadInClip(), gridArea);

        if (! clip.isOpen())
        {
            g.setColour (SolColours::textDim);
            g.setFont (juce::FontOptions (15.0f));
            g.drawText ("No clip open", gridArea, juce::Justification::centred);
        }
    }

    g.setGradientFill (SolColours::verticalShade (SolColours::raised, velocityLabelArea.toFloat()));
    g.fillRect (velocityLabelArea);
    g.setColour (SolColours::outline);
    g.drawHorizontalLine (velocityLabelArea.getY(), (float) velocityLabelArea.getX(), (float) velocityLabelArea.getRight());
    g.setColour (SolColours::textDim);
    g.setFont (juce::FontOptions (11.0f));
    g.drawText ("Velocity", velocityLabelArea, juce::Justification::centred);
}

void PianoRoll::paintGrid (juce::Graphics& g)
{
    const auto left = (float) gridArea.getX();
    const auto right = (float) gridArea.getRight();

    // Righe orizzontali: più scure per i tasti neri, linea marcata tra Si e Do
    for (int row = rows.firstRow(); row <= rows.lastRow (gridArea.getHeight()); ++row)
    {
        const auto pitch = 127 - row;
        const auto y = pitchToY (pitch);

        g.setColour (PitchRows::isBlackKey (pitch) ? SolColours::window : SolColours::panel);
        g.fillRect (left, y, right - left, (float) PitchRows::rowHeight);

        g.setColour (pitch % 12 == 0 ? SolColours::outline : SolColours::gridLine);
        g.drawHorizontalLine ((int) (y + PitchRows::rowHeight) - 1, left, right);
    }

    // Linee verticali: battute, movimenti e suddivisioni della griglia
    auto step = view.editStep();

    while (step * view.pixelsPerBeat < 6.0)
        step *= 2.0;

    const auto lastBeat = xToBeat (right);

    for (auto beat = std::floor (view.firstVisibleBeat / step) * step; beat <= lastBeat; beat += step)
    {
        if (isMultipleOf (beat, Transport::beatsPerBar))
            g.setColour (SolColours::outline.brighter (0.4f));
        else if (isMultipleOf (beat, 1.0))
            g.setColour (SolColours::outline);
        else
            g.setColour (SolColours::gridLine);

        g.drawVerticalLine ((int) beatToX (beat), (float) gridArea.getY(), (float) gridArea.getBottom());
    }

    // Fuori dal tratto del clip che si sente la griglia è più scura
    const auto window = clipWindow();
    const auto windowStartX = std::max (left, beatToX (window.getStart()));
    const auto windowEndX = std::min (right, beatToX (window.getEnd()));
    g.setColour (juce::Colours::black.withAlpha (0.45f));

    if (window.isEmpty())
    {
        g.fillRect (gridArea);
    }
    else
    {
        if (windowStartX > left)
            g.fillRect (left, (float) gridArea.getY(), windowStartX - left, (float) gridArea.getHeight());

        if (windowEndX < right)
            g.fillRect (windowEndX, (float) gridArea.getY(), right - windowEndX, (float) gridArea.getHeight());
    }
}

void PianoRoll::paintNotes (juce::Graphics& g)
{
    const auto visibleArea = gridArea.toFloat();

    for (const auto& note : clip.getNotes())
    {
        const auto bounds = noteBounds (note).reduced (0.5f);

        if (! bounds.intersects (visibleArea))
            continue;

        const auto colour = SolColours::forVelocity (note.velocity);

        g.setGradientFill (SolColours::verticalShade (note.selected ? colour.brighter (0.3f) : colour, bounds, 0.2f));
        g.fillRect (bounds);

        if (note.selected)
        {
            g.setColour (juce::Colours::white);
            g.drawRect (bounds, 1.5f);
        }
        else
        {
            g.setColour (juce::Colours::black.withAlpha (0.6f));
            g.drawRect (bounds, 1.0f);
        }
    }

    if (dragMode == DragMode::rectangle)
    {
        g.setColour (juce::Colours::white.withAlpha (0.12f));
        g.fillRect (selectionRectangle);
        g.setColour (juce::Colours::white.withAlpha (0.7f));
        g.drawRect (selectionRectangle, 1.0f);
    }
}

//==============================================================================
// Disposizione, scorrimento e zoom

void PianoRoll::resized()
{
    auto area = getLocalBounds();

    auto toolbar = area.removeFromTop (toolbarHeight).reduced (0, 3);
    gridLabel.setBounds (toolbar.removeFromLeft (52));
    gridBox.setBounds (toolbar.removeFromLeft (86));
    toolbar.removeFromLeft (16);
    zoomLabel.setBounds (toolbar.removeFromLeft (44));
    zoomOutButton.setBounds (toolbar.removeFromLeft (26));
    toolbar.removeFromLeft (3);
    zoomInButton.setBounds (toolbar.removeFromLeft (26));
    toolbar.removeFromLeft (16);
    clipLabel.setBounds (toolbar);

    auto verticalStrip = area.removeFromRight (scrollBarSize);
    auto horizontalStrip = area.removeFromBottom (scrollBarSize);

    auto velocityStrip = area.removeFromBottom (velocityHeight);
    velocityLabelArea = velocityStrip.removeFromLeft (keyboardWidth);
    velocityLane.setBounds (velocityStrip);

    ruler.setBounds (area.removeFromTop (rulerHeight).withTrimmedLeft (keyboardWidth));
    keyboard.setBounds (area.removeFromLeft (keyboardWidth));
    gridArea = area;

    verticalScroll.setBounds (verticalStrip.withTop (gridArea.getY()).withBottom (gridArea.getBottom()));
    horizontalScroll.setBounds (horizontalStrip.withTrimmedLeft (keyboardWidth));

    clampScroll();
    updateScrollBars();
}

void PianoRoll::clampScroll()
{
    const auto visibleRows = gridArea.getHeight() / (double) PitchRows::rowHeight;
    rows.firstVisibleRow = juce::jlimit (0.0, std::max (0.0, 128.0 - visibleRows), rows.firstVisibleRow);
    view.scrollTo (view.firstVisibleBeat);
}

void PianoRoll::updateScrollBars()
{
    const auto visibleBeats = view.visibleBeats (gridArea.getWidth());
    const auto totalBeats = std::max (timelineLength(), view.firstVisibleBeat + visibleBeats);

    horizontalScroll.setRangeLimits (0.0, totalBeats, juce::dontSendNotification);
    horizontalScroll.setCurrentRange (view.firstVisibleBeat, visibleBeats, juce::dontSendNotification);

    verticalScroll.setRangeLimits (0.0, 128.0, juce::dontSendNotification);
    verticalScroll.setCurrentRange (rows.firstVisibleRow, gridArea.getHeight() / (double) PitchRows::rowHeight, juce::dontSendNotification);
}

void PianoRoll::scrollBarMoved (juce::ScrollBar* scrollBar, double newRangeStart)
{
    if (scrollBar == &horizontalScroll)
        view.firstVisibleBeat = newRangeStart;
    else
        rows.firstVisibleRow = newRangeStart;

    clampScroll();
    repaint();
}

void PianoRoll::zoom (double factor, float anchorX)
{
    view.zoom (factor, anchorX - (float) gridArea.getX());

    clampScroll();
    updateScrollBars();
    repaint();
}

// Arriva qui anche la rotellina su righello, tastierina e velocity
void PianoRoll::mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
{
    if (event.mods.isCtrlDown())
    {
        zoom (std::max (0.5, 1.0 + wheel.deltaY), event.getEventRelativeTo (this).position.x);
        return;
    }

    if (event.mods.isShiftDown() || ! juce::exactlyEqual (wheel.deltaX, 0.0f))
    {
        const auto delta = event.mods.isShiftDown() ? wheel.deltaY : wheel.deltaX;
        view.firstVisibleBeat -= delta * 8.0;
    }
    else
    {
        rows.firstVisibleRow -= wheel.deltaY * 12.0;
    }

    clampScroll();
    updateScrollBars();
    repaint();
}

void PianoRoll::timerCallback()
{
    const auto position = transport.isPlaying() ? transport.getPositionInBeats() : -1.0;

    if (! juce::exactlyEqual (position, lastPaintedPosition))
    {
        lastPaintedPosition = position;
        repaint();
    }
}

//==============================================================================
// Mouse sulla griglia delle note

void PianoRoll::mouseDown (const juce::MouseEvent& event)
{
    const auto position = event.position;

    if (! editingEnabled || ! clip.isOpen() || ! gridArea.contains (position.toInt()))
        return;

    const auto index = noteIndexAt (position);

    if (event.mods.isPopupMenu())
    {
        if (index >= 0 && ! clip.getNotes()[(size_t) index].selected)
            selectOnly (index);

        showContextMenu();
        return;
    }

    dragStart = position;
    dragChanged = false;

    if (index < 0)
    {
        // Clic semplice: nota nuova. Se diventa un trascinamento: rettangolo di selezione.
        dragMode = DragMode::pendingClick;
        rectangleAdds = event.mods.isShiftDown();
        dragOriginal = clip.getNotes();
        return;
    }

    if (event.mods.isShiftDown())
    {
        changeSelection ([index] (NoteList& notes) { notes[(size_t) index].selected = ! notes[(size_t) index].selected; });

        if (! clip.getNotes()[(size_t) index].selected)
            return;
    }
    else if (! clip.getNotes()[(size_t) index].selected)
    {
        selectOnly (index);
    }

    dragMode = isOnRightEdge (index, position) ? DragMode::resize : DragMode::move;
    dragIndex = index;
    dragOriginal = clip.getNotes();
    startPreview (dragOriginal[(size_t) index].pitch);
    repaint();
}

void PianoRoll::mouseDrag (const juce::MouseEvent& event)
{
    const auto position = event.position;

    if (dragMode == DragMode::pendingClick && position.getDistanceFrom (dragStart) > dragThreshold)
        dragMode = DragMode::rectangle;

    if (dragMode == DragMode::rectangle)
    {
        selectionRectangle = juce::Rectangle<float> (dragStart, position);
        auto notes = dragOriginal;

        for (auto& note : notes)
        {
            const auto inside = noteBounds (note).intersects (selectionRectangle);
            note.selected = rectangleAdds ? (note.selected || inside) : inside;
        }

        clip.setNotes (std::move (notes));
        repaint();
        return;
    }

    if (dragIndex < 0 || dragIndex >= (int) dragOriginal.size())
        return;

    const auto& anchor = dragOriginal[(size_t) dragIndex];
    auto notes = dragOriginal;
    auto changed = false;

    if (dragMode == DragMode::move)
    {
        const auto newStart = view.snapNearest (anchor.start + xToBeat (position.x) - xToBeat (dragStart.x));
        const auto deltaBeats = newStart - anchor.start;
        const auto deltaPitch = yToPitch (position.y) - yToPitch (dragStart.y);

        NoteEditing::shiftSelected (notes, deltaBeats);
        NoteEditing::transposeSelected (notes, deltaPitch);
        changed = ! juce::exactlyEqual (deltaBeats, 0.0) || deltaPitch != 0;
    }
    else if (dragMode == DragMode::resize)
    {
        const auto newLength = std::max (view.minimumLength(), view.snapNearest (xToBeat (position.x)) - anchor.start);
        const auto deltaLength = newLength - anchor.length;

        for (auto& note : notes)
            if (note.selected)
                note.length = std::max (view.minimumLength(), note.length + deltaLength);

        changed = ! juce::exactlyEqual (deltaLength, 0.0);
    }
    else
    {
        return;
    }

    if (! changed && ! dragChanged)
        return;

    if (! dragChanged)
    {
        clip.beginEdit(); // tutto il trascinamento è un solo passo di Annulla
        dragChanged = true;
    }

    clip.setNotes (std::move (notes));

    if (dragMode == DragMode::move)
        startPreview (clip.getNotes()[(size_t) dragIndex].pitch);

    repaint();
}

void PianoRoll::mouseUp (const juce::MouseEvent& event)
{
    const auto mode = dragMode;
    const auto index = dragIndex;
    const auto validIndex = index >= 0 && index < (int) clip.getNotes().size();

    stopPreview();
    dragMode = DragMode::none;
    dragIndex = -1;
    dragOriginal.clear();

    // Nel visore (Sol DAW VR) un clic singolo scappa facilmente: la nota nuova arriva col doppio clic
   #if ! SOL_VR
    if (mode == DragMode::pendingClick)
        createNoteAt (dragStart);
   #endif

    // Clic senza trascinare su una nota di una selezione multipla: resta selezionata solo lei
    if (mode == DragMode::move && ! dragChanged && validIndex && ! event.mods.isShiftDown())
        selectOnly (index);

    if (mode == DragMode::resize && dragChanged && validIndex)
        lastLength = clip.getNotes()[(size_t) index].length;

    updateScrollBars();
    repaint();
}

void PianoRoll::mouseDoubleClick (const juce::MouseEvent& event)
{
    if (! editingEnabled || event.mods.isPopupMenu() || ! gridArea.contains (event.position.toInt()))
        return;

    const auto index = noteIndexAt (event.position);

    if (index >= 0)
        deleteNote (index);
   #if SOL_VR
    else
        createNoteAt (event.position);
   #endif
}

void PianoRoll::mouseMove (const juce::MouseEvent& event)
{
    const auto index = gridArea.contains (event.position.toInt()) ? noteIndexAt (event.position) : -1;

    if (index < 0)
        setMouseCursor (juce::MouseCursor::NormalCursor);
    else if (isOnRightEdge (index, event.position))
        setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
    else
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
}

//==============================================================================
// Modifiche alle note

void PianoRoll::editNotes (const std::function<void (NoteList&)>& change)
{
    auto notes = clip.getNotes();
    change (notes);
    clip.beginEdit();
    clip.setNotes (std::move (notes));

    dragMode = DragMode::none;
    dragIndex = -1;
    updateScrollBars();
    repaint();
}

void PianoRoll::changeSelection (const std::function<void (NoteList&)>& change)
{
    auto notes = clip.getNotes();
    change (notes);
    clip.setNotes (std::move (notes));
    repaint();
}

void PianoRoll::selectOnly (int index)
{
    changeSelection ([index] (NoteList& notes)
    {
        for (size_t i = 0; i < notes.size(); ++i)
            notes[i].selected = (int) i == index;
    });
}

void PianoRoll::createNoteAt (juce::Point<float> position)
{
    MidiNote note;
    note.pitch = yToPitch (position.y);
    note.start = std::max (0.0, view.snapFloor (xToBeat (position.x)));
    note.length = lastLength;
    note.selected = true;

    editNotes ([note] (NoteList& notes)
    {
        NoteEditing::selectAll (notes, false);
        notes.push_back (note);
    });

    previewBriefly (note.pitch);
}

void PianoRoll::deleteNote (int index)
{
    if (index < 0 || index >= (int) clip.getNotes().size())
        return;

    stopPreview();
    editNotes ([index] (NoteList& notes) { notes.erase (notes.begin() + index); });
}

void PianoRoll::undo()
{
    clip.undo();
    refresh(); // il clip aperto potrebbe non esserci più
}

void PianoRoll::redo()
{
    clip.redo();
    refresh();
}

void PianoRoll::copySelection()
{
    auto copied = NoteEditing::copySelected (clip.getNotes());

    if (! copied.empty())
        clipboard = std::move (copied);
}

void PianoRoll::cutSelection()
{
    copySelection();
    deleteSelection();
}

// Mentre suona dentro il clip: dove si trova la riproduzione. Altrimenti: il triangolo arancione del righello.
double PianoRoll::pastePosition() const
{
    const auto playhead = playheadInClip();
    return playhead >= 0.0 ? std::max (0.0, view.snapFloor (playhead)) : ruler.getMarker();
}

void PianoRoll::pasteClipboard()
{
    if (clipboard.empty())
        return;

    const auto at = pastePosition();
    editNotes ([this, at] (NoteList& notes) { NoteEditing::paste (notes, clipboard, at); });
}

void PianoRoll::duplicateSelection()
{
    if (! NoteEditing::hasSelection (clip.getNotes()))
        return;

    const auto step = view.gridStep;
    editNotes ([step] (NoteList& notes) { NoteEditing::duplicateSelected (notes, step); });
}

void PianoRoll::deleteSelection()
{
    if (! NoteEditing::hasSelection (clip.getNotes()))
        return;

    editNotes ([] (NoteList& notes) { NoteEditing::removeSelected (notes); });
}

void PianoRoll::transposeSelection (int semitones)
{
    if (! NoteEditing::hasSelection (clip.getNotes()))
        return;

    editNotes ([semitones] (NoteList& notes) { NoteEditing::transposeSelected (notes, semitones); });
}

void PianoRoll::nudgeSelection (int steps)
{
    if (! NoteEditing::hasSelection (clip.getNotes()))
        return;

    const auto beats = steps * view.editStep();
    editNotes ([beats] (NoteList& notes) { NoteEditing::shiftSelected (notes, beats); });
}

void PianoRoll::quantizeSelection()
{
    if (! NoteEditing::hasSelection (clip.getNotes()))
        return;

    const auto step = view.editStep();
    editNotes ([step] (NoteList& notes) { NoteEditing::quantizeSelected (notes, step); });
}

bool PianoRoll::canPerform (EditCommand command) const
{
    if (! editingEnabled || ! clip.isOpen())
        return false;

    const auto selection = NoteEditing::hasSelection (clip.getNotes());

    switch (command)
    {
        case EditCommand::undo:      return clip.canUndo();
        case EditCommand::redo:      return clip.canRedo();
        case EditCommand::paste:     return ! clipboard.empty();
        case EditCommand::selectAll: return ! clip.getNotes().empty();
        case EditCommand::cut:
        case EditCommand::copy:
        case EditCommand::duplicate:
        case EditCommand::remove:
        case EditCommand::quantize:  return selection;
        case EditCommand::split:     break; // si dividono i clip, non le note
    }

    return false;
}

void PianoRoll::perform (EditCommand command)
{
    if (! canPerform (command))
        return;

    switch (command)
    {
        case EditCommand::undo:      undo();               break;
        case EditCommand::redo:      redo();               break;
        case EditCommand::cut:       cutSelection();       break;
        case EditCommand::copy:      copySelection();      break;
        case EditCommand::paste:     pasteClipboard();     break;
        case EditCommand::duplicate: duplicateSelection(); break;
        case EditCommand::remove:    deleteSelection();    break;
        case EditCommand::quantize:  quantizeSelection();  break;
        case EditCommand::selectAll: changeSelection ([] (NoteList& n) { NoteEditing::selectAll (n, true); }); break;
        case EditCommand::split:     break;
    }
}

//==============================================================================
// Tastiera e tendina del tasto destro

bool PianoRoll::keyPressed (const juce::KeyPress& key)
{
    using juce::KeyPress;
    const auto ctrl = juce::ModifierKeys::commandModifier;
    const auto shift = juce::ModifierKeys::shiftModifier;
    const auto none = juce::ModifierKeys();

    if (! editingEnabled)
        return false;

    if (key == KeyPress ('z', ctrl, 0))                                         { undo(); return true; }
    if (key == KeyPress ('y', ctrl, 0) || key == KeyPress ('z', ctrl | shift, 0)) { redo(); return true; }
    if (key == KeyPress ('a', ctrl, 0)) { changeSelection ([] (NoteList& n) { NoteEditing::selectAll (n, true); }); return true; }
    if (key == KeyPress ('c', ctrl, 0)) { copySelection();      return true; }
    if (key == KeyPress ('x', ctrl, 0)) { cutSelection();       return true; }
    if (key == KeyPress ('v', ctrl, 0)) { pasteClipboard();     return true; }
    if (key == KeyPress ('d', ctrl, 0)) { duplicateSelection(); return true; }

    if (key == KeyPress (KeyPress::deleteKey) || key == KeyPress (KeyPress::backspaceKey)) { deleteSelection(); return true; }

    if (key == KeyPress (KeyPress::upKey, none, 0))     { transposeSelection (1);   return true; }
    if (key == KeyPress (KeyPress::downKey, none, 0))   { transposeSelection (-1);  return true; }
    if (key == KeyPress (KeyPress::upKey, shift, 0))    { transposeSelection (12);  return true; }
    if (key == KeyPress (KeyPress::downKey, shift, 0))  { transposeSelection (-12); return true; }
    if (key == KeyPress (KeyPress::leftKey, none, 0))   { nudgeSelection (-1);      return true; }
    if (key == KeyPress (KeyPress::rightKey, none, 0))  { nudgeSelection (1);       return true; }

    if (key == KeyPress ('q', none, 0)) { quantizeSelection(); return true; }
    if (key == KeyPress (KeyPress::escapeKey)) { changeSelection ([] (NoteList& n) { NoteEditing::selectAll (n, false); }); return true; }

    return false;
}

void PianoRoll::showContextMenu()
{
    const auto& notes = clip.getNotes();
    const auto selection = NoteEditing::hasSelection (notes);

    auto item = [] (const juce::String& text, const juce::String& shortcut, bool enabled, std::function<void()> action)
    {
        juce::PopupMenu::Item result (text);
        result.shortcutKeyDescription = shortcut;
        result.isEnabled = enabled;
        result.action = std::move (action);
        return result;
    };

    juce::PopupMenu transposeMenu;
    transposeMenu.addItem (item ("+1 semitone", "Arrow up",         selection, [this] { transposeSelection (1); }));
    transposeMenu.addItem (item ("-1 semitone", "Arrow down",       selection, [this] { transposeSelection (-1); }));
    transposeMenu.addItem (item ("+1 octave",   "Shift+Arrow up",   selection, [this] { transposeSelection (12); }));
    transposeMenu.addItem (item ("-1 octave",   "Shift+Arrow down", selection, [this] { transposeSelection (-12); }));

    juce::PopupMenu menu;
    menu.addItem (item ("Undo", "Ctrl+Z", clip.canUndo(), [this] { undo(); }));
    menu.addItem (item ("Redo",  "Ctrl+Y", clip.canRedo(), [this] { redo(); }));
    menu.addSeparator();
    menu.addItem (item ("Cut",   "Ctrl+X", selection,           [this] { cutSelection(); }));
    menu.addItem (item ("Copy",    "Ctrl+C", selection,           [this] { copySelection(); }));
    menu.addItem (item ("Paste",  "Ctrl+V", ! clipboard.empty(), [this] { pasteClipboard(); }));
    menu.addItem (item ("Duplicate",  "Ctrl+D", selection,           [this] { duplicateSelection(); }));
    menu.addItem (item ("Delete", "Del",   selection,           [this] { deleteSelection(); }));
    menu.addSeparator();
    menu.addItem (item ("Select all", "Ctrl+A", ! notes.empty(),
                        [this] { changeSelection ([] (NoteList& n) { NoteEditing::selectAll (n, true); }); }));
    menu.addSeparator();
    menu.addSubMenu ("Transpose", transposeMenu, selection);
    menu.addItem (item ("Quantize to grid", "Q", selection, [this] { quantizeSelection(); }));

    menu.showMenuAsync (juce::PopupMenu::Options());
}

//==============================================================================
// Ascolto delle note mentre si disegna o si clicca la tastierina

void PianoRoll::startPreview (int pitch)
{
    ++previewToken; // annulla uno spegnimento programmato da previewBriefly

    if (pitch == previewPitch)
        return;

    stopPreview();
    previewPitch = pitch;

    if (onPreviewNote != nullptr)
        onPreviewNote (pitch, true);

    keyboard.setHighlightedPitch (pitch);
}

void PianoRoll::stopPreview()
{
    if (previewPitch < 0)
        return;

    if (onPreviewNote != nullptr)
        onPreviewNote (previewPitch, false);

    previewPitch = -1;
    keyboard.setHighlightedPitch (-1);
}

void PianoRoll::previewBriefly (int pitch)
{
    startPreview (pitch);

    juce::Timer::callAfterDelay (250, [safeThis = juce::Component::SafePointer<PianoRoll> (this), token = previewToken]
    {
        if (safeThis != nullptr && safeThis->previewToken == token)
            safeThis->stopPreview();
    });
}
