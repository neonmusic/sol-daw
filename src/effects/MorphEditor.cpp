#include "MorphEditor.h"

namespace
{
    juce::Rectangle<int> lastWindowBounds; // dove era SOL MORPH grande (finché Sol DAW è aperto)

    float parameterValue (MorphProcessor& morph, const char* id)
    {
        return morph.parameters.getRawParameterValue (id)->load();
    }

    void setParameter (MorphProcessor& morph, const char* id, float plain)
    {
        if (auto* p = morph.parameters.getParameter (id))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->convertTo0to1 (plain));
            p->endChangeGesture();
        }
    }

    // I comandi di SOL MORPH, uguali nel pannello piccolo e in quello grande
    // near: il pezzo dove si è cliccato (il menu dei preset si apre lì)
    // SOL MORPH grande si nasconde (sta sempre sopra e coprirebbe la stampa); OPEN lo riapre
    std::function<void()> hideBigWindowOf (juce::Component& inside)
    {
        return [safe = juce::Component::SafePointer<juce::Component> (&inside)]
        {
            if (safe != nullptr)
                if (auto* window = safe->findParentComponentOfClass<MorphWindow>())
                    window->setVisible (false);
        };
    }

    // beforeRender: prima di RENDER (SOL MORPH grande si nasconde, se no copre la stampa)
    void showMorphMenu (MorphProcessor& morph, juce::Component& near, std::function<void()> openBig, std::function<void()> beforeRender = nullptr)
    {
        juce::PopupMenu menu;
        menu.addSectionHeader ("SOL MORPH");
        menu.addItem ("GENERATE a new sound (" + morph.getGenerateStyle() + ")", [&morph] { MorphLook::generateNow (morph); });
        juce::PopupMenu styles;
        MorphLook::addStyleItems (styles, morph);
        menu.addSubMenu ("GENERATE style", styles);
        menu.addItem ("Presets...", [safeNear = juce::Component::SafePointer<juce::Component> (&near), &morph]
        {
            if (safeNear != nullptr)
                MorphLook::showPresets (*safeNear, morph);
        });
        juce::PopupMenu render;
        MorphLook::addRenderItems (render, morph, beforeRender);
        menu.addSubMenu ("RENDER to audio", render);
        menu.addSeparator();
        menu.addItem ("Back to the original sound (Morph 0)", [&morph] { setParameter (morph, "morph", 0.0f); });
        menu.addItem ("Halfway to texture", [&morph] { setParameter (morph, "morph", 0.5f); });
        menu.addItem ("All the way to texture", [&morph] { setParameter (morph, "morph", 1.0f); });
        menu.addItem ("Halfway to rhythm", [&morph] { setParameter (morph, "morph", -0.5f); });
        menu.addItem ("All the way to rhythm", [&morph] { setParameter (morph, "morph", -1.0f); });
        juce::PopupMenu rhythm;
        MorphLook::addPatternItems (rhythm, morph);
        menu.addSubMenu ("Rhythm pattern", rhythm);
        juce::PopupMenu lab, evolve;
        MorphLook::addLabItems (lab, morph);
        MorphLook::addEvolveItems (evolve, morph);
        menu.addSubMenu ("LAB: Source B (" + MorphLook::labSourceName (morph) + ")", lab);
        menu.addSubMenu ("EVOLVE", evolve);
        const auto frozen = parameterValue (morph, "freeze") >= 0.5f;
        menu.addItem (frozen ? "Unfreeze" : "Freeze the sound now", [&morph, frozen] { setParameter (morph, "freeze", frozen ? 0.0f : 1.0f); });

        if (openBig != nullptr)
        {
            menu.addSeparator();
            menu.addItem ("Open SOL MORPH big", openBig);
        }

        menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
    }

    void paintTitle (juce::Graphics& g, juce::Rectangle<float> area, float size)
    {
        juce::Font font (juce::FontOptions (size, juce::Font::bold));
        font.setExtraKerningFactor (0.18f);
        g.setFont (font);
        g.setColour (juce::Colours::white);
        g.drawText ("SOL", area, juce::Justification::centredLeft, false);
        g.setColour (FxLook::red);
        g.drawText ("MORPH", area.withTrimmedLeft (juce::GlyphArrangement::getStringWidth (font, "SOL ")), juce::Justification::centredLeft, false);
    }
}

//==============================================================================

namespace MorphLook
{
    Spectrum::Spectrum (MorphProcessor& morphToShow) : morph (morphToShow)
    {
        setInterceptsMouseClicks (false, false);
        startTimerHz (30);
    }

    void Spectrum::resized()
    {
        image = juce::Image (juce::Image::ARGB, std::max (1, getWidth()), std::max (1, getHeight()), true);
    }

    void Spectrum::timerCallback()
    {
        if (! image.isValid())
            return;

        // Lo spettro scorre a sinistra; a destra la colonna nuova: rossa il suono vero, viola quello che si scioglie
        constexpr int step = 2;
        const auto w = image.getWidth(), h = image.getHeight();
        image.moveImageSection (0, 0, step, 0, w - step, h);
        image.clear ({ w - step, 0, step, h });
        juce::Graphics g (image);

        const auto texture = morph.getTextureNow();
        const auto colour = FxLook::red.interpolatedWith (FxLook::violet, texture);
        const auto bandHeight = (float) h / (float) MorphProcessor::numBands;

        for (int b = 0; b < MorphProcessor::numBands; ++b)
        {
            const auto level = morph.getBandOut (b);

            if (level < 0.1f)
                continue;

            const auto strength = std::pow ((level - 0.1f) / 0.9f, 1.1f);
            g.setColour (colour.withAlpha (juce::jlimit (0.0f, 1.0f, strength)));
            g.fillRect (juce::Rectangle<float> ((float) (w - step), (float) h - (float) (b + 1) * bandHeight, (float) step, bandHeight + 0.5f));
        }

        repaint();
    }

