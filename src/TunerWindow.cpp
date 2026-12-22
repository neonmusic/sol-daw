#include "TunerWindow.h"
#include "ArrangementView.h"
#include "AudioToMidi.h"
#include "SolColours.h"

namespace
{
    constexpr auto referenceKey = "tunerReference";
    constexpr auto silentKey = "tunerSilent";
    constexpr double inTuneCents = 5.0;
    const juce::Colour inTune { 0xff62c370 }; // verde, come la zona giusta del Mixer
    const juce::Colour offTune { 0xffe0844f };

    const char* const noteNames[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
}

class TunerWindow::Panel final : public juce::Component,
                                 private juce::Timer
{
public:
    Panel (AudioEngine& engineToUse, int trackToTune, juce::PropertiesFile& settingsToUse)
        : engine (engineToUse), trackId (trackToTune), settings (settingsToUse)
    {
        reference = juce::jlimit (430, 450, settings.getIntValue (referenceKey, 440));

        for (auto* button : { &lowerButton, &raiseButton })
        {
            button->setWantsKeyboardFocus (false);
            addAndMakeVisible (*button);
        }

        lowerButton.onClick = [this] { setReference (reference - 1); };
        raiseButton.onClick = [this] { setReference (reference + 1); };
        lowerButton.setTooltip ("Lower the A");
        raiseButton.setTooltip ("Raise the A");

        silentToggle.setToggleState (settings.getBoolValue (silentKey, false), juce::dontSendNotification);
        silentToggle.setWantsKeyboardFocus (false);
        silentToggle.setTooltip ("While you tune you don't hear the input from the speakers (if you were monitoring it)");
        silentToggle.onClick = [this]
        {
            settings.setValue (silentKey, silentToggle.getToggleState());
            engine.setTuner (trackId, silentToggle.getToggleState());
        };
        addAndMakeVisible (silentToggle);

        engine.setTuner (trackId, silentToggle.getToggleState());
        setSize (280, 236);
        startTimerHz (20);
    }

    ~Panel() override
    {
        stopTimer();

        if (engine.getTunerTrackId() == trackId)
            engine.setTuner (-1, false);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (SolColours::panel);
        auto area = getLocalBounds().reduced (14, 10);

        g.setColour (SolColours::textDim);
        g.setFont (juce::FontOptions (12.0f));
        g.drawText (heading, area.removeFromTop (16), juce::Justification::centred, true);

        const auto showing = pitch.has_value();
        const auto cents = showing ? (*pitch - std::round (*pitch)) * 100.0 : 0.0;
        const auto colour = ! showing ? SolColours::textDim : std::abs (cents) <= inTuneCents ? inTune : offTune;

        // La nota grande, l'ottava piccola accanto
        auto noteArea = area.removeFromTop (64);

        if (showing)
        {
            const auto nearest = (int) std::round (*pitch);
            const auto name = juce::String (noteNames[((nearest % 12) + 12) % 12]);
            const auto octave = juce::String (nearest / 12 - 1);
            const juce::FontOptions big (52.0f, juce::Font::bold), small (18.0f);
            const auto nameWidth = juce::GlyphArrangement::getStringWidth (juce::Font (big), name);
            const auto left = (float) noteArea.getCentreX() - (nameWidth + 16.0f) / 2.0f;

            g.setColour (colour.withAlpha (fading));
            g.setFont (big);
            g.drawText (name, juce::Rectangle<float> (left, (float) noteArea.getY(), nameWidth + 4.0f, (float) noteArea.getHeight()),
                        juce::Justification::centredLeft, false);
            g.setColour (SolColours::textDim.withAlpha (fading));
            g.setFont (small);
            g.drawText (octave, juce::Rectangle<float> (left + nameWidth + 2.0f, (float) noteArea.getY() + 22.0f, 24.0f, 30.0f),
                        juce::Justification::centredLeft, false);
        }
        else
        {
            g.setColour (SolColours::textDim);
            g.setFont (juce::FontOptions (14.0f));
            g.drawText ("Play a note", noteArea, juce::Justification::centred, false);
        }

        // La lancetta: una linea da -50 a +50 cent, il centro segnato, la lancetta del colore della nota
        auto scale = area.removeFromTop (34).toFloat().reduced (6.0f, 0.0f);
        const auto lineY = scale.getY() + 14.0f;
        g.setColour (SolColours::outline.brighter (0.4f));
        g.fillRect (scale.getX(), lineY - 1.0f, scale.getWidth(), 2.0f);

        for (int mark = -50; mark <= 50; mark += 10)
        {
            const auto x = scale.getX() + scale.getWidth() * (float) (mark + 50) / 100.0f;
            const auto tall = mark == 0 ? 9.0f : 4.0f;
            g.fillRect (x - 0.5f, lineY - tall, 1.0f, tall * 2.0f);
        }

        g.setColour (inTune.withAlpha (0.18f));
        g.fillRect (scale.getX() + scale.getWidth() * (float) (50.0 - inTuneCents) / 100.0f, lineY - 9.0f,
                    scale.getWidth() * (float) (2.0 * inTuneCents) / 100.0f, 18.0f);

        if (showing)
        {
            const auto x = scale.getX() + scale.getWidth() * (float) (juce::jlimit (-50.0, 50.0, displayedCents) + 50.0) / 100.0f;
            g.setColour (colour.withAlpha (fading));
            g.fillRoundedRectangle (x - 2.0f, lineY - 13.0f, 4.0f, 26.0f, 2.0f);
        }

        g.setColour (SolColours::textDim);
        g.setFont (juce::FontOptions (11.0f));
        g.drawText ("-50", scale.withTop (lineY + 6.0f), juce::Justification::topLeft, false);
        g.drawText ("+50", scale.withTop (lineY + 6.0f), juce::Justification::topRight, false);

        // Cent e Hz
        auto numbers = area.removeFromTop (22);
        g.setFont (juce::FontOptions (14.0f));

        if (showing)
        {
            const auto rounded = juce::roundToInt (displayedCents);
            g.setColour (colour.withAlpha (fading));
            g.drawText ((rounded > 0 ? "+" : "") + juce::String (rounded) + " cent", numbers.removeFromLeft (numbers.getWidth() / 2),
                        juce::Justification::centredLeft, false);
            g.setColour (SolColours::textDim.withAlpha (fading));
            g.drawText (juce::String (hertz, 1) + " Hz", numbers, juce::Justification::centredRight, false);
        }

        g.setColour (SolColours::text);
        g.setFont (juce::FontOptions (13.0f));
        g.drawText ("A = " + juce::String (reference) + " Hz", referenceLabel, juce::Justification::centred, false);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (14, 10);
        area.removeFromTop (16 + 64 + 34 + 22 + 8);
        auto row = area.removeFromTop (24).withSizeKeepingCentre (160, 24);
        lowerButton.setBounds (row.removeFromLeft (26));
        raiseButton.setBounds (row.removeFromRight (26));
        referenceLabel = row;
        area.removeFromTop (8);
        silentToggle.setBounds (area.removeFromTop (24));
    }

private:
    void setReference (int newReference)
    {
        reference = juce::jlimit (430, 450, newReference);
        settings.setValue (referenceKey, reference);
        repaint();
    }

    void timerCallback() override
    {
        const auto* track = engine.findTrack (trackId);

        if (track == nullptr)
        {
            heading = "The track is gone";
            pitch.reset();
            repaint();
            return;
        }

        heading = track->midi.name + "  (input " + ArrangementView::inputName (track->inputLeft.load(), track->inputRight.load()) + ")";

        const auto rate = engine.getSampleRate();
        const auto heard = rate > 0.0 ? AudioToMidi::pitchNow (engine.readTuner ((int) (rate * 0.25)), rate) : std::nullopt;

        if (heard.has_value())
        {
            // Rispetto al La scelto; la lancetta si muove morbida, ma salta subito su una nota nuova
            const auto shifted = *heard - 12.0 * std::log2 (reference / 440.0);
            const auto cents = (shifted - std::round (shifted)) * 100.0;
            const auto sameNote = pitch.has_value() && juce::roundToInt (*pitch) == juce::roundToInt (shifted);

            displayedCents = sameNote ? displayedCents + 0.35 * (cents - displayedCents) : cents;
            pitch = shifted;
            hertz = 440.0 * std::pow (2.0, (*heard - 69.0) / 12.0);
            silentFrames = 0;
            fading = 1.0f;
        }
        else if (pitch.has_value())
        {
            // Finita la nota resta un momento, sempre più chiara, poi sparisce
            if (++silentFrames > 20)
                fading = std::max (0.0f, fading - 0.1f);

            if (fading <= 0.0f)
                pitch.reset();
        }

        repaint();
    }

    AudioEngine& engine;
    const int trackId;
    juce::PropertiesFile& settings;

    juce::TextButton lowerButton { juce::String::fromUTF8 ("\xe2\x88\x92") }, raiseButton { "+" };
    juce::ToggleButton silentToggle { "Silent while tuning" };
    juce::Rectangle<int> referenceLabel;

    int reference = 440;
    juce::String heading;
    std::optional<double> pitch; // rispetto al La scelto, in semitoni
    double displayedCents = 0.0, hertz = 0.0;
    int silentFrames = 0;
    float fading = 1.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Panel)
};

TunerWindow::TunerWindow (AudioEngine& engineToUse, int trackToTune, juce::PropertiesFile& settings, juce::Component& placeNear)
    : juce::DocumentWindow ("Tuner", SolColours::panel, juce::DocumentWindow::closeButton),
      engine (engineToUse), trackId (trackToTune)
{
    setUsingNativeTitleBar (true);
    setResizable (false, false);
    setAlwaysOnTop (true);

    panel = std::make_unique<Panel> (engine, trackId, settings);
    setContentNonOwned (panel.get(), true);
    centreAroundComponent (&placeNear, getWidth(), getHeight());
    setVisible (true);
}

TunerWindow::~TunerWindow()
{
    clearContentComponent();
    panel.reset();
}

void TunerWindow::closeButtonPressed()
{
    if (onCloseRequested != nullptr)
        onCloseRequested();
}
