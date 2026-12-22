#include "TrackerView.h"
#include "SolColours.h"
#include "TrackerFx.h"

namespace
{
    using TrackerGrid::Cell;

    // Voci del menu "Passo" e durata in battiti
    const std::array<std::pair<const char*, double>, 3> stepChoices {{
        { "1/8", 0.5 }, { "1/16", 0.25 }, { "1/32", 0.125 }
    }};

    constexpr int maximumColumns = 64;

    // Tastiera del computer come pianoforte: semitoni sopra il Do dell'ottava scelta
    int semitoneForKey (juce::juce_wchar key)
    {
        static const std::pair<juce::juce_wchar, int> keys[] = {
            { 'z', 0 }, { 's', 1 }, { 'x', 2 }, { 'd', 3 }, { 'c', 4 }, { 'v', 5 }, { 'g', 6 }, { 'b', 7 },
            { 'h', 8 }, { 'n', 9 }, { 'j', 10 }, { 'm', 11 }, { ',', 12 }, { 'l', 13 }, { '.', 14 },
            { 'q', 12 }, { '2', 13 }, { 'w', 14 }, { '3', 15 }, { 'e', 16 }, { 'r', 17 }, { '5', 18 }, { 't', 19 },
            { '6', 20 }, { 'y', 21 }, { '7', 22 }, { 'u', 23 }, { 'i', 24 }, { '9', 25 }, { 'o', 26 }, { '0', 27 }, { 'p', 28 }
        };

        for (auto [k, semitone] : keys)
            if (k == key)
                return semitone;

        return -1;
    }

    const juce::Colour emptyText = SolColours::textDim.withAlpha (0.35f);
    const juce::Colour fxColour = SolColours::violet;
}

TrackerView::TrackerView (OpenClip& clipToEdit, Transport& transportToFollow)
    : clip (clipToEdit), transport (transportToFollow),
      font (juce::Font::getDefaultMonospacedFontName(), 12.0f, juce::Font::plain)
{
    charWidth = juce::GlyphArrangement::getStringWidthInt (juce::Font (font), "0000000000") / 10 + 1;

    // Nessun controllo prende il focus: la barra spaziatrice resta a Play/Stop
    stepLabel.setText ("Step", juce::dontSendNotification);
    addAndMakeVisible (stepLabel);

    for (size_t i = 0; i < stepChoices.size(); ++i)
        stepBox.addItem (stepChoices[i].first, (int) i + 1);

    stepBox.setSelectedId (2, juce::dontSendNotification); // 1/16
    stepBox.setWantsKeyboardFocus (false);
    stepBox.setTooltip ("How long one row is");
    stepBox.onChange = [this]
    {
        const auto index = stepBox.getSelectedId() - 1;

        if (juce::isPositiveAndBelow (index, (int) stepChoices.size()))
            setStep (stepChoices[(size_t) index].second);
    };
    addAndMakeVisible (stepBox);

    octaveLabel.setText ("Octave", juce::dontSendNotification);
    addAndMakeVisible (octaveLabel);

    octaveValue.setText (juce::String (octave), juce::dontSendNotification);
    octaveValue.setJustificationType (juce::Justification::centred);
    octaveValue.setColour (juce::Label::textColourId, SolColours::accentLight);
    addAndMakeVisible (octaveValue);

    octaveDownButton.onClick = [this] { octave = std::max (0, octave - 1); octaveValue.setText (juce::String (octave), juce::dontSendNotification); };
    octaveUpButton.onClick   = [this] { octave = std::min (8, octave + 1); octaveValue.setText (juce::String (octave), juce::dontSendNotification); };
    octaveDownButton.setTooltip ("Computer keyboard octave: Z = C of this octave, Q = C of the one above");
    octaveUpButton.setTooltip (octaveDownButton.getTooltip());

    writeButton.setColour (juce::TextButton::buttonOnColourId, SolColours::accent);
    writeButton.setTooltip ("Write mode (Esc). Z S X D C... and Q 2 W 3 E... write notes, A writes OFF, "
                            "Del clears, the numbers write Vel and Delay. In FX: a command letter and two numbers "
                            "(right-click lists them). The MIDI keyboard writes too.");
    writeButton.onClick = [this] { setWriting (! writing); };

    addColumnButton.setTooltip ("Add a note column");
    addColumnButton.onClick = [this] { addColumn(); };
    removeColumnButton.setTooltip ("Remove the last column, if it's empty");
    removeColumnButton.onClick = [this] { removeColumn(); };

    fxListButton.setTooltip ("All the FX commands: click one to write it in the cell under the cursor");
    fxListButton.setColour (juce::TextButton::textColourOffId, fxColour);
    fxListButton.onClick = [this] { showFxList (fxListButton.getScreenBounds()); };

    for (auto* button : { &octaveDownButton, &octaveUpButton, &writeButton, &addColumnButton, &removeColumnButton, &fxListButton })
    {
        button->setWantsKeyboardFocus (false);
        addAndMakeVisible (*button);
    }

    clipLabel.setColour (juce::Label::textColourId, SolColours::textDim);
    addAndMakeVisible (clipLabel);

    for (auto* scrollBar : { &horizontalScroll, &verticalScroll })
    {
        scrollBar->setAutoHide (false);
        scrollBar->setWantsKeyboardFocus (false);
        scrollBar->addListener (this);
        addAndMakeVisible (*scrollBar);
    }

    startTimerHz (30);
}

TrackerView::~TrackerView()
{
    stopTimer();
    horizontalScroll.removeListener (this);
    verticalScroll.removeListener (this);
}

void TrackerView::refresh()
{
    const auto* openClip = clip.getClip();
    const auto* openTrack = clip.getTrack();

    clipLabel.setText (openClip != nullptr && openTrack != nullptr
                           ? "Clip of " + openTrack->name + (openClip->name.isNotEmpty() ? ": " + openClip->name : juce::String())
                           : juce::String ("No clip open: double-click on a track to create one"),
                       juce::dontSendNotification);

    // Un altro clip: si riparte dalla prima riga
    if (clip.getClipId() != shownClipId)
    {
        shownClipId = clip.getClipId();
        cursorRow = cursorColumn = 0;
        cursorField = Field::note;
        firstRow = firstColumn = 0;
        entryActive = false;
        heldMidiNotes.clear();
    }

    clampScroll();
    updateScrollBars();
    repaint();
}