    void Spectrum::paint (juce::Graphics& g)
    {
        const auto area = getLocalBounds().toFloat();
        FxLook::paintWell (g, area);
        g.drawImageAt (image, 0, 0);

        const auto morphNow = morph.getMorphNow();
        const auto cutting = morphNow < -0.005f, melting = morphNow > 0.005f;
        const auto lab = morph.isLabOn();
        const auto sourceName = lab ? labSourceName (morph) : juce::String();
        const auto keyName = MorphProcessor::keyNames()[juce::roundToInt (parameterValue (morph, "key"))];
        const auto scaleName = MorphProcessor::scaleNames()[juce::roundToInt (parameterValue (morph, "scale"))];
        const auto frozen = parameterValue (morph, "freeze") >= 0.5f;
        const auto text = frozen ? juce::String (cutting ? "FROZEN, cut in time" : "FROZEN")
                        : cutting ? juce::String::fromUTF8 ("OUT \xc2\xb7 cut in time: ") + morph.patternName().toLowerCase() + ", "
                                        + MorphProcessor::rateName (juce::roundToInt (parameterValue (morph, "rhythmRate")))
                        : melting ? juce::String::fromUTF8 ("OUT \xc2\xb7 melting into ") + keyName + " " + scaleName.toLowerCase()
                        : lab ? juce::String::fromUTF8 ("OUT \xc2\xb7 with the colour of ") + sourceName
                        : juce::String::fromUTF8 ("OUT \xc2\xb7 the sound as it is");
        FxLook::smallText (g, text, area.reduced (8.0f, 4.0f), juce::Justification::bottomLeft,
                           cutting ? FxLook::red : melting || frozen || lab ? FxLook::violetLight : FxLook::dim);

        if (lab)
            FxLook::smallText (g, juce::String::fromUTF8 ("LAB \xe2\x86\x90 ") + sourceName, area.reduced (8.0f, 4.0f), juce::Justification::topRight,
                               FxLook::violetLight);
    }

    //==============================================================================

    Slider::Slider (MorphProcessor& morphToMove) : morph (morphToMove)
    {
        parameter = morph.parameters.getParameter ("morph");

        if (parameter != nullptr)
        {
            attachment = std::make_unique<juce::ParameterAttachment> (*parameter, [this] (float newValue) { value = newValue; repaint(); }, nullptr);
            attachment->sendInitialUpdate();
        }

        setTooltip ("MORPH: drag up towards TEXTURE (the sound melts into a pad), down towards RHYTHM (the sound is cut in time); "
                    "in the centre the sound is as it is. Double-click: back to the centre. The small ring: where EVOLVE takes it");
        startTimerHz (30);
    }

    Slider::~Slider() = default;

    void Slider::timerCallback()
    {
        if (const auto now = morph.getMorphNow(); std::abs (now - shownMoved) > 0.002f)
        {
            shownMoved = now;
            repaint();
        }
    }

    juce::Rectangle<float> Slider::track() const
    {
        auto area = getLocalBounds().toFloat();
        area.removeFromTop (18.0f);
        area.removeFromBottom (34.0f);
        return area.withSizeKeepingCentre (std::min (40.0f, area.getWidth() * 0.5f), area.getHeight());
    }

    void Slider::paint (juce::Graphics& g)
    {
        const auto area = getLocalBounds().toFloat();
        const auto t = track();
        const auto centreY = t.getCentreY();
        const auto travel = t.getHeight() * 0.5f - t.getWidth() * 0.5f;
        const auto y = centreY - value * travel;

        juce::Font label (juce::FontOptions (11.0f, juce::Font::bold));
        label.setExtraKerningFactor (0.15f);
        g.setFont (label);
        g.setColour (FxLook::violetLight);
        g.drawText ("TEXTURE", area.withHeight (16.0f), juce::Justification::centred, false);
        g.setColour (value < 0.0f ? FxLook::red : FxLook::red.withAlpha (0.6f));
        g.drawText ("RHYTHM", juce::Rectangle<float> (area.getX(), t.getBottom() + 2.0f, area.getWidth(), 14.0f), juce::Justification::centred, false);

        // La capsula: viola in alto, scura al centro, rossa in basso
        juce::ColourGradient fill (FxLook::violetDark, 0.0f, t.getY(), juce::Colour (0xff8a0f18), 0.0f, t.getBottom(), false);
        fill.addColour (0.5, juce::Colour (0xff1a1420));
        g.setGradientFill (fill);
        g.fillRoundedRectangle (t, t.getWidth() * 0.5f);
        g.setColour (FxLook::edge);
        g.drawRoundedRectangle (t, t.getWidth() * 0.5f, 1.0f);

        // Dal centro al punto: quanto è trasformato
        const auto column = t.withSizeKeepingCentre (t.getWidth() - 12.0f, std::abs (y - centreY)).withY (std::min (y, centreY));
        g.setColour ((value >= 0.0f ? FxLook::violet : FxLook::red).withAlpha (0.35f));
        g.fillRect (column);

        g.setColour (FxLook::dim);
        const float dashes[] { 2.0f, 3.0f };
        juce::Path line, dashed;
        line.startNewSubPath (t.getX() - 8.0f, centreY);
        line.lineTo (t.getRight() + 8.0f, centreY);
        juce::PathStrokeType (1.0f).createDashedStroke (dashed, line, dashes, 2);
        g.fillPath (dashed);

        // La pallina, con l'alone
        const auto orb = juce::Point<float> (t.getCentreX(), y);
        const auto glow = value >= 0.0f ? FxLook::violet : FxLook::red;
        g.setColour (glow.withAlpha (0.25f));
        g.fillEllipse (juce::Rectangle<float> (40.0f, 40.0f).withCentre (orb));
        g.setColour (juce::Colour (0xff1c1822));
        g.fillEllipse (juce::Rectangle<float> (26.0f, 26.0f).withCentre (orb));
        g.setColour (dragging ? juce::Colours::white : FxLook::violetLight);
        g.drawEllipse (juce::Rectangle<float> (26.0f, 26.0f).withCentre (orb), 2.0f);

        for (int i = -1; i <= 1; ++i)
            g.drawLine (orb.x - 6.0f, orb.y + (float) i * 4.0f, orb.x + 6.0f, orb.y + (float) i * 4.0f, 1.4f);

        // EVOLVE: un anello dove la porta adesso
        const auto moved = morph.getMorphNow();

        if (morph.getEvolvePhase() >= 0.0f && std::abs (moved - value) > 0.01f)
        {
            const auto ghost = juce::Point<float> (t.getCentreX(), centreY - moved * travel);
            g.setColour (FxLook::violet.withAlpha (0.3f));
            g.fillEllipse (juce::Rectangle<float> (28.0f, 28.0f).withCentre (ghost));
            g.setColour (FxLook::violetLight);
            g.drawEllipse (juce::Rectangle<float> (18.0f, 18.0f).withCentre (ghost), 1.6f);
        }

        const auto amount = juce::roundToInt (value * 100.0f);
        g.setFont (juce::FontOptions (12.5f, juce::Font::bold));
        g.setColour (juce::Colours::white);
        g.drawText ("MORPH " + juce::String (amount > 0 ? "+" : "") + juce::String (amount),
                    juce::Rectangle<float> (area.getX(), area.getBottom() - 16.0f, area.getWidth(), 16.0f), juce::Justification::centred, false);
    }

