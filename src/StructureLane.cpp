#include "StructureLane.h"
#include "SolColours.h"
#include "TimelineRuler.h"

namespace
{
    using Structure = SongStructure::Structure;
    using Style = SongStructure::Style;

    constexpr float edgeGrab = 5.0f; // quanti pixel vicino al bordo si prende il bordo e non il blocco

    // Un rettangolo con gli angoli in alto a sinistra e in basso a destra tagliati, come i pannelli degli effetti
    juce::Path chamfered (juce::Rectangle<float> area, float cut)
    {
        cut = std::min ({ cut, area.getWidth() / 2.0f, area.getHeight() / 2.0f });
        juce::Path path;
        path.startNewSubPath (area.getX() + cut, area.getY());
        path.lineTo (area.getRight(), area.getY());
        path.lineTo (area.getRight(), area.getBottom() - cut);
        path.lineTo (area.getRight() - cut, area.getBottom());
        path.lineTo (area.getX(), area.getBottom());
        path.lineTo (area.getX(), area.getY() + cut);
        path.closeSubPath();
        return path;
    }

    juce::String barsText (int bars) { return juce::String (bars) + (bars == 1 ? " bar" : " bars"); }

    // Gli appunti di una parte: un foglietto scuro con il bordo rosso, il titolo e lo spazio per scrivere. Si chiude
    // cliccando fuori o con Esc; quello che scrivi resta subito nella parte
    class NotesPanel final : public juce::Component
    {
    public:
        NotesPanel (const juce::String& titleToShow, const juce::String& text, std::function<void (const juce::String&)> onChanged)
            : title (titleToShow)
        {
            editor.setMultiLine (true, true);
            editor.setReturnKeyStartsNewLine (true);
            editor.setScrollbarsShown (true);
            editor.setFont (juce::FontOptions (13.0f));
            editor.setColour (juce::TextEditor::backgroundColourId, SolColours::window);
            editor.setColour (juce::TextEditor::textColourId, SolColours::text);
            editor.setColour (juce::TextEditor::outlineColourId, SolColours::outline);
            editor.setColour (juce::TextEditor::focusedOutlineColourId, SolColours::violet);
            editor.setColour (juce::CaretComponent::caretColourId, SolColours::violet);
            editor.setTextToShowWhenEmpty ("Ideas, things to remember...", SolColours::textDim);
            editor.setText (text, false);
            editor.onTextChange = [this, onChanged] { onChanged (editor.getText()); };
            editor.onEscapeKey = [this]
            {
                if (auto* box = findParentComponentOfClass<juce::CallOutBox>())
                    box->dismiss();
            };
            addAndMakeVisible (editor);
            setSize (300, 172);
        }

        void resized() override { editor.setBounds (12, 26, getWidth() - 24, getHeight() - 50); }

        void paint (juce::Graphics& g) override
        {
            const auto area = getLocalBounds().toFloat();
            g.setColour (SolColours::raised);
            g.fillPath (chamfered (area, 9.0f));
            g.setColour (SolColours::accent);
            g.strokePath (chamfered (area.reduced (0.5f), 9.0f), juce::PathStrokeType (1.0f));
            g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
            g.drawText (title, juce::Rectangle<float> (12.0f, 6.0f, area.getWidth() - 24.0f, 16.0f), juce::Justification::centredLeft, true);
            g.setColour (SolColours::textDim);
            g.setFont (juce::FontOptions (10.0f));
            g.drawText ("Click outside (or Esc) to close: the notes stay", juce::Rectangle<float> (12.0f, area.getBottom() - 20.0f, area.getWidth() - 24.0f, 14.0f),
                        juce::Justification::centredLeft, false);
        }

        // Si scrive subito, senza cliccare dentro
        void parentHierarchyChanged() override
        {
            juce::Component::SafePointer<juce::TextEditor> safe (&editor);
            juce::Timer::callAfterDelay (60, [safe]
            {
                if (safe != nullptr && safe->isShowing())
                {
                    safe->grabKeyboardFocus();
                    safe->moveCaretToEnd();
                }
            });
        }

    private:
        juce::String title;
        juce::TextEditor editor;
    };
}

