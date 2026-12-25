#include "MixerView.h"
#include "AetherLink.h"
#include "PluginHost.h"
#include "effects/Effects.h"
#include "ArrangementView.h"
#include "FileDialogs.h"
#include "LevelMeter.h"
#include "SolColours.h"
#include <numeric>

namespace
{
    constexpr int sendRowHeight = 44; // manopola e lettera
    constexpr int inputRowHeight = 18; // ingresso e pallino
    constexpr int peakRowHeight = 15;

    // La zona giusta per registrare: i colpi più forti fra -15 e -10 dB
    constexpr float goodLowDb = -15.0f, goodHighDb = -10.0f;

    // Il picco d'ingresso: verde fino a -6 dB, giallo sopra, rosso a 0 (il suono si rompe)
    juce::Colour peakColour (float db)
    {
        return db >= -0.1f ? SolColours::accentLight : db > -6.0f ? juce::Colour (0xffe0b84a) : juce::Colour (0xff62c370);
    }

    juce::String dbText (float db)
    {
        return db <= MixerChannel::minimumDb ? juce::String ("-inf") : juce::String (db, 1) + " dB";
    }

    // Come in Ableton: C al centro, 50L tutto a sinistra, 50R tutto a destra
    juce::String panText (float pan)
    {
        const auto amount = juce::roundToInt (std::abs (pan) * 50.0f);
        return amount == 0 ? juce::String ("C") : juce::String (amount) + (pan < 0.0f ? "L" : "R");
    }

    int sendRows (int numReturns)
    {
        return (numReturns + 1) / 2;
    }
}

ChannelStrip::ChannelStrip (std::function<MixerChannel*()> channelToShow, Kind stripKind)
    : getChannel (std::move (channelToShow)), kind (stripKind)
{
    // Nessun controllo prende il focus: la barra spaziatrice resta a Play/Stop
    fader.setRange (MixerChannel::minimumDb, MixerChannel::maximumDb, 0.1);
    fader.setSkewFactorFromMidPoint (-12.0); // 0 dB a circa 4/5 dell'altezza
    fader.setDoubleClickReturnValue (true, 0.0);
    fader.setWantsKeyboardFocus (false);
    fader.setTooltip ("Volume (double-click: 0 dB)");
    fader.onValueChange = [this]
    {
        if (auto* channel = getChannel())
            channel->setVolumeDb ((float) fader.getValue());

        repaint();
    };
    addAndMakeVisible (fader);

    if (kind == Kind::master)
        return;

    panKnob.setRange (-1.0, 1.0, 0.01);
    panKnob.setDoubleClickReturnValue (true, 0.0);
    panKnob.setWantsKeyboardFocus (false);
    panKnob.setTooltip ("Pan (double-click: centre)");
    panKnob.onValueChange = [this]
    {
        if (auto* channel = getChannel())
            channel->setPan ((float) panKnob.getValue());

        repaint();
    };
    addAndMakeVisible (panKnob);

    muteButton.setTooltip ("Mute: the channel is silent");
    muteButton.onClick = [this]
    {
        if (auto* channel = getChannel())
            channel->setMuted (! channel->isMuted());

        refresh();
    };

    soloButton.setTooltip (kind == Kind::group ? "Solo: only this group plays (with its tracks)"
                         : kind == Kind::track ? "Solo: only the soloed tracks play"
                                               : "Solo: you hear only the soloed returns (the tracks keep sending to them)");
    soloButton.setColour (juce::TextButton::buttonOnColourId, SolColours::text);
    soloButton.setColour (juce::TextButton::textColourOnId, SolColours::window);
    soloButton.onClick = [this]
    {
        if (auto* channel = getChannel())
            channel->setSoloed (! channel->isSoloed());

        refresh();
    };

    for (auto* button : { &muteButton, &soloButton })
    {
        button->setWantsKeyboardFocus (false);
        addAndMakeVisible (*button);
    }

    if (! hasSends())
        return;

    for (int i = 0; i < MixerChannel::maxSends; ++i)
    {
        auto& knob = sendKnobs[(size_t) i];
        knob.setRange (MixerChannel::minimumDb, 0.0, 0.1);
        knob.setSkewFactorFromMidPoint (-18.0);
        knob.setValue (MixerChannel::minimumDb, juce::dontSendNotification);
        knob.setDoubleClickReturnValue (true, MixerChannel::minimumDb);
        knob.setWantsKeyboardFocus (false);
        knob.setPopupDisplayEnabled (true, true, nullptr);
        knob.textFromValueFunction = [] (double value) { return dbText ((float) value); };
        knob.setTooltip ("Send to return " + AudioEngine::returnLetter (i)
                         + " (double-click: closed; right-click: pre or post fader)");
        knob.onValueChange = [this, i]
        {
            if (auto* channel = getChannel())
                channel->setSendDb (i, (float) sendKnobs[(size_t) i].getValue());
        };
        knob.onRightClick = [this, i] { showSendMenu (i); };
        addChildComponent (knob);
    }
}

