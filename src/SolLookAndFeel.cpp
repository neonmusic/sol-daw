#include "SolLookAndFeel.h"
#include "FileDialogs.h"
#include "SolColours.h"

SolLookAndFeel::SolLookAndFeel()
{
    using namespace SolColours;

    setColourScheme ({ window,        // fondo delle finestre
                       panel,         // fondo dei controlli
                       raised,        // fondo dei menu
                       outline,       // bordi
                       text,          // scritte
                       raised,        // riempimenti
                       juce::Colours::white, // scritte evidenziate
                       accent,        // evidenziato
                       text });       // scritte dei menu

    setColour (juce::ResizableWindow::backgroundColourId, window);
    setColour (juce::DocumentWindow::backgroundColourId, window);

    setColour (juce::TextButton::buttonColourId, raised);
    setColour (juce::TextButton::buttonOnColourId, accent);
    setColour (juce::TextButton::textColourOffId, text);
    setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    setColour (juce::ToggleButton::textColourId, text);
    setColour (juce::ToggleButton::tickColourId, juce::Colours::white);
    setColour (juce::ToggleButton::tickDisabledColourId, textDim);

    setColour (juce::Label::textColourId, text);
    setColour (juce::ComboBox::backgroundColourId, raised);
    setColour (juce::ComboBox::outlineColourId, outline);
    setColour (juce::ComboBox::arrowColourId, textDim);
    setColour (juce::PopupMenu::backgroundColourId, raised);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, accent);
    setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);

    setColour (juce::Slider::rotarySliderFillColourId, accent);
    setColour (juce::Slider::rotarySliderOutlineColourId, window);
    setColour (juce::Slider::thumbColourId, accentLight);
    setColour (juce::Slider::textBoxTextColourId, text);
    setColour (juce::Slider::textBoxBackgroundColourId, window);
    setColour (juce::Slider::textBoxOutlineColourId, outline);
    setColour (juce::Slider::textBoxHighlightColourId, accentDark);

    setColour (juce::TextEditor::backgroundColourId, window);
    setColour (juce::TextEditor::textColourId, text);
    setColour (juce::TextEditor::outlineColourId, outline);
    setColour (juce::TextEditor::focusedOutlineColourId, accent);
    setColour (juce::TextEditor::highlightColourId, accentDark);

    setColour (juce::ScrollBar::thumbColourId, outline);
    setColour (juce::AlertWindow::backgroundColourId, panel);
    setColour (juce::AlertWindow::textColourId, text);
    setColour (juce::AlertWindow::outlineColourId, outline);
    setColour (juce::TooltipWindow::backgroundColourId, raised);
    setColour (juce::TooltipWindow::textColourId, text);
    setColour (juce::TooltipWindow::outlineColourId, outline);
}

// Pulsanti: rettangoli con una sfumatura leggera; rossi quando sono accesi
void SolLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour& backgroundColour,
                                           bool isMouseOverButton, bool isButtonDown)
{
    const auto area = button.getLocalBounds().toFloat().reduced (0.5f);
    const auto on = button.getToggleState();

    // Acceso: rosso, oppure il colore scelto per quel pulsante (il Solo del mixer, per esempio)
    auto base = on ? (button.isColourSpecified (juce::TextButton::buttonOnColourId)
                          ? button.findColour (juce::TextButton::buttonOnColourId) : SolColours::accent)
                   : backgroundColour;

    if (! button.isEnabled())
        base = base.withMultipliedAlpha (0.5f);
    else if (isButtonDown)
        base = base.darker (0.3f);
    else if (isMouseOverButton)
        base = on ? base.brighter (0.1f) : SolColours::raisedLight;

    g.setGradientFill (SolColours::verticalShade (base, area, 0.04f));
    g.fillRect (area);

    // Linea sottile; sotto il mouse diventa rossa
    g.setColour (on ? SolColours::accentLight.withAlpha (0.7f)
                    : isMouseOverButton && button.isEnabled() ? SolColours::accent.withAlpha (0.7f) : SolColours::outline);
    g.drawRect (area, 1.0f);
}

// Caselle (Metronomo, Loop...): quadrato, rosso pieno quando è spuntato
void SolLookAndFeel::drawTickBox (juce::Graphics& g, juce::Component& component, float x, float y, float w, float h,
                                  bool ticked, bool isEnabled, bool isMouseOverButton, bool)
{
    const juce::Rectangle<float> box (x, y, w, h);
    const auto alpha = isEnabled ? 1.0f : 0.5f;

    g.setColour ((ticked ? SolColours::accent : SolColours::window).withMultipliedAlpha (alpha));
    g.fillRect (box);

    g.setColour ((isMouseOverButton ? SolColours::textDim : SolColours::outline).withMultipliedAlpha (alpha));
    g.drawRect (box, 1.0f);

    if (ticked)
    {
        const auto tick = getTickShape (0.75f);
        g.setColour (component.findColour (juce::ToggleButton::tickColourId).withMultipliedAlpha (alpha));
        g.fillPath (tick, tick.getTransformToScaleToFit (box.reduced (box.getWidth() * 0.22f), true));
    }
}

