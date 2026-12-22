#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

// Le righe delle note dall'alto (nota 127) in basso, in comune tra tastierina e griglia
// così scorrono insieme. y = 0 è il bordo alto del componente che le disegna.
struct PitchRows
{
    static constexpr int rowHeight = 12;

    double firstVisibleRow = 127.0 - 84.0; // riga 0 = nota 127; in alto C6

    float pitchToY (int pitch) const   { return (float) ((127 - pitch - firstVisibleRow) * rowHeight); }
    int yToPitch (float y) const       { return juce::jlimit (0, 127, 127 - (int) std::floor (y / rowHeight + firstVisibleRow)); }
    int firstRow() const               { return std::max (0, (int) firstVisibleRow); }
    int lastRow (int height) const     { return std::min (127, (int) (firstVisibleRow + height / (double) rowHeight)); }

    static bool isBlackKey (int pitch)
    {
        switch (pitch % 12)
        {
            case 1: case 3: case 6: case 8: case 10: return true;
            default: return false;
        }
    }
};

// La tastierina verticale a sinistra del piano roll: cliccando suona la nota.
class PianoKeyboard final : public juce::Component
{
public:
    explicit PianoKeyboard (const PitchRows& rowsToFollow);

    // Il tasto colorato: la nota che sta suonando in anteprima (-1 nessuna)
    void setHighlightedPitch (int pitch);

    std::function<void (int pitch)> onPitchPressed; // anche trascinando su un altro tasto
    std::function<void()> onReleased;

    void paint (juce::Graphics& g) override;
    void mouseDown (const juce::MouseEvent& event) override;
    void mouseDrag (const juce::MouseEvent& event) override;
    void mouseUp (const juce::MouseEvent& event) override;

private:
    const PitchRows& rows;
    int highlightedPitch = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PianoKeyboard)
};