StructureLane::StructureLane (AudioEngine& engineToUse, const TimelineView& viewToFollow, int headerWidthToUse)
    : engine (engineToUse), view (viewToFollow), headerWidth (headerWidthToUse)
{
}

//==============================================================================
// Dove stanno le cose

float StructureLane::xForBar (int bar) const
{
    return (float) headerWidth + view.beatToX ((double) bar * Transport::beatsPerBar);
}

int StructureLane::barAt (float x) const
{
    return std::max (0, (int) std::floor (view.xToBeat (x - (float) headerWidth) / Transport::beatsPerBar));
}

juce::Rectangle<float> StructureLane::blockOf (int index) const
{
    const auto& section = structure().sections[(size_t) index];
    const auto left = xForBar (section.startBar), right = xForBar (section.endBar());
    return { left + 1.0f, 3.0f, std::max (2.0f, right - left - 2.0f), (float) getHeight() - 6.0f };
}

std::pair<int, StructureLane::Grip> StructureLane::hit (juce::Point<float> position) const
{
    if (position.x < (float) headerWidth)
        return { -1, Grip::none };

    for (int i = 0; i < (int) structure().sections.size(); ++i)
    {
        const auto block = blockOf (i);

        if (position.x < block.getX() - edgeGrab || position.x > block.getRight() + edgeGrab)
            continue;

        if (std::abs (position.x - block.getX()) <= edgeGrab)
            return { i, Grip::start };

        if (std::abs (position.x - block.getRight()) <= edgeGrab)
            return { i, Grip::end };

        if (block.getHorizontalRange().contains (position.x))
            return { i, Grip::move };
    }

    return { -1, Grip::none };
}

//==============================================================================
// Disegno

void StructureLane::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    const auto& sections = structure().sections;

    // A sinistra: STRUCTURE e lo stile
    const auto header = bounds.withWidth ((float) headerWidth);
    g.setGradientFill (SolColours::verticalShade (SolColours::raised, header));
    g.fillRect (header);
    g.setColour (SolColours::accent);
    g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
    g.drawText ("STRUCTURE", header.reduced (8.0f, 0.0f), juce::Justification::centredLeft, false);
    g.setColour (SolColours::textDim);
    g.setFont (juce::FontOptions (10.0f));
    g.drawText (SongStructure::styleName (structure().style) + juce::String::fromUTF8 (" \xe2\x96\xbe"), header.reduced (8.0f, 0.0f),
                juce::Justification::centredRight, false);

    // La corsia
    const auto lane = bounds.withTrimmedLeft ((float) headerWidth);
    g.setColour (SolColours::window.brighter (0.03f));
    g.fillRect (lane);
    g.setColour (SolColours::outline);
    g.drawHorizontalLine (getHeight() - 1, 0.0f, bounds.getRight());
    g.drawVerticalLine (headerWidth - 1, 0.0f, bounds.getBottom());

    juce::Graphics::ScopedSaveState clip (g);
    g.reduceClipRegion (lane.toNearestInt());

    if (sections.empty())
    {
        g.setColour (SolColours::textDim);
        g.setFont (juce::FontOptions (10.0f));
        g.drawText ("Right-click: add a part, or fill the song with a " + SongStructure::styleName (structure().style).toLowerCase() + " template",
                    lane.reduced (10.0f, 0.0f), juce::Justification::centredLeft, false);
    }

    // Dove suona adesso: quella parte ha la riga viola sopra
    const auto playhead = getPlayhead != nullptr ? getPlayhead() : -1.0;
    const auto playingBar = playhead >= 0.0 ? (int) std::floor (playhead / Transport::beatsPerBar) : -1;

    for (int i = 0; i < (int) sections.size(); ++i)
    {
        const auto block = blockOf (i);

        if (block.getRight() < lane.getX() || block.getX() > lane.getRight())
            continue;

        auto colour = juce::Colour (structure().colourAt (i));

        if (i == hovered && dragGrip == Grip::none)
            colour = colour.brighter (0.15f);

        const auto shape = chamfered (block, 5.0f);
        g.setGradientFill (SolColours::verticalShade (colour, block, 0.12f));
        g.fillPath (shape);

        if (i == structure().sectionAt (playingBar))
        {
            g.setColour (SolColours::violet.withAlpha (0.35f));
            g.fillRect (block.getX() + 5.0f, block.getY() - 1.0f, block.getWidth() - 5.0f, 3.0f);
            g.setColour (SolColours::violet);
            g.fillRect (block.getX() + 5.0f, block.getY(), block.getWidth() - 5.0f, 1.5f);
        }

        g.setColour (i == selected ? SolColours::violet : colour.brighter (0.35f).withAlpha (0.6f));
        g.strokePath (shape, juce::PathStrokeType (i == selected ? 1.5f : 1.0f));

        // Il nome (in maiuscolo, come le scritte degli effetti) e, se c'è posto, quanto è lunga
        const auto& section = sections[(size_t) i];
        const auto text = block.reduced (7.0f, 0.0f);
        const auto dragging = i == dragIndex && dragGrip != Grip::none;
        g.setColour (SolColours::text);
        g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
        g.drawText (structure().displayName (i).toUpperCase() + (section.notes.trim().isNotEmpty() ? juce::String::fromUTF8 ("  \xe2\x9c\x8e") : juce::String()),
                    text, juce::Justification::centredLeft, true);

        const auto length = dragging ? "bars " + juce::String (section.startBar + 1) + juce::String::fromUTF8 ("\xe2\x80\x93") + juce::String (section.endBar())
                                     : barsText (section.bars);
        const auto nameWidth = juce::GlyphArrangement::getStringWidth (juce::FontOptions (10.0f, juce::Font::bold), structure().displayName (i).toUpperCase());

        if (text.getWidth() > nameWidth + 70.0f || dragging)
        {
            g.setColour (dragging ? SolColours::text : SolColours::text.withAlpha (0.55f));
            g.setFont (juce::FontOptions (9.0f));
            g.drawText (length, text, juce::Justification::centredRight, false);
        }
    }

    // La linea di ascolto, come sul righello e sulle tracce
    juce::Graphics::ScopedSaveState shifted (g);
    g.setOrigin (headerWidth, 0);
    TimelineRuler::paintPlayhead (g, view, playhead, getLocalBounds().withTrimmedLeft (headerWidth).withX (0));
}

