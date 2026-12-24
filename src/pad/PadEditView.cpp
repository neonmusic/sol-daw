#include "PadEditView.h"
#include "SolPadProcessor.h"
#include "PadWavetables.h"
#include "PadDesign.h"
#include <map>

using namespace PadLook;

namespace
{
    juce::Rectangle<int> lastEditBounds; // dove era la finestra EDIT (finché Sol DAW è aperto)
    bool lastSimple = false;             // e se mostrava SIMPLE

    // Che cosa fa ogni macro, in due parole (sotto la manopola in SIMPLE)
    const juce::StringArray& macroCaptions()
    {
        static const juce::StringArray captions { "filter closes, darker waves", "more sub, an octave lower", "LFOs and orbit move more",
                                                  "wider unison, wandering pitch", "more breath, wind, brighter top", "bigger, longer reverb",
                                                  "reverb rising an octave, like light", "the sound stops in an endless cloud" };
        return captions;
    }

    const juce::StringArray& layerTypes()
    {
        static const juce::StringArray types { "Wavetable", "Analog", "Texture", "Depth" };
        return types;
    }

    // Le manopole di ogni strato: parametro e nome
    const std::array<std::vector<std::pair<const char*, const char*>>, 4>& layerKnobList()
    {
        static const std::array<std::vector<std::pair<const char*, const char*>>, 4> list {
            std::vector<std::pair<const char*, const char*>> { { "aOctave", "Octave" }, { "aSemi", "Semi" }, { "aFine", "Fine" },
                                                               { "aPosition", "Position" }, { "aSweep", "Sweep" }, { "aSweepTime", "Time" },
                                                               { "aWarp", "Warp" }, { "aLevel", "Level" }, { "aPan", "Pan" } },
            { { "bOctave", "Octave" }, { "bSemi", "Semi" }, { "bFine", "Fine" }, { "bPulse", "Pulse" }, { "bDrift", "Drift" },
              { "bLevel", "Level" }, { "bPan", "Pan" } },
            { { "cTone", "Tone" }, { "cMotion", "Motion" }, { "cKey", "Key" }, { "cLevel", "Level" }, { "cPan", "Pan" } },
            { { "dOctave", "Octave" }, { "dFifth", "Fifth" }, { "dWarmth", "Warmth" }, { "dLevel", "Level" } } };
        return list;
    }

    const char* browserParameter (int layer)
    {
        static const char* ids[] { "aTable", "bShape", "cType", "dShape" };
        return ids[juce::jlimit (0, 3, layer)];
    }

    void layoutKnobRow (std::vector<juce::Component*> knobs, juce::Rectangle<int> row, int knobWidth)
    {
        const auto total = knobWidth * (int) knobs.size();
        auto x = row.getX() + std::max (0, (row.getWidth() - total) / 2);

        for (auto* knob : knobs)
        {
            knob->setBounds (x, row.getY(), knobWidth, row.getHeight());
            x += knobWidth;
        }
    }
}

//==============================================================================

const juce::StringArray& PadLayerStrip::names()
{
    static const juce::StringArray list { juce::String::fromUTF8 ("A \xc2\xb7 Wave"), juce::String::fromUTF8 ("B \xc2\xb7 Analog"),
                                          juce::String::fromUTF8 ("C \xc2\xb7 Texture"), juce::String::fromUTF8 ("D \xc2\xb7 Depth") };
    return list;
}

PadLayerStrip::PadLayerStrip (SolPadProcessor& padToShow, int layerIndex) : pad (padToShow), layer (layerIndex)
{
    setTooltip ("Click to edit this layer. M: mute, S: solo, drag the bar for its level. Right-click for more");
    startTimerHz (10);
}

juce::Rectangle<float> PadLayerStrip::ledArea() const  { return { 6.0f, 4.0f, 12.0f, 14.0f }; }
juce::Rectangle<float> PadLayerStrip::muteArea() const { return { 6.0f, (float) getHeight() - 18.0f, 16.0f, 13.0f }; }
juce::Rectangle<float> PadLayerStrip::soloArea() const { return { 25.0f, (float) getHeight() - 18.0f, 16.0f, 13.0f }; }
juce::Rectangle<float> PadLayerStrip::barArea() const  { return { 47.0f, (float) getHeight() - 14.0f, (float) getWidth() - 54.0f, 5.0f }; }

void PadLayerStrip::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat().reduced (0.5f);
    const auto prefix = prefixOf (layer);
    const auto on = parameter (pad, prefix + "On") >= 0.5f;
    const auto solo = juce::roundToInt (parameter (pad, "solo")) == layer + 1;

    if (selected)
    {
        g.setColour (red.withAlpha (0.25f));
        g.drawRect (area.expanded (1.5f), 2.0f);
        g.setGradientFill (juce::ColourGradient (red.withAlpha (0.25f), area.getX(), 0.0f, juce::Colour (0xff100e14), area.getRight(), 0.0f, false));
    }
    else
    {
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff1a1620), 0.0f, area.getY(), juce::Colour (0xff100e14), 0.0f, area.getBottom(), false));
    }

    g.fillRect (area);
    g.setColour (selected ? redDark : line);
    g.drawRect (area, 1.0f);

    paintLed (g, ledArea(), on);
    g.setFont (juce::FontOptions (12.0f));
    g.setColour (on ? text : textDim);
    g.drawText (names()[layer], juce::Rectangle<float> (22.0f, 2.0f, area.getWidth() - 24.0f, 18.0f), juce::Justification::centredLeft, false);

    auto smallButton = [&g] (juce::Rectangle<float> box, const char* letter, bool lit, juce::Colour colour)
    {
        if (lit)
        {
            g.setColour (colour.withAlpha (0.3f));
            g.fillRect (box.expanded (1.0f));
            g.setColour (colour);
            g.fillRect (box);
        }

        g.setColour (lit ? colour : juce::Colour (0xff3a3242));
        g.drawRect (box, 1.0f);
        g.setFont (juce::FontOptions (10.0f));
        g.setColour (lit ? juce::Colours::white : textDim);
        g.drawText (letter, box, juce::Justification::centred, false);
    };

    smallButton (muteArea(), "M", ! on, redDark);
    smallButton (soloArea(), "S", solo, violetDark);

    const auto bar = barArea();
    g.setColour (juce::Colour (0xff2a2430));
    g.fillRect (bar);
    const auto fill = bar.withWidth (bar.getWidth() * parameter (pad, prefix + "Level"));
    g.setColour (red.withAlpha (0.3f));
    g.fillRect (fill.expanded (0.0f, 1.5f));
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff7a0c14), fill.getX(), 0.0f, red, bar.getRight(), 0.0f, false));
    g.fillRect (fill);
}

