#include "SolDrumEditor.h"
#include "../FileDialogs.h"
#include "SolDrumProcessor.h"
#include "../SolColours.h"
#include "../SynthPresets.h"
#include "../LibraryPanel.h"
#include "../TrackerGrid.h"
#include "../WaveformDrawing.h"
#include "DrumEngine.h"

namespace
{
    constexpr int headerHeight = 40;
    constexpr int bottomHeight = 58;
    constexpr int columns = 4;
    constexpr int flashMilliseconds = 150;
    constexpr auto audioWildcard = "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3";
    constexpr float minimumGap = 0.001f; // tra Inizio e Fine, una frazione del campione

    const juce::Colour headerRed { 0xff4a1014 };  // la testa degli strumenti speciali
    const juce::Colour bottomRed { 0xff140a0b };  // la fascia di tutta la batteria

    // Un campione dalla Libreria, o un suono dal cassetto LIBRARY di ENGINE
    bool isAudioDrag (const juce::var& description)
    {
        return LibraryPanel::Drag::fromDescription (description).kind == LibraryPanel::Drag::Kind::audio
               || description.toString().startsWith ("soldrumsound\n");
    }

    void setParameter (juce::AudioProcessorValueTreeState& parameters, const juce::String& id, bool on)
    {
        if (auto* parameter = parameters.getParameter (id))
        {
            parameter->beginChangeGesture();
            parameter->setValueNotifyingHost (on ? 1.0f : 0.0f);
            parameter->endChangeGesture();
        }
    }
}


//==============================================================================
// I 16 pad, il primo in basso a sinistra. Un campione trascinato su un pad prende il posto del suo suono.

class SolDrumEditor::PadGrid final : public juce::Component,
                                     public juce::DragAndDropTarget
{
public:
    explicit PadGrid (SolDrumEditor& ownerEditor) : owner (ownerEditor)
    {
        seenHits.fill (0);
        flashUntil.fill (0);
    }

    // 30 volte al secondo: i pad che hanno appena suonato lampeggiano
    void refresh()
    {
        // Un pad che si accende o si spegne: si ridisegna solo lui (mentre suona lampeggiano di continuo)
        const auto now = juce::Time::getMillisecondCounter();

        for (int pad = 0; pad < DrumKit::numPads; ++pad)
        {
            const auto hits = owner.drum.getHitCount (pad);

            if (hits != seenHits[(size_t) pad])
            {
                seenHits[(size_t) pad] = hits;
                flashUntil[(size_t) pad] = now + flashMilliseconds;
                repaint (padBounds (pad).expanded (2));
            }
            else if (flashUntil[(size_t) pad] != 0 && now >= flashUntil[(size_t) pad])
            {
                flashUntil[(size_t) pad] = 0;
                repaint (padBounds (pad).expanded (2));
            }
        }

        const auto state = padState();

        if (state != shownState)
        {
            shownState = state;
            repaint();
        }
    }

    juce::Rectangle<int> padBounds (int pad) const
    {
        const auto gap = 4;
        const auto width = (getWidth() - gap * (columns - 1)) / columns;
        const auto rows = DrumKit::numPads / columns;
        const auto height = (getHeight() - gap * (rows - 1)) / rows;
        const auto column = pad % columns, row = rows - 1 - pad / columns; // il primo in basso
        return { column * (width + gap), row * (height + gap), width, height };
    }

    juce::Rectangle<int> buttonBounds (int pad, bool solo) const
    {
        const auto area = padBounds (pad);
        return { area.getRight() - (solo ? 15 : 29), area.getBottom() - 14, 13, 11 };
    }

    int padAt (juce::Point<int> position) const
    {
        for (int pad = 0; pad < DrumKit::numPads; ++pad)
            if (padBounds (pad).contains (position))
                return pad;

        return -1;
    }

    void paint (juce::Graphics& g) override
    {
        auto& parameters = owner.drum.parameters;

        for (int pad = 0; pad < DrumKit::numPads; ++pad)
        {
            const auto area = padBounds (pad).toFloat();
            const auto selected = pad == owner.selectedPad;
            const auto flashing = flashUntil[(size_t) pad] != 0;
            const auto sound = owner.drum.getPadSound (pad);
            const auto missing = owner.drum.isPadSampleMissing (pad);
            const auto empty = sound == DrumKit::Sound::none;
            const auto silent = owner.drum.isPadSilent (pad);
            const auto target = pad == dropPad;

            // Scelto: rosso pieno; mentre suona: bordo rosso acceso; vuoto: bordo rosso tratteggiato
            g.setColour (selected ? SolColours::accentDark : flashing ? juce::Colour (0xff2a1416) : empty ? SolColours::panel : SolColours::raised);
            g.fillRect (area);

            if (target)
            {
                g.setColour (SolColours::accent);
                g.drawRect (area, 2.5f);
            }
            else if (empty && ! selected)
            {
                juce::Path outline;
                outline.addRectangle (area.reduced (0.5f));
                juce::Path dashed;
                const float dashes[] = { 3.0f, 2.0f };
                juce::PathStrokeType (1.0f).createDashedStroke (dashed, outline, dashes, 2);
                g.setColour (missing ? SolColours::accentLight : SolColours::accentDark);
                g.fillPath (dashed);
            }
            else
            {
                g.setColour (selected ? SolColours::accentLight : flashing ? SolColours::accent : SolColours::outline);
                g.drawRect (area, selected || flashing ? 1.5f : 1.0f);
            }

            // Il nome: quello del suono 808 o del file del campione
            const auto textColour = missing ? SolColours::accentLight : empty ? SolColours::textDim
                                  : silent ? SolColours::textDim.darker (0.2f) : SolColours::text;
            g.setColour (selected && ! missing ? juce::Colours::white : textColour);
            g.setFont (juce::FontOptions (11.0f, selected ? juce::Font::bold : juce::Font::plain));
            g.drawText (owner.drum.getPadName (pad), area.reduced (5.0f, 3.0f).removeFromTop (14.0f), juce::Justification::centredLeft, true);

            // Sotto: la nota, e un'onda piccola se è un tuo campione
            auto bottomLine = area.reduced (5.0f, 3.0f).removeFromBottom (12.0f);
            g.setColour (selected ? juce::Colour (0xffffb0b3) : SolColours::textDim);
            g.setFont (juce::FontOptions (10.0f));
            g.drawText (TrackerGrid::noteName (DrumKit::firstNote + pad), bottomLine, juce::Justification::centredLeft, false);

            if (sound == DrumKit::Sound::sample || missing)
                paintWaveIcon (g, bottomLine.withTrimmedLeft (22.0f).withWidth (11.0f));

            // M e S, piccoli, in basso a destra
            for (auto solo : { false, true })
            {
                const auto on = parameters.getRawParameterValue (DrumKit::parameterId (pad, solo ? "solo" : "mute"))->load() >= 0.5f;
                const auto box = buttonBounds (pad, solo).toFloat();
                g.setColour (on ? (solo ? SolColours::text : SolColours::accent) : (selected ? headerRed : SolColours::raisedLight));
                g.fillRect (box);
                g.setColour (on ? (solo ? SolColours::window : juce::Colours::white) : SolColours::text);
                g.setFont (juce::FontOptions (8.5f, juce::Font::bold));
                g.drawText (solo ? "S" : "M", box, juce::Justification::centred);
            }
        }
    }

    void mouseDown (const juce::MouseEvent& event) override
    {
        const auto pad = padAt (event.getPosition());

        if (pad < 0)
            return;

        if (event.mods.isPopupMenu())
        {
            owner.selectPad (pad);
            owner.showPadMenu (pad);
            return;
        }

        for (auto solo : { false, true })
        {
            if (buttonBounds (pad, solo).expanded (1).contains (event.getPosition()))
            {
                const auto id = DrumKit::parameterId (pad, solo ? "solo" : "mute");
                setParameter (owner.drum.parameters, id, owner.drum.parameters.getRawParameterValue (id)->load() < 0.5f);
                repaint();
                return;
            }
        }

        owner.selectPad (pad);
        owner.drum.audition (pad);
    }

    // Un campione dalla Libreria: il pad sotto il mouse si accende
    bool isInterestedInDragSource (const SourceDetails& details) override { return isAudioDrag (details.description); }
    void itemDragMove (const SourceDetails& details) override               { setDropPad (padAt (details.localPosition)); }
    void itemDragExit (const SourceDetails&) override                       { setDropPad (-1); }

    void itemDropped (const SourceDetails& details) override
    {
        const auto pad = padAt (details.localPosition);
        setDropPad (-1);

        if (pad >= 0)
            owner.loadDroppedOnPad (pad, details.description);
    }

private:
    void setDropPad (int pad)
    {
        if (pad != dropPad)
        {
            dropPad = pad;
            repaint();
        }
    }

    // Tre righette di altezze diverse: "qui c'è un campione"
    static void paintWaveIcon (juce::Graphics& g, juce::Rectangle<float> area)
    {
        const std::array<float, 4> heights { 0.4f, 1.0f, 0.65f, 0.3f };

        for (size_t i = 0; i < heights.size(); ++i)
        {
            const auto height = area.getHeight() * 0.8f * heights[i];
            g.fillRect (area.getX() + (float) i * 3.0f, area.getCentreY() - height * 0.5f, 1.5f, height);
        }
    }

    // Muto, solo, suono e nome di ogni pad: se cambia qualcosa si ridisegna
    juce::StringArray padState() const
    {
        juce::StringArray state;

        for (int pad = 0; pad < DrumKit::numPads; ++pad)
            state.add (juce::String (owner.drum.parameters.getRawParameterValue (DrumKit::parameterId (pad, "mute"))->load())
                       + juce::String (owner.drum.parameters.getRawParameterValue (DrumKit::parameterId (pad, "solo"))->load())
                       + juce::String ((int) owner.drum.getPadSound (pad)) + owner.drum.getPadName (pad));

        return state;
    }

    SolDrumEditor& owner;
    std::array<int, DrumKit::numPads> seenHits {};
    std::array<juce::uint32, DrumKit::numPads> flashUntil {};
    juce::StringArray shownState;
    int dropPad = -1;
};

