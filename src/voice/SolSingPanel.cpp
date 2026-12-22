#include "SolSingPanel.h"
#include "../effects/FxLook.h"

namespace
{
    constexpr auto settingsKey = "solSing";
    const juce::String dot = juce::String::fromUTF8 (" \xc2\xb7 ");
    const char* knobTitles[] { "VIBRATO", "TONE", "GENDER", "BREATH", "TENSION" };

    juce::String barOf (double beat)
    {
        return "bar " + juce::String ((int) std::floor (beat / 4.0 + 1.0e-9) + 1);
    }
}

void SolSingPanel::paintTabs (juce::Graphics& g, bool singing)
{
    for (int i = 0; i < 2; ++i)
    {
        const auto area = tab (i);
        const auto on = (i == 1) == singing;
        const auto path = FxLook::chamfered (area.toFloat(), 5.0f);
        g.setColour (on ? FxLook::redEdge : FxLook::panel);
        g.fillPath (path);
        g.setColour (on ? FxLook::red : FxLook::edge);
        g.strokePath (path, juce::PathStrokeType (1.0f));
        g.setColour (on ? juce::Colours::white : FxLook::text.withAlpha (0.8f));
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        g.drawText (i == 0 ? "SPEAK" : "SING", area, juce::Justification::centred);
    }
}

SolSingPanel::SolSingPanel (juce::PropertiesFile& settingsToUse) : settings (settingsToUse)
{
    loadSettings();

    lyricsEditor.setMultiLine (true, true);
    lyricsEditor.setReturnKeyStartsNewLine (true);
    lyricsEditor.setFont (juce::FontOptions (16.0f));
    lyricsEditor.setColour (juce::TextEditor::backgroundColourId, FxLook::well);
    lyricsEditor.setColour (juce::TextEditor::outlineColourId, FxLook::edge);
    lyricsEditor.setColour (juce::TextEditor::focusedOutlineColourId, FxLook::red);
    lyricsEditor.setColour (juce::TextEditor::textColourId, FxLook::text);
    lyricsEditor.setColour (juce::CaretComponent::caretColourId, FxLook::red);
    lyricsEditor.setTextToShowWhenEmpty ("Hello Franco, I am Sol and I sing for you", FxLook::dim);
    lyricsEditor.setText (settings.getXmlValue (settingsKey) != nullptr ? settings.getXmlValue (settingsKey)->getStringAttribute ("lyrics") : juce::String(), false);
    lyricsEditor.onTextChange = [this]
    {
        overrides.clear();
        updateLyrics();
        saveSettings();
    };
    addAndMakeVisible (lyricsEditor);

    const std::array<std::array<double, 4>, 5> ranges { { { 0.0, 1.0, 0.01, 0.4 }, { -7.0, 7.0, 0.1, 0.0 }, { -100.0, 100.0, 1.0, 0.0 },
                                                         { 0.0, 1.0, 0.01, 0.2 }, { -100.0, 100.0, 1.0, 0.0 } } };
    const char* tips[] { "Vibrato: how much the long notes wave",
                         "Tone: the voice darker (left) or brighter (right); the notes stay the same",
                         "Gender: more feminine (left) or a boy's voice (right)",
                         "Breath: more air in the voice",
                         "Tension: soft and relaxed (left) or tense and strong (right)" };

    for (int i = 0; i < 5; ++i)
    {
        auto& knob = knobs[(size_t) i];
        knob.setLookAndFeel (&FxLook::look());
        knob.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        knob.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        knob.setColour (juce::Slider::rotarySliderFillColourId, FxLook::red);
        knob.setRange (ranges[(size_t) i][0], ranges[(size_t) i][1], ranges[(size_t) i][2]);
        knob.setDoubleClickReturnValue (true, ranges[(size_t) i][3]);
        knob.setWantsKeyboardFocus (false);
        knob.setTooltip (tips[i]);
        addAndMakeVisible (knob);
    }

    knobs[0].setValue (voice.vibrato, juce::dontSendNotification);
    knobs[1].setValue (voice.tone, juce::dontSendNotification);
    knobs[2].setValue (voice.gender, juce::dontSendNotification);
    knobs[3].setValue (voice.breath, juce::dontSendNotification);
    knobs[4].setValue (voice.tension, juce::dontSendNotification);

    for (auto& knob : knobs)
        knob.onValueChange = [this]
        {
            voice.vibrato = (float) knobs[0].getValue();
            voice.tone = (float) knobs[1].getValue();
            voice.gender = (float) knobs[2].getValue();
            voice.breath = (float) knobs[3].getValue();
            voice.tension = (float) knobs[4].getValue();
            saveSettings();
            repaint();
        };

    setSize (640, 528);
    startTimerHz (10);
}

