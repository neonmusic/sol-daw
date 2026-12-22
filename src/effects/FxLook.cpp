#include "FxLook.h"

namespace FxLook
{
    juce::Path chamfered (juce::Rectangle<float> area, float cut)
    {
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

    void paintPanel (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour accent)
    {
        const auto shape = chamfered (area.reduced (0.5f), 10.0f);
        g.setGradientFill (juce::ColourGradient (panel, area.getX(), area.getY(), background, area.getX(), area.getBottom(), false));
        g.fillPath (shape);
        g.setColour (accent.withAlpha (0.35f));
        g.strokePath (shape, juce::PathStrokeType (1.0f));
    }

    void strokeGlowing (juce::Graphics& g, const juce::Path& path, juce::Colour colour, float thickness)
    {
        g.setColour (colour.withAlpha (0.10f));
        g.strokePath (path, juce::PathStrokeType (thickness * 5.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (colour.withAlpha (0.25f));
        g.strokePath (path, juce::PathStrokeType (thickness * 2.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (colour);
        g.strokePath (path, juce::PathStrokeType (thickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    void paintWell (juce::Graphics& g, juce::Rectangle<float> area)
    {
        g.setColour (well);
        g.fillPath (chamfered (area, 6.0f));
        g.setColour (edge);
        g.strokePath (chamfered (area, 6.0f), juce::PathStrokeType (1.0f));
    }

    void smallText (juce::Graphics& g, const juce::String& label, juce::Rectangle<float> area, juce::Justification justification, juce::Colour colour)
    {
        g.setColour (colour);
        g.setFont (juce::FontOptions (10.0f));
        g.drawText (label, area, justification, false);
    }

    namespace Meter
    {
        juce::Rectangle<float> bars (juce::Rectangle<int> meter, bool arrowOnRight)
        {
            return { (float) meter.getX() + (arrowOnRight ? 22.0f : 12.0f), (float) meter.getY() + 22.0f, 14.0f, (float) meter.getHeight() - 46.0f };
        }

        float yFor (juce::Rectangle<float> area, float db)
        {
            return juce::jmap (juce::jlimit (bottom, top, db), bottom, top, area.getBottom(), area.getY());
        }

        float dbFor (juce::Rectangle<float> area, float y)
        {
            return juce::jmap (y, area.getBottom(), area.getY(), bottom, top);
        }

        juce::Rectangle<float> grip (juce::Rectangle<int> meter, bool arrowOnRight, float arrowDb)
        {
            const auto area = bars (meter, arrowOnRight);
            const auto y = yFor (area, arrowDb);
            return { arrowOnRight ? area.getX() : area.getX() - 14.0f, y - 9.0f, area.getWidth() + 14.0f, 18.0f };
        }

        void paint (juce::Graphics& g, juce::Rectangle<int> meter, const juce::String& title, float left, float right,
                    float arrowDb, bool arrowOnRight, bool arrowActive, bool showArrow)
        {
            const auto area = bars (meter, arrowOnRight);
            g.setColour (text);
            g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
            g.drawText (title, meter.withHeight (18), juce::Justification::centred, false);

            for (auto db : { 6.0f, 0.0f, -12.0f, -24.0f, -36.0f, -60.0f })
            {
                const auto y = yFor (area, db);
                const auto labelArea = arrowOnRight ? juce::Rectangle<float> ((float) meter.getX(), y - 6.0f, 20.0f, 12.0f)
                                                    : juce::Rectangle<float> (area.getRight() + 2.0f, y - 6.0f, 22.0f, 12.0f);
                smallText (g, (db > 0.0f ? "+" : "") + juce::String ((int) db), labelArea,
                           arrowOnRight ? juce::Justification::centredRight : juce::Justification::centredLeft);
            }

            const auto barWidth = (area.getWidth() - 2.0f) / 2.0f;
            auto peakDb = -100.0f;

            for (int channel = 0; channel < 2; ++channel)
            {
                const auto bar = juce::Rectangle<float> (area.getX() + (float) channel * (barWidth + 2.0f), area.getY(), barWidth, area.getHeight());
                g.setColour (well);
                g.fillRect (bar);

                const auto db = juce::Decibels::gainToDecibels (channel == 0 ? left : right, -100.0f);
                peakDb = std::max (peakDb, db);

                if (db > bottom)
                {
                    juce::ColourGradient gradient (violetDark, 0.0f, bar.getBottom(), red.brighter (0.2f), 0.0f, bar.getY(), false);
                    gradient.addColour (juce::jmap (-9.0f, bottom, top, 0.0f, 1.0f), magenta);
                    gradient.addColour (juce::jmap (-3.0f, bottom, top, 0.0f, 1.0f), red);
                    g.setGradientFill (gradient);
                    g.fillRect (bar.withTop (yFor (area, db)));
                }
            }

            // La freccetta: bianca, rosa sotto il mouse, con una riga sulle barre
            if (showArrow)
            {
                const auto y = yFor (area, arrowDb);
                juce::Path arrow;

                if (arrowOnRight)
                    arrow.addTriangle (area.getRight() + 1.0f, y, area.getRight() + 10.0f, y - 6.0f, area.getRight() + 10.0f, y + 6.0f);
                else
                    arrow.addTriangle (area.getX() - 1.0f, y, area.getX() - 10.0f, y - 6.0f, area.getX() - 10.0f, y + 6.0f);

                g.setColour (arrowActive ? juce::Colour (0xffff9aa0) : text);
                g.fillPath (arrow);
                g.setColour (juce::Colours::white.withAlpha (0.8f));
                g.drawHorizontalLine ((int) y, area.getX(), area.getRight());
            }

            // Sotto, il picco in dB
            const auto box = juce::Rectangle<float> ((float) meter.getX() + 2.0f, (float) meter.getBottom() - 18.0f, (float) meter.getWidth() - 4.0f, 16.0f);
            g.setColour (well);
            g.fillRect (box);
            g.setColour (edge);
            g.drawRect (box, 1.0f);
            smallText (g, peakDb > -60.0f ? juce::String (peakDb, 1) : juce::String ("-inf"), box, juce::Justification::centred, text);
        }

        void paintDragLabel (juce::Graphics& g, juce::Rectangle<int> meter, bool arrowOnRight, float arrowDb, const juce::String& labelText)
        {
            const auto area = bars (meter, arrowOnRight);
            const auto y = yFor (area, arrowDb);
            const auto label = juce::Rectangle<float> (arrowOnRight ? area.getRight() + 12.0f : area.getX() - 124.0f, y - 10.0f, 112.0f, 20.0f);
            g.setColour (juce::Colour (0xff1f2228));
            g.fillRect (label);
            g.setColour (violet);
            g.drawRect (label, 1.0f);
            g.setColour (text);
            g.setFont (juce::FontOptions (11.0f));
            g.drawText (labelText, label, juce::Justification::centred, false);
        }
    }

    LookAndFeel::LookAndFeel()
    {
        setColour (juce::TextButton::buttonColourId, panel);
        setColour (juce::TextButton::buttonOnColourId, red);
        setColour (juce::TextButton::textColourOffId, text);
        setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    }

    void LookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float position,
                                        float startAngle, float endAngle, juce::Slider& slider)
    {
        const auto accent = slider.findColour (juce::Slider::rotarySliderFillColourId);
        const auto bounds = juce::Rectangle<int> (x, y, width, height).toFloat().reduced (5.0f);
        const auto radius = std::min (bounds.getWidth(), bounds.getHeight()) * 0.5f;
        const auto centre = bounds.getCentre();
        const auto angle = startAngle + position * (endAngle - startAngle);

        // Il corpo: scuro, con una luce in alto
        const auto body = juce::Rectangle<float> (radius * 1.5f, radius * 1.5f).withCentre (centre);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff2a2d33), body.getCentreX(), body.getY(),
                                                 juce::Colour (0xff0e0f12), body.getCentreX(), body.getBottom(), false));
        g.fillEllipse (body);
        g.setColour (juce::Colours::black.withAlpha (0.6f));
        g.drawEllipse (body, 1.0f);

        // L'arco: grigio tutto, del colore fino al valore (che brilla)
        juce::Path track, value;
        track.addCentredArc (centre.x, centre.y, radius, radius, 0.0f, startAngle, endAngle, true);
        value.addCentredArc (centre.x, centre.y, radius, radius, 0.0f, startAngle, angle, true);
        g.setColour (edge);
        g.strokePath (track, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
        strokeGlowing (g, value, accent, 2.5f);

        // L'indice
        const auto inner = radius * 0.25f, outer = radius * 0.7f;
        const auto direction = juce::Point<float> (std::sin (angle), -std::cos (angle));
        g.setColour (accent.brighter (0.3f));
        g.drawLine ({ centre + direction * inner, centre + direction * outer }, 2.0f);
    }

    void LookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour&, bool highlighted, bool down)
    {
        const auto area = button.getLocalBounds().toFloat().reduced (0.5f);
        const auto on = button.getToggleState();
        const auto shape = chamfered (area, 4.0f);

        if (on)
        {
            g.setColour (red.withAlpha (0.25f));
            g.fillPath (chamfered (area.expanded (1.5f), 5.0f));
        }

        g.setColour (on ? red.withMultipliedBrightness (down ? 0.8f : 1.0f) : (highlighted ? juce::Colour (0xff1f2228) : panel));
        g.fillPath (shape);
        g.setColour (on ? red.brighter (0.3f) : edge);
        g.strokePath (shape, juce::PathStrokeType (1.0f));
    }

    void LookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& button, bool, bool)
    {
        g.setColour (button.getToggleState() ? juce::Colours::white : text);
        g.setFont (juce::FontOptions (12.0f));
        g.drawText (button.getButtonText(), button.getLocalBounds(), juce::Justification::centred, false);
    }

    // Le barre servono solo alle caselle dei valori (ValueBox), che si disegnano da sole
    void LookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height, float position, float minPosition,
                                        float maxPosition, juce::Slider::SliderStyle style, juce::Slider& slider)
    {
        if (style == juce::Slider::LinearBarVertical)
            return;

        LookAndFeel_V4::drawLinearSlider (g, x, y, width, height, position, minPosition, maxPosition, style, slider);
    }

    LookAndFeel& look()
    {
        static LookAndFeel instance;
        return instance;
    }

    Knob::Knob (juce::AudioProcessorValueTreeState& state, const juce::String& parameterId, const juce::String& knobTitle, juce::Colour knobAccent)
        : parameter (state.getParameter (parameterId)), title (knobTitle), accent (knobAccent)
    {
        slider.setLookAndFeel (&look());
        slider.setColour (juce::Slider::rotarySliderFillColourId, accent);
        slider.setWantsKeyboardFocus (false);
        slider.onValueChange = [this] { repaint(); };
        attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (state, parameterId, slider);

        if (parameter != nullptr)
            slider.setDoubleClickReturnValue (true, parameter->convertFrom0to1 (parameter->getDefaultValue()));

        addAndMakeVisible (slider);
    }

    void Knob::paint (juce::Graphics& g)
    {
        g.setColour (dim);
        g.setFont (juce::FontOptions (11.0f));
        g.drawFittedText (title, getLocalBounds().removeFromTop (14), juce::Justification::centred, 1, 0.7f);

        // Il valore in una casella scura, come nell'immagine
        const auto box = getLocalBounds().removeFromBottom (16).withSizeKeepingCentre (std::min (getWidth(), 64), 16).toFloat();
        g.setColour (well);
        g.fillRect (box);
        g.setColour (edge);
        g.drawRect (box, 1.0f);
        g.setColour (text);
        g.drawText (parameter != nullptr ? parameter->getCurrentValueAsText() + (parameter->getLabel().isNotEmpty() ? " " + parameter->getLabel() : juce::String())
                                         : juce::String(),
                    box, juce::Justification::centred, false);
    }

    void Knob::resized()
    {
        auto area = getLocalBounds();
        area.removeFromTop (14);
        area.removeFromBottom (18);
        slider.setBounds (area);
    }

    ValueBox::ValueBox (juce::AudioProcessorValueTreeState& state, const juce::String& parameterId, const juce::String& textBefore)
        : parameter (state.getParameter (parameterId)), prefix (textBefore)
    {
        slider.setLookAndFeel (&look());
        slider.setSliderSnapsToMousePosition (false);
        slider.setMouseDragSensitivity (160);
        slider.setWantsKeyboardFocus (false);
        slider.setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
        slider.onValueChange = [this] { repaint(); };
        attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (state, parameterId, slider);

        if (parameter != nullptr)
            slider.setDoubleClickReturnValue (true, parameter->convertFrom0to1 (parameter->getDefaultValue()));

        addAndMakeVisible (slider);
    }

    void ValueBox::paint (juce::Graphics& g)
    {
        const auto box = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (well);
        g.fillPath (chamfered (box, 3.0f));
        g.setColour (isMouseOverOrDragging (true) ? red.withAlpha (0.7f) : edge);
        g.strokePath (chamfered (box, 3.0f), juce::PathStrokeType (1.0f));
        smallText (g, prefix + (parameter != nullptr ? parameter->getCurrentValueAsText() : juce::String()), box, juce::Justification::centred, text);
    }

    void ValueBox::resized()
    {
        slider.setBounds (getLocalBounds());
    }

    Toggle::Toggle (juce::AudioProcessorValueTreeState& state, const juce::String& parameterId, const juce::String& buttonText)
        : juce::TextButton (buttonText)
    {
        setLookAndFeel (&look());
        setClickingTogglesState (true);
        setWantsKeyboardFocus (false);
        attachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (state, parameterId, *this);
    }
}