//==============================================================================
// Il pad scelto. Un campione: la forma d'onda con Inizio e Fine da trascinare, lo zoom (−, +, Tutto, oppure
// Ctrl + rotellina) e la barretta che mostra quale parte si vede. Un suono fatto dal codice: la forma del colpo
// intero, che si rifà quando cambiano le manopole, con le stesse maniglie (Inizio, Fine, Fade in, Fade out; niente
// zoom). Un campione trascinato qui va sul pad scelto.

class SolDrumEditor::PadView final : public juce::Component,
                                     public juce::DragAndDropTarget,
                                     public juce::SettableTooltipClient
{
public:
    explicit PadView (SolDrumEditor& ownerEditor) : owner (ownerEditor)
    {
        zoomOutButton.setTooltip ("Zoom out (also Ctrl + mouse wheel)");
        zoomInButton.setTooltip ("Zoom in (also Ctrl + mouse wheel on the spot you care about)");
        zoomAllButton.setTooltip ("Show the whole sample");
        zoomOutButton.onClick = [this] { zoom (1.0 / 2.0, (float) getWidth() * 0.5f); };
        zoomInButton.onClick  = [this] { zoom (2.0, (float) getWidth() * 0.5f); };
        zoomAllButton.onClick = [this] { setView (0.0, 1.0); };

        for (auto* button : { &zoomOutButton, &zoomInButton, &zoomAllButton })
        {
            button->setWantsKeyboardFocus (false);
            addChildComponent (*button);
        }
    }

    void refresh()
    {
        const auto pad = owner.selectedPad;
        const auto settings = owner.drum.settingsFor (pad, 1.0f);
        const auto isSample = settings.sound == DrumKit::Sound::sample;

        if (settings.sample.get() != shownSample) // un campione nuovo si vede tutto
        {
            shownSample = settings.sample.get();
            viewStart = 0.0;
            viewLength = 1.0;

            for (auto* button : { &zoomOutButton, &zoomInButton, &zoomAllButton })
                button->setVisible (isSample);

            repaint();
        }

        const std::array<float, 11> now { (float) settings.sound, (float) pad, settings.tuneSemitones, settings.attackSeconds,
                                          settings.decaySeconds, settings.character, settings.cutoff,
                                          settings.start, settings.end, settings.reverse ? 1.0f : 0.0f, settings.fadeOutSeconds };

        if (now == shown)
            return;

        shown = now;

        // Il colpo intero, senza Inizio, Fine e sfumature: le maniglie ci stanno sopra
        if (! isSample && settings.sound != DrumKit::Sound::none)
        {
            auto whole = settings;
            whole.start = 0.0f;
            whole.end = 1.0f;
            whole.fadeOutSeconds = 0.0f;
            whole.attackSeconds = 0.0f;
            shapeSeconds = DrumVoice::naturalSeconds (whole);
            DrumVoice::renderShape (whole, shapeRate, DrumKit::maxDecaySeconds, shape);
            shape.setSize (1, std::max (1, juce::roundToInt (std::min (shapeSeconds, (double) DrumKit::maxDecaySeconds) * shapeRate)), true, true);
        }

        repaint();
    }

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
        g.setColour (dropping ? SolColours::accent : headerRed);
        g.drawRect (area, dropping ? 2.0f : 1.0f);

        const auto pad = owner.selectedPad;
        const auto sound = owner.drum.getPadSound (pad);

        if (sound == DrumKit::Sound::none)
        {
            const auto missing = owner.drum.isPadSampleMissing (pad);
            g.setColour (missing ? SolColours::accentLight : SolColours::textDim);
            g.setFont (juce::FontOptions (12.0f));
            g.drawFittedText (missing ? juce::String ("Sample not found:\n") + owner.drum.getPadSampleFile (pad).getFullPathName()
                                      : juce::String ("Empty pad\nDrag a sample here from the Library"),
                              area.toNearestInt().reduced (10), juce::Justification::centred, 3);
            return;
        }

        if (sound == DrumKit::Sound::sample)
            paintSample (g, area);
        else
            paintShape (g, area);
    }

    void mouseMove (const juce::MouseEvent& event) override
    {
        const auto marker = event.position.y < waveBottom() ? markerAt (event.position) : juce::String();
        setMouseCursor (marker.isNotEmpty() ? juce::MouseCursor::LeftRightResizeCursor
                                            : isZoomed() ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);

        if (hovered != marker)
        {
            hovered = marker;
            repaint();
        }

        const auto sound = owner.drum.getPadSound (owner.selectedPad);
        setTooltip (marker.endsWith ("start") || marker.endsWith ("end") ? "Drag: where the sound starts or ends"
                    : marker.endsWith ("attack")                         ? "Fade in: drag right to make the sound come in softly"
                    : marker.endsWith ("fadeOut")                        ? "Fade out: drag left to make the end fade away"
                    : sound == DrumKit::Sound::sample ? "Drag Start, End and the red squares (Fade in, Fade out). Ctrl + mouse wheel: zoom"
                    : sound != DrumKit::Sound::none   ? "Drag Start, End and the red squares (Fade in, Fade out): shorten the sound"
                                                      : juce::String());
    }

    void mouseExit (const juce::MouseEvent&) override
    {
        hovered = {};
        repaint();
    }

    void mouseDown (const juce::MouseEvent& event) override
    {
        dragged = {};
        panning = false;
        const auto sound = owner.drum.getPadSound (owner.selectedPad);

        if (sound == DrumKit::Sound::none)
            return;

        // La barretta sotto: la parte che si vede va dove clicchi (solo i campioni si ingrandiscono)
        if (event.position.y >= waveBottom() && sound != DrumKit::Sound::sample)
            return;

        if (event.position.y >= waveBottom())
        {
            draggingStrip = true;
            centreViewAt (event.position.x);
            return;
        }

        dragged = markerAt (event.position);

        if (dragged.isNotEmpty())
            owner.drum.parameters.getParameter (dragged)->beginChangeGesture();

        // Ingrandito, trascinando un punto vuoto la forma d'onda scorre
        panning = dragged.isEmpty() && isZoomed();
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

        if (dragged.isEmpty())
            return;

        // Fade in e Fade out: la distanza dalla loro estremità (nel verso in cui suona) diventa tempo
        if (dragged.endsWith ("attack") || dragged.endsWith ("fadeOut"))
        {
            const auto fromEdge = std::abs (proportionAt (event.position.x) - fadeEdge (dragged.endsWith ("attack")));
            const auto seconds = fromEdge / std::max (1.0e-9f, proportionPerSecond());
            auto* parameter = owner.drum.parameters.getParameter (dragged);
            const auto range = parameter->getNormalisableRange();
            parameter->setValueNotifyingHost (parameter->convertTo0to1 (juce::jlimit (range.start, range.end, seconds)));
            refresh();
            return;
        }

        // L'Inizio resta prima della Fine
        const auto start = value ("start"), end = value ("end");
        auto position = proportionAt (event.position.x);
        position = dragged.endsWith ("start") ? juce::jlimit (0.0f, end - minimumGap, position)
                                              : juce::jlimit (start + minimumGap, 1.0f, position);

        auto* parameter = owner.drum.parameters.getParameter (dragged);
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (position));
        refresh();
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (dragged.isNotEmpty())
            owner.drum.parameters.getParameter (dragged)->endChangeGesture();

        dragged = {};
        draggingStrip = false;
        panning = false;
    }

    // Ctrl + rotellina: zoom sul punto del mouse. Ingrandito, la rotellina fa scorrere.
    void mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override
    {
        const auto isSample = owner.drum.getPadSound (owner.selectedPad) == DrumKit::Sound::sample;

        if (isSample && (event.mods.isCtrlDown() || event.mods.isCommandDown()))
        {
            zoom (wheel.deltaY > 0.0f ? 1.25 : 0.8, event.position.x);
            return;
        }

        if (isSample && isZoomed())
        {
            const auto amount = ! juce::exactlyEqual (wheel.deltaX, 0.0f) ? -wheel.deltaX : -wheel.deltaY;
            setView (viewStart + amount * viewLength * 0.5, viewLength);
            return;
        }

        juce::Component::mouseWheelMove (event, wheel); // al pannello che scorre
    }

    void mouseMagnify (const juce::MouseEvent& event, float scaleFactor) override
    {
        if (owner.drum.getPadSound (owner.selectedPad) == DrumKit::Sound::sample)
            zoom (scaleFactor, event.position.x);
    }

    // Un campione dalla Libreria va sul pad scelto
    bool isInterestedInDragSource (const SourceDetails& details) override { return isAudioDrag (details.description); }
    void itemDragEnter (const SourceDetails&) override { dropping = true; repaint(); }
    void itemDragExit (const SourceDetails&) override  { dropping = false; repaint(); }

    void itemDropped (const SourceDetails& details) override
    {
        dropping = false;
        repaint();
        owner.loadDroppedOnPad (owner.selectedPad, details.description);
    }

    static constexpr int stripHeight = 10; // la barretta sotto la forma d'onda