void ChannelStrip::setLook (const juce::String& newName, juce::Colour newColour, bool isSelected)
{
    if (newName == name && newColour == colour && isSelected == selected)
        return;

    name = newName;
    colour = newColour;
    selected = isSelected;
    repaint();
}

void ChannelStrip::setNumReturns (int newNumReturns)
{
    if (newNumReturns == numReturns)
        return;

    numReturns = newNumReturns;

    if (hasSends())
        for (int i = 0; i < MixerChannel::maxSends; ++i)
            sendKnobs[(size_t) i].setVisible (i < numReturns);

    resized();
    repaint();
}

void ChannelStrip::setInput (const InputState& state)
{
    // Un pallino che si accende parte da un picco nuovo
    if (state.armed && ! input.armed && state.audio)
    {
        if (auto* channel = getChannel())
            channel->resetPeak();

        if (onPeakClicked != nullptr)
            onPeakClicked();
    }

    auto changed = state.armed != input.armed || state.monitoring != input.monitoring || state.audio != input.audio
                || state.name != input.name || std::abs (state.peak - input.peak) > 1.0e-6f;

    for (int i = 0; i < 2; ++i)
        changed = changed || std::abs (LevelMeter::proportionFor (state.levels[(size_t) i])
                                       - LevelMeter::proportionFor (input.levels[(size_t) i])) > 0.004f;

    if (changed)
    {
        input = state;
        repaint();
    }
}

void ChannelStrip::setEffects (const juce::String& names)
{
    if (names != effectNames)
    {
        effectNames = names;
        repaint();
    }
}

void ChannelStrip::setAether (const AetherState& state)
{
    const auto lufsText = [] (const AetherState& s) { return s.lufs.has_value() ? juce::String (*s.lufs, 1) : juce::String(); };

    if (state.present == aether.present && state.on == aether.on && state.missing == aether.missing && state.preset == aether.preset
        && lufsText (state) == lufsText (aether))
        return;

    aether = state;
    repaint (aetherArea);
}

void ChannelStrip::setAutomated (bool volume, bool pan, std::array<bool, MixerChannel::maxSends> sends)
{
    if (volume == volumeAutomated && pan == panAutomated && sends == sendsAutomated)
        return;

    volumeAutomated = volume;
    panAutomated = pan;
    sendsAutomated = sends;
    repaint();
}

void ChannelStrip::showSendMenu (int index)
{
    auto* channel = getChannel();

    if (channel == nullptr)
        return;

    const auto pre = channel->isSendPreFader (index);
    const auto safeThis = juce::Component::SafePointer<ChannelStrip> (this);

    juce::PopupMenu menu;
    menu.addSectionHeader ("Send " + AudioEngine::returnLetter (index));
    menu.addItem ("Post-fader (follows volume and pan)", true, ! pre, [safeThis, index]
    {
        if (safeThis != nullptr)
            if (auto* c = safeThis->getChannel())
                c->setSendPreFader (index, false);
    });
    menu.addItem ("Pre-fader", true, pre, [safeThis, index]
    {
        if (safeThis != nullptr)
            if (auto* c = safeThis->getChannel())
                c->setSendPreFader (index, true);
    });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&sendKnobs[(size_t) index]));
}

void ChannelStrip::refresh()
{
    auto* channel = getChannel();

    if (channel == nullptr)
        return;

    auto changed = false;

    // Mentre lo stai muovendo il controllo comanda; altrimenti segue il canale (cambiato anche dalle intestazioni)
    auto follow = [&changed] (juce::Slider& slider, float value)
    {
        if (! slider.isMouseButtonDown() && ! juce::exactlyEqual ((float) slider.getValue(), value))
        {
            slider.setValue (value, juce::dontSendNotification);
            changed = true;
        }
    };

    follow (fader, channel->getVolumeDb());

    if (std::abs (channel->getPeak() - peakOut) > 1.0e-6f)
    {
        peakOut = channel->getPeak();
        changed = true;
    }

    if (kind != Kind::master)
    {
        follow (panKnob, channel->getPan());
        muteButton.setToggleState (channel->isMuted(), juce::dontSendNotification);
        soloButton.setToggleState (channel->isSoloed(), juce::dontSendNotification);
    }

    if (hasSends())
    {
        for (int i = 0; i < numReturns; ++i)
        {
            follow (sendKnobs[(size_t) i], channel->getSendDb (i));

            if (sendPre[(size_t) i] != channel->isSendPreFader (i))
            {
                sendPre[(size_t) i] = channel->isSendPreFader (i);
                changed = true;
            }
        }
    }

    for (int i = 0; i < 2; ++i)
    {
        const auto level = channel->getLevel (i);

        if (std::abs (LevelMeter::proportionFor (level) - LevelMeter::proportionFor (levels[(size_t) i])) > 0.004f)
        {
            levels[(size_t) i] = level;
            changed = true;
        }
    }

    if (changed)
        repaint();
}

