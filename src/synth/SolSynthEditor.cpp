#include "SolSynthEditor.h"
#include "SynthLibrary.h"
#include "SolSynthProcessor.h"
#include "../SolColours.h"
#include "../SynthPresets.h"

namespace
{
    constexpr float motionRange = 0.7f; // Motion al massimo: LFO 1 muove il filtro del 70 %

    void styleChip (juce::TextButton& button, juce::Colour on)
    {
        button.setWantsKeyboardFocus (false);
        button.setColour (juce::TextButton::buttonColourId, SolColours::raised);
        button.setColour (juce::TextButton::buttonOnColourId, on);
        button.setColour (juce::TextButton::textColourOffId, SolColours::textDim);
        button.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    }

    void styleBigSlider (juce::Slider& slider, juce::Label& label, const juce::String& name)
    {
        slider.setTextBoxStyle (juce::Slider::TextBoxBelow, true, 76, 18);
        slider.setWantsKeyboardFocus (false);
        label.setText (name, juce::dontSendNotification);
        label.setJustificationType (juce::Justification::centred);
        label.setFont (juce::FontOptions (12.0f));
        label.setColour (juce::Label::textColourId, SolColours::textDim);
        label.setInterceptsMouseClicks (false, false);
    }
}

SolSynthEditor::SolSynthEditor (SolSynthProcessor& synthProcessor)
    : AudioProcessorEditor (synthProcessor), synth (synthProcessor)
{
    titleLabel.setText ("SOL SYNTH", juce::dontSendNotification);
    titleLabel.setFont (juce::FontOptions (16.0f, juce::Font::bold).withKerningFactor (0.3f));
    titleLabel.setColour (juce::Label::textColourId, juce::Colours::white);
    titleLabel.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (titleLabel);

    // Il suono: ◀ ▶ fra quelli di fabbrica, il nome apre il menu di tutti
    for (auto* button : { &previousButton, &nextButton, &nameButton })
    {
        styleChip (*button, SolColours::accentDark);
        addAndMakeVisible (*button);
    }

    previousButton.setTooltip ("The sound before");
    nextButton.setTooltip ("The next sound");
    nameButton.setTooltip ("All the sounds: Sol Synth's, by category, and yours");
    nameButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff0b0c0f));
    nameButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xffff9a9e));
    previousButton.onClick = [this] { stepPreset (-1); };
    nextButton.onClick = [this] { stepPreset (1); };
    nameButton.onClick = [this] { showSoundMenu(); };

    // L'onda di OSC 1
    const juce::StringArray waves { "SIN", "TRI", "SAW", "SQR", "WT" };

    for (int i = 0; i < waves.size(); ++i)
    {
        auto button = std::make_unique<juce::TextButton> (waves[i]);
        styleChip (*button, SolColours::accentDark);
        button->setTooltip ("The wave of OSC 1 (everything else is in ENGINE)");
        button->onClick = [this, i] { SynthLook::setParameter (synth, "waveform", (float) i); refreshWaves(); };
        addAndMakeVisible (*button);
        waveButtons.push_back (std::move (button));
    }

    // Le categorie: un clic, un suono nuovo di quella categoria
    for (const auto& category : SynthDesign::categories())
    {
        auto button = std::make_unique<juce::TextButton> (category.toUpperCase());
        styleChip (*button, category == "Lab" ? SolColours::magenta.darker (0.4f) : SolColours::violetDark);
        button->setTooltip (category == "Lab" ? juce::String ("A new strange sound from the lab: crooked tunings, tape, folding, bits, chaos")
                                              : "A new " + category.toLowerCase() + ": GENERATE makes one of this category");
        button->onClick = [this, category] { generate (category); };
        addAndMakeVisible (*button);
        categoryButtons.push_back (std::move (button));
    }

    generateButton.setTooltip ("A brand-new sound of the chosen category");
    generateButton.onClick = [this] { generate (chosenCategory); };
    mutateButton.setTooltip ("Changes the sound you have a little, in a new direction (how much: Amount)");
    mutateButton.onClick = [this] { mutate(); };
    addAndMakeVisible (generateButton);
    addAndMakeVisible (mutateButton);

    amountSlider.setRange (0.05, 1.0, 0.01);
    amountSlider.setValue (0.4, juce::dontSendNotification);
    amountSlider.textFromValueFunction = [] (double value) { return "Amount " + juce::String (juce::roundToInt (value * 100.0)) + " %"; };
    amountSlider.setTooltip ("How much MUTATE changes the sound: 10 % a touch, 100 % almost a new sound");
    amountSlider.setColour (juce::Slider::trackColourId, SolColours::accentDark);
    amountSlider.setWantsKeyboardFocus (false);
    amountSlider.updateText();
    addAndMakeVisible (amountSlider);

    scope = std::make_unique<SynthLook::Scope> (synth);
    addAndMakeVisible (*scope);

    // Le manopole grandi. Girando Cutoff o Reso con il filtro spento, il filtro si accende (LP 24)
    const std::array<std::pair<const char*, const char*>, 5> big { { { "cutoff", "Cutoff" }, { "resonance", "Reso" }, { "attack", "Attack" },
                                                                      { "release", "Release" }, { "drive", "Drive" } } };

    for (const auto& [id, name] : big)
    {
        knobs.push_back (std::make_unique<SynthLook::ParamKnob> (synth, id, name, true));
        addAndMakeVisible (*knobs.back());
    }

    for (size_t i = 0; i < 2; ++i)
        knobs[i]->getSlider().onDragStart = [this]
        {
            if (SynthLook::parameter (synth, "filterType") < 0.5f)
                SynthLook::setParameter (synth, "filterType", 1.0f);
        };

    // Fat: le copie dell'Unison e quanto sono stonate, in una manopola
    fatSlider.setRange (0.0, 1.0);
    styleBigSlider (fatSlider, fatLabel, "Fat");
    fatSlider.setTooltip ("Fat: more copies of the sound, a little out of tune and open to the sides (the supersaw)");
    fatSlider.textFromValueFunction = [] (double value)
    {
        const auto copies = 1 + juce::roundToInt (value * (SolSynthVoice::maxUnison - 1));
        return copies <= 1 ? juce::String ("off") : juce::String (copies) + " voices";
    };
    fatSlider.onValueChange = [this]
    {
        if (updating)
            return;

        const auto value = (float) fatSlider.getValue();
        SynthLook::setParameter (synth, "unison", (float) (1 + juce::roundToInt (value * (SolSynthVoice::maxUnison - 1))));
        SynthLook::setParameter (synth, "detune", 0.1f + 0.4f * value);
    };

    // Motion: il suono respira da solo (LFO 1 sul filtro, a tempo del brano)
    motionSlider.setRange (0.0, 1.0);
    styleBigSlider (motionSlider, motionLabel, "Motion");
    motionSlider.setTooltip ("Motion: the sound moves by itself, in time with the song (LFO 1 on the filter; all of it in ENGINE, MOD)");
    motionSlider.setColour (juce::Slider::rotarySliderFillColourId, SolColours::violet);
    motionSlider.textFromValueFunction = [] (double value) { return value < 0.005 ? juce::String ("still") : juce::String (juce::roundToInt (value * 100.0)) + " %"; };
    motionSlider.onValueChange = [this] { if (! updating) setMotion ((float) motionSlider.getValue()); };

    for (auto* slider : { &fatSlider, &motionSlider })
        addAndMakeVisible (*slider);

    for (auto* label : { &fatLabel, &motionLabel })
        addAndMakeVisible (*label);

    keyboard = std::make_unique<SynthLook::Keyboard> (synth.keyboard);
    addAndMakeVisible (*keyboard);

    savePresetButton.setWantsKeyboardFocus (false);
    savePresetButton.setTooltip ("Save this sound as a preset: you find it in Load preset, in the menu of the name (Mine) and in the Library, under Instruments");
    savePresetButton.onClick = [this]
    {
        const juce::Component::SafePointer<SolSynthEditor> safeThis (this); // fuori dalla cattura: Visual Studio non capisce "this" dentro una lambda in una lambda
        SynthPresets::saveWithDialog (*this, SynthPresets::defaultFolder(), [this] { return synth.parameters.copyState().createXml(); },
                                      [safeThis] (const juce::String& name)
                                      {
                                          if (safeThis != nullptr)
                                          {
                                              safeThis->synth.parameters.state.setProperty ("presetName", name, nullptr);
                                              safeThis->refreshHeader();
                                          }
                                      });
    };
    addAndMakeVisible (savePresetButton);

    loadPresetButton.setWantsKeyboardFocus (false);
    loadPresetButton.setTooltip ("Your sounds, saved with Save preset: one click and the sound is on the synth");
    loadPresetButton.onClick = [this]
    {
        SynthPresets::showLoadMenu (loadPresetButton, SynthPresets::defaultFolder(), SynthDesign::nameOf (synth), fileChooser,
                                    [this] (const juce::File& file) { loadPresetFile (file); },
                                    [this] (const juce::String& oldName, const juce::String& newName)
                                    {
                                        if (SynthDesign::nameOf (synth) == oldName)
                                            synth.parameters.state.setProperty ("presetName", newName, nullptr);

                                        refreshHeader();
                                    });
    };
    addAndMakeVisible (loadPresetButton);

    engineButton.setTooltip ("Sol Synth ENGINE: the whole sound, module by module");
    engineButton.setWantsKeyboardFocus (false);
    engineButton.onClick = [this] { openEngine(); };
    addAndMakeVisible (engineButton);

    if (SynthDesign::categories().contains (SynthDesign::categoryOf (synth)))
        chosenCategory = SynthDesign::categoryOf (synth);

    timerCallback(); // Fat, Motion e il nome come sono adesso
    fatSlider.updateText();
    motionSlider.updateText();
    setSize (800, 330);
    startTimerHz (30);
}