// Manopole: un anello scuro con l'arco rosso del valore e una lineetta che indica la posizione
void SolLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height, float sliderPos,
                                       float minSliderPos, float maxSliderPos, juce::Slider::SliderStyle style, juce::Slider& slider)
{
    if (style != juce::Slider::LinearVertical)
    {
        LookAndFeel_V4::drawLinearSlider (g, x, y, width, height, sliderPos, minSliderPos, maxSliderPos, style, slider);
        return;
    }

    const auto area = juce::Rectangle<int> (x, y, width, height).toFloat();
    const auto centreX = area.getCentreX();

    g.setColour (SolColours::outline);
    g.fillRect (juce::Rectangle<float> (centreX - 1.0f, area.getY(), 2.0f, area.getHeight()));

    const auto thumb = juce::Rectangle<float> (std::min (18.0f, area.getWidth()), 10.0f).withCentre ({ centreX, sliderPos });
    g.setColour (SolColours::window);
    g.fillRect (thumb.expanded (1.0f));
    g.setGradientFill (SolColours::verticalShade (slider.isMouseOverOrDragging() ? juce::Colours::white : SolColours::text, thumb, 0.1f));
    g.fillRect (thumb);
    g.setColour (SolColours::window);
    g.fillRect (thumb.withSizeKeepingCentre (thumb.getWidth() - 6.0f, 1.0f));
}

void SolLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float sliderPos,
                                       float rotaryStartAngle, float rotaryEndAngle, juce::Slider& slider)
{
    const auto area = juce::Rectangle<int> (x, y, width, height).toFloat().reduced (6.0f);
    const auto radius = std::min (area.getWidth(), area.getHeight()) / 2.0f;
    const auto centre = area.getCentre();
    const auto angle = rotaryStartAngle + sliderPos * (rotaryEndAngle - rotaryStartAngle);
    const auto lineWidth = std::max (3.0f, radius * 0.16f);
    const auto arcRadius = radius - lineWidth / 2.0f;

    juce::Path track;
    track.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f, rotaryStartAngle, rotaryEndAngle, true);
    g.setColour (SolColours::window);
    g.strokePath (track, juce::PathStrokeType (lineWidth, juce::PathStrokeType::curved, juce::PathStrokeType::butt));

    if (slider.isEnabled())
    {
        // Una manopola da -x a +x (il pan) si colora dal centro
        const auto bipolar = slider.getMinimum() < 0.0 && juce::exactlyEqual (slider.getMinimum(), -slider.getMaximum());
        const auto from = bipolar ? (rotaryStartAngle + rotaryEndAngle) * 0.5f : rotaryStartAngle;

        juce::Path value;
        value.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f, std::min (from, angle), std::max (from, angle), true);
        g.setColour (SolColours::accent);
        g.strokePath (value, juce::PathStrokeType (lineWidth, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
    }

    // Il pomello al centro, con una sfumatura leggera
    const auto knobRadius = arcRadius - lineWidth * 1.2f;
    const auto knob = juce::Rectangle<float> (knobRadius * 2.0f, knobRadius * 2.0f).withCentre (centre);
    g.setGradientFill (SolColours::verticalShade (SolColours::raisedLight, knob, 0.15f));
    g.fillEllipse (knob);
    g.setColour (SolColours::outline);
    g.drawEllipse (knob, 1.0f);

    const auto pointerEnd = centre.getPointOnCircumference (knobRadius * 0.85f, angle);
    const auto pointerStart = centre.getPointOnCircumference (knobRadius * 0.25f, angle);
    g.setColour (SolColours::text);
    g.drawLine ({ pointerStart, pointerEnd }, 2.0f);
}

void SolLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool,
                                   int, int, int, int, juce::ComboBox& box)
{
    const auto area = juce::Rectangle<int> (width, height).toFloat().reduced (0.5f);

    g.setGradientFill (SolColours::verticalShade (box.findColour (juce::ComboBox::backgroundColourId), area));
    g.fillRect (area);
    g.setColour (box.hasKeyboardFocus (true) ? SolColours::accent : SolColours::outline);
    g.drawRect (area, 1.0f);

    // Freccina verso il basso a destra
    const auto arrowZone = juce::Rectangle<float> ((float) width - 24.0f, 0.0f, 16.0f, (float) height).reduced (3.0f, (float) height * 0.38f);
    juce::Path arrow;
    arrow.addTriangle (arrowZone.getX(), arrowZone.getY(), arrowZone.getRight(), arrowZone.getY(),
                       arrowZone.getCentreX(), arrowZone.getBottom());
    g.setColour (box.findColour (juce::ComboBox::arrowColourId).withAlpha (box.isEnabled() ? 1.0f : 0.3f));
    g.fillPath (arrow);
}

void SolLookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int width, int height)
{
    g.fillAll (SolColours::raised);
    g.setColour (SolColours::outline);
    g.drawRect (0, 0, width, height, 1);
}