void ChannelStrip::paint (juce::Graphics& g)
{
    auto area = getLocalBounds();

    g.setColour (selected ? SolColours::raisedLight : SolColours::raised);
    g.fillRect (area);
    g.setColour (kind == Kind::group ? colour : SolColours::outline);
    g.drawRect (area, kind == Kind::group ? 2 : 1); // un gruppo: tutto il bordo del suo colore

    g.setColour (colour);
    g.fillRect (area.removeFromTop (3));

    const auto bold = kind == Kind::master || kind == Kind::group;
    g.setColour (selected || bold ? SolColours::text : SolColours::textDim);
    g.setFont (juce::FontOptions (12.0f, bold ? juce::Font::bold : juce::Font::plain));
    g.drawText (name, nameArea, juce::Justification::centred, true);

    // Gli effetti: i nomi corti in rosso, o "+ effetti" se non ce ne sono (anche il Master)
    g.setFont (juce::FontOptions (10.0f));
    g.setColour (effectNames.isNotEmpty() ? juce::Colour (0xffff3b45) : SolColours::textDim.withAlpha (0.6f));
    g.drawText (effectNames.isNotEmpty() ? effectNames : juce::String ("+ effects"), effectsArea, juce::Justification::centred, true);

    // Il Master: Aether, viola come le sue finestre (o l'invito a metterlo, tratteggiato)
    if (kind == Kind::master)
    {
        const auto box = aetherArea.toFloat().reduced (0.5f);

        if (! aether.present)
        {
            juce::Path outline, frame;
            frame.addRectangle (box);
            const float dashes[] { 3.0f, 3.0f };
            juce::PathStrokeType (1.0f).createDashedStroke (outline, frame, dashes, 2);
            g.setColour (SolColours::violetDark.withAlpha (0.7f));
            g.fillPath (outline);
            g.setColour (SolColours::violet.withAlpha (0.75f));
            g.setFont (juce::FontOptions (10.5f));
            g.drawText (juce::String::fromUTF8 ("\xe2\x9c\xa6 Aether"), aetherArea, juce::Justification::centred, false);
        }
        else
        {
            const auto lit = aether.on && ! aether.missing;
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xff1d1230), box.getX(), box.getY(), juce::Colour (0xff120d1e), box.getRight(), box.getBottom(), false));
            g.fillRect (box);
            g.setColour (aether.missing ? SolColours::accent : lit ? SolColours::violet : SolColours::violetDark);
            g.drawRect (box, 1.0f);

            auto text = aetherArea.reduced (5, 3);
            auto title = text.removeFromTop (13);
            g.setFont (juce::FontOptions (10.5f, juce::Font::bold));
            g.setColour (lit ? juce::Colour (0xffcfa8ff) : SolColours::textDim);
            g.drawText ("A E T H E R", title, juce::Justification::centredLeft, false);

            if (lit)
            {
                g.setColour (juce::Colour (0xffe07cff));
                g.fillEllipse (juce::Rectangle<float> (6.0f, 6.0f).withCentre ({ (float) title.getRight() - 3.0f, (float) title.getCentreY() }));
            }

            g.setFont (juce::FontOptions (10.0f));
            g.setColour (SolColours::textDim);
            const auto dot = juce::String::fromUTF8 (" \xc2\xb7 ");

            if (aether.missing)
            {
                g.setColour (SolColours::accentLight);
                g.drawFittedText ("missing on this computer", text, juce::Justification::topLeft, 2);
            }
            else if (! aether.on)
            {
                g.drawFittedText ("bypassed", text, juce::Justification::topLeft, 1);
            }
            else
            {
                const auto style = aether.preset.isNotEmpty() ? aether.preset.upToFirstOccurrenceOf (dot, false, false) : juce::String ("Own settings");
                const auto presetName = aether.preset.fromFirstOccurrenceOf (dot, false, false);
                g.drawText (style, text.removeFromTop (12), juce::Justification::centredLeft, true);
                g.drawText (presetName, text.removeFromTop (12), juce::Justification::centredLeft, true);
                g.setColour (SolColours::text);
                g.drawText (aether.lufs.has_value() ? juce::String (*aether.lufs, 1) + " LUFS" : juce::String::fromUTF8 ("\xe2\x80\x94 LUFS"),
                            text.removeFromTop (12), juce::Justification::centredLeft, false);
            }
        }
    }

    if (kind == Kind::track)
    {
        // Pulsante dell'ingresso: pieno del colore della traccia quando l'ingresso si ascolta; "MIDI" solo scritto
        const auto box = inputArea.toFloat();

        if (input.audio)
        {
            g.setColour (input.monitoring ? colour : SolColours::window);
            g.fillRect (box);
            g.setColour (input.monitoring ? colour.brighter (0.4f) : SolColours::outline);
            g.drawRect (box, 1.0f);
        }

        g.setColour (input.audio ? (input.monitoring ? juce::Colours::black : SolColours::text) : SolColours::textDim);
        g.setFont (juce::FontOptions (10.0f));
        g.drawText (input.name, inputArea, juce::Justification::centred, false);

        const auto arm = armArea.toFloat().reduced (1.0f);
        g.setColour (input.armed ? SolColours::accent : SolColours::window);
        g.fillEllipse (arm);
        g.setColour (input.armed ? SolColours::accentLight : SolColours::outline.brighter (0.3f));
        g.drawEllipse (arm, 1.5f);
    }

    g.setFont (juce::FontOptions (11.0f));

    // Lettera sotto ogni mandata; "pre" se la prende prima del fader
    if (hasSends())
    {
        for (int i = 0; i < numReturns; ++i)
        {
            g.setColour (sendPre[(size_t) i] ? SolColours::accentLight : SolColours::textDim);
            g.drawText (AudioEngine::returnLetter (i) + (sendPre[(size_t) i] ? " pre" : ""),
                        sendLabelAreas[(size_t) i], juce::Justification::centred, false);
        }
    }

    if (kind != Kind::master)
    {
        g.setColour (SolColours::textDim);
        g.drawText (panText ((float) panKnob.getValue()), panLabelArea, juce::Justification::centred, false);
    }

    // Meter stereo accanto al fader: quello che esce; su una traccia audio armata anche quello che entra (il più forte
    // dei due: mentre registri l'ingresso, mentre riascolti il clip)
    const auto showInput = input.audio && input.armed;
    const auto meter = meterArea.toFloat();
    const auto barWidth = (meter.getWidth() - 1.0f) / 2.0f;
    LevelMeter::paint (g, meter.withWidth (barWidth), showInput ? std::max (levels[0], input.levels[0]) : levels[0]);
    LevelMeter::paint (g, meter.withTrimmedLeft (barWidth + 1.0f), showInput ? std::max (levels[1], input.levels[1]) : levels[1]);

    // Il picco: il punto più alto arrivato da quando l'hai azzerato
    const auto peak = showInput ? std::max (peakOut, input.peak) : peakOut;
    const auto peakDb = juce::Decibels::gainToDecibels (peak, -100.0f);
    g.setColour (peak > 0.001f ? peakColour (peakDb) : SolColours::textDim);
    g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    g.drawText (peak > 0.001f ? juce::String (peakDb, 1) : juce::String ("-inf"), peakArea, juce::Justification::centred, false);
    g.setFont (juce::FontOptions (11.0f));

    if (showInput)
    {
        // La zona giusta, un riquadro verde intorno al meter
        const auto yFor = [&meter] (float db)
        {
            return meter.getBottom() - LevelMeter::proportionFor (juce::Decibels::decibelsToGain (db)) * meter.getHeight();
        };

        g.setColour (juce::Colour (0xff62c370));
        g.drawRect (juce::Rectangle<float> (meter.getX() - 2.0f, yFor (goodHighDb), meter.getWidth() + 4.0f, yFor (goodLowDb) - yFor (goodHighDb)), 1.0f);
    }

    g.setColour (SolColours::text);
    g.drawText (dbText ((float) fader.getValue()), valueArea, juce::Justification::centred, false);

    // Il pallino verde: questo controllo si muove da solo (automazione)
    const auto dot = [&g] (juce::Point<float> centre)
    {
        g.setColour (juce::Colour (0xff62c370));
        g.fillEllipse (juce::Rectangle<float> (6.0f, 6.0f).withCentre (centre));
    };

    if (volumeAutomated)
        dot ({ (float) valueArea.getX() + 6.0f, (float) valueArea.getCentreY() });

    if (panAutomated)
        dot ({ (float) panLabelArea.getX() + 6.0f, (float) panLabelArea.getCentreY() });

    for (int i = 0; i < numReturns && hasSends(); ++i)
        if (sendsAutomated[(size_t) i])
            dot ({ (float) sendLabelAreas[(size_t) i].getX() + 5.0f, (float) sendLabelAreas[(size_t) i].getCentreY() });
}