SolSynthEditor::~SolSynthEditor()
{
    engineWindow.reset();
    synth.keyboard.allNotesOff (0);
}

void SolSynthEditor::openEngine()
{
    if (engineWindow == nullptr)
    {
        engineWindow = std::make_unique<SynthEngineWindow> (synth, *this);
        engineWindow->onCloseRequested = [this] { engineWindow.reset(); };

        // Un suono scelto nel cassetto LIBRARY: come dal menu del nome
        engineWindow->getView().onFactoryChosen = [this] (const SynthDesign::Preset& preset) { useSound (preset.values, preset.name, preset.category); };
        engineWindow->getView().onMineChosen = [this] (const juce::File& mine)
        {
            if (SynthLibrary::loadMine (synth, mine))
                refreshHeader();
        };
    }

    engineWindow->toFront (true);
}

//==============================================================================
// I suoni

void SolSynthEditor::useSound (const SynthDesign::Patch& patch, const juce::String& name, const juce::String& category)
{
    SynthDesign::apply (synth, patch, name, category);

    if (SynthDesign::categories().contains (category))
        chosenCategory = category;

    // Un suono scelto a mano: nessuno degli ultimi suoni è acceso (GENERATE e MUTATE riaccendono il loro)
    for (auto& button : historyButtons)
        button->setToggleState (false, juce::dontSendNotification);

    refreshHeader();
}