private:
    static constexpr double shapeRate = 22050.0; // per disegnare la forma di un 808 basta questo

    float value (const char* name) const
    {
        return owner.drum.parameters.getRawParameterValue (DrumKit::parameterId (owner.selectedPad, name))->load();
    }

    // --- La parte che si vede: da viewStart, lunga viewLength (frazioni del campione) ---
    float xFor (float proportion) const { return (float) ((proportion - viewStart) / viewLength * getWidth()); }
    float proportionAt (float x) const  { return juce::jlimit (0.0f, 1.0f, (float) (viewStart + x / (double) getWidth() * viewLength)); }
    float waveBottom() const            { return (float) (getHeight() - stripHeight); }
    bool isZoomed() const               { return viewLength < 0.9999; }

    void setView (double start, double length)
    {
        const auto sample = owner.drum.getPadSample (owner.selectedPad);
        const auto samples = sample != nullptr ? std::max (1, sample->audio.getNumSamples()) : 1;
        viewLength = juce::jlimit (std::min (1.0, 64.0 / samples), 1.0, length); // al massimo 64 campioni in tutta la larghezza
        viewStart = juce::jlimit (0.0, 1.0 - viewLength, start);
        repaint();
    }

    void zoom (double factor, float anchorX)
    {
        if (getWidth() <= 0)
            return;

        const auto anchor = viewStart + anchorX / (double) getWidth() * viewLength;
        const auto length = viewLength / factor;
        setView (anchor - anchorX / (double) getWidth() * length, length);
    }

    void centreViewAt (float stripX) { setView (stripX / (double) getWidth() - viewLength * 0.5, viewLength); }

    // Quanto del campione passa in un secondo (con il Tono: più alto, più in fretta). Un suono fatto dal codice: il
    // colpo intero dura shapeSeconds (con il Tono già dentro)
    float proportionPerSecond() const
    {
        if (owner.drum.getPadSound (owner.selectedPad) != DrumKit::Sound::sample)
            return (float) (1.0 / std::max (0.001, shapeSeconds));

        const auto sample = owner.drum.getPadSample (owner.selectedPad);

        if (sample == nullptr || sample->audio.getNumSamples() <= 0)
            return 1.0f;

        const auto settings = owner.drum.settingsFor (owner.selectedPad, 1.0f);
        const auto seconds = (double) sample->audio.getNumSamples() / sample->sampleRate;
        return (float) (std::pow (2.0, settings.tuneSemitones / 12.0) / seconds);
    }

    // Da dove parte la sfumatura: il Fade in dall'Inizio, il Fade out dalla Fine (al contrario: scambiati)
    float fadeEdge (bool fadeIn) const
    {
        const auto reversed = value ("reverse") >= 0.5f;
        return fadeIn != reversed ? value ("start") : value ("end");
    }

    // Dove sta la maniglia di una sfumatura (dentro Inizio e Fine)
    float fadeHandle (bool fadeIn) const
    {
        const auto towardsInside = (fadeIn != (value ("reverse") >= 0.5f)) ? 1.0f : -1.0f;
        const auto amount = value (fadeIn ? "attack" : "fadeOut") * proportionPerSecond();
        return juce::jlimit (value ("start"), value ("end"), fadeEdge (fadeIn) + towardsInside * amount);
    }

    static constexpr float handleSize = 10.0f, handleY = 22.0f; // le maniglie stanno sotto l'etichetta Start

    // Il segno vicino al mouse: in alto prima le maniglie rosse delle sfumature, poi Inizio e Fine (entro 8 pixel).
    // L'id del parametro, vuoto se nessuno
    juce::String markerAt (juce::Point<float> position) const
    {
        if (owner.drum.getPadSound (owner.selectedPad) == DrumKit::Sound::none)
            return {};

        if (std::abs (position.y - handleY) <= handleSize)
            for (const auto fadeIn : { true, false })
                if (std::abs (xFor (fadeHandle (fadeIn)) - position.x) <= handleSize * 0.5f + 3.0f)
                    return DrumKit::parameterId (owner.selectedPad, fadeIn ? "attack" : "fadeOut");

        const auto x = position.x;
        juce::String best;
        auto bestDistance = 8.0f;

        for (const auto* name : { "start", "end" })
        {
            const auto distance = std::abs (xFor (value (name)) - x);

            if (distance < bestDistance)
            {
                bestDistance = distance;
                best = DrumKit::parameterId (owner.selectedPad, name);
            }
        }

        return best;
    }

    void paintSample (juce::Graphics& g, juce::Rectangle<float> area)
    {
        const auto sample = owner.drum.getPadSample (owner.selectedPad);

        if (sample == nullptr)
            return;

        const auto start = value ("start"), end = value ("end");
        WaveformDrawing::paintStrip (g, getLocalBounds().removeFromBottom (stripHeight), viewStart, viewLength);

        juce::Graphics::ScopedSaveState clip (g);
        g.reduceClipRegion (area.toNearestInt());
        WaveformDrawing::paintWave (g, *sample, area, viewStart, viewLength, start, end);
        paintMarkers (g, area);

        if (value ("reverse") >= 0.5f)
        {
            g.setColour (SolColours::accentLight);
            g.setFont (juce::FontOptions (11.0f));
            g.drawText (juce::String::fromUTF8 ("\xe2\x97\x80 reversed"), area.reduced (6.0f, 3.0f).removeFromBottom (14.0f).withTrimmedLeft (40.0f),
                        juce::Justification::centredLeft);
        }
    }

    // Inizio e Fine (linee chiare con l'etichetta) e le sfumature (la linea rossa con le maniglie)
    void paintMarkers (juce::Graphics& g, juce::Rectangle<float> area)
    {
        const auto start = value ("start"), end = value ("end");

        // Inizio e Fine: linee chiare con l'etichetta
        g.setFont (juce::FontOptions (11.0f, juce::Font::bold));

        for (auto [position, text, atTop] : { std::tuple { start, "Start", true }, std::tuple { end, "End", false } })
        {
            const auto x = xFor (position);
            g.setColour (SolColours::text);
            g.fillRect (x - 1.0f, area.getY(), 2.0f, area.getHeight());

            const auto labelWidth = atTop ? 38.0f : 28.0f;
            const juce::Rectangle<float> label (atTop ? x : x - labelWidth, atTop ? area.getY() : area.getBottom() - 14.0f, labelWidth, 14.0f);
            g.fillRect (label);
            g.setColour (SolColours::window);
            g.drawText (text, label, juce::Justification::centred);
        }

        // Le sfumature: la linea rossa sale dall'estremità fino alla maniglia, resta in alto, scende alla fine
        {
            const auto top = area.getY() + handleY, bottom = area.getBottom() - 2.0f;
            const auto inEdge = xFor (fadeEdge (true)), inHandle = xFor (fadeHandle (true));
            const auto outEdge = xFor (fadeEdge (false)), outHandle = xFor (fadeHandle (false));
            juce::Path curve;
            curve.startNewSubPath (inEdge, bottom);
            curve.lineTo (inHandle, top);
            curve.lineTo (outHandle, top);
            curve.lineTo (outEdge, bottom);
            g.setColour (SolColours::accentLight.withAlpha (0.25f));
            g.strokePath (curve, juce::PathStrokeType (4.0f));
            g.setColour (SolColours::accentLight);
            g.strokePath (curve, juce::PathStrokeType (1.5f));

            g.setFont (juce::FontOptions (10.0f));

            for (const auto fadeIn : { true, false })
            {
                const auto id = DrumKit::parameterId (owner.selectedPad, fadeIn ? "attack" : "fadeOut");
                const auto x = xFor (fadeHandle (fadeIn));
                const auto active = hovered == id || dragged == id;
                g.setColour (active ? SolColours::text : SolColours::accentLight);
                g.fillRect (juce::Rectangle<float> (handleSize, handleSize).withCentre ({ x, area.getY() + handleY }));

                // Il tempo accanto, se c'è una sfumatura o se la maniglia è sotto il mouse
                const auto seconds = value (fadeIn ? "attack" : "fadeOut");

                if (seconds > 0.0005f || active)
                {
                    const auto text = (fadeIn ? "Fade in " : "Fade out ") + juce::String (juce::roundToInt (seconds * 1000.0f)) + " ms";
                    const auto towardsLeft = fadeIn == (value ("reverse") >= 0.5f);
                    g.setColour (SolColours::accentLight);
                    g.drawText (text, juce::Rectangle<float> (towardsLeft ? x - 96.0f : x + 8.0f, area.getY() + handleY - 6.0f, 88.0f, 12.0f),
                                towardsLeft ? juce::Justification::centredRight : juce::Justification::centredLeft, false);
                }
            }
        }
    }

    // Una colonna per pixel: il colpo intero, dall'inizio a quando si spegne; fuori da Inizio e Fine più scuro
    void paintShape (juce::Graphics& g, juce::Rectangle<float> area)
    {
        juce::Graphics::ScopedSaveState clip (g);
        g.reduceClipRegion (area.toNearestInt());

        const auto length = shape.getNumSamples();
        const auto* data = shape.getReadPointer (0);
        const auto middle = area.getCentreY(), half = area.getHeight() * 0.5f - 3.0f;
        g.setColour (juce::Colour (0xff9aa0aa));

        for (int x = 0; x < getWidth(); ++x)
        {
            const auto from = (int) ((juce::int64) length * x / getWidth());
            const auto count = std::max (1, (int) ((juce::int64) length * (x + 1) / getWidth()) - from);
            const auto range = juce::FloatVectorOperations::findMinAndMax (data + std::min (from, length - 1), std::min (count, length - from));
            const auto high = juce::jlimit (-1.0f, 1.0f, range.getEnd()), low = juce::jlimit (-1.0f, 1.0f, range.getStart());
            g.fillRect ((float) x, middle - high * half, 1.0f, std::max (1.0f, (high - low) * half));
        }

        // Quello che non suona (prima dell'Inizio, dopo la Fine) si scurisce
        const auto start = value ("start"), end = value ("end");
        g.setColour (SolColours::window.withAlpha (0.7f));
        g.fillRect (area.withRight (xFor (start)));
        g.fillRect (area.withLeft (xFor (end)));

        // Quanto dura: tutto, o quello che resta fra Inizio e Fine
        auto text = [] (double seconds) { return seconds < 1.0 ? juce::String (juce::roundToInt (seconds * 1000.0)) + " ms" : juce::String (seconds, 2) + " s"; };
        const auto kept = (double) (end - start) * shapeSeconds;
        g.setColour (SolColours::textDim);
        g.setFont (juce::FontOptions (10.0f));
        g.drawText (end - start < 0.999f ? text (kept) + " of " + text (shapeSeconds) : text (shapeSeconds),
                    area.toNearestInt().reduced (5, 2), juce::Justification::topRight);

        paintMarkers (g, area);
    }

    SolDrumEditor& owner;
    std::array<float, 11> shown { -1.0f };
    juce::AudioBuffer<float> shape { 1, 1 };
    double shapeSeconds = 0.0; // quanto dura il colpo intero di un suono fatto dal codice
    const AudioSample* shownSample = nullptr;

    double viewStart = 0.0, viewLength = 1.0;
    juce::TextButton zoomOutButton { juce::String::fromUTF8 ("\xe2\x88\x92") }, zoomInButton { "+" }, zoomAllButton { "All" };

    juce::String dragged; // l'id del parametro (Inizio, Fine, Fade in, Fade out) che si sta spostando
    juce::String hovered; // quello sotto il mouse
    bool draggingStrip = false, panning = false, dropping = false;
    double panStart = 0.0;
};

