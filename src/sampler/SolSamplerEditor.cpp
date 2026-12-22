#include "SolSamplerEditor.h"
#include "../FileDialogs.h"
#include "SolSamplerProcessor.h"
#include "../LibraryPanel.h"
#include "../SolColours.h"
#include "../SynthPresets.h"
#include "../TrackerGrid.h"
#include "../WaveformDrawing.h"

namespace
{
    constexpr auto audioWildcard = "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3";
    constexpr float minimumGap = 0.001f; // tra due segni, una frazione del campione
    constexpr int slicesMode = 2;         // il terzo modo, Fette
    constexpr auto presetNameProperty = "presetName"; // il preset che suona, per la spunta in Load preset

    float valueOf (juce::AudioProcessorValueTreeState& parameters, const char* id)
    {
        return parameters.getRawParameterValue (id)->load();
    }
}

//==============================================================================
// La forma d'onda con i segni da trascinare. Si ingrandisce (−, +, Tutto, oppure Ctrl + rotellina
// sul punto del mouse) per lavorare su pezzettini; sotto, una barretta mostra quale parte si vede.

class SolSamplerEditor::WaveformView final : public juce::Component,
                                             public juce::DragAndDropTarget,
                                             public juce::SettableTooltipClient
{
public:
    explicit WaveformView (SolSamplerEditor& ownerEditor) : owner (ownerEditor)
    {
        shownPositions.fill (-1.0f); // nessuna nota che suona

        zoomOutButton.setTooltip ("Zoom out (also Ctrl + mouse wheel)");
        zoomInButton.setTooltip ("Zoom in (also Ctrl + mouse wheel on the spot you care about)");
        zoomAllButton.setTooltip ("Show the whole sample");
        zoomOutButton.onClick = [this] { zoom (1.0 / 2.0, (float) getWidth() * 0.5f); };
        zoomInButton.onClick  = [this] { zoom (2.0, (float) getWidth() * 0.5f); };
        zoomAllButton.onClick = [this] { showAll(); };

        for (auto* button : { &zoomOutButton, &zoomInButton, &zoomAllButton })
        {
            button->setWantsKeyboardFocus (false);
            addChildComponent (*button);
            button->setVisible (owner.sampler.getSample() != nullptr);
        }
    }

    void refresh()
    {
        const auto positions = owner.sampler.getVoicePositions();
        const auto sample = owner.sampler.getSample();
        const auto slices = owner.sampler.getSlices();

        if (sample.get() != shownSample) // un campione nuovo si vede tutto
        {
            viewStart = 0.0;
            viewLength = 1.0;

            for (auto* button : { &zoomOutButton, &zoomInButton, &zoomAllButton })
                button->setVisible (sample != nullptr);
        }

        if (positions != shownPositions || sample.get() != shownSample || markersChanged() || slices != shownSlices)
        {
            shownPositions = positions;
            shownSample = sample.get();
            shownSlices = slices;
            repaint();
        }
    }

    bool inSlicesMode() const { return juce::roundToInt (valueOf (owner.sampler.parameters, "mode")) == slicesMode; }

    void resized() override
    {
        auto corner = getLocalBounds().withTrimmedBottom (stripHeight).reduced (3).removeFromTop (18);
        zoomAllButton.setBounds (corner.removeFromRight (40));
        zoomInButton.setBounds (corner.removeFromRight (22));
        zoomOutButton.setBounds (corner.removeFromRight (22));
    }

    void paint (juce::Graphics& g) override
    {
        const auto area = getLocalBounds().withTrimmedBottom (stripHeight).toFloat();
        g.setColour (SolColours::window);
        g.fillRect (area);
        g.setColour (dropping ? SolColours::accent : SolColours::outline);
        g.drawRect (area, dropping ? 2.0f : 1.0f);

        const auto sample = owner.sampler.getSample();

        if (sample == nullptr)
        {
            g.setColour (owner.sampler.isSampleMissing() ? SolColours::accentLight : SolColours::textDim);
            g.setFont (juce::FontOptions (13.0f));
            g.drawFittedText (owner.sampler.isSampleMissing()
                                  ? juce::String ("Sample not found:\n") + owner.sampler.getSampleFile().getFullPathName()
                                  : juce::String ("Drag a sample here from the Library\n(or use Change...)"),
                              area.toNearestInt().reduced (12), juce::Justification::centred, 3);
            return;
        }

        auto& parameters = owner.sampler.parameters;
        const auto slicing = inSlicesMode();
        const auto start = slicing ? 0.0f : valueOf (parameters, "start"), end = slicing ? 1.0f : valueOf (parameters, "end");
        const auto loopOn = ! slicing && valueOf (parameters, "loop") >= 0.5f;
        const auto loopStart = juce::jlimit (start, end, valueOf (parameters, "loopStart"));
        const auto loopEnd = juce::jlimit (loopStart, end, valueOf (parameters, "loopEnd"));

        WaveformDrawing::paintStrip (g, getLocalBounds().removeFromBottom (stripHeight), viewStart, viewLength);

        juce::Graphics::ScopedSaveState clip (g);
        g.reduceClipRegion (area.toNearestInt());

        if (loopOn)
        {
            g.setColour (SolColours::accent.withAlpha (0.12f));
            g.fillRect (juce::Rectangle<float>::leftTopRightBottom (xFor (loopStart), area.getY(), xFor (loopEnd), area.getBottom()));
        }

        WaveformDrawing::paintWave (g, *sample, area, viewStart, viewLength, start, end);

        if (slicing)
        {
            shownSlices = owner.sampler.getSlices();
            paintSlices (g, area);
            return;
        }

        // Il giro: due linee rosse tratteggiate
        if (loopOn)
        {
            g.setColour (SolColours::accentLight);
            const float dashes[] = { 4.0f, 3.0f };

            for (auto value : { loopStart, loopEnd })
                g.drawDashedLine ({ xFor (value), area.getY(), xFor (value), area.getBottom() }, dashes, 2, 1.5f);

            g.setFont (juce::FontOptions (11.0f));
            g.drawText ("Loop", juce::Rectangle<float> (xFor (loopStart) + 4.0f, area.getBottom() - 16.0f, 40.0f, 14.0f),
                        juce::Justification::centredLeft);
        }

        // Inizio e Fine: linee chiare con l'etichetta
        g.setFont (juce::FontOptions (11.0f, juce::Font::bold));

        for (auto [value, text, atTop] : { std::tuple { start, "Start", true }, std::tuple { end, "End", false } })
        {
            const auto x = xFor (value);
            g.setColour (SolColours::text);
            g.fillRect (x - 1.0f, area.getY(), 2.0f, area.getHeight());

            const auto labelWidth = atTop ? 38.0f : 28.0f;
            const auto labelX = atTop ? x : x - labelWidth;
            const juce::Rectangle<float> label (labelX, atTop ? area.getY() : area.getBottom() - 14.0f, labelWidth, 14.0f);
            g.fillRect (label);
            g.setColour (SolColours::window);
            g.drawText (text, label, juce::Justification::centred);
        }

        // Le note che suonano
        g.setColour (SolColours::playhead);

        for (auto position : shownPositions)
            if (position >= 0.0f)
                g.fillRect (xFor (position) - 0.5f, area.getY(), 1.0f, area.getHeight());
    }

    void mouseMove (const juce::MouseEvent& event) override
    {
        const auto onMarker = event.position.y < waveBottom()
                              && (inSlicesMode() ? sliceLineAt (event.position.x) > 0 : markerAt (event.position.x) != nullptr);
        setMouseCursor (onMarker ? juce::MouseCursor::LeftRightResizeCursor
                                 : isZoomed() ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
    }

    // Fette: doppio clic su una linea la toglie, altrove ne aggiunge una
    void mouseDoubleClick (const juce::MouseEvent& event) override
    {
        if (! inSlicesMode() || owner.sampler.getSample() == nullptr || event.position.y >= waveBottom())
            return;

        auto slices = owner.sampler.getSlices();
        const auto line = sliceLineAt (event.position.x);

        if (line > 0)
            slices.erase (slices.begin() + line);
        else
            slices.push_back (proportionAt (event.position.x));

        owner.sampler.setSlices (std::move (slices));
        refresh();
    }

    void mouseDown (const juce::MouseEvent& event) override
    {
        panning = false;
        draggedSlice = -1;
        dragged = nullptr;

        if (owner.sampler.getSample() == nullptr)
            return;

        // La barretta sotto: la parte che si vede va dove clicchi
        if (event.position.y >= waveBottom())
        {
            draggingStrip = true;
            centreViewAt (event.position.x);
            return;
        }

        if (inSlicesMode())
            draggedSlice = sliceLineAt (event.position.x);
        else
            dragged = markerAt (event.position.x);

        if (dragged != nullptr)
            owner.sampler.parameters.getParameter (dragged)->beginChangeGesture();

        // Ingrandito, trascinando un punto vuoto la forma d'onda scorre
        panning = dragged == nullptr && draggedSlice <= 0 && isZoomed();
        panStart = viewStart;
    }

    void mouseDrag (const juce::MouseEvent& event) override
    {
        if (draggingStrip)
        {
            centreViewAt (event.position.x);
            return;
        }

        if (panning)
        {
            setView (panStart - event.getDistanceFromDragStartX() / (double) getWidth() * viewLength, viewLength);
            return;
        }

        // Una linea delle fette: si sposta tra quella prima e quella dopo
        if (draggedSlice > 0)
        {
            auto slices = owner.sampler.getSlices();

            if (draggedSlice < (int) slices.size())
            {
                const auto low = slices[(size_t) draggedSlice - 1] + minimumGap;
                const auto high = draggedSlice + 1 < (int) slices.size() ? slices[(size_t) draggedSlice + 1] - minimumGap : 1.0f - minimumGap;
                slices[(size_t) draggedSlice] = juce::jlimit (low, std::max (low, high), proportionAt (event.position.x));
                owner.sampler.setSlices (std::move (slices));
                refresh();
            }

            return;
        }

        if (dragged == nullptr)
            return;

        auto& parameters = owner.sampler.parameters;
        const auto start = valueOf (parameters, "start"), end = valueOf (parameters, "end");
        const auto loopStart = valueOf (parameters, "loopStart"), loopEnd = valueOf (parameters, "loopEnd");
        auto value = proportionAt (event.position.x);

        // Ogni segno resta al suo posto rispetto agli altri: l'inizio prima della fine, il giro dentro
        const juce::String id (dragged);

        if (id == "start")          value = juce::jlimit (0.0f, end - minimumGap, value);
        else if (id == "end")       value = juce::jlimit (start + minimumGap, 1.0f, value);
        else if (id == "loopStart") value = juce::jlimit (start, std::max (start, loopEnd - minimumGap), value);
        else if (id == "loopEnd")   value = juce::jlimit (std::min (end, loopStart + minimumGap), end, value);

        auto* parameter = parameters.getParameter (dragged);
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
        repaint();
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (dragged != nullptr)
            owner.sampler.parameters.getParameter (dragged)->endChangeGesture();

        dragged = nullptr;
        draggedSlice = -1;
        draggingStrip = false;
        panning = false;
    }

    // Ctrl + rotellina: zoom sul punto del mouse. Ingrandito, la rotellina fa scorrere.
    void mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override
    {
        if (owner.sampler.getSample() != nullptr && (event.mods.isCtrlDown() || event.mods.isCommandDown()))
        {
            zoom (wheel.deltaY > 0.0f ? 1.25 : 0.8, event.position.x);
            return;
        }

        if (isZoomed())
        {
            const auto amount = ! juce::exactlyEqual (wheel.deltaX, 0.0f) ? -wheel.deltaX : -wheel.deltaY;
            setView (viewStart + amount * viewLength * 0.5, viewLength);
            return;
        }

        juce::Component::mouseWheelMove (event, wheel); // al pannello che scorre
    }

    void mouseMagnify (const juce::MouseEvent& event, float scaleFactor) override
    {
        zoom (scaleFactor, event.position.x);
    }

    // Un campione dalla Libreria
    bool isInterestedInDragSource (const SourceDetails& details) override
    {
        return LibraryPanel::Drag::fromDescription (details.description).kind == LibraryPanel::Drag::Kind::audio;
    }

    void itemDragEnter (const SourceDetails&) override { dropping = true; repaint(); }
    void itemDragExit (const SourceDetails&) override  { dropping = false; repaint(); }

    void itemDropped (const SourceDetails& details) override
    {
        dropping = false;
        repaint();
        owner.loadSample (LibraryPanel::Drag::fromDescription (details.description).file);
    }

    static constexpr int stripHeight = 10; // la barretta sotto la forma d'onda

private:
    // --- La parte che si vede: da viewStart, lunga viewLength (frazioni del campione) ---
    float xFor (float proportion) const       { return (float) ((proportion - viewStart) / viewLength * getWidth()); }
    float proportionAt (float x) const        { return juce::jlimit (0.0f, 1.0f, (float) (viewStart + x / (double) getWidth() * viewLength)); }
    float waveBottom() const                  { return (float) (getHeight() - stripHeight); }
    bool isZoomed() const                     { return viewLength < 0.9999; }

    void setView (double start, double length)
    {
        const auto sample = owner.sampler.getSample();
        const auto samples = sample != nullptr ? std::max (1, sample->audio.getNumSamples()) : 1;
        viewLength = juce::jlimit (std::min (1.0, 64.0 / samples), 1.0, length); // al massimo 64 campioni in tutta la larghezza
        viewStart = juce::jlimit (0.0, 1.0 - viewLength, start);
        repaint();
    }

    void zoom (double factor, float anchorX)
    {
        if (getWidth() <= 0 || owner.sampler.getSample() == nullptr)
            return;

        const auto anchor = viewStart + anchorX / (double) getWidth() * viewLength;
        const auto length = viewLength / factor;
        setView (anchor - anchorX / (double) getWidth() * length, length);
    }

    void showAll() { setView (0.0, 1.0); }

    void centreViewAt (float stripX)
    {
        setView (stripX / (double) getWidth() - viewLength * 0.5, viewLength);
    }

    // Le fette: una linea rossa all'inizio di ognuna, il numero e la nota; quella che suona si accende
    void paintSlices (juce::Graphics& g, juce::Rectangle<float> area)
    {
        const auto& slices = shownSlices;

        for (size_t i = 0; i < slices.size(); ++i)
        {
            const auto from = xFor (slices[i]);
            const auto to = i + 1 < slices.size() ? xFor (slices[i + 1]) : xFor (1.0f);

            if (to < area.getX() || from > area.getRight())
                continue;

            const auto playing = std::any_of (shownPositions.begin(), shownPositions.end(), [&] (float position)
            {
                return position >= 0.0f && xFor (position) >= from && xFor (position) < to;
            });

            if (playing)
            {
                g.setColour (SolColours::accent.withAlpha (0.2f));
                g.fillRect (juce::Rectangle<float>::leftTopRightBottom (from, area.getY(), to, area.getBottom()));
            }

            g.setColour (SolColours::accent);
            g.fillRect (from - 0.75f, area.getY(), 1.5f, area.getHeight());

            const auto label = juce::String ((int) i + 1) + " " + TrackerGrid::noteName (Slices::firstNote + (int) i);
            const auto labelX = std::max (from, area.getX()) + 3.0f;
            const auto room = to - labelX - 1.0f;
            g.setColour (SolColours::text);
            g.setFont (juce::FontOptions (10.5f));

            if (room > 36.0f)
                g.drawText (label, juce::Rectangle<float> (labelX, area.getY() + 2.0f, room, 13.0f), juce::Justification::centredLeft);
            else if (room > 10.0f)
                g.drawText (juce::String ((int) i + 1), juce::Rectangle<float> (labelX, area.getY() + 2.0f, room, 13.0f),
                            juce::Justification::centredLeft);
        }

        g.setColour (SolColours::playhead);

        for (auto position : shownPositions)
            if (position >= 0.0f)
                g.fillRect (xFor (position) - 0.5f, area.getY(), 1.0f, area.getHeight());
    }

    // La linea delle fette vicina al mouse (entro 5 pixel), -1 se nessuna. La prima (0) non si sposta.
    int sliceLineAt (float x) const
    {
        const auto slices = owner.sampler.getSlices();
        auto best = -1;
        auto bestDistance = 5.0f;

        for (size_t i = 0; i < slices.size(); ++i)
        {
            const auto distance = std::abs (xFor (slices[i]) - x);

            if (distance < bestDistance)
            {
                bestDistance = distance;
                best = (int) i;
            }
        }

        return best;
    }

    // Il segno vicino al mouse (entro 6 pixel): prima il giro, che sta dentro, poi inizio e fine
    const char* markerAt (float x) const
    {
        if (owner.sampler.getSample() == nullptr)
            return nullptr;

        auto& parameters = owner.sampler.parameters;
        const auto loopOn = valueOf (parameters, "loop") >= 0.5f;
        const char* best = nullptr;
        auto bestDistance = 6.0f;

        for (const auto* id : { "loopStart", "loopEnd", "start", "end" })
        {
            if (! loopOn && juce::String (id).startsWith ("loop"))
                continue;

            const auto distance = std::abs (xFor (valueOf (parameters, id)) - x);

            if (distance < bestDistance)
            {
                bestDistance = distance;
                best = id;
            }
        }

        return best;
    }

    bool markersChanged()
    {
        auto& parameters = owner.sampler.parameters;
        const std::array<float, 6> now { valueOf (parameters, "start"), valueOf (parameters, "end"),
                                         valueOf (parameters, "loopStart"), valueOf (parameters, "loopEnd"),
                                         valueOf (parameters, "loop"), valueOf (parameters, "mode") };
        const auto changed = now != shownMarkers;
        shownMarkers = now;
        return changed;
    }

    SolSamplerEditor& owner;
    std::array<float, SolSamplerProcessor::numVoices> shownPositions {};
    std::array<float, 6> shownMarkers {};
    Slices::List shownSlices;
    const AudioSample* shownSample = nullptr;

    double viewStart = 0.0, viewLength = 1.0;
    juce::TextButton zoomOutButton { juce::String::fromUTF8 ("\xe2\x88\x92") }, zoomInButton { "+" }, zoomAllButton { "All" };

    const char* dragged = nullptr;
    int draggedSlice = -1;
    bool draggingStrip = false, panning = false;
    double panStart = 0.0;
    bool dropping = false;
};

//==============================================================================

SolSamplerEditor::SolSamplerEditor (SolSamplerProcessor& samplerProcessor)
    : AudioProcessorEditor (samplerProcessor), sampler (samplerProcessor)
{
    auto& parameters = sampler.parameters;

    titleLabel.setText (sampler.getName(), juce::dontSendNotification);
    titleLabel.setFont (juce::FontOptions (20.0f, juce::Font::bold));
    addAndMakeVisible (titleLabel);

    fileLabel.setColour (juce::Label::textColourId, SolColours::textDim);
    fileLabel.setFont (juce::FontOptions (13.0f));
    addAndMakeVisible (fileLabel);

    changeButton.setTooltip ("Choose another sample (or drag one from the Library onto the waveform)");
    changeButton.onClick = [this] { chooseSample(); };
    savePresetButton.setTooltip ("Save this sound as a preset (with the sample): you find it in Load preset and in the Library, under Instruments");
    savePresetButton.onClick = [this]
    {
        const juce::Component::SafePointer<SolSamplerEditor> safeThis (this); // fuori dalla cattura: Visual Studio non capisce "this" dentro una lambda in una lambda
        SynthPresets::saveWithDialog (*this, SynthPresets::samplerFolder(), [this] { return sampler.getStateXml(); },
                                      [safeThis] (const juce::String& name)
                                      {
                                          if (safeThis != nullptr)
                                              safeThis->sampler.parameters.state.setProperty (presetNameProperty, name, nullptr);
                                      });
    };
    loadPresetButton.setTooltip ("Your sounds, saved with Save preset (each one with its sample)");
    loadPresetButton.onClick = [this]
    {
        SynthPresets::showLoadMenu (loadPresetButton, SynthPresets::samplerFolder(),
                                    sampler.parameters.state.getProperty (presetNameProperty).toString(), fileChooser,
                                    [this] (const juce::File& file) { loadPresetFile (file); },
                                    [this] (const juce::String& oldName, const juce::String& newName)
                                    {
                                        if (sampler.parameters.state.getProperty (presetNameProperty).toString() == oldName)
                                            sampler.parameters.state.setProperty (presetNameProperty, newName, nullptr);
                                    });
    };

    waveform = std::make_unique<WaveformView> (*this);
    waveform->setTooltip ("Drag Start, End and the Loop. Drag a sample here from the Library to change it");
    addAndMakeVisible (*waveform);

    // Modo: tre pulsanti per un parametro a scelta
    classicButton.setTooltip ("Classic: plays while you hold the key (with Loop it repeats)");
    oneShotButton.setTooltip ("One shot: plays to the end even if you release the key (for drums)");
    slicesButton.setTooltip ("Slices: the sample split into pieces, one per key from C-3 (OFF or releasing the key stops the slice)");
    classicButton.onClick = [this] { modeAttachment->setValueAsCompleteGesture (0.0f); };
    oneShotButton.onClick = [this] { modeAttachment->setValueAsCompleteGesture (1.0f); };
    slicesButton.onClick = [this] { modeAttachment->setValueAsCompleteGesture ((float) slicesMode); };

    // Fette: come dividere, con quale sensibilità, e il clip
    createClipButton.setTooltip ("A clip on the track that plays the slices in order, at the song tempo. It opens in the Tracker");
    createClipButton.onClick = [this]
    {
        if (SolSamplerProcessor::onCreateSliceClip != nullptr && sampler.getSample() != nullptr)
            SolSamplerProcessor::onCreateSliceClip (sampler);
    };

    sliceToEndButton.setTooltip ("On: each slice plays whole even if you release the key. Off: OFF (or releasing the key) stops it, with the Release");
    sliceToEndButton.setClickingTogglesState (true);
    sliceToEndButton.setWantsKeyboardFocus (false);
    addChildComponent (sliceToEndButton);
    sliceToEndAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (parameters, "sliceToEnd", sliceToEndButton);

    divideLabel.setText ("Split", juce::dontSendNotification);
    divideLabel.setColour (juce::Label::textColourId, SolColours::textDim);
    divideLabel.setJustificationType (juce::Justification::centredRight);
    addChildComponent (divideLabel);

    const std::array<const char*, 5> divideNames { "By hits", "4", "8", "16", "32" };

    for (size_t i = 0; i < divideButtons.size(); ++i)
    {
        divideButtons[i].setButtonText (divideNames[i]);
        divideButtons[i].setTooltip (i == 0 ? juce::String ("One slice for each hit found (how many: the Sensitivity knob)")
                                            : juce::String ("Into ") + divideNames[i] + " equal parts (for loops in time)");
        divideButtons[i].onClick = [this, i]
        {
            sliceByAttachment->setValueAsCompleteGesture ((float) i);
            sampler.divideSlices();
        };
        divideButtons[i].setWantsKeyboardFocus (false);
        addChildComponent (divideButtons[i]);
    }

    sliceByAttachment = std::make_unique<juce::ParameterAttachment> (*parameters.getParameter ("sliceBy"),
                                                                     [this] (float value) { updateDivideButtons (juce::roundToInt (value)); });
    sliceByAttachment->sendInitialUpdate();

    // La sensibilità rifà le fette (solo "Dai colpi") quando lasci la manopola
    sensitivitySlider.setTooltip ("Sensitivity: higher = finds more hits (even the soft ones)");
    sensitivitySlider.setWantsKeyboardFocus (false);
    sensitivitySlider.setPopupDisplayEnabled (true, false, this);
    addChildComponent (sensitivitySlider);

    sensitivityLabel.setText ("Sensitivity", juce::dontSendNotification);
    sensitivityLabel.setColour (juce::Label::textColourId, SolColours::textDim);
    addChildComponent (sensitivityLabel);
    sensitivityAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (parameters, "sensitivity", sensitivitySlider);
    sensitivitySlider.onDragEnd = [this]
    {
        if (juce::roundToInt (valueOf (sampler.parameters, "sliceBy")) == 0)
            sampler.divideSlices();
    };

    modeAttachment = std::make_unique<juce::ParameterAttachment> (*parameters.getParameter ("mode"),
                                                                  [this] (float value) { updateModeButtons (juce::roundToInt (value)); });

    loopButton.setTooltip ("Loop: repeats the stretch between the two red lines while you hold the key (Classic only)");
    loopButton.setClickingTogglesState (true);
    loopAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (parameters, "loop", loopButton);
    reverseButton.setTooltip ("Plays the sample from the end to the start");
    reverseButton.setClickingTogglesState (true);
    reverseAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (parameters, "reverse", reverseButton);

    for (auto* button : { &changeButton, &loadPresetButton, &savePresetButton, &classicButton, &oneShotButton, &slicesButton, &loopButton, &reverseButton })
    {
        button->setWantsKeyboardFocus (false);
        addAndMakeVisible (*button);
    }

    createClipButton.setWantsKeyboardFocus (false);
    addChildComponent (createClipButton);

    rootLabel.setText ("Root note", juce::dontSendNotification);
    rootLabel.setColour (juce::Label::textColourId, SolColours::textDim);
    rootLabel.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (rootLabel);

    rootSlider.setTooltip ("The note that plays the sample at its own pitch");
    rootSlider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 48, 22);
    rootSlider.setWantsKeyboardFocus (false);
    addAndMakeVisible (rootSlider);
    rootAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (parameters, "root", rootSlider);

    const std::array<const char*, 10> ids { "volume", "semitones", "cents", "attack", "decay", "sustain", "release",
                                            "cutoff", "resonance", "velocity" };
    const std::array<const char*, 10> shortNames { "Volume", "Semitones", "Cents", "Attack", "Decay", "Sustain", "Release",
                                                   "Cutoff", "Resonance", "Vel > vol" };

    for (size_t i = 0; i < knobs.size(); ++i)
    {
        auto& knob = knobs[i];
        knob.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 64, 16);
        knob.slider.setWantsKeyboardFocus (false);
        knob.slider.setTooltip (parameters.getParameter (ids[i])->getName (40) + juce::String (" (double-click: initial value)"));
        addAndMakeVisible (knob.slider);

        knob.label.setText (i == 9 ? juce::String::fromUTF8 ("Vel \xe2\x86\x92 vol") : juce::String (shortNames[i]), juce::dontSendNotification);
        knob.label.setJustificationType (juce::Justification::centred);
        knob.label.setFont (juce::FontOptions (12.0f));
        knob.label.setColour (juce::Label::textColourId, SolColours::textDim);
        addAndMakeVisible (knob.label);

        knob.attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (parameters, ids[i], knob.slider);

        auto* parameter = parameters.getParameter (ids[i]);
        knob.slider.setDoubleClickReturnValue (true, parameter->convertFrom0to1 (parameter->getDefaultValue()));
    }

    updateFileLabel();
    modeAttachment->sendInitialUpdate(); // dopo aver creato tutto: mostra i controlli del modo giusto

    setResizable (true, false);
    setResizeLimits (600, 310, 2400, 1400);
    setSize (760, 310);
    startTimerHz (30);
}