void SolSynthEditor::generate (const juce::String& category)
{
    // La prima volta si ricorda anche il suono da cui sei partito
    if (history.empty())
        history.push_back ({ SynthDesign::current (synth), SynthDesign::nameOf (synth), SynthDesign::categoryOf (synth) });

    juce::String name;
    const auto patch = SynthDesign::generate (category, random, name);
    useSound (patch, name, category);
    history.push_back ({ SynthDesign::current (synth), name, category });
    refreshHistory();
}

void SolSynthEditor::mutate()
{
    if (history.empty())
        history.push_back ({ SynthDesign::current (synth), SynthDesign::nameOf (synth), SynthDesign::categoryOf (synth) });

    const auto name = SynthDesign::nameOf (synth).isNotEmpty() ? SynthDesign::nameOf (synth) : juce::String ("Mutated");
    useSound (SynthDesign::mutate (SynthDesign::current (synth), (float) amountSlider.getValue(), random), name, SynthDesign::categoryOf (synth));
    history.push_back ({ SynthDesign::current (synth), name, SynthDesign::categoryOf (synth) });
    refreshHistory();
}

// Gli ultimi suoni: pulsantini sul display (al massimo 8; il primo è quello da cui sei partito)
void SolSynthEditor::refreshHistory()
{
    while (history.size() > 8)
        history.erase (history.begin());

    historyIndex = (int) history.size() - 1;
    historyButtons.clear();

    for (size_t i = 0; i < history.size(); ++i)
    {
        auto button = std::make_unique<juce::TextButton> (juce::String ((int) i + 1));
        styleChip (*button, SolColours::violetDark);
        button->setColour (juce::TextButton::buttonColourId, juce::Colour (0xff0b0c0f));
        button->setTooltip (i == 0 ? "The sound you started from: " + history[i].name : "Back to " + history[i].name);
        button->onClick = [this, i]
        {
            if (i < history.size())
            {
                historyIndex = (int) i;
                SynthDesign::apply (synth, history[i].patch, history[i].name, history[i].category);
                refreshHeader();

                for (size_t k = 0; k < historyButtons.size(); ++k)
                    historyButtons[k]->setToggleState ((int) k == historyIndex, juce::dontSendNotification);
            }
        };
        button->setToggleState ((int) i == historyIndex, juce::dontSendNotification);
        addAndMakeVisible (*button);
        historyButtons.push_back (std::move (button));
    }

    resized();
}