    void Slider::set (float newValue)
    {
        if (attachment != nullptr)
            attachment->setValueAsPartOfGesture (juce::jlimit (-1.0f, 1.0f, newValue));
    }

    void Slider::mouseDown (const juce::MouseEvent& event)
    {
        if (event.mods.isPopupMenu())
        {
            showMorphMenu (morph, *this, nullptr, hideBigWindowOf (*this));
            return;
        }

        dragging = true;
        dragStart = value;

        if (attachment != nullptr)
            attachment->beginGesture();
    }

    void Slider::mouseDrag (const juce::MouseEvent& event)
    {
        if (! dragging)
            return;

        const auto t = track();
        const auto travel = std::max (1.0f, t.getHeight() * 0.5f - t.getWidth() * 0.5f);
        const auto fine = event.mods.isShiftDown() ? 0.2f : 1.0f;
        set (dragStart - (float) event.getDistanceFromDragStartY() / travel * fine);
    }

    void Slider::mouseUp (const juce::MouseEvent&)
    {
        if (! dragging)
            return;

        dragging = false;

        if (attachment != nullptr)
            attachment->endGesture();

        repaint();
    }

    void Slider::mouseDoubleClick (const juce::MouseEvent&)
    {
        if (attachment != nullptr)
            attachment->setValueAsCompleteGesture (0.0f);
    }

    //==============================================================================

    void addPatternItems (juce::PopupMenu& menu, MorphProcessor& morph)
    {
        const auto current = morph.patternName();

        for (const auto& [name, pattern] : MorphProcessor::rhythmPatterns())
            menu.addItem (name, true, name == current, [&morph, pattern] { morph.setSteps (pattern); });

        menu.addSeparator();
        menu.addItem ("Random pattern", [&morph] { morph.randomSteps(); });
        menu.addItem ("All steps on", [&morph]
        {
            std::array<bool, MorphProcessor::numSteps> all;
            all.fill (true);
            morph.setSteps (all);
        });
        menu.addItem ("All steps off", [&morph] { morph.setSteps ({}); });
        menu.addItem (juce::String::fromUTF8 ("Shift left \xe2\x97\x82"), [&morph]
        {
            auto steps = morph.getSteps();
            std::rotate (steps.begin(), steps.begin() + 1, steps.end());
            morph.setSteps (steps);
        });
        menu.addItem (juce::String::fromUTF8 ("Shift right \xe2\x96\xb8"), [&morph]
        {
            auto steps = morph.getSteps();
            std::rotate (steps.rbegin(), steps.rbegin() + 1, steps.rend());
            morph.setSteps (steps);
        });
        menu.addItem ("Invert", [&morph]
        {
            auto steps = morph.getSteps();

            for (auto& step : steps)
                step = ! step;

            morph.setSteps (steps);
        });
    }

    juce::String labSourceName (MorphProcessor& morph)
    {
        const auto [kind, index] = morph.getLabSource();

        if (kind == Sidechain::Kind::none)
            return "none";

        if (Sidechain::listChoices != nullptr)
            for (const auto& choice : Sidechain::listChoices (&morph))
                if (choice.kind == kind && choice.index == index)
                    return choice.name;

        return "(gone)";
    }

    void addLabItems (juce::PopupMenu& menu, MorphProcessor& morph)
    {
        const auto [kind, index] = morph.getLabSource();
        menu.addItem ("None", true, kind == Sidechain::Kind::none, [&morph] { morph.setLabSource (Sidechain::Kind::none, -1); });
        const auto choices = Sidechain::listChoices != nullptr ? Sidechain::listChoices (&morph) : std::vector<Sidechain::Choice>();

        if (choices.empty())
            menu.addItem ("(no other tracks yet)", false, false, nullptr);
        else
            menu.addSeparator();

        for (const auto& choice : choices)
            menu.addItem (choice.name, true, kind == choice.kind && index == choice.index,
                          [&morph, choice] { morph.setLabSource (choice.kind, choice.index); });
    }

    void addEvolveItems (juce::PopupMenu& menu, MorphProcessor& morph)
    {
        const auto on = parameterValue (morph, "evolveOn") >= 0.5f;
        menu.addItem (on ? "Switch EVOLVE off" : "Switch EVOLVE on", [&morph, on] { setParameter (morph, "evolveOn", on ? 0.0f : 1.0f); });

        auto choices = [&morph] (const char* id, const juce::StringArray& names)
        {
            juce::PopupMenu sub;
            const auto now = juce::roundToInt (parameterValue (morph, id));

            for (int i = 0; i < names.size(); ++i)
                sub.addItem (names[i], true, i == now, [&morph, id, i] { setParameter (morph, id, (float) i); });

            return sub;
        };

        menu.addSubMenu ("Length", choices ("evolveLength", MorphProcessor::evolveLengthNames()));
        menu.addSubMenu ("Shape", choices ("evolveShape", MorphProcessor::evolveShapeNames()));
        menu.addSubMenu ("Moves", choices ("evolveTarget", MorphProcessor::evolveTargetNames()));

        juce::PopupMenu amounts;
        const auto now = juce::roundToInt (parameterValue (morph, "evolveAmount") * 100.0f);

        for (const auto amount : { 100, 80, 50, 25, -25, -50, -80, -100 })
            amounts.addItem ((amount > 0 ? "+" : "") + juce::String (amount) + " %", true, amount == now,
                             [&morph, amount] { setParameter (morph, "evolveAmount", (float) amount / 100.0f); });

        menu.addSubMenu ("Amount", amounts);
    }

    Evolve::Evolve (MorphProcessor& morphToShow) : morph (morphToShow)
    {
        setTooltip ("EVOLVE: the curve that moves the knob by itself, in time with the song (the red line: where it is now). "
                    "Click or right-click: length, shape, what it moves, amount");
        startTimerHz (30);
    }

    void Evolve::timerCallback()
    {
        repaint();
    }