//==============================================================================
// ENGINE: un pulsante viola con gli angoli tagliati; ogni tanto ci passa sopra un riflesso di luce, per farsi trovare

class SolDrumEditor::EngineButton final : public juce::Button
{
public:
    EngineButton() : juce::Button ("ENGINE") {}

    // Chiamato dal timer del pannello (30 volte al secondo): ogni 7 secondi il riflesso passa in 0,8 secondi
    void tick()
    {
        ticks = (ticks + 1) % 210;
        const auto shine = ticks < 24 ? (float) ticks / 24.0f : -1.0f;

        if (! juce::exactlyEqual (shine, shimmer))
        {
            shimmer = shine;
            repaint();
        }
    }

    void paintButton (juce::Graphics& g, bool highlighted, bool down) override
    {
        const auto area = getLocalBounds().toFloat().reduced (1.0f);
        const auto cut = 7.0f;
        juce::Path shape;
        shape.startNewSubPath (area.getX() + cut, area.getY());
        shape.lineTo (area.getRight(), area.getY());
        shape.lineTo (area.getRight(), area.getBottom() - cut);
        shape.lineTo (area.getRight() - cut, area.getBottom());
        shape.lineTo (area.getX(), area.getBottom());
        shape.lineTo (area.getX(), area.getY() + cut);
        shape.closeSubPath();

        // Il viola che sfuma nel magenta, con un alone quando il mouse è sopra
        if (highlighted)
        {
            g.setColour (SolColours::violet.withAlpha (0.35f));
            g.strokePath (shape, juce::PathStrokeType (4.0f));
        }

        juce::ColourGradient fill (SolColours::violetDark, area.getX(), 0.0f, SolColours::magenta, area.getRight(), 0.0f, false);
        fill.addColour (0.5, SolColours::violet);
        g.setGradientFill (fill);
        g.fillPath (shape);

        if (down)
        {
            g.setColour (juce::Colours::black.withAlpha (0.25f));
            g.fillPath (shape);
        }

        // Il riflesso: una striscia chiara obliqua che attraversa il pulsante
        if (shimmer >= 0.0f)
        {
            juce::Graphics::ScopedSaveState state (g);
            g.reduceClipRegion (shape);
            const auto x = area.getX() - 30.0f + (area.getWidth() + 60.0f) * shimmer;
            juce::Path band;
            band.addQuadrilateral (x, area.getBottom(), x + 14.0f, area.getBottom(), x + 34.0f, area.getY(), x + 20.0f, area.getY());
            g.setColour (juce::Colours::white.withAlpha (0.55f));
            g.fillPath (band);
        }

        g.setColour (juce::Colours::white);
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold).withKerningFactor (0.3f));
        g.drawText ("ENGINE", area, juce::Justification::centred, false);
    }