SolSingPanel::~SolSingPanel()
{
    stopTimer();

    for (auto& knob : knobs)
        knob.setLookAndFeel (nullptr);
}

//==============================================================================

void SolSingPanel::loadSettings()
{
    if (const auto xml = settings.getXmlValue (settingsKey))
    {
        languageIndex = juce::jlimit (0, SolSing::languages().size() - 1, xml->getIntAttribute ("language", 0));
        singerId = xml->getStringAttribute ("singer");
        melodyName = xml->getStringAttribute ("melody");
        voice.vibrato = (float) xml->getDoubleAttribute ("vibrato", voice.vibrato);
        voice.tone = (float) xml->getDoubleAttribute ("tone", voice.tone);
        voice.gender = (float) xml->getDoubleAttribute ("gender", voice.gender);
        voice.breath = (float) xml->getDoubleAttribute ("breath", voice.breath);
        voice.tension = (float) xml->getDoubleAttribute ("tension", voice.tension);
    }

    const auto installed = SolSing::singers (SolSing::singersFolder());

    if (! installed.isEmpty() && std::none_of (installed.begin(), installed.end(), [this] (const SolSing::Singer& s) { return s.id == singerId; }))
        singerId = installed.getFirst().id;
}

void SolSingPanel::saveSettings()
{
    juce::XmlElement xml ("SolSing");
    xml.setAttribute ("language", languageIndex);
    xml.setAttribute ("singer", singerId);
    xml.setAttribute ("melody", melodyName);
    xml.setAttribute ("lyrics", lyricsEditor.getText());
    xml.setAttribute ("vibrato", voice.vibrato);
    xml.setAttribute ("tone", voice.tone);
    xml.setAttribute ("gender", voice.gender);
    xml.setAttribute ("breath", voice.breath);
    xml.setAttribute ("tension", voice.tension);
    settings.setValue (settingsKey, &xml);
}

const SolSing::Language& SolSingPanel::language() const
{
    return SolSing::languages().getReference (juce::jlimit (0, SolSing::languages().size() - 1, languageIndex));
}

const SolSing::Melody* SolSingPanel::melody() const
{
    for (const auto& each : melodies)
        if (each.name == melodyName)
            return &each;

    return melodies.empty() ? nullptr : &melodies.front();
}

juce::String SolSingPanel::singerName() const
{
    for (const auto& singer : SolSing::singers (SolSing::singersFolder()))
        if (singer.id == singerId)
            return singer.name;

    return singerId.isNotEmpty() ? singerId + " (not found)" : juce::String ("No voice in OpenUtau");
}

void SolSingPanel::refreshMelodies()
{
    melodies = listMelodies != nullptr ? listMelodies() : std::vector<SolSing::Melody>();

    if (const auto* chosen = melody())
        melodyName = chosen->name;

    updateLyrics();
}

// Le parole sulle note (con le sillabe cambiate a mano)
void SolSingPanel::updateLyrics()
{
    const auto* chosen = melody();
    const auto notes = chosen != nullptr ? (int) chosen->notes.size() : 0;
    fitted = SolSing::fit (SolSing::split (lyricsEditor.getText(), language()), language(), notes);

    for (const auto& [index, text] : overrides)
        if (juce::isPositiveAndBelow (index, fitted.lyrics.size()))
            fitted.lyrics.set (index, text);

    repaint();
}

juce::String SolSingPanel::knobText (int i) const
{
    const auto value = knobs[(size_t) i].getValue();

    switch (i)
    {
        case 0:  return juce::String (juce::roundToInt (value * 100.0)) + " %";
        case 1:  return (value > 0.05 ? "+" : "") + juce::String (value, 1) + " st";
        case 3:  return juce::String (juce::roundToInt (value * 100.0)) + " %";
        default: return (value > 0.5 ? "+" : "") + juce::String (juce::roundToInt (value));
    }
}

