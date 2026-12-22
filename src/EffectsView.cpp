#include "EffectsView.h"
#include "SolColours.h"
#include "effects/Effects.h"
#include "effects/FxLook.h"

// Un effetto della catena: la sua barra (nome, accensione, menu) e sotto il suo pannello
class EffectsView::SlotFrame final : public juce::Component
{
public:
    SlotFrame (std::shared_ptr<EffectChain::Slot> slotToShow, std::function<void (int)> onMenu)
        : slot (std::move (slotToShow)), showMenu (std::move (onMenu))
    {
        editor.reset (slot->processor->createEditorAndMakeActive());

        if (editor != nullptr)
            addAndMakeVisible (*editor);

        power.setLookAndFeel (&FxLook::look());
        power.setClickingTogglesState (true);
        power.setToggleState (slot->on.load(), juce::dontSendNotification);
        power.setTooltip ("Turn the effect on or off (off, the sound passes through unchanged)");
        power.setWantsKeyboardFocus (false);
        power.onClick = [this] { slot->on.store (power.getToggleState()); repaint(); };
        addAndMakeVisible (power);

        menuButton.setLookAndFeel (&FxLook::look());
        menuButton.setTooltip ("Move, bypass or remove the effect");
        menuButton.setWantsKeyboardFocus (false);
        menuButton.onClick = [this] { showMenu (slot->id); };
        addAndMakeVisible (menuButton);

        const auto bodyWidth = editor != nullptr ? editor->getWidth() : 200;
        const auto bodyHeight = editor != nullptr ? editor->getHeight() : 120;
        setSize (bodyWidth, bodyHeight + headerHeight);
    }

    ~SlotFrame() override
    {
        if (editor != nullptr)
            slot->processor->editorBeingDeleted (editor.get());

        editor.reset();
    }

    int getSlotId() const { return slot->id; }

    std::function<void()> onSizeChanged; // il pannello si è allargato (il cassetto del sidechain del Compressor)

    void childBoundsChanged (juce::Component* child) override
    {
        if (child != editor.get() || editor == nullptr)
            return;

        const auto wanted = juce::Point<int> (editor->getWidth(), editor->getHeight() + headerHeight);

        if (wanted != juce::Point<int> (getWidth(), getHeight()))
        {
            setSize (wanted.x, wanted.y);

            if (onSizeChanged != nullptr)
                onSizeChanged();
        }
    }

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
        auto bar = getLocalBounds().removeFromTop (headerHeight).toFloat();
        g.setColour (FxLook::background);
        g.fillPath (FxLook::chamfered (bar, 6.0f));
        g.setColour (slot->on.load() ? FxLook::red : FxLook::dim);
        g.fillRect (bar.removeFromBottom (2.0f));
        g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        g.drawText (Effects::nameOf (slot->type).toUpperCase(), getLocalBounds().removeFromTop (headerHeight).withTrimmedLeft (10).withTrimmedRight (70),
                    juce::Justification::centredLeft, true);
    }

    void resized() override
    {
        auto area = getLocalBounds();
        auto bar = area.removeFromTop (headerHeight).reduced (3, 3);
        menuButton.setBounds (bar.removeFromRight (26));
        bar.removeFromRight (4);
        power.setBounds (bar.removeFromRight (30));

        if (editor != nullptr)
            editor->setBounds (area);
    }

    void mouseDown (const juce::MouseEvent& event) override
    {
        if (event.mods.isPopupMenu())
            showMenu (slot->id);
    }

private:
    std::shared_ptr<EffectChain::Slot> slot;
    std::function<void (int)> showMenu;
    std::unique_ptr<juce::AudioProcessorEditor> editor;
    juce::TextButton power { juce::String::fromUTF8 ("\xe2\x8f\xbb") }, menuButton { juce::String::fromUTF8 ("\xe2\x8b\xaf") };
};

//==============================================================================

