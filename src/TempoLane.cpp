#include "TempoLane.h"
#include "SolColours.h"
#include "TimelineRuler.h"

namespace
{
    constexpr float pointGrab = 6.0f; // quanti pixel intorno a un punto lo prendono
    constexpr float lineGrab = 5.0f;  // e intorno alla linea
    constexpr float margin = 7.0f;    // sopra e sotto la linea non tocca i bordi

    // "128", "127.5"
    juce::String bpmText (double bpm)
    {
        const auto rounded = std::round (bpm * 10.0) / 10.0;
        return juce::String (rounded, std::abs (rounded - std::round (rounded)) < 0.05 ? 0 : 1);
    }

    // "bar 9", "bar 9.3" (la battuta e il battito)
    juce::String barText (double beat)
    {
        const auto bar = (int) std::floor (beat / Transport::beatsPerBar + 1.0e-9) + 1;
        const auto beatInBar = (int) std::floor (beat - (bar - 1) * Transport::beatsPerBar + 1.0e-9) + 1;
        return "bar " + juce::String (bar) + (beatInBar > 1 ? "." + juce::String (beatInBar) : juce::String());
    }
}

TempoLane::TempoLane (AudioEngine& engineToUse, const TimelineView& viewToFollow, int headerWidthToUse)
    : engine (engineToUse), view (viewToFollow), headerWidth (headerWidthToUse)
{
}

//==============================================================================
// Dove stanno le cose

juce::Range<double> TempoLane::range() const
{
    if (dragging.point >= 0 || dragging.segment >= 0)
        return dragRange;

    auto low = TempoMap::maximumBpm, high = TempoMap::minimumBpm;

    for (const auto& point : points())
    {
        low = std::min (low, point.bpm);
        high = std::max (high, point.bpm);
    }

    // Almeno 30 BPM di altezza, con un po' d'aria, a numeri tondi
    const auto span = std::max (30.0, high - low + 16.0);
    const auto bottom = std::max (TempoMap::minimumBpm, std::floor (((low + high) / 2.0 - span / 2.0) / 5.0) * 5.0);
    return { bottom, std::min (TempoMap::maximumBpm, bottom + std::ceil (span / 5.0) * 5.0) };
}

float TempoLane::xForBeat (double beat) const
{
    return (float) headerWidth + view.beatToX (beat);
}

double TempoLane::beatAtX (float x) const
{
    return view.xToBeat (x - (float) headerWidth);
}

float TempoLane::yForBpm (double bpm) const
{
    const auto shown = range();
    const auto top = margin, bottom = (float) getHeight() - 1.0f - margin;
    return bottom - (float) ((bpm - shown.getStart()) / std::max (1.0, shown.getLength())) * (bottom - top);
}

double TempoLane::bpmAtY (float y) const
{
    const auto shown = range();
    const auto top = margin, bottom = (float) getHeight() - 1.0f - margin;
    return shown.getStart() + (double) ((bottom - y) / std::max (1.0f, bottom - top)) * shown.getLength();
}

TempoLane::Hit TempoLane::hitAt (juce::Point<float> position) const
{
    if (position.x < (float) headerWidth)
        return {};

    const auto list = points();

    for (int i = (int) list.size() - 1; i >= 0; --i)
        if (position.getDistanceFrom ({ xForBeat (list[(size_t) i].beat), yForBpm (list[(size_t) i].bpm) }) <= pointGrab)
            return { i, -1 };

    // La linea: dopo un punto fino al seguente (piatta, o dritta fino a lui con la rampa)
    for (int i = 0; i < (int) list.size(); ++i)
    {
        const auto from = xForBeat (list[(size_t) i].beat);
        const auto to = i + 1 < (int) list.size() ? xForBeat (list[(size_t) i + 1].beat) : (float) getWidth();

        if (position.x < from || position.x > to)
            continue;

        auto y = yForBpm (list[(size_t) i].bpm);

        if (i + 1 < (int) list.size() && list[(size_t) i + 1].ramp && to > from)
            y += (yForBpm (list[(size_t) i + 1].bpm) - y) * (position.x - from) / (to - from);

        if (std::abs (position.y - y) <= lineGrab)
            return { -1, i };
    }

    return {};
}