void TrackerView::setEditingEnabled (bool shouldBeEnabled)
{
    editingEnabled = shouldBeEnabled;
    writeButton.setEnabled (shouldBeEnabled);
    entryActive = false;
    heldMidiNotes.clear();
    repaint();
}

//==============================================================================
// Griglia

TrackerGrid::Layout TrackerView::currentLayout() const
{
    const auto* openClip = clip.getClip();

    if (openClip == nullptr)
        return {};

    const auto chosen = chosenColumns.count (openClip->id) > 0 ? chosenColumns.at (openClip->id) : 1;
    return TrackerGrid::layout (openClip->notes, openClip->loopLength, step, chosen);
}

int TrackerView::numColumnsShown() const
{
    return clip.isOpen() ? currentLayout().numColumns : 0;
}

int TrackerView::rowsPerBeat() const
{
    return std::max (1, (int) std::round (1.0 / step));
}

double TrackerView::playheadInClip() const
{
    const auto* openClip = clip.getClip();
    const auto position = transport.getPositionInBeats();

    if (openClip == nullptr || ! transport.isPlaying() || ! openClip->contains (position))
        return -1.0;

    return openClip->toClipTime (position);
}

TrackerGrid::Position TrackerView::positionOf (int row, int column) const
{
    const auto* openClip = clip.getClip();
    return { openClip != nullptr ? openClip->loopLength : 0.0, step, row, column };
}

//==============================================================================
// Geometria

int TrackerView::columnWidth() const
{
    return charWidth * 15 + 14; // Nota, spazio, Vel, spazio, Ritardo, spazio, FX (T ha tre cifre)
}

int TrackerView::visibleRows() const
{
    return std::max (1, gridArea.getHeight() / rowHeight);
}

int TrackerView::visibleColumns() const
{
    return std::max (1, gridArea.getWidth() / columnWidth());
}

juce::Rectangle<int> TrackerView::cellBounds (int row, int column) const
{
    return { gridArea.getX() + (column - firstColumn) * columnWidth(),
             gridArea.getY() + (row - firstRow) * rowHeight,
             columnWidth(), rowHeight };
}

juce::Rectangle<int> TrackerView::fieldBounds (int row, int column, Field field) const
{
    const auto cell = cellBounds (row, column);
    const auto x = cell.getX() + 5;

    switch (field)
    {
        case Field::note:     return { x - 2, cell.getY(), charWidth * 3 + 4, rowHeight };
        case Field::velocity: return { x + charWidth * 4 - 2, cell.getY(), charWidth * 3 + 4, rowHeight };
        case Field::delay:    return { x + charWidth * 8 - 2, cell.getY(), charWidth * 2 + 4, rowHeight };
        case Field::fx:       return { x + charWidth * 11 - 2, cell.getY(), charWidth * 4 + 4, rowHeight };
    }

    return cell;
}

juce::Rectangle<int> TrackerView::columnButtonBounds (int column, bool solo) const
{
    const auto right = cellBounds (0, column).getRight() - 4;
    return { right - (solo ? 18 : 38), headerArea.getY() + 2, 18, 15 };
}

//==============================================================================
// Disegno

void TrackerView::paint (juce::Graphics& g)
{
    g.fillAll (SolColours::panel);

    if (! clip.isOpen())
    {
        g.setColour (SolColours::textDim);
        g.setFont (juce::FontOptions (15.0f));
        g.drawText ("No clip open", gridArea, juce::Justification::centred);
        return;
    }

    const auto grid = currentLayout();
    const auto playhead = playheadInClip();
    const auto playRow = playhead >= 0.0 ? (int) std::floor (playhead / step + 1.0e-9) : -1;

    paintHeader (g);
    paintRows (g, grid, playRow);
    paintHint (g, grid);

    // Scrittura attiva: bordo rosso
    if (isWriting())
    {
        g.setColour (SolColours::accent);
        g.drawRect (gridArea.getUnion (gutterArea).getUnion (headerArea), 2);
    }
}

void TrackerView::paintHeader (juce::Graphics& g)
{
    g.setGradientFill (SolColours::verticalShade (SolColours::raised, headerArea.toFloat()));
    g.fillRect (headerArea);

    juce::Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (headerArea.withLeft (gridArea.getX()));
    g.setFont (juce::FontOptions (11.0f));

    const auto columns = numColumnsShown();

    const auto* openClip = clip.getClip();
    const auto half = headerHeight / 2;

    for (int column = firstColumn; column < columns; ++column)
    {
        const auto x = cellBounds (0, column).getX();
        const auto top = headerArea.getY();
        const auto silent = openClip != nullptr && openClip->isColumnSilent (column);

        // Prima riga: il numero della colonna, M (muto) e S (solo)
        g.setColour (column == cursorColumn ? SolColours::accentLight : silent ? SolColours::textDim : SolColours::text);
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        g.drawText (juce::String (column + 1), x + 5, top, charWidth * 3, half, juce::Justification::centredLeft);

        for (auto solo : { false, true })
        {
            const auto& list = solo ? openClip->soloColumns : openClip->mutedColumns;
            const auto on = std::find (list.begin(), list.end(), column) != list.end();
            const auto box = columnButtonBounds (column, solo).toFloat();

            g.setColour (on ? (solo ? SolColours::text : SolColours::accent) : SolColours::raisedLight);
            g.fillRect (box);
            g.setColour (on ? (solo ? SolColours::text : SolColours::accentLight) : SolColours::outline);
            g.drawRect (box, 1.0f);
            g.setColour (on ? (solo ? SolColours::window : juce::Colours::white) : SolColours::text);
            g.setFont (juce::FontOptions (10.5f, juce::Font::bold));
            g.drawText (solo ? "S" : "M", box, juce::Justification::centred);
        }

        // Seconda riga: i nomi dei campi
        g.setFont (juce::FontOptions (11.0f));
        g.setColour (SolColours::textDim);
        g.drawText ("Note", x + 3, top + half, charWidth * 4, half, juce::Justification::centredLeft);
        g.drawText ("Vel", x + 3 + charWidth * 4, top + half, charWidth * 3 + 4, half, juce::Justification::centredLeft);
        g.drawText ("Dly", x + 3 + charWidth * 8, top + half, charWidth * 3, half, juce::Justification::centredLeft);
        g.setColour (fxColour.withAlpha (0.7f));
        g.drawText ("FX", x + 3 + charWidth * 11, top + half, charWidth * 3, half, juce::Justification::centredLeft);

        g.setColour (SolColours::outline);
        g.drawVerticalLine (x + columnWidth() - 1, (float) top, (float) headerArea.getBottom());
    }

    g.setColour (SolColours::outline);
    g.drawHorizontalLine (headerArea.getBottom() - 1, (float) headerArea.getX(), (float) headerArea.getRight());
}