void PadLayerStrip::mouseDown (const juce::MouseEvent& event)
{
    const auto prefix = prefixOf (layer);

    if (event.mods.isPopupMenu())
    {
        showMenu();
        return;
    }

    if (ledArea().expanded (3.0f).contains (event.position) || muteArea().expanded (2.0f).contains (event.position))
    {
        setParameter (pad, prefix + "On", parameter (pad, prefix + "On") >= 0.5f ? 0.0f : 1.0f);
        return;
    }

    if (soloArea().expanded (2.0f).contains (event.position))
    {
        setParameter (pad, "solo", juce::roundToInt (parameter (pad, "solo")) == layer + 1 ? 0.0f : (float) (layer + 1));
        return;
    }

    if (barArea().expanded (2.0f, 6.0f).contains (event.position))
    {
        draggingLevel = true;

        if (auto* p = pad.parameters.getParameter (prefix + "Level"))
            p->beginChangeGesture();

        mouseDrag (event);
        return;
    }

    if (onSelect != nullptr)
        onSelect (layer);
}

void PadLayerStrip::mouseDrag (const juce::MouseEvent& event)
{
    if (! draggingLevel)
        return;

    const auto bar = barArea();

    if (auto* p = pad.parameters.getParameter (prefixOf (layer) + "Level"))
        p->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, (event.position.x - bar.getX()) / bar.getWidth()));

    repaint();
}

void PadLayerStrip::mouseUp (const juce::MouseEvent&)
{
    if (! draggingLevel)
        return;

    draggingLevel = false;

    if (auto* p = pad.parameters.getParameter (prefixOf (layer) + "Level"))
        p->endChangeGesture();
}

void PadLayerStrip::showMenu()
{
    const auto prefix = prefixOf (layer);
    const auto on = parameter (pad, prefix + "On") >= 0.5f;
    const auto solo = juce::roundToInt (parameter (pad, "solo")) == layer + 1;

    juce::PopupMenu menu;
    menu.setLookAndFeel (&padLook());
    menu.addItem ("Edit this layer", [this] { if (onSelect != nullptr) onSelect (layer); });
    menu.addItem (on ? "Mute" : "Unmute", [this, prefix, on] { setParameter (pad, prefix + "On", on ? 0.0f : 1.0f); });
    menu.addItem (solo ? "Stop solo" : "Solo", [this, solo] { setParameter (pad, "solo", solo ? 0.0f : (float) (layer + 1)); });
    menu.addItem ("Level back to default", [this, prefix]
    {
        if (auto* p = pad.parameters.getParameter (prefix + "Level"))
            setParameter (pad, prefix + "Level", p->convertFrom0to1 (p->getDefaultValue()));
    });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this));
}

//==============================================================================

PadGenerateBar::PadGenerateBar (SolPadProcessor& padToChange, bool withAmount) : pad (padToChange), showAmount (withAmount)
{
    styleButton.setWantsKeyboardFocus (false);
    styleButton.setTooltip ("The style GENERATE makes");
    styleButton.onClick = [this]
    {
        juce::PopupMenu menu;
        menu.setLookAndFeel (&padLook());
        menu.addSectionHeader ("GENERATE makes a pad of this style");

        for (const auto& style : PadDesign::styles())
            menu.addItem (style, true, style == pad.getGenerateStyle(), [this, style]
            {
                pad.setGenerateStyle (style);
                refreshStyle();
            });

        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&styleButton));
    };

    generateButton.setTooltip ("A brand-new pad of the chosen style, every time different");
    mutateButton.setTooltip ("The pad you have, moved a little in a new direction (Amount: how much)");
    generateButton.setWantsKeyboardFocus (false);
    mutateButton.setWantsKeyboardFocus (false);
    generateButton.onClick = [this]
    {
        pad.generate();

        if (onSoundChanged != nullptr)
            onSoundChanged();
    };
    mutateButton.onClick = [this]
    {
        pad.mutate ((float) amount.getValue());

        if (onSoundChanged != nullptr)
            onSoundChanged();
    };

    amount.setRange (0.05, 1.0, 0.01);
    amount.setValue (0.3, juce::dontSendNotification);
    amount.textFromValueFunction = [] (double value) { return "Amount " + juce::String (juce::roundToInt (value * 100.0)) + " %"; };
    amount.updateText();
    amount.setColour (juce::Slider::trackColourId, violetDark.withAlpha (0.7f));
    amount.setColour (juce::Slider::backgroundColourId, juce::Colour (0xff141019));
    amount.setColour (juce::Slider::textBoxOutlineColourId, juce::Colour (0xff33293d));
    amount.setColour (juce::Slider::textBoxTextColourId, violetPale);
    amount.setWantsKeyboardFocus (false);
    amount.setTooltip ("How much MUTATE changes the sound: 10 % a touch, 100 % almost a new pad");

    for (auto* child : std::initializer_list<juce::Component*> { &styleButton, &generateButton, &mutateButton })
        addAndMakeVisible (child);

    addChildComponent (amount);
    amount.setVisible (showAmount);
    refreshStyle();
}

void PadGenerateBar::refreshStyle()
{
    styleButton.setButtonText (pad.getGenerateStyle().toUpperCase() + juce::String::fromUTF8 (" \xe2\x96\xbe"));
}

void PadGenerateBar::resized()
{
    auto area = getLocalBounds().reduced (0, 7);
    styleButton.setBounds (area.removeFromLeft (92));
    area.removeFromLeft (6);
    generateButton.setBounds (area.removeFromLeft (96));
    area.removeFromLeft (6);
    mutateButton.setBounds (area.removeFromLeft (86));

    if (showAmount)
    {
        area.removeFromLeft (6);
        amount.setBounds (area.removeFromLeft (104));
    }
}

//==============================================================================