EffectsView::EffectsView (AudioEngine& engineToShow)
    : engine (engineToShow)
{
    // La tendina "Audio from" del sidechain (Compressor) chiede qui i canali
    Sidechain::listChoices = [this] (const void* asking) { return engine.sidechainChoices (asking); };
    Sidechain::listNoteChoices = [this] (const void* asking) { return engine.noteChoices (asking); };

    viewport.setViewedComponent (&holder, false);
    viewport.setScrollBarsShown (false, true);
    viewport.setScrollBarThickness (8);
    addAndMakeVisible (viewport);

    addButton.setLookAndFeel (&FxLook::look());
    addButton.setTooltip ("Add an effect at the end of the chain");
    addButton.setWantsKeyboardFocus (false);
    addButton.onClick = [this] { showAddMenu (&addButton); };
    holder.addAndMakeVisible (addButton);

    topAddButton.setLookAndFeel (&FxLook::look());
    topAddButton.setTooltip ("Add an effect at the end of the chain");
    topAddButton.setWantsKeyboardFocus (false);
    topAddButton.onClick = [this] { showAddMenu (&topAddButton); };
    addChildComponent (topAddButton);
    holder.addMouseListener (this, false); // tasto destro sul vuoto

    startTimerHz (10);
}

EffectsView::~EffectsView()
{
    Sidechain::listChoices = nullptr;
    Sidechain::listNoteChoices = nullptr;
    holder.removeMouseListener (this);
    stopTimer();
    frames.clear();
}

void EffectsView::showTrack (int trackId)
{
    if (kind == Kind::track && index == trackId)
        return;

    kind = Kind::track;
    index = trackId;
    rebuild();
}

void EffectsView::showChannel (Kind newKind, int newIndex)
{
    kind = newKind;
    index = newIndex;
    rebuild();
}

EffectChain* EffectsView::chain() const
{
    switch (kind)
    {
        case Kind::track:
            if (auto* track = engine.findTrack (index))
                return &track->effects;
            break;

        case Kind::group:
            if (engine.isGroup (index))
                return &engine.getGroup (index).effects;
            break;

        case Kind::returnTrack:
            if (juce::isPositiveAndBelow (index, engine.getNumReturns()))
                return &engine.getReturn (index).effects;
            break;

        case Kind::master:
            return &engine.masterEffects;
    }

    return nullptr;
}

juce::String EffectsView::channelName() const
{
    switch (kind)
    {
        case Kind::track:
            if (const auto* track = std::as_const (engine).findTrack (index))
                return "Track \"" + track->midi.name + "\"";
            break;

        case Kind::group:
            if (engine.isGroup (index))
                return "Group \"" + engine.getGroup (index).name + "\"";
            break;

        case Kind::returnTrack:
            if (juce::isPositiveAndBelow (index, engine.getNumReturns()))
                return "Return " + AudioEngine::returnLetter (index);
            break;

        case Kind::master:
            return "Master";
    }

    return {};
}

void EffectsView::rebuild()
{
    frames.clear();
    shownIds.clear();
    shownChain = chain();

    if (shownChain != nullptr)
    {
        for (const auto& slot : shownChain->getSlots())
        {
            auto frame = std::make_unique<SlotFrame> (slot, [this] (int id) { showSlotMenu (id); });
            frame->onSizeChanged = [this] { layout(); };
            holder.addAndMakeVisible (*frame);
            shownIds.push_back (slot->id);
            frames.push_back (std::move (frame));
        }
    }

    addButton.setVisible (shownChain != nullptr);
    topAddButton.setVisible (shownChain != nullptr);
    layout();
    repaint();
}

void EffectsView::layout()
{
    auto x = 0;
    auto height = 0;

    for (auto& frame : frames)
    {
        frame->setTopLeftPosition (x, 0);
        x += frame->getWidth() + gap;
        height = std::max (height, frame->getHeight());
    }

    addButton.setBounds (x, 0, 90, std::max (60, height));
    holder.setSize (x + 90, std::max (std::max (60, height), viewport.getHeight() - 10));
}