void ChannelStrip::resized()
{
    auto area = getLocalBounds().reduced (3);
    area.removeFromTop (3);
    nameArea = area.removeFromTop (16);

    effectsArea = area.removeFromTop (13);

    if (kind == Kind::master)
    {
        area.removeFromTop (3);
        aetherArea = area.removeFromTop (58);
        area.removeFromTop (2);
    }

    area.removeFromTop (2);

    if (kind == Kind::track)
    {
        auto row = area.removeFromTop (inputRowHeight).withSizeKeepingCentre (62, inputRowHeight);
        armArea = row.removeFromRight (inputRowHeight);
        row.removeFromRight (6);
        inputArea = row;
        area.removeFromTop (4);
    }
    else if (kind == Kind::group)
    {
        area.removeFromTop (inputRowHeight + 4); // lo stesso spazio delle tracce: i fader restano allineati
    }

    // Le mandate in due colonne; lo stesso spazio anche nei canali senza mandate, così i fader sono allineati
    if (kind != Kind::master)
    {
        auto sends = area.removeFromTop (sendRows (numReturns) * sendRowHeight);

        if (hasSends())
        {
            for (int i = 0; i < numReturns; ++i)
            {
                auto cell = juce::Rectangle<int> (sends.getX() + (i % 2) * sends.getWidth() / 2, sends.getY() + (i / 2) * sendRowHeight,
                                                  sends.getWidth() / 2, sendRowHeight);
                sendLabelAreas[(size_t) i] = cell.removeFromBottom (12);
                sendKnobs[(size_t) i].setBounds (cell.withSizeKeepingCentre (32, 32));
            }
        }

        if (numReturns > 0)
            area.removeFromTop (4);
    }

    if (kind == Kind::master)
    {
        area.removeFromBottom (4);
    }
    else
    {
        panKnob.setBounds (area.removeFromTop (34).withSizeKeepingCentre (34, 34));
        panLabelArea = area.removeFromTop (12);
        area.removeFromTop (4);

        auto buttons = area.removeFromBottom (20).withSizeKeepingCentre (52, 20);
        muteButton.setBounds (buttons.removeFromLeft (24));
        soloButton.setBounds (buttons.removeFromRight (24));
        area.removeFromBottom (4);
    }

    valueArea = area.removeFromBottom (14);

    peakArea = area.removeFromBottom (peakRowHeight);

    area.removeFromBottom (4);

    // Fader e meter, centrati insieme
    const auto meterWidth = kind == Kind::master ? 13 : 9;
    auto faderAndMeter = area.withSizeKeepingCentre (20 + 6 + meterWidth, area.getHeight());
    fader.setBounds (faderAndMeter.removeFromLeft (20));
    faderAndMeter.removeFromLeft (6);
    meterArea = faderAndMeter.removeFromLeft (meterWidth).reduced (0, 5);
}