void SolSynthEditor::stepPreset (int direction)
{
    const auto& presets = SynthDesign::factory();
    const auto name = SynthDesign::nameOf (synth);
    auto index = -1;

    for (size_t i = 0; i < presets.size(); ++i)
        if (presets[i].name == name)
            index = (int) i;

    index = index < 0 ? (direction > 0 ? 0 : (int) presets.size() - 1) : (index + direction + (int) presets.size()) % (int) presets.size();
    const auto& preset = presets[(size_t) index];
    useSound (preset.values, preset.name, preset.category);
}

void SolSynthEditor::showSoundMenu()
{
    juce::PopupMenu menu;
    auto safeThis = juce::Component::SafePointer<SolSynthEditor> (this);
    const auto currentName = SynthDesign::nameOf (synth);

    const auto addSound = [safeThis, &currentName] (juce::PopupMenu& to, const SynthDesign::Preset& preset)
    {
        to.addItem (preset.name, true, preset.name == currentName, [safeThis, &preset]
        {
            if (safeThis != nullptr)
                safeThis->useSound (preset.values, preset.name, preset.category);
        });
    };

    // Categoria per categoria, e dentro ognuna i suoni raggruppati per stile (con il titoletto)
    for (const auto& category : SynthDesign::categories())
    {
        juce::PopupMenu ofCategory;

        for (const auto& style : SynthDesign::styles())
        {
            auto first = true;

            for (const auto& preset : SynthDesign::factory())
                if (preset.category == category && preset.style == style)
                {
                    if (first)
                        ofCategory.addSectionHeader (style.toUpperCase());

                    first = false;
                    addSound (ofCategory, preset);
                }
        }

        menu.addSubMenu (category, ofCategory, true, nullptr, category == SynthDesign::categoryOf (synth));
    }

    // By style: uno stile con tutte le sue categorie
    juce::PopupMenu byStyle;
    juce::String currentStyle;

    for (const auto& preset : SynthDesign::factory())
        if (preset.name == currentName)
            currentStyle = preset.style;

    for (const auto& style : SynthDesign::styles())
    {
        juce::PopupMenu ofStyle;

        for (const auto& category : SynthDesign::categories())
        {
            auto first = true;

            for (const auto& preset : SynthDesign::factory())
                if (preset.category == category && preset.style == style)
                {
                    if (first)
                        ofStyle.addSectionHeader (category.toUpperCase());

                    first = false;
                    addSound (ofStyle, preset);
                }
        }

        byStyle.addSubMenu (style, ofStyle, true, nullptr, style == currentStyle);
    }

    menu.addSeparator();
    menu.addSubMenu ("By style", byStyle);

    // I tuoi, salvati con Save preset
    juce::PopupMenu mine;

    for (const auto& file : SynthPresets::list (SynthPresets::defaultFolder()))
        mine.addItem (file.getFileNameWithoutExtension(), [safeThis, file] { if (safeThis != nullptr) safeThis->loadPresetFile (file); });

    if (mine.getNumItems() == 0)
        mine.addItem ("None yet: make one and press Save preset", false, false, nullptr);

    menu.addSeparator();
    menu.addSubMenu ("Mine", mine);
    menu.addSeparator();
    menu.addItem ("Back to a plain Sol Synth", [safeThis] { if (safeThis != nullptr) safeThis->useSound ({}, {}, {}); });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&nameButton));
}