void TrackerView::paintRows (juce::Graphics& g, const TrackerGrid::Layout& grid, int playRow)
{
    const auto perBeat = rowsPerBeat();
    const auto perBar = perBeat * Transport::beatsPerBar;
    const auto lastRow = std::min (grid.numRows, firstRow + visibleRows() + 1);
    const auto lastColumn = std::min (grid.numColumns, firstColumn + visibleColumns() + 1);
    const auto columnsRight = std::min (gridArea.getRight(), cellBounds (0, grid.numColumns).getX());

    juce::Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (gridArea.getUnion (gutterArea));

    for (int row = firstRow; row < lastRow; ++row)
    {
        const auto y = gridArea.getY() + (row - firstRow) * rowHeight;
        const juce::Rectangle<int> rowArea (gridArea.getX(), y, columnsRight - gridArea.getX(), rowHeight);
        const auto isBar = row % perBar == 0;
        const auto isBeat = row % perBeat == 0;

        // Battute e movimenti più chiari; la riga che suona e quella del cursore evidenziate
        if (isBar || isBeat)
        {
            g.setColour (isBar ? SolColours::raisedLight : SolColours::raised);
            g.fillRect (rowArea.withLeft (gutterArea.getX()));
        }

        if (row == cursorRow)
        {
            g.setColour (SolColours::raisedLight.brighter (0.15f).withAlpha (0.6f));
            g.fillRect (rowArea);
        }

        if (row == playRow)
        {
            g.setColour (SolColours::accent.withAlpha (0.28f));
            g.fillRect (rowArea.withLeft (gutterArea.getX()));
        }

        // Numero di riga: la battuta, poi battuta.movimento
        const auto bar = row / perBar + 1;
        const auto beat = (row % perBar) / perBeat + 1;
        g.setFont (font);

        if (isBar)
        {
            g.setColour (SolColours::accentLight);
            g.drawText (juce::String (bar), gutterArea.getX() + 4, y, gutterArea.getWidth() - 8, rowHeight, juce::Justification::centredLeft);
        }
        else if (isBeat)
        {
            g.setColour (SolColours::textDim);
            g.drawText (juce::String (bar) + "." + juce::String (beat), gutterArea.getX() + 4, y, gutterArea.getWidth() - 8, rowHeight,
                        juce::Justification::centredLeft);
        }

        const auto tempo = tempoInRow (row);
        const auto showTempoIn = tempo.beat >= 0.0 ? tempoColumn (grid, row) : -1;
        const auto tempoText = TrackerFx::text ('T', juce::roundToInt (tempo.bpm));

        for (int column = firstColumn; column < lastColumn; ++column)
            paintCell (g, grid.at (row, column), row, column, column == showTempoIn ? tempoText : juce::String());
    }

    // Le colonne che non suonano (muto, o un'altra in solo) si vedono spente
    if (const auto* openClip = clip.getClip(); openClip != nullptr && openClip->hasColumnMuteOrSolo())
    {
        g.setColour (SolColours::panel.withAlpha (0.65f));

        for (int column = firstColumn; column < lastColumn; ++column)
            if (openClip->isColumnSilent (column))
                g.fillRect (cellBounds (0, column).withY (gridArea.getY()).withHeight ((lastRow - firstRow) * rowHeight));
    }

    // Linee tra le colonne e accanto ai numeri di riga
    g.setColour (SolColours::outline);

    for (int column = firstColumn; column <= lastColumn; ++column)
    {
        const auto x = cellBounds (0, column).getX() - 1;

        if (x >= gridArea.getX() && x < gridArea.getRight())
            g.drawVerticalLine (x, (float) gridArea.getY(), (float) gridArea.getY() + (float) ((lastRow - firstRow) * rowHeight));
    }

    g.drawVerticalLine (gutterArea.getRight() - 1, (float) gutterArea.getY(), (float) gutterArea.getBottom());
}

void TrackerView::paintCell (juce::Graphics& g, const Cell& cell, int row, int column, const juce::String& tempoText)
{
    const auto isCursor = row == cursorRow && column == cursorColumn;

    if (isCursor)
    {
        const auto area = fieldBounds (row, column, cursorField);
        g.setColour (SolColours::accentDark);
        g.fillRect (area);

        if (isWriting())
        {
            g.setColour (SolColours::accentLight);
            g.drawRect (area, 1);
        }
    }

    juce::String noteText ("---"), velocityText ("..."), delayText (".."), fxText ("...");
    auto noteColour = emptyText, velocityColour = emptyText, delayColour = emptyText, fxTextColour = emptyText;

    if (cell.kind == Cell::Kind::note)
    {
        noteText = nameForNote != nullptr ? nameForNote (cell.pitch) : juce::String();

        if (noteText.isEmpty())
            noteText = TrackerGrid::noteName (cell.pitch);
        noteColour = SolColours::text;
        velocityText = juce::String (cell.velocity).paddedLeft (' ', 3);
        velocityColour = SolColours::forVelocity (cell.velocity).brighter (0.3f);

        if (cell.delay > 0)
        {
            delayText = juce::String (cell.delay).paddedLeft ('0', 2);
            delayColour = SolColours::textDim.brighter (0.4f);
        }

        if (TrackerFx::isNoteCommand (cell.fx))
        {
            fxText = TrackerFx::text (cell.fx, cell.fxValue);
            fxTextColour = fxColour;
        }
    }
    else if (cell.kind == Cell::Kind::off)
    {
        noteText = "OFF";
        noteColour = SolColours::accentLight;
    }

    if (tempoText.isNotEmpty())
    {
        fxText = tempoText;
        fxTextColour = fxColour;
    }

    g.setFont (font);

    const std::array<std::tuple<Field, const juce::String*, juce::Colour>, 4> fields {{
        { Field::note, &noteText, noteColour }, { Field::velocity, &velocityText, velocityColour }, { Field::delay, &delayText, delayColour },
        { Field::fx, &fxText, fxTextColour }
    }};

    for (const auto& [field, text, colour] : fields)
    {
        g.setColour (isCursor && field == cursorField ? SolColours::text : colour);
        g.drawText (*text, fieldBounds (row, column, field).reduced (2, 0), juce::Justification::centredLeft, false);
    }
}