void ChannelStrip::mouseDown (const juce::MouseEvent& event)
{
    const auto point = event.getPosition();

    if (kind == Kind::track && ! event.mods.isPopupMenu())
    {
        if (armArea.expanded (2).contains (point) && onArmClicked != nullptr)
            return onArmClicked (event.mods.isCommandDown());

        if (input.audio && inputArea.contains (point) && onInputClicked != nullptr)
            return onInputClicked();

    }

    if (effectsArea.contains (point) && ! event.mods.isPopupMenu() && onEffectsClicked != nullptr)
    {
        onEffectsClicked();
        return;
    }

    if (kind == Kind::master && aetherArea.contains (point) && ! event.mods.isPopupMenu() && onAetherClicked != nullptr)
    {
        onAetherClicked();
        return;
    }

    if (peakArea.contains (point) && ! event.mods.isPopupMenu())
    {
        if (auto* channel = getChannel())
            channel->resetPeak();

        if (input.audio && onPeakClicked != nullptr)
            onPeakClicked();

        refresh();
        return;
    }

    if (event.mods.isPopupMenu())
    {
        if (onRightClicked != nullptr)
            onRightClicked();
    }
    else if (onClicked != nullptr)
    {
        onClicked();
    }
}

juce::String ChannelStrip::getTooltip()
{
    const auto point = getMouseXYRelative();

    if (peakArea.contains (point) && ! (input.audio && input.armed))
        return "The peak: the highest point reached at the output (click: reset). Below, the fader volume";

    if (kind == Kind::master && aetherArea.contains (point))
        return aether.present ? juce::String ("Aether, the mastering by Neon, last on the Master: click to open it, right-click for its presets and the Assistant")
                              : juce::String ("Master with Aether: click to put it last on the Master (right-click: more)");

    if (kind != Kind::track)
        return {};

    if (armArea.expanded (2).contains (point))
        return input.audio ? juce::String ("Arm the track: Rec records here from its input and the meter shows what comes in (Ctrl+click: arm this one too)")
                           : juce::String ("Arm the track: the MIDI keyboard plays and Rec records here (Ctrl+click: arm this one too)");

    if (inputArea.contains (point))
        return input.audio ? juce::String ("The interface input it records from; click: change it, or monitor it in headphones")
                           : juce::String ("The MIDI track plays with the MIDI keyboard (you choose it in Settings)");

    if (input.audio && input.armed && (peakArea.contains (point) || meterArea.expanded (3).contains (point)))
        return "Armed, the meter also shows what comes in from the interface. The number is the highest peak (click: reset); "
               "the green box is the right zone, from -15 to -10 dB: set the gain on the interface";

    return {};
}

//==============================================================================

MixerView::MixerView (AudioEngine& engineToShow)
    : engine (engineToShow),
      masterStrip ([this] { return &engine.master; }, ChannelStrip::Kind::master)
{
    viewport.setViewedComponent (&stripHolder, false);
    viewport.setScrollBarsShown (false, true);
    viewport.setScrollBarThickness (scrollBarSize);
    addAndMakeVisible (viewport);

    masterStrip.setLook ("Master", SolColours::accent, false);
    masterStrip.onEffectsClicked = [this] { if (onShowEffects != nullptr) onShowEffects (3, 0); };
    masterStrip.onRightClicked = [this] { showMasterMenu(); };
    masterStrip.onAetherClicked = [this]
    {
        if (AetherLink::slotOf (engine) != nullptr)
        {
            AetherLink::open (engine);
            return;
        }

        juce::String why;

        if (AetherLink::addToMaster (engine, why))
            AetherLink::open (engine);
        else if (why.isEmpty())
            AetherLink::showNotInstalled (this);
        else
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Aether", why);
    };
    addAndMakeVisible (masterStrip);

    rebuildStrips();
    startTimerHz (30);
}

MixerView::~MixerView()
{
    stopTimer();
}

