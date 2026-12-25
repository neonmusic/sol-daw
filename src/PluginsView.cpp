#include "PluginsView.h"
#include "AetherLink.h"
#include "PluginHost.h"
#include "PluginLibrary.h"
#include "PluginWindow.h"
#include "SolColours.h"
#include "effects/FxLook.h"

// Un plugin della catena: il nome, la marca e il formato, l'accensione, Open e il menu
class PluginsView::Box final : public juce::Component
{
public:
    Box (std::shared_ptr<EffectChain::Slot> slotToShow, std::function<void (int)> onMenu, std::function<void (int)> onOpen)
        : slot (std::move (slotToShow)), showMenu (std::move (onMenu)), openWindow (std::move (onOpen))
    {
        host = dynamic_cast<PluginHost*> (slot->processor.get());

        power.setLookAndFeel (&FxLook::look());
        power.setClickingTogglesState (true);
        power.setToggleState (slot->on.load(), juce::dontSendNotification);
        power.setTooltip ("Turn the plugin on or off (off, the sound passes through unchanged)");
        power.setWantsKeyboardFocus (false);
        power.onClick = [this] { slot->on.store (power.getToggleState()); repaint(); };
        addAndMakeVisible (power);

        menuButton.setLookAndFeel (&FxLook::look());
        menuButton.setTooltip ("Open, move, copy or remove the plugin");
        menuButton.setWantsKeyboardFocus (false);
        menuButton.onClick = [this] { showMenu (slot->id); };
        addAndMakeVisible (menuButton);

        openButton.setLookAndFeel (&FxLook::look());
        openButton.setTooltip ("Open the plugin's window (or double-click the box)");
        openButton.setWantsKeyboardFocus (false);
        openButton.onClick = [this] { openWindow (slot->id); };
        addAndMakeVisible (openButton);
        openButton.setEnabled (! missing());

        setSize (boxWidth, boxHeight);
    }

    int getSlotId() const { return slot->id; }

    void refresh()
    {
        if (power.getToggleState() != slot->on.load())
        {
            power.setToggleState (slot->on.load(), juce::dontSendNotification);
            repaint();
        }
    }

    void paint (juce::Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat().reduced (0.5f);
        const auto& description = host != nullptr ? host->getDescription() : juce::PluginDescription();

        g.setColour (FxLook::background);
        g.fillPath (FxLook::chamfered (area, 6.0f));

        if (missing())
        {
            // Manca su questo computer: tratteggio rosso, il suono passa com'è
            juce::Path outline;
            const float dashes[] { 5.0f, 4.0f };
            juce::PathStrokeType (1.0f).createDashedStroke (outline, FxLook::chamfered (area, 6.0f), dashes, 2);
            g.setColour (FxLook::red);
            g.fillPath (outline);
        }
        else
        {
            g.setColour (FxLook::redEdge);
            g.strokePath (FxLook::chamfered (area, 6.0f), juce::PathStrokeType (1.0f));
            g.setColour (slot->on.load() ? FxLook::red : FxLook::dim);
            g.fillRect (area.withTop (headerHeight - 2.0f).withHeight (2.0f).reduced (1.0f, 0.0f));
        }

        auto text = getLocalBounds().reduced (10, 0);
        g.setColour (missing() ? FxLook::red : FxLook::text);
        g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        g.drawText (host != nullptr ? host->getName() : juce::String ("Plugin"), text.removeFromTop (headerHeight).withTrimmedRight (62),
                    juce::Justification::centredLeft, true);

        text.removeFromTop (6);
        g.setFont (juce::FontOptions (12.0f));
        g.setColour (FxLook::dim);
        g.drawText (description.manufacturerName.isNotEmpty() ? description.manufacturerName : juce::String ("Unknown maker"),
                    text.removeFromTop (16), juce::Justification::centredLeft, true);
        g.drawText (missing() ? juce::String ("missing  ") + juce::String::fromUTF8 ("\xc2\xb7") + "  the sound passes through"
                              : description.pluginFormatName,
                    text.removeFromTop (16), juce::Justification::centredLeft, true);
    }