SolSamplerEditor::~SolSamplerEditor()
{
    stopTimer();
}

bool SolSamplerEditor::inSlicesMode() const
{
    return juce::roundToInt (valueOf (sampler.parameters, "mode")) == slicesMode;
}

// Nel modo Fette spariscono Giro e Nota base e compaiono Dividi, Sensibilità e "Crea clip"
void SolSamplerEditor::updateModeButtons (int mode)
{
    classicButton.setToggleState (mode == 0, juce::dontSendNotification);
    oneShotButton.setToggleState (mode == 1, juce::dontSendNotification);
    slicesButton.setToggleState (mode == slicesMode, juce::dontSendNotification);

    const auto slicing = mode == slicesMode;
    loopButton.setVisible (! slicing);
    rootLabel.setVisible (! slicing);
    rootSlider.setVisible (! slicing);
    createClipButton.setVisible (slicing);
    divideLabel.setVisible (slicing);
    sensitivitySlider.setVisible (slicing);
    sensitivityLabel.setVisible (slicing);
    sliceToEndButton.setVisible (slicing);

    for (auto& button : divideButtons)
        button.setVisible (slicing);

    waveform->setTooltip (slicing ? "Drag the red lines to move the slices; double-click: add or remove a slice"
                                  : "Drag Start, End and the Loop. Drag a sample here from the Library to change it");
    resized();
    waveform->repaint();
}