void TrackerView::resized()
{
    auto area = getLocalBounds();

    auto toolbar = area.removeFromTop (toolbarHeight).reduced (0, 3);
    stepLabel.setBounds (toolbar.removeFromLeft (46));
    stepBox.setBounds (toolbar.removeFromLeft (72));
    toolbar.removeFromLeft (14);
    octaveLabel.setBounds (toolbar.removeFromLeft (50));
    octaveDownButton.setBounds (toolbar.removeFromLeft (24));
    octaveValue.setBounds (toolbar.removeFromLeft (24));
    octaveUpButton.setBounds (toolbar.removeFromLeft (24));
    toolbar.removeFromLeft (14);
    writeButton.setBounds (toolbar.removeFromLeft (68));
    toolbar.removeFromLeft (14);
    addColumnButton.setBounds (toolbar.removeFromLeft (82));
    toolbar.removeFromLeft (3);
    removeColumnButton.setBounds (toolbar.removeFromLeft (82));
    toolbar.removeFromLeft (14);
    fxListButton.setBounds (toolbar.removeFromLeft (70));
    toolbar.removeFromLeft (14);
    clipLabel.setBounds (toolbar);

    auto verticalStrip = area.removeFromRight (scrollBarSize);
    auto horizontalStrip = area.removeFromBottom (scrollBarSize);

    hintArea = area.removeFromBottom (hintHeight);
    headerArea = area.removeFromTop (headerHeight);
    gutterArea = area.removeFromLeft (gutterWidth);
    gridArea = area;

    verticalScroll.setBounds (verticalStrip.withTop (gridArea.getY()).withBottom (gridArea.getBottom()));
    horizontalScroll.setBounds (horizontalStrip.withTrimmedLeft (gutterWidth));

    clampScroll();
    updateScrollBars();
}

//==============================================================================
// Cursore e scorrimento

void TrackerView::clampScroll()
{
    const auto grid = currentLayout();
    firstRow = juce::jlimit (0, std::max (0, grid.numRows - visibleRows()), firstRow);
    firstColumn = juce::jlimit (0, std::max (0, grid.numColumns - visibleColumns()), firstColumn);
    cursorRow = juce::jlimit (0, std::max (0, grid.numRows - 1), cursorRow);
    cursorColumn = juce::jlimit (0, std::max (0, grid.numColumns - 1), cursorColumn);
}

void TrackerView::updateScrollBars()
{
    const auto grid = currentLayout();

    verticalScroll.setRangeLimits (0.0, (double) std::max (grid.numRows, visibleRows()), juce::dontSendNotification);
    verticalScroll.setCurrentRange ((double) firstRow, (double) visibleRows(), juce::dontSendNotification);
    horizontalScroll.setRangeLimits (0.0, (double) std::max (grid.numColumns, visibleColumns()), juce::dontSendNotification);
    horizontalScroll.setCurrentRange ((double) firstColumn, (double) visibleColumns(), juce::dontSendNotification);
}

void TrackerView::scrollBarMoved (juce::ScrollBar* scrollBar, double newRangeStart)
{
    if (scrollBar == &verticalScroll)
        firstRow = (int) std::round (newRangeStart);
    else
        firstColumn = (int) std::round (newRangeStart);

    clampScroll();
    repaint();
}

void TrackerView::scrollToCursor()
{
    const auto rows = visibleRows();

    if (cursorRow < firstRow)
        firstRow = cursorRow;
    else if (cursorRow >= firstRow + rows)
        firstRow = cursorRow - rows + 1;

    const auto columns = visibleColumns();

    if (cursorColumn < firstColumn)
        firstColumn = cursorColumn;
    else if (cursorColumn >= firstColumn + columns)
        firstColumn = cursorColumn - columns + 1;

    clampScroll();
    updateScrollBars();
    repaint();
}

void TrackerView::setCursor (int row, int column, Field field)
{
    if (row != cursorRow || column != cursorColumn || field != cursorField)
        entryActive = false;

    cursorRow = row;
    cursorColumn = column;
    cursorField = field;
    scrollToCursor();
}

void TrackerView::moveCursor (int rows, bool wrap)
{
    const auto numRows = currentLayout().numRows;
    auto row = cursorRow + rows;

    if (wrap && numRows > 0)
        row = ((row % numRows) + numRows) % numRows;
    else
        row = juce::jlimit (0, std::max (0, numRows - 1), row);

    setCursor (row, cursorColumn, cursorField);
}

// A destra e a sinistra: Nota, Vel, Ritardo, FX, poi la colonna accanto
void TrackerView::moveField (int steps)
{
    auto position = cursorColumn * numFields + (int) cursorField + steps;
    position = juce::jlimit (0, numColumnsShown() * numFields - 1, position);
    setCursor (cursorRow, position / numFields, (Field) (position % numFields));
}

void TrackerView::mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
{
    if (event.mods.isShiftDown() || std::abs (wheel.deltaX) > std::abs (wheel.deltaY))
        firstColumn -= (int) std::round ((! juce::exactlyEqual (wheel.deltaX, 0.0f) ? wheel.deltaX : wheel.deltaY) * 4.0f);
    else
        firstRow -= (int) std::round (wheel.deltaY * 12.0f);

    clampScroll();
    updateScrollBars();
    repaint();
}

