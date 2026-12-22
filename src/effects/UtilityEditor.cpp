#include "UtilityEditor.h"

UtilityEditor::UtilityEditor (UtilityProcessor& processorToShow)
    : juce::AudioProcessorEditor (processorToShow), utility (processorToShow),
      volume (processorToShow.parameters, "gain", "Gain"),
      pan (processorToShow.parameters, "pan", "Pan"),
      width (processorToShow.parameters, "width", "Width"),
      bass (processorToShow.parameters, "bassMono", "Bass Mono", juce::Colour (0xffffc93b)),
      mono (processorToShow.parameters, "mono", "Mono"),
      phaseLeft (processorToShow.parameters, "phaseL", "Phase L"),
      phaseRight (processorToShow.parameters, "phaseR", "Phase R")
{
    for (auto* component : std::initializer_list<juce::Component*> { &volume, &pan, &width, &bass, &mono, &phaseLeft, &phaseRight })
        addAndMakeVisible (*component);

    mono.setTooltip ("Everything in the centre, in mono");
    phaseLeft.setTooltip ("Flips the phase of the left side");
    phaseRight.setTooltip ("Flips the phase of the right side");
    bass.setTooltip ("Below this frequency the sound becomes mono: tight lows even with a wide sound");

    setSize (530, 190);
    startTimerHz (30);
}

UtilityEditor::~UtilityEditor()
{
    stopTimer();
}

void UtilityEditor::paint (juce::Graphics& g)
{
    FxLook::paintPanel (g, getLocalBounds().toFloat());

    // L'immagine dello stereo: il quadrato girato, con la croce al centro
    const auto area = scopeArea.toFloat();
    g.setColour (FxLook::well);
    g.fillPath (FxLook::chamfered (area, 8.0f));
    g.setColour (FxLook::edge);
    g.strokePath (FxLook::chamfered (area, 8.0f), juce::PathStrokeType (1.0f));
    g.setColour (FxLook::edge.withAlpha (0.6f));
    g.drawLine (area.getCentreX(), area.getY() + 6.0f, area.getCentreX(), area.getBottom() - 6.0f, 1.0f);
    g.drawLine (area.getX() + 6.0f, area.getCentreY(), area.getRight() - 6.0f, area.getCentreY(), 1.0f);

    g.setColour (FxLook::dim);
    g.setFont (juce::FontOptions (10.0f));
    g.drawText ("L", area.withTrimmedLeft (6.0f).withTrimmedTop (4.0f), juce::Justification::topLeft, false);
    g.drawText ("R", area.withTrimmedRight (6.0f).withTrimmedTop (4.0f), juce::Justification::topRight, false);

    // I punti, violetti, con la scia che svanisce piano (un tocco synthwave)
    g.drawImageAt (trail, scopeArea.getX(), scopeArea.getY());

    // I livelli, due barre rosse che sfumano
    auto meters = meterArea.toFloat();
    const auto barWidth = (meters.getWidth() - 2.0f) / 2.0f;

    for (int channel = 0; channel < 2; ++channel)
    {
        const auto bar = juce::Rectangle<float> (meters.getX() + (float) channel * (barWidth + 2.0f), meters.getY(), barWidth, meters.getHeight());
        g.setColour (FxLook::well);
        g.fillRect (bar);

        const auto db = juce::Decibels::gainToDecibels (utility.getLevel (channel), -60.0f);
        const auto filled = bar.withTop (bar.getBottom() - bar.getHeight() * juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 66.0f));
        g.setGradientFill (juce::ColourGradient (FxLook::red.brighter (0.3f), bar.getX(), bar.getY(), FxLook::red.darker (1.2f), bar.getX(), bar.getBottom(), false));
        g.fillRect (filled);
    }
}

// Ogni giro la scia di prima sbiadisce e si disegnano i punti nuovi: i più nuovi chiari, con un alone
void UtilityEditor::timerCallback()
{
    if (trail.getWidth() != scopeArea.getWidth() || trail.getHeight() != scopeArea.getHeight())
        trail = juce::Image (juce::Image::ARGB, std::max (1, scopeArea.getWidth()), std::max (1, scopeArea.getHeight()), true);

    trail.multiplyAllAlphas (0.82f);

    juce::Graphics g (trail);
    g.reduceClipRegion (FxLook::chamfered (trail.getBounds().toFloat().reduced (2.0f), 7.0f));
    const auto centre = trail.getBounds().toFloat().getCentre();
    const auto half = (float) trail.getWidth() * 0.47f;
    constexpr float zoom = 1.4f; // un po' più grande: anche un suono non fortissimo riempie il riquadro
    const auto violet = juce::Colour (0xffb06cff);
    const auto count = UtilityProcessor::scopeSize / 2; // quelli arrivati da poco

    for (int i = UtilityProcessor::scopeSize - count; i < UtilityProcessor::scopeSize; ++i)
    {
        const auto [left, right] = utility.getScopePoint (i);
        const auto x = centre.x + juce::jlimit (-1.0f, 1.0f, (right - left) * 0.7071f * zoom) * half;
        const auto y = centre.y - juce::jlimit (-1.0f, 1.0f, (left + right) * 0.7071f * zoom) * half;
        const auto fresh = (float) (i - (UtilityProcessor::scopeSize - count)) / (float) count;

        g.setColour (violet.withAlpha (0.05f + 0.07f * fresh));
        g.fillEllipse (x - 4.0f, y - 4.0f, 8.0f, 8.0f);
        g.setColour (violet.brighter (0.4f * fresh).withAlpha (0.35f + 0.5f * fresh));
        g.fillEllipse (x - 1.3f, y - 1.3f, 2.6f, 2.6f);
    }

    repaint (scopeArea.expanded (4));
}

void UtilityEditor::resized()
{
    auto area = getLocalBounds().reduced (12);
    scopeArea = area.removeFromLeft (area.getHeight()).reduced (0, 0);
    area.removeFromLeft (4);
    meterArea = area.removeFromLeft (14).reduced (0, 6);
    area.removeFromLeft (12);

    auto top = area.removeFromTop (area.getHeight() - 34);
    const auto knobWidth = (top.getWidth() - 3 * 10) / 4;

    for (auto* knob : { &volume, &pan, &width, &bass })
    {
        knob->setBounds (top.removeFromLeft (knobWidth));
        top.removeFromLeft (10); // un po' d'aria fra i nomi
    }

    auto buttons = area.removeFromBottom (24);
    const auto buttonWidth = (buttons.getWidth() - 12) / 3;

    for (auto* button : { &mono, &phaseLeft, &phaseRight })
    {
        button->setBounds (buttons.removeFromLeft (buttonWidth));
        buttons.removeFromLeft (6);
    }
}