void SolSamplerEditor::updateDivideButtons (int sliceBy)
{
    for (size_t i = 0; i < divideButtons.size(); ++i)
        divideButtons[i].setToggleState ((int) i == sliceBy, juce::dontSendNotification);
}

void SolSamplerEditor::timerCallback()
{
    waveform->refresh();
    updateFileLabel();
}

void SolSamplerEditor::updateFileLabel()
{
    const auto file = sampler.getSampleFile();
    const auto sample = sampler.getSample();
    juce::String text;

    if (file == juce::File())
        text = "No sample";
    else if (sample == nullptr)
        text = file.getFileName() + " (not found)";
    else
        text = file.getFileName() + "   " + sample->describe();

    if (fileLabel.getText() != text)
    {
        fileLabel.setText (text, juce::dontSendNotification);
        fileLabel.setTooltip (file.getFullPathName());
    }
}

void SolSamplerEditor::chooseSample()
{
    const auto current = sampler.getSampleFile();
    const auto folder = current.getParentDirectory().isDirectory() ? current.getParentDirectory()
                                                                   : juce::File::getSpecialLocation (juce::File::userHomeDirectory);

    fileChooser = FileDialogs::make ("Choose a sample for Sol Sampler", folder, audioWildcard, this);
    fileChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [safeThis = juce::Component::SafePointer<SolSamplerEditor> (this)] (const juce::FileChooser& chooser)
    {
        if (safeThis != nullptr && chooser.getResult().existsAsFile())
            safeThis->loadSample (chooser.getResult());
    });
}