//==============================================================================
// Disegno

void SolSingPanel::paintChip (juce::Graphics& g, juce::Rectangle<int> area, const juce::String& label, bool on) const
{
    const auto path = FxLook::chamfered (area.toFloat(), 5.0f);
    g.setColour (on ? FxLook::redEdge : FxLook::panel);
    g.fillPath (path);
    g.setColour (on ? FxLook::red : FxLook::edge);
    g.strokePath (path, juce::PathStrokeType (1.0f));
    g.setColour (on ? juce::Colours::white : FxLook::text.withAlpha (0.8f));
    g.setFont (juce::FontOptions (12.0f));
    g.drawText (label, area, juce::Justification::centred);
}

void SolSingPanel::paintBox (juce::Graphics& g, juce::Rectangle<int> area, const juce::String& label, bool hover) const
{
    const auto box = area.toFloat();
    g.setColour (FxLook::panel.brighter (0.05f));
    g.fillPath (FxLook::chamfered (box, 5.0f));
    g.setColour (hover ? FxLook::red : FxLook::edge);
    g.strokePath (FxLook::chamfered (box, 5.0f), juce::PathStrokeType (1.0f));
    g.setColour (FxLook::text);
    g.setFont (juce::FontOptions (13.5f));
    g.drawFittedText (label, box.reduced (9.0f, 0.0f).withTrimmedRight (14.0f).toNearestInt(), juce::Justification::centredLeft, 1);
    g.setColour (FxLook::dim);
    g.drawText (juce::String::fromUTF8 ("\xe2\x96\xbe"), box.withTrimmedLeft (box.getWidth() - 20.0f), juce::Justification::centred);
}