//==============================================================================
// Il mouse

void StructureLane::mouseMove (const juce::MouseEvent& event)
{
    const auto [index, grip] = hit (event.position);

    if (index != hovered || grip != hoveredGrip)
    {
        hovered = index;
        hoveredGrip = grip;
        repaint();
    }

    setMouseCursor (! editable() ? juce::MouseCursor::NormalCursor
                    : grip == Grip::start || grip == Grip::end ? juce::MouseCursor::LeftRightResizeCursor
                    : grip == Grip::move ? juce::MouseCursor::DraggingHandCursor
                    : event.position.x < (float) headerWidth ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
}

void StructureLane::mouseExit (const juce::MouseEvent&)
{
    hovered = -1;
    hoveredGrip = Grip::none;
    repaint();
}

juce::String StructureLane::getTooltip()
{
    const auto position = getMouseXYRelative().toFloat();

    if (position.x < (float) headerWidth)
        return "The style of the song: click to change it (or to hide the structure)";

    const auto [index, grip] = hit (position);

    if (grip == Grip::start || grip == Grip::end)
        return "Drag to make the part longer or shorter (whole bars)";

    if (index >= 0)
        return structure().displayName (index) + ", " + barsText (structure().sections[(size_t) index].bars)
             + ". Click: its notes. Drag to move it, double-click to loop it, right-click for everything else";

    return "Right-click: add a part here, or fill the song with a template";
}

void StructureLane::mouseDown (const juce::MouseEvent& event)
{
    const auto [index, grip] = hit (event.position);

    if (event.position.x < (float) headerWidth)
    {
        showStyleMenu (false);
        return;
    }

    if (event.mods.isPopupMenu())
    {
        selected = index;
        repaint();

        if (index >= 0)
            showSectionMenu (index);
        else
            showLaneMenu (barAt (event.position.x));

        return;
    }

    selected = index;
    dragIndex = editable() ? index : -1;
    dragGrip = editable() ? grip : Grip::none;
    dragDownX = event.position.x;

    if (index >= 0)
    {
        dragStartBar = structure().sections[(size_t) index].startBar;
        dragEndBar = structure().sections[(size_t) index].endBar();
    }

    repaint();
}

void StructureLane::mouseDrag (const juce::MouseEvent& event)
{
    if (dragIndex < 0 || dragGrip == Grip::none)
        return;

    // Si sposta a battute intere: la più vicina
    const auto pixelsPerBar = (float) (view.pixelsPerBeat * Transport::beatsPerBar);
    const auto shift = juce::roundToInt ((event.position.x - dragDownX) / pixelsPerBar);

    if (dragGrip == Grip::move)
        structure().move (dragIndex, dragStartBar + shift);
    else if (dragGrip == Grip::start)
        structure().setStart (dragIndex, dragStartBar + shift);
    else
        structure().setEnd (dragIndex, dragEndBar + shift);

    repaint();
}

void StructureLane::mouseUp (const juce::MouseEvent& event)
{
    const auto clicked = dragIndex >= 0 && ! event.mouseWasDraggedSinceMouseDown() && ! event.mods.isPopupMenu() ? dragIndex : -1;
    dragGrip = Grip::none;
    dragIndex = -1;
    repaint();

    // Un clic (non un trascinamento): gli appunti, appena si è sicuri che non sia un doppio clic (quello fa il loop)
    if (clicked >= 0)
    {
        const auto ticket = ++clickTicket;
        juce::Component::SafePointer<StructureLane> safe (this);
        juce::Timer::callAfterDelay (juce::MouseEvent::getDoubleClickTimeout() + 20, [safe, ticket, clicked]
        {
            if (safe != nullptr && safe->clickTicket == ticket)
                safe->showNotes (clicked);
        });
    }
}

void StructureLane::mouseDoubleClick (const juce::MouseEvent& event)
{
    ++clickTicket; // niente appunti: era un doppio clic

    if (const auto [index, grip] = hit (event.position); index >= 0)
        loopSection (index);
}

//==============================================================================
// I menu

void StructureLane::changed()
{
    hovered = -1;
    repaint();
}

void StructureLane::loopSection (int index)
{
    if (onLoop != nullptr && juce::isPositiveAndBelow (index, (int) structure().sections.size()))
    {
        const auto& section = structure().sections[(size_t) index];
        onLoop ((double) section.startBar * Transport::beatsPerBar, (double) section.endBar() * Transport::beatsPerBar);
    }
}

void StructureLane::showNotes (int index)
{
    if (! juce::isPositiveAndBelow (index, (int) structure().sections.size()) || ! isShowing())
        return;

    const auto& section = structure().sections[(size_t) index];
    const auto title = structure().displayName (index).toUpperCase() + juce::String::fromUTF8 ("  \xc2\xb7  BARS ") + juce::String (section.startBar + 1)
                     + juce::String::fromUTF8 ("\xe2\x80\x93") + juce::String (section.endBar()) + juce::String::fromUTF8 ("  \xc2\xb7  NOTES");
    juce::Component::SafePointer<StructureLane> safe (this);

    // Si scrive nella parte che ha lo stesso inizio (se intanto le parti si sono spostate, si ritrova lo stesso)
    auto panel = std::make_unique<NotesPanel> (title, section.notes, [safe, start = section.startBar] (const juce::String& text)
    {
        if (safe == nullptr)
            return;

        for (auto& part : safe->structure().sections)
            if (part.startBar == start)
                part.notes = text.substring (0, 5000);

        safe->repaint();
    });

    auto* top = getTopLevelComponent();
    const auto block = blockOf (index).toNearestInt().withWidth (std::min (blockOf (index).toNearestInt().getWidth(), 160));
    juce::CallOutBox::launchAsynchronously (std::move (panel), top->getLocalArea (this, block), top);
}

void StructureLane::show()
{
    if (structure().styleChosen)
    {
        structure().visible = true;

        if (onLayoutChanged != nullptr)
            onLayoutChanged();

        return;
    }

    showStyleMenu (true);
}

void StructureLane::hide()
{
    structure().visible = false;
    selected = hovered = -1;

    if (onLayoutChanged != nullptr)
        onLayoutChanged();
}

juce::PopupMenu StructureLane::styleMenu (bool firstTime)
{
    juce::Component::SafePointer<StructureLane> safe (this);
    juce::PopupMenu menu;
    menu.addSectionHeader (firstTime ? "What kind of song is it?" : "The style of the song");

    for (int s = 0; s < SongStructure::numStyles; ++s)
    {
        const auto style = (Style) s;
        const auto title = SongStructure::styleName (style) + "  (" + SongStructure::styleExamples (style) + ")";
        const auto ticked = structure().styleChosen && structure().style == style;

        const auto choose = [safe, style] (const SongStructure::Template* chosen)
        {
            if (safe == nullptr)
                return;

            auto& current = safe->structure();
            current.style = style;
            current.styleChosen = true;
            current.visible = true;

            if (chosen != nullptr)
                SongStructure::fill (current, *chosen);

            safe->changed();

            if (safe->onLayoutChanged != nullptr)
                safe->onLayoutChanged();
        };

        // La prima volta (o con la corsia vuota) lo stile porta con sé un modello, se si vuole
        const auto& templates = SongStructure::templatesOf (style);

        if (templates.empty() || ! (firstTime || structure().sections.empty()))
        {
            menu.addItem (title, true, ticked, [choose] { choose (nullptr); });
            continue;
        }

        juce::PopupMenu sub;
        sub.addItem ("Empty: I'll add the parts", [choose] { choose (nullptr); });
        sub.addSeparator();

        for (const auto& each : templates)
            sub.addItem (each.name + " template", [choose, &each] { choose (&each); });

        menu.addSubMenu (title, sub, true, nullptr, ticked);
    }

    if (! firstTime)
    {
        menu.addSeparator();
        menu.addItem ("Hide the structure", [safe] { if (safe != nullptr) safe->hide(); });
    }

    return menu;
}

void StructureLane::showStyleMenu (bool firstTime)
{
    styleMenu (firstTime).showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

juce::PopupMenu StructureLane::partsMenu (std::function<void (const juce::String&)> chosen)
{
    juce::PopupMenu menu;

    for (const auto& kind : SongStructure::partsOf (structure().style))
    {
        juce::PopupMenu::Item item (kind);
        item.colour = juce::Colour (SongStructure::colourOf (kind)).brighter (0.6f);
        item.action = [chosen, kind] { chosen (kind); };
        menu.addItem (std::move (item));
    }

    return menu;
}

void StructureLane::showLaneMenu (int bar)
{
    juce::Component::SafePointer<StructureLane> safe (this);
    const auto canChange = editable();
    juce::PopupMenu menu;
    menu.addSectionHeader ("Structure, bar " + juce::String (bar + 1));

    menu.addSubMenu ("Add a part here", partsMenu ([safe, bar] (const juce::String& kind)
    {
        if (safe != nullptr)
        {
            safe->selected = safe->structure().add (kind, bar);
            safe->changed();
        }
    }), canChange);

    // I modelli dello stile: sostituiscono le parti (con una domanda, se ce ne sono)
    juce::PopupMenu templates;

    for (const auto& each : SongStructure::templatesOf (structure().style))
        templates.addItem (each.name, [safe, &each]
        {
            if (safe == nullptr)
                return;

            const auto apply = [safe, &each]
            {
                if (safe != nullptr)
                {
                    SongStructure::fill (safe->structure(), each);
                    safe->selected = -1;
                    safe->changed();
                }
            };

            if (safe->structure().sections.empty())
            {
                apply();
                return;
            }

            juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                              .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                              .withTitle ("Fill with the " + each.name + " template?")
                                              .withMessage ("The parts you've marked are replaced by the template. "
                                                            "Nothing changes in your tracks: the structure is only a map.")
                                              .withButton ("Replace", 1)
                                              .withButton ("Cancel", 0)
                                              .withAssociatedComponent (safe.getComponent()),
                                          [apply] (int result) { if (result == 1) apply(); });
        });

    if (templates.getNumItems() > 0)
        menu.addSubMenu ("Fill with a template", templates, canChange);

    menu.addSubMenu ("Style", styleMenu (false));

    if (! structure().sections.empty())
        menu.addItem ("Remove all the parts", canChange, false, [safe]
        {
            if (safe != nullptr)
            {
                safe->structure().clear();
                safe->selected = -1;
                safe->changed();
            }
        });

    menu.addSeparator();
    menu.addItem ("Hide the structure", [safe] { if (safe != nullptr) safe->hide(); });
    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

void StructureLane::showSectionMenu (int index)
{
    juce::Component::SafePointer<StructureLane> safe (this);
    const auto& section = structure().sections[(size_t) index];
    const auto canChange = editable();
    juce::PopupMenu menu;
    menu.addSectionHeader (structure().displayName (index).toUpperCase() + juce::String::fromUTF8 ("  \xc2\xb7  bars ")
                           + juce::String (section.startBar + 1) + juce::String::fromUTF8 ("\xe2\x80\x93") + juce::String (section.endBar()));

    menu.addItem ("Notes...", [safe, index] { if (safe != nullptr) safe->showNotes (index); });
    menu.addItem ("Rename...", canChange, false, [safe, index]
    {
        if (safe == nullptr || safe->askForName == nullptr)
            return;

        safe->askForName ("Rename part", safe->structure().displayName (index), [safe, index] (juce::String name)
        {
            if (safe != nullptr && juce::isPositiveAndBelow (index, (int) safe->structure().sections.size()))
            {
                auto& part = safe->structure().sections[(size_t) index];
                part.name = name == part.kind ? juce::String() : name;
                safe->changed();
            }
        });
    });

    menu.addSubMenu ("Change to", partsMenu ([safe, index] (const juce::String& kind)
    {
        if (safe != nullptr && juce::isPositiveAndBelow (index, (int) safe->structure().sections.size()))
        {
            auto& part = safe->structure().sections[(size_t) index];
            part.kind = kind;
            part.name = {};
            safe->changed();
        }
    }), canChange);

    // I colori: quello del ruolo, o uno dei colori di Sol
    juce::PopupMenu colours;
    colours.addItem ("By its role (automatic)", true, section.colour == 0, [safe, index]
    {
        if (safe != nullptr && juce::isPositiveAndBelow (index, (int) safe->structure().sections.size()))
        {
            safe->structure().sections[(size_t) index].colour = 0;
            safe->changed();
        }
    });
    colours.addSeparator();

    for (const auto& [name, colour] : { std::pair { "Blue", 0xff34405au }, std::pair { "Green", 0xff2c5a4eu }, std::pair { "Amber", 0xff6e5424u },
                                        std::pair { "Red", 0xff82222fu }, std::pair { "Violet", 0xff4b3a7au }, std::pair { "Teal", 0xff235a66u },
                                        std::pair { "Grey", 0xff3a3d44u } })
    {
        juce::PopupMenu::Item item (name);
        item.colour = juce::Colour (colour).brighter (0.6f);
        item.isTicked = section.colour == colour;
        item.action = [safe, index, value = colour]
        {
            if (safe != nullptr && juce::isPositiveAndBelow (index, (int) safe->structure().sections.size()))
            {
                safe->structure().sections[(size_t) index].colour = value;
                safe->changed();
            }
        };
        colours.addItem (std::move (item));
    }

    menu.addSubMenu ("Colour", colours, canChange);
    menu.addSeparator();
    menu.addItem ("Loop this part (or double-click it)", [safe, index] { if (safe != nullptr) safe->loopSection (index); });
    menu.addItem ("Play from here", [safe, start = section.startBar]
    {
        if (safe != nullptr)
            safe->engine.transport.setCue ((double) start * Transport::beatsPerBar);
    });
    menu.addSeparator();
    menu.addItem ("Duplicate part (the next ones move on)", canChange, false, [safe, index]
    {
        if (safe != nullptr)
        {
            safe->structure().duplicate (index);
            safe->selected = index + 1;
            safe->changed();
        }
    });
    menu.addItem ("Delete part", canChange, false, [safe, index]
    {
        if (safe != nullptr)
        {
            safe->structure().remove (index);
            safe->selected = -1;
            safe->changed();
        }
    });
    menu.addSeparator();
    menu.addItem ("Hide the structure", [safe] { if (safe != nullptr) safe->hide(); });
    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}