// Un tuo suono, con il suo campione
void SolSamplerEditor::loadPresetFile (const juce::File& file)
{
    if (const auto state = SynthPresets::load (file); state != nullptr && sampler.setStateXml (*state))
    {
        sampler.parameters.state.setProperty (presetNameProperty, file.getFileNameWithoutExtension(), nullptr);
        waveform->repaint();
        updateFileLabel();
        return;
    }

    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::WarningIcon)
                                      .withTitle ("Preset not loaded")
                                      .withMessage ("\"" + file.getFileName() + "\" is not a Sol Sampler preset.")
                                      .withButton ("OK", 0)
                                      .withAssociatedComponent (this),
                                  nullptr);
}

void SolSamplerEditor::loadSample (const juce::File& file)
{
    juce::String error;

    if (sampler.loadSample (file, &error))
    {
        sampler.parameters.state.removeProperty (presetNameProperty, nullptr); // un campione nuovo: non è più quel preset
        waveform->repaint();
        updateFileLabel();
        return;
    }

    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::WarningIcon)
                                      .withTitle ("Sample not loaded")
                                      .withMessage ("\"" + file.getFileName() + "\": " + error)
                                      .withButton ("OK", 0)
                                      .withAssociatedComponent (this),
                                  nullptr);
}

void SolSamplerEditor::paint (juce::Graphics& g)
{
    g.setGradientFill (SolColours::verticalShade (SolColours::panel, getLocalBounds().toFloat(), 0.06f));
    g.fillAll();

    // Una linea rossa sotto il titolo
    g.setColour (SolColours::accent);
    g.fillRect (12, 42, 130, 2);

    // I gruppi di manopole: nome in alto e una linea tra un gruppo e l'altro
    const std::array<const char*, 3> groups { "Sound", "Envelope", "Filter" };

    for (size_t i = 0; i < groupAreas.size(); ++i)
    {
        g.setColour (SolColours::textDim.brighter (0.25f));
        g.setFont (juce::FontOptions (11.5f, juce::Font::bold));
        g.drawText (juce::String (groups[i]).toUpperCase(), groupAreas[i].withHeight (14), juce::Justification::centred);

        if (i > 0)
        {
            g.setColour (SolColours::outline);
            g.fillRect (groupAreas[i].getX() - 1, groupAreas[i].getY() + 4, 1, groupAreas[i].getHeight() - 8);
        }
    }
}