void SolSingPanel::paint (juce::Graphics& g)
{
    g.fillAll (FxLook::background);
    FxLook::paintPanel (g, getLocalBounds().toFloat().reduced (4.0f));

    g.setColour (FxLook::text);
    g.setFont (juce::FontOptions (17.0f, juce::Font::bold));
    g.drawText ("SOL VOICE", 20, 14, 120, 26, juce::Justification::centredLeft);
    paintTabs (g, true);

    FxLook::smallText (g, "LANGUAGE", { 20.0f, 58.0f, 86.0f, 18.0f });

    for (int i = 0; i < SolSing::mainLanguages; ++i)
        paintChip (g, languageChip (i), SolSing::languages()[i].name, languageIndex == i);

    paintChip (g, languageChip (SolSing::mainLanguages).withWidth (120),
               (languageIndex >= SolSing::mainLanguages ? language().name : juce::String ("More")) + juce::String::fromUTF8 (" \xe2\x96\xbe"),
               languageIndex >= SolSing::mainLanguages);

    FxLook::smallText (g, "SINGER", { 20.0f, 95.0f, 86.0f, 18.0f });
    paintBox (g, singerBox(), singerName(), hoverBox == 0);
    FxLook::smallText (g, "a DiffSinger voice of OpenUtau", singerBox().toFloat().translated ((float) singerBox().getWidth() + 10.0f, 0.0f).withWidth (240.0f));

    FxLook::smallText (g, "MELODY", { 20.0f, 129.0f, 86.0f, 18.0f });
    const auto* chosen = melody();
    paintBox (g, melodyBox(), chosen != nullptr ? chosen->name : juce::String ("No MIDI clip with notes yet"), hoverBox == 1);

    if (chosen != nullptr)
        FxLook::smallText (g, barOf (chosen->startBeat) + dot + juce::String ((int) chosen->notes.size()) + " notes" + dot + juce::String (chosen->bpm, 1) + " BPM",
                           melodyBox().toFloat().translated ((float) melodyBox().getWidth() + 10.0f, 0.0f).withWidth (180.0f));

    FxLook::smallText (g, "LYRICS", { 20.0f, 162.0f, 86.0f, 18.0f });
    paintRoll (g);

    // Sotto la striscia: quante note, quante parole, che cosa avanza
    const auto notes = chosen != nullptr ? (int) chosen->notes.size() : 0;
    const auto words = SolSing::split (lyricsEditor.getText(), language()).size();
    juce::String info;
    auto warn = false;

    if (chosen == nullptr)
        info = "Write a melody in a MIDI clip (piano roll), then choose it above";
    else if (fitted.left > 0)
    {
        info = juce::String (fitted.left) + (fitted.left == 1 ? " word has" : " words have") + " no note: add notes or shorten the lyrics";
        warn = true;
    }
    else
        info = juce::String (notes) + " notes" + dot + juce::String (words) + (language().perCharacter ? " syllables" : " words")
             + dot + "+ = the word goes on to the next note" + dot + "click a syllable to change it";

    FxLook::smallText (g, info, { 20.0f, 344.0f, 600.0f, 16.0f }, juce::Justification::centredLeft, warn ? FxLook::red : FxLook::dim);

    // Le manopole
    FxLook::smallText (g, "VOICE", { 20.0f, 380.0f, 86.0f, 18.0f });

    for (int i = 0; i < 5; ++i)
    {
        const auto area = knobs[(size_t) i].getBounds().toFloat();
        FxLook::smallText (g, knobTitles[i], area.withY (area.getBottom()).withHeight (14.0f).expanded (14.0f, 0.0f), juce::Justification::centred, FxLook::text);
        FxLook::smallText (g, knobText (i), area.withY (area.getBottom() + 13.0f).withHeight (14.0f).expanded (14.0f, 0.0f), juce::Justification::centred);
    }

    // SING
    const auto button = singButton().toFloat();
    const auto path = FxLook::chamfered (button, 6.0f);
    g.setColour (FxLook::violetDark.withAlpha (waiting ? 0.35f : 0.6f));
    g.fillPath (path);
    g.setColour (FxLook::violet);
    g.strokePath (path, juce::PathStrokeType (1.2f));
    g.setColour (juce::Colours::white);
    g.setFont (juce::FontOptions (15.0f, juce::Font::bold).withKerningFactor (0.15f));
    g.drawText (juce::String::fromUTF8 ("SING  \xe2\x96\xb6"), singButton(), juce::Justification::centred);

    // I tre passi e come va
    g.setColour (FxLook::edge);
    g.drawHorizontalLine (446, 20.0f, 620.0f);
    const char* steps[] { "SING writes the song for OpenUtau and opens it (first in File > Open Recent)",
                          "In OpenUtau listen, fix it if you like, and press File > Export Audio > Export Wav Files",
                          "Sol sees the new WAV and puts it on the track \"Sol Sing\", where the melody starts" };

    for (int i = 0; i < 3; ++i)
    {
        FxLook::smallText (g, juce::String (i + 1), { 20.0f, 454.0f + (float) i * 17.0f, 14.0f, 16.0f }, juce::Justification::centredLeft, FxLook::violetLight);
        FxLook::smallText (g, steps[i], { 36.0f, 454.0f + (float) i * 17.0f, 584.0f, 16.0f });
    }

    if (message.isNotEmpty())
    {
        const auto pulse = waiting ? 0.6f + 0.4f * std::sin ((float) ticks * 0.6f) : 1.0f;
        FxLook::smallText (g, message, { 20.0f, 506.0f, 600.0f, 16.0f }, juce::Justification::centredLeft,
                           (messageIsError ? FxLook::red : (waiting ? FxLook::violetLight : FxLook::text)).withMultipliedAlpha (pulse));
    }
}

juce::Rectangle<float> SolSingPanel::noteBox (int i) const
{
    const auto* chosen = melody();

    if (chosen == nullptr || ! juce::isPositiveAndBelow (i, (int) chosen->notes.size()))
        return {};

    const auto& notes = chosen->notes;
    const auto area = rollArea().toFloat().reduced (8.0f, 8.0f).withTrimmedBottom (34.0f);
    const auto total = std::max (1.0, notes.back().beat + notes.back().length);
    auto low = 127, high = 0;

    for (const auto& note : notes)
    {
        low = std::min (low, note.pitch);
        high = std::max (high, note.pitch);
    }

    const auto span = (float) std::max (6, high - low);
    const auto& note = notes[(size_t) i];
    const auto x = area.getX() + (float) (note.beat / total) * area.getWidth();
    const auto width = std::max (2.0f, (float) (note.length / total) * area.getWidth() - 2.0f);
    const auto y = area.getBottom() - 6.0f - (float) (note.pitch - low) / span * (area.getHeight() - 8.0f);
    return { x, y, width, 6.0f };
}