void EffectsView::timerCallback()
{
    if (! isShowing())
        return;

    // La catena è cambiata (da qui, da un Annulla, da un brano aperto) o il canale non c'è più: si rifà
    std::vector<int> ids;
    const auto* current = chain();

    if (current != nullptr)
        for (const auto& slot : current->getSlots())
            ids.push_back (slot->id);

    if (current != shownChain || ids != shownIds)
        rebuild();

    for (auto& frame : frames)
        frame->refresh();
}

juce::PopupMenu EffectsView::addMenu (int position, const juce::String& header, bool withPaste)
{
    // Gli effetti per famiglia (EQ & Filter, Dynamics, Modulation...); una famiglia di uno solo sta nel menu
    juce::PopupMenu menu;

    if (withPaste)
        addPasteItem (menu, position);

    if (header.isNotEmpty())
        menu.addSectionHeader (header);

    for (const auto& category : Effects::categories())
    {
        juce::PopupMenu family;
        juce::String only;

        for (const auto& effectKind : Effects::all())
            if (effectKind.category == category)
            {
                family.addItem (effectKind.name, [this, type = effectKind.type, position] { addEffect (type, position); });
                only = family.getNumItems() == 1 ? effectKind.type : juce::String();
            }

        if (only.isNotEmpty())
            menu.addItem (Effects::nameOf (only), [this, only, position] { addEffect (only, position); });
        else
            menu.addSubMenu (category, family);
    }

    return menu;
}

void EffectsView::addEffect (const juce::String& type, int position)
{
    auto* target = chain();

    if (target == nullptr)
        return;

    auto* slot = target->add (type, position);

    // Un riverbero o un delay su un ritorno: tutto effetto (quanto se ne sente lo decide la mandata)
    if (slot != nullptr && kind == Kind::returnTrack && (type == "reverb" || type == "delay"))
        for (auto* parameter : slot->processor->getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter); ranged != nullptr && ranged->getParameterID() == "mix")
                ranged->setValueNotifyingHost (1.0f);

    rebuild();

    // Si mostra quello nuovo
    if (slot != nullptr)
        for (auto& frame : frames)
            if (frame->getSlotId() == slot->id)
                viewport.setViewPosition (frame->getWidth() > viewport.getWidth() ? frame->getX() : std::max (0, frame->getRight() - viewport.getWidth()), 0);
}

std::vector<EffectsView::CopiedEffect>& EffectsView::copied()
{
    static std::vector<CopiedEffect> clipboard;
    return clipboard;
}

EffectsView::CopiedEffect EffectsView::copyOf (const EffectChain::Slot& slot)
{
    CopiedEffect copy { slot.type, slot.on.load(), {} };
    slot.processor->getStateInformation (copy.state);
    return copy;
}

juce::String EffectsView::pasteName() const
{
    const auto& clipboard = copied();

    if (clipboard.empty())
        return {};

    if (clipboard.size() == 1)
        return Effects::nameOf (clipboard.front().type);

    return "the chain (" + juce::String ((int) clipboard.size()) + " effects)";
}

void EffectsView::paste (int position)
{
    auto* target = chain();

    if (target == nullptr || copied().empty())
        return;

    int lastId = -1;

    for (const auto& effect : copied())
    {
        if (auto* slot = target->add (effect.type, position))
        {
            slot->processor->setStateInformation (effect.state.getData(), (int) effect.state.getSize());
            slot->on.store (effect.on);
            lastId = slot->id;

            if (position >= 0)
                ++position;
        }
    }

    rebuild();

    for (auto& frame : frames)
        if (frame->getSlotId() == lastId)
            viewport.setViewPosition (frame->getWidth() > viewport.getWidth() ? frame->getX() : std::max (0, frame->getRight() - viewport.getWidth()), 0);
}