    void Evolve::paint (juce::Graphics& g)
    {
        const auto area = getLocalBounds().toFloat();
        FxLook::paintWell (g, area);
        const auto on = parameterValue (morph, "evolveOn") >= 0.5f;
        const auto amount = parameterValue (morph, "evolveAmount");
        const auto shape = juce::roundToInt (parameterValue (morph, "evolveShape"));
        const auto inner = area.reduced (4.0f, 6.0f);
        const auto colour = (amount >= 0.0f ? FxLook::violet : FxLook::red).withAlpha (on ? 1.0f : 0.35f);
        const auto phase = morph.getEvolvePhase();

        // La curva: in su quanto sposta (all'ingiù se Amount è sotto zero)
        auto yAt = [&] (float x)
        {
            const auto v = MorphProcessor::evolveCurve (shape, (double) ((x - inner.getX()) / inner.getWidth())) * std::abs (amount);
            return amount >= 0.0f ? inner.getBottom() - v * inner.getHeight() : inner.getY() + v * inner.getHeight();
        };

        juce::Path curve, filled;
        const auto base = amount >= 0.0f ? inner.getBottom() : inner.getY();
        filled.startNewSubPath (inner.getX(), base);

        for (auto x = inner.getX(); x <= inner.getRight() + 0.5f; x += 2.0f)
        {
            const auto y = yAt (std::min (x, inner.getRight()));

            if (x <= inner.getX())
                curve.startNewSubPath (x, y);
            else
                curve.lineTo (x, y);

            filled.lineTo (x, y);
        }

        filled.lineTo (inner.getRight(), base);
        filled.closeSubPath();
        g.setColour (colour.withAlpha (on ? 0.18f : 0.08f));
        g.fillPath (filled);
        g.setColour (colour.withAlpha (on ? 0.35f : 0.1f));
        g.strokePath (curve, juce::PathStrokeType (5.0f));
        g.setColour (colour);
        g.strokePath (curve, juce::PathStrokeType (1.8f));

        if (on && phase >= 0.0f)
        {
            const auto x = inner.getX() + phase * inner.getWidth();
            const float dashes[] { 3.0f, 3.0f };
            juce::Path line, dashed;
            line.startNewSubPath (x, area.getY() + 2.0f);
            line.lineTo (x, area.getBottom() - 2.0f);
            juce::PathStrokeType (1.0f).createDashedStroke (dashed, line, dashes, 2);
            g.setColour (FxLook::red);
            g.fillPath (dashed);
            g.setColour (juce::Colours::white);
            g.fillEllipse (juce::Rectangle<float> (6.0f, 6.0f).withCentre ({ x, yAt (x) }));
        }

        if (! on)
            FxLook::smallText (g, "off", area.reduced (6.0f, 3.0f), juce::Justification::topRight);
    }

    void Evolve::mouseDown (const juce::MouseEvent&)
    {
        juce::PopupMenu menu;
        addEvolveItems (menu, morph);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this));
    }

    Action::Action (const juce::String& buttonText) : text (buttonText)
    {
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    void Action::paint (juce::Graphics& g)
    {
        const auto area = getLocalBounds().toFloat().reduced (1.5f);
        const auto accent = FxLook::violetDark;

        if (down)
        {
            g.setColour (accent.withAlpha (0.3f));
            g.fillPath (FxLook::chamfered (area.expanded (1.5f), 5.0f));
        }

        g.setColour (down ? accent.withMultipliedBrightness (0.85f) : accent.withAlpha (0.18f));
        g.fillPath (FxLook::chamfered (area, 4.0f));
        g.setColour (accent.brighter (0.3f));
        g.strokePath (FxLook::chamfered (area, 4.0f), juce::PathStrokeType (1.0f));
        g.setColour (juce::Colours::white);
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold).withKerningFactor (0.15f));
        g.drawText (text, getLocalBounds(), juce::Justification::centred, false);
    }

    void Action::mouseDown (const juce::MouseEvent& event)
    {
        if (event.mods.isPopupMenu())
        {
            if (onMenu != nullptr)
                onMenu();

            return;
        }

        down = true;
        repaint();

        if (onPress != nullptr)
            onPress();
    }

    void Action::mouseUp (const juce::MouseEvent&)
    {
        down = false;
        repaint();
    }

    void generateNow (MorphProcessor& morph)
    {
        juce::Random random;
        morph.applyPreset (MorphProcessor::generate (morph.getGenerateStyle(), random));
    }

    void addStyleItems (juce::PopupMenu& menu, MorphProcessor& morph)
    {
        static const juce::StringArray hints { "any style, at random", "a soft chord from any sound", "for voices: a choir",
                                               "a thick cloud of grains", "cut into a rhythm", "wild hits, stutters, jumps",
                                               "coloured by Source B", "moves by itself with EVOLVE" };
        const auto now = morph.getGenerateStyle();
        menu.addSectionHeader ("GENERATE: pick a style (a new sound at once)");

        for (int i = 0; i < MorphProcessor::generateStyles().size(); ++i)
        {
            const auto style = MorphProcessor::generateStyles()[i];
            menu.addItem (style + "  -  " + hints[i], true, style == now, [&morph, style]
            {
                morph.setGenerateStyle (style);
                generateNow (morph);
            });
        }
    }

    void showPresets (juce::Component& button, MorphProcessor& morph)
    {
        EffectPresets::showMenu (button, morph.parameters, "Morph", MorphProcessor::factoryPresets(), nullptr, MorphProcessor::presetKeeps());
    }

    juce::String presetButtonText (MorphProcessor& morph)
    {
        const auto name = EffectPresets::currentName (morph.parameters);
        return (name.isEmpty() ? juce::String ("Presets") : name) + juce::String::fromUTF8 (" \xe2\x96\xbe");
    }

    // Lo fa Sol DAW (MainComponent): qui si chiede soltanto
    void addRenderItems (juce::PopupMenu& menu, MorphProcessor& morph, std::function<void()> before)
    {
        const auto choice = MorphProcessor::describeRender != nullptr ? MorphProcessor::describeRender (morph) : MorphProcessor::RenderChoice();
        menu.addSectionHeader ("RENDER to audio");

        if (! choice.onTrack)
        {
            menu.addItem ("Render works on tracks (not on groups or returns)", false, false, nullptr);
            return;
        }

        const auto render = [&morph, before] (bool loopOnly)
        {
            if (before != nullptr)
                before();

            if (MorphProcessor::onRender != nullptr)
                MorphProcessor::onRender (morph, loopOnly);
        };

        menu.addItem ("The whole track" + (choice.wholeBars.isNotEmpty() ? " (" + choice.wholeBars + ")" : juce::String (": it has no clips yet")),
                      choice.wholeBars.isNotEmpty(), false, [render] { render (false); });
        menu.addItem ("Only the loop (" + choice.loopBars + ")", [render] { render (true); });
        menu.addSeparator();
        menu.addItem ("a new audio track below plays it; \"" + choice.trackName + "\" is muted and keeps Morph, to render again", false, false, nullptr);
    }

    Steps::Steps (MorphProcessor& morphToEdit) : morph (morphToEdit)
    {
        setTooltip ("The 16 steps of RHYTHM: click to switch a step on or off, drag to paint. Right-click: ready patterns, random, shift");
        shown = morph.getSteps();
        startTimerHz (30);
    }

    void Steps::timerCallback()
    {
        const auto now = morph.getSteps();
        const auto step = morph.getStepNow();

        if (now != shown || step != playing)
        {
            shown = now;
            playing = step;
            repaint();
        }
    }

    int Steps::stepAt (juce::Point<int> point) const
    {
        return juce::jlimit (0, MorphProcessor::numSteps - 1, point.x * MorphProcessor::numSteps / std::max (1, getWidth()));
    }

    void Steps::paint (juce::Graphics& g)
    {
        const auto area = getLocalBounds().toFloat();
        FxLook::paintWell (g, area);
        const auto cell = area.getWidth() / (float) MorphProcessor::numSteps;

        for (int i = 0; i < MorphProcessor::numSteps; ++i)
        {
            const auto box = juce::Rectangle<float> (area.getX() + (float) i * cell, area.getY(), cell, area.getHeight()).reduced (1.5f, 4.0f);
            const auto lit = shown[(size_t) i];

            if (i == playing)
            {
                g.setColour (FxLook::violet.withAlpha (lit ? 0.45f : 0.2f));
                g.fillRect (box.expanded (1.5f, 3.0f));
            }

            g.setColour (lit ? FxLook::red : juce::Colour (0xff1e2026));
            g.fillRect (box);

            if (lit && i == playing)
            {
                g.setColour (juce::Colours::white.withAlpha (0.5f));
                g.drawRect (box, 1.0f);
            }

            if (i % 4 == 0)
            {
                g.setColour (FxLook::dim.withAlpha (0.6f));
                g.fillRect (juce::Rectangle<float> (box.getX(), area.getBottom() - 2.0f, box.getWidth(), 1.0f));
            }
        }
    }

    void Steps::mouseDown (const juce::MouseEvent& event)
    {
        if (event.mods.isPopupMenu())
        {
            juce::PopupMenu menu;
            addPatternItems (menu, morph);
            menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
            return;
        }

        auto steps = morph.getSteps();
        const auto step = (size_t) stepAt (event.getPosition());
        painting = ! steps[step];
        steps[step] = painting;
        morph.setSteps (steps);
    }

    void Steps::mouseDrag (const juce::MouseEvent& event)
    {
        if (event.mods.isPopupMenu())
            return;

        auto steps = morph.getSteps();
        const auto step = (size_t) stepAt (event.getPosition());

        if (steps[step] != painting)
        {
            steps[step] = painting;
            morph.setSteps (steps);
        }
    }
}