void SolSingPanel::paintRoll (juce::Graphics& g) const
{
    const auto area = rollArea().toFloat();
    FxLook::paintWell (g, area);
    const auto* chosen = melody();

    if (chosen == nullptr || chosen->notes.empty())
    {
        FxLook::smallText (g, "The notes of the melody and their syllables appear here", area, juce::Justification::centred);
        return;
    }

    const auto count = (int) chosen->notes.size();
    const auto rowY = area.getBottom() - 34.0f;

    for (int i = 0; i < count; ++i)
    {
        const auto box = noteBox (i);
        const auto lyric = fitted.lyrics[i];
        const auto continued = lyric == "+";
        const auto colour = overrides.count (i) > 0 ? FxLook::magenta : (continued ? FxLook::violetDark : FxLook::red);
        g.setColour (colour.withAlpha (0.3f));
        g.fillRect (box.expanded (1.5f));
        g.setColour (colour);
        g.fillRect (box);

        // Le sillabe su due righe alternate, così non si coprono
        const auto y = rowY + (i % 2 == 0 ? 4.0f : 17.0f);
        FxLook::smallText (g, lyric.isNotEmpty() ? lyric : juce::String ("a"), { box.getX() - 2.0f, y, std::max (24.0f, box.getWidth() + 30.0f), 13.0f },
                           juce::Justification::centredLeft, continued ? FxLook::violetLight : (overrides.count (i) > 0 ? FxLook::magenta : FxLook::text));
    }
}

void SolSingPanel::resized()
{
    lyricsEditor.setBounds (110, 160, 510, 54);

    for (int i = 0; i < 5; ++i)
        knobs[(size_t) i].setBounds (110 + i * 72, 364, 50, 50);
}

//==============================================================================
// Mouse

int SolSingPanel::noteAt (juce::Point<int> point) const
{
    const auto* chosen = melody();

    if (chosen == nullptr || ! rollArea().contains (point))
        return -1;

    auto best = -1;
    auto distance = 1.0e9f;

    for (int i = 0; i < (int) chosen->notes.size(); ++i)
    {
        const auto box = noteBox (i);
        const auto d = std::abs ((float) point.x - box.getCentreX());

        if ((float) point.x >= box.getX() - 4.0f && (float) point.x <= box.getRight() + 4.0f && d < distance)
        {
            best = i;
            distance = d;
        }
    }

    return best;
}