    void resized() override
    {
        auto bar = getLocalBounds().removeFromTop (headerHeight).reduced (3, 3);
        menuButton.setBounds (bar.removeFromRight (26));
        bar.removeFromRight (4);
        power.setBounds (bar.removeFromRight (30));
        openButton.setBounds (getLocalBounds().removeFromBottom (26).removeFromRight (70).reduced (4, 3));
    }

    void mouseDown (const juce::MouseEvent& event) override
    {
        if (event.mods.isPopupMenu())
            showMenu (slot->id);
    }

    void mouseDoubleClick (const juce::MouseEvent&) override
    {
        if (! missing())
            openWindow (slot->id);
    }

private:
    bool missing() const { return host == nullptr || host->isMissing(); }

    static constexpr int headerHeight = 24;

    std::shared_ptr<EffectChain::Slot> slot;
    PluginHost* host = nullptr;
    std::function<void (int)> showMenu, openWindow;
    juce::TextButton power { juce::String::fromUTF8 ("\xe2\x8f\xbb") }, menuButton { juce::String::fromUTF8 ("\xe2\x8b\xaf") },
                     openButton { "Open" };
};

//==============================================================================

PluginsView::PluginsView (AudioEngine& engineToShow) : engine (engineToShow)
{
    viewport.setViewedComponent (&holder, false);
    viewport.setScrollBarsShown (false, true);
    viewport.setScrollBarThickness (8);
    addAndMakeVisible (viewport);

    addButton.setLookAndFeel (&FxLook::look());
    addButton.setTooltip ("Add a plugin at the end");
    addButton.setWantsKeyboardFocus (false);
    addButton.onClick = [this] { showAddMenu (&addButton); };
    addChildComponent (addButton);
    holder.addMouseListener (this, false); // tasto destro sul vuoto

    startTimerHz (10);
}

PluginsView::~PluginsView()
{
    holder.removeMouseListener (this);
    stopTimer();
    boxes.clear();
}

void PluginsView::showMaster()
{
    masterShown = true;
    lastSelected = engine.getSelectedTrackId();
    rebuild();
}

int PluginsView::endPosition() const
{
    if (! masterShown)
        return -1;

    const auto& slots = engine.masterPlugins.getSlots();

    for (size_t i = 0; i < slots.size(); ++i)
        if (const auto* host = dynamic_cast<PluginHost*> (slots[i]->processor.get()); host != nullptr && AetherLink::isAether (host->getDescription()))
            return (int) i;

    return -1;
}

EffectChain* PluginsView::chain() const
{
    if (masterShown)
        return &engine.masterPlugins;

    if (auto* track = engine.findTrack (trackId))
        return &track->plugins;

    return nullptr;
}

juce::String PluginsView::trackName() const
{
    if (masterShown)
        return "Master";

    if (const auto* track = std::as_const (engine).findTrack (trackId))
        return "Track \"" + track->midi.name + "\"";

    return {};
}

void PluginsView::rebuild()
{
    boxes.clear();
    shownIds.clear();
    shownChain = chain();

    if (shownChain != nullptr)
    {
        for (const auto& slot : shownChain->getSlots())
        {
            auto box = std::make_unique<Box> (slot, [this] (int id) { showBoxMenu (id); }, [this] (int id) { open (id); });
            holder.addAndMakeVisible (*box);
            shownIds.push_back (slot->id);
            boxes.push_back (std::move (box));
        }
    }

    addButton.setVisible (shownChain != nullptr);
    layout();
    repaint();
}

void PluginsView::layout()
{
    auto x = 0;

    for (auto& box : boxes)
    {
        box->setTopLeftPosition (x, 0);
        x += box->getWidth() + gap;
    }

    holder.setSize (std::max (x, viewport.getWidth()), std::max (boxHeight, viewport.getHeight() - 10));
}

void PluginsView::timerCallback()
{
    if (! isShowing())
        return;

    // Si segue la traccia scelta (anche dopo il Master: scegliendone un'altra); la catena cambiata (da qui, da un
    // brano aperto): si rifà
    trackId = engine.getSelectedTrackId();

    if (masterShown && trackId != lastSelected)
        masterShown = false;

    std::vector<int> ids;
    const auto* current = chain();

    if (current != nullptr)
        for (const auto& slot : current->getSlots())
            ids.push_back (slot->id);

    if (current != shownChain || ids != shownIds)
        rebuild();

    for (auto& box : boxes)
        box->refresh();
}