//==============================================================================

MorphEditor::MorphEditor (MorphProcessor& processorToShow)
    : juce::AudioProcessorEditor (processorToShow), morph (processorToShow), spectrum (processorToShow), slider (processorToShow),
      soften (processorToShow.parameters, "soften", "SOFTEN", FxLook::violet),
      smear (processorToShow.parameters, "smear", "SMEAR", FxLook::violet),
      tune (processorToShow.parameters, "tune", "TUNE", FxLook::violet),
      key (processorToShow.parameters, "key", "KEY"),
      scale (processorToShow.parameters, "scale", "SCALE"),
      grains (processorToShow.parameters, "grains", "GRAINS", FxLook::violet),
      mix (processorToShow.parameters, "mix", "MIX"),
      output (processorToShow.parameters, "output", "OUTPUT"),
      freeze (processorToShow.parameters, "freeze", "FREEZE")
{
    for (auto* child : std::initializer_list<juce::Component*> { &spectrum, &slider, &soften, &smear, &tune, &key, &scale, &grains, &mix,
                                                                 &output, &freeze, &generate, &render, &presetButton, &styleButton,
                                                                 &openButton })
        addAndMakeVisible (child);

    soften.setTooltip ("Soften: the attacks grow slowly, the hits lose their click");
    smear.setTooltip ("Smear: every frequency stays and fades slowly (up to six seconds): the sound spreads into a cloud");
    tune.setTooltip ("Tune: the sound is pulled onto the notes of Key and Scale and rings as pure notes");
    key.setTooltip ("Key: the root of the notes Tune pulls onto");
    scale.setTooltip ("Scale: the notes Tune pulls onto (in every octave)");
    freeze.setTooltip ("Freeze: the spectrum stops where it is and keeps ringing");
    grains.setTooltip ("Grains: a cloud of small pieces of the sound, playing one over the other (OPEN for size, density, scatter, pitch)");
    mix.setTooltip ("Mix: how much of the transformed sound");
    output.setTooltip ("Output: the final level");
    openButton.setTooltip ("Open SOL MORPH big, with everything");
    openButton.onClick = [this] { openBig(); };
    presetButton.setTooltip ("Presets: ready-made ones (for drums, voices, synths, LAB, EVOLVE) and yours. \"Save preset...\" keeps the knobs of now");
    presetButton.onClick = [this] { MorphLook::showPresets (presetButton, morph); };
    styleButton.setTooltip ("The style of GENERATE: pick one and a new sound of that style is invented at once");
    styleButton.onClick = [this]
    {
        juce::PopupMenu menu;
        MorphLook::addStyleItems (menu, morph);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&styleButton));
    };
    generate.setTooltip ("GENERATE: a new sound of the chosen style, invented now (Key and Source B stay). Right-click: the styles");
    generate.onPress = [this] { MorphLook::generateNow (morph); };
    generate.onMenu = [this] { styleButton.triggerClick(); };
    render.setTooltip ("RENDER: this track with Morph becomes audio, on a new track below, to cut and move (the whole track or only the loop)");
    render.onPress = render.onMenu = [this]
    {
        juce::PopupMenu menu;
        MorphLook::addRenderItems (menu, morph, [this] { if (window != nullptr) window->setVisible (false); });
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&render));
    };

    for (auto* button : std::initializer_list<juce::Button*> { &freeze, &presetButton, &styleButton, &openButton })
    {
        button->setLookAndFeel (&FxLook::look());
        button->setWantsKeyboardFocus (false);
    }

    timerCallback();
    setSize (editorWidth, editorHeight);
    startTimerHz (4);
}

MorphEditor::~MorphEditor()
{
    window.reset();

    for (auto* button : std::initializer_list<juce::Button*> { &freeze, &presetButton, &styleButton, &openButton })
        button->setLookAndFeel (nullptr);
}

void MorphEditor::timerCallback()
{
    presetButton.setButtonText (MorphLook::presetButtonText (morph));
    styleButton.setButtonText (morph.getGenerateStyle() + juce::String::fromUTF8 (" \xe2\x96\xbe"));
}