void TrackerView::mouseDown (const juce::MouseEvent& event)
{
    if (! clip.isOpen())
        return;

    // M e S in testa alle colonne
    if (headerArea.contains (event.getPosition()) && event.x >= gridArea.getX())
    {
        const auto column = firstColumn + (event.x - gridArea.getX()) / columnWidth();

        for (auto solo : { false, true })
        {
            if (column < numColumnsShown() && columnButtonBounds (column, solo).contains (event.getPosition()))
            {
                clip.toggleColumn (column, solo, step);
                repaint();
                return;
            }
        }

        return;
    }

    if (! gridArea.contains (event.getPosition()))
        return;

    const auto row = firstRow + (event.y - gridArea.getY()) / rowHeight;
    const auto column = firstColumn + (event.x - gridArea.getX()) / columnWidth();
    const auto grid = currentLayout();

    if (row >= grid.numRows || column >= grid.numColumns)
        return;

    auto field = Field::note;

    for (auto candidate : { Field::velocity, Field::delay, Field::fx })
        if (event.x >= fieldBounds (row, column, candidate).getX())
            field = candidate;

    setCursor (row, column, field);

    if (event.mods.isPopupMenu())
        showCellMenu (row, column, field);
}

void TrackerView::timerCallback()
{
    const auto playhead = playheadInClip();
    const auto playRow = playhead >= 0.0 ? (int) std::floor (playhead / step + 1.0e-9) : -1;

    if (playRow == lastPaintedPlayRow)
        return;

    lastPaintedPlayRow = playRow;

    // Mentre suona la vista segue la riga che suona (non mentre scrivi)
    if (playRow >= 0 && ! isWriting())
    {
        const auto rows = visibleRows();

        if (playRow < firstRow || playRow >= firstRow + rows)
        {
            firstRow = playRow - rows / 4;
            clampScroll();
            updateScrollBars();
        }
    }

    repaint();
}

//==============================================================================
// Modifiche

void TrackerView::edit (const std::function<void (NoteList&, TrackerGrid::Position)>& change, int row, int column)
{
    if (! clip.isOpen() || ! editingEnabled)
        return;

    auto notes = clip.getNotes();
    change (notes, positionOf (row, column));
    clip.beginEdit();
    clip.setNotes (std::move (notes));

    clampScroll();
    updateScrollBars();
    repaint();
}

void TrackerView::writeNoteAtCursor (int pitch)
{
    edit ([pitch] (NoteList& notes, TrackerGrid::Position where) { TrackerGrid::writeNote (notes, where, pitch, defaultVelocity); },
          cursorRow, cursorColumn);
    previewBriefly (pitch);
    moveCursor (1, true);
}

// Vel (fino a 3 cifre) e Ritardo (fino a 2) si scrivono una cifra alla volta:
// "8" "0" fa 80. Un solo passo di annullamento per numero.
void TrackerView::typeDigit (int digit)
{
    const auto cell = currentLayout().at (cursorRow, cursorColumn);

    if (cell.kind != Cell::Kind::note || ! editingEnabled)
        return;

    const auto maxDigits = cursorField == Field::velocity ? 3 : 2;

    if (! entryActive)
    {
        entryActive = true;
        entryValue = 0;
        entryDigits = 0;
        clip.beginEdit();
    }

    entryValue = entryValue * 10 + digit;
    ++entryDigits;

    auto notes = clip.getNotes();

    if (cursorField == Field::velocity)
        TrackerGrid::setVelocity (notes, positionOf (cursorRow, cursorColumn), entryValue);
    else
        TrackerGrid::setDelay (notes, positionOf (cursorRow, cursorColumn), entryValue);

    clip.setNotes (std::move (notes));

    if (entryDigits >= maxDigits)
        entryActive = false;

    repaint();
}

void TrackerView::addColumn()
{
    if (const auto* openClip = clip.getClip())
    {
        chosenColumns[openClip->id] = std::min (maximumColumns, numColumnsShown() + 1);
        setCursor (cursorRow, numColumnsShown() - 1, Field::note);
    }
}

void TrackerView::removeColumn()
{
    const auto* openClip = clip.getClip();

    if (openClip == nullptr)
        return;

    const auto grid = currentLayout();
    const auto last = grid.numColumns - 1;

    for (auto column : grid.columnOfNote)
        if (column == last)
            return; // ci sono note: la colonna resta

    chosenColumns[openClip->id] = std::max (1, last);
    clampScroll();
    updateScrollBars();
    repaint();
}

void TrackerView::setWriting (bool shouldWrite)
{
    writing = shouldWrite;
    writeButton.setToggleState (writing, juce::dontSendNotification);
    entryActive = false;
    heldMidiNotes.clear();
    repaint();
}

void TrackerView::setStep (double newStep)
{
    // Il cursore resta sullo stesso momento del clip
    const auto cursorTime = cursorRow * step;
    const auto topTime = firstRow * step;
    step = newStep;
    cursorRow = (int) std::floor (cursorTime / step + 1.0e-9);
    firstRow = (int) std::floor (topTime / step + 1.0e-9);
    entryActive = false;

    clampScroll();
    scrollToCursor();
}

void TrackerView::midiNoteOn (int pitch, int velocity)
{
    if (! isWriting())
        return;

    // Prima nota di un accordo: nel cursore, che poi scende. Le altre nelle colonne accanto.
    if (heldMidiNotes.empty())
    {
        chordRow = cursorRow;
        chordColumn = cursorColumn;
        chordCount = 0;
    }

    heldMidiNotes.insert (pitch);
    const auto column = chordColumn + chordCount++;

    if (column >= maximumColumns)
        return;

    edit ([pitch, velocity] (NoteList& notes, TrackerGrid::Position where) { TrackerGrid::writeNote (notes, where, pitch, velocity); },
          chordRow, column);

    if (chordCount == 1)
        moveCursor (1, true);
}

void TrackerView::midiNoteOff (int pitch)
{
    heldMidiNotes.erase (pitch);
}