private:
    int ticks = 0;
    float shimmer = -1.0f;
};

//==============================================================================

SolDrumEditor::SolDrumEditor (SolDrumProcessor& drumProcessor)
    : AudioProcessorEditor (drumProcessor), drum (drumProcessor)
{
    titleLabel.setText (drum.getName(), juce::dontSendNotification);
    titleLabel.setFont (juce::FontOptions (20.0f, juce::Font::bold));
    titleLabel.setColour (juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible (titleLabel);

    kitLabel.setColour (juce::Label::textColourId, juce::Colour (0xffff9a9e));
    kitLabel.setFont (juce::FontOptions (12.0f));
    addAndMakeVisible (kitLabel);

    loadKitButton.setTooltip ("Ready-made kits (808, 606, 707, 909, Electro, Synthwave, Drum and bass), your saved kits, or a kit file");
    loadKitButton.onClick = [this] { showKitMenu(); };
    savePresetButton.setTooltip ("Save this drum machine as a kit (with your samples): you find it here in Load kit and in the Library, under Instruments");
    savePresetButton.onClick = [this]
    {
        SynthPresets::saveWithDialog (*this, SynthPresets::drumFolder(), [this] { return drum.getStateXml(); });
    };

    engineButton = std::make_unique<EngineButton>();
    engineButton->setTooltip ("ENGINE: build your own drum sounds from scratch, on the selected pad");
    engineButton->setWantsKeyboardFocus (false);
    engineButton->onClick = [this] { openEngine (selectedPad); };
    addAndMakeVisible (*engineButton);

    for (auto* button : { &loadKitButton, &savePresetButton })
    {
        button->setColour (juce::TextButton::buttonColourId, SolColours::accentDark);
        button->setColour (juce::TextButton::textColourOffId, juce::Colour (0xffffd0d2));
        button->setWantsKeyboardFocus (false);
        addAndMakeVisible (*button);
    }

    padGrid = std::make_unique<PadGrid> (*this);
    addAndMakeVisible (*padGrid);

    padLabel.setFont (juce::FontOptions (13.0f, juce::Font::bold));
    padLabel.setMinimumHorizontalScale (0.8f);
    addAndMakeVisible (padLabel);

    reverseButton.setTooltip ("Plays the sample from the end to the start");
    reverseButton.setClickingTogglesState (true);
    reverseButton.setWantsKeyboardFocus (false);
    addChildComponent (reverseButton);

    clearButton.setTooltip ("Removes the sound from the pad (right-click on the pad: another sound, or back to its sound)");
    clearButton.setWantsKeyboardFocus (false);
    clearButton.onClick = [this] { drum.clearPad (selectedPad); updatePadControls(); };
    addAndMakeVisible (clearButton);

    padView = std::make_unique<PadView> (*this);
    addAndMakeVisible (*padView);

    for (auto& knob : padKnobs)
        setUpKnob (knob, {});

    chokeLabel.setText ("Choke", juce::dontSendNotification);
    chokeLabel.setColour (juce::Label::textColourId, SolColours::textDim);
    chokeLabel.setFont (juce::FontOptions (11.0f));
    addAndMakeVisible (chokeLabel);
    chokeBox.addItemList ({ "None", "Group 1", "Group 2", "Group 3", "Group 4" }, 1);
    chokeLabel.setJustificationType (juce::Justification::centredRight);
    chokeBox.setTooltip ("Pads in the same group silence each other (the closed hi-hat stops the open one)");
    chokeBox.setWantsKeyboardFocus (false);
    addAndMakeVisible (chokeBox);

    const std::array<const char*, 3> kitIds { "volume", "drive", "velocity" };
    const std::array<juce::String, 3> kitNames { "Volume", "Drive", juce::String::fromUTF8 ("Vel \xe2\x86\x92 level") };

    for (size_t i = 0; i < kitKnobs.size(); ++i)
    {
        setUpKnob (kitKnobs[i], kitNames[i]);
        kitKnobs[i].slider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 58, 16); // qui c'è spazio di lato
        kitKnobs[i].label.setJustificationType (juce::Justification::centredLeft);
        kitKnobs[i].attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (drum.parameters, kitIds[i], kitKnobs[i].slider);
        auto* parameter = drum.parameters.getParameter (kitIds[i]);
        kitKnobs[i].slider.setDoubleClickReturnValue (true, parameter->convertFrom0to1 (parameter->getDefaultValue()));
    }

    kitKnobs[1].slider.setTooltip ("Drive: dirties and warms up the whole kit (saturation)");

    selectPad (0);
    kitLabel.setText ("Kit: " + drum.getKitName(), juce::dontSendNotification);

    setResizable (true, false);
    setResizeLimits (680, 330, 2400, 1400);
    setSize (800, 330);
    startTimerHz (30);
}