//==============================================================================
// Cambiare la linea

void TempoLane::remember()
{
    undoStack.push_back (*engine.transport.getTempoMap());
    redoStack.clear();

    if (undoStack.size() > 100)
        undoStack.erase (undoStack.begin());
}

void TempoLane::apply (std::vector<Point> newPoints, bool rememberIt)
{
    TempoMap next (std::move (newPoints));

    if (next == *engine.transport.getTempoMap())
        return;

    if (rememberIt)
        remember();

    engine.transport.setTempoMap (std::move (next));

    if (onTempoChanged != nullptr)
        onTempoChanged();

    repaint();
}

void TempoLane::undo()
{
    if (undoStack.empty())
        return;

    redoStack.push_back (*engine.transport.getTempoMap());
    engine.transport.setTempoMap (undoStack.back());
    undoStack.pop_back();

    if (onTempoChanged != nullptr)
        onTempoChanged();

    repaint();
}

void TempoLane::redo()
{
    if (redoStack.empty())
        return;

    undoStack.push_back (*engine.transport.getTempoMap());
    engine.transport.setTempoMap (redoStack.back());
    redoStack.pop_back();

    if (onTempoChanged != nullptr)
        onTempoChanged();

    repaint();
}

void TempoLane::show()
{
    engine.tempoLaneVisible = true;

    if (onLayoutChanged != nullptr)
        onLayoutChanged();
}

void TempoLane::hide()
{
    engine.tempoLaneVisible = false;
    hovered = dragging = {};

    if (onLayoutChanged != nullptr)
        onLayoutChanged();
}

void TempoLane::addChangeAt (double beat)
{
    auto list = points();
    list.push_back ({ std::max (0.0, beat), engine.transport.tempoAt (beat), true });
    apply (std::move (list), true);
}

void TempoLane::setChange (double beat, double bpm, bool rememberIt)
{
    auto list = points();
    beat = std::max (0.0, beat);

    for (auto& point : list)
    {
        if (std::abs (point.beat - beat) < 1.0e-6)
        {
            point.bpm = bpm;
            apply (std::move (list), rememberIt);
            return;
        }
    }

    list.push_back ({ beat, bpm, false });
    apply (std::move (list), rememberIt);
}

void TempoLane::setPoints (std::vector<TempoMap::Point> newPoints)
{
    show();
    apply (std::move (newPoints), true);
}

void TempoLane::removeChangeAt (double beat)
{
    auto list = points();

    for (size_t i = 1; i < list.size(); ++i)
    {
        if (std::abs (list[i].beat - beat) < 1.0e-6)
        {
            list.erase (list.begin() + (long) i);
            apply (std::move (list), true);
            return;
        }
    }
}

void TempoLane::setRamp (int index, bool ramp)
{
    auto list = points();

    if (index > 0 && index < (int) list.size())
    {
        list[(size_t) index].ramp = ramp;
        apply (std::move (list), true);
    }
}

void TempoLane::removePoint (int index)
{
    auto list = points();

    if (index > 0 && index < (int) list.size())
    {
        list.erase (list.begin() + index);
        apply (std::move (list), true);
    }
}

void TempoLane::askTempo (int index)
{
    const auto list = points();

    if (! juce::isPositiveAndBelow (index, (int) list.size()))
        return;

    const auto where = index == 0 ? juce::String ("at the start of the song") : "from " + barText (list[(size_t) index].beat);
    tempoWindow = std::make_unique<juce::AlertWindow> ("Tempo", "The tempo " + where + ", from 20 to 300 BPM:", juce::MessageBoxIconType::NoIcon, this);
    tempoWindow->addTextEditor ("bpm", bpmText (list[(size_t) index].bpm), "BPM");
    tempoWindow->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    tempoWindow->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    tempoWindow->enterModalState (true, juce::ModalCallbackFunction::create ([this, index] (int result)
    {
        const auto text = tempoWindow != nullptr ? tempoWindow->getTextEditorContents ("bpm") : juce::String();
        tempoWindow.reset();
        const auto bpm = text.retainCharacters ("0123456789.,").replaceCharacter (',', '.').getDoubleValue();
        auto now = points();

        if (result == 1 && bpm > 0.0 && juce::isPositiveAndBelow (index, (int) now.size()))
        {
            now[(size_t) index].bpm = bpm;
            apply (std::move (now), true);
        }
    }));
}

