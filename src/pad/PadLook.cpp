#include "PadLook.h"
#include "SolPadProcessor.h"
#include "PadWavetables.h"

namespace PadLook
{
    namespace
    {
        juce::Font spaced (float height, bool bold = false, float kerning = 0.12f)
        {
            juce::Font font (juce::FontOptions (height, bold ? juce::Font::bold : juce::Font::plain));
            font.setExtraKerningFactor (kerning);
            return font;
        }

        juce::ColourGradient vertical (juce::Colour top, juce::Colour bottom, juce::Rectangle<float> area)
        {
            return { top, area.getX(), area.getY(), bottom, area.getX(), area.getBottom(), false };
        }
    }

    void paintBackground (juce::Graphics& g, juce::Rectangle<float> area)
    {
        g.setGradientFill (vertical (juce::Colour (0xff120f17), juce::Colour (0xff09080c), area));
        g.fillRect (area);

        // La nebbia viola in alto e il riflesso rosso in basso a sinistra
        const auto top = juce::Point<float> (area.getCentreX(), area.getY() - area.getHeight() * 0.1f);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0x662a1240), top, juce::Colour (0x002a1240),
                                                 top.translated (area.getWidth() * 0.45f, 0.0f), true));
        g.fillRect (area);

        const auto corner = juce::Point<float> (area.getX(), area.getBottom());
        g.setGradientFill (juce::ColourGradient (juce::Colour (0x552a0a12), corner, juce::Colour (0x002a0a12),
                                                 corner.translated (area.getWidth() * 0.4f, 0.0f), true));
        g.fillRect (area);
    }

    void paintPanel (juce::Graphics& g, juce::Rectangle<float> area, const juce::String& title, bool selected)
    {
        g.setGradientFill (vertical (juce::Colour (0xf2201a28), juce::Colour (0xf20f0d13), area));
        g.fillRect (area);

        if (selected)
        {
            g.setColour (violetDark.withAlpha (0.25f));
            g.drawRect (area.expanded (2.0f), 3.0f);
        }

        g.setColour (selected ? juce::Colour (0xff6a3fb0) : line);
        g.drawRect (area, 1.0f);
        g.setColour (juce::Colours::white.withAlpha (0.04f));
        g.drawHorizontalLine ((int) area.getY() + 1, area.getX() + 1.0f, area.getRight() - 1.0f);

        if (title.isEmpty())
            return;

        const auto font = spaced (11.0f, true, 0.15f);
        const auto header = area.reduced (8.0f, 0.0f).withHeight (20.0f).withY (area.getY() + 3.0f);
        g.setFont (font);
        g.setColour (red.withAlpha (0.3f));
        g.drawText (title, header.translated (0.0f, 0.5f).expanded (0.5f, 0.0f), juce::Justification::centredLeft, false);
        g.setColour (red);
        g.drawText (title, header, juce::Justification::centredLeft, false);

        const auto textWidth = juce::GlyphArrangement::getStringWidth (font, title);
        const auto lineFrom = header.getX() + textWidth + 8.0f;

        if (lineFrom < header.getRight())
        {
            g.setGradientFill (juce::ColourGradient (red.withAlpha (0.5f), lineFrom, 0.0f, red.withAlpha (0.0f), header.getRight(), 0.0f, false));
            g.fillRect (juce::Rectangle<float> (lineFrom, header.getCentreY(), header.getRight() - lineFrom, 1.0f));
        }
    }

    void paintDisplay (juce::Graphics& g, juce::Rectangle<float> area)
    {
        g.setColour (juce::Colour (0xff07060a));
        g.fillRect (area);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff1c0f2c), area.getCentreX(), area.getY() + area.getHeight() * 0.6f,
                                                 juce::Colour (0x0007060a), area.getRight(), area.getBottom(), true));
        g.fillRect (area);
        g.setColour (line);
        g.drawRect (area, 1.0f);
    }

    void strokeGlow (juce::Graphics& g, const juce::Path& path, juce::Colour colour, float width, float glow)
    {
        g.setColour (colour.withMultipliedAlpha (0.12f * glow));
        g.strokePath (path, juce::PathStrokeType (width * 6.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (colour.withMultipliedAlpha (0.25f * glow));
        g.strokePath (path, juce::PathStrokeType (width * 3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (colour);
        g.strokePath (path, juce::PathStrokeType (width, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    void setParameter (SolPadProcessor& pad, const juce::String& id, float value)
    {
        if (auto* p = pad.parameters.getParameter (id))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->convertTo0to1 (value));
            p->endChangeGesture();
        }
    }

    float parameter (const SolPadProcessor& pad, const juce::String& id)
    {
        auto* raw = pad.parameters.getRawParameterValue (id);
        return raw != nullptr ? raw->load() : 0.0f;
    }

    void paintLed (juce::Graphics& g, juce::Rectangle<float> area, bool on)
    {
        const auto dot = area.withSizeKeepingCentre (9.0f, 9.0f);

        if (on)
        {
            g.setColour (red.withAlpha (0.25f));
            g.fillEllipse (dot.expanded (3.0f));
            juce::ColourGradient fill (juce::Colour (0xffff9aa0), dot.getX() + dot.getWidth() * 0.4f, dot.getY() + dot.getHeight() * 0.35f,
                                       juce::Colour (0xff7a0c14), dot.getRight(), dot.getBottom(), true);
            fill.addColour (0.45, red);
            g.setGradientFill (fill);
        }
        else
        {
            g.setColour (juce::Colour (0xff3a3242));
        }

        g.fillEllipse (dot);
    }

    void paintLogo (juce::Graphics& g, juce::Rectangle<float> area)
    {
        const std::array<float, 7> heights { 0.36f, 0.6f, 0.8f, 1.0f, 0.8f, 0.6f, 0.36f };
        const auto barWidth = area.getWidth() / 9.5f;

        g.setGradientFill (vertical (violet, red, area));

        for (size_t i = 0; i < heights.size(); ++i)
        {
            const auto h = area.getHeight() * heights[i];
            g.fillRect (juce::Rectangle<float> (area.getX() + (float) i * barWidth * 1.4f, area.getBottom() - h, barWidth, h));
        }
    }

    void GlowButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
    {
        const auto area = getLocalBounds().toFloat().reduced (1.5f);
        const auto accent = filled ? red : violetDark;

        g.setColour (accent.withAlpha (highlighted ? 0.45f : 0.25f));
        g.drawRect (area.expanded (1.0f), 2.0f);

        if (filled)
        {
            juce::ColourGradient fill (redDark, area.getX(), 0.0f, violetDark, area.getRight(), 0.0f, false);
            g.setGradientFill (fill);
        }
        else
        {
            g.setGradientFill (vertical (juce::Colour (0xff2c1748), juce::Colour (0xff160b26), area));
        }

        g.fillRect (down ? area.reduced (1.0f) : area);
        g.setColour (filled ? juce::Colours::white.withAlpha (0.25f) : violet);
        g.drawRect (area, 1.0f);
        g.setFont (spaced (11.5f, true, 0.12f));
        g.setColour (juce::Colours::white);
        g.drawText (getButtonText(), area, juce::Justification::centred, false);
    }

    void BoxButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
    {
        const auto area = getLocalBounds().toFloat().reduced (0.5f);
        g.setGradientFill (vertical (juce::Colour (0xff0a080d), juce::Colour (0xff141019), area));
        g.fillRect (down ? area.reduced (1.0f) : area);
        g.setColour (highlighted ? juce::Colour (0xff4a3c5c) : juce::Colour (0xff33293d));
        g.drawRect (area, 1.0f);
        g.setFont (spaced (12.0f, false, 0.1f));
        g.setColour (violet.withAlpha (0.35f));
        g.drawText (getButtonText(), area.translated (0.0f, 0.5f), juce::Justification::centred, true);
        g.setColour (violetPale);
        g.drawText (getButtonText(), area, juce::Justification::centred, true);
    }

    //==============================================================================

    juce::Label* LookAndFeel::createSliderTextBox (juce::Slider& slider)
    {
        auto* label = juce::LookAndFeel_V4::createSliderTextBox (slider);
        label->setFont (juce::FontOptions (11.5f));
        return label;
    }

    LookAndFeel::LookAndFeel()
    {
        setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff141118));
        setColour (juce::PopupMenu::textColourId, text);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, redDeep);
        setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
    }

    LookAndFeel& padLook()
    {
        static LookAndFeel look;
        return look;
    }

    void LookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float position, float startAngle,
                                        float endAngle, juce::Slider& slider)
    {
        const auto area = juce::Rectangle<int> (x, y, width, height).toFloat();
        const auto radius = std::min (area.getWidth(), area.getHeight()) * 0.5f - 2.0f;
        const auto centre = area.getCentre();
        const auto angle = startAngle + position * (endAngle - startAngle);
        const auto arcRadius = radius - 2.0f;

        juce::Path track;
        track.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f, startAngle, endAngle, true);
        g.setColour (juce::Colour (0xff2a2430));
        g.strokePath (track, juce::PathStrokeType (2.5f, juce::PathStrokeType::curved, juce::PathStrokeType::butt));

        // L'arco rosso acceso, dal centro per le manopole da -x a +x
        const auto bipolar = slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0;
        const auto from = bipolar ? startAngle + (float) slider.valueToProportionOfLength (0.0) * (endAngle - startAngle) : startAngle;

        if (std::abs (angle - from) > 0.01f)
        {
            juce::Path value;
            value.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f, std::min (from, angle), std::max (from, angle), true);
            g.setColour (red.withAlpha (0.18f));
            g.strokePath (value, juce::PathStrokeType (7.0f, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
            g.setColour (red.withAlpha (0.35f));
            g.strokePath (value, juce::PathStrokeType (4.5f, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
            g.setColour (juce::Colour (0xffff5a64));
            g.strokePath (value, juce::PathStrokeType (2.4f, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
        }

        // Il corpo lucido, con il riflesso in alto a sinistra
        const auto bodyRadius = radius - 6.0f;
        const auto body = juce::Rectangle<float> (bodyRadius * 2.0f, bodyRadius * 2.0f).withCentre (centre);
        juce::ColourGradient fill (juce::Colour (0xff4a4152), body.getX() + body.getWidth() * 0.4f, body.getY() + body.getHeight() * 0.3f,
                                   juce::Colour (0xff08070a), body.getRight(), body.getBottom(), true);
        fill.addColour (0.55, juce::Colour (0xff1c1822));
        g.setGradientFill (fill);
        g.fillEllipse (body);
        g.setColour (juce::Colours::black);
        g.drawEllipse (body, 1.0f);

        g.setColour (juce::Colours::white);
        g.drawLine ({ centre.getPointOnCircumference (bodyRadius * 0.35f, angle), centre.getPointOnCircumference (bodyRadius * 0.85f, angle) }, 2.0f);
    }

    //==============================================================================

    Knob::Knob (SolPadProcessor& pad, const juce::String& parameterId, const juce::String& knobName, bool big) : name (knobName)
    {
        slider.setLookAndFeel (&padLook());
        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
        slider.setWantsKeyboardFocus (false);
        slider.setPopupMenuEnabled (false);
        slider.addMouseListener (this, false);
        addAndMakeVisible (slider);

        parameter = pad.parameters.getParameter (parameterId);
        attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (pad.parameters, parameterId, slider);

        if (parameter != nullptr)
        {
            slider.setDoubleClickReturnValue (true, parameter->convertFrom0to1 (parameter->getDefaultValue()));
            slider.setTooltip (parameter->getName (64));
        }

        slider.onDragStart = [this] { refreshLabel(); };
        slider.onDragEnd = [this] { refreshLabel(); };
        slider.onValueChange = [this] { if (slider.isMouseButtonDown()) refreshLabel(); };

        label.setJustificationType (juce::Justification::centred);
        label.setFont (juce::FontOptions (big ? 11.5f : 10.5f));
        label.setColour (juce::Label::textColourId, textDim);
        label.setInterceptsMouseClicks (false, false);
        label.setText (name, juce::dontSendNotification);
        addAndMakeVisible (label);
    }

    Knob::~Knob()
    {
        slider.setLookAndFeel (nullptr);
    }

    void Knob::refreshLabel()
    {
        const auto showValue = slider.isMouseButtonDown() && parameter != nullptr;
        label.setText (showValue ? parameter->getCurrentValueAsText() : name, juce::dontSendNotification);
        label.setColour (juce::Label::textColourId, showValue ? violetPale : textDim);
    }

    void Knob::resized()
    {
        auto area = getLocalBounds();
        label.setBounds (area.removeFromBottom (14));
        slider.setBounds (area);
    }

    void Knob::mouseUp (const juce::MouseEvent& event)
    {
        refreshLabel();

        if (! event.mods.isPopupMenu() || parameter == nullptr)
            return;

        juce::PopupMenu menu;
        menu.setLookAndFeel (&padLook());
        menu.addSectionHeader (parameter->getName (64) + ": " + parameter->getCurrentValueAsText());
        menu.addItem ("Back to default", [this]
        {
            parameter->beginChangeGesture();
            parameter->setValueNotifyingHost (parameter->getDefaultValue());
            parameter->endChangeGesture();
        });
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this));
    }

    //==============================================================================

    ChoiceBox::ChoiceBox (SolPadProcessor& pad, const juce::String& parameterId, const juce::String& textBefore) : prefix (textBefore)
    {
        parameter = pad.parameters.getParameter (parameterId);

        if (parameter != nullptr)
        {
            attachment = std::make_unique<juce::ParameterAttachment> (*parameter, [this] (float newValue) { current = newValue; repaint(); }, nullptr);
            attachment->sendInitialUpdate();
            setTooltip (parameter->getName (64));
        }
    }

    void ChoiceBox::paint (juce::Graphics& g)
    {
        const auto area = getLocalBounds().toFloat().reduced (0.5f);
        g.setGradientFill (vertical (juce::Colour (0xff0a080d), juce::Colour (0xff141019), area));
        g.fillRect (area);
        g.setColour (isMouseOver() ? juce::Colour (0xff4a3c5c) : juce::Colour (0xff33293d));
        g.drawRect (area, 1.0f);

        if (parameter == nullptr)
            return;

        const auto label = prefix + parameter->getCurrentValueAsText() + juce::String::fromUTF8 (" \xe2\x96\xbe");
        g.setFont (juce::FontOptions (11.5f));
        g.setColour (violet.withAlpha (0.35f));
        g.drawText (label, area.translated (0.0f, 0.5f), juce::Justification::centred, true);
        g.setColour (violetPale);
        g.drawText (label, area, juce::Justification::centred, true);
    }

    void ChoiceBox::mouseDown (const juce::MouseEvent&)
    {
        if (parameter == nullptr)
            return;

        juce::PopupMenu menu;
        menu.setLookAndFeel (&padLook());
        const auto now = juce::roundToInt (parameter->convertFrom0to1 (parameter->getValue()));

        if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (parameter))
        {
            for (int i = 0; i < choice->choices.size(); ++i)
                menu.addItem (choice->choices[i], true, i == now, [this, i] { attachment->setValueAsCompleteGesture ((float) i); });
        }
        else if (auto* whole = dynamic_cast<juce::AudioParameterInt*> (parameter))
        {
            for (int i = whole->getRange().getStart(); i <= whole->getRange().getEnd(); ++i)
                menu.addItem (prefix + juce::String (i), true, i == now, [this, i] { attachment->setValueAsCompleteGesture ((float) i); });
        }

        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this));
    }

    //==============================================================================

    Toggle::Toggle (SolPadProcessor& pad, const juce::String& parameterId, const juce::String& label, bool violetWhenOn)
        : text (label), violetOn (violetWhenOn)
    {
        parameter = pad.parameters.getParameter (parameterId);

        if (parameter != nullptr)
        {
            attachment = std::make_unique<juce::ParameterAttachment> (*parameter, [this] (float newValue) { on = newValue >= 0.5f; repaint(); }, nullptr);
            attachment->sendInitialUpdate();
            setTooltip (parameter->getName (64));
        }
    }

    void Toggle::paint (juce::Graphics& g)
    {
        const auto area = getLocalBounds().toFloat().reduced (0.5f);
        const auto accent = violetOn ? violetDark : redDark;

        if (on)
        {
            g.setColour (accent.withAlpha (0.3f));
            g.drawRect (area.expanded (1.5f), 2.0f);
            g.setGradientFill (vertical (violetOn ? juce::Colour (0xff2c1748) : redDeep, violetOn ? juce::Colour (0xff160b26) : juce::Colour (0xff2a070c), area));
        }
        else
        {
            g.setGradientFill (vertical (juce::Colour (0xff1b1721), juce::Colour (0xff110f15), area));
        }

        g.fillRect (area);
        g.setColour (on ? accent : juce::Colour (0xff3a3242));
        g.drawRect (area, 1.0f);
        g.setFont (spaced (11.0f, false, 0.08f));
        g.setColour (on ? (violetOn ? violetPale : juce::Colours::white) : juce::Colour (0xffb9b0c6));
        g.drawText (text, area, juce::Justification::centred, true);
    }

    void Toggle::mouseDown (const juce::MouseEvent&)
    {
        if (attachment != nullptr)
            attachment->setValueAsCompleteGesture (on ? 0.0f : 1.0f);
    }

    //==============================================================================

    Led::Led (SolPadProcessor& pad, const juce::String& parameterId)
    {
        parameter = pad.parameters.getParameter (parameterId);

        if (parameter != nullptr)
        {
            attachment = std::make_unique<juce::ParameterAttachment> (*parameter, [this] (float newValue) { on = newValue >= 0.5f; repaint(); }, nullptr);
            attachment->sendInitialUpdate();
            setTooltip (parameter->getName (64) + ": click to turn it on or off");
        }
    }

    void Led::paint (juce::Graphics& g)
    {
        paintLed (g, getLocalBounds().toFloat(), on);
    }

    void Led::mouseDown (const juce::MouseEvent&)
    {
        if (attachment != nullptr)
            attachment->setValueAsCompleteGesture (on ? 0.0f : 1.0f);
    }

    //==============================================================================

    Keyboard::Keyboard (SolPadProcessor& padToShow)
        : juce::MidiKeyboardComponent (padToShow.keyboard, juce::MidiKeyboardComponent::horizontalKeyboard), pad (padToShow)
    {
        setAvailableRange (24, 84);
        setOctaveForMiddleC (4);
        setScrollButtonsVisible (false);
        setBlackNoteLengthProportion (0.62f);
        setWantsKeyboardFocus (false);
        setColour (juce::MidiKeyboardComponent::shadowColourId, juce::Colours::transparentBlack);
        setColour (juce::MidiKeyboardComponent::whiteNoteColourId, juce::Colour (0xff060508));
        setColour (juce::MidiKeyboardComponent::keySeparatorLineColourId, juce::Colour (0xff060508));
        setColour (juce::MidiKeyboardComponent::upDownButtonBackgroundColourId, juce::Colours::transparentBlack);
        ticker.onTick = [this] { refreshLit(); };
        ticker.startTimerHz (30);
    }

    void Keyboard::resized()
    {
        auto whiteKeys = 0;

        for (int note = 24; note <= 84; ++note)
            if (! juce::MidiMessage::isMidiNoteBlack (note))
                ++whiteKeys;

        setKeyWidth ((float) getWidth() / (float) whiteKeys);
        juce::MidiKeyboardComponent::resized();
    }

    void Keyboard::refreshLit()
    {
        auto changed = false;

        for (int note = 24; note <= 84; ++note)
            if (const auto now = pad.isNoteSounding (note); now != lit[(size_t) note])
            {
                lit[(size_t) note] = now;
                changed = true;
            }

        if (changed)
            repaint();
    }

    void Keyboard::drawWhiteNote (int note, juce::Graphics& g, juce::Rectangle<float> area, bool isDown, bool isOver, juce::Colour, juce::Colour)
    {
        const auto on = isDown || lit[(size_t) juce::jlimit (0, 127, note)];
        const auto key = area.reduced (0.5f, 0.0f);

        g.setGradientFill (on ? vertical (juce::Colour (0xff5a2e9a), juce::Colour (0xff1a0c30), key)
                              : vertical (isOver ? juce::Colour (0xff2a2532) : juce::Colour (0xff1e1a24), juce::Colour (0xff060508), key));
        g.fillRect (key);

        if (on)
        {
            g.setColour (violet.withAlpha (0.35f));
            g.fillRect (key.reduced (2.0f).withTrimmedTop (key.getHeight() * 0.62f));
        }

        g.setColour (on ? violet : line);
        g.drawRect (key, 1.0f);
        g.setColour (juce::Colours::white.withAlpha (0.06f));
        g.fillRect (key.withHeight (3.0f).reduced (1.0f, 0.0f));

        if (note % 12 == 0)
        {
            g.setFont (juce::FontOptions (9.5f));
            g.setColour (on ? violetPale : juce::Colour (0xff6a6276));
            g.drawText ("C" + juce::String (note / 12 - 1), key.withTrimmedTop (key.getHeight() - 16.0f).withTrimmedLeft (3.0f),
                        juce::Justification::centredLeft, false);
        }
    }

    void Keyboard::drawBlackNote (int note, juce::Graphics& g, juce::Rectangle<float> area, bool isDown, bool isOver, juce::Colour)
    {
        const auto on = isDown || lit[(size_t) juce::jlimit (0, 127, note)];

        g.setColour ((on ? violet : red).withAlpha (on ? 0.45f : 0.15f));
        g.fillRect (area.expanded (1.5f, 0.0f));
        g.setGradientFill (on ? vertical (juce::Colour (0xffe0c8ff), violetDark, area)
                              : vertical (isOver ? juce::Colour (0xffff7a82) : juce::Colour (0xffff5a64), juce::Colour (0xff6a0a12), area));
        g.fillRect (area);
        g.setColour (juce::Colour (0xff1a0306));
        g.drawRect (area, 1.0f);
        g.setColour (juce::Colours::white.withAlpha (0.18f));
        g.fillRect (area.reduced (2.0f, 0.0f).withY (area.getBottom() - 6.0f).withHeight (4.0f));
    }

    //==============================================================================

    Wheel::Wheel (SolPadProcessor& padToMove, bool isPitch) : pad (padToMove), pitch (isPitch)
    {
        setTooltip (isPitch ? "Pitch wheel: drag up or down (it springs back)" : "Mod wheel: drag up to open the filter");
        amount = isPitch ? 0.0f : pad.getModWheel();
    }

    void Wheel::paint (juce::Graphics& g)
    {
        const auto area = getLocalBounds().toFloat().reduced (0.5f);
        g.setGradientFill (vertical (juce::Colour (0xff1a1620), juce::Colour (0xff0b0a0e), area));
        g.fillRect (area);
        g.setColour (line);
        g.drawRect (area, 1.0f);

        const auto inner = area.reduced (2.0f);

        if (pitch)
        {
            const auto y = inner.getCentreY() - amount * (inner.getHeight() * 0.5f - 6.0f);
            const auto handle = juce::Rectangle<float> (inner.getX(), y - 5.0f, inner.getWidth(), 10.0f);
            g.setColour (red.withAlpha (0.3f));
            g.fillRect (handle.expanded (1.0f, 3.0f));
            g.setGradientFill (vertical (juce::Colour (0xffff6a72), juce::Colour (0xff8a0f18), handle));
            g.fillRect (handle);
        }
        else
        {
            const auto fill = inner.withTrimmedTop (inner.getHeight() * (1.0f - amount));
            g.setColour (violetDark.withAlpha (0.35f));
            g.fillRect (fill.expanded (1.0f, 0.0f));
            g.setGradientFill (vertical (violet, juce::Colour (0xff3c1a70), fill));
            g.fillRect (fill);
        }
    }

    void Wheel::mouseDown (const juce::MouseEvent&)
    {
        startAmount = amount;
    }

    void Wheel::mouseDrag (const juce::MouseEvent& event)
    {
        const auto travel = (float) -event.getDistanceFromDragStartY() / std::max (1.0f, (float) getHeight() * (pitch ? 0.5f : 1.0f));
        amount = juce::jlimit (pitch ? -1.0f : 0.0f, 1.0f, startAmount + travel);

        if (pitch)
            pad.setPitchWheel (amount);
        else
            pad.setModWheel (amount);

        repaint();
    }

    void Wheel::mouseUp (const juce::MouseEvent&)
    {
        if (! pitch)
            return;

        amount = 0.0f;
        pad.setPitchWheel (0.0f);
        repaint();
    }

    //==============================================================================

    WaveDisplay::WaveDisplay (SolPadProcessor& padToShow) : pad (padToShow), scope (1024, 0.0f), frame ((size_t) PadWavetables::frameSize)
    {
        setInterceptsMouseClicks (false, false);
        startTimerHz (30);
    }

    void WaveDisplay::timerCallback()
    {
        if (layer == 0)
        {
            const auto now = pad.getPositionNow();

            if (std::abs (now - position) > 0.001f || trails.empty())
            {
                position = now;
                trails.clear();
                trails.push_back ({}); // ricalcolato in paint
            }

            repaint();
            return;
        }

        live = pad.copyScope (scope.data(), (int) scope.size());
        repaint();
    }

    void WaveDisplay::paint (juce::Graphics& g)
    {
        const auto area = getLocalBounds().toFloat();
        paintDisplay (g, area);

        if (layer == 0)
            paintTable (g, area);
        else
            paintScope (g, area);
    }

    void WaveDisplay::paintTable (juce::Graphics& g, juce::Rectangle<float> area)
    {
        const auto table = juce::roundToInt (parameter (pad, "aTable"));
        const auto inner = area.reduced (12.0f, area.getHeight() * 0.2f);
        constexpr int behind = 8;

        // Le forme di prima dietro (più scure, spostate in alto a destra), quella che suona davanti
        for (int k = behind; k >= 0; --k)
        {
            const auto where = juce::jlimit (0.0f, 1.0f, position - (float) k * 0.035f);
            PadWavetables::frameAt (table, where, frame.data());

            juce::Path path;
            const auto shift = juce::Point<float> ((float) k * 3.0f, (float) -k * 4.0f);

            for (int n = 0; n < PadWavetables::frameSize; n += 4)
            {
                const auto x = inner.getX() + inner.getWidth() * (float) n / PadWavetables::frameSize + shift.x;
                const auto y = inner.getCentreY() - frame[(size_t) n] * inner.getHeight() * 0.45f + shift.y;

                if (n == 0)
                    path.startNewSubPath (x, y);
                else
                    path.lineTo (x, y);
            }

            if (k == 0)
                strokeGlow (g, path, violetPale, 1.8f);
            else
            {
                g.setColour ((k < 3 ? violet : violetDark).withAlpha (0.55f * (1.0f - (float) k / (behind + 1))));
                g.strokePath (path, juce::PathStrokeType (1.0f));
            }
        }

        const auto x = area.getX() + 10.0f + position * (area.getWidth() - 20.0f);
        juce::Path marker;
        marker.startNewSubPath (x, area.getY() + 4.0f);
        marker.lineTo (x, area.getBottom() - 4.0f);
        juce::Path dashed;
        const float dashes[] { 2.0f, 4.0f };
        juce::PathStrokeType (1.0f).createDashedStroke (dashed, marker, dashes, 2);
        g.setColour (red.withAlpha (0.7f));
        g.fillPath (dashed);

        g.setFont (juce::FontOptions (11.0f));
        g.setColour (textDim);
        const auto name = PadWavetables::names()[table];
        const auto frameText = juce::String (juce::roundToInt (position * (PadWavetables::numFrames - 1)) + 1) + "/" + juce::String (PadWavetables::numFrames);
        g.drawText (name + juce::String::fromUTF8 (" \xc2\xb7 frame ") + frameText, area.reduced (8.0f, 5.0f), juce::Justification::bottomLeft, false);
    }

    void WaveDisplay::paintScope (juce::Graphics& g, juce::Rectangle<float> area)
    {
        const auto inner = area.reduced (8.0f, area.getHeight() * 0.12f);

        // Agganciata a quando sale per lo zero, così sta ferma
        auto start = 0;

        for (int i = 1; i < 400; ++i)
            if (scope[(size_t) i - 1] < 0.0f && scope[(size_t) i] >= 0.0f)
            {
                start = i;
                break;
            }

        auto peak = 0.05f;

        for (auto v : scope)
            peak = std::max (peak, std::abs (v));

        juce::Path path;
        const auto count = 600;

        for (int i = 0; i < count; ++i)
        {
            const auto v = live ? scope[(size_t) std::min ((int) scope.size() - 1, start + i)] / peak : 0.0f;
            const auto x = inner.getX() + inner.getWidth() * (float) i / (count - 1);
            const auto y = inner.getCentreY() - v * inner.getHeight() * 0.45f;

            if (i == 0)
                path.startNewSubPath (x, y);
            else
                path.lineTo (x, y);
        }

        trails.push_front (path);

        while (trails.size() > 6)
            trails.pop_back();

        for (size_t i = trails.size(); i-- > 1;)
        {
            g.setColour (violet.withAlpha (0.35f * (1.0f - (float) i / (float) trails.size())));
            g.strokePath (trails[i], juce::PathStrokeType (1.0f));
        }

        strokeGlow (g, path, violetPale, 1.6f, live ? 1.0f : 0.4f);

        static const juce::StringArray layerNames { "", "B Analog", "C Texture", "D Depth" };
        g.setFont (juce::FontOptions (11.0f));
        g.setColour (textDim);
        g.drawText ((layer < 0 ? pad.getSoundName() : layerNames[layer]) + juce::String::fromUTF8 (" \xc2\xb7 live"), area.reduced (8.0f, 5.0f),
                    juce::Justification::bottomLeft, false);
    }

    //==============================================================================

    BlendPad::BlendPad (SolPadProcessor& padToMove) : pad (padToMove)
    {
        setTooltip ("BLEND: drag the point to mix the four layers. Right-click for more");
        startTimerHz (30);
    }

    juce::Rectangle<float> BlendPad::field() const
    {
        return getLocalBounds().toFloat().reduced (16.0f, 18.0f);
    }

    void BlendPad::timerCallback()
    {
        const auto point = pad.getBlendPoint();
        const auto f = field();
        trail.push_front ({ f.getX() + point.x * f.getWidth(), f.getY() + point.y * f.getHeight() });

        while (trail.size() > 16)
            trail.pop_back();

        repaint();
    }

    void BlendPad::paint (juce::Graphics& g)
    {
        const auto area = getLocalBounds().toFloat();
        paintDisplay (g, area);
        const auto f = field();

        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        g.setColour (violet);
        g.drawText ("A", area.reduced (6.0f, 3.0f), juce::Justification::topLeft, false);
        g.setColour (red);
        g.drawText ("B", area.reduced (6.0f, 3.0f), juce::Justification::topRight, false);
        g.setColour (juce::Colour (0xffb9b0c6));
        g.drawText ("C", area.reduced (6.0f, 3.0f), juce::Justification::bottomLeft, false);
        g.setColour (juce::Colour (0xff8a5ae0));
        g.drawText ("D", area.reduced (6.0f, 3.0f), juce::Justification::bottomRight, false);

        g.setFont (spaced (10.5f, false, 0.12f));
        g.setColour (textDim);
        g.drawText ("BLEND", area.reduced (6.0f, 3.0f), juce::Justification::centredBottom, false);

        // Il giro intorno al punto scelto
        const auto orbit = parameter (pad, "orbitSize");
        const auto centre = juce::Point<float> (f.getX() + parameter (pad, "blendX") * f.getWidth(), f.getY() + parameter (pad, "blendY") * f.getHeight());

        if (orbit > 0.01f)
        {
            juce::Path ellipse;
            ellipse.addEllipse (juce::Rectangle<float> (orbit * 0.8f * f.getWidth(), orbit * 0.6f * f.getHeight()).withCentre (centre));
            juce::Path dashed;
            const float dashes[] { 2.0f, 4.0f };
            juce::PathStrokeType (1.0f).createDashedStroke (dashed, ellipse, dashes, 2);
            g.setColour (violetDark.withAlpha (0.8f));
            g.fillPath (dashed);
        }

        for (size_t i = trail.size(); i-- > 1;)
        {
            const auto alpha = 0.6f * (1.0f - (float) i / (float) trail.size());
            const auto size = 7.0f - (float) i * 0.3f;
            g.setColour (violet.withAlpha (alpha));
            g.fillEllipse (juce::Rectangle<float> (size, size).withCentre (trail[i]));
        }

        if (! trail.empty())
        {
            const auto dot = trail.front();
            g.setColour (violet.withAlpha (0.25f));
            g.fillEllipse (juce::Rectangle<float> (20.0f, 20.0f).withCentre (dot));
            g.setColour (violet.withAlpha (0.45f));
            g.fillEllipse (juce::Rectangle<float> (13.0f, 13.0f).withCentre (dot));
            g.setColour (juce::Colours::white);
            g.fillEllipse (juce::Rectangle<float> (8.0f, 8.0f).withCentre (dot));
        }
    }

    void BlendPad::moveTo (juce::Point<float> where)
    {
        const auto f = field();

        for (const auto& [id, amount] : { std::pair<const char*, float> { "blendX", (where.x - f.getX()) / f.getWidth() },
                                          std::pair<const char*, float> { "blendY", (where.y - f.getY()) / f.getHeight() } })
            if (auto* p = pad.parameters.getParameter (id))
                p->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, amount));
    }

    void BlendPad::mouseDown (const juce::MouseEvent& event)
    {
        if (event.mods.isPopupMenu())
        {
            juce::PopupMenu menu;
            menu.setLookAndFeel (&padLook());
            menu.addItem ("Centre the point", [this] { setParameter (pad, "blendX", 0.5f); setParameter (pad, "blendY", 0.5f); });
            const auto orbiting = parameter (pad, "orbitSize") > 0.01f;
            menu.addItem (orbiting ? "Stop the orbit" : "Let it orbit", [this, orbiting] { setParameter (pad, "orbitSize", orbiting ? 0.0f : 0.3f); });
            menu.addSeparator();
            menu.addItem ("Only A", [this] { setParameter (pad, "blendX", 0.0f); setParameter (pad, "blendY", 0.0f); });
            menu.addItem ("Only B", [this] { setParameter (pad, "blendX", 1.0f); setParameter (pad, "blendY", 0.0f); });
            menu.addItem ("Only C", [this] { setParameter (pad, "blendX", 0.0f); setParameter (pad, "blendY", 1.0f); });
            menu.addItem ("Only D", [this] { setParameter (pad, "blendX", 1.0f); setParameter (pad, "blendY", 1.0f); });
            menu.addSeparator();
            menu.addItem ("Write BLEND into the song (press Play, then move the point)", SolPadProcessor::onWriteBlend != nullptr, false,
                          [this] { SolPadProcessor::onWriteBlend (pad); });
            menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
            return;
        }

        dragging = true;

        for (const auto* id : { "blendX", "blendY" })
            if (auto* p = pad.parameters.getParameter (id))
                p->beginChangeGesture();

        moveTo (event.position);
    }

    void BlendPad::mouseDrag (const juce::MouseEvent& event)
    {
        if (dragging)
            moveTo (event.position);
    }

    void BlendPad::mouseUp (const juce::MouseEvent&)
    {
        if (! dragging)
            return;

        dragging = false;

        for (const auto* id : { "blendX", "blendY" })
            if (auto* p = pad.parameters.getParameter (id))
                p->endChangeGesture();
    }

    //==============================================================================

    LfoDisplay::LfoDisplay (SolPadProcessor& padToShow, int lfo) : pad (padToShow), index (lfo)
    {
        setInterceptsMouseClicks (false, false);
        startTimerHz (30);
    }

    void LfoDisplay::timerCallback()
    {
        repaint();
    }

    void LfoDisplay::paint (juce::Graphics& g)
    {
        const auto area = getLocalBounds().toFloat();
        paintDisplay (g, area);

        const auto prefix = "lfo" + juce::String (index + 1);
        const auto shape = juce::roundToInt (parameter (pad, prefix + "Shape"));
        const auto amount = parameter (pad, prefix + "Amount");
        const auto inner = area.reduced (6.0f, 10.0f).withTrimmedBottom (8.0f);
        static const std::array<float, 4> randomPoints { 0.2f, -0.6f, 0.8f, -0.2f };

        auto valueAt = [shape] (double phase)
        {
            if (shape != 4)
                return SolPadProcessor::lfoShape (shape, phase);

            const auto step = (int) std::floor (phase * 2.0);
            return SolPadProcessor::lfoShape (4, phase * 2.0, randomPoints[(size_t) step % 4], randomPoints[(size_t) (step + 1) % 4]);
        };

        juce::Path path;

        for (int i = 0; i <= 160; ++i)
        {
            const auto phase = i / 160.0;
            const auto x = inner.getX() + inner.getWidth() * (float) phase;
            const auto y = inner.getCentreY() - valueAt (phase) * inner.getHeight() * 0.45f;

            if (i == 0)
                path.startNewSubPath (x, y);
            else
                path.lineTo (x, y);
        }

        strokeGlow (g, path, violet, 1.8f, std::abs (amount) > 0.001f ? 1.0f : 0.3f);

        const auto phase = pad.getLfoPhase (index);
        const auto dot = juce::Point<float> (inner.getX() + inner.getWidth() * phase,
                                             inner.getCentreY() - (shape == 4 ? pad.getLfoValue (index) : valueAt (phase)) * inner.getHeight() * 0.45f);
        g.setColour (violet.withAlpha (0.35f));
        g.fillEllipse (juce::Rectangle<float> (14.0f, 14.0f).withCentre (dot));
        g.setColour (juce::Colours::white);
        g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre (dot));

        const auto target = SolPadProcessor::targetNames()[juce::roundToInt (parameter (pad, prefix + "Target"))];
        g.setFont (juce::FontOptions (10.5f));
        g.setColour (textDim);
        g.drawText (juce::String::fromUTF8 ("\xe2\x86\x92 ") + target, area.reduced (7.0f, 4.0f), juce::Justification::bottomLeft, false);
    }

    //==============================================================================

    EvolveDisplay::EvolveDisplay (SolPadProcessor& padToShow) : pad (padToShow)
    {
        setInterceptsMouseClicks (false, false);
        startTimerHz (20);
    }

    void EvolveDisplay::paint (juce::Graphics& g)
    {
        const auto area = getLocalBounds().toFloat();
        paintDisplay (g, area);

        const auto on = parameter (pad, "evolveOn") >= 0.5f;
        const auto shape = juce::roundToInt (parameter (pad, "evolveShape"));
        static constexpr std::array<int, 5> lengthBars { 4, 8, 16, 32, 64 };
        const auto bars = lengthBars[(size_t) juce::jlimit (0, 4, juce::roundToInt (parameter (pad, "evolveLength")))];
        const auto inner = area.reduced (2.0f, 5.0f).withTrimmedBottom (4.0f);

        juce::Path curve, fill;

        for (int i = 0; i <= 200; ++i)
        {
            const auto t = i / 200.0;
            const auto x = inner.getX() + inner.getWidth() * (float) t;
            const auto y = inner.getBottom() - SolPadProcessor::evolveShape (shape, t) * inner.getHeight();

            if (i == 0)
            {
                curve.startNewSubPath (x, y);
                fill.startNewSubPath (x, inner.getBottom());
            }

            curve.lineTo (x, y);
            fill.lineTo (x, y);
        }

        fill.lineTo (inner.getRight(), inner.getBottom());
        fill.closeSubPath();
        g.setColour (violetDark.withAlpha (on ? 0.2f : 0.08f));
        g.fillPath (fill);

        // Le battute, in fondo
        g.setColour (juce::Colour (0xff3a3242));
        const auto step = std::max (1, bars / 16);

        for (int bar = step; bar < bars; bar += step)
        {
            const auto x = inner.getX() + inner.getWidth() * (float) bar / (float) bars;
            g.drawVerticalLine ((int) x, area.getBottom() - 5.0f, area.getBottom() - 1.0f);
        }

        strokeGlow (g, curve, violet, 1.8f, on ? 1.0f : 0.3f);

        if (! on)
        {
            g.setFont (juce::FontOptions (11.0f));
            g.setColour (textDim);
            g.drawText ("EVOLVE is off", area, juce::Justification::centred, false);
            return;
        }

        const auto progress = pad.getEvolveProgress();
        const auto x = inner.getX() + inner.getWidth() * progress;
        juce::Path marker, dashed;
        marker.startNewSubPath (x, area.getY());
        marker.lineTo (x, area.getBottom());
        const float dashes[] { 3.0f, 3.0f };
        juce::PathStrokeType (1.0f).createDashedStroke (dashed, marker, dashes, 2);
        g.setColour (red.withAlpha (0.8f));
        g.fillPath (dashed);

        const auto dot = juce::Point<float> (x, inner.getBottom() - SolPadProcessor::evolveShape (shape, progress) * inner.getHeight());
        g.setColour (violet.withAlpha (0.35f));
        g.fillEllipse (juce::Rectangle<float> (14.0f, 14.0f).withCentre (dot));
        g.setColour (juce::Colours::white);
        g.fillEllipse (juce::Rectangle<float> (8.0f, 8.0f).withCentre (dot));

        g.setFont (juce::FontOptions (10.5f));
        g.setColour (textDim);
        g.drawText ("bar " + juce::String (std::min (bars, (int) (progress * (float) bars) + 1)) + " of " + juce::String (bars),
                    area.reduced (7.0f, 3.0f), juce::Justification::topLeft, false);
    }

    void Chip::paintButton (juce::Graphics& g, bool highlighted, bool)
    {
        const auto area = getLocalBounds().toFloat().reduced (0.5f);
        const auto on = getToggleState();

        if (on)
        {
            g.setColour (red.withAlpha (0.3f));
            g.drawRect (area.expanded (1.5f), 2.0f);
            g.setGradientFill (vertical (redDeep, juce::Colour (0xff2a070c), area));
        }
        else
        {
            g.setGradientFill (vertical (highlighted ? juce::Colour (0xff241f2b) : juce::Colour (0xff1b1721), juce::Colour (0xff110f15), area));
        }

        g.fillRect (area);
        g.setColour (on ? redDark : juce::Colour (0xff3a3242));
        g.drawRect (area, 1.0f);
        g.setFont (spaced (11.0f, false, 0.1f));
        g.setColour (on ? juce::Colours::white : juce::Colour (0xffb9b0c6));
        g.drawText (getButtonText(), area, juce::Justification::centred, false);
    }

    //==============================================================================

    Meter::Meter (SolPadProcessor& padToShow) : pad (padToShow)
    {
        setInterceptsMouseClicks (false, false);
        startTimerHz (30);
    }

    void Meter::timerCallback()
    {
        for (int c = 0; c < 2; ++c)
            shown[(size_t) c] = std::max (pad.getOutputLevel (c), shown[(size_t) c] * 0.88f);

        repaint();
    }

    void Meter::paint (juce::Graphics& g)
    {
        const auto area = getLocalBounds().toFloat();
        const auto barHeight = area.getHeight() * 0.36f;

        for (int c = 0; c < 2; ++c)
        {
            const auto bar = juce::Rectangle<float> (area.getX(), area.getY() + (float) c * (area.getHeight() - barHeight), area.getWidth(), barHeight);
            g.setColour (juce::Colour (0xff2a2430));
            g.fillRect (bar);
            const auto db = juce::Decibels::gainToDecibels (shown[(size_t) c], -60.0f);
            const auto fill = bar.withWidth (bar.getWidth() * juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f));
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xff7a0c14), fill.getX(), 0.0f, red, bar.getRight(), 0.0f, false));
            g.fillRect (fill);
        }
    }
}