void MorphEditor::openBig()
{
    if (window == nullptr)
    {
        window = std::make_unique<MorphWindow> (morph, *this);
        window->onCloseRequested = [this] { window.reset(); };
    }

    window->setVisible (true);
    window->toFront (true);
}

void MorphEditor::showMenu()
{
    showMorphMenu (morph, presetButton, [this] { openBig(); }, [this] { if (window != nullptr) window->setVisible (false); });
}

void MorphEditor::mouseDown (const juce::MouseEvent& event)
{
    if (event.mods.isPopupMenu())
        showMenu();
}

void MorphEditor::paint (juce::Graphics& g)
{
    FxLook::paintPanel (g, getLocalBounds().toFloat());
    paintTitle (g, { 16.0f, 7.0f, 160.0f, 20.0f }, 12.5f);
    FxLook::smallText (g, "TEXTURE", { 482.0f, 30.0f, 120.0f, 14.0f }, juce::Justification::centredLeft, FxLook::violetLight);

    g.setColour (FxLook::redEdge);
    g.drawVerticalLine (474, 34.0f, 226.0f);
    g.drawVerticalLine (676, 120.0f, 226.0f);
    g.drawHorizontalLine (128, 482.0f, (float) editorWidth - 12.0f);
}

void MorphEditor::resized()
{
    openButton.setBounds (editorWidth - 104, 7, 92, 20);
    presetButton.setBounds (178, 7, 190, 20);
    generate.setBounds (380, 6, 96, 22);
    styleButton.setBounds (482, 7, 92, 20);
    render.setBounds (586, 6, 92, 22);
    spectrum.setBounds (12, 32, 360, 194);
    slider.setBounds (380, 30, 88, 198);

    auto x = 482;

    for (auto* knob : std::initializer_list<juce::Component*> { &soften, &smear, &tune })
    {
        knob->setBounds (x, 44, 60, 80);
        x += 66;
    }

    freeze.setBounds (690, 64, 116, 24);
    key.setBounds (482, 140, 60, 80);
    scale.setBounds (548, 140, 60, 80);
    grains.setBounds (614, 140, 60, 80);
    mix.setBounds (686, 140, 60, 80);
    output.setBounds (750, 140, 60, 80);
}

//==============================================================================