// Un tuo suono sul synth, con il suo nome
void SolSynthEditor::loadPresetFile (const juce::File& file)
{
    if (SynthLibrary::loadMine (synth, file))
    {
        refreshHeader();
        return;
    }

    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::WarningIcon)
                                      .withTitle ("Preset not loaded")
                                      .withMessage ("\"" + file.getFileName() + "\" is not a Sol Synth preset.")
                                      .withButton ("OK", 0)
                                      .withAssociatedComponent (this),
                                  nullptr);
}

//==============================================================================
// Motion: LFO 1 sul filtro. Se LFO 1 è spento lo prepara (seno, a tempo, una battuta); se già suona ne cambia l'Amount

void SolSynthEditor::setMotion (float amount)
{
    if (amount < 0.005f)
    {
        SynthLook::setParameter (synth, "lfo1On", 0.0f);
        return;
    }

    if (SynthLook::parameter (synth, "lfo1On") < 0.5f)
    {
        SynthLook::setParameter (synth, "lfo1Shape", 0.0f);
        SynthLook::setParameter (synth, "lfo1Sync", 1.0f);
        SynthLook::setParameter (synth, "lfo1Retrig", 0.0f);
        SynthLook::setParameter (synth, "lfo1Division", 1.0f);
        SynthLook::setParameter (synth, "lfo1Target", 2.0f);
        SynthLook::setParameter (synth, "lfo1On", 1.0f);

        if (SynthLook::parameter (synth, "filterType") < 0.5f)
        {
            SynthLook::setParameter (synth, "filterType", 1.0f);
            SynthLook::setParameter (synth, "cutoff", 1500.0f);
        }
    }

    SynthLook::setParameter (synth, "lfo1Amount", amount * motionRange);
}

//==============================================================================

void SolSynthEditor::refreshWaves()
{
    const auto wave = juce::roundToInt (SynthLook::parameter (synth, "waveform"));

    for (size_t i = 0; i < waveButtons.size(); ++i)
        waveButtons[i]->setToggleState ((int) i == wave, juce::dontSendNotification);
}

void SolSynthEditor::refreshHeader()
{
    const auto name = SynthDesign::nameOf (synth);
    const auto text = (name.isNotEmpty() ? name : juce::String ("Sol Synth")) + juce::String::fromUTF8 ("  \xe2\x96\xbe");

    if (nameButton.getButtonText() != text)
        nameButton.setButtonText (text);

    for (size_t i = 0; i < categoryButtons.size(); ++i)
        categoryButtons[i]->setToggleState (SynthDesign::categories()[(int) i] == chosenCategory, juce::dontSendNotification);

    refreshWaves();
}

void SolSynthEditor::timerCallback()
{
    engineButton.tick();
    refreshHeader();

    const juce::ScopedValueSetter<bool> quiet (updating, true);

    // Fat segue l'Unison, Motion l'LFO 1 sul filtro (anche cambiati in ENGINE o dall'automazione)
    const auto fat = (SynthLook::parameter (synth, "unison") - 1.0f) / (float) (SolSynthVoice::maxUnison - 1);

    if (! fatSlider.isMouseButtonDown() && std::abs (fat - (float) fatSlider.getValue()) > 0.08f)
        fatSlider.setValue (fat, juce::dontSendNotification);

    const auto motionOn = SynthLook::parameter (synth, "lfo1On") >= 0.5f && juce::roundToInt (SynthLook::parameter (synth, "lfo1Target")) == 2;
    const auto motion = motionOn ? juce::jlimit (0.0f, 1.0f, std::abs (SynthLook::parameter (synth, "lfo1Amount")) / motionRange) : 0.0f;

    if (! motionSlider.isMouseButtonDown() && std::abs (motion - (float) motionSlider.getValue()) > 0.01f)
        motionSlider.setValue (motion, juce::dontSendNotification);
}