SolDrumEditor::~SolDrumEditor()
{
    stopTimer();
    engineWindow.reset();
}

void SolDrumEditor::openEngine (int pad)
{
    selectPad (pad);

    if (engineWindow == nullptr)
    {
        engineWindow = std::make_unique<DrumEngineWindow> (drum, pad, *this);
        engineWindow->onCloseRequested = [this] { engineWindow.reset(); };
        engineWindow->getView().onPadChosen = [this] (int chosen) { selectPad (chosen); };
    }
    else
    {
        engineWindow->getView().setPad (pad);
    }

    engineWindow->toFront (true);
}

void SolDrumEditor::setUpKnob (Knob& knob, const juce::String& name)
{
    knob.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 54, 14);
    knob.slider.setWantsKeyboardFocus (false);
    addAndMakeVisible (knob.slider);

    knob.label.setText (name, juce::dontSendNotification);
    knob.label.setJustificationType (juce::Justification::centred);
    knob.label.setFont (juce::FontOptions (11.0f));
    knob.label.setColour (juce::Label::textColourId, SolColours::textDim);
    addAndMakeVisible (knob.label);
}

void SolDrumEditor::selectPad (int pad)
{
    selectedPad = juce::jlimit (0, DrumKit::numPads - 1, pad);
    updatePadControls();

    if (engineWindow != nullptr)
        engineWindow->getView().setPad (selectedPad);
}

// Le manopole a destra si agganciano al pad scelto. Per un campione: Semitoni e Cent al posto di Tono e carattere,
// Al contrario, e il Decadimento al massimo vuol dire "suona tutto"
void SolDrumEditor::updatePadControls()
{
    const auto character = drum.getPadCharacterName (selectedPad);
    const auto sound = drum.getPadSound (selectedPad);
    const auto isSample = sound == DrumKit::Sound::sample;
    const auto empty = sound == DrumKit::Sound::none;
    const auto missing = drum.isPadSampleMissing (selectedPad);
    const auto note = "   " + TrackerGrid::noteName (DrumKit::firstNote + selectedPad);

    juce::String description;

    if (isSample)
        description = juce::String::fromUTF8 ("   \xc2\xb7 ") + drum.getPadSample (selectedPad)->describe();
    else if (missing)
        description = " (not found)";
    else if (! empty)
        description = juce::String::fromUTF8 ("   \xc2\xb7 ") + drum.getPadOrigin (selectedPad);

    padLabel.setText (drum.getPadName (selectedPad) + note + description, juce::dontSendNotification);
    padLabel.setColour (juce::Label::textColourId, missing ? SolColours::accentLight : SolColours::text);
    padLabel.setTooltip (isSample || missing ? drum.getPadSampleFile (selectedPad).getFullPathName() : juce::String());

    const std::array<const char*, 9> ids { "level", "pan", "tune", isSample ? "cents" : "character", "attack", "decay", "cutoff", "fadeOut", "release" };
    const std::array<juce::String, 9> names { "Level", "Pan", isSample ? "Semitones" : "Tune",
                                              isSample ? juce::String ("Cents") : (character.isNotEmpty() && ! empty ? character : juce::String ("Character")),
                                              "Fade in", "Decay", "Cutoff", "Fade out", "Release" };

    for (size_t i = 0; i < padKnobs.size(); ++i)
    {
        auto& knob = padKnobs[i];
        const auto id = DrumKit::parameterId (selectedPad, ids[i]);
        auto* parameter = drum.parameters.getParameter (id);

        knob.attachment.reset();
        knob.slider.textFromValueFunction = nullptr;
        knob.label.setText (names[i], juce::dontSendNotification);
        knob.attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (drum.parameters, id, knob.slider);
        knob.slider.setDoubleClickReturnValue (true, parameter->convertFrom0to1 (parameter->getDefaultValue()));
        knob.slider.setTooltip (parameter->getName (60) + " (double-click: initial value)");
        knob.slider.setEnabled (! empty);
    }

    // Fade out per tutti: prima della Fine il suono sfuma (anche il quadratino rosso a destra)
    padKnobs[7].slider.setTooltip ("Fade out: the end of the sound fades away in this time (also the red square on the right)");
    padKnobs[8].slider.setTooltip ("Release: when you let go of the key (or the note in the clip ends) the hit fades in this time. "
                                   "All the way right: One shot, it plays to the end like a real 808");
    padKnobs[4].slider.setTooltip ("Fade in: the hit comes in softly in this time (also the red square on the left)");

    if (isSample)
    {
        // Semitoni a scatti interi (il Cent fa il resto)
        auto& semitones = padKnobs[2].slider;
        semitones.setRange (-24.0, 24.0, 1.0);
        semitones.textFromValueFunction = [] (double value)
        {
            const auto rounded = juce::roundToInt (value);
            return (rounded > 0 ? "+" : "") + juce::String (rounded);
        };
        semitones.updateText();

        // Decadimento tutto a destra: il campione suona intero, senza sfumare
        auto& decay = padKnobs[5].slider;
        auto* decayParameter = drum.parameters.getParameter (DrumKit::parameterId (selectedPad, "decay"));
        decay.textFromValueFunction = [decayParameter] (double value)
        {
            return value >= DrumKit::maxDecaySeconds - 0.01 ? juce::String ("All")
                                                            : decayParameter->getText (decayParameter->convertTo0to1 ((float) value), 0);
        };
        decay.updateText();
        decay.setDoubleClickReturnValue (true, DrumKit::maxDecaySeconds);
        decay.setTooltip ("Decay: the sample fades and dies out in this time (all the way right: plays whole; double-click: all)");
    }

    reverseAttachment.reset();
    reverseAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        drum.parameters, DrumKit::parameterId (selectedPad, "reverse"), reverseButton);
    reverseButton.setVisible (isSample);
    clearButton.setEnabled (! empty || missing);

    chokeAttachment.reset();
    chokeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (
        drum.parameters, DrumKit::parameterId (selectedPad, "choke"), chokeBox);
    chokeBox.setEnabled (! empty);

    shownPadState = currentPadState();
    padGrid->repaint();
    padView->refresh();
    padView->repaint();
}