PadEditView::SoundBar::SoundBar (SolPadProcessor& padToShow) : pad (padToShow)
{
    previous.setButtonText (juce::String::fromUTF8 ("\xe2\x97\x80"));
    next.setButtonText (juce::String::fromUTF8 ("\xe2\x96\xb6"));

    for (auto* button : { &previous, &next, &name })
    {
        button->setWantsKeyboardFocus (false);
        button->setColour (juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
        button->setColour (juce::ComboBox::outlineColourId, juce::Colours::transparentBlack);
        button->setColour (juce::TextButton::textColourOffId, textDim);
        addAndMakeVisible (*button);
    }

    name.setColour (juce::TextButton::textColourOffId, juce::Colours::white);
    previous.setTooltip ("Previous sound");
    next.setTooltip ("Next sound");
    name.setTooltip ("All the sounds, by style");
    previous.onClick = [this] { step (-1); };
    next.onClick = [this] { step (1); };
    name.onClick = [this] { showMenu(); };
    refresh();
}

void PadEditView::SoundBar::refresh()
{
    name.setButtonText (pad.getSoundName());
}

void PadEditView::SoundBar::step (int direction)
{
    const auto count = (int) SolPadProcessor::factorySounds().size();
    const auto now = pad.factoryIndex();
    pad.useFactorySound (((now < 0 ? 0 : now + direction) % count + count) % count);
    refresh();
}

void PadEditView::SoundBar::showMenu()
{
    juce::PopupMenu menu;
    menu.setLookAndFeel (&padLook());
    std::map<juce::String, juce::PopupMenu> styles;
    auto order = PadDesign::styles();
    const auto& sounds = SolPadProcessor::factorySounds();
    const auto now = pad.factoryIndex();

    for (size_t i = 0; i < sounds.size(); ++i)
    {
        if (! order.contains (sounds[i].style))
            order.add (sounds[i].style);

        styles[sounds[i].style].addItem (sounds[i].name, true, (int) i == now, [this, i]
        {
            pad.useFactorySound ((int) i);
            refresh();
        });
    }

    // Gli ultimi suoni di GENERATE e MUTATE (il primo è quello da cui sei partito)
    if (const auto& history = pad.getHistory(); ! history.empty())
    {
        menu.addSectionHeader ("Last sounds");

        for (size_t i = 0; i < history.size(); ++i)
            menu.addItem (juce::String ((int) i + 1) + "   " + history[i].name, true, history[i].name == pad.getSoundName(), [this, i]
            {
                pad.recall ((int) i);
                refresh();
            });

        menu.addSectionHeader ("Sol Pad sounds");
    }

    for (const auto& style : order)
        menu.addSubMenu (style + " (" + juce::String (styles[style].getNumItems()) + ")", styles[style], true, nullptr,
                         now >= 0 && sounds[(size_t) now].style == style);

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&name));
}

void PadEditView::SoundBar::paint (juce::Graphics& g)
{
    paintLogo (g, { 2.0f, 9.0f, 30.0f, 20.0f });

    juce::Font font (juce::FontOptions (15.0f, juce::Font::bold));
    font.setExtraKerningFactor (0.2f);
    g.setFont (font);
    g.setColour (red.withAlpha (0.35f));
    g.drawText ("SOL PAD", juce::Rectangle<float> (40.0f, 0.0f, 100.0f, (float) getHeight()).translated (0.0f, 0.5f), juce::Justification::centredLeft, false);
    g.setColour (juce::Colours::white);
    g.drawText ("SOL", juce::Rectangle<float> (40.0f, 0.0f, 100.0f, (float) getHeight()), juce::Justification::centredLeft, false);
    g.setColour (red);
    g.drawText ("PAD", juce::Rectangle<float> (40.0f + juce::GlyphArrangement::getStringWidth (font, "SOL "), 0.0f, 60.0f, (float) getHeight()),
                juce::Justification::centredLeft, false);

    // Sotto il nome: la linea rossa con il riflesso
    const auto underline = name.getBounds().toFloat().withTrimmedTop ((float) name.getHeight() - 1.0f);
    g.setGradientFill (juce::ColourGradient (red.withAlpha (0.15f), 0.0f, underline.getY() - 14.0f, red.withAlpha (0.0f), 0.0f, underline.getY(), false));
    g.fillRect (name.getBounds().toFloat().withTrimmedTop ((float) name.getHeight() - 14.0f));
    g.setColour (redDark);
    g.fillRect (underline);
}

void PadEditView::SoundBar::resized()
{
    auto area = getLocalBounds().withTrimmedLeft (130);
    previous.setBounds (area.removeFromLeft (26).reduced (0, 6));
    name.setBounds (area.removeFromLeft (std::min (240, area.getWidth() - 26)).reduced (2, 6));
    next.setBounds (area.removeFromLeft (26).reduced (0, 6));
}

//==============================================================================
// L'elenco a destra dello schermo: le tabelle di A, le onde di B, i rumori di C, le forme di D

class PadEditView::LayerBrowser final : public juce::Component
{
public:
    explicit LayerBrowser (SolPadProcessor& padToShow) : pad (padToShow) {}