MorphView::MorphView (MorphProcessor& processorToShow)
    : morph (processorToShow), spectrum (processorToShow), slider (processorToShow),
      soften (processorToShow.parameters, "soften", "SOFTEN", FxLook::violet),
      smear (processorToShow.parameters, "smear", "SMEAR", FxLook::violet),
      tune (processorToShow.parameters, "tune", "TUNE", FxLook::violet),
      key (processorToShow.parameters, "key", "KEY"),
      scale (processorToShow.parameters, "scale", "SCALE"),
      mix (processorToShow.parameters, "mix", "MIX"),
      width (processorToShow.parameters, "width", "WIDTH"),
      output (processorToShow.parameters, "output", "OUTPUT"),
      grains (processorToShow.parameters, "grains", "GRAINS", FxLook::violet),
      grainSize (processorToShow.parameters, "grainSize", "SIZE", FxLook::violet),
      grainDensity (processorToShow.parameters, "grainDensity", "DENSITY", FxLook::violet),
      grainScatter (processorToShow.parameters, "grainScatter", "SCATTER", FxLook::violet),
      grainPitch (processorToShow.parameters, "grainPitch", "PITCH", FxLook::violet),
      rhythmGate (processorToShow.parameters, "rhythmGate", "GATE"),
      rhythmDecay (processorToShow.parameters, "rhythmDecay", "DECAY"),
      rhythmPitch (processorToShow.parameters, "rhythmPitch", "PITCH"),
      rhythmChance (processorToShow.parameters, "rhythmChance", "CHANCE"),
      labBlend (processorToShow.parameters, "labBlend", juce::String::fromUTF8 ("A \xe2\x86\x94 B")),
      labFollow (processorToShow.parameters, "labFollow", "FOLLOW"),
      evolveAmount (processorToShow.parameters, "evolveAmount", "AMOUNT", FxLook::violet),
      freeze (processorToShow.parameters, "freeze", "FREEZE"),
      reverse (processorToShow.parameters, "grainReverse", "REVERSE"),
      evolveOn (processorToShow.parameters, "evolveOn", "ON"),
      steps (processorToShow),
      evolveCurve (processorToShow)
{
    for (auto* child : std::initializer_list<juce::Component*> { &spectrum, &slider, &soften, &smear, &tune, &key, &scale, &mix, &width,
                                                                 &output, &freeze, &qualityButton, &grains, &grainSize, &grainDensity,
                                                                 &grainScatter, &grainPitch, &reverse, &rhythmGate, &rhythmDecay,
                                                                 &rhythmPitch, &rhythmChance, &steps, &rateButton, &patternButton,
                                                                 &labBlend, &labFollow, &sourceButton, &evolveOn, &lengthButton,
                                                                 &shapeButton, &evolveCurve, &targetButton, &evolveAmount, &generate,
                                                                 &render, &presetButton, &styleButton })
        addAndMakeVisible (child);

    presetButton.setTooltip ("Presets: ready-made ones (for drums, voices, synths, LAB, EVOLVE) and yours. \"Save preset...\" keeps the knobs of now");
    presetButton.onClick = [this] { MorphLook::showPresets (presetButton, morph); };
    styleButton.setTooltip ("The style of GENERATE: pick one and a new sound of that style is invented at once");
    styleButton.onClick = [this]
    {
        juce::PopupMenu menu;
        MorphLook::addStyleItems (menu, morph);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&styleButton));
    };
    generate.setTooltip ("GENERATE: a new sound of the chosen style, invented now (Key and Source B stay). Right-click: the styles");
    generate.onPress = [this] { MorphLook::generateNow (morph); };
    generate.onMenu = [this] { styleButton.triggerClick(); };
    render.setTooltip ("RENDER: this track with Morph becomes audio, on a new track below, to cut and move (the whole track or only the loop)");
    render.onPress = render.onMenu = [this]
    {
        juce::PopupMenu menu;
        MorphLook::addRenderItems (menu, morph, hideBigWindowOf (*this));
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&render));
    };

    sourceButton.setTooltip ("Source B: another track (or group, or return) that colours this sound");
    labBlend.setTooltip (juce::String::fromUTF8 ("A \xe2\x86\x94 B: up to 60 % this sound takes the colour of B (its bright and dark frequencies); "
                                                 "beyond, the frequencies of B play, with the rhythm and the volume of this sound"));
    labFollow.setTooltip ("Follow: this sound plays when B plays (0: on its own, 100: only when B plays)");
    evolveOn.setTooltip ("EVOLVE on: a slow curve moves a knob by itself, in time with the song");
    lengthButton.setTooltip ("Length: how many bars the curve lasts (then it starts again)");
    shapeButton.setTooltip ("Shape: Rise, Fall, Rise & fall, Wave (four times), Drift (wanders at random)");
    targetButton.setTooltip (juce::String::fromUTF8 ("What EVOLVE moves: MORPH, A \xe2\x86\x94 B, Smear, Tune or Grains"));
    evolveAmount.setTooltip ("Amount: how far the curve moves it (below zero: the other way; with MORPH, towards RHYTHM)");

    sourceButton.onClick = [this]
    {
        juce::PopupMenu menu;
        MorphLook::addLabItems (menu, morph);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&sourceButton));
    };

    auto choiceMenu = [this] (juce::TextButton& button, const char* id, const juce::StringArray& names)
    {
        button.onClick = [this, &button, id, names]
        {
            juce::PopupMenu menu;
            const auto now = juce::roundToInt (parameterValue (morph, id));

            for (int i = 0; i < names.size(); ++i)
                menu.addItem (names[i], true, i == now, [this, id, i] { setParameter (morph, id, (float) i); });

            menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&button));
        };
    };

    choiceMenu (lengthButton, "evolveLength", MorphProcessor::evolveLengthNames());
    choiceMenu (shapeButton, "evolveShape", MorphProcessor::evolveShapeNames());
    choiceMenu (targetButton, "evolveTarget", MorphProcessor::evolveTargetNames());

    rhythmGate.setTooltip ("Gate: how much of each step stays open (short: staccato hits, long: the sound only breathes)");
    rhythmDecay.setTooltip ("Decay: each hit fades away, from flat to dry like a plucked string");
    rhythmPitch.setTooltip ("Pitch: each hit starts higher or lower (in semitones) and slides onto its note, like a laser or a tom");
    rhythmChance.setTooltip ("Chance: now and then a hit surprises: it skips, repeats the hit before (a stutter) or jumps an octave");
    rateButton.setTooltip ("Rate: how long a step is, in time with the song");
    patternButton.setTooltip ("Pattern: ready patterns for the 16 steps, random, shift");

    rateButton.onClick = [this]
    {
        juce::PopupMenu menu;
        const auto now = juce::roundToInt (parameterValue (morph, "rhythmRate"));

        for (int i = 0; i < MorphProcessor::numRates; ++i)
            menu.addItem (MorphProcessor::rateName (i), true, i == now, [this, i] { setParameter (morph, "rhythmRate", (float) i); });

        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&rateButton));
    };

    patternButton.onClick = [this]
    {
        juce::PopupMenu menu;
        MorphLook::addPatternItems (menu, morph);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&patternButton));
    };

    grains.setTooltip ("Grains: how much of the cloud of grains you hear (it arrives in the upper part of MORPH)");
    grainSize.setTooltip ("Size: how long each grain is, from 20 ms (a crackle) to 800 ms (slices of sound)");
    grainDensity.setTooltip ("Density: how many grains per second, from a few to a thick cloud");
    grainScatter.setTooltip ("Scatter: from how far back (up to two seconds) the grains are taken, a little out of tune and around the stereo");
    grainPitch.setTooltip ("Pitch: the grains higher or lower, in semitones (+12: an octave up)");
    reverse.setTooltip ("Reverse: half of the grains play backwards");

    for (auto* button : std::initializer_list<juce::Button*> { &freeze, &qualityButton, &reverse, &rateButton, &patternButton, &sourceButton,
                                                               &evolveOn, &lengthButton, &shapeButton, &targetButton, &presetButton, &styleButton })
    {
        button->setLookAndFeel (&FxLook::look());
        button->setWantsKeyboardFocus (false);
    }

    qualityButton.setTooltip ("Quality: Eco for slower computers, High for the smoothest sound");
    qualityButton.onClick = [this]
    {
        juce::PopupMenu menu;
        const auto now = juce::roundToInt (parameterValue (morph, "quality"));
        const juce::StringArray names { "Eco", "Normal", "High" };

        for (int i = 0; i < names.size(); ++i)
            menu.addItem (names[i], true, i == now, [this, i] { setParameter (morph, "quality", (float) i); });

        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&qualityButton));
    };

    refreshTexts();
    setSize (960, 640);
    startTimerHz (4);
}

void MorphView::timerCallback()
{
    refreshTexts();
    repaint (topBar);
}

void MorphView::refreshTexts()
{
    const auto arrow = juce::String::fromUTF8 (" \xe2\x96\xbe");
    auto name = [this] (const char* id, const juce::StringArray& names) { return names[juce::roundToInt (parameterValue (morph, id))]; };

    presetButton.setButtonText (MorphLook::presetButtonText (morph));
    styleButton.setButtonText ("Style: " + morph.getGenerateStyle() + arrow);
    qualityButton.setButtonText ("Quality: " + name ("quality", { "Eco", "Normal", "High" }) + arrow);
    rateButton.setButtonText (MorphProcessor::rateName (juce::roundToInt (parameterValue (morph, "rhythmRate"))) + arrow);
    patternButton.setButtonText ("Pattern: " + morph.patternName() + arrow);
    const auto source = MorphLook::labSourceName (morph);
    sourceButton.setButtonText ("B: " + source + arrow);
    lengthButton.setButtonText (name ("evolveLength", MorphProcessor::evolveLengthNames()) + arrow);
    shapeButton.setButtonText (name ("evolveShape", MorphProcessor::evolveShapeNames()) + arrow);
    targetButton.setButtonText (juce::String::fromUTF8 ("\xe2\x86\x92 ") + name ("evolveTarget", MorphProcessor::evolveTargetNames()) + arrow);

    const auto caption = morph.getLabSource().first == Sidechain::Kind::none ? juce::String ("Pick a track as Source B: this sound takes its colour")
                       : parameterValue (morph, "labBlend") <= 0.6f ? "This sound takes the colour of " + source
                       : "This sound plays the frequencies of " + source;

    if (caption != labCaption)
    {
        labCaption = caption;
        repaint (labPanel);
    }
}

void MorphView::mouseDown (const juce::MouseEvent& event)
{
    if (event.mods.isPopupMenu())
        showMorphMenu (morph, presetButton, nullptr, hideBigWindowOf (*this));
}