//==============================================================================
// Aggiungere

juce::PopupMenu PluginsView::addMenu (int position)
{
    juce::SharedResourcePointer<PluginLibrary> library;
    juce::PopupMenu menu;

    if (copied().getSize() > 0)
    {
        menu.addItem ("Paste the copied plugin", [this, position] { paste (position); });
        menu.addSeparator();
    }

    // Gli effetti, in fila per nome e per marca in un sottomenu; in fondo i synth, che diventano lo strumento della
    // traccia (un synth non lavora il suono che arriva: lo fa lui dalle note)
    juce::Array<juce::PluginDescription> effects, synths;

    for (const auto& description : library->visiblePlugins())
        (description.isInstrument ? synths : effects).add (description);

    const auto* track = std::as_const (engine).findTrack (trackId);

    if (masterShown || track == nullptr || track->isAudio)
        synths.clear(); // una traccia audio (e il Master) non ha strumento

    if (effects.isEmpty() && synths.isEmpty())
    {
        menu.addItem ("No plugins found yet: find them in Settings...", [this] { if (onFindPlugins != nullptr) onFindPlugins(); });
        return menu;
    }

    std::map<juce::String, juce::PopupMenu> byMaker;

    for (const auto& description : effects)
    {
        const auto label = description.name + "  (" + description.pluginFormatName + ")";
        menu.addItem (label, [this, description, position] { addPlugin (description, position); });
        byMaker[description.manufacturerName.isNotEmpty() ? description.manufacturerName : juce::String ("Unknown maker")]
            .addItem (label, [this, description, position] { addPlugin (description, position); });
    }

    if (! byMaker.empty())
    {
        juce::PopupMenu makers;

        for (auto& [maker, list] : byMaker)
            makers.addSubMenu (maker, list);

        menu.addSeparator();
        menu.addSubMenu ("By maker", makers);
    }

    if (! synths.isEmpty())
    {
        const auto* current = track->plays (AudioEngine::InstrumentKind::plugin) ? &track->pluginInstrument.getDescription() : nullptr;
        menu.addSectionHeader ("Synths: play this track (they replace its instrument)");

        for (const auto& description : synths)
            menu.addItem (description.name + "  (" + description.pluginFormatName + ")", true,
                          current != nullptr && current->isDuplicateOf (description), [this, description]
            {
                if (onChoosePluginInstrument != nullptr)
                    onChoosePluginInstrument (trackId, description);
            });
    }

    menu.addSeparator();
    menu.addItem ("Find more plugins (Settings)...", [this] { if (onFindPlugins != nullptr) onFindPlugins(); });
    return menu;
}

void PluginsView::addPlugin (const juce::PluginDescription& description, int position)
{
    auto* target = chain();

    if (target == nullptr)
        return;

    auto* slot = target->add (PluginHost::type, position < 0 ? endPosition() : position);
    auto* host = slot != nullptr ? dynamic_cast<PluginHost*> (slot->processor.get()) : nullptr;
    juce::String error;

    if (host == nullptr || ! host->load (description, error))
    {
        if (slot != nullptr)
            target->remove (slot->id);

        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Plugins",
                                                description.name + " could not be loaded: " + error);
        rebuild();
        return;
    }

    const auto id = slot->id;
    rebuild();
    open (id); // un plugin nuovo si vede subito
}

void PluginsView::showAddMenu (juce::Component* near)
{
    auto menu = addMenu (-1);
    menu.showMenuAsync (near != nullptr ? juce::PopupMenu::Options().withTargetComponent (near) : juce::PopupMenu::Options().withMousePosition());
}

void PluginsView::mouseDown (const juce::MouseEvent& event)
{
    if (event.mods.isPopupMenu() && shownChain != nullptr && (event.eventComponent == this || event.eventComponent == &holder))
        showAddMenu();
}

//==============================================================================
// Il menu di un plugin

void PluginsView::open (int slotId)
{
    if (auto* target = chain())
        for (const auto& slot : target->getSlots())
            if (slot->id == slotId)
                PluginWindow::show (slot, trackName());
}

juce::MemoryBlock& PluginsView::copied()
{
    static juce::MemoryBlock clipboard;
    return clipboard;
}