    void setLayer (int newLayer)
    {
        layer = newLayer;
        attachment.reset();

        if (auto* p = pad.parameters.getParameter (browserParameter (layer)))
        {
            attachment = std::make_unique<juce::ParameterAttachment> (*p, [this] (float) { repaint(); }, nullptr);
            choice = dynamic_cast<juce::AudioParameterChoice*> (p);
        }

        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat();
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff0b090e), 0.0f, 0.0f, juce::Colour (0xff120f16), 0.0f, area.getBottom(), false));
        g.fillRect (area);
        g.setColour (line);
        g.drawRect (area, 1.0f);

        static const juce::StringArray headers { "TABLES", "WAVES", "TEXTURES", "SHAPES" };
        juce::Font font (juce::FontOptions (10.5f, juce::Font::bold));
        font.setExtraKerningFactor (0.15f);
        g.setFont (font);
        g.setColour (red);
        g.drawText (headers[layer], area.reduced (8.0f, 0.0f).withHeight (22.0f), juce::Justification::centredLeft, false);

        if (choice == nullptr)
            return;

        const auto now = choice->getIndex();
        g.setFont (juce::FontOptions (11.5f));

        for (int i = 0; i < choice->choices.size(); ++i)
        {
            const auto row = rowArea (i);

            if (i == now)
            {
                g.setGradientFill (juce::ColourGradient (red.withAlpha (0.45f), row.getX(), 0.0f, red.withAlpha (0.0f), row.getRight(), 0.0f, false));
                g.fillRect (row);
                g.setColour (red);
                g.fillRect (row.withWidth (2.0f));
            }
            else if (i == hovered)
            {
                g.setColour (juce::Colours::white.withAlpha (0.05f));
                g.fillRect (row);
            }

            g.setColour (i == now ? juce::Colours::white : juce::Colour (0xffb9b0c6));
            g.drawText (choice->choices[i], row.withTrimmedLeft (8.0f), juce::Justification::centredLeft, true);
        }
    }

    void mouseMove (const juce::MouseEvent& event) override
    {
        const auto row = rowAt (event.position);

        if (row != hovered)
        {
            hovered = row;
            repaint();
        }
    }

    void mouseExit (const juce::MouseEvent&) override
    {
        hovered = -1;
        repaint();
    }

    void mouseDown (const juce::MouseEvent& event) override
    {
        if (const auto row = rowAt (event.position); row >= 0 && attachment != nullptr)
            attachment->setValueAsCompleteGesture ((float) row);
    }

private:
    juce::Rectangle<float> rowArea (int index) const
    {
        return { 1.0f, 24.0f + (float) index * 18.0f, (float) getWidth() - 2.0f, 18.0f };
    }

    int rowAt (juce::Point<float> where) const
    {
        if (choice == nullptr)
            return -1;

        for (int i = 0; i < choice->choices.size(); ++i)
            if (rowArea (i).contains (where))
                return i;

        return -1;
    }

    SolPadProcessor& pad;
    int layer = 0, hovered = -1;
    juce::AudioParameterChoice* choice = nullptr;
    std::unique_ptr<juce::ParameterAttachment> attachment;
};

//==============================================================================
// Un LFO: Rate (o la durata in battute con SYNC), Amount, la forma, SYNC, il bersaglio e lo schermo

class PadEditView::LfoUnit final : public juce::Component,
                                   private juce::Timer
{
public:
    LfoUnit (SolPadProcessor& padToMove, int lfo) : pad (padToMove), index (lfo)
    {
        const auto prefix = "lfo" + juce::String (lfo + 1);
        rate = std::make_unique<Knob> (pad, prefix + "Rate", "Rate");
        amount = std::make_unique<Knob> (pad, prefix + "Amount", "Amount");
        division = std::make_unique<ChoiceBox> (pad, prefix + "Division");
        shape = std::make_unique<ChoiceBox> (pad, prefix + "Shape");
        target = std::make_unique<ChoiceBox> (pad, prefix + "Target", juce::String::fromUTF8 ("\xe2\x86\x92 "));
        sync = std::make_unique<Toggle> (pad, prefix + "Sync", "SYNC", true);
        display = std::make_unique<LfoDisplay> (pad, lfo);

        for (auto* child : std::initializer_list<juce::Component*> { rate.get(), amount.get(), division.get(), shape.get(), target.get(),
                                                                     sync.get(), display.get() })
            addAndMakeVisible (child);

        timerCallback();
        startTimerHz (10);
    }

    void paint (juce::Graphics& g) override
    {
        const auto chip = juce::Rectangle<float> (0.0f, 0.0f, 54.0f, 20.0f);
        g.setGradientFill (juce::ColourGradient (redDeep, 0.0f, 0.0f, juce::Colour (0xff2a070c), 0.0f, chip.getBottom(), false));
        g.fillRect (chip);
        g.setColour (redDark);
        g.drawRect (chip, 1.0f);
        g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
        g.setColour (juce::Colours::white);
        g.drawText ("LFO " + juce::String (index + 1), chip, juce::Justification::centred, false);
    }

    void resized() override
    {
        auto area = getLocalBounds();
        auto left = area.removeFromLeft (110);
        left.removeFromTop (24);
        auto knobs = left.removeFromTop (58);

        if (sync->isOn())
        {
            division->setBounds (knobs.removeFromLeft (56).withSizeKeepingCentre (54, 22));
        }
        else
        {
            rate->setBounds (knobs.removeFromLeft (56));
        }

        amount->setBounds (knobs.removeFromLeft (54));
        area.removeFromLeft (6);
        auto boxes = area.removeFromLeft (104);
        shape->setBounds (boxes.removeFromTop (22));
        boxes.removeFromTop (5);
        sync->setBounds (boxes.removeFromTop (22));
        boxes.removeFromTop (5);
        target->setBounds (boxes.removeFromTop (22));
        area.removeFromLeft (8);
        display->setBounds (area);
    }

private:
    void timerCallback() override
    {
        const auto synced = sync->isOn();

        if (synced != division->isVisible() || synced == rate->isVisible())
        {
            division->setVisible (synced);
            rate->setVisible (! synced);
            resized();
        }
    }

    SolPadProcessor& pad;
    int index;
    std::unique_ptr<Knob> rate, amount;
    std::unique_ptr<ChoiceBox> division, shape, target;
    std::unique_ptr<Toggle> sync;
    std::unique_ptr<LfoDisplay> display;
};

//==============================================================================
// Una riga di EFFECTS: la luce, il nome; un clic sul nome apre le sue manopole

namespace
{
    class EffectKnobs final : public juce::Component
    {
    public:
        EffectKnobs (SolPadProcessor& pad, int effect)
        {
            auto addBox = [this, &pad] (const char* id, const juce::String& prefix = {})
            {
                boxes.push_back (std::make_unique<ChoiceBox> (pad, id, prefix));
                addAndMakeVisible (*boxes.back());
            };

            auto addToggle = [this, &pad] (const char* id, const char* label)
            {
                toggles.push_back (std::make_unique<Toggle> (pad, id, label, true));
                addAndMakeVisible (*toggles.back());
            };

            auto addKnob = [this, &pad] (const char* id, const char* name)
            {
                knobs.push_back (std::make_unique<Knob> (pad, id, name));
                addAndMakeVisible (*knobs.back());
            };

            switch (effect)
            {
                case 0:
                    title = "CHORUS";
                    addBox ("chorusMode", "Mode ");
                    addKnob ("chorusRate", "Rate");
                    addKnob ("chorusDepth", "Depth");
                    addKnob ("chorusMix", "Mix");
                    break;

                case 1:
                    title = "TAPE DELAY";
                    addBox ("delayDivision");
                    addToggle ("delaySync", "SYNC");
                    addToggle ("delayPingPong", "PING-PONG");
                    addKnob ("delayTime", "Time");
                    addKnob ("delayFeedback", "Feedback");
                    addKnob ("delayTone", "Tone");
                    addKnob ("delayMix", "Mix");
                    break;

                case 2:
                default:
                    title = "HUGE SPACE";
                    addBox ("spaceType");
                    addKnob ("spaceSize", "Size");
                    addKnob ("spaceDamp", "Damp");
                    addKnob ("spaceMix", "Mix");
                    break;
            }

            setSize (std::max (250, 30 + 56 * (int) knobs.size()), 140);
        }

