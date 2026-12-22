#include "Divider.h"
#include "SolColours.h"

Divider::Divider (bool isVertical)
    : vertical (isVertical)
{
    setMouseCursor (vertical ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::UpDownResizeCursor);
    setTooltip (vertical ? "Drag to widen or narrow the Library (double-click: initial size)"
                         : "Drag to give more room to the tracks or to the piano roll (double-click: initial size)");
}

// Una linea sottile con tre puntini al centro; rossa quando ci passi sopra
void Divider::paint (juce::Graphics& g)
{
    const auto centre = getLocalBounds().getCentre().toFloat();
    const auto colour = highlighted ? SolColours::accent : SolColours::outline;

    g.setColour (colour.withAlpha (highlighted ? 1.0f : 0.6f));
    g.fillRect (vertical ? juce::Rectangle<float> (1.0f, (float) getHeight()).withCentre (centre)
                         : juce::Rectangle<float> ((float) getWidth(), 1.0f).withCentre (centre));

    g.setColour (highlighted ? SolColours::accentLight : SolColours::textDim);

    for (int i = -1; i <= 1; ++i)
    {
        const auto shift = (float) i * 7.0f;
        g.fillRect (juce::Rectangle<float> (3.0f, 3.0f).withCentre (centre.translated (vertical ? 0.0f : shift, vertical ? shift : 0.0f)));
    }
}

void Divider::mouseEnter (const juce::MouseEvent&)
{
    highlighted = true;
    repaint();
}

void Divider::mouseExit (const juce::MouseEvent&)
{
    highlighted = false;
    repaint();
}

void Divider::mouseDown (const juce::MouseEvent&)
{
    if (onDragStarted != nullptr)
        onDragStarted();
}

void Divider::mouseDrag (const juce::MouseEvent& event)
{
    if (onDragged != nullptr)
        onDragged (vertical ? event.getDistanceFromDragStartX() : event.getDistanceFromDragStartY());
}

void Divider::mouseUp (const juce::MouseEvent&)
{
    if (onDragEnded != nullptr)
        onDragEnded();
}

void Divider::mouseDoubleClick (const juce::MouseEvent&)
{
    if (onDoubleClicked != nullptr)
        onDoubleClicked();
}