bool TrackerView::keyPressed (const juce::KeyPress& key)
{
    using juce::KeyPress;
    const auto mods = key.getModifiers();

    if (! clip.isOpen())
        return false;

    if (key == KeyPress (KeyPress::escapeKey) && editingEnabled)
    {
        setWriting (! writing);
        return true;
    }

    // Movimenti del cursore
    if (! mods.isAnyModifierKeyDown())
    {
        const auto rowsPerBar = rowsPerBeat() * Transport::beatsPerBar;

        if (key.isKeyCode (KeyPress::upKey))       { moveCursor (-1);                                return true; }
        if (key.isKeyCode (KeyPress::downKey))     { moveCursor (1);                                 return true; }
        if (key.isKeyCode (KeyPress::leftKey))     { moveField (-1);                                 return true; }
        if (key.isKeyCode (KeyPress::rightKey))    { moveField (1);                                  return true; }
        if (key.isKeyCode (KeyPress::pageUpKey))   { moveCursor (-rowsPerBar);                       return true; }
        if (key.isKeyCode (KeyPress::pageDownKey)) { moveCursor (rowsPerBar);                        return true; }
        if (key.isKeyCode (KeyPress::homeKey))     { setCursor (0, cursorColumn, cursorField);       return true; }
        if (key.isKeyCode (KeyPress::endKey))      { setCursor (1 << 20, cursorColumn, cursorField); return true; }
    }

    if (! isWriting() || mods.isCommandDown() || mods.isAltDown())
        return false;

    if ((key.isKeyCode (KeyPress::deleteKey) || key.isKeyCode (KeyPress::backspaceKey)) && cursorField == Field::fx)
    {
        clearFxAtCursor();
        moveCursor (1, true);
        return true;
    }

    if (key.isKeyCode (KeyPress::deleteKey) || key.isKeyCode (KeyPress::backspaceKey))
    {
        edit ([] (NoteList& notes, TrackerGrid::Position where) { TrackerGrid::clear (notes, where); }, cursorRow, cursorColumn);
        moveCursor (1, true);
        return true;
    }

    const auto character = juce::CharacterFunctions::toLowerCase ((juce::juce_wchar) key.getKeyCode());

    if (cursorField == Field::note)
    {
        if (character == 'a')
        {
            edit ([] (NoteList& notes, TrackerGrid::Position where) { TrackerGrid::writeOff (notes, where); }, cursorRow, cursorColumn);
            moveCursor (1, true);
            return true;
        }

        if (const auto semitone = semitoneForKey (character); semitone >= 0)
        {
            writeNoteAtCursor (juce::jlimit (0, 127, (octave + 1) * 12 + semitone));
            return true;
        }
    }
    else if (cursorField == Field::fx)
    {
        // Una lettera sceglie il comando (con il suo valore di partenza), poi le cifre scrivono il valore
        const auto typed = key.getTextCharacter();

        if (TrackerFx::normalise (typed) != 0 || juce::CharacterFunctions::toUpperCase (typed) == 'T')
        {
            setFxAtCursor (juce::CharacterFunctions::toUpperCase (typed));
            return true;
        }

        if (typed >= '0' && typed <= '9')
        {
            typeFxDigit ((int) (typed - '0'));
            return true;
        }
    }
    else if (character >= '0' && character <= '9')
    {
        typeDigit ((int) (character - '0'));
        return true;
    }

    return false;
}

//==============================================================================
// La colonna FX

double TrackerView::timelineBeatOfRow (int row) const
{
    const auto* openClip = clip.getClip();

    if (openClip == nullptr || openClip->loopLength <= 0.0)
        return -1.0;

    const auto beat = openClip->start + wrapIntoLoop (row * step - openClip->offset, openClip->loopLength);
    return beat < openClip->end() - 1.0e-9 ? beat : -1.0;
}

TrackerView::RowTempo TrackerView::tempoInRow (int row) const
{
    const auto from = timelineBeatOfRow (row);

    if (from < 0.0)
        return {};

    const auto& points = transport.getTempoMap()->getPoints();

    // Il primo punto è il tempo d'inizio del brano: non è un cambio
    for (size_t i = 1; i < points.size(); ++i)
        if (points[i].beat >= from - 1.0e-6 && points[i].beat < from + step - 1.0e-6)
            return { points[i].beat, points[i].bpm, points[i].ramp };

    return {};
}

int TrackerView::tempoColumn (const TrackerGrid::Layout& grid, int row) const
{
    for (int column = 0; column < grid.numColumns; ++column)
        if (! TrackerFx::isNoteCommand (grid.at (row, column).fx))
            return column;

    return -1;
}

void TrackerView::setFxAtCursor (juce::juce_wchar command)
{
    entryActive = false;

    if (! editingEnabled || ! clip.isOpen())
        return;

    if (command == 'T')
    {
        const auto beat = timelineBeatOfRow (cursorRow);

        if (beat < 0.0 || onSetTempo == nullptr)
            return;

        // Sulla riga c'è già un cambio: lo stesso, se no uno nuovo al tempo che c'è lì
        const auto existing = tempoInRow (cursorRow);
        onSetTempo (existing.beat >= 0.0 ? existing.beat : beat, std::round (transport.tempoAt (beat)), true);
        entryActive = true;
        entryValue = 0;
        entryDigits = 0;
        repaint();
        return;
    }

    if (currentLayout().at (cursorRow, cursorColumn).kind != Cell::Kind::note)
        return; // i comandi delle note vanno su una nota (la riga sotto lo dice)

    edit ([command] (NoteList& notes, TrackerGrid::Position where)
          { TrackerGrid::setFx (notes, where, (char) command, TrackerFx::defaultValue (command)); },
          cursorRow, cursorColumn);

    // Le cifre scritte subito dopo cambiano il valore
    entryActive = true;
    entryValue = 0;
    entryDigits = 0;
}