        void paint (juce::Graphics& g) override
        {
            paintBackground (g, getLocalBounds().toFloat());
            paintPanel (g, getLocalBounds().toFloat().reduced (2.0f), title);
        }

        void resized() override
        {
            auto area = getLocalBounds().reduced (10);
            area.removeFromTop (22);
            auto top = area.removeFromTop (22);

            for (auto& box : boxes)
                box->setBounds (top.removeFromLeft (100).reduced (2, 0));

            for (auto& toggle : toggles)
                toggle->setBounds (top.removeFromLeft (84).reduced (2, 0));

            area.removeFromTop (8);
            std::vector<juce::Component*> row;

            for (auto& knob : knobs)
                row.push_back (knob.get());

            layoutKnobRow (row, area, 56);
        }

    private:
        juce::String title;
        std::vector<std::unique_ptr<ChoiceBox>> boxes;
        std::vector<std::unique_ptr<Toggle>> toggles;
        std::vector<std::unique_ptr<Knob>> knobs;
    };
}

class PadEditView::EffectRow final : public juce::Component,
                                     public juce::SettableTooltipClient
{
public:
    EffectRow (SolPadProcessor& padToShow, int effectIndex, const char* parameterId, const juce::String& effectName)
        : pad (padToShow), effect (effectIndex), name (effectName), led (padToShow, parameterId)
    {
        addAndMakeVisible (led);
        setTooltip ("Click the name for its knobs; the light turns it on or off");
    }

    void paint (juce::Graphics& g) override
    {
        g.setFont (juce::FontOptions (12.5f));
        g.setColour (led.isOn() ? text : textDim);
        g.drawText (name, getLocalBounds().withTrimmedLeft (20), juce::Justification::centredLeft, false);

        if (isMouseOver())
        {
            g.setColour (violet.withAlpha (0.6f));
            g.drawText (juce::String::fromUTF8 ("\xe2\x80\xa6"), getLocalBounds(), juce::Justification::centredRight, false);
        }
    }

    void resized() override { led.setBounds (0, 0, 16, getHeight()); }
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override  { repaint(); }

    void mouseDown (const juce::MouseEvent&) override
    {
        auto knobs = std::make_unique<EffectKnobs> (pad, effect);
        auto* parent = getTopLevelComponent();
        juce::CallOutBox::launchAsynchronously (std::move (knobs), parent->getLocalArea (this, getLocalBounds()), parent);
    }

private:
    SolPadProcessor& pad;
    int effect;
    juce::String name;
    Led led;
};

//==============================================================================

PadEditView::PadEditView (SolPadProcessor& padToEdit) : pad (padToEdit)
{
    setLookAndFeel (&padLook());

    soundBar = std::make_unique<SoundBar> (pad);
    generateBar = std::make_unique<PadGenerateBar> (pad, true);
    generateBar->onSoundChanged = [this] { soundBar->refresh(); };
    addAndMakeVisible (*generateBar);
    meter = std::make_unique<Meter> (pad);
    blend = std::make_unique<BlendPad> (pad);
    addAndMakeVisible (*soundBar);
    addAndMakeVisible (*meter);
    addAndMakeVisible (*blend);

    for (int i = 0; i < 4; ++i)
    {
        strips.push_back (std::make_unique<PadLayerStrip> (pad, i));
        strips.back()->onSelect = [this] (int layer) { selectLayer (layer); };
        addAndMakeVisible (*strips.back());
    }

    voiceMode = std::make_unique<ChoiceBox> (pad, "voiceMode");
    unison = std::make_unique<ChoiceBox> (pad, "unison", "Unison ");
    chord = std::make_unique<ChoiceBox> (pad, "chord");
    filterType = std::make_unique<ChoiceBox> (pad, "filterType");
    hold = std::make_unique<Toggle> (pad, "hold", "HOLD");
    holdBelow = std::make_unique<Toggle> (pad, "hold", "HOLD");

    for (auto* child : std::initializer_list<juce::Component*> { voiceMode.get(), unison.get(), chord.get(), filterType.get(), hold.get(),
                                                                 holdBelow.get() })
        addAndMakeVisible (child);

    auto makeKnobs = [this] (std::vector<std::unique_ptr<Knob>>& into, std::initializer_list<std::pair<const char*, const char*>> list)
    {
        for (const auto& [id, name] : list)
        {
            into.push_back (std::make_unique<Knob> (pad, id, name));
            addAndMakeVisible (*into.back());
        }
    };

    makeKnobs (voiceKnobs, { { "glide", "Glide" }, { "velocity", "Vel" } });
    makeKnobs (unisonKnobs, { { "detune", "Detune" }, { "spread", "Spread" } });
    makeKnobs (filterKnobs, { { "cutoff", "Cutoff" }, { "resonance", "Reso" }, { "filterEnv", "Env" }, { "keyTrack", "Key" } });
    makeKnobs (ampKnobs, { { "attack", "Attack" }, { "decay", "Decay" }, { "sustain", "Sustain" }, { "release", "Release" } });

    display = std::make_unique<WaveDisplay> (pad);
    browser = std::make_unique<LayerBrowser> (pad);
    addAndMakeVisible (*display);
    addAndMakeVisible (*browser);

    for (size_t layer = 0; layer < 4; ++layer)
        for (const auto& [id, name] : layerKnobList()[layer])
        {
            layerKnobs[layer].push_back (std::make_unique<Knob> (pad, id, name, juce::String (id) == "aPosition"));
            addChildComponent (*layerKnobs[layer].back());
        }

    effects.push_back (std::make_unique<EffectRow> (pad, 0, "chorusOn", "Chorus"));
    effects.push_back (std::make_unique<EffectRow> (pad, 1, "delayOn", "Tape Delay"));
    effects.push_back (std::make_unique<EffectRow> (pad, 2, "spaceOn", "Huge Space"));

    for (auto& row : effects)
        addAndMakeVisible (*row);

    for (int i = 0; i < 2; ++i)
    {
        lfos.push_back (std::make_unique<LfoUnit> (pad, i));
        addAndMakeVisible (*lfos.back());
    }

    pitchWheel = std::make_unique<Wheel> (pad, true);
    modWheel = std::make_unique<Wheel> (pad, false);
    keyboard = std::make_unique<Keyboard> (pad);
    volume = std::make_unique<Knob> (pad, "volume", "Volume");

    for (auto* child : std::initializer_list<juce::Component*> { pitchWheel.get(), modWheel.get(), keyboard.get(), volume.get() })
        addAndMakeVisible (child);

    // SIMPLE / EDIT, e le due schede di MOTION
    simpleView = std::make_unique<PadSimpleView> (pad);
    evolvePanel = std::make_unique<PadEvolvePanel> (pad);
    addChildComponent (*simpleView);
    addChildComponent (*evolvePanel);

    for (auto* chip : { &simpleButton, &editButton, &lfoTab, &evolveTab })
    {
        chip->setWantsKeyboardFocus (false);
        addAndMakeVisible (*chip);
    }

    simpleButton.setTooltip ("The 8 macros, BLEND and EVOLVE: play and colour the pad");
    editButton.setTooltip ("Everything: the four layers, filter, amp, motion, effects");
    simpleButton.onClick = [this] { showSimple (true); };
    editButton.onClick = [this] { showSimple (false); };
    lfoTab.onClick = [this] { motionTab = 0; refreshVisibility(); };
    evolveTab.onClick = [this] { motionTab = 1; refreshVisibility(); };

    selectLayer (0);
    setSize (1000, 680);
    showSimple (lastSimple);
    startTimerHz (4);
}