void SolSamplerEditor::resized()
{
    auto area = getLocalBounds().reduced (12, 10);

    auto header = area.removeFromTop (28);
    titleLabel.setBounds (header.removeFromLeft (130));
    savePresetButton.setBounds (header.removeFromRight (96).reduced (0, 2));
    header.removeFromRight (4);
    loadPresetButton.setBounds (header.removeFromRight (104).reduced (0, 2));
    header.removeFromRight (6);
    changeButton.setBounds (header.removeFromRight (90).reduced (0, 2));
    header.removeFromRight (6);

    if (createClipButton.isVisible())
    {
        createClipButton.setBounds (header.removeFromRight (150).reduced (0, 2));
        header.removeFromRight (6);
    }

    fileLabel.setBounds (header);
    area.removeFromTop (8);

    // La forma d'onda prende lo spazio in più (sotto: pulsanti e manopole, 156 pixel); la sua barretta
    // per lo zoom sta nello spazio tra la forma d'onda e i pulsanti
    waveform->setBounds (area.removeFromTop (std::max (100, area.getHeight() - 156) + WaveformView::stripHeight));

    auto row = area.removeFromTop (24);

    if (inSlicesMode()) // qui ci stanno più cose: pulsanti un po' più stretti
    {
        classicButton.setBounds (row.removeFromLeft (64));
        oneShotButton.setBounds (row.removeFromLeft (64));
        slicesButton.setBounds (row.removeFromLeft (56));
        row.removeFromLeft (10);
        reverseButton.setBounds (row.removeFromLeft (88));
        row.removeFromLeft (4);
        sliceToEndButton.setBounds (row.removeFromLeft (92));
        row.removeFromLeft (8);
        divideLabel.setBounds (row.removeFromLeft (42));
        row.removeFromLeft (2);

        for (size_t i = 0; i < divideButtons.size(); ++i)
            divideButtons[i].setBounds (row.removeFromLeft (i == 0 ? 66 : 28));

        row.removeFromLeft (6);
        sensitivitySlider.setBounds (row.removeFromLeft (26).expanded (0, 3));
        sensitivityLabel.setBounds (row.removeFromLeft (66));
    }
    else
    {
        classicButton.setBounds (row.removeFromLeft (72));
        oneShotButton.setBounds (row.removeFromLeft (72));
        slicesButton.setBounds (row.removeFromLeft (60));
        row.removeFromLeft (16);
        loopButton.setBounds (row.removeFromLeft (60));
        row.removeFromLeft (4);
        reverseButton.setBounds (row.removeFromLeft (96));
        rootSlider.setBounds (row.removeFromRight (110));
        rootLabel.setBounds (row.removeFromRight (80));
    }
    area.removeFromTop (6);

    // Tre gruppi: Suono (3 manopole), Inviluppo (4), Filtro (3)
    const auto knobWidth = area.getWidth() / (int) knobs.size();
    const std::array<int, 3> groupSizes { 3, 4, 3 };
    size_t knobIndex = 0;

    for (size_t group = 0; group < groupSizes.size(); ++group)
    {
        auto groupArea = area.removeFromLeft (knobWidth * groupSizes[group]);
        groupAreas[group] = groupArea;
        groupArea.removeFromTop (14);

        for (int i = 0; i < groupSizes[group]; ++i, ++knobIndex)
        {
            auto column = groupArea.removeFromLeft (knobWidth);
            knobs[knobIndex].label.setBounds (column.removeFromTop (16));
            knobs[knobIndex].slider.setBounds (column.reduced (4, 0));
        }
    }
}