bool MixerView::addReturn()
{
    const auto added = engine.addReturn();

    if (added)
    {
        rebuildStrips();
        viewport.setViewPositionProportionately (1.0, 0.0); // mostra il ritorno nuovo
    }

    return added;
}

void MixerView::rebuildStrips()
{
    trackStrips.clear();
    groupStrips.clear();
    returnStrips.clear();
    stripTrackIds.clear();
    stripGroups.clear();
    stripLayout = layoutKey();
    stripReturns = engine.getNumReturns();

    for (int i = 0; i < engine.getNumTracks(); ++i)
    {
        const auto trackId = engine.getTrack (i).midi.getId();

        auto strip = std::make_unique<ChannelStrip> ([this, trackId]
        {
            auto* track = engine.findTrack (trackId);
            return track != nullptr ? &track->channel : nullptr;
        }, ChannelStrip::Kind::track);

        strip->onClicked = [this, trackId] { if (onSelectTrack != nullptr) onSelectTrack (trackId); };
        strip->onEffectsClicked = [this, trackId] { if (onShowEffects != nullptr) onShowEffects (0, trackId); };
        strip->onArmClicked = [this, trackId] (bool alsoThis) { engine.clickArm (trackId, alsoThis); };
        strip->onInputClicked = [this, trackId] { if (onInputMenu != nullptr) onInputMenu (trackId); };
        strip->onPeakClicked = [this, trackId]
        {
            if (auto* track = engine.findTrack (trackId))
                track->inputPeak.store (0.0f);
        };
        stripHolder.addAndMakeVisible (*strip);
        trackStrips.push_back (std::move (strip));
        stripTrackIds.push_back (trackId);
    }

    // Il canale di ogni gruppo (si mette dopo le sue tracce)
    for (int g = 0; g < AudioEngine::maxGroups; ++g)
    {
        if (! engine.isGroup (g))
            continue;

        auto strip = std::make_unique<ChannelStrip> ([this, g]
        {
            return engine.isGroup (g) ? &engine.getGroup (g).channel : nullptr;
        }, ChannelStrip::Kind::group);

        strip->onEffectsClicked = [this, g] { if (onShowEffects != nullptr) onShowEffects (1, g); };
        strip->onRightClicked = [this, g]
        {
            if (engine.isGroup (g))
                showBusMenu ("Group \"" + engine.getGroup (g).name + "\"", AudioEngine::groupLanesId (g), [this, g] { return Automation::ofGroup (engine, g); });
        };

        stripHolder.addAndMakeVisible (*strip);
        groupStrips.push_back (std::move (strip));
        stripGroups.push_back (g);
    }

    for (int r = 0; r < stripReturns; ++r)
    {
        auto strip = std::make_unique<ChannelStrip> ([this, r]
        {
            return r < engine.getNumReturns() ? &engine.getReturn (r).channel : nullptr;
        }, ChannelStrip::Kind::returnTrack);

        strip->onRightClicked = [this, r] { showReturnMenu (r); };
        strip->onEffectsClicked = [this, r] { if (onShowEffects != nullptr) onShowEffects (2, r); };
        stripHolder.addAndMakeVisible (*strip);
        returnStrips.push_back (std::move (strip));
    }

    for (auto* list : { &trackStrips, &groupStrips, &returnStrips })
        for (auto& strip : *list)
            strip->setNumReturns (stripReturns);

    layoutStrips();
}

