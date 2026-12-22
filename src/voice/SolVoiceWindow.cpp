#include "SolVoiceWindow.h"
#include "SolVoice.h"
#include "SolSingPanel.h"
#include "../SolColours.h"
#include "../effects/FxLook.h"

namespace
{
    constexpr auto settingsKey = "solVoice";
    constexpr auto recentKey = "solVoiceRecent";
    constexpr auto piperKey = "solVoicePiper";
    constexpr auto pageKey = "solVoicePage";
    constexpr int maxRecent = 8, visibleRecent = 4;

    const juce::String dot = juce::String::fromUTF8 (" \xc2\xb7 ");
}

class SolVoiceWindow::Panel final : public juce::Component,
                                    private juce::Timer
{
public:
    Panel (SolVoiceWindow& ownerWindow, SamplePreview& previewToUse, juce::PropertiesFile& settingsToUse)
        : owner (ownerWindow), preview (previewToUse), settings (settingsToUse)
    {
        piper = juce::File (settings.getValue (piperKey));

        if (! piper.existsAsFile())
            piper = SolVoice::defaultPiperProgram();

        findVoices();
        loadSettings();

        text.setMultiLine (true, true);
        text.setReturnKeyStartsNewLine (true);
        text.setFont (juce::FontOptions (16.0f));
        text.setColour (juce::TextEditor::backgroundColourId, FxLook::well);
        text.setColour (juce::TextEditor::outlineColourId, FxLook::edge);
        text.setColour (juce::TextEditor::focusedOutlineColourId, FxLook::red);
        text.setColour (juce::TextEditor::textColourId, FxLook::text);
        text.setColour (juce::CaretComponent::caretColourId, FxLook::red);
        text.setTextToShowWhenEmpty ("Welcome to the machine.", FxLook::dim);
        text.setText (current.text, false);
        text.onTextChange = [this]
        {
            current.text = text.getText();
            saveSettings();
            repaint();
        };
        addAndMakeVisible (text);

        setupKnob (speed, 0.5, 2.0, 0.01, 1.0, [this] (double v) { current.speed = (float) v; });
        setupKnob (pitch, -12.0, 12.0, 0.1, 0.0, [this] (double v) { current.pitch = (float) v; });
        setupKnob (character, 0.0, 1.0, 0.01, 0.6, [this] (double v)
        {
            (engine == SolVoice::Engine::piper ? current.expression : current.monotone) = (float) v;
        });
        setupKnob (pauses, 0.0, 1.0, 0.01, 0.3, [this] (double v) { current.pauses = (float) v; });
        speed.setSkewFactorFromMidPoint (1.0);
        updateKnobs();

        setSize (640, 528);
        startTimerHz (30);
    }

    ~Panel() override
    {
        stopTimer();
        stop->store (true);
        preview.stop();
    }

    void setTarget (const juce::String& description)
    {
        target = description;
        repaint();
    }

    //==============================================================================
    void paint (juce::Graphics& g) override
    {
        g.fillAll (FxLook::background);
        FxLook::paintPanel (g, getLocalBounds().toFloat().reduced (4.0f));

        g.setColour (FxLook::text);
        g.setFont (juce::FontOptions (17.0f, juce::Font::bold));
        g.drawText ("SOL VOICE", 20, 14, 120, 26, juce::Justification::centredLeft);
        SolSingPanel::paintTabs (g, false);

        FxLook::smallText (g, "ENGINE", engineChip (0).toFloat().withX (engineChip (0).getX() - 58.0f).withWidth (52.0f), juce::Justification::centredRight);
        paintChip (g, engineChip (0), juce::String ("PIPER") + dot + "natural", engine == SolVoice::Engine::piper, piperAvailable());
        paintChip (g, engineChip (1), juce::String ("ESPEAK") + dot + "robot", engine == SolVoice::Engine::espeak, espeakAvailable());

        FxLook::smallText (g, "WHAT SHOULD SOL SAY", juce::Rectangle<float> (20.0f, 46.0f, 300.0f, 16.0f));

        // La voce
        FxLook::smallText (g, "VOICE", juce::Rectangle<float> (20.0f, 140.0f, 100.0f, 16.0f));
        const auto box = voiceBox().toFloat();
        g.setColour (FxLook::panel.brighter (0.05f));
        g.fillPath (FxLook::chamfered (box, 5.0f));
        g.setColour (hoverVoice ? FxLook::red : FxLook::edge);
        g.strokePath (FxLook::chamfered (box, 5.0f), juce::PathStrokeType (1.0f));
        g.setColour (FxLook::text);
        g.setFont (juce::FontOptions (14.0f));
        const auto* voice = currentVoice();
        g.drawFittedText (voice != nullptr ? voice->label() : juce::String ("No voice"), box.reduced (9.0f, 0.0f).withTrimmedRight (14.0f).toNearestInt(),
                          juce::Justification::centredLeft, 1);
        g.setColour (FxLook::dim);
        g.drawText (juce::String::fromUTF8 ("\xe2\x96\xbe"), box.withTrimmedLeft (box.getWidth() - 20.0f), juce::Justification::centred);
        FxLook::smallText (g, voiceNote(), juce::Rectangle<float> (20.0f, (float) box.getBottom() + 4.0f, 200.0f, 28.0f),
                           juce::Justification::topLeft);

        // Le manopole: il nome sotto, il valore sotto il nome
        const char* titles[] { "SPEED", "PITCH", engine == SolVoice::Engine::piper ? "EXPRESSION" : "MONOTONE", "PAUSES" };
        const juce::Slider* knobs[] { &speed, &pitch, &character, &pauses };

        for (int i = 0; i < 4; ++i)
        {
            const auto area = knobs[i]->getBounds().toFloat();
            FxLook::smallText (g, titles[i], area.withY (area.getBottom()).withHeight (14.0f).expanded (20.0f, 0.0f), juce::Justification::centred,
                               FxLook::text);
            FxLook::smallText (g, valueText (i), area.withY (area.getBottom() + 14.0f).withHeight (14.0f).expanded (20.0f, 0.0f),
                               juce::Justification::centred);
        }

        // COLOR
        FxLook::smallText (g, "COLOR", juce::Rectangle<float> (20.0f, 244.0f, 50.0f, 16.0f));

        for (int i = 0; i < SolVoice::colourNames().size(); ++i)
            paintChip (g, colourChip (i), SolVoice::colourNames()[i], current.colour == i, true);

        paintWave (g, waveArea().toFloat());

        // I pulsanti
        paintButton (g, previewButton(), preview.isPlaying() ? juce::String::fromUTF8 ("\xe2\x96\xa0  STOP") : juce::String::fromUTF8 ("\xe2\x96\xb6  PREVIEW"), false);
        paintButton (g, againButton(), juce::String::fromUTF8 ("\xe2\x86\xbb  AGAIN"), false);
        paintButton (g, saveButton(), "SAVE TO LIBRARY", false);
        paintButton (g, putButton(), "PUT ON TRACK", true);

        FxLook::smallText (g, "Goes on: " + (target.isNotEmpty() ? target : juce::String ("a new audio track, at the play position")),
                           juce::Rectangle<float> (20.0f, (float) putButton().getBottom() + 6.0f, 600.0f, 16.0f), juce::Justification::centredRight);

        // Le ultime frasi
        FxLook::smallText (g, "RECENT PHRASES", juce::Rectangle<float> (20.0f, 430.0f, 200.0f, 16.0f));

        if (recent.isEmpty())
            FxLook::smallText (g, "The phrases you use come back here.", recentRow (0).toFloat());

        for (int i = 0; i < std::min (visibleRecent, recent.size()); ++i)
        {
            const auto row = recentRow (i).toFloat();

            if (i == hoverRecent)
            {
                g.setColour (FxLook::panel.brighter (0.08f));
                g.fillRect (row);
            }

            g.setColour (FxLook::edge);
            g.drawHorizontalLine ((int) row.getBottom(), row.getX(), row.getRight());
            const auto [phrase, voiceId] = recentEntry (i);
            g.setColour (FxLook::text);
            g.setFont (juce::FontOptions (13.0f));
            g.drawFittedText (juce::String::fromUTF8 ("\xe2\x80\x9c") + phrase.replace ("\n", " ") + juce::String::fromUTF8 ("\xe2\x80\x9d"),
                              row.reduced (6.0f, 0.0f).withTrimmedRight (190.0f).toNearestInt(), juce::Justification::centredLeft, 1);
            FxLook::smallText (g, labelOf (voiceId), row.withTrimmedLeft (row.getWidth() - 190.0f).reduced (6.0f, 0.0f),
                               juce::Justification::centredRight);
        }
    }

    void resized() override
    {
        text.setBounds (20, 64, 600, 64);
        const auto knobX = 250, knobStep = 94;

        for (auto [i, knob] : { std::pair { 0, &speed }, std::pair { 1, &pitch }, std::pair { 2, &character }, std::pair { 3, &pauses } })
            knob->setBounds (knobX + i * knobStep + 18, 138, 58, 58);
    }

    //==============================================================================
    void mouseMove (const juce::MouseEvent& event) override
    {
        const auto point = event.getPosition();
        const auto overVoice = voiceBox().contains (point);
        auto overRecent = -1;

        for (int i = 0; i < std::min (visibleRecent, recent.size()); ++i)
            if (recentRow (i).contains (point))
                overRecent = i;

        if (overVoice != hoverVoice || overRecent != hoverRecent)
        {
            hoverVoice = overVoice;
            hoverRecent = overRecent;
            repaint();
        }
    }

    void mouseExit (const juce::MouseEvent&) override
    {
        hoverVoice = false;
        hoverRecent = -1;
        repaint();
    }

    void mouseDown (const juce::MouseEvent& event) override
    {
        const auto point = event.getPosition();
        const auto popup = event.mods.isPopupMenu();

        if (SolSingPanel::tab (1).contains (point))
        {
            owner.showPage (true);
            return;
        }

        for (int i = 0; i < 2; ++i)
            if (engineChip (i).contains (point))
            {
                chooseEngine (i == 0 ? SolVoice::Engine::piper : SolVoice::Engine::espeak);
                return;
            }

        if (voiceBox().contains (point))
        {
            showVoiceMenu (popup);
            return;
        }

        for (int i = 0; i < SolVoice::colourNames().size(); ++i)
            if (colourChip (i).contains (point))
            {
                chooseColour (i);
                return;
            }

        for (int i = 0; i < std::min (visibleRecent, recent.size()); ++i)
            if (recentRow (i).contains (point))
            {
                if (popup)
                    showRecentMenu (i);
                else
                    useRecent (i);

                return;
            }

        if (popup)
        {
            showPanelMenu();
            return;
        }

        if (previewButton().contains (point))
            pressPreview (false);
        else if (againButton().contains (point))
            pressPreview (true);
        else if (saveButton().contains (point))
            withVoice (false, [this] { saveToLibrary(); });
        else if (putButton().contains (point))
            withVoice (false, [this] { putOnTrack(); });
    }

private:
    //==============================================================================
    // I posti delle cose (la finestra non cambia misura)
    juce::Rectangle<int> engineChip (int i) const   { return { 356 + i * 136, 14, 128, 26 }; }
    juce::Rectangle<int> voiceBox() const           { return { 20, 158, 212, 32 }; }
    juce::Rectangle<int> colourChip (int i) const   { return { 78 + i * 90, 240, 82, 24 }; }
    juce::Rectangle<int> waveArea() const           { return { 20, 276, 600, 84 }; }
    juce::Rectangle<int> previewButton() const      { return { 20, 370, 120, 32 }; }
    juce::Rectangle<int> againButton() const        { return { 148, 370, 104, 32 }; }
    juce::Rectangle<int> saveButton() const         { return { 352, 370, 140, 32 }; }
    juce::Rectangle<int> putButton() const          { return { 500, 370, 120, 32 }; }
    juce::Rectangle<int> recentRow (int i) const    { return { 20, 448 + i * 18, 600, 18 }; }

    void paintChip (juce::Graphics& g, juce::Rectangle<int> area, const juce::String& label, bool on, bool enabled) const
    {
        const auto path = FxLook::chamfered (area.toFloat(), 5.0f);
        g.setColour (on ? FxLook::redEdge : FxLook::panel);
        g.fillPath (path);
        g.setColour (on ? FxLook::red : FxLook::edge);
        g.strokePath (path, juce::PathStrokeType (1.0f));
        g.setColour (! enabled ? FxLook::dim.withAlpha (0.5f) : on ? juce::Colours::white : FxLook::text.withAlpha (0.8f));
        g.setFont (juce::FontOptions (12.0f));
        g.drawText (label, area, juce::Justification::centred);
    }

    void paintButton (juce::Graphics& g, juce::Rectangle<int> area, const juce::String& label, bool main) const
    {
        const auto path = FxLook::chamfered (area.toFloat(), 6.0f);
        const auto disabled = busy;
        g.setColour (main ? FxLook::red.darker (disabled ? 0.8f : 0.25f) : FxLook::panel.brighter (0.06f));
        g.fillPath (path);
        g.setColour (main ? FxLook::red : FxLook::edge.brighter (0.2f));
        g.strokePath (path, juce::PathStrokeType (1.0f));
        g.setColour (disabled ? FxLook::dim : juce::Colours::white.withAlpha (main ? 1.0f : 0.85f));
        g.setFont (juce::FontOptions (12.5f, main ? juce::Font::bold : juce::Font::plain));
        g.drawText (label, area, juce::Justification::centred);
    }

    // La forma della voce, viola con l'alone; mentre suona la linea con la scia; mentre parla le barre che pulsano
    void paintWave (juce::Graphics& g, juce::Rectangle<float> area) const
    {
        FxLook::paintWell (g, area);
        const auto middle = area.getCentreY();
        const auto half = area.getHeight() * 0.42f;

        if (busy)
        {
            const auto t = (float) juce::Time::getMillisecondCounter() * 0.004f;

            for (float x = area.getX() + 6.0f; x < area.getRight() - 6.0f; x += 5.0f)
            {
                const auto h = half * (0.12f + 0.5f * std::abs (std::sin (t + x * 0.045f) * std::sin (t * 0.7f + x * 0.013f)));
                g.setColour (FxLook::violet.withAlpha (0.25f));
                g.fillRect (x - 1.0f, middle - h - 2.0f, 4.5f, h * 2.0f + 4.0f);
                g.setColour (FxLook::violetLight);
                g.fillRect (x, middle - h, 2.5f, h * 2.0f);
            }

            FxLook::smallText (g, "Sol is speaking...", area.reduced (8.0f, 4.0f), juce::Justification::bottomLeft, FxLook::text);
            return;
        }

        if (coloured.getNumSamples() == 0 || ! isCurrent())
        {
            FxLook::smallText (g, error.isNotEmpty() ? error : juce::String::fromUTF8 ("Type a phrase, then \xe2\x96\xb6 PREVIEW"), area,
                               juce::Justification::centred, error.isNotEmpty() ? FxLook::red : FxLook::dim);
            return;
        }

        const auto columns = (int) (area.getWidth() / 4.0f);
        const auto perColumn = std::max (1, coloured.getNumSamples() / std::max (1, columns));
        const auto playing = preview.isPlaying() ? (float) preview.getPosition() : -1.0f;

        for (int column = 0; column < columns; ++column)
        {
            const auto start = column * perColumn;

            if (start >= coloured.getNumSamples())
                break;

            const auto level = coloured.getMagnitude (0, start, std::min (perColumn, coloured.getNumSamples() - start));
            const auto h = std::max (0.5f, half * std::sqrt (level));
            const auto x = area.getX() + 2.0f + (float) column * 4.0f;
            const auto proportion = (float) column / (float) columns;

            // Quello appena suonato brilla e si spegne piano (la scia)
            const auto trail = playing >= 0.0f && proportion <= playing ? std::max (0.0f, 1.0f - (playing - proportion) * 6.0f) : 0.0f;
            g.setColour (FxLook::violet.withAlpha (0.18f + 0.3f * trail));
            g.fillRect (x - 1.0f, middle - h - 2.0f, 4.5f, h * 2.0f + 4.0f);
            g.setColour (FxLook::violetLight.interpolatedWith (FxLook::magenta, trail));
            g.fillRect (x, middle - h, 2.5f, h * 2.0f);
        }

        if (playing >= 0.0f)
        {
            const auto x = area.getX() + area.getWidth() * playing;
            g.setColour (FxLook::magenta.withAlpha (0.35f));
            g.fillRect (x - 2.0f, area.getY() + 2.0f, 5.0f, area.getHeight() - 4.0f);
            g.setColour (juce::Colours::white);
            g.fillRect (x, area.getY() + 2.0f, 1.0f, area.getHeight() - 4.0f);
        }

        FxLook::smallText (g, juce::String (coloured.getNumSamples() / SolVoice::outputRate, 1) + " s" + (message.isNotEmpty() ? dot + message : juce::String()),
                           area.reduced (8.0f, 4.0f), juce::Justification::bottomLeft);
    }

    juce::String valueText (int knob) const
    {
        switch (knob)
        {
            case 0: return juce::String::fromUTF8 ("\xc3\x97") + juce::String (current.speed, 2);
            case 1: return (current.pitch > 0.05f ? "+" : "") + juce::String (current.pitch, 1) + " st";
            case 2: return juce::String (juce::roundToInt ((engine == SolVoice::Engine::piper ? current.expression : current.monotone) * 100.0f)) + " %";
            default: return juce::String (current.pauses * 1.2f, 2) + " s";
        }
    }

    juce::String voiceNote() const
    {
        if (engine == SolVoice::Engine::piper)
            return piperAvailable() ? juce::String ("Natural voices. Piper from ") + piper.getParentDirectory().getParentDirectory().getParentDirectory().getParentDirectory().getFileName()
                                    : juce::String ("Piper not found: right-click VOICE");

        return espeakAvailable() ? juce::String ("Robot voices from espeak-ng") : juce::String ("espeak-ng is not installed");
    }

    //==============================================================================
    void setupKnob (juce::Slider& knob, double low, double high, double step, double reset, std::function<void (double)> set)
    {
        knob.setLookAndFeel (&FxLook::look());
        knob.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        knob.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        knob.setColour (juce::Slider::rotarySliderFillColourId, FxLook::red);
        knob.setRange (low, high, step);
        knob.setDoubleClickReturnValue (true, reset);
        knob.setWantsKeyboardFocus (false);
        knob.onValueChange = [this, &knob, set]
        {
            set (knob.getValue());
            saveSettings();
            repaint();
        };
        addAndMakeVisible (knob);
    }

    void updateKnobs()
    {
        speed.setValue (current.speed, juce::dontSendNotification);
        pitch.setValue (current.pitch, juce::dontSendNotification);
        character.setValue (engine == SolVoice::Engine::piper ? current.expression : current.monotone, juce::dontSendNotification);
        character.setDoubleClickReturnValue (true, engine == SolVoice::Engine::piper ? 0.6 : 0.0);
        character.setTooltip (engine == SolVoice::Engine::piper ? "Expression: low is flat and always the same, high is lively and different every time"
                                                                : "Monotone: up to a single note, like a robot");
        speed.setTooltip ("How fast Sol speaks");
        pitch.setTooltip ("Higher or lower voice, in semitones");
        pauses.setTooltip ("The pause after each sentence");
        repaint();
    }

    //==============================================================================
    // Le voci e le scelte
    void findVoices()
    {
        voices.clear();
        auto folders = SolVoice::defaultVoiceFolders();
        voices.addArray (SolVoice::piperVoices (folders));
        voices.addArray (SolVoice::espeakVoices());
    }

    bool piperAvailable() const  { return piper.existsAsFile() && firstVoice (SolVoice::Engine::piper) != nullptr; }
    bool espeakAvailable() const { return SolVoice::espeakProgram().existsAsFile(); }

    const SolVoice::Voice* findVoice (const juce::String& id) const
    {
        for (const auto& voice : voices)
            if (voice.id == id)
                return &voice;

        return nullptr;
    }

    const SolVoice::Voice* firstVoice (SolVoice::Engine wanted) const
    {
        for (const auto& voice : voices)
            if (voice.engine == wanted)
                return &voice;

        return nullptr;
    }

    const SolVoice::Voice* currentVoice() const
    {
        const auto* voice = findVoice (engine == SolVoice::Engine::piper ? piperVoice : espeakVoice);
        return voice != nullptr ? voice : firstVoice (engine);
    }

    juce::String labelOf (const juce::String& voiceId) const
    {
        const auto* voice = findVoice (voiceId);
        return voice == nullptr ? juce::String() : (voice->engine == SolVoice::Engine::piper ? "" : "espeak ") + voice->label();
    }

    void loadSettings()
    {
        const auto xml = settings.getXmlValue (settingsKey);
        const auto has = xml != nullptr;
        current.text = has ? xml->getStringAttribute ("text") : juce::String();
        current.speed = has ? (float) xml->getDoubleAttribute ("speed", 1.0) : 1.0f;
        current.pitch = has ? (float) xml->getDoubleAttribute ("pitch", 0.0) : 0.0f;
        current.expression = has ? (float) xml->getDoubleAttribute ("expression", 0.6) : 0.6f;
        current.monotone = has ? (float) xml->getDoubleAttribute ("monotone", 0.0) : 0.0f;
        current.pauses = has ? (float) xml->getDoubleAttribute ("pauses", 0.3) : 0.3f;
        current.colour = has ? juce::jlimit (0, SolVoice::colourNames().size() - 1, xml->getIntAttribute ("colour")) : 0;
        piperVoice = has ? xml->getStringAttribute ("piperVoice") : juce::String();
        espeakVoice = has ? xml->getStringAttribute ("espeakVoice") : juce::String();
        engine = has && xml->getStringAttribute ("engine") == "espeak" ? SolVoice::Engine::espeak : SolVoice::Engine::piper;

        // Senza Piper (o senza voci) si parte con espeak
        if (engine == SolVoice::Engine::piper && ! piperAvailable() && espeakAvailable())
            engine = SolVoice::Engine::espeak;

        if (const auto list = settings.getXmlValue (recentKey))
            for (const auto* entry : list->getChildIterator())
                recent.add (entry->toString (juce::XmlElement::TextFormat().singleLine().withoutHeader()));
    }

    void saveSettings()
    {
        juce::XmlElement xml ("SOLVOICE");
        xml.setAttribute ("text", current.text);
        xml.setAttribute ("speed", current.speed);
        xml.setAttribute ("pitch", current.pitch);
        xml.setAttribute ("expression", current.expression);
        xml.setAttribute ("monotone", current.monotone);
        xml.setAttribute ("pauses", current.pauses);
        xml.setAttribute ("colour", current.colour);
        xml.setAttribute ("piperVoice", piperVoice);
        xml.setAttribute ("espeakVoice", espeakVoice);
        xml.setAttribute ("engine", engine == SolVoice::Engine::piper ? "piper" : "espeak");
        settings.setValue (settingsKey, &xml);
    }

    void saveRecent()
    {
        juce::XmlElement list ("RECENT");

        for (const auto& entry : recent)
            if (auto xml = juce::parseXML (entry))
                list.addChildElement (xml.release());

        settings.setValue (recentKey, &list);
    }

    std::pair<juce::String, juce::String> recentEntry (int i) const
    {
        if (const auto xml = juce::parseXML (recent[i]))
            return { xml->getStringAttribute ("text"), xml->getStringAttribute ("voice") };

        return {};
    }

    void remember()
    {
        const auto* voice = currentVoice();
        juce::XmlElement entry ("PHRASE");
        entry.setAttribute ("text", current.text.trim());
        entry.setAttribute ("voice", voice != nullptr ? voice->id : juce::String());

        for (int i = recent.size(); --i >= 0;)
            if (recentEntry (i).first == current.text.trim())
                recent.remove (i);

        recent.insert (0, entry.toString (juce::XmlElement::TextFormat().singleLine().withoutHeader()));

        while (recent.size() > maxRecent)
            recent.remove (recent.size() - 1);

        saveRecent();
        repaint();
    }

    void chooseEngine (SolVoice::Engine wanted)
    {
        if (wanted == SolVoice::Engine::piper && ! piperAvailable())
        {
            showVoiceMenu (true);
            return;
        }

        engine = wanted;
        preview.stop();
        updateKnobs();
        saveSettings();
    }

    void chooseVoice (const SolVoice::Voice& voice)
    {
        engine = voice.engine;
        (voice.engine == SolVoice::Engine::piper ? piperVoice : espeakVoice) = voice.id;
        preview.stop();
        updateKnobs();
        saveSettings();
    }

    void chooseColour (int colour)
    {
        current.colour = colour;
        saveSettings();

        // Il suono c'è già: si rifà solo il COLOR, e si sente subito
        if (isCurrent() && dry.getNumSamples() > 0)
        {
            coloured = SolVoice::withColour (dry, colour);
            play();
        }

        repaint();
    }

    void showVoiceMenu (bool withSettings)
    {
        juce::PopupMenu menu;
        const auto* chosen = currentVoice();

        for (auto wanted : { SolVoice::Engine::piper, SolVoice::Engine::espeak })
        {
            juce::String language;

            for (const auto& voice : voices)
            {
                if (voice.engine != wanted || (wanted == SolVoice::Engine::piper && ! piper.existsAsFile())
                    || (wanted == SolVoice::Engine::espeak && ! espeakAvailable()))
                    continue;

                if (voice.language != language)
                {
                    language = voice.language;
                    menu.addSectionHeader ((wanted == SolVoice::Engine::piper ? "PIPER" : "ESPEAK") + dot + language);
                }

                menu.addItem (voice.name, true, chosen != nullptr && chosen->id == voice.id, [this, voice] { chooseVoice (voice); });
            }
        }

        if (withSettings || menu.getNumItems() == 0)
        {
            menu.addSeparator();
            menu.addItem ("Piper program: " + (piper.existsAsFile() ? piper.getFullPathName() : juce::String ("not found")) + "...",
                          [this] { choosePiper(); });
            menu.addItem ("Open the voices folder (put new Piper voices here)", [] { SolVoice::voicesFolder().createDirectory(); SolVoice::voicesFolder().startAsProcess(); });
            menu.addItem ("Look for voices again", [this] { findVoices(); repaint(); });
        }

        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withTargetScreenArea (localAreaToGlobal (voiceBox())));
    }

    void choosePiper()
    {
        chooser = std::make_unique<juce::FileChooser> ("Choose the Piper program", piper.existsAsFile() ? piper : juce::File());
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& c)
        {
            if (const auto file = c.getResult(); file.existsAsFile())
            {
                piper = file;
                settings.setValue (piperKey, file.getFullPathName());
                findVoices();
                repaint();
            }
        });
    }

    void useRecent (int i)
    {
        const auto [phrase, voiceId] = recentEntry (i);
        text.setText (phrase, true);

        if (const auto* voice = findVoice (voiceId))
            chooseVoice (*voice);
    }

    void showRecentMenu (int i)
    {
        juce::PopupMenu menu;
        menu.addItem ("Use this phrase", [this, i] { useRecent (i); });
        menu.addItem ("Remove from the list", [this, i]
        {
            recent.remove (i);
            saveRecent();
            repaint();
        });
        menu.addItem ("Clear the list", [this]
        {
            recent.clear();
            saveRecent();
            repaint();
        });
        menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
    }

    // Il tasto destro sulla finestra: tutto quello che fanno i pulsanti
    void showPanelMenu()
    {
        juce::PopupMenu menu;
        menu.addItem (juce::String::fromUTF8 ("\xe2\x96\xb6 Preview"), ! busy, false, [this] { pressPreview (false); });
        menu.addItem (juce::String::fromUTF8 ("\xe2\x86\xbb Again (a new take)"), ! busy, false, [this] { pressPreview (true); });
        menu.addItem ("Save to library", ! busy, false, [this] { withVoice (false, [this] { saveToLibrary(); }); });
        menu.addItem ("Put on track", ! busy, false, [this] { withVoice (false, [this] { putOnTrack(); }); });
        menu.addSeparator();
        menu.addItem ("Choose the voice...", [this] { showVoiceMenu (true); });
        menu.addItem ("Open the Sol Voice folder", [] { SolVoice::folder().createDirectory(); SolVoice::folder().startAsProcess(); });
        menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
    }

    //==============================================================================
    // Far parlare Sol
    bool isCurrent() const
    {
        const auto* voice = currentVoice();
        return voice != nullptr && renderedKey == keyFor (*voice);
    }

    juce::String keyFor (const SolVoice::Voice& voice) const
    {
        auto settingsNow = current;
        settingsNow.voiceId = voice.id;
        settingsNow.text = settingsNow.text.trim();

        // Expression conta solo con Piper, Monotone solo con espeak
        (voice.engine == SolVoice::Engine::piper ? settingsNow.monotone : settingsNow.expression) = 0.0f;
        return settingsNow.key();
    }

    // La voce che c'è già, o una nuova (fresh: sempre nuova); poi then
    void withVoice (bool fresh, std::function<void()> then)
    {
        if (busy)
            return;

        if (! fresh && isCurrent() && dry.getNumSamples() > 0)
        {
            then();
            return;
        }

        const auto* voice = currentVoice();

        if (voice == nullptr)
        {
            error = "Choose a voice first.";
            repaint();
            return;
        }

        if (current.text.trim().isEmpty())
        {
            error = "Type what Sol should say.";
            text.grabKeyboardFocus();
            repaint();
            return;
        }

        preview.stop();
        busy = true;
        error = {};
        message = {};
        const auto generation = ++renders;
        auto settingsNow = current;
        settingsNow.voiceId = voice->id;
        const auto voiceNow = *voice;
        const auto key = keyFor (*voice);
        const auto colour = current.colour;
        const auto program = piper;
        const auto stopFlag = stop;
        juce::Component::SafePointer<Panel> safe (this);

        juce::Thread::launch ([safe, settingsNow, voiceNow, key, colour, program, stopFlag, generation, then]
        {
            auto spoken = SolVoice::speak (settingsNow, voiceNow, program, [stopFlag] { return stopFlag->load(); });
            auto withColour = spoken.error.isEmpty() ? SolVoice::withColour (spoken.audio, colour) : juce::AudioBuffer<float>();

            juce::MessageManager::callAsync ([safe, spoken = std::move (spoken), withColour = std::move (withColour), key, colour, generation, then]
            {
                if (safe == nullptr || generation != safe->renders)
                    return;

                safe->busy = false;
                safe->error = spoken.error;

                if (spoken.error.isEmpty())
                {
                    safe->dry = spoken.audio;
                    safe->renderedKey = key;

                    // Il COLOR cambiato mentre parlava: si rifà con quello nuovo
                    safe->coloured = colour == safe->current.colour ? withColour : SolVoice::withColour (spoken.audio, safe->current.colour);
                    then();
                }

                safe->repaint();
            });
        });

        repaint();
    }

    void play()
    {
        if (coloured.getNumSamples() > 0)
            preview.play (AudioSample::fromBuffer ({}, coloured, SolVoice::outputRate));
    }

    void pressPreview (bool again)
    {
        if (! again && preview.isPlaying())
        {
            preview.stop();
            repaint();
            return;
        }

        withVoice (again, [this] { play(); });
    }

    void saveToLibrary()
    {
        const auto file = SolVoice::save (dry, current.text, SolVoice::folder());

        if (file == juce::File())
        {
            error = "Could not write the file in " + SolVoice::folder().getFullPathName();
            repaint();
            return;
        }

        message = "saved: Library > Sol Voice > " + file.getFileName();
        remember();

        if (owner.onSaved != nullptr)
            owner.onSaved();
    }

    void putOnTrack()
    {
        const auto file = SolVoice::save (dry, current.text, SolVoice::folder());

        if (file == juce::File())
        {
            error = "Could not write the file in " + SolVoice::folder().getFullPathName();
            repaint();
            return;
        }

        message = "on the track: " + file.getFileName();
        remember();

        if (owner.onSaved != nullptr)
            owner.onSaved();

        if (owner.onPutOnTrack != nullptr)
            owner.onPutOnTrack (file, current.text.trim(), current.colour);
    }

    void timerCallback() override
    {
        // Mentre parla o suona si ridisegna la forma d'onda (le barre, la scia)
        const auto playing = preview.isPlaying();

        if (busy || playing || playing != wasPlaying)
            repaint (busy || playing != wasPlaying ? getLocalBounds() : waveArea());

        wasPlaying = playing;
    }

    SolVoiceWindow& owner;
    SamplePreview& preview;
    juce::PropertiesFile& settings;

    juce::File piper;
    juce::Array<SolVoice::Voice> voices;
    SolVoice::Settings current;
    SolVoice::Engine engine = SolVoice::Engine::piper;
    juce::String piperVoice, espeakVoice;
    juce::StringArray recent;

    juce::TextEditor text;
    juce::Slider speed, pitch, character, pauses;
    std::unique_ptr<juce::FileChooser> chooser;

    juce::AudioBuffer<float> dry, coloured;
    juce::String renderedKey, error, message, target;
    bool busy = false, wasPlaying = false, hoverVoice = false;
    int hoverRecent = -1, renders = 0;
    std::shared_ptr<std::atomic<bool>> stop = std::make_shared<std::atomic<bool>> (false);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Panel)
};