void SolSingPanel::mouseMove (const juce::MouseEvent& event)
{
    const auto point = event.getPosition();
    const auto over = singerBox().contains (point) ? 0 : (melodyBox().contains (point) ? 1 : -1);

    if (over != hoverBox)
    {
        hoverBox = over;
        repaint();
    }

    setMouseCursor (noteAt (point) >= 0 || singButton().contains (point) ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
}

void SolSingPanel::mouseDown (const juce::MouseEvent& event)
{
    const auto point = event.getPosition();

    if (tab (0).contains (point))
    {
        if (onShowSpeak != nullptr)
            onShowSpeak();

        return;
    }

    if (event.mods.isPopupMenu() && ! melodyBox().contains (point) && ! singerBox().contains (point))
    {
        showMenu();
        return;
    }

    for (int i = 0; i < SolSing::mainLanguages; ++i)
        if (languageChip (i).contains (point))
        {
            languageIndex = i;
            overrides.clear();
            updateLyrics();
            saveSettings();
            return;
        }

    if (languageChip (SolSing::mainLanguages).withWidth (120).contains (point))
        showLanguageMenu();
    else if (singerBox().contains (point))
        showSingerMenu();
    else if (melodyBox().contains (point))
        showMelodyMenu();
    else if (singButton().contains (point))
        sing();
    else if (const auto note = noteAt (point); note >= 0)
        editSyllable (note);
}

void SolSingPanel::editSyllable (int note)
{
    auto window = std::make_shared<std::unique_ptr<juce::AlertWindow>> (
        std::make_unique<juce::AlertWindow> ("Syllable", "What this note sings (+ = the word goes on, empty = back to automatic):",
                                             juce::MessageBoxIconType::NoIcon, this));
    (*window)->addTextEditor ("text", fitted.lyrics[note]);
    (*window)->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    (*window)->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    (*window)->enterModalState (true, juce::ModalCallbackFunction::create (
        [window, note, safe = juce::Component::SafePointer<SolSingPanel> (this)] (int result)
    {
        const auto text = (*window)->getTextEditorContents ("text").trim();
        (*window)->setVisible (false);
        juce::MessageManager::callAsync ([window] { window->reset(); });

        if (result != 1 || safe == nullptr)
            return;

        if (text.isEmpty())
            safe->overrides.erase (note);
        else
            safe->overrides[note] = text;

        safe->updateLyrics();
    }));
}

void SolSingPanel::showLanguageMenu()
{
    juce::PopupMenu menu;
    auto safe = juce::Component::SafePointer<SolSingPanel> (this);

    for (int i = 0; i < SolSing::languages().size(); ++i)
        menu.addItem (SolSing::languages()[i].name, true, i == languageIndex, [safe, i]
        {
            if (safe == nullptr)
                return;

            safe->languageIndex = i;
            safe->overrides.clear();
            safe->updateLyrics();
            safe->saveSettings();
        });

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withTargetScreenArea (
        localAreaToGlobal (languageChip (SolSing::mainLanguages).withWidth (120))));
}

void SolSingPanel::showSingerMenu()
{
    juce::PopupMenu menu;
    auto safe = juce::Component::SafePointer<SolSingPanel> (this);
    const auto installed = SolSing::singers (SolSing::singersFolder());

    for (const auto& singer : installed)
        menu.addItem (singer.name, true, singer.id == singerId, [safe, id = singer.id]
        {
            if (safe != nullptr)
            {
                safe->singerId = id;
                safe->saveSettings();
                safe->repaint();
            }
        });

    if (installed.isEmpty())
        menu.addItem ("No DiffSinger voice in OpenUtau yet", false, false, nullptr);

    menu.addSeparator();
    menu.addItem ("Open the voices folder (drop new DiffSinger voices in OpenUtau)", [] { SolSing::singersFolder().startAsProcess(); });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withTargetScreenArea (localAreaToGlobal (singerBox())));
}

void SolSingPanel::showMelodyMenu()
{
    refreshMelodies();
    juce::PopupMenu menu;
    auto safe = juce::Component::SafePointer<SolSingPanel> (this);

    for (const auto& each : melodies)
        menu.addItem (each.name + "   (" + barOf (each.startBeat) + dot + juce::String ((int) each.notes.size()) + " notes)", true, each.name == melodyName,
                      [safe, name = each.name]
        {
            if (safe != nullptr)
            {
                safe->melodyName = name;
                safe->overrides.clear();
                safe->updateLyrics();
                safe->saveSettings();
            }
        });

    if (melodies.empty())
        menu.addItem ("No MIDI clip with notes: write the melody in the piano roll first", false, false, nullptr);

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withTargetScreenArea (localAreaToGlobal (melodyBox())));
}

void SolSingPanel::showMenu()
{
    juce::PopupMenu menu;
    auto safe = juce::Component::SafePointer<SolSingPanel> (this);
    menu.addItem (juce::String::fromUTF8 ("SING \xe2\x96\xb6"), [safe] { if (safe != nullptr) safe->sing(); });
    menu.addItem ("Open OpenUtau", [] { SolSing::openOpenUtau(); });
    menu.addItem ("Take a WAV from OpenUtau myself...", [safe] { if (safe != nullptr) safe->takeWav(); });
    menu.addItem ("Show the last song file", song.existsAsFile(), false, [file = song] { file.revealToUser(); });
    menu.addItem ("Open the songs folder", [] { SolSing::songsFolder().createDirectory(); SolSing::songsFolder().startAsProcess(); });
    menu.addSeparator();
    menu.addItem ("All syllables back to automatic", ! overrides.empty(), false, [safe]
    {
        if (safe != nullptr)
        {
            safe->overrides.clear();
            safe->updateLyrics();
        }
    });
    menu.addItem ("Look for melodies again", [safe] { if (safe != nullptr) safe->refreshMelodies(); });
    menu.addItem ("Stop waiting for the WAV", waiting, false, [safe]
    {
        if (safe != nullptr)
        {
            safe->waiting = false;
            safe->message.clear();
            safe->repaint();
        }
    });
    menu.showMenuAsync (juce::PopupMenu::Options());
}