void PadEditView::showSimple (bool shouldShowSimple)
{
    simple = shouldShowSimple;
    lastSimple = simple;
    refreshVisibility();
    resized();
    repaint();
}

// Che cosa si vede: in SIMPLE solo la barra in alto e la vista semplice; in EDIT tutto il resto (dello strato scelto
// le sue manopole, di MOTION la scheda scelta)
void PadEditView::refreshVisibility()
{
    const std::vector<juce::Component*> always { soundBar.get(), generateBar.get(), meter.get(), &simpleButton, &editButton };

    for (auto* child : getChildren())
        if (std::find (always.begin(), always.end(), child) == always.end())
            child->setVisible (! simple);

    for (size_t i = 0; i < layerKnobs.size(); ++i)
        for (auto& knob : layerKnobs[i])
            knob->setVisible (! simple && (int) i == selectedLayer);

    for (auto& lfo : lfos)
        lfo->setVisible (! simple && motionTab == 0);

    evolvePanel->setVisible (! simple && motionTab == 1);
    simpleView->setVisible (simple);
    simpleButton.setToggleState (simple, juce::dontSendNotification);
    editButton.setToggleState (! simple, juce::dontSendNotification);
    lfoTab.setToggleState (motionTab == 0, juce::dontSendNotification);
    evolveTab.setToggleState (motionTab == 1, juce::dontSendNotification);
}

PadEditView::~PadEditView()
{
    setLookAndFeel (nullptr);
}

void PadEditView::selectLayer (int layer)
{
    selectedLayer = juce::jlimit (0, 3, layer);
    layerLed.reset (new Led (pad, PadLayerStrip::prefixOf (selectedLayer) + "On"));
    addAndMakeVisible (*layerLed);

    for (size_t i = 0; i < strips.size(); ++i)
        strips[i]->setSelected ((int) i == selectedLayer);

    if (simpleView != nullptr)
        refreshVisibility();

    display->setLayer (selectedLayer);
    browser->setLayer (selectedLayer);
    resized();
    repaint();
}

void PadEditView::timerCallback()
{
    soundBar->refresh();
    repaint (topBar.toNearestInt());
}

void PadEditView::paint (juce::Graphics& g)
{
    paintBackground (g, getLocalBounds().toFloat());
    g.setColour (redDark);
    g.drawRect (getLocalBounds().toFloat(), 1.0f);

    if (simple)
        return;

    paintPanel (g, layersPanel, "LAYERS");
    paintPanel (g, voicePanel, "VOICE");
    paintPanel (g, unisonPanel, "UNISON");
    paintPanel (g, chordPanel, "CHORD");
    paintPanel (g, layerPanel, "     LAYER " + PadLayerStrip::names()[selectedLayer].toUpperCase(), true);
    paintPanel (g, filterPanel, "FILTER");
    paintPanel (g, ampPanel, "AMP");
    paintPanel (g, effectsPanel, "EFFECTS");
    paintPanel (g, motionPanel, "MOTION");

    // Il tipo dello strato, in alto a destra del pannello
    const auto type = juce::Rectangle<float> (layerPanel.getRight() - 96.0f, layerPanel.getY() + 4.0f, 88.0f, 18.0f);
    g.setColour (violetDark.withAlpha (0.4f));
    g.drawRect (type.expanded (1.5f), 2.0f);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff2c1748), 0.0f, type.getY(), juce::Colour (0xff160b26), 0.0f, type.getBottom(), false));
    g.fillRect (type);
    g.setColour (violetDark);
    g.drawRect (type, 1.0f);
    g.setFont (juce::FontOptions (11.0f));
    g.setColour (violetPale);
    g.drawText (layerTypes()[selectedLayer], type, juce::Justification::centred, false);


}

