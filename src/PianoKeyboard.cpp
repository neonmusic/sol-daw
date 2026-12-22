#include "PianoKeyboard.h"
#include "SolColours.h"

#include <juce_audio_basics/juce_audio_basics.h>

PianoKeyboard::PianoKeyboard (const PitchRows& rowsToFollow)
    : rows (rowsToFollow)
{
}

void PianoKeyboard::setHighlightedPitch (int pitch)
{
    if (pitch == highlightedPitch)
        return;

    highlightedPitch = pitch;
    repaint();
}

void PianoKeyboard::paint (juce::Graphics& g)
{
    const auto width = (float) getWidth();

    g.fillAll (juce::Colour (0xffb4b7be)); // tasti bianchi in grigio chiaro, per non abbagliare sul nero

    for (int row = rows.firstRow(); row <= rows.lastRow (getHeight()); ++row)
    {
        const auto pitch = 127 - row;
        const auto y = rows.pitchToY (pitch);

        if (pitch == highlightedPitch)
        {
            g.setColour (SolColours::accent);
            g.fillRect (0.0f, y, width, (float) PitchRows::rowHeight);
        }
        else if (PitchRows::isBlackKey (pitch))
        {
            g.setColour (juce::Colour (0xff0b0c0e));
            g.fillRect (0.0f, y, width * 0.62f, (float) PitchRows::rowHeight);
        }

        g.setColour (juce::Colour (0xff868a92));
        g.drawHorizontalLine ((int) (y + PitchRows::rowHeight) - 1, 0.0f, width);

        if (pitch % 12 == 0)
        {
            g.setColour (juce::Colour (0xff1a1c20));
            g.setFont (juce::FontOptions (10.0f));
            g.drawText (juce::MidiMessage::getMidiNoteName (pitch, true, true, 4),
                        juce::Rectangle<float> (0.0f, y, width - 4.0f, (float) PitchRows::rowHeight),
                        juce::Justification::centredRight);
        }
    }

    g.setColour (juce::Colours::black.withAlpha (0.5f));
    g.drawVerticalLine (getWidth() - 1, 0.0f, (float) getHeight());
}

void PianoKeyboard::mouseDown (const juce::MouseEvent& event)
{
    if (onPitchPressed != nullptr)
        onPitchPressed (rows.yToPitch (event.position.y));
}

void PianoKeyboard::mouseDrag (const juce::MouseEvent& event)
{
    mouseDown (event);
}

void PianoKeyboard::mouseUp (const juce::MouseEvent&)
{
    if (onReleased != nullptr)
        onReleased();
}