//==============================================================================
// SING

void SolSingPanel::sing()
{
    refreshMelodies();
    const auto* chosen = melody();
    messageIsError = true;

    if (chosen == nullptr || chosen->notes.empty())
    {
        message = "Choose a melody: a MIDI clip with notes (write it in the piano roll)";
        repaint();
        return;
    }

    if (! SolSing::launcher().existsAsFile() || SolSing::singers (SolSing::singersFolder()).isEmpty())
    {
        message = "OpenUtau or its voice is missing in " + SolSing::openUtauFolder().getFullPathName();
        repaint();
        return;
    }

    const auto folder = SolSing::songsFolder();
    const auto clipName = chosen->name.fromLastOccurrenceOf (juce::String::fromUTF8 ("\xe2\x80\xba"), false, false).trim();
    song = folder.getNonexistentChildFile (juce::File::createLegalFileName ("Sol Sing " + (clipName.isNotEmpty() ? clipName : juce::String ("melody"))), ".ustx", false);
    const auto text = SolSing::ustx (song.getFileNameWithoutExtension(), *chosen, fitted.lyrics, language(), singerId, voice);

    if (! folder.createDirectory().wasOk() || ! song.replaceWithText (text))
    {
        message = "I can't write the song in " + folder.getFullPathName();
        repaint();
        return;
    }

    SolSing::addToRecent (SolSing::prefsFile(), song);
    const auto running = SolSing::isOpenUtauRunning();

    if (! running)
        SolSing::openOpenUtau();

    sungMelody = *chosen;
    expected = SolSing::exportedWav (song);
    pressed = juce::Time::getCurrentTime();
    lastSize = -1;
    waiting = true;
    messageIsError = false;
    message = (running ? juce::String ("OpenUtau is open: File > Open Recent > \"") + song.getFileName() + "\""
                       : juce::String ("OpenUtau is opening: File > Open Recent > \"") + song.getFileName() + "\"")
            + juce::String::fromUTF8 (" \xe2\x80\x94 waiting for the WAV...");
    repaint();
}

void SolSingPanel::takeWav()
{
    chooser = std::make_unique<juce::FileChooser> ("A WAV made by OpenUtau", SolSing::songsFolder().getChildFile ("Export"), "*.wav");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [safe = juce::Component::SafePointer<SolSingPanel> (this)] (const juce::FileChooser& fileChooser)
    {
        if (safe == nullptr || ! fileChooser.getResult().existsAsFile())
            return;

        const auto* chosen = safe->waiting ? &safe->sungMelody : safe->melody();

        if (chosen != nullptr && safe->onSung != nullptr)
        {
            safe->onSung (fileChooser.getResult(), *chosen);
            safe->waiting = false;
            safe->message = "On the track \"Sol Sing\": " + fileChooser.getResult().getFileName();
            safe->repaint();
        }
    });
}

void SolSingPanel::timerCallback()
{
    ++ticks;

    if (! waiting)
        return;

    repaint (0, 500, getWidth(), 28);

    // Ogni mezzo secondo: il WAV c'è, è più nuovo del SING e non cresce più (OpenUtau ha finito di scriverlo)
    if (ticks % 5 != 0 || ! expected.existsAsFile() || expected.getLastModificationTime() < pressed - juce::RelativeTime::seconds (1.0))
        return;

    const auto size = expected.getSize();

    if (size != lastSize || size < 100)
    {
        lastSize = size;
        return;
    }

    waiting = false;

    if (onSung != nullptr)
        onSung (expected, sungMelody);

    message = "On the track \"Sol Sing\" at " + barOf (sungMelody.startBeat) + ". Change something and press SING again for another take";
    repaint();
}