// Tasto destro su un pad
void SolDrumEditor::showPadMenu (int pad)
{
    const auto sound = drum.getPadSound (pad);
    const auto& builtIn = drum.getPadBuiltIn (pad);
    juce::PopupMenu menu;
    juce::Component::SafePointer<SolDrumEditor> safeThis (this);

    // Sound: tutti i suoni di Sol Drum, macchina per macchina (quello del pad ha la spunta)
    juce::PopupMenu sounds;

    for (const auto& machine : DrumSounds::machines())
    {
        juce::PopupMenu ofMachine;

        for (const auto* each : DrumSounds::soundsOf (machine))
            ofMachine.addItem (each->name, true, each == &builtIn && ! drum.hasOwnSound (pad), [safeThis, pad, each]
            {
                if (safeThis == nullptr)
                    return;

                safeThis->drum.setPadSound (pad, *each);
                safeThis->selectPad (pad);
                safeThis->drum.audition (pad); // lo senti subito
            });

        sounds.addSubMenu (machine, ofMachine, true, nullptr, machine == juce::String (builtIn.machine));
    }

    // I tuoi suoni, fatti con ENGINE e salvati con Save sound
    juce::PopupMenu mine;

    for (const auto& file : DrumSounds::mySounds())
        mine.addItem (file.getFileNameWithoutExtension(), [safeThis, pad, file]
        {
            if (safeThis == nullptr)
                return;

            if (const auto xml = juce::XmlDocument::parse (file); xml != nullptr)
                if (auto custom = DrumSounds::fromXml (*xml))
                {
                    safeThis->drum.setPadCustom (pad, std::move (*custom), true);
                    safeThis->selectPad (pad);
                    safeThis->drum.audition (pad);
                }
        });

    if (mine.getNumItems() == 0)
        mine.addItem ("None yet: make one in ENGINE and press Save sound", false, false, nullptr);

    sounds.addSeparator();
    sounds.addSubMenu ("Mine", mine);

    menu.addItem ("Open in ENGINE", [safeThis, pad] { if (safeThis != nullptr) safeThis->openEngine (pad); });
    menu.addSubMenu ("Sound", sounds);
    menu.addItem ("Load sample...", [safeThis, pad] { if (safeThis != nullptr) safeThis->chooseSampleForPad (pad); });
    menu.addItem ("Clear pad", sound != DrumKit::Sound::none || drum.isPadSampleMissing (pad), false,
                  [safeThis, pad] { if (safeThis != nullptr) { safeThis->drum.clearPad (pad); safeThis->updatePadControls(); } });
    menu.addItem ("Back to its sound (" + juce::String (builtIn.machine) + " " + builtIn.name + ")", drum.hasOwnSound (pad), false,
                  [safeThis, pad] { if (safeThis != nullptr) { safeThis->drum.restorePad (pad); safeThis->updatePadControls(); } });

    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

void SolDrumEditor::chooseSampleForPad (int pad)
{
    const auto current = drum.getPadSampleFile (pad);
    const auto folder = current.getParentDirectory().isDirectory() ? current.getParentDirectory()
                                                                   : juce::File::getSpecialLocation (juce::File::userHomeDirectory);

    fileChooser = FileDialogs::make ("Choose a sample for pad " + juce::String (pad + 1), folder, audioWildcard, this);
    fileChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [safeThis = juce::Component::SafePointer<SolDrumEditor> (this), pad] (const juce::FileChooser& chooser)
    {
        if (safeThis != nullptr && chooser.getResult().existsAsFile())
            safeThis->loadSampleOnPad (pad, chooser.getResult());
    });
}

void SolDrumEditor::loadDroppedOnPad (int pad, const juce::var& description)
{
    // Un suono di ENGINE va sul pad com'è (le manopole ripartono da lui); se no è un campione
    if (auto sound = DrumSounds::fromDragDescription (description))
    {
        drum.setPadCustom (pad, std::move (*sound), true);
        selectPad (pad);
        drum.audition (pad);
        return;
    }

    loadSampleOnPad (pad, LibraryPanel::Drag::fromDescription (description).file);
}

void SolDrumEditor::loadSampleOnPad (int pad, const juce::File& file)
{
    juce::String error;

    if (drum.loadPadSample (pad, file, &error))
    {
        selectPad (pad);
        drum.audition (pad); // lo senti subito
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

void SolDrumEditor::warnAboutMissingSamples()
{
    const auto missing = drum.getMissingSamples();

    if (missing.isEmpty())
        return;

    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::WarningIcon)
                                      .withTitle ("Samples not found")
                                      .withMessage ("The kit uses samples that are no longer there: those pads are silent.\n\n" + missing.joinIntoString ("\n"))
                                      .withButton ("OK", 0)
                                      .withAssociatedComponent (this),
                                  nullptr);
}