void TrackerView::typeFxDigit (int digit)
{
    if (! editingEnabled || ! clip.isOpen())
        return;

    const auto grid = currentLayout();
    const auto& cell = grid.at (cursorRow, cursorColumn);
    const auto tempo = tempoInRow (cursorRow);
    const auto isTempo = ! TrackerFx::isNoteCommand (cell.fx) && tempo.beat >= 0.0 && tempoColumn (grid, cursorRow) == cursorColumn;

    if (! isTempo && ! TrackerFx::isNoteCommand (cell.fx))
        return;

    const auto firstDigit = ! entryActive || entryDigits == 0;

    if (! entryActive)
    {
        entryActive = true;
        entryValue = 0;
        entryDigits = 0;
    }

    entryValue = entryValue * 10 + digit;
    ++entryDigits;

    if (isTempo)
    {
        if (onSetTempo != nullptr)
            onSetTempo (tempo.beat, juce::jlimit (TempoMap::minimumBpm, TempoMap::maximumBpm, (double) entryValue), firstDigit);
    }
    else
    {
        if (firstDigit)
            clip.beginEdit();

        auto notes = clip.getNotes();
        TrackerGrid::setFx (notes, positionOf (cursorRow, cursorColumn), cell.fx, entryValue);
        clip.setNotes (std::move (notes));
    }

    if (entryDigits >= (isTempo ? 3 : 2))
        entryActive = false;

    repaint();
}

void TrackerView::clearFxAtCursor()
{
    entryActive = false;
    const auto grid = currentLayout();
    const auto& cell = grid.at (cursorRow, cursorColumn);

    if (TrackerFx::isNoteCommand (cell.fx))
    {
        edit ([] (NoteList& notes, TrackerGrid::Position where) { TrackerGrid::setFx (notes, where, 0, 0); }, cursorRow, cursorColumn);
        return;
    }

    if (const auto tempo = tempoInRow (cursorRow); tempo.beat >= 0.0 && tempoColumn (grid, cursorRow) == cursorColumn && onRemoveTempo != nullptr)
    {
        onRemoveTempo (tempo.beat);
        repaint();
    }
}

void TrackerView::showCellMenu (int row, int column, Field field)
{
    const auto grid = currentLayout();
    const auto& cell = grid.at (row, column);
    const auto onNote = cell.kind == Cell::Kind::note && editingEnabled;
    const auto tempo = tempoInRow (row);
    const auto hasTempo = tempo.beat >= 0.0 && tempoColumn (grid, row) == column;
    juce::PopupMenu menu;
    juce::Component::SafePointer<TrackerView> safeThis (this);

    menu.addSectionHeader (onNote ? "FX: choose a command" : "FX: write a note first (T works anywhere)");

    for (auto command : TrackerFx::noteCommands())
    {
        // I gruppi come nella lista FX: le note, i colpi, l'altezza
        for (const auto& group : TrackerFx::groups())
            if (group.commands[0] == command && group.commands != TrackerFx::groups().front().commands)
                menu.addSectionHeader (group.title);

        const auto value = cell.fx == command ? cell.fxValue : TrackerFx::defaultValue (command);
        menu.addItem (TrackerFx::nameOf (command) + "    " + TrackerFx::text (command, value), onNote, cell.fx == command,
                      [safeThis, command]
                      {
                          if (safeThis != nullptr)
                          {
                              safeThis->setCursor (safeThis->cursorRow, safeThis->cursorColumn, Field::fx);
                              safeThis->setFxAtCursor (command);
                          }
                      });
    }

    const auto rowBeat = timelineBeatOfRow (row);
    menu.addSectionHeader (TrackerFx::groups().back().title);
    menu.addItem (TrackerFx::nameOf ('T') + "    " + TrackerFx::text ('T', juce::roundToInt (hasTempo ? tempo.bpm : transport.tempoAt (std::max (0.0, rowBeat)))),
                  editingEnabled && rowBeat >= 0.0, hasTempo,
                  [safeThis]
                  {
                      if (safeThis != nullptr)
                      {
                          safeThis->setCursor (safeThis->cursorRow, safeThis->cursorColumn, Field::fx);
                          safeThis->setFxAtCursor ('T');
                      }
                  });

    menu.addItem ("Clear FX", editingEnabled && (TrackerFx::isNoteCommand (cell.fx) || hasTempo), false,
                  [safeThis]
                  {
                      if (safeThis != nullptr)
                      {
                          safeThis->setCursor (safeThis->cursorRow, safeThis->cursorColumn, Field::fx);
                          safeThis->clearFxAtCursor();
                      }
                  });

    menu.addItem ("FX list...", true, false, [safeThis]
    {
        if (safeThis != nullptr)
            safeThis->showFxList (safeThis->fieldBounds (safeThis->cursorRow, safeThis->cursorColumn, Field::fx)
                                      .translated (safeThis->getScreenX(), safeThis->getScreenY()));
    });

    menu.addSeparator();
    menu.addItem ("Write OFF here", editingEnabled, false, [safeThis]
    {
        if (safeThis != nullptr)
            safeThis->edit ([] (NoteList& notes, TrackerGrid::Position where) { TrackerGrid::writeOff (notes, where); },
                            safeThis->cursorRow, safeThis->cursorColumn);
    });
    menu.addItem ("Clear the cell", editingEnabled && cell.kind != Cell::Kind::empty, false, [safeThis]
    {
        if (safeThis != nullptr)
            safeThis->edit ([] (NoteList& notes, TrackerGrid::Position where) { TrackerGrid::clear (notes, where); },
                            safeThis->cursorRow, safeThis->cursorColumn);
    });

    juce::ignoreUnused (field);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());
}

namespace
{
    // La lista FX: tutti i comandi a gruppi, con la lettera, il nome, un esempio e due parole. Un clic su una riga
    // la sceglie (e la lista si chiude)
    class FxList final : public juce::Component
    {
    public:
        explicit FxList (std::function<void (juce::juce_wchar)> chosen) : onChoose (std::move (chosen))
        {
            for (const auto& group : TrackerFx::groups())
            {
                rows.push_back ({ 0, group.title });

                for (auto command : group.commands)
                    rows.push_back ({ command, {} });
            }

            setSize (560, headerHeight + (int) rows.size() * rowHeight + 4);
        }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (SolColours::raised);
            g.setColour (SolColours::textDim);
            g.setFont (juce::FontOptions (12.0f));
            g.drawText ("FX commands: click one to write it in the cell under the cursor", 10, 0, getWidth() - 20, headerHeight,
                        juce::Justification::centredLeft);