// Barre di scorrimento: binario scuro e cursore rettangolare, rosso mentre lo trascini
void SolLookAndFeel::drawScrollbar (juce::Graphics& g, juce::ScrollBar&, int x, int y, int width, int height,
                                    bool isScrollbarVertical, int thumbStartPosition, int thumbSize,
                                    bool isMouseOver, bool isMouseDown)
{
    g.setColour (SolColours::window);
    g.fillRect (x, y, width, height);

    // Un cursore sottile al centro del binario
    const auto thumb = isScrollbarVertical ? juce::Rectangle<int> (x + width / 2 - 2, thumbStartPosition, 4, thumbSize)
                                           : juce::Rectangle<int> (thumbStartPosition, y + height / 2 - 2, thumbSize, 4);

    g.setColour (isMouseDown ? SolColours::accent : isMouseOver ? SolColours::textDim : SolColours::outline.brighter (0.4f));
    g.fillRect (thumb);
}

void SolLookAndFeel::drawTextEditorOutline (juce::Graphics& g, int width, int height, juce::TextEditor& editor)
{
    if (! editor.isEnabled())
        return;

    g.setColour (editor.hasKeyboardFocus (true) && ! editor.isReadOnly() ? SolColours::accent : SolColours::outline);
    g.drawRect (0, 0, width, height, 1);
}

void SolLookAndFeel::fillTextEditorBackground (juce::Graphics& g, int, int, juce::TextEditor& editor)
{
    g.fillAll (editor.findColour (juce::TextEditor::backgroundColourId));
}

//==============================================================================
// Scritte compatte: al massimo 13 punti nei controlli

juce::Font SolLookAndFeel::getTextButtonFont (juce::TextButton&, int buttonHeight)
{
    return juce::FontOptions (std::min (13.0f, (float) buttonHeight * 0.6f));
}

juce::Font SolLookAndFeel::getComboBoxFont (juce::ComboBox& box)
{
    return juce::FontOptions (std::min (13.0f, (float) box.getHeight() * 0.65f));
}

void SolLookAndFeel::drawMenuBarBackground (juce::Graphics& g, int width, int height, bool, juce::MenuBarComponent&)
{
    g.fillAll (SolColours::window);
    g.setColour (SolColours::outline);
    g.fillRect (0, height - 1, width, 1);
}

void SolLookAndFeel::drawMenuBarItem (juce::Graphics& g, int width, int height, int, const juce::String& itemText,
                                      bool isMouseOverItem, bool isMenuOpen, bool, juce::MenuBarComponent& menuBar)
{
    if (isMenuOpen || (isMouseOverItem && menuBar.isEnabled()))
    {
        g.setColour (isMenuOpen ? SolColours::accentDark : SolColours::raisedLight);
        g.fillRect (0, 0, width, height - 1);
    }

    g.setColour (isMenuOpen ? juce::Colours::white : menuBar.isEnabled() ? SolColours::text : SolColours::textDim);
    g.setFont (getMenuBarFont (menuBar, 0, itemText));
    g.drawFittedText (itemText, 0, 0, width, height - 1, juce::Justification::centred, 1);
}

juce::Font SolLookAndFeel::getMenuBarFont (juce::MenuBarComponent&, int, const juce::String&)
{
    return juce::FontOptions (13.5f);
}

juce::Font SolLookAndFeel::getPopupMenuFont()
{
    return juce::FontOptions (14.0f);
}

// Le scritte lasciate alla grandezza normale di JUCE (15) diventano un po' più piccole;
// quelle con una grandezza scelta apposta (titoli, posizione) restano com'erano
juce::Font SolLookAndFeel::getLabelFont (juce::Label& label)
{
    const auto font = label.getFont();
    return std::abs (font.getHeight() - 15.0f) < 0.01f ? font.withHeight (13.0f) : font;
}

// Come quella di JUCE, ma con la scritta a 13 punti
void SolLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& button,
                                       bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown)
{
    const auto fontSize = std::min (13.0f, (float) button.getHeight() * 0.7f);
    const auto tickWidth = fontSize * 1.1f;

    drawTickBox (g, button, 4.0f, ((float) button.getHeight() - tickWidth) * 0.5f, tickWidth, tickWidth,
                 button.getToggleState(), button.isEnabled(), shouldDrawButtonAsHighlighted, shouldDrawButtonAsDown);

    g.setColour (button.findColour (juce::ToggleButton::textColourId).withMultipliedAlpha (button.isEnabled() ? 1.0f : 0.5f));
    g.setFont (fontSize);
    g.drawFittedText (button.getButtonText(),
                      button.getLocalBounds().withTrimmedLeft (juce::roundToInt (tickWidth) + 10).withTrimmedRight (2),
                      juce::Justification::centredLeft, 10);
}

std::unique_ptr<juce::AlertWindow> SolLookAndFeel::createAlertWindowForOptions (const juce::MessageBoxOptions& options)
{
    auto alert = LookAndFeel_V4::createAlertWindowForOptions (options);

    if (alert != nullptr && options.getParentComponent() == nullptr)
        FileDialogs::placeInside (*alert, options.getAssociatedComponent());

    return alert;
}
