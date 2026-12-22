#include "SolPadEditor.h"
#include "SolPadProcessor.h"

using namespace PadLook;

SolPadEditor::SolPadEditor (SolPadProcessor& padToEdit)
    : juce::AudioProcessorEditor (padToEdit), pad (padToEdit), soundBar (padToEdit), generateBar (padToEdit, false), display (padToEdit), blend (padToEdit),
      pitchWheel (padToEdit, true), modWheel (padToEdit, false), keyboard (padToEdit)
{
    setLookAndFeel (&padLook());

    for (auto* child : std::initializer_list<juce::Component*> { &soundBar, &generateBar, &display, &blend, &pitchWheel, &modWheel, &keyboard, &editButton })
        addAndMakeVisible (child);

    for (int i = 0; i < 4; ++i)
    {
        strips.push_back (std::make_unique<PadLayerStrip> (pad, i));
        strips.back()->onSelect = [this] (int) { openEdit(); };
        addAndMakeVisible (*strips.back());
    }

    for (const auto& [id, name] : SolPadProcessor::macros())
    {
        knobs.push_back (std::make_unique<Knob> (pad, id, name));
        addAndMakeVisible (*knobs.back());
    }

    editButton.setTooltip ("Open Sol Pad big, with everything: layers, filter, motion, effects");
    editButton.setWantsKeyboardFocus (false);
    editButton.onClick = [this] { openEdit(); };
    generateBar.onSoundChanged = [this] { soundBar.refresh(); };

    setSize (800, 330);
    startTimerHz (30);
}

SolPadEditor::~SolPadEditor()
{
    editWindow.reset();
    setLookAndFeel (nullptr);
}

void SolPadEditor::openEdit()
{
    if (editWindow == nullptr)
    {
        editWindow = std::make_unique<PadEditWindow> (pad, *this);
        editWindow->onCloseRequested = [this] { editWindow.reset(); };
    }

    editWindow->toFront (true);
}

void SolPadEditor::timerCallback()
{
    editButton.tick();

    if (pad.getSoundName() != lastName)
    {
        lastName = pad.getSoundName();
        soundBar.refresh();
    }
}

void SolPadEditor::paint (juce::Graphics& g)
{
    paintBackground (g, getLocalBounds().toFloat());
    paintPanel (g, layersPanel, "LAYERS");
    paintPanel (g, knobsPanel, "MACROS");
}

void SolPadEditor::resized()
{
    auto area = getLocalBounds().reduced (8, 6);

    auto top = area.removeFromTop (36);
    editButton.setBounds (top.removeFromRight (96).reduced (0, 5));
    top.removeFromRight (8);
    generateBar.setBounds (top.removeFromRight (292));
    soundBar.setBounds (top);
    area.removeFromTop (4);

    auto keys = area.removeFromBottom (76);
    area.removeFromBottom (6);
    pitchWheel.setBounds (keys.removeFromLeft (14));
    keys.removeFromLeft (4);
    modWheel.setBounds (keys.removeFromLeft (14));
    keys.removeFromLeft (6);
    keyboard.setBounds (keys);

    auto layers = area.removeFromLeft (150);
    layersPanel = layers.toFloat();
    layers = layers.reduced (6, 4);
    layers.removeFromTop (20);
    const auto stripHeight = (layers.getHeight() - 9) / 4;

    for (auto& strip : strips)
    {
        strip->setBounds (layers.removeFromTop (stripHeight));
        layers.removeFromTop (3);
    }

    area.removeFromLeft (7);
    auto knobArea = area.removeFromRight (250);
    area.removeFromRight (7);
    knobsPanel = knobArea.toFloat();
    knobArea = knobArea.reduced (6, 4);
    knobArea.removeFromTop (20);
    const auto rowHeight = knobArea.getHeight() / 2;

    for (int row = 0; row < 2; ++row)
    {
        auto line = knobArea.removeFromTop (rowHeight);
        const auto width = line.getWidth() / 4;

        for (int column = 0; column < 4; ++column)
            knobs[(size_t) (row * 4 + column)]->setBounds (line.removeFromLeft (width));
    }

    blend.setBounds (area.removeFromRight (area.getHeight()));
    area.removeFromRight (7);
    display.setBounds (area);
}

//==============================================================================

void SolPadEditor::EditButton::tick()
{
    ticks = (ticks + 1) % 210;
    const auto shine = ticks < 24 ? (float) ticks / 24.0f : -1.0f;

    if (! juce::exactlyEqual (shine, shimmer))
    {
        shimmer = shine;
        repaint();
    }
}

void SolPadEditor::EditButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    const auto area = getLocalBounds().toFloat().reduced (1.5f);

    g.setColour (violet.withAlpha (highlighted ? 0.45f : 0.25f));
    g.drawRect (area.expanded (1.0f), 2.0f);

    juce::ColourGradient fill (violetDark, area.getX(), 0.0f, juce::Colour (0xffe07cff), area.getRight(), 0.0f, false);
    fill.addColour (0.5, violet);
    g.setGradientFill (fill);
    g.fillRect (down ? area.reduced (1.0f) : area);

    if (shimmer >= 0.0f)
    {
        const auto x = area.getX() - 30.0f + (area.getWidth() + 60.0f) * shimmer;
        juce::ColourGradient shine (juce::Colours::white.withAlpha (0.0f), x - 20.0f, 0.0f, juce::Colours::white.withAlpha (0.0f), x + 20.0f, 0.0f, false);
        shine.addColour (0.5, juce::Colours::white.withAlpha (0.45f));
        g.setGradientFill (shine);
        g.fillRect (area);
    }

    juce::Font font (juce::FontOptions (13.0f, juce::Font::bold));
    font.setExtraKerningFactor (0.2f);
    g.setFont (font);
    g.setColour (juce::Colours::white);
    g.drawText (juce::String::fromUTF8 ("EDIT \xe2\x96\xb8"), area, juce::Justification::centred, false);
}