void PadEditView::resized()
{
    auto area = getLocalBounds().reduced (8);
    constexpr int gap = 7;

    topBar = area.removeFromTop (40).toFloat();
    auto top = topBar.toNearestInt();
    meter->setBounds (top.removeFromRight (50).withSizeKeepingCentre (50, 16));
    top.removeFromRight (12);
    generateBar->setBounds (top.removeFromRight (402));
    top.removeFromRight (8);
    editButton.setBounds (top.removeFromRight (56).reduced (0, 9));
    top.removeFromRight (4);
    simpleButton.setBounds (top.removeFromRight (62).reduced (0, 9));
    top.removeFromRight (6);
    soundBar->setBounds (top);
    area.removeFromTop (6);

    if (simpleView != nullptr)
        simpleView->setBounds (area);

    // La tastiera con le rotelle, HOLD e il volume
    auto keys = area.removeFromBottom (92);
    area.removeFromBottom (gap);
    pitchWheel->setBounds (keys.removeFromLeft (16));
    keys.removeFromLeft (5);
    modWheel->setBounds (keys.removeFromLeft (16));
    keys.removeFromLeft (gap);
    auto side = keys.removeFromRight (74);
    keys.removeFromRight (gap);
    keyboard->setBounds (keys);
    holdBelow->setBounds (side.removeFromTop (24));
    volume->setBounds (side.withTrimmedTop (4));

    // MOTION
    auto motion = area.removeFromBottom (140);
    area.removeFromBottom (gap);
    motionPanel = motion.toFloat();
    motion = motion.reduced (10, 6);
    auto tabs = motion.removeFromTop (22).withTrimmedLeft (78);
    lfoTab.setBounds (tabs.removeFromLeft (68).reduced (0, 2));
    tabs.removeFromLeft (4);
    evolveTab.setBounds (tabs.removeFromLeft (68).reduced (0, 2));
    if (evolvePanel != nullptr)
        evolvePanel->setBounds (motion.withTrimmedTop (2));
    const auto half = (motion.getWidth() - 16) / 2;
    lfos[0]->setBounds (motion.removeFromLeft (half));
    motion.removeFromLeft (16);
    lfos[1]->setBounds (motion);

    // Le colonne in mezzo
    auto left = area.removeFromLeft (158);
    area.removeFromLeft (gap);
    auto second = area.removeFromLeft (128);
    area.removeFromLeft (gap);
    auto right = area.removeFromRight (176);
    area.removeFromRight (gap);
    auto centre = area;

    auto layers = left.removeFromTop (24 + 4 * 44 + 4);
    layersPanel = layers.toFloat();
    layers = layers.reduced (6, 4);
    layers.removeFromTop (22);

    for (auto& strip : strips)
    {
        strip->setBounds (layers.removeFromTop (40));
        layers.removeFromTop (4);
    }

    left.removeFromTop (gap);
    blend->setBounds (left);

    auto voice = second.removeFromTop (112);
    second.removeFromTop (gap);
    auto unisonArea = second.removeFromTop (112);
    second.removeFromTop (gap);
    voicePanel = voice.toFloat();
    unisonPanel = unisonArea.toFloat();
    chordPanel = second.toFloat();

    voice = voice.reduced (8, 6);
    voice.removeFromTop (22);
    voiceMode->setBounds (voice.removeFromTop (22));
    voice.removeFromTop (4);
    layoutKnobRow ({ voiceKnobs[0].get(), voiceKnobs[1].get() }, voice, 54);

    unisonArea = unisonArea.reduced (8, 6);
    unisonArea.removeFromTop (22);
    layoutKnobRow ({ unisonKnobs[0].get(), unisonKnobs[1].get() }, unisonArea.removeFromTop (56), 54);
    unisonArea.removeFromTop (2);
    unison->setBounds (unisonArea.removeFromTop (22));

    auto chordArea = second.reduced (8, 6);
    chordArea.removeFromTop (22);
    chord->setBounds (chordArea.removeFromTop (22));
    chordArea.removeFromTop (6);
    hold->setBounds (chordArea.removeFromTop (24));

    // Lo strato scelto
    layerPanel = centre.toFloat();
    auto inner = centre.reduced (8, 6);
    layerLed->setBounds (inner.getX(), inner.getY() + 1, 14, 18);
    inner.removeFromTop (24);
    browser->setBounds (inner.removeFromRight (124));
    inner.removeFromRight (8);
    auto knobArea = inner.removeFromBottom (2 * 58);
    inner.removeFromBottom (6);
    display->setBounds (inner);

    auto& knobs = layerKnobs[(size_t) selectedLayer];
    const auto perRow = knobs.size() > 5 ? (knobs.size() + 1) / 2 : knobs.size();
    std::vector<juce::Component*> firstRow, secondRow;

    for (size_t i = 0; i < knobs.size(); ++i)
        (i < perRow ? firstRow : secondRow).push_back (knobs[i].get());

    if (secondRow.empty())
    {
        layoutKnobRow (firstRow, knobArea.withSizeKeepingCentre (knobArea.getWidth(), 58), 58);
    }
    else
    {
        layoutKnobRow (firstRow, knobArea.removeFromTop (58), 58);
        layoutKnobRow (secondRow, knobArea, 58);
    }

    // FILTER, AMP, EFFECTS
    auto filter = right.removeFromTop (112);
    right.removeFromTop (gap);
    auto amp = right.removeFromTop (86);
    right.removeFromTop (gap);
    filterPanel = filter.toFloat();
    ampPanel = amp.toFloat();
    effectsPanel = right.toFloat();

    filter = filter.reduced (6, 6);
    filter.removeFromTop (22);
    filterType->setBounds (filter.removeFromTop (22).reduced (2, 0));
    filter.removeFromTop (2);
    layoutKnobRow ({ filterKnobs[0].get(), filterKnobs[1].get(), filterKnobs[2].get(), filterKnobs[3].get() }, filter, 41);

    amp = amp.reduced (6, 6);
    amp.removeFromTop (22);
    layoutKnobRow ({ ampKnobs[0].get(), ampKnobs[1].get(), ampKnobs[2].get(), ampKnobs[3].get() }, amp, 41);

    auto fx = right.reduced (10, 6);
    fx.removeFromTop (24);

    for (auto& row : effects)
        row->setBounds (fx.removeFromTop (24));
}

//==============================================================================