void PluginsView::paste (int position)
{
    auto* target = chain();

    if (target == nullptr || copied().getSize() == 0)
        return;

    if (auto* slot = target->add (PluginHost::type, position < 0 ? endPosition() : position))
        slot->processor->setStateInformation (copied().getData(), (int) copied().getSize());

    rebuild();
}

void PluginsView::showBoxMenu (int slotId)
{
    auto* target = chain();
    auto* slot = target != nullptr ? target->find (slotId) : nullptr;

    if (slot == nullptr)
        return;

    const auto* host = dynamic_cast<PluginHost*> (slot->processor.get());
    const auto missing = host == nullptr || host->isMissing();
    const auto& slots = target->getSlots();
    const auto position = (int) (std::find_if (slots.begin(), slots.end(), [slotId] (const auto& s) { return s->id == slotId; }) - slots.begin());

    juce::PopupMenu menu;
    menu.addSectionHeader (slot->processor->getName() + (missing ? " (missing)" : ""));

    if (missing)
    {
        // Il brano viene da un altro computer: si riprova (magari l'hai appena installato e cercato)
        menu.addItem ("Try loading it again", [this, slotId]
        {
            if (auto* s = chain() != nullptr ? chain()->find (slotId) : nullptr)
            {
                juce::MemoryBlock state;
                s->processor->getStateInformation (state);
                s->processor->setStateInformation (state.getData(), (int) state.getSize());
                rebuild();
            }
        });
        menu.addItem ("Find plugins (Settings)...", [this] { if (onFindPlugins != nullptr) onFindPlugins(); });
    }
    else
    {
        menu.addItem ("Open the plugin window", [this, slotId] { open (slotId); });
    }

    menu.addItem (slot->on.load() ? juce::String ("Bypass (the sound passes through unchanged)") : juce::String ("Turn on"), [this, slotId]
    {
        if (auto* s = chain() != nullptr ? chain()->find (slotId) : nullptr)
            s->on.store (! s->on.load());
    });
    menu.addItem ("Move left", position > 0, false, [this, slotId, position]
    {
        if (auto* c = chain()) { c->move (slotId, position - 1); rebuild(); }
    });
    menu.addItem ("Move right", position + 1 < (int) slots.size(), false, [this, slotId, position]
    {
        if (auto* c = chain()) { c->move (slotId, position + 1); rebuild(); }
    });
    menu.addSubMenu ("Add a plugin after this", addMenu (position + 1));
    menu.addSeparator();
    menu.addItem ("Copy the plugin (with its settings)", [slot] { slot->processor->getStateInformation (copied()); });
    menu.addItem ("Paste after this", copied().getSize() > 0, false, [this, position] { paste (position + 1); });
    menu.addSeparator();
    menu.addItem ("Remove the plugin", [this, slotId]
    {
        PluginWindow::closeFor (slotId);

        if (auto* c = chain()) { c->remove (slotId); rebuild(); }
    });
    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

//==============================================================================

void PluginsView::paint (juce::Graphics& g)
{
    g.fillAll (SolColours::panel);
    g.setColour (SolColours::textDim);
    g.setFont (juce::FontOptions (12.0f));

    const auto title = getLocalBounds().removeFromTop (titleHeight).reduced (8, 0);

    if (shownChain == nullptr)
    {
        g.drawText ("Select a track: here you see its plugins.", getLocalBounds(), juce::Justification::centred, false);
        return;
    }

    g.drawText ("Plugins: " + trackName() + juce::String::fromUTF8 ("  \xc2\xb7  ")
                    + (masterShown ? (shownChain->isEmpty() ? juce::String ("none: press + plugin (on the Master the sound goes through them after the Effects)")
                                                            : juce::String ("after the Effects of the Master"))
                                   : shownChain->isEmpty() ? juce::String ("none: press + plugin (the sound goes through them before the Effects)")
                                                           : juce::String ("then the Effects")),
                title.withTrimmedRight (96), juce::Justification::centredLeft, true);
}

void PluginsView::resized()
{
    auto area = getLocalBounds();
    addButton.setBounds (area.removeFromTop (titleHeight).removeFromRight (90).reduced (4, 1));
    viewport.setBounds (area.reduced (6, 0).withTrimmedTop (4));
    layout();
}