//==============================================================================
SolVoiceWindow::SolVoiceWindow (SamplePreview& preview, juce::PropertiesFile& settingsToUse, juce::Component& placeNear)
    : juce::DocumentWindow ("Sol Voice", SolColours::panel, juce::DocumentWindow::closeButton), settings (settingsToUse)
{
    setUsingNativeTitleBar (true);
    setResizable (false, false);
    setAlwaysOnTop (true);

    panel = std::make_unique<Panel> (*this, preview, settings);
    singPanel = std::make_unique<SolSingPanel> (settings);
    singPanel->onShowSpeak = [this] { showPage (false); };
    singPanel->listMelodies = [this] { return listMelodies != nullptr ? listMelodies() : std::vector<SolSing::Melody>(); };
    singPanel->onSung = [this] (const juce::File& wav, const SolSing::Melody& melody)
    {
        if (onSung != nullptr)
            onSung (wav, melody);
    };

    setContentNonOwned (panel.get(), true);
    centreAroundComponent (&placeNear, getWidth(), getHeight());
    setVisible (true);

    if (settings.getBoolValue (pageKey))
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<SolVoiceWindow> (this)] { if (safe != nullptr) safe->showPage (true); });
}

SolVoiceWindow::~SolVoiceWindow()
{
    clearContentComponent();
    singPanel.reset();
    panel.reset();
}

void SolVoiceWindow::showPage (bool sing)
{
    settings.setValue (pageKey, sing);

    if (sing)
        singPanel->refreshMelodies();

    setContentNonOwned (sing ? static_cast<juce::Component*> (singPanel.get()) : static_cast<juce::Component*> (panel.get()), true);
}

void SolVoiceWindow::setTarget (const juce::String& description)
{
    panel->setTarget (description);
}

void SolVoiceWindow::closeButtonPressed()
{
    if (onCloseRequested != nullptr)
        onCloseRequested();
}