//==============================================================================
// Menu

void TempoLane::showPointMenu (int index)
{
    const auto list = points();

    if (! juce::isPositiveAndBelow (index, (int) list.size()))
        return;

    const auto& point = list[(size_t) index];
    const auto canChange = editable();
    juce::PopupMenu menu;
    menu.addSectionHeader (index == 0 ? "The tempo at the start: " + bpmText (point.bpm) + " BPM"
                                      : "Tempo change at " + barText (point.beat) + ": " + bpmText (point.bpm) + " BPM");
    menu.addItem ("Type the tempo...", canChange, false, [this, index] { askTempo (index); });

    if (index > 0)
    {
        menu.addItem ("Reach it gradually (from the point before)", canChange, point.ramp, [this, index] { setRamp (index, true); });
        menu.addItem ("Jump to this tempo (a step)", canChange, ! point.ramp, [this, index] { setRamp (index, false); });
        menu.addItem ("Remove this tempo change", canChange, false, [this, index] { removePoint (index); });
    }

    menu.addSeparator();
    menu.addItem ("Undo", canChange && ! undoStack.empty(), false, [this] { undo(); });
    menu.addItem ("Redo", canChange && ! redoStack.empty(), false, [this] { redo(); });
    menu.addItem ("Hide the tempo lane", [this] { hide(); });
    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

void TempoLane::showLaneMenu (double beat, double bpm)
{
    const auto canChange = editable();
    const auto constant = engine.transport.getTempoMap()->isConstant();
    juce::PopupMenu menu;
    menu.addSectionHeader ("Tempo at " + barText (std::max (0.0, beat)) + ": " + bpmText (engine.transport.tempoAt (beat)) + " BPM");
    menu.addItem ("Add a tempo change here (" + bpmText (std::round (bpm)) + " BPM)", canChange && beat > 0.0, false, [this, beat, bpm]
    {
        auto list = points();
        list.push_back ({ beat, std::round (bpm), true });
        apply (std::move (list), true);
    });
    menu.addItem ("Remove all tempo changes (keep " + bpmText (points().front().bpm) + " BPM)", canChange && ! constant, false, [this]
    {
        apply ({ points().front() }, true);
    });
    menu.addSeparator();
    menu.addItem ("Undo", canChange && ! undoStack.empty(), false, [this] { undo(); });
    menu.addItem ("Redo", canChange && ! redoStack.empty(), false, [this] { redo(); });
    menu.addItem ("Hide the tempo lane", [this] { hide(); });
    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

//==============================================================================
// Mouse

void TempoLane::mouseMove (const juce::MouseEvent& event)
{
    if (event.y <= 4)
    {
        setMouseCursor (juce::MouseCursor::UpDownResizeCursor); // il bordo in alto: l'altezza della corsia
        return;
    }

    const auto hit = hitAt (event.position);

    if (hit.point != hovered.point || hit.segment != hovered.segment)
    {
        hovered = hit;
        repaint();
    }

    setMouseCursor (hit.point >= 0 ? juce::MouseCursor::DraggingHandCursor
                    : hit.segment >= 0 ? juce::MouseCursor::UpDownResizeCursor
                    : juce::MouseCursor::NormalCursor);
}

void TempoLane::mouseExit (const juce::MouseEvent&)
{
    hovered = {};
    repaint();
}

void TempoLane::mouseDown (const juce::MouseEvent& event)
{
    // Il bordo in alto si tira (la corsia sta in fondo): in su più alta
    if (event.y <= 4 && ! event.mods.isPopupMenu())
    {
        resizing = true;
        resizeStart = getHeight();
        return;
    }

    const auto hit = hitAt (event.position);
    const auto beat = beatAtX (event.position.x);

    if (event.mods.isPopupMenu())
    {
        if (hit.point >= 0)
            showPointMenu (hit.point);
        else if (event.position.x >= (float) headerWidth)
            showLaneMenu (beat, bpmAtY (event.position.y));

        return;
    }

    if (! editable() || event.position.x < (float) headerWidth)
        return;

    dragBefore = points();
    dragRange = range();
    dragMoved = false;

    if (hit.point >= 0 || hit.segment >= 0)
    {
        dragging = hit;
        return;
    }

    // Un clic sulla corsia vuota: un cambio di tempo lì, che si può subito trascinare. Ci si arriva piano piano dal
    // punto prima (la rampa, come le altre automazioni); il salto è nel tasto destro
    if (beat <= 0.0)
        return;

    auto list = dragBefore;
    const Point added { event.mods.isShiftDown() ? std::round (beat * 4.0) / 4.0 : beat, std::round (bpmAtY (event.position.y)), true };
    list.push_back (added);
    apply (list, false);

    const auto now = points();

    for (int i = 0; i < (int) now.size(); ++i)
        if (std::abs (now[(size_t) i].beat - added.beat) < 1.0e-6)
            dragging = { i, -1 };

    dragMoved = true;
}

void TempoLane::mouseDrag (const juce::MouseEvent& event)
{
    if (resizing)
    {
        engine.tempoLaneHeight = juce::jlimit (minimumHeight, maximumHeight, resizeStart - event.getDistanceFromDragStartY());

        if (onLayoutChanged != nullptr)
            onLayoutChanged();

        return;
    }

    if (dragging.point < 0 && dragging.segment < 0)
        return;

    if (! dragMoved && event.getDistanceFromDragStart() < 3)
        return;

    dragMoved = true;
    auto list = dragBefore;

    if (dragging.point >= 0 && dragging.point < (int) list.size())
    {
        // Su e giù i BPM (interi), di lato il battito: mai oltre i vicini; il primo resta all'inizio
        auto& point = list[(size_t) dragging.point];
        point.bpm = juce::jlimit (TempoMap::minimumBpm, TempoMap::maximumBpm, std::round (bpmAtY (event.position.y)));

        if (dragging.point > 0)
        {
            auto beat = beatAtX (event.position.x);

            if (event.mods.isShiftDown())
                beat = std::round (beat * 4.0) / 4.0;

            const auto before = list[(size_t) dragging.point - 1].beat + 1.0 / 16.0;
            const auto after = dragging.point + 1 < (int) list.size() ? list[(size_t) dragging.point + 1].beat - 1.0 / 16.0 : 1.0e9;
            point.beat = juce::jlimit (before, std::max (before, after), beat);
        }
    }
    else if (dragging.segment >= 0 && dragging.segment < (int) list.size())
    {
        // La linea fra due punti: quel tratto sale o scende tutto (con la rampa, anche il punto d'arrivo)
        const auto delta = std::round (bpmAtY (event.position.y) - bpmAtY ((float) event.getMouseDownY()));
        const auto i = (size_t) dragging.segment;
        list[i].bpm += delta;

        if (i + 1 < list.size() && list[i + 1].ramp)
            list[i + 1].bpm += delta;
    }

    apply (std::move (list), false);
}

void TempoLane::mouseUp (const juce::MouseEvent& event)
{
    if (resizing)
    {
        resizing = false;
        return;
    }

    if (dragging.point < 0 && dragging.segment < 0)
        return;

    // Un clic sulla linea senza trascinare: un cambio di tempo lì, al tempo che c'è
    if (dragging.segment >= 0 && ! dragMoved)
    {
        dragging = {};
        auto beat = beatAtX ((float) event.getMouseDownX());

        if (event.mods.isShiftDown())
            beat = std::round (beat * 4.0) / 4.0;

        if (beat > 0.0)
            addChangeAt (beat);

        return;
    }

    // Un passo di Annulla per tutto il trascinamento
    if (TempoMap (dragBefore) != *engine.transport.getTempoMap())
    {
        undoStack.push_back (TempoMap (dragBefore));
        redoStack.clear();
    }

    dragging = {};
    repaint();
}

void TempoLane::mouseDoubleClick (const juce::MouseEvent& event)
{
    const auto hit = hitAt (event.position);

    // Il doppio clic toglie il punto (il primo è il tempo dell'inizio: lì si scrive il numero)
    if (hit.point == 0 && editable())
        askTempo (0);
    else if (hit.point > 0 && editable())
        removePoint (hit.point);
}

juce::String TempoLane::getTooltip()
{
    const auto list = points();

    if (juce::isPositiveAndBelow (hovered.point, (int) list.size()))
    {
        const auto& point = list[(size_t) hovered.point];
        return (hovered.point == 0 ? "The start: " : barText (point.beat).replaceSection (0, 1, "B") + ": ") + bpmText (point.bpm) + " BPM"
               + (hovered.point > 0 ? (point.ramp ? " (reached gradually)" : " (a step)") : juce::String())
               + ". Drag up or down to change it" + (hovered.point > 0 ? ", sideways to move it (Shift: sixteenths)" : juce::String())
               + (hovered.point > 0 ? "; double-click to remove it; right-click to type it, or for a step" : "; double-click to type it");
    }

    if (hovered.segment >= 0)
        return "Click: a tempo change here. Drag the line up or down: this part of the song gets faster or slower";

    return "TEMPO: click to add a tempo change (reached gradually), then drag it; right-click for a step instead. "
           "Drag the top edge up to make the lane taller. The video never moves: the bars move under it";
}

//==============================================================================
// Disegno

void TempoLane::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    const auto list = points();
    const auto shown = range();

    // A sinistra: TEMPO, il tempo dell'inizio e quanti cambi
    const auto header = bounds.withWidth ((float) headerWidth);
    g.setGradientFill (SolColours::verticalShade (SolColours::raised, header));
    g.fillRect (header);
    g.setColour (SolColours::accent);
    g.fillRect (header.withWidth (2.0f));

    auto text = header.reduced (10.0f, 6.0f);
    g.setColour (SolColours::text);
    g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    g.drawText ("TEMPO", text.removeFromTop (14.0f), juce::Justification::centredLeft, false);
    g.setColour (SolColours::textDim);
    g.setFont (juce::FontOptions (10.0f));
    g.drawText (bpmText (list.front().bpm) + " at the start", text.removeFromTop (13.0f), juce::Justification::centredLeft, false);
    g.drawText (list.size() == 1 ? juce::String ("no changes")
                                 : juce::String ((int) list.size() - 1) + (list.size() == 2 ? " change" : " changes"),
                text.removeFromTop (13.0f), juce::Justification::centredLeft, false);

    // La corsia, con le righe dei BPM tondi
    const auto lane = bounds.withTrimmedLeft ((float) headerWidth);
    g.setColour (SolColours::window.brighter (0.02f));
    g.fillRect (lane);
    g.setColour (SolColours::outline);
    g.drawVerticalLine (headerWidth - 1, 0.0f, bounds.getBottom());
    g.drawHorizontalLine (0, 0.0f, bounds.getRight()); // sta in fondo: la riga la separa dalle tracce sopra

    juce::Graphics::ScopedSaveState clip (g);
    g.reduceClipRegion (lane.toNearestInt());

    // Righe abbastanza distanti da leggerle (i numeri a destra, lontani da quelli dei punti)
    auto step = 50.0;

    for (const auto candidate : { 5.0, 10.0, 20.0, 25.0, 50.0 })
    {
        if (yForBpm (0.0) - yForBpm (candidate) >= 16.0f)
        {
            step = candidate;
            break;
        }
    }

    g.setFont (juce::FontOptions (9.0f));

    for (auto bpm = std::ceil (shown.getStart() / step) * step; bpm <= shown.getEnd(); bpm += step)
    {
        const auto y = yForBpm (bpm);
        g.setColour (SolColours::gridLine);
        g.drawHorizontalLine ((int) y, lane.getX(), lane.getRight());
        g.setColour (SolColours::textDim.withAlpha (0.6f));
        g.drawText (bpmText (bpm), juce::Rectangle<float> (lane.getRight() - 34.0f, y - 10.0f, 30.0f, 10.0f), juce::Justification::bottomRight, false);
    }

    // La linea: piatta fino al punto dopo e lì un salto, o dritta fino a lui (la rampa); dopo l'ultimo, piatta
    juce::Path line;
    line.startNewSubPath (xForBeat (0.0), yForBpm (list.front().bpm));

    for (size_t i = 1; i < list.size(); ++i)
    {
        const auto x = xForBeat (list[i].beat);

        if (! list[i].ramp)
            line.lineTo (x, yForBpm (list[i - 1].bpm));

        line.lineTo (x, yForBpm (list[i].bpm));
    }

    line.lineTo (std::max (lane.getRight(), xForBeat (list.back().beat)), yForBpm (list.back().bpm));

    auto fill = line;
    fill.lineTo (std::max (lane.getRight(), xForBeat (list.back().beat)), bounds.getBottom());
    fill.lineTo (xForBeat (0.0), bounds.getBottom());
    fill.closeSubPath();
    g.setColour (SolColours::accent.withAlpha (0.12f));
    g.fillPath (fill);

    // Il tratto sotto il mouse (o che trascini) più chiaro
    const auto lit = dragging.segment >= 0 ? dragging.segment : hovered.segment;
    g.setColour (SolColours::accentLight);
    g.strokePath (line, juce::PathStrokeType (lit >= 0 ? 1.5f : 2.0f));

    if (juce::isPositiveAndBelow (lit, (int) list.size()))
    {
        const auto from = xForBeat (list[(size_t) lit].beat);
        const auto to = lit + 1 < (int) list.size() ? xForBeat (list[(size_t) lit + 1].beat) : lane.getRight();
        juce::Graphics::ScopedSaveState only (g);
        g.reduceClipRegion (juce::Rectangle<float> (from, 0.0f, to - from, bounds.getHeight()).toNearestInt());
        g.setColour (SolColours::violet);
        g.strokePath (line, juce::PathStrokeType (2.5f));
    }

    // I punti, con i loro BPM (se c'è posto)
    auto lastLabel = -1000.0f;
    g.setFont (juce::FontOptions (10.0f));

    for (int i = 0; i < (int) list.size(); ++i)
    {
        const auto& point = list[(size_t) i];
        const auto x = xForBeat (point.beat), y = yForBpm (point.bpm);
        const auto active = i == hovered.point || i == dragging.point;
        const auto size = active ? 9.0f : 7.0f;
        const juce::Rectangle<float> square (x - size / 2.0f, y - size / 2.0f, size, size);
        g.setColour (active ? SolColours::violet : SolColours::accentLight);
        g.fillRect (square);
        g.setColour (SolColours::window);
        g.drawRect (square, 1.0f);

        if (x - lastLabel < 34.0f && ! active)
            continue;

        const auto above = y - 15.0f > 0.0f;
        const juce::Rectangle<float> label (x + 5.0f, above ? y - 15.0f : y + 3.0f, 60.0f, 12.0f);
        g.setColour (active ? SolColours::text : SolColours::text.withAlpha (0.8f));
        g.drawText (bpmText (point.bpm), label, juce::Justification::centredLeft, false);
        lastLabel = x;
    }

    // Mentre trascini: il numero grande, e dove
    if (juce::isPositiveAndBelow (dragging.point, (int) list.size()) || juce::isPositiveAndBelow (dragging.segment, (int) list.size()))
    {
        const auto& point = list[(size_t) std::max (dragging.point, dragging.segment)];
        const auto message = bpmText (point.bpm) + " BPM  " + juce::String::fromUTF8 ("\xc2\xb7") + "  "
                             + (point.beat <= 0.0 ? juce::String ("from the start") : "from " + barText (point.beat));
        const auto box = juce::Rectangle<float> (lane.getRight() - 170.0f, 4.0f, 164.0f, 16.0f);
        g.setColour (SolColours::window.withAlpha (0.85f));
        g.fillRect (box);
        g.setColour (SolColours::violet);
        g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
        g.drawText (message, box, juce::Justification::centred, false);
    }

    // La linea di ascolto, come sul righello e sulle tracce
    juce::Graphics::ScopedSaveState shifted (g);
    g.setOrigin (headerWidth, 0);
    TimelineRuler::paintPlayhead (g, view, getPlayhead != nullptr ? getPlayhead() : -1.0, getLocalBounds().withTrimmedLeft (headerWidth).withX (0));
}