void SolSynthEditor::paint (juce::Graphics& g)
{
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff12080a), 0.0f, 0.0f, SolColours::panel, 0.0f, 120.0f, false));
    g.fillAll();

    const auto title = titleLabel.getBounds().toFloat();
    g.setColour (SolColours::accent);
    g.fillRect (title.getX(), title.getBottom() - 2.0f, title.getWidth() * 0.8f, 1.5f);

    if (! knobPanel.isEmpty())
    {
        const auto panel = knobPanel.toFloat();
        const auto shape = SynthLook::chamfered (panel, 12.0f);
        g.setGradientFill (juce::ColourGradient (SolColours::raised, 0.0f, panel.getY(), SolColours::panel, 0.0f, panel.getBottom(), false));
        g.fillPath (shape);
        g.setColour (SolColours::accent.withAlpha (0.45f));
        g.strokePath (shape, juce::PathStrokeType (1.0f));
        g.setColour (SolColours::accent.withAlpha (0.3f));
        g.fillRect (panel.getX() + 12.0f, panel.getY(), panel.getWidth() - 12.0f, 4.0f);
        g.setColour (SolColours::accentLight);
        g.fillRect (panel.getX() + 12.0f, panel.getY(), panel.getWidth() - 12.0f, 2.0f);
    }
}

void SolSynthEditor::resized()
{
    auto area = getLocalBounds().reduced (10, 8);

    // La prima riga: il nome, il suono, l'onda, Load preset, Save preset, ENGINE
    auto header = area.removeFromTop (28);
    titleLabel.setBounds (header.removeFromLeft (108));
    header.removeFromLeft (4);
    previousButton.setBounds (header.removeFromLeft (26).reduced (1, 3));
    nameButton.setBounds (header.removeFromLeft (132).reduced (1, 3));
    nextButton.setBounds (header.removeFromLeft (26).reduced (1, 3));
    engineButton.setBounds (header.removeFromRight (100));
    header.removeFromRight (4);
    savePresetButton.setBounds (header.removeFromRight (84).reduced (0, 2));
    header.removeFromRight (4);
    loadPresetButton.setBounds (header.removeFromRight (90).reduced (0, 2));
    header.removeFromRight (4);
    header.removeFromLeft (8);

    const auto waveWidth = std::min (40, header.getWidth() / (int) waveButtons.size());

    for (auto& button : waveButtons)
        button->setBounds (header.removeFromLeft (waveWidth).reduced (1, 3));

    area.removeFromTop (4);

    // La seconda: le categorie, GENERATE, MUTATE, Amount
    auto toolbar = area.removeFromTop (28);

    for (auto& button : categoryButtons)
        button->setBounds (toolbar.removeFromLeft (48).reduced (1, 3));

    toolbar.removeFromLeft (8);
    generateButton.setBounds (toolbar.removeFromLeft (104));
    toolbar.removeFromLeft (4);
    mutateButton.setBounds (toolbar.removeFromLeft (90));
    toolbar.removeFromLeft (6);
    amountSlider.setBounds (toolbar.reduced (0, 4));
    area.removeFromTop (8);

    keyboard->setBounds (area.removeFromBottom (44));
    keyboard->setKeyWidth (std::max (12.0f, (float) area.getWidth() / 36.0f));
    area.removeFromBottom (8);

    // Il display con gli ultimi suoni in basso a destra
    const auto display = area.removeFromLeft (std::min (280, area.getWidth() / 3));
    scope->setBounds (display);
    auto row = display.reduced (6).removeFromBottom (18);

    for (auto it = historyButtons.rbegin(); it != historyButtons.rend(); ++it)
    {
        (*it)->setBounds (row.removeFromRight (20));
        row.removeFromRight (3);
        (*it)->toFront (false);
    }

    area.removeFromLeft (10);
    knobPanel = area;

    // Le sette manopole: Cutoff, Reso, Attack, Release, Fat, Motion, Drive
    auto knobRow = area.reduced (6, 6).withTrimmedTop (4);
    const auto width = std::min (84, knobRow.getWidth() / 7);
    knobRow = knobRow.withSizeKeepingCentre (width * 7, knobRow.getHeight());

    auto place = [&] (juce::Slider& slider, juce::Label& label)
    {
        auto column = knobRow.removeFromLeft (width);
        label.setBounds (column.removeFromBottom (16));
        slider.setBounds (column);
    };

    for (size_t i = 0; i < knobs.size(); ++i)
    {
        if (i == 4)
        {
            place (fatSlider, fatLabel);
            place (motionSlider, motionLabel);
        }

        knobs[i]->setBounds (knobRow.removeFromLeft (width));
    }
}