PadEvolvePanel::PadEvolvePanel (SolPadProcessor& pad)
    : on (pad, "evolveOn", "EVOLVE ON", true), length (pad, "evolveLength", "Length "), shape (pad, "evolveShape", "Shape: "),
      start (pad, "evolveStart", "Starts: "), display (pad)
{
    for (auto* child : std::initializer_list<juce::Component*> { &on, &length, &shape, &start, &display })
        addAndMakeVisible (child);

    for (int slot = 1; slot <= 4; ++slot)
    {
        const auto number = juce::String (slot);
        targets.push_back (std::make_unique<ChoiceBox> (pad, "evolveTarget" + number, juce::String::fromUTF8 ("\xe2\x86\x92 ")));
        amounts.push_back (std::make_unique<Knob> (pad, "evolveAmount" + number, "Amount"));
        addAndMakeVisible (*targets.back());
        addAndMakeVisible (*amounts.back());
    }
}

void PadEvolvePanel::resized()
{
    auto area = getLocalBounds();
    auto left = area.removeFromLeft (150);

    for (auto* box : std::initializer_list<juce::Component*> { &on, &length, &shape, &start })
    {
        box->setBounds (left.removeFromTop (22));
        left.removeFromTop (4);
    }

    area.removeFromLeft (12);
    auto slots = area.removeFromRight (330);
    area.removeFromRight (12);
    display.setBounds (area);

    // Quattro bersagli in due righe: la casella e la manopola accanto
    const auto rowHeight = slots.getHeight() / 2;

    for (int row = 0; row < 2; ++row)
    {
        auto line = slots.removeFromTop (rowHeight);

        for (int column = 0; column < 2; ++column)
        {
            auto cell = line.removeFromLeft (165);
            const auto slot = (size_t) (row * 2 + column);
            amounts[slot]->setBounds (cell.removeFromRight (50));
            targets[slot]->setBounds (cell.reduced (4, 0).withSizeKeepingCentre (cell.getWidth() - 8, 22));
        }
    }
}

//==============================================================================

PadSimpleView::PadSimpleView (SolPadProcessor& pad)
    : display (pad), blend (pad), evolveOn (pad, "evolveOn", "EVOLVE", true), evolve (pad), evolveLength (pad, "evolveLength"),
      chord (pad, "chord"), hold (pad, "hold", "HOLD"), pitchWheel (pad, true), modWheel (pad, false), keyboard (pad)
{
    display.setLayer (-1);

    for (auto* child : std::initializer_list<juce::Component*> { &display, &blend, &evolveOn, &evolve, &evolveLength, &chord, &hold,
                                                                 &pitchWheel, &modWheel, &keyboard })
        addAndMakeVisible (child);

    for (size_t i = 0; i < SolPadProcessor::macros().size(); ++i)
    {
        const auto& [id, name] = SolPadProcessor::macros()[i];
        macros.push_back (std::make_unique<Knob> (pad, id, name, true));
        addAndMakeVisible (*macros.back());

        auto caption = std::make_unique<juce::Label>();
        caption->setText (macroCaptions()[(int) i], juce::dontSendNotification);
        caption->setJustificationType (juce::Justification::centredTop);
        caption->setFont (juce::FontOptions (10.5f));
        caption->setColour (juce::Label::textColourId, textDim);
        caption->setMinimumHorizontalScale (1.0f);
        caption->setInterceptsMouseClicks (false, false);
        addAndMakeVisible (*caption);
        captions.push_back (std::move (caption));
    }
}

void PadSimpleView::paint (juce::Graphics& g)
{
    paintPanel (g, macrosPanel, "MACROS");
}

void PadSimpleView::resized()
{
    auto area = getLocalBounds();

    auto keys = area.removeFromBottom (92);
    area.removeFromBottom (7);
    pitchWheel.setBounds (keys.removeFromLeft (16));
    keys.removeFromLeft (5);
    modWheel.setBounds (keys.removeFromLeft (16));
    keys.removeFromLeft (7);
    auto side = keys.removeFromRight (80);
    keys.removeFromRight (7);
    keyboard.setBounds (keys);
    side = side.withSizeKeepingCentre (side.getWidth(), 52);
    hold.setBounds (side.removeFromTop (24));
    side.removeFromTop (6);
    chord.setBounds (side.removeFromTop (22));

    auto panel = area.removeFromBottom (232);
    area.removeFromBottom (7);
    macrosPanel = panel.toFloat();
    blend.setBounds (area.removeFromRight (std::min (area.getHeight(), 300)));
    area.removeFromRight (7);
    display.setBounds (area);

    panel = panel.reduced (14, 8);
    panel.removeFromTop (24);
    auto evolveRow = panel.removeFromBottom (44);
    evolveOn.setBounds (evolveRow.removeFromLeft (84).withSizeKeepingCentre (84, 24));
    evolveRow.removeFromLeft (10);
    evolveLength.setBounds (evolveRow.removeFromRight (96).withSizeKeepingCentre (96, 22));
    evolveRow.removeFromRight (10);
    evolve.setBounds (evolveRow);

    const auto width = panel.getWidth() / (int) macros.size();

    for (size_t i = 0; i < macros.size(); ++i)
    {
        auto cell = panel.removeFromLeft (width);
        macros[i]->setBounds (cell.removeFromTop (88).withSizeKeepingCentre (std::min (cell.getWidth(), 92), 88));
        captions[i]->setBounds (cell.removeFromTop (32).reduced (2, 0));
    }
}

//==============================================================================

PadEditWindow::PadEditWindow (SolPadProcessor& pad, juce::Component& placeNear)
    : juce::DocumentWindow ("Sol Pad", juce::Colour (0xff0b0a0e), juce::DocumentWindow::closeButton),
      view (pad),
      zoom (view)
{
    setUsingNativeTitleBar (true);
    setResizable (true, false);
    setResizeLimits (800, 544, 4000, 3000);
    setContentNonOwned (&zoom, true);

    if (! lastEditBounds.isEmpty())
        setBounds (lastEditBounds);
    else
    {
        const auto size = zoom.sizeAt (zoom.startScale (placeNear, 0.75f, 0.8f));
        centreAroundComponent (&placeNear, size.getWidth(), size.getHeight());
    }

    setAlwaysOnTop (true);
    setVisible (true);
}

PadEditWindow::~PadEditWindow()
{
    lastEditBounds = getBounds();
}

void PadEditWindow::closeButtonPressed()
{
    if (onCloseRequested != nullptr)
        onCloseRequested();
}