void MixerView::showReturnMenu (int index)
{
    const auto safeThis = juce::Component::SafePointer<MixerView> (this);
    const auto letter = AudioEngine::returnLetter (index);

    juce::PopupMenu menu;
    menu.addSectionHeader ("Return " + letter);
    menu.addItem ("Rename...", [safeThis, index] { if (safeThis != nullptr) safeThis->renameReturn (index); });

    menu.addSubMenu ("Automation (in the Tracks view)", automationMenu (AudioEngine::returnLanesId (index), Automation::ofReturn (engine, index)));

    // Si toglie solo l'ultimo, così le lettere delle mandate non cambiano
    menu.addItem ("Remove return " + letter, index == engine.getNumReturns() - 1, false, [safeThis]
    {
        if (safeThis != nullptr)
        {
            safeThis->engine.removeLastReturn();
            safeThis->rebuildStrips();
        }
    });

    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

// Il Master o un gruppo: le sue corsie di automazione (si vedono nella vista tracce)
// Il tasto destro sul Master: Aether, poi le pagine Effects e Plugins, poi l'automazione
void MixerView::showMasterMenu()
{
    juce::PopupMenu menu;
    menu.addSectionHeader ("Master");
    AetherLink::addMasterItems (menu, engine, this);
    menu.addSeparator();
    menu.addItem ("Effects of the Master", [this] { if (onShowEffects != nullptr) onShowEffects (3, 0); });
    menu.addItem ("Plugins of the Master", [this] { if (onShowMasterPlugins != nullptr) onShowMasterPlugins(); });
    menu.addSubMenu ("Automation (in the Tracks view)", automationMenu (AudioEngine::masterLanesId, Automation::ofMaster (engine)));
    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

void MixerView::showBusMenu (const juce::String& title, int lanesId, std::function<Automation::Target()> target)
{
    juce::PopupMenu menu;
    menu.addSectionHeader (title);
    menu.addSubMenu ("Automation (in the Tracks view)", automationMenu (lanesId, target()));
    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

juce::PopupMenu MixerView::automationMenu (int lanesId, const Automation::Target& target)
{
    const auto safeThis = juce::Component::SafePointer<MixerView> (this);
    juce::PopupMenu menu;
    std::vector<std::pair<juce::String, juce::PopupMenu>> sections;
    const auto* holder = engine.findLanes (lanesId);

    for (const auto& parameter : Automation::parametersOf (target))
    {
        auto shown = false;

        if (holder != nullptr)
            for (const auto& lane : holder->getAutomation())
                shown = shown || (lane.parameter == parameter.id && lane.visible);

        // Sceglierla la mostra (la crea, se non c'è) o la nasconde
        const auto toggle = [safeThis, lanesId, id = parameter.id]
        {
            if (safeThis == nullptr)
                return;

            if (auto* lanes = safeThis->engine.findLanes (lanesId))
            {
                auto automation = lanes->getAutomation();
                auto found = false;

                for (auto& lane : automation)
                    if (lane.parameter == id)
                    {
                        lane.visible = ! lane.visible;
                        found = true;
                    }

                if (! found)
                {
                    AutomationLane lane;
                    lane.parameter = id;
                    automation.push_back (std::move (lane));
                }

                lanes->setAutomation (std::move (automation));
            }

            if (safeThis->onAutomationChanged != nullptr)
                safeThis->onAutomationChanged();
        };

        if (parameter.section == "Mixer")
        {
            menu.addItem (parameter.name, true, shown, toggle);
            continue;
        }

        if (sections.empty() || sections.back().first != parameter.section)
            sections.emplace_back (parameter.section, juce::PopupMenu());

        sections.back().second.addItem (parameter.name, true, shown, toggle);
    }

    for (auto& [name, section] : sections)
        menu.addSubMenu (name, section);

    return menu;
}

void MixerView::renameReturn (int index)
{
    renameWindow = std::make_unique<juce::AlertWindow> ("Rename return " + AudioEngine::returnLetter (index),
                                                        "New name (for example Reverb):", juce::MessageBoxIconType::NoIcon, this);
    renameWindow->addTextEditor ("name", engine.getReturn (index).name);
    renameWindow->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    renameWindow->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    FileDialogs::placeInside (*renameWindow, this);

    renameWindow->enterModalState (true, juce::ModalCallbackFunction::create (
        [safeThis = juce::Component::SafePointer<MixerView> (this), index] (int result)
    {
        if (safeThis == nullptr || safeThis->renameWindow == nullptr)
            return;

        const auto newName = safeThis->renameWindow->getTextEditorContents ("name").trim().substring (0, 40);
        safeThis->renameWindow->setVisible (false);

        if (result == 1 && index < safeThis->engine.getNumReturns())
            safeThis->engine.getReturn (index).name = newName;
    }));
}

void MixerView::timerCallback()
{
    if (! isShowing())
        return;

    // Tracce, gruppi o ritorni aggiunti, tolti o caricati con un altro brano: i canali si rifanno
    if (layoutKey() != stripLayout || engine.getNumReturns() != stripReturns)
        rebuildStrips();

    for (size_t i = 0; i < groupStrips.size(); ++i)
    {
        if (! engine.isGroup (stripGroups[i]))
            continue;

        const auto& group = engine.getGroup (stripGroups[i]);
        groupStrips[i]->setLook (group.name, juce::Colour (group.colour), false);
        groupStrips[i]->setEffects (effectNamesOf (engine.getGroup (stripGroups[i]).effects));
        markAutomated (*groupStrips[i], group.lanes->getAutomation());
        groupStrips[i]->refresh();
    }

    for (size_t i = 0; i < trackStrips.size(); ++i)
    {
        auto& track = engine.getTrack ((int) i);
        trackStrips[i]->setLook (track.midi.name, juce::Colour (track.midi.colour), track.midi.getId() == engine.getSelectedTrackId());

        ChannelStrip::InputState input;
        input.audio = track.isAudio;
        input.name = track.isAudio ? ArrangementView::inputName (track.inputLeft.load(), track.inputRight.load()) : juce::String ("MIDI");
        input.armed = engine.isArmed (track.midi.getId());
        input.monitoring = track.isAudio && track.monitoring.load();
        input.levels = { track.inputLevels[0].load(), track.inputLevels[1].load() };
        input.peak = track.inputPeak.load();
        trackStrips[i]->setInput (input);

        markAutomated (*trackStrips[i], track.midi.getAutomation());
        trackStrips[i]->setEffects (effectNamesOf (track.effects));
        trackStrips[i]->refresh();
    }

    for (size_t r = 0; r < returnStrips.size(); ++r)
    {
        const auto& returnTrack = engine.getReturn ((int) r);
        returnStrips[r]->setLook (AudioEngine::returnLetter ((int) r) + " " + (returnTrack.name.isNotEmpty() ? returnTrack.name : juce::String ("Return")),
                                  SolColours::textDim, false);
        returnStrips[r]->setEffects (effectNamesOf (engine.getReturn ((int) r).effects));
        markAutomated (*returnStrips[r], returnTrack.lanes->getAutomation());
        returnStrips[r]->refresh();
    }

    masterStrip.setEffects (effectNamesOf (engine.masterEffects));

    // Aether: il preset e quanto è forte (gli ultimi 3 secondi, mentre suona)
    {
        ChannelStrip::AetherState state;

        if (const auto slot = AetherLink::slotOf (engine))
        {
            auto* host = dynamic_cast<PluginHost*> (slot->processor.get());
            state.present = true;
            state.on = slot->on.load();
            state.missing = host == nullptr || host->isMissing();
            state.preset = host != nullptr ? AetherLink::presetOf (*host) : juce::String();
        }

        engine.masterLoudness.takeSteps (masterSteps);

        if (! engine.transport.isPlaying())
            masterSteps.clear();

        if (masterSteps.size() > 30)
            masterSteps.erase (masterSteps.begin(), masterSteps.end() - 30);

        if (masterSteps.size() >= 4)
        {
            const auto mean = std::accumulate (masterSteps.begin(), masterSteps.end(), 0.0) / (double) masterSteps.size();

            if (mean > 1.0e-10)
                state.lufs = -0.691 + 10.0 * std::log10 (mean);
        }

        masterStrip.setAether (state);
    }
    markAutomated (masterStrip, engine.masterLanes->getAutomation());
    masterStrip.refresh();
}

// Il pallino verde su volume, pan e mandate che hanno una curva
void MixerView::markAutomated (ChannelStrip& strip, const AutomationList& automation)
{
    auto volume = false, pan = false;
    std::array<bool, MixerChannel::maxSends> sends {};

    for (const auto& lane : automation)
    {
        if (lane.points.empty())
            continue;

        volume = volume || lane.parameter == "volume";
        pan = pan || lane.parameter == "pan";

        for (int s = 0; s < MixerChannel::maxSends; ++s)
            sends[(size_t) s] = sends[(size_t) s] || lane.parameter == "send" + AudioEngine::returnLetter (s);
    }

    strip.setAutomated (volume, pan, sends);
}

void MixerView::paint (juce::Graphics& g)
{
    g.fillAll (SolColours::panel);

    // Una linea tra i canali e il Master
    g.setColour (SolColours::outline);
    g.drawVerticalLine (masterStrip.getX() - 5, 4.0f, (float) getHeight() - 4.0f);
}

void MixerView::resized()
{
    auto area = getLocalBounds().reduced (gap);
    masterStrip.setBounds (area.removeFromRight (ChannelStrip::masterWidth).withTrimmedBottom (scrollBarSize + 2));
    area.removeFromRight (10);
    viewport.setBounds (area);
    layoutStrips();
}

juce::String MixerView::effectNamesOf (const EffectChain& chain)
{
    juce::StringArray names;

    for (const auto& slot : chain.getSlots())
        names.add (Effects::shortNameOf (slot->type));

    return names.joinIntoString (juce::String::fromUTF8 (" \xc2\xb7 "));
}

// Quello che decide quali canali ci sono: le tracce (e il loro gruppo) e i gruppi usati
std::vector<int> MixerView::layoutKey() const
{
    std::vector<int> key;

    for (int i = 0; i < engine.getNumTracks(); ++i)
    {
        key.push_back (engine.getTrack (i).midi.getId());
        key.push_back (engine.getTrack (i).group.load());
    }

    for (int g = 0; g < AudioEngine::maxGroups; ++g)
        key.push_back (engine.isGroup (g) ? 1 : 0);

    return key;
}

void MixerView::layoutStrips()
{
    const auto height = std::max (100, viewport.getHeight() - scrollBarSize - 2);
    auto x = 0;

    for (size_t i = 0; i < trackStrips.size(); ++i)
    {
        trackStrips[i]->setBounds (x, 0, ChannelStrip::stripWidth, height);
        x += ChannelStrip::stripWidth + gap;

        // Dopo l'ultima traccia di un gruppo, il canale del gruppo
        const auto group = (int) i < engine.getNumTracks() ? engine.getTrack ((int) i).group.load() : -1;
        const auto lastOfGroup = engine.isGroup (group) && ((int) i + 1 >= engine.getNumTracks() || engine.getTrack ((int) i + 1).group.load() != group);

        for (size_t k = 0; lastOfGroup && k < groupStrips.size(); ++k)
        {
            if (stripGroups[k] != group)
                continue;

            groupStrips[k]->setBounds (x, 0, ChannelStrip::stripWidth, height);
            x += ChannelStrip::stripWidth + groupGap;
        }
    }

    x += groupGap - gap;

    for (auto& strip : returnStrips)
    {
        strip->setBounds (x, 0, ChannelStrip::stripWidth, height);
        x += ChannelStrip::stripWidth + gap;
    }

    stripHolder.setSize (std::max (x, 1), height);
}