void MorphView::paint (juce::Graphics& g)
{
    g.fillAll (FxLook::background);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0x552a1240), (float) getWidth() * 0.5f, -60.0f, juce::Colour (0x002a1240),
                                             (float) getWidth() * 0.95f, -60.0f, true));
    g.fillRect (getLocalBounds());

    // In alto: il logo, il nome, Quality
    const std::array<float, 7> bars { 0.36f, 0.6f, 0.8f, 1.0f, 0.8f, 0.6f, 0.36f };
    g.setGradientFill (juce::ColourGradient (FxLook::violet, 0.0f, 14.0f, FxLook::red, 0.0f, 34.0f, false));

    for (size_t i = 0; i < bars.size(); ++i)
        g.fillRect (juce::Rectangle<float> (18.0f + (float) i * 4.4f, 34.0f - 20.0f * bars[i], 3.0f, 20.0f * bars[i]));

    paintTitle (g, { 56.0f, 8.0f, 200.0f, 32.0f }, 15.0f);

    FxLook::paintPanel (g, texturePanel.toFloat(), FxLook::violet);
    g.setColour (FxLook::red);
    g.setFont (juce::FontOptions (11.5f, juce::Font::bold));
    g.drawText ("TEXTURE", texturePanel.reduced (12, 8).removeFromTop (16), juce::Justification::centredLeft, false);
    g.setColour (FxLook::redEdge);
    g.drawHorizontalLine (446, (float) texturePanel.getX() + 12.0f, (float) texturePanel.getRight() - 12.0f);

    FxLook::paintPanel (g, rhythmPanel.toFloat(), FxLook::redEdge);
    g.setColour (FxLook::red);
    g.setFont (juce::FontOptions (11.5f, juce::Font::bold));
    g.drawText ("RHYTHM", rhythmPanel.reduced (12, 8).removeFromTop (16), juce::Justification::centredLeft, false);
    FxLook::smallText (g, "morph down", rhythmPanel.reduced (12, 8).removeFromTop (16).toFloat(), juce::Justification::centredRight);

    FxLook::paintPanel (g, labPanel.toFloat(), FxLook::redEdge);
    g.setColour (FxLook::red);
    g.setFont (juce::FontOptions (11.5f, juce::Font::bold));
    g.drawText ("LAB", labPanel.reduced (12, 8).removeFromTop (16), juce::Justification::centredLeft, false);
    FxLook::smallText (g, "source B", labPanel.reduced (12, 8).removeFromTop (16).toFloat(), juce::Justification::centredRight);
    g.setColour (morph.getLabSource().first == Sidechain::Kind::none ? FxLook::dim : FxLook::violetLight);
    g.setFont (juce::FontOptions (11.0f));
    g.drawFittedText (labCaption, labPanel.withTrimmedTop (148).reduced (10, 4), juce::Justification::centred, 3);

    FxLook::paintPanel (g, outputPanel.toFloat());
    g.setColour (FxLook::red);
    g.setFont (juce::FontOptions (11.5f, juce::Font::bold));
    g.drawText ("OUTPUT", outputPanel.reduced (12, 8).removeFromTop (16), juce::Justification::centredLeft, false);

    FxLook::paintPanel (g, evolvePanel.toFloat(), FxLook::violet);
    g.setColour (FxLook::red);
    g.setFont (juce::FontOptions (11.5f, juce::Font::bold));
    g.drawText ("EVOLVE", evolvePanel.reduced (12, 8).removeFromTop (16), juce::Justification::centredLeft, false);

    g.setColour (FxLook::red);
    g.drawRect (getLocalBounds(), 1);
}

void MorphView::resized()
{
    topBar = { 8, 8, 944, 40 };
    presetButton.setBounds (290, 16, 190, 24);
    generate.setBounds (488, 15, 104, 26);
    styleButton.setBounds (598, 16, 116, 24);
    render.setBounds (720, 15, 86, 26);
    qualityButton.setBounds (812, 16, 132, 24);
    spectrum.setBounds (8, 56, 820, 268);
    slider.setBounds (836, 56, 116, 268);

    texturePanel = { 8, 332, 478, 206 };
    rhythmPanel = { 494, 332, 264, 206 };
    labPanel = { 766, 332, 186, 206 };
    outputPanel = { 8, 546, 300, 86 };
    evolvePanel = { 316, 546, 636, 86 };

    auto x = 22;

    for (auto* knob : std::initializer_list<juce::Component*> { &soften, &smear, &tune, &key, &scale })
    {
        knob->setBounds (x, 360, 60, 80);
        x += 72;
    }

    freeze.setBounds (388, 386, 86, 24);
    x = 22;

    for (auto* knob : std::initializer_list<juce::Component*> { &grains, &grainSize, &grainDensity, &grainScatter, &grainPitch })
    {
        knob->setBounds (x, 454, 60, 80);
        x += 72;
    }

    reverse.setBounds (388, 480, 86, 24);

    rateButton.setBounds (506, 358, 72, 22);
    patternButton.setBounds (584, 358, 162, 22);
    steps.setBounds (506, 388, 240, 40);
    x = 498;

    for (auto* knob : std::initializer_list<juce::Component*> { &rhythmGate, &rhythmDecay, &rhythmPitch, &rhythmChance })
    {
        knob->setBounds (x, 454, 60, 80);
        x += 64;
    }

    sourceButton.setBounds (778, 360, 162, 22);
    labBlend.setBounds (788, 394, 60, 80);
    labFollow.setBounds (870, 394, 60, 80);

    x = 90;

    for (auto* knob : std::initializer_list<juce::Component*> { &mix, &width, &output })
    {
        knob->setBounds (x, 550, 60, 80);
        x += 70;
    }

    evolveOn.setBounds (328, 584, 64, 24);
    lengthButton.setBounds (404, 562, 92, 22);
    shapeButton.setBounds (404, 594, 92, 22);
    evolveCurve.setBounds (506, 556, 250, 68);
    targetButton.setBounds (766, 578, 110, 22);
    evolveAmount.setBounds (884, 548, 60, 80);
}

//==============================================================================

MorphWindow::MorphWindow (MorphProcessor& morph, juce::Component& placeNear)
    : juce::DocumentWindow ("SOL MORPH", FxLook::background, juce::DocumentWindow::closeButton), view (morph)
{
    setUsingNativeTitleBar (true);
    setResizable (false, false);
    setContentNonOwned (&view, true);

    if (! lastWindowBounds.isEmpty())
        setBounds (lastWindowBounds);
    else
        centreAroundComponent (&placeNear, getWidth(), getHeight());

    setAlwaysOnTop (true);
    setVisible (true);
}

MorphWindow::~MorphWindow()
{
    lastWindowBounds = getBounds();
}