void SolDrumEditor::showKitMenu()
{
    juce::PopupMenu menu;
    juce::Component::SafePointer<SolDrumEditor> safeThis (this);

    // I kit già pronti, fatti dei suoni di Sol Drum (quello di adesso ha la spunta)
    menu.addSectionHeader ("Ready-made kits");

    for (const auto& kit : DrumSounds::kits())
    {
        juce::PopupMenu::Item item (kit.name);
        item.setTicked (drum.getKitName() == kit.name);
        item.setAction ([safeThis, &kit]
        {
            if (safeThis == nullptr)
                return;

            safeThis->drum.loadReadyKit (kit);
            safeThis->selectPad (safeThis->selectedPad);
            safeThis->drum.audition (0); // la cassa: lo senti subito
        });
        menu.addItem (item);
    }

    // I tuoi, salvati con Save preset
    menu.addSectionHeader ("Your kits");
    const auto kits = SynthPresets::list (SynthPresets::drumFolder());

    for (const auto& kit : kits)
        menu.addItem (kit.getFileNameWithoutExtension(), [safeThis, kit] { if (safeThis != nullptr) safeThis->loadKitFile (kit); });

    const auto collections = SynthPresets::collections (SynthPresets::drumFolder());

    if (kits.isEmpty() && collections.isEmpty())
        menu.addItem ("None yet: save one with Save preset", false, false, nullptr);

    // Le raccolte (i kit fatti dai campioni scaricati, divisi per genere): un sottomenu ciascuna
    for (const auto& collection : collections)
    {
        juce::PopupMenu inside;
        auto current = false;

        for (const auto& kit : SynthPresets::list (collection))
        {
            const auto isCurrent = drum.getKitName() == kit.getFileNameWithoutExtension();
            current = current || isCurrent;
            inside.addItem (kit.getFileNameWithoutExtension(), true, isCurrent,
                            [safeThis, kit] { if (safeThis != nullptr) safeThis->loadKitFile (kit); });
        }

        menu.addSubMenu (collection.getFileName(), inside, true, nullptr, current);
    }

    menu.addSeparator();
    menu.addItem ("Load a kit file...", [safeThis]
    {
        if (safeThis == nullptr)
            return;

        safeThis->fileChooser = FileDialogs::make ("Load a Sol Drum kit", SynthPresets::drumFolder(), "*.solpreset", safeThis.getComponent());
        safeThis->fileChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                            [safeThis] (const juce::FileChooser& chooser)
        {
            if (safeThis != nullptr && chooser.getResult().existsAsFile())
                safeThis->loadKitFile (chooser.getResult());
        });
    });

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (loadKitButton));
}

void SolDrumEditor::loadKitFile (const juce::File& file)
{
    if (const auto state = SynthPresets::load (file); state != nullptr && drum.setStateXml (*state))
    {
        drum.setKitName (file.getFileNameWithoutExtension());
        selectPad (selectedPad);
        warnAboutMissingSamples();
        return;
    }

    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::WarningIcon)
                                      .withTitle ("Kit not loaded")
                                      .withMessage ("\"" + file.getFileName() + "\" is not a Sol Drum kit.")
                                      .withButton ("OK", 0)
                                      .withAssociatedComponent (this),
                                  nullptr);
}

// Il suono del pad scelto, in breve: quando cambia si rifanno le manopole. Lo stesso calcolo per chi guarda e per chi
// ricorda (se fossero diversi, le manopole si rifarebbero 30 volte al secondo)
juce::String SolDrumEditor::currentPadState() const
{
    return juce::String ((int) drum.getPadSound (selectedPad)) + drum.getPadSampleFile (selectedPad).getFullPathName()
         + juce::String (selectedPad) + drum.getPadBuiltIn (selectedPad).id + drum.getPadName (selectedPad);
}

void SolDrumEditor::timerCallback()
{
    // Il pad scelto ha cambiato suono (un kit, un brano, un campione da fuori): manopole da rifare
    if (currentPadState() != shownPadState)
        updatePadControls();

    padGrid->refresh();
    padView->refresh();
    engineButton->tick();

    const auto kit = "Kit: " + drum.getKitName();

    if (kitLabel.getText() != kit)
        kitLabel.setText (kit, juce::dontSendNotification);
}

void SolDrumEditor::paint (juce::Graphics& g)
{
    g.setGradientFill (SolColours::verticalShade (SolColours::panel, getLocalBounds().toFloat(), 0.06f));
    g.fillAll();

    // La testa rosso scuro con la linea rossa: si riconosce che è uno strumento speciale
    g.setGradientFill (SolColours::verticalShade (headerRed, headerArea.toFloat(), 0.12f));
    g.fillRect (headerArea);
    g.setColour (SolColours::accent);
    g.fillRect (headerArea.getX(), headerArea.getBottom() - 2, headerArea.getWidth(), 2);

    g.setColour (bottomRed);
    g.fillRect (bottomArea);
    g.setColour (headerRed);
    g.fillRect (bottomArea.getX(), bottomArea.getY(), bottomArea.getWidth(), 1);
    g.setColour (juce::Colour (0xffff9a9e));
    g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    g.drawText ("WHOLE KIT", bottomArea.reduced (12, 0).removeFromLeft (130), juce::Justification::centredLeft);

    g.setColour (headerRed);
    g.fillRect (rightArea.getX() - 9, rightArea.getY(), 1, rightArea.getHeight());
}

void SolDrumEditor::resized()
{
    auto area = getLocalBounds();

    headerArea = area.removeFromTop (headerHeight);
    auto header = headerArea.reduced (12, 8).withTrimmedBottom (2);
    titleLabel.setBounds (header.removeFromLeft (110));
    savePresetButton.setBounds (header.removeFromRight (100));
    header.removeFromRight (6);
    loadKitButton.setBounds (header.removeFromRight (86));
    kitLabel.setBounds (header);

    bottomArea = area.removeFromBottom (bottomHeight);
    auto bottom = bottomArea.reduced (12, 4).withTrimmedLeft (130);

    for (auto& knob : kitKnobs)
    {
        auto column = bottom.removeFromLeft (150);
        knob.label.setBounds (column.removeFromTop (14));
        knob.slider.setBounds (column.removeFromLeft (110));
    }

    // ENGINE in basso a destra, al centro dello spazio che resta dopo le manopole del kit
    engineButton->setBounds (bottom.withSizeKeepingCentre (std::min (110, bottom.getWidth()), 30));

    area.reduce (12, 8);
    padGrid->setBounds (area.removeFromLeft (std::min (280, area.getWidth() / 2 - 40)));
    area.removeFromLeft (18);
    rightArea = area;

    // In alto: nome del pad, Al contrario (solo campioni) e Svuota pad
    auto top = area.removeFromTop (22);
    clearButton.setBounds (top.removeFromRight (78));
    top.removeFromRight (6);
    chokeBox.setBounds (top.removeFromRight (82));
    chokeLabel.setBounds (top.removeFromRight (42));
    top.removeFromRight (4);
    reverseButton.setBounds (top.removeFromRight (70));
    top.removeFromRight (6);
    padLabel.setBounds (top);
    area.removeFromTop (4);

    // La forma d'onda prende lo spazio in più; la sua barretta sta tra lei e le manopole
    padView->setBounds (area.removeFromTop (std::max (50, area.getHeight() - 80) + PadView::stripHeight));
    area.removeFromTop (2);

    const auto knobWidth = area.getWidth() / (int) padKnobs.size();

    for (auto& knob : padKnobs)
    {
        auto column = area.removeFromLeft (knobWidth);
        knob.label.setBounds (column.removeFromTop (14));
        knob.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, std::min (58, knobWidth), 14);
        knob.slider.setBounds (column);
    }
}