            const juce::FontOptions mono (juce::Font::getDefaultMonospacedFontName(), 12.5f, juce::Font::plain);

            for (size_t i = 0; i < rows.size(); ++i)
            {
                const auto area = rowArea ((int) i);
                const auto [command, title] = rows[i];

                if (command == 0)
                {
                    g.setColour (SolColours::panel);
                    g.fillRect (area);
                    g.setColour (SolColours::accentLight);
                    g.setFont (juce::FontOptions (11.5f, juce::Font::bold));
                    g.drawText (title, area.reduced (10, 0), juce::Justification::centredLeft);
                    continue;
                }

                if ((int) i == hovered)
                {
                    g.setColour (SolColours::raisedLight);
                    g.fillRect (area);
                }

                auto text = area.reduced (10, 0);
                g.setFont (mono);
                g.setColour (fxColour);
                g.drawText (juce::String::charToString (command), text.removeFromLeft (22), juce::Justification::centredLeft);
                g.setFont (juce::FontOptions (12.5f));
                g.setColour (SolColours::text);
                g.drawText (TrackerFx::nameOf (command), text.removeFromLeft (190), juce::Justification::centredLeft);
                g.setFont (mono);
                g.setColour (SolColours::textDim);
                g.drawText (TrackerFx::text (command, TrackerFx::defaultValue (command)), text.removeFromLeft (50), juce::Justification::centredLeft);
                g.setFont (juce::FontOptions (12.0f));
                g.drawText (TrackerFx::shortHelp (command), text, juce::Justification::centredLeft, true);
            }
        }

        void mouseMove (const juce::MouseEvent& event) override { setHovered (rowAt (event.y)); }
        void mouseExit (const juce::MouseEvent&) override       { setHovered (-1); }

        void mouseUp (const juce::MouseEvent& event) override
        {
            const auto index = rowAt (event.y);

            if (index < 0 || rows[(size_t) index].first == 0)
                return;

            const auto command = rows[(size_t) index].first;
            auto chosen = onChoose;

            if (auto* box = findParentComponentOfClass<juce::CallOutBox>())
                box->dismiss();

            if (chosen != nullptr)
                chosen (command);
        }

    private:
        static constexpr int headerHeight = 26, rowHeight = 19;

        juce::Rectangle<int> rowArea (int index) const { return { 0, headerHeight + index * rowHeight, getWidth(), rowHeight }; }
        int rowAt (int y) const
        {
            const auto index = (y - headerHeight) / rowHeight;
            return y >= headerHeight && index < (int) rows.size() ? index : -1;
        }

        void setHovered (int index)
        {
            if (index >= 0 && rows[(size_t) index].first == 0)
                index = -1;

            if (index != hovered)
            {
                hovered = index;
                repaint();
            }
        }

        std::function<void (juce::juce_wchar)> onChoose;
        std::vector<std::pair<juce::juce_wchar, juce::String>> rows; // 0 = il titolo di un gruppo
        int hovered = -1;
    };
}

void TrackerView::showFxList (juce::Rectangle<int> screenArea)
{
    juce::Component::SafePointer<TrackerView> safeThis (this);
    auto list = std::make_unique<FxList> ([safeThis] (juce::juce_wchar command)
    {
        if (safeThis == nullptr)
            return;

        safeThis->setCursor (safeThis->cursorRow, safeThis->cursorColumn, Field::fx);
        safeThis->setFxAtCursor (command);
        safeThis->repaint();
    });

    juce::CallOutBox::launchAsynchronously (std::move (list), screenArea, nullptr);
}

void TrackerView::paintHint (juce::Graphics& g, const TrackerGrid::Layout& grid)
{
    g.setColour (SolColours::raised);
    g.fillRect (hintArea);
    g.setColour (SolColours::outline);
    g.drawHorizontalLine (hintArea.getY(), (float) hintArea.getX(), (float) hintArea.getRight());

    if (grid.numRows == 0)
        return;

    const auto& cell = grid.at (cursorRow, cursorColumn);
    const auto tempo = tempoInRow (cursorRow);
    const auto what = cell.kind == Cell::Kind::note ? (nameForNote != nullptr && nameForNote (cell.pitch).isNotEmpty() ? nameForNote (cell.pitch)
                                                                                                                         : TrackerGrid::noteName (cell.pitch))
                                                    : juce::String ("the note");
    juce::String code, text;

    if (TrackerFx::isNoteCommand (cell.fx))
    {
        code = TrackerFx::text (cell.fx, cell.fxValue);
        text = TrackerFx::describe (cell.fx, cell.fxValue, what);
    }
    else if (tempo.beat >= 0.0 && tempoColumn (grid, cursorRow) == cursorColumn)
    {
        code = TrackerFx::text ('T', juce::roundToInt (tempo.bpm));
        text = tempo.ramp ? "Tempo: the song reaches " + juce::String (juce::roundToInt (tempo.bpm)) + " BPM here, slowly (a ramp in the TEMPO lane)"
                          : TrackerFx::describe ('T', juce::roundToInt (tempo.bpm), what);
    }
    else if (cursorField == Field::fx)
    {
        text = cell.kind == Cell::Kind::note ? "FX: right-click or FX list for the commands, or type a letter and two numbers"
                                             : "FX: write a note first; T (song tempo) works on any row";
    }

    auto area = hintArea.reduced (8, 0);
    g.setFont (font);

    if (code.isNotEmpty())
    {
        g.setColour (fxColour);
        g.drawText (code, area.removeFromLeft (charWidth * 5), juce::Justification::centredLeft, false);
    }

    g.setColour (SolColours::textDim);
    g.setFont (juce::FontOptions (12.0f));
    g.drawText (text, area, juce::Justification::centredLeft, true);
}

void TrackerView::previewBriefly (int pitch)
{
    if (onPreviewNote == nullptr)
        return;

    onPreviewNote (pitch, true);

    juce::Timer::callAfterDelay (200, [safeThis = juce::Component::SafePointer<TrackerView> (this), pitch]
    {
        if (safeThis != nullptr && safeThis->onPreviewNote != nullptr)
            safeThis->onPreviewNote (pitch, false);
    });
}