void EffectsView::pasteSettings (int slotId)
{
    auto* slot = chain() != nullptr ? chain()->find (slotId) : nullptr;

    if (slot == nullptr || copied().size() != 1 || copied().front().type != slot->type)
        return;

    const auto& effect = copied().front();
    slot->processor->setStateInformation (effect.state.getData(), (int) effect.state.getSize());
    rebuild(); // le manopole si rifanno con i valori nuovi
}

void EffectsView::addPasteItem (juce::PopupMenu& menu, int position)
{
    if (const auto name = pasteName(); name.isNotEmpty())
    {
        menu.addItem ("Paste " + name, [this, position] { paste (position); });
        menu.addSeparator();
    }
}

void EffectsView::showAddMenu (juce::Component* near)
{
    auto menu = addMenu (-1, "Add an effect at the end", true);
    menu.showMenuAsync (near != nullptr ? juce::PopupMenu::Options().withTargetComponent (near) : juce::PopupMenu::Options().withMousePosition());
}

void EffectsView::mouseDown (const juce::MouseEvent& event)
{
    // Tasto destro sul vuoto della pagina (non su un effetto: quelli hanno il loro menu)
    if (event.mods.isPopupMenu() && shownChain != nullptr && (event.eventComponent == this || event.eventComponent == &holder))
        showAddMenu();
}

void EffectsView::showSlotMenu (int slotId)
{
    auto* target = chain();
    auto* slot = target != nullptr ? target->find (slotId) : nullptr;

    if (slot == nullptr)
        return;

    const auto& slots = target->getSlots();
    const auto position = (int) (std::find_if (slots.begin(), slots.end(), [slotId] (const auto& s) { return s->id == slotId; }) - slots.begin());

    juce::PopupMenu menu;
    menu.addSectionHeader (Effects::nameOf (slot->type));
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
    menu.addSubMenu ("Add an effect after this", addMenu (position + 1));
    menu.addSeparator();

    // Copia e incolla, anche fra tracce diverse
    menu.addItem ("Copy the effect (with its settings)", [slot] { copied() = { copyOf (*slot) }; });
    menu.addItem ("Copy the whole chain (" + juce::String ((int) slots.size()) + (slots.size() == 1 ? " effect)" : " effects)"), [this]
    {
        if (auto* c = chain())
        {
            copied().clear();

            for (const auto& each : c->getSlots())
                copied().push_back (copyOf (*each));
        }
    });

    const auto name = pasteName();
    menu.addItem (name.isEmpty() ? juce::String ("Paste after this") : "Paste after this: " + name, name.isNotEmpty(), false,
                  [this, position] { paste (position + 1); });

    const auto sameType = copied().size() == 1 && copied().front().type == slot->type;
    menu.addItem ("Paste the settings here" + juce::String (sameType ? "" : " (copy a " + Effects::nameOf (slot->type) + " first)"),
                  sameType, false, [this, slotId] { pasteSettings (slotId); });
    menu.addSeparator();
    menu.addItem ("Remove the effect", [this, slotId]
    {
        if (auto* c = chain()) { c->remove (slotId); rebuild(); }
    });
    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

void EffectsView::paint (juce::Graphics& g)
{
    g.fillAll (SolColours::panel);
    g.setColour (SolColours::textDim);
    g.setFont (juce::FontOptions (12.0f));

    const auto title = getLocalBounds().removeFromTop (titleHeight).reduced (8, 0);

    if (shownChain == nullptr)
    {
        g.drawText ("Select a track: here you see its effects.", getLocalBounds(), juce::Justification::centred, false);
        return;
    }

    g.drawText ("Effects: " + channelName() + (shownChain->isEmpty() ? juce::String::fromUTF8 ("  \xc2\xb7  none: press + effect") : juce::String()),
                title, juce::Justification::centredLeft, true);
}

void EffectsView::resized()
{
    auto area = getLocalBounds();
    topAddButton.setBounds (area.removeFromTop (titleHeight).removeFromRight (90).reduced (4, 1));
    viewport.setBounds (area.reduced (6, 0));
    layout();
}
