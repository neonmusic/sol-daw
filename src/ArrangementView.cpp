#include "ArrangementView.h"
#include "PluginLibrary.h"
#include "CutLanding.h"
#include "TimeStretch.h"
#include "Automation.h"
#include "FileDialogs.h"
#include "AudioSample.h"
#include "AudioClips.h"
#include "ClipEditing.h"
#include "LevelMeter.h"
#include "MidiImport.h"
#include "SolColours.h"
#include "effects/Effects.h"

ArrangementView::ArrangementView (AudioEngine& engineToShow, OpenClip& openClipToUse)
    : engine (engineToShow), openClipRef (openClipToUse)
{
    view.pixelsPerBeat = 12.0; // più battute in vista che nel piano roll
    view.gridStep = Transport::beatsPerBar;
    view.minimumZoom = 0.5;    // fino a più di 400 battute in una schermata

    ruler.setMarkerVisible (false);
    ruler.getRegion = [this]
    {
        return engine.transport.isLooping() ? juce::Range<double> (engine.transport.getLoopStart(), engine.transport.getLoopEnd())
                                            : juce::Range<double>();
    };
    ruler.getPlayhead = [this] { return playheadPosition(); };
    ruler.getCue = [this] { return engine.transport.getCue(); };

    // Clic sul righello: si ascolta da lì (anche mentre suona: salta lì). Libero; con Shift all'inizio della battuta
    ruler.setTooltip ("Click: play from here (Shift: from the start of the bar). Drag down to zoom in, up to zoom out, "
                      "left and right to move. Red loop edges: drag them. Right-click: more options");

    // Trascinando sul righello: su e giù lo zoom (attorno al punto preso), destra e sinistra si scorre
    ruler.onDragView = [this] (float down, float right, float anchorX)
    {
        view.zoom (std::pow (1.012, (double) down), anchorX);
        view.scrollTo (view.firstVisibleBeat - right / view.pixelsPerBeat);
        clampScroll();
        updateScrollBars();
        repaint();
    };
    ruler.onClicked = [this] (double beat, bool popup, bool shift)
    {
        if (popup)
        {
            const auto bar = std::round (beat / Transport::beatsPerBar) * Transport::beatsPerBar; // la battuta più vicina
            juce::PopupMenu menu;
            menu.addItem ("Play from here", [this, beat] { engine.transport.setCue (beat); repaint(); });
            menu.addItem ("Go to the start of the song", [this] { goToStart(); });
            menu.addItem ("Go to the end of the song", [this] { goToEnd(); });
            menu.addItem ("Show the whole song", [this] { showWholeSong(); });
            menu.addSeparator();
            menu.addItem ("Loop starts here", [this, bar] { setLoopEdge (false, bar); });
            menu.addItem ("Loop ends here", [this, bar] { setLoopEdge (true, bar); });
            menu.addSeparator();

            if (engine.structure.visible)
                menu.addItem ("Hide song structure", [this] { structureLane.hide(); });
            else
                menu.addItem ("Show song structure (Intro, Verse, Drop...)", [this] { structureLane.show(); });

            if (engine.tempoLaneVisible)
                menu.addItem ("Hide the tempo lane", [this] { tempoLane.hide(); });
            else
                menu.addItem ("Show the tempo lane (tempo changes)", [this] { tempoLane.show(); });

            menu.addItem ("Add a tempo change here", editingEnabled && beat > 0.0, false, [this, beat]
            {
                tempoLane.show();
                tempoLane.addChangeAt (beat);
            });

            // Fase 3 del tempo: questa battuta (la più vicina) sul taglio del video più vicino a lei
            if (! engine.picture.isEmpty())
            {
                const auto cuts = CutLanding::cutsOnSong (engine.picture);
                const auto barNumber = std::max (2, (int) std::round (beat / Transport::beatsPerBar) + 1);
                const auto barSeconds = engine.transport.secondsAt ((barNumber - 1) * (double) Transport::beatsPerBar);
                juce::PopupMenu landing;

                if (cuts.empty())
                {
                    menu.addItem ("Land this bar on a video cut (the video has no cuts)", false, false, [] {});
                }
                else
                {
                    const auto nearest = *std::min_element (cuts.begin(), cuts.end(), [barSeconds] (double a, double b)
                                                            { return std::abs (a - barSeconds) < std::abs (b - barSeconds); });
                    const auto tempo = engine.transport.getTempoMap();
                    CutLanding::addToMenu (landing, *tempo, nearest, barNumber, editingEnabled,
                                           [this] (std::vector<TempoMap::Point> points) { tempoLane.setPoints (std::move (points)); });
                    menu.addSubMenu ("Land bar " + juce::String (barNumber) + " on the nearest video cut", landing, editingEnabled);
                }
            }

            menu.addSeparator();
            menu.addItem ("Import video...", [this] { if (onImportVideoRequested != nullptr) onImportVideoRequested(); });

            if (! engine.picture.isEmpty())
            {
                menu.addItem ("Show the video monitor", [this] { if (onShowVideoMonitor != nullptr) onShowVideoMonitor(); });
                menu.addItem ("Import the video's audio as a guide track", engine.picture.info.hasAudio, false, [this] { pictureLane.importAudio(); });
                menu.addItem ("Export video with the mix...", [this] { if (onExportVideoRequested != nullptr) onExportVideoRequested(); });
            }

            menu.addItem ("Timecode on the ruler", true, engine.picture.timecodeRuler, [this]
            {
                engine.picture.timecodeRuler = ! engine.picture.timecodeRuler;
                ruler.repaint();
            });

            if (! engine.picture.isEmpty())
                menu.addItem (engine.picture.visible ? "Hide the picture lane" : "Show the picture lane", [this]
                {
                    engine.picture.visible = ! engine.picture.visible;
                    resized();
                    repaint();
                });

            menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
            return;
        }

        engine.transport.setCue (shift ? snapToBarFloor (beat) : beat);
        repaint();
    };

    // Il timecode sul righello (se acceso): quello del video, o il tempo del brano se non c'è un video
    ruler.timecodeAt = [this] (double beat) -> juce::String
    {
        if (! engine.picture.timecodeRuler)
            return {};

        const auto seconds = engine.transport.secondsAt (beat);
        const auto& picture = engine.picture;

        if (picture.isEmpty() || picture.info.fps <= 0.0)
        {
            const auto whole = (int) std::floor (seconds + 1.0e-6);
            return juce::String (whole / 60) + ":" + juce::String (whole % 60).paddedLeft ('0', 2);
        }

        const auto t = seconds - picture.startSeconds;
        return (t < -1.0e-6 ? "-" : "") + Video::timecode (std::abs (t), picture.info.fps);
    };

    // I bordi del loop si trascinano: alla battuta; con Shift al battito
    ruler.onRegionStartDragged = [this] (double beat) { setLoopEdge (false, snapLoopEdge (beat)); };
    ruler.onRegionEndDragged = [this] (double beat) { setLoopEdge (true, snapLoopEdge (beat)); };
    addAndMakeVisible (ruler);

    // La struttura del brano: si apre dal tasto destro sul righello
    structureLane.onLayoutChanged = [this] { resized(); repaint(); };
    structureLane.getPlayhead = [this] { return playheadPosition(); };
    structureLane.canEdit = [this] { return editingEnabled; };
    structureLane.askForName = [this] (const juce::String& title, const juce::String& current, std::function<void (juce::String)> onName)
    {
        askForName (title, current, std::move (onName));
    };
    structureLane.onLoop = [this] (double start, double end)
    {
        constexpr double maxLoopBeats = 64.0 * Transport::beatsPerBar;
        engine.transport.setLoopStart (start);
        engine.transport.setLoop (true, std::clamp (end - start, 1.0, maxLoopBeats));

        if (onLoopChanged != nullptr)
            onLoopChanged();

        repaint();
    };
    addChildComponent (structureLane);

    // I cambi di tempo: si apre dal tasto destro sul righello o sulla casella BPM
    tempoLane.onLayoutChanged = [this] { resized(); repaint(); };
    tempoLane.getPlayhead = [this] { return playheadPosition(); };
    tempoLane.canEdit = [this] { return editingEnabled; };
    tempoLane.onTempoChanged = [this]
    {
        repaint(); // il timecode del righello, il video, le forme d'onda

        if (onTempoChanged != nullptr)
            onTempoChanged();
    };
    addChildComponent (tempoLane);

    // Il video del brano: si importa dal menu File o dal tasto destro sul righello
    pictureLane.onLayoutChanged = [this] { resized(); repaint(); };
    pictureLane.getPlayhead = [this] { return playheadPosition(); };
    pictureLane.canEdit = [this] { return editingEnabled; };
    pictureLane.onImportRequested = [this] { if (onImportVideoRequested != nullptr) onImportVideoRequested(); };
    pictureLane.onShowMonitor = [this] { if (onShowVideoMonitor != nullptr) onShowVideoMonitor(); };
    pictureLane.onExportRequested = [this] { if (onExportVideoRequested != nullptr) onExportVideoRequested(); };
    pictureLane.onSetTempo = [this] (std::vector<TempoMap::Point> points) { tempoLane.setPoints (std::move (points)); };

    // L'audio del video: una traccia audio nuova, in fondo, con la clip guida allineata al video (suona com'è)
    pictureLane.onGuideAudioReady = [this] (std::shared_ptr<const AudioSample> sample)
    {
        addTrack (true);

        if (! engine.getSelectedTrack().isAudio)
            return; // non si poteva aggiungere (stai registrando)

        auto& track = engine.getSelectedTrack();
        track.midi.name = "Picture audio";
        const auto start = engine.transport.beatAt (engine.picture.startSeconds);
        auto clip = AudioClips::makeClip (std::move (sample), start, engine.transport.tempoAt (start));
        clip.name = Video::guideClipName;
        clip.followTempo = false;
        addClip (track.midi.getId(), std::move (clip));
        pictureLane.alignGuide();
    };
    addChildComponent (pictureLane);

    addTrackButton.setTooltip ("Add a MIDI track (Ctrl+T)");
    addTrackButton.setWantsKeyboardFocus (false);
    addTrackButton.onClick = [this] { addTrack(); };
    addAndMakeVisible (addTrackButton);

    addAudioTrackButton.setTooltip ("Add an audio track (Ctrl+Shift+T): drag audio files onto it");
    addAudioTrackButton.setWantsKeyboardFocus (false);
    addAudioTrackButton.onClick = [this] { addTrack (true); };
    addAndMakeVisible (addAudioTrackButton);

    for (auto* scrollBar : { &horizontalScroll, &verticalScroll })
    {
        scrollBar->setAutoHide (false);
        scrollBar->setWantsKeyboardFocus (false);
        scrollBar->addListener (this);
        addAndMakeVisible (*scrollBar);
    }

    startTimerHz (30);
}

ArrangementView::~ArrangementView()
{
    stopTimer();
    horizontalScroll.removeListener (this);
    verticalScroll.removeListener (this);
}

void ArrangementView::importVideo (const juce::File& file)
{
    pictureLane.importVideo (file);
}

void ArrangementView::refresh()
{
    pictureLane.refresh();
    resized(); // la corsia della struttura, se il brano l'aveva aperta
    clampScroll();
    updateScrollBars();
    repaint();
}

void ArrangementView::setEditingEnabled (bool shouldBeEnabled)
{
    editingEnabled = shouldBeEnabled;
    addTrackButton.setEnabled (shouldBeEnabled);
    addAudioTrackButton.setEnabled (shouldBeEnabled);
}

//==============================================================================
// Geometria

// Una traccia di un gruppo chiuso non si vede: alta zero
int ArrangementView::heightOf (int index) const
{
    if (! juce::isPositiveAndBelow (index, engine.getNumTracks()))
        return trackHeight;

    const auto group = engine.getTrack (index).group.load();

    if (engine.isGroup (group) && ! engine.getGroup (group).open)
        return 0;

    return juce::jlimit (trackHeight, maxTrackHeight, engine.getTrack (index).height);
}

// Il gruppo ha la sua riga sopra la prima delle sue tracce
int ArrangementView::groupStartingAt (int index) const
{
    if (! juce::isPositiveAndBelow (index, engine.getNumTracks()))
        return -1;

    const auto group = engine.getTrack (index).group.load();

    if (! engine.isGroup (group))
        return -1;

    for (int i = 0; i < index; ++i)
        if (engine.getTrack (i).group.load() == group)
            return -1;

    return group;
}

int ArrangementView::tracksHeight() const
{
    auto total = 0;

    for (int i = 0; i < engine.getNumTracks(); ++i)
    {
        total += heightOf (i) + automationHeightOf (i);

        if (const auto group = groupStartingAt (i); group >= 0)
            total += trackHeight + groupLanesHeight (group);
    }

    return total;
}

int ArrangementView::contentHeight() const
{
    return tracksHeight() + busBandHeight();
}

int ArrangementView::trackTop (int index) const
{
    auto top = laneArea.getY() - scrollY;

    for (int i = 0; i < engine.getNumTracks(); ++i)
    {
        if (const auto group = groupStartingAt (i); group >= 0)
            top += trackHeight + groupLanesHeight (group); // la riga del gruppo e le sue corsie

        if (i == index)
            break;

        top += heightOf (i) + automationHeightOf (i);
    }

    return top;
}

// Le corsie di automazione che si vedono sotto la traccia (non se la traccia è nascosta in un gruppo chiuso), sotto
// la riga del gruppo (anche chiuso) o nella fascia in fondo (ritorni e Master)
std::vector<int> ArrangementView::visibleLanes (int index) const
{
    std::vector<int> lanes;
    const auto* holder = lanesOf (index);

    if (holder == nullptr || (juce::isPositiveAndBelow (index, engine.getNumTracks()) && heightOf (index) == 0))
        return lanes;

    const auto& automation = holder->getAutomation();

    for (size_t k = 0; k < automation.size(); ++k)
        if (automation[k].visible)
            lanes.push_back ((int) k);

    return lanes;
}

int ArrangementView::automationHeightOf (int index) const
{
    return (int) visibleLanes (index).size() * automationHeight;
}

juce::Rectangle<int> ArrangementView::automationRow (int index, int lane) const
{
    const auto lanes = visibleLanes (index);
    const auto row = (int) (std::find (lanes.begin(), lanes.end(), lane) - lanes.begin());
    const auto top = index >= returnOwnerBase ? busHeaderTop (index) + busHeaderHeight // ritorni e Master
                   : index >= groupOwnerBase  ? groupTop (index - groupOwnerBase) + trackHeight
                                              : trackTop (index) + heightOf (index);
    return { headerArea.getX(), top + row * automationHeight, laneArea.getRight() - headerArea.getX(), automationHeight };
}

std::pair<int, int> ArrangementView::automationAt (float y) const
{
    for (const auto owner : automationOwners())
        for (const auto lane : visibleLanes (owner))
            if (const auto row = automationRow (owner, lane); y >= (float) row.getY() && y < (float) row.getBottom())
                return { owner, lane };

    return { -1, -1 };
}

//==============================================================================
// Chi ha le corsie: tracce, gruppi, ritorni, Master

std::vector<int> ArrangementView::automationOwners() const
{
    std::vector<int> owners;

    for (int i = 0; i < engine.getNumTracks(); ++i)
        owners.push_back (i);

    for (int g = 0; g < AudioEngine::maxGroups; ++g)
        if (engine.isGroup (g))
            owners.push_back (groupOwnerBase + g);

    for (const auto owner : busOwners())
        owners.push_back (owner);

    return owners;
}

std::vector<int> ArrangementView::busOwners() const
{
    std::vector<int> owners;

    for (int r = 0; r < engine.getNumReturns(); ++r)
        owners.push_back (returnOwnerBase + r);

    owners.push_back (masterOwner);
    return owners;
}

MidiTrack* ArrangementView::lanesOf (int owner) const
{
    if (juce::isPositiveAndBelow (owner, engine.getNumTracks()))
        return &engine.getTrack (owner).midi;

    if (owner == masterOwner)
        return engine.masterLanes.get();

    if (owner >= returnOwnerBase)
        return juce::isPositiveAndBelow (owner - returnOwnerBase, engine.getNumReturns()) ? engine.getReturn (owner - returnOwnerBase).lanes.get() : nullptr;

    if (owner >= groupOwnerBase)
        return engine.isGroup (owner - groupOwnerBase) ? engine.getGroup (owner - groupOwnerBase).lanes.get() : nullptr;

    return nullptr;
}

std::optional<Automation::Target> ArrangementView::targetOf (int owner) const
{
    if (lanesOf (owner) == nullptr)
        return std::nullopt;

    if (juce::isPositiveAndBelow (owner, engine.getNumTracks()))
        return Automation::of (engine, engine.getTrack (owner));

    if (owner == masterOwner)
        return Automation::ofMaster (engine);

    if (owner >= returnOwnerBase)
        return Automation::ofReturn (engine, owner - returnOwnerBase);

    return Automation::ofGroup (engine, owner - groupOwnerBase);
}

int ArrangementView::ownerOfLanes (int lanesId) const
{
    if (const auto index = engine.indexOfTrack (lanesId); index >= 0)
        return index;

    if (lanesId == AudioEngine::masterLanesId)
        return masterOwner;

    for (int r = 0; r < engine.getNumReturns(); ++r)
        if (lanesId == AudioEngine::returnLanesId (r))
            return returnOwnerBase + r;

    for (int g = 0; g < AudioEngine::maxGroups; ++g)
        if (lanesId == AudioEngine::groupLanesId (g) && engine.isGroup (g))
            return groupOwnerBase + g;

    return -1;
}

juce::uint32 ArrangementView::ownerColour (int owner) const
{
    if (juce::isPositiveAndBelow (owner, engine.getNumTracks()))
        return automationColour (engine.getTrack (owner).midi);

    if (owner == masterOwner)
        return SolColours::violet.getARGB();

    if (owner >= returnOwnerBase)
        return SolColours::magenta.getARGB();

    return engine.getGroup (owner - groupOwnerBase).colour;
}

juce::String ArrangementView::ownerTitle (int owner) const
{
    if (owner == masterOwner)
        return "MASTER";

    if (owner >= returnOwnerBase)
    {
        auto& returnTrack = engine.getReturn (owner - returnOwnerBase);
        auto title = "RETURN " + AudioEngine::returnLetter (owner - returnOwnerBase);

        // Il nome del ritorno, o (se non ne ha) il primo dei suoi effetti
        if (returnTrack.name.isNotEmpty())
            title << juce::String::fromUTF8 (" Â· ") << returnTrack.name.toUpperCase();
        else if (! returnTrack.effects.getSlots().empty())
            title << juce::String::fromUTF8 (" Â· ") << Effects::nameOf (returnTrack.effects.getSlots().front()->type).toUpperCase();

        return title;
    }

    if (owner >= groupOwnerBase)
        return "GROUP: " + engine.getGroup (owner - groupOwnerBase).name.toUpperCase();

    return engine.getTrack (owner).midi.name;
}

int ArrangementView::groupLanesHeight (int group) const
{
    return (int) visibleLanes (groupOwnerBase + group).size() * automationHeight;
}

int ArrangementView::busBandHeight() const
{
    auto total = 0;

    for (const auto owner : busOwners())
        if (const auto lanes = visibleLanes (owner); ! lanes.empty())
            total += busHeaderHeight + (int) lanes.size() * automationHeight;

    return total > 0 ? total + busGap : 0;
}

int ArrangementView::busHeaderTop (int owner) const
{
    auto top = laneArea.getY() - scrollY + tracksHeight() + busGap;

    for (const auto each : busOwners())
    {
        const auto lanes = visibleLanes (each);

        if (lanes.empty())
            continue;

        if (each == owner)
            return top;

        top += busHeaderHeight + (int) lanes.size() * automationHeight;
    }

    return -10000;
}

int ArrangementView::busAt (float y) const
{
    for (const auto owner : busOwners())
        if (! visibleLanes (owner).empty())
            if (const auto top = (float) busHeaderTop (owner); y >= top && y < top + (float) busHeaderHeight)
                return owner;

    return -1;
}

// La riga con il nome di un ritorno o del Master, in cima alle sue corsie (come la riga di un gruppo)
void ArrangementView::paintBusHeader (juce::Graphics& g, int owner)
{
    const auto row = juce::Rectangle<int> (headerArea.getX(), busHeaderTop (owner), laneArea.getRight() - headerArea.getX(), busHeaderHeight);
    g.setGradientFill (SolColours::verticalShade (SolColours::raised, row.toFloat()));
    g.fillRect (row);
    g.setColour (juce::Colour (ownerColour (owner)));
    g.fillRect (row.withWidth (3));
    g.setColour (SolColours::accent);
    g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
    g.drawText (ownerTitle (owner), row.withWidth (headerArea.getWidth()).reduced (10, 0), juce::Justification::centredLeft, true);
    g.setColour (SolColours::textDim);
    g.setFont (juce::FontOptions (10.0f));
    g.drawText ("right-click: automation", row.withLeft (laneArea.getX()).reduced (10, 0), juce::Justification::centredLeft, false);
    g.setColour (SolColours::outline);
    g.drawHorizontalLine (row.getBottom() - 1, (float) row.getX(), (float) row.getRight());
}

// Le corsie di un ritorno o del Master: le manopole del canale e degli effetti, ognuna si mostra o si nasconde
void ArrangementView::addBusAutomationItems (juce::PopupMenu& menu)
{
    for (const auto owner : busOwners())
    {
        auto* holder = lanesOf (owner);

        if (holder == nullptr)
            continue;

        const auto title = owner == masterOwner ? juce::String ("Master")
                                                : "Return " + AudioEngine::returnLetter (owner - returnOwnerBase);
        const auto lanesId = holder->getId();
        menu.addSubMenu ("Automation: " + title, parametersMenu (lanesId, [this, lanesId] (const juce::String& id)
        {
            if (auto* lanes = engine.findLanes (lanesId))
                for (const auto& lane : lanes->getAutomation())
                    if (lane.parameter == id)
                        return lane.visible;

            return false;
        }, [this, lanesId] (const juce::String& id) { toggleAutomationLane (lanesId, id); }), editingEnabled);
    }
}

void ArrangementView::showBusMenu (int owner)
{
    auto* holder = lanesOf (owner);

    if (holder == nullptr)
        return;

    const auto lanesId = holder->getId();
    juce::PopupMenu menu;
    menu.addSectionHeader (ownerTitle (owner));
    menu.addSubMenu ("Automation", parametersMenu (lanesId, [this, lanesId] (const juce::String& id)
    {
        if (auto* lanes = engine.findLanes (lanesId))
            for (const auto& lane : lanes->getAutomation())
                if (lane.parameter == id)
                    return lane.visible;

        return false;
    }, [this, lanesId] (const juce::String& id) { toggleAutomationLane (lanesId, id); }), editingEnabled);
    menu.addItem ("Hide all its lanes (the curves stay)", [this, lanesId]
    {
        changeAutomation (ownerOfLanes (lanesId), [] (AutomationList& automation)
        {
            for (auto& lane : automation)
            {
                lane.visible = false;
                lane.writing = false;
            }
        }, false);
    });
    menu.showMenuAsync (juce::PopupMenu::Options());
}

int ArrangementView::groupTop (int group) const
{
    for (int i = 0; i < engine.getNumTracks(); ++i)
        if (groupStartingAt (i) == group)
            return trackTop (i) - trackHeight - groupLanesHeight (group);

    return -10000;
}

juce::Rectangle<int> ArrangementView::groupHeaderBounds (int group) const
{
    return { headerArea.getX(), groupTop (group), headerArea.getWidth(), trackHeight };
}

int ArrangementView::groupAt (float y) const
{
    for (int g = 0; g < AudioEngine::maxGroups; ++g)
        if (engine.isGroup (g))
            if (const auto top = (float) groupTop (g); y >= top && y < top + (float) trackHeight)
                return g;

    return -1;
}

juce::Rectangle<int> ArrangementView::headerBounds (int index) const
{
    return { headerArea.getX(), trackTop (index), headerArea.getWidth(), heightOf (index) };
}

juce::Rectangle<int> ArrangementView::headerRow (int index) const
{
    return headerBounds (index).withHeight (trackHeight);
}

// Da destra: meter, synth, pallino, S, M; il nome prende il resto. Su una traccia alta stanno nella prima riga
juce::Rectangle<int> ArrangementView::meterBounds (int index) const
{
    return headerRow (index).removeFromRight (8).withSizeKeepingCentre (4, trackHeight - 10);
}

juce::Rectangle<int> ArrangementView::synthButtonBounds (int index) const
{
    return headerRow (index).withTrimmedRight (8).removeFromRight (30).withSizeKeepingCentre (22, 18);
}

juce::Rectangle<int> ArrangementView::soloButtonBounds (int index) const
{
    return headerRow (index).withTrimmedRight (60).removeFromRight (20).withSizeKeepingCentre (18, 16);
}

juce::Rectangle<int> ArrangementView::muteButtonBounds (int index) const
{
    return headerRow (index).withTrimmedRight (80).removeFromRight (20).withSizeKeepingCentre (18, 16);
}

juce::Rectangle<int> ArrangementView::toggleMute (int index)
{
    auto& channel = engine.getTrack (index).channel;
    channel.setMuted (! channel.isMuted());
    repaint (headerArea);
    return muteButtonBounds (index);
}

juce::Rectangle<int> ArrangementView::armButtonBounds (int index) const
{
    return headerRow (index).withTrimmedRight (38).removeFromRight (22).withSizeKeepingCentre (18, 18);
}

int ArrangementView::trackIndexAt (float y) const
{
    auto top = (float) (laneArea.getY() - scrollY);

    for (int i = 0; i < engine.getNumTracks(); ++i)
    {
        if (const auto group = groupStartingAt (i); group >= 0)
            top += (float) (trackHeight + groupLanesHeight (group)); // la riga del gruppo (e le sue corsie) non è una traccia

        const auto bottom = top + (float) heightOf (i);

        if (y >= top && y < bottom)
            return i;

        top = bottom + (float) automationHeightOf (i); // sotto la traccia, le sue corsie di automazione
    }

    return -1;
}

int ArrangementView::resizeEdgeAt (juce::Point<int> point) const
{
    if (! headerArea.contains (point))
        return -1;

    for (int i = 0; i < engine.getNumTracks(); ++i)
        if (heightOf (i) > 0 && std::abs (point.y - headerBounds (i).getBottom()) <= 3)
            return i;

    return -1;
}

double ArrangementView::beatAt (float x) const
{
    return view.xToBeat (x - (float) laneArea.getX());
}

float ArrangementView::xForBeat (double beat) const
{
    return (float) laneArea.getX() + view.beatToX (beat);
}

const Clip* ArrangementView::clipAt (int trackIndex, double beat) const
{
    for (const auto& clip : engine.getTrack (trackIndex).midi.getClips())
        if (clip.contains (beat))
            return &clip;

    return nullptr;
}

// Mentre suona la posizione; da fermo il punto da cui ripartirà (scelto sul righello)
double ArrangementView::playheadPosition() const
{
    return engine.transport.isPlaying() ? engine.transport.getPositionInBeats() : engine.transport.getCue();
}

double ArrangementView::snapLoopEdge (double beat)
{
    const auto step = juce::ModifierKeys::currentModifiers.isShiftDown() ? 1.0 : (double) Transport::beatsPerBar;
    return std::max (0.0, std::round (beat / step) * step);
}

// Sposta un bordo del loop (l'altro resta fermo); il loop si accende e resta lungo da un battito a 64 battute
void ArrangementView::setLoopEdge (bool end, double beat)
{
    constexpr double maxLoopBeats = 64.0 * Transport::beatsPerBar;
    auto& transport = engine.transport;
    const auto start = transport.getLoopStart(), finish = transport.getLoopEnd();

    if (end)
    {
        transport.setLoop (true, std::clamp (beat - start, 1.0, maxLoopBeats));
    }
    else
    {
        const auto newStart = std::clamp (beat, std::max (0.0, finish - maxLoopBeats), finish - 1.0);
        transport.setLoopStart (newStart);
        transport.setLoop (true, finish - newStart);
    }

    if (onLoopChanged != nullptr)
        onLoopChanged();

    repaint();
}

// Lo zoom che fa stare tutto il brano nella larghezza: fino alla fine dell'ultimo clip (o della struttura), con un
// po' di spazio dopo; almeno 16 battute
void ArrangementView::showWholeSong()
{
    auto end = 16.0 * Transport::beatsPerBar;

    for (int i = 0; i < engine.getNumTracks(); ++i)
        for (const auto& clip : engine.getTrack (i).midi.getClips())
            end = std::max (end, clip.end());

    end = std::max (end, (double) engine.structure.endBar() * Transport::beatsPerBar);
    view.pixelsPerBeat = std::clamp ((double) laneArea.getWidth() / (end * 1.05), view.minimumZoom, TimelineView::maxPixelsPerBeat);
    view.scrollTo (0.0);
    clampScroll();
    updateScrollBars();
    repaint();
}

void ArrangementView::goToStart()
{
    engine.transport.setCue (0.0);

    if (view.firstVisibleBeat > 0.0)
    {
        view.scrollTo (0.0);
        clampScroll();
        updateScrollBars();
    }

    repaint();
}

double ArrangementView::songEndBeat() const
{
    auto end = 0.0;

    for (int i = 0; i < engine.getNumTracks(); ++i)
        for (const auto& clip : engine.getTrack (i).midi.getClips())
            end = std::max (end, clip.end());

    if (! engine.picture.isEmpty())
        end = std::max (end, engine.transport.beatAt (engine.picture.endSeconds()));

    return end;
}

void ArrangementView::goToEnd()
{
    const auto end = songEndBeat();
    engine.transport.setCue (end);

    // Se la fine non si vede, la vista la porta a tre quarti della larghezza
    const auto visible = view.visibleBeats (laneArea.getWidth());

    if (end < view.firstVisibleBeat || end > view.firstVisibleBeat + visible)
    {
        view.scrollTo (std::max (0.0, end - visible * 0.75));
        clampScroll();
        updateScrollBars();
    }

    repaint();
}

double ArrangementView::snapToBarFloor (double beat)
{
    return std::floor (beat / Transport::beatsPerBar + 1.0e-9) * Transport::beatsPerBar;
}

//==============================================================================
// Disegno

void ArrangementView::paint (juce::Graphics& g)
{
    g.fillAll (SolColours::panel);

    {
        juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (headerArea.getUnion (laneArea));

        for (int i = 0; i < engine.getNumTracks(); ++i)
        {
            if (const auto group = groupStartingAt (i); group >= 0)
            {
                paintGroup (g, group);

                for (const auto lane : visibleLanes (groupOwnerBase + group))
                    paintAutomation (g, groupOwnerBase + group, lane);
            }

            if (heightOf (i) > 0)
            {
                paintHeader (g, i);
                paintLane (g, i);

                for (const auto lane : visibleLanes (i))
                    paintAutomation (g, i, lane);
            }
        }

        // In fondo, la fascia dei ritorni e del Master (solo quelli con le corsie)
        if (busBandHeight() > 0)
        {
            const auto top = laneArea.getY() - scrollY + tracksHeight();
            g.setColour (SolColours::window);
            g.fillRect (headerArea.getX(), top, laneArea.getRight() - headerArea.getX(), busGap);
            g.setColour (SolColours::outline);
            g.drawHorizontalLine (top + busGap - 1, (float) headerArea.getX(), (float) laneArea.getRight());

            for (const auto owner : busOwners())
            {
                const auto lanes = visibleLanes (owner);

                if (lanes.empty())
                    continue;

                paintBusHeader (g, owner);

                for (const auto lane : lanes)
                    paintAutomation (g, owner, lane);
            }
        }
    }

    {
        juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (laneArea);
        TimelineRuler::paintPlayhead (g, view, playheadPosition(), laneArea);
    }

    paintDrop (g);

    // Il rettangolo che prende i clip
    if (selectingArea && areaMoved)
    {
        const auto area = juce::Rectangle<float> (areaStart, areaEnd);
        g.setColour (SolColours::violet.withAlpha (0.12f));
        g.fillRect (area);
        g.setColour (SolColours::violet.withAlpha (0.8f));
        g.drawRect (area, 1.0f);
    }

    // Spostando una traccia: la linea dove andrà
    if (movingTrack && movingTo >= 0)
    {
        const auto y = movingTo < engine.getNumTracks() ? headerBounds (movingTo).getY()
                                                        : trackTop (engine.getNumTracks() - 1) + heightOf (engine.getNumTracks() - 1)
                                                              + automationHeightOf (engine.getNumTracks() - 1);
        g.setColour (SolColours::accentLight);
        g.fillRect (headerArea.getX(), y - 1, laneArea.getRight() - headerArea.getX(), 3);
    }

    g.setColour (SolColours::window);
    g.drawVerticalLine (headerArea.getRight() - 1, (float) headerArea.getY(), (float) headerArea.getBottom());
}

// La riga di un gruppo: triangolino (aperto o chiuso), nome, M, S e il meter del gruppo; nella
// corsia, chiuso, i clip delle sue tracce in piccolo (una riga sottile per traccia)
void ArrangementView::paintGroup (juce::Graphics& g, int groupIndex)
{
    auto& group = engine.getGroup (groupIndex);
    const auto colour = juce::Colour (group.colour);
    const auto header = groupHeaderBounds (groupIndex);
    const auto members = engine.getGroupMembers (groupIndex);

    const auto body = header.reduced (0, 1).toFloat();
    g.setGradientFill (SolColours::verticalShade (SolColours::raisedLight, body));
    g.fillRect (body);
    g.setColour (colour);
    g.fillRect (header.reduced (0, 1).removeFromLeft (3));

    // Il triangolino
    const auto arrow = juce::Rectangle<float> (8.0f, (float) header.getCentreY() - 5.0f, 10.0f, 10.0f);
    juce::Path triangle;

    if (group.open)
        triangle.addTriangle (arrow.getX(), arrow.getY() + 2.0f, arrow.getRight(), arrow.getY() + 2.0f, arrow.getCentreX(), arrow.getBottom() - 1.0f);
    else
        triangle.addTriangle (arrow.getX() + 2.0f, arrow.getY(), arrow.getX() + 2.0f, arrow.getBottom(), arrow.getRight() - 1.0f, arrow.getCentreY());

    g.setColour (colour.brighter (0.5f));
    g.fillPath (triangle);

    g.setColour (SolColours::text);
    g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
    g.drawText (group.name, header.withTrimmedLeft (24).withTrimmedRight (104), juce::Justification::centredLeft, true);

    const auto paintToggle = [&g] (juce::Rectangle<int> area, const char* letter, bool on, juce::Colour onColour, juce::Colour onText)
    {
        const auto box = area.toFloat();
        g.setColour (on ? onColour : SolColours::window);
        g.fillRect (box);
        g.setColour (on ? onColour : SolColours::outline);
        g.drawRect (box, 1.0f);
        g.setColour (on ? onText : SolColours::textDim);
        g.setFont (juce::FontOptions (11.0f));
        g.drawText (letter, area, juce::Justification::centred, false);
    };

    paintToggle (header.withTrimmedRight (80).removeFromRight (20).withSizeKeepingCentre (18, 16), "M", group.channel.isMuted(), SolColours::accent, juce::Colours::white);
    paintToggle (header.withTrimmedRight (60).removeFromRight (20).withSizeKeepingCentre (18, 16), "S", group.channel.isSoloed(), SolColours::text, SolColours::window);
    LevelMeter::paint (g, header.withTrimmedLeft (header.getWidth() - 8).withSizeKeepingCentre (4, trackHeight - 10).toFloat(),
                       std::max (group.channel.getLevel (0), group.channel.getLevel (1)));

    // La corsia del gruppo
    const auto lane = juce::Rectangle<int> (laneArea.getX(), header.getY(), laneArea.getWidth(), trackHeight);
    juce::Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (lane);
    g.setColour (colour.withAlpha (0.10f));
    g.fillRect (lane);
    g.setColour (SolColours::outline);
    g.drawHorizontalLine (lane.getBottom() - 1, (float) lane.getX(), (float) lane.getRight());

    if (group.open || members.empty())
        return;

    const auto rowHeight = std::max (2.0f, std::min (6.0f, (float) (trackHeight - 8) / (float) members.size()));
    auto y = (float) lane.getY() + 4.0f;

    for (const auto id : members)
    {
        if (const auto* member = engine.findTrack (id))
        {
            for (const auto& clip : member->midi.getClips())
            {
                g.setColour (juce::Colour (clip.colour != 0 ? clip.colour : member->midi.colour).withAlpha (0.75f));
                g.fillRect (xForBeat (clip.start), y, (float) (clip.length * view.pixelsPerBeat), rowHeight - 1.0f);
            }
        }

        y += rowHeight;
    }
}

void ArrangementView::paintHeader (juce::Graphics& g, int index)
{
    const auto& track = engine.getTrack (index);
    const auto bounds = headerBounds (index);
    const auto selected = isChosen (track.midi.getId());
    const auto armed = engine.isArmed (track.midi.getId());

    const auto body = bounds.reduced (0, 1).toFloat();
    g.setGradientFill (SolColours::verticalShade (selected ? SolColours::raisedLight : SolColours::raised, body));
    g.fillRect (body);

    // Una traccia di un gruppo: la striscia del gruppo a sinistra, il suo colore un po' più in là
    const auto inGroup = engine.isGroup (track.group.load());
    auto strip = bounds.reduced (0, 1);

    // La traccia scelta: una barretta violetta a sinistra
    if (selected)
    {
        g.setColour (SolColours::violet);
        g.fillRect (strip.removeFromLeft (3));
    }

    if (inGroup)
    {
        g.setColour (juce::Colour (engine.getGroup (track.group.load()).colour));
        g.fillRect (strip.removeFromLeft (3));
        strip.removeFromLeft (6);
    }

    g.setColour (juce::Colour (track.midi.colour));
    g.fillRect (strip.removeFromLeft (3));

    g.setColour (selected ? SolColours::text : SolColours::textDim);
    g.setFont (juce::FontOptions (13.0f));
    g.drawText (track.midi.name, headerRow (index).withTrimmedLeft (inGroup ? 19 : 10).withTrimmedRight (102), juce::Justification::centredLeft, true);

    // M e S: accesi pieni (M rosso, S chiaro), spenti solo bordo
    const auto paintToggle = [&g] (juce::Rectangle<int> area, const char* letter, bool on, juce::Colour onColour, juce::Colour onText)
    {
        const auto box = area.toFloat();
        g.setColour (on ? onColour : SolColours::window);
        g.fillRect (box);
        g.setColour (on ? onColour : SolColours::outline);
        g.drawRect (box, 1.0f);
        g.setColour (on ? onText : SolColours::textDim);
        g.setFont (juce::FontOptions (11.0f));
        g.drawText (letter, area, juce::Justification::centred, false);
    };

    paintToggle (muteButtonBounds (index), "M", track.channel.isMuted(), SolColours::accent, juce::Colours::white);
    paintToggle (soloButtonBounds (index), "S", track.channel.isSoloed(), SolColours::text, SolColours::window);

    LevelMeter::paint (g, meterBounds (index).toFloat(), headerLevel (track));

    // Pallino per armare: rosso pieno se armata, solo bordo se no
    const auto arm = armButtonBounds (index).toFloat().reduced (3.0f);
    g.setColour (armed ? SolColours::accent : SolColours::window);
    g.fillEllipse (arm);
    g.setColour (armed ? SolColours::accentLight : SolColours::outline.brighter (0.3f));
    g.drawEllipse (arm, 1.5f);

    // Traccia audio: al posto dello strumento l'ingresso da cui registra ("1+2", "3"); pieno del colore della
    // traccia quando l'ingresso si ascolta
    if (track.isAudio)
    {
        const auto input = synthButtonBounds (index).toFloat();
        const auto listening = track.monitoring.load();
        g.setColour (listening ? juce::Colour (track.midi.colour) : SolColours::window);
        g.fillRect (input);
        g.setColour (listening ? juce::Colour (track.midi.colour).brighter (0.4f) : SolColours::outline);
        g.drawRect (input, 1.0f);
        g.setColour (listening ? juce::Colours::black : SolColours::text);
        g.setFont (juce::FontOptions (10.0f));
        g.drawText (inputName (track.inputLeft.load(), track.inputRight.load()), synthButtonBounds (index), juce::Justification::centred, false);
        return;
    }

    // Pulsante dello strumento: un piccolo riquadro con un'onda (Synth) o con le barre di un campione (Sampler)
    const auto synth = synthButtonBounds (index).toFloat();
    g.setGradientFill (SolColours::verticalShade (SolColours::raised, synth));
    g.fillRect (synth);
    g.setColour (SolColours::outline);
    g.drawRect (synth, 1.0f);
    g.setColour (SolColours::text);

    // Nessuno strumento ancora: un "+" tenue (un clic apre la lista)
    if (! engine.getTrack (index).hasInstrument())
    {
        const auto plus = synth.withSizeKeepingCentre (9.0f, 9.0f);
        g.setColour (SolColours::textDim);
        g.fillRect (plus.withSizeKeepingCentre (plus.getWidth(), 1.6f));
        g.fillRect (plus.withSizeKeepingCentre (1.6f, plus.getHeight()));
        return;
    }

    // Sol Drum: quattro pad, uno rosso
    if (engine.getTrack (index).getInstrumentKind() == AudioEngine::InstrumentKind::drum)
    {
        const auto pads = synth.reduced (6.0f, 5.0f);
        const auto size = std::min (pads.getWidth(), pads.getHeight()) * 0.5f - 1.0f;

        for (int i = 0; i < 4; ++i)
        {
            g.setColour (i == 0 ? SolColours::accent : SolColours::text);
            g.fillRect (pads.getCentreX() - size - 1.0f + (float) (i % 2) * (size + 2.0f),
                        pads.getCentreY() - size - 1.0f + (float) (i / 2) * (size + 2.0f), size, size);
        }

        return;
    }

    // Sol Pad: tre onde lente una sopra l'altra, la più alta viola
    if (engine.getTrack (index).getInstrumentKind() == AudioEngine::InstrumentKind::pad)
    {
        const auto layers = synth.reduced (5.0f, 6.0f);

        for (int i = 0; i < 3; ++i)
        {
            juce::Path layer;
            const auto y = layers.getY() + layers.getHeight() * (0.2f + 0.3f * (float) i);

            for (int x = 0; x <= 12; ++x)
            {
                const auto px = layers.getX() + layers.getWidth() * (float) x / 12.0f;
                const auto py = y + std::sin ((float) x / 12.0f * juce::MathConstants<float>::twoPi + (float) i) * 1.8f;

                if (x == 0)
                    layer.startNewSubPath (px, py);
                else
                    layer.lineTo (px, py);
            }

            g.setColour (i == 0 ? SolColours::violet : SolColours::text);
            g.strokePath (layer, juce::PathStrokeType (1.4f));
        }

        return;
    }

    if (engine.getTrack (index).getInstrumentKind() == AudioEngine::InstrumentKind::sampler)
    {
        const auto bars = synth.reduced (5.0f, 5.0f);
        const float heights[] = { 0.35f, 0.8f, 0.5f, 1.0f, 0.6f, 0.3f };
        const auto barWidth = bars.getWidth() / 6.0f;

        for (int i = 0; i < 6; ++i)
        {
            const auto h = bars.getHeight() * heights[i];
            g.fillRect (bars.getX() + (float) i * barWidth + 0.5f, bars.getCentreY() - h * 0.5f, barWidth - 1.0f, h);
        }

        return;
    }

    juce::Path wave;
    const auto waveArea = synth.reduced (5.0f, 7.0f);

    for (int i = 0; i <= 20; ++i)
    {
        const auto x = waveArea.getX() + waveArea.getWidth() * (float) i / 20.0f;
        const auto y = waveArea.getCentreY() - waveArea.getHeight() * 0.5f * std::sin ((float) i / 20.0f * juce::MathConstants<float>::twoPi);

        if (i == 0)
            wave.startNewSubPath (x, y);
        else
            wave.lineTo (x, y);
    }

    g.strokePath (wave, juce::PathStrokeType (1.5f));
}

juce::String ArrangementView::inputName (int left, int right)
{
    return juce::String (left + 1) + (right >= 0 ? "+" + juce::String (right + 1) : juce::String());
}

float ArrangementView::headerLevel (const AudioEngine::Track& track)
{
    const auto level = std::max (track.channel.getLevel (0), track.channel.getLevel (1));
    return track.isAudio ? std::max (level, track.inputLevel.load()) : level;
}

// Mentre registri: un clip rosso dall'inizio della passata fino al punto che suona, con la forma d'onda che entra
void ArrangementView::paintRecordingTake (juce::Graphics& g, const AudioEngine::Track& track, juce::Rectangle<int> bounds)
{
    const auto take = engine.getTake (track.midi.getId());
    const auto passes = take != nullptr ? take->getPasses() : std::vector<AudioTake::Pass>();

    if (passes.empty())
        return;

    const auto& pass = passes.back();
    const auto now = engine.transport.getPositionInBeats();

    if (now <= pass.beat)
        return;

    const juce::Rectangle<float> area (xForBeat (pass.beat), (float) bounds.getY() + 2.0f,
                                       (float) ((now - pass.beat) * view.pixelsPerBeat), (float) bounds.getHeight() - 5.0f);
    g.setColour (SolColours::accent.withAlpha (0.35f));
    g.fillRect (area);
    g.setColour (SolColours::accent);
    g.drawRect (area, 1.0f);

    // Una colonna per pixel: il picco più alto dei campioni che ci cadono
    const auto firstPeak = (int) (pass.fileStart / AudioTake::samplesPerPeak);
    const auto numPeaks = take->getNumPeaks() - firstPeak;
    const auto width = (int) area.getWidth();

    if (numPeaks <= 0 || width <= 0)
        return;

    g.setColour (SolColours::accentLight);
    const auto middle = area.getCentreY();
    const auto halfHeight = area.getHeight() * 0.5f - 2.0f;

    for (int x = 0; x < width; ++x)
    {
        const auto from = firstPeak + (int) ((juce::int64) x * numPeaks / width);
        const auto to = std::max (from + 1, firstPeak + (int) ((juce::int64) (x + 1) * numPeaks / width));
        auto peak = 0.0f;

        for (int i = from; i < to; ++i)
            peak = std::max (peak, take->getPeak (i));

        const auto h = std::max (0.5f, std::min (1.0f, peak) * halfHeight);
        g.drawVerticalLine ((int) area.getX() + x, middle - h, middle + h);
    }
}

void ArrangementView::paintLane (juce::Graphics& g, int index)
{
    const auto& track = engine.getTrack (index);
    const auto bounds = juce::Rectangle<int> (laneArea.getX(), trackTop (index), laneArea.getWidth(), heightOf (index));
    const auto selected = isChosen (track.midi.getId());

    // Un clip che comincia prima del tratto visibile non va a coprire il nome della traccia
    juce::Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (bounds);

    g.setColour (selected ? SolColours::panel.brighter (0.06f) : SolColours::panel);
    g.fillRect (bounds);

    paintGrid (g, bounds, false);

    g.setColour (SolColours::outline);
    g.drawHorizontalLine (bounds.getBottom() - 1, (float) bounds.getX(), (float) bounds.getRight());

    for (const auto& clip : track.midi.getClips())
    {
        const auto clipBounds = clipBoundsFor (clip, index);

        if (clipBounds.getRight() < (float) laneArea.getX() || clipBounds.getX() > (float) laneArea.getRight())
            continue;

        const auto isOpen = (clip.id == openClipRef.getClipId() && openClipRef.getTrack() == &track.midi)
                         || (clipGroup.size() > 1 && inClipGroup (track.midi.getId(), clip.id));
        paintClip (g, clip, clipBounds, juce::Colour (clip.colour != 0 ? clip.colour : track.midi.colour), isOpen);

        // La griglia continua dentro il clip, leggerissima: si vede dove cade un colpo
        {
            juce::Graphics::ScopedSaveState inside (g);
            g.reduceClipRegion (clipBounds.withTrimmedTop (11.0f).reduced (1.0f, 1.0f).getSmallestIntegerContainer());
            paintGrid (g, clipBounds.getSmallestIntegerContainer(), true);
        }
    }

    if (track.isAudio)
        paintRecordingTake (g, track, bounds);

    // Una traccia convertita in audio (e muta) si vede spenta: suona la sua copia audio
    for (int i = 0; i < engine.getNumTracks(); ++i)
    {
        if (engine.getTrack (i).bouncedFromId == track.midi.getId())
        {
            g.setColour (SolColours::panel.withAlpha (0.6f));
            g.fillRect (bounds.withTrimmedBottom (1));
            break;
        }
    }

    // Il cursore: dove Ctrl+E divide il clip (con più tracce scelte, su tutte: le divide tutte)
    const auto cursorHere = track.midi.getId() == cursorTrackId
                         || (selected && isChosen (cursorTrackId) && ! moreChosen.empty());

    if (cursorHere && cursorBeat >= 0.0)
    {
        g.setColour (juce::Colours::white.withAlpha (0.8f));
        g.drawVerticalLine ((int) xForBeat (cursorBeat), (float) bounds.getY() + 1.0f, (float) bounds.getBottom() - 1.0f);
    }
}

// Il clip: una barretta col nome in alto e le sue note in piccolo
// La griglia, come in Ableton: tutte linee da un pixel. Le battute un po' più chiare (ogni 4 battute un filo di più),
// i battiti più tenui, i sedicesimi appena visibili; ogni livello c'è solo se le sue linee non sono troppo fitte (le
// battute, allontanando, una ogni 2, 4... ). overClip: sopra un clip, bianco quasi trasparente
void ArrangementView::paintGrid (juce::Graphics& g, juce::Rectangle<int> bounds, bool overClip) const
{
    const auto bar = (double) Transport::beatsPerBar;
    const auto firstBeat = std::max (0.0, beatAt ((float) bounds.getX()));
    const auto lastBeat = beatAt ((float) bounds.getRight());
    const auto top = (float) bounds.getY(), bottom = (float) bounds.getBottom();

    const auto colourOf = [overClip] (int level) // 0 gruppo di 4 battute, 1 battuta, 2 battito, 3 sedicesimo
    {
        static const std::array<juce::Colour, 4> lane { juce::Colour (0xff343944), SolColours::outline, SolColours::gridLine, juce::Colour (0xff15171b) };
        static const std::array<float, 4> alpha { 0.12f, 0.09f, 0.055f, 0.035f };
        return overClip ? juce::Colours::white.withAlpha (alpha[(size_t) level]) : lane[(size_t) level];
    };

    const auto lines = [&] (double step, int level, const std::function<bool (double)>& skip)
    {
        g.setColour (colourOf (level));

        for (auto beat = std::ceil (firstBeat / step - 1.0e-9) * step; beat <= lastBeat; beat += step)
            if (! skip (beat))
                g.drawVerticalLine ((int) xForBeat (beat), top, bottom);
    };

    const auto onMultiple = [] (double beat, double step) { return std::abs (beat / step - std::round (beat / step)) < 1.0e-6; };

    if (view.pixelsPerBeat / 4.0 >= 8.0)
        lines (0.25, 3, [&] (double beat) { return onMultiple (beat, 1.0); });

    if (view.pixelsPerBeat >= 8.0)
        lines (1.0, 2, [&] (double beat) { return onMultiple (beat, bar); });

    auto barStep = 1.0;

    while (barStep * bar * view.pixelsPerBeat < 12.0)
        barStep *= 2.0;

    lines (bar * barStep, 1, [&] (double beat) { return onMultiple (beat, bar * 4.0); });
    lines (bar * std::max (4.0, barStep), 0, [] (double) { return false; });
}

void ArrangementView::paintClip (juce::Graphics& g, const Clip& clip, juce::Rectangle<float> bounds,
                                 juce::Colour colour, bool isOpen)
{
    // Corpo scuro e trasparente nel colore della traccia, con una fascia in alto per il nome
    g.setGradientFill (juce::ColourGradient (colour.withAlpha (0.22f), bounds.getX(), bounds.getY(),
                                             colour.withAlpha (0.08f), bounds.getX(), bounds.getBottom(), false));
    g.fillRect (bounds);

    auto titleBar = bounds.removeFromTop (11.0f);
    g.setColour (colour.withAlpha (0.45f));
    g.fillRect (titleBar);
    g.setColour (colour.brighter (0.8f));
    g.setFont (juce::FontOptions (10.0f));
    // Un clip con più giri: "‹ take 2/4 ›" a destra, in verde chiaro
    const auto arrows = takeArrowsFor (clip, bounds.withTop (titleBar.getY()));

    if (! arrows.label.isEmpty())
    {
        // Su fondo scuro, così si legge anche su una traccia verde
        const auto green = juce::Colour (0xff8fe0a0);
        g.setColour (SolColours::window.withAlpha (0.85f));
        g.fillRoundedRectangle (arrows.previous.getUnion (arrows.next), 2.0f);

        const auto triangle = [&g] (juce::Rectangle<float> area, bool pointsLeft)
        {
            const auto box = area.withSizeKeepingCentre (6.0f, 7.0f);
            juce::Path path;
            path.addTriangle (pointsLeft ? box.getRight() : box.getX(), box.getY(),
                              pointsLeft ? box.getRight() : box.getX(), box.getBottom(),
                              pointsLeft ? box.getX() : box.getRight(), box.getCentreY());
            g.fillPath (path);
        };

        g.setColour (green);
        triangle (arrows.previous, true);
        triangle (arrows.next, false);
        g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
        g.drawText ("take " + juce::String (clip.take + 1) + "/" + juce::String ((int) clip.takes.size()), arrows.label, juce::Justification::centred, false);
        g.setFont (juce::FontOptions (10.0f));
        titleBar.setRight (arrows.previous.getX());
    }

    g.setColour (colour.brighter (0.8f));
    g.drawText (clip.name + (clip.isAudio() && TimeStretch::isWaiting (clip) ? juce::String::fromUTF8 (" \xc2\xb7 fitting to tempo...") : juce::String()),
                titleBar.withTrimmedLeft (4.0f), juce::Justification::centredLeft, true);

    // Dove ricomincia il giro: una linea sottile
    g.setColour (colour.withAlpha (0.35f));

    if (clip.isAudio() && clip.loopLength > 0.0)
    {
        // L'audio suona in secondi dal suo inizio (il giro al tempo dove comincia): il giro ricomincia dopo tanti
        // secondi, e i battiti vengono da lì
        const auto tempo = engine.transport.getTempoMap();
        const auto secondsPerBeat = 60.0 / tempo->bpmAt (clip.start);
        const auto startSeconds = tempo->secondsAt (clip.start);

        for (auto seconds = (clip.loopLength - clip.offset) * secondsPerBeat;; seconds += clip.loopLength * secondsPerBeat)
        {
            const auto loopStart = tempo->beatAt (startSeconds + seconds);

            if (loopStart >= clip.end() - 1.0e-9)
                break;

            g.drawVerticalLine ((int) xForBeat (loopStart), bounds.getY(), bounds.getBottom());
        }
    }
    else
    {
        for (auto loopStart = clip.start + clip.loopLength - clip.offset; loopStart < clip.end() - 1.0e-9; loopStart += clip.loopLength)
        {
            const auto x = bounds.getX() + (float) ((loopStart - clip.start) * view.pixelsPerBeat);
            g.drawVerticalLine ((int) x, bounds.getY(), bounds.getBottom());
        }
    }

    if (clip.isAudio())
        paintAudio (g, clip, bounds.reduced (0.0f, 1.0f), colour);

    // Note in piccolo, con le ripetizioni del giro: dalla più bassa alla più alta
    const auto notes = MidiTrack::notesOnTimeline ({ clip });
    auto lowest = 127, highest = 0;

    for (const auto& note : notes)
    {
        lowest = std::min (lowest, note.pitch);
        highest = std::max (highest, note.pitch);
    }

    if (lowest <= highest)
    {
        const auto area = bounds.reduced (0.0f, 2.0f);
        const auto rows = (float) (highest - lowest + 1);
        const auto rowHeight = std::min (4.0f, area.getHeight() / rows);
        const auto usedHeight = rowHeight * rows;
        const auto top = area.getY() + (area.getHeight() - usedHeight) / 2.0f;

        g.setColour (colour.brighter (0.2f));

        for (const auto& note : notes)
        {
            const auto x = bounds.getX() + (float) ((note.start - clip.start) * view.pixelsPerBeat);
            const auto width = std::max (1.5f, (float) (note.length * view.pixelsPerBeat));
            const auto y = top + (float) (highest - note.pitch) * rowHeight;
            g.fillRect (x, y, width, std::max (1.0f, rowHeight - 0.5f));
        }
    }

    bounds.setTop (titleBar.getY());

    if (isOpen) // il clip scelto: bordo violetto che brilla appena
    {
        g.setColour (SolColours::violet.withAlpha (0.25f));
        g.drawRect (bounds.expanded (1.5f), 2.0f);
        g.setColour (SolColours::violet.brighter (0.3f));
        g.drawRect (bounds.reduced (0.5f), 1.5f);
    }
    else
    {
        g.setColour (colour.withAlpha (0.9f));
        g.drawRect (bounds.reduced (0.5f), 1.0f);
    }
}

// La forma d'onda di un clip audio: per ogni colonna di pixel il tratto di file che suona lì (con le
// ripetizioni del giro), alla velocità del file. Senza suono: il file manca
void ArrangementView::paintAudio (juce::Graphics& g, const Clip& clip, juce::Rectangle<float> area, juce::Colour colour)
{
    if (clip.audio == nullptr)
    {
        g.setColour (SolColours::accentLight);
        g.setFont (juce::FontOptions (10.0f));
        g.drawText ("missing file", area.withTrimmedLeft (4.0f), juce::Justification::centredLeft, true);
        return;
    }

    // Il suono che il clip fa sentire: stirato, se segue il tempo del brano (sopra un cambio di tempo: rifatto lungo la
    // curva, tutto dal suo inizio)
    const auto curve = TimeStretch::curveVersion (clip);
    const auto sound = curve != nullptr ? curve : TimeStretch::played (clip);
    const auto& peaks = sound->peaks;
    const auto seconds = sound->lengthInSeconds();

    if (peaks.empty() || seconds <= 0.0)
        return;

    // Come suona (AudioEngine::renderAudioClips): dal suo inizio in secondi, il giro al tempo del suo inizio
    const auto tempo = engine.transport.getTempoMap();
    const auto secondsPerBeat = 60.0 / tempo->bpmAt (clip.start);
    const auto clipSeconds = tempo->secondsAt (clip.start);
    const auto peaksPerSecond = (double) peaks.size() / seconds;
    const auto loop = clip.loopLength > 0.0 ? clip.loopLength : clip.length;
    const auto from = std::max (area.getX(), (float) laneArea.getX());
    const auto to = std::min (area.getRight(), (float) laneArea.getRight());
    // Ingrandita in altezza: il punto più forte del file arriva quasi al bordo (una registrazione a -14 dB si vede
    // bene); solo il disegno, il suono non cambia. Al massimo 8 volte, così il fruscio di un file quasi muto non sembra musica
    const auto zoom = std::min (8.0f, 0.95f / std::max (sound->loudest, 0.001f));
    const auto middle = area.getCentreY(), half = area.getHeight() * 0.5f * zoom;

    g.setColour (colour.brighter (0.25f).withAlpha (0.85f));

    for (auto x = std::floor (from); x < to; x += 1.0f)
    {
        const auto beat = clip.start + (x - xForBeat (clip.start)) / view.pixelsPerBeat;
        const auto start = curve != nullptr ? tempo->secondsAt (beat) - clipSeconds
                                            : wrapIntoLoop (clip.offset * secondsPerBeat + tempo->secondsAt (beat) - clipSeconds, loop * secondsPerBeat);
        const auto secondsPerPixel = tempo->secondsBetween (beat, beat + 1.0 / view.pixelsPerBeat);

        if (start >= seconds)
            continue; // il giro è più lungo del file (il tempo è cambiato): qui c'è silenzio

        const auto first = (size_t) (start * peaksPerSecond);
        const auto last = std::min (peaks.size(), std::max (first + 1, (size_t) ((start + secondsPerPixel) * peaksPerSecond)));
        auto low = 0.0f, high = 0.0f;

        for (auto i = first; i < last; ++i)
        {
            low = std::min (low, peaks[i].first);
            high = std::max (high, peaks[i].second);
        }

        g.drawVerticalLine ((int) x, middle - high * half, middle - low * half + 1.0f);
    }
}

//==============================================================================
// Disposizione e scorrimento

void ArrangementView::resized()
{
    auto area = getLocalBounds();

    auto verticalStrip = area.removeFromRight (scrollBarSize);
    auto horizontalStrip = area.removeFromBottom (scrollBarSize);

    auto top = area.removeFromTop (rulerHeight);
    auto buttons = top.removeFromLeft (headerWidth);
    addTrackButton.setBounds (buttons.removeFromLeft (headerWidth / 2).reduced (3, 1));
    addAudioTrackButton.setBounds (buttons.reduced (3, 1));
    ruler.setBounds (top);

    structureLane.setVisible (engine.structure.visible);

    if (engine.structure.visible)
        structureLane.setBounds (area.removeFromTop (StructureLane::laneHeight));

    const auto showPicture = ! engine.picture.isEmpty() && engine.picture.visible;
    pictureLane.setVisible (showPicture);

    if (showPicture)
        pictureLane.setBounds (area.removeFromTop (juce::jlimit (PictureLane::minimumHeight, PictureLane::maximumHeight, engine.picture.laneHeight)));

    // La corsia TEMPO in fondo, sotto tutte le tracce (ferma mentre le tracce scorrono): lontana dal video
    tempoLane.setVisible (engine.tempoLaneVisible);

    if (engine.tempoLaneVisible)
        tempoLane.setBounds (area.removeFromBottom (juce::jlimit (TempoLane::minimumHeight, TempoLane::maximumHeight, engine.tempoLaneHeight)));

    headerArea = area.removeFromLeft (headerWidth);
    laneArea = area;

    verticalScroll.setBounds (verticalStrip.withTop (laneArea.getY()).withBottom (laneArea.getBottom()));
    horizontalScroll.setBounds (horizontalStrip.withTrimmedLeft (headerWidth));

    clampScroll();
    updateScrollBars();
}

void ArrangementView::clampScroll()
{
    scrollY = juce::jlimit (0, std::max (0, contentHeight() - laneArea.getHeight()), scrollY);
    view.scrollTo (view.firstVisibleBeat);
}

void ArrangementView::updateScrollBars()
{
    auto end = 64.0 * Transport::beatsPerBar;

    for (int i = 0; i < engine.getNumTracks(); ++i)
        for (const auto& clip : engine.getTrack (i).midi.getClips())
            end = std::max (end, clip.end() + 16.0 * Transport::beatsPerBar);

    const auto visibleBeats = view.visibleBeats (laneArea.getWidth());
    horizontalScroll.setRangeLimits (0.0, std::max (end, view.firstVisibleBeat + visibleBeats), juce::dontSendNotification);
    horizontalScroll.setCurrentRange (view.firstVisibleBeat, visibleBeats, juce::dontSendNotification);

    verticalScroll.setRangeLimits (0.0, std::max (laneArea.getHeight(), contentHeight()), juce::dontSendNotification);
    verticalScroll.setCurrentRange (scrollY, laneArea.getHeight(), juce::dontSendNotification);
}

void ArrangementView::scrollBarMoved (juce::ScrollBar* scrollBar, double newRangeStart)
{
    if (scrollBar == &horizontalScroll)
        view.firstVisibleBeat = newRangeStart;
    else
        scrollY = juce::roundToInt (newRangeStart);

    clampScroll();
    repaint();
}

void ArrangementView::mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
{
    const auto position = event.getEventRelativeTo (this).position;

    if (event.mods.isCtrlDown())
        view.zoom (std::max (0.5, 1.0 + wheel.deltaY), position.x - (float) laneArea.getX());
    else if (event.mods.isShiftDown() || ! juce::exactlyEqual (wheel.deltaX, 0.0f))
        view.firstVisibleBeat -= (event.mods.isShiftDown() ? wheel.deltaY : wheel.deltaX) * 32.0;
    else
        scrollY -= juce::roundToInt (wheel.deltaY * trackHeight * 2.0f);

    clampScroll();
    updateScrollBars();
    repaint();
}

void ArrangementView::timerCallback()
{
    updateAutomationWriting();

    // Meter, muto e solo (cambiati anche dal Mixer): si ridisegnano le intestazioni solo se serve. I meter cambiano
    // di continuo mentre suona ma stanno solo nelle intestazioni: le corsie si ridisegnano per il resto (muto, solo...)
    std::vector<float> headerState, meterState;

    for (int g = 0; g < AudioEngine::maxGroups; ++g)
    {
        if (! engine.isGroup (g))
            continue;

        auto& channel = engine.getGroup (g).channel;
        headerState.push_back ((float) g);
        meterState.push_back (LevelMeter::proportionFor (std::max (channel.getLevel (0), channel.getLevel (1))));
        headerState.push_back (channel.isMuted() ? 1.0f : 0.0f);
        headerState.push_back (channel.isSoloed() ? 1.0f : 0.0f);
    }

    for (int i = 0; i < engine.getNumTracks(); ++i)
    {
        const auto& track = engine.getTrack (i);
        const auto& channel = track.channel;
        meterState.push_back (LevelMeter::proportionFor (headerLevel (track)));
        headerState.push_back (channel.isMuted() ? 1.0f : 0.0f);
        headerState.push_back (channel.isSoloed() ? 1.0f : 0.0f);
        headerState.push_back (engine.isArmed (track.midi.getId()) ? 1.0f : 0.0f);
        headerState.push_back (track.monitoring.load() ? 1.0f : 0.0f);
        headerState.push_back ((float) (track.inputLeft.load() * 100 + track.inputRight.load()));
    }

    const auto differs = [] (const std::vector<float>& now, const std::vector<float>& painted)
    {
        return now.size() != painted.size()
            || ! std::equal (now.begin(), now.end(), painted.begin(), [] (float a, float b) { return std::abs (a - b) < 0.01f; });
    };

    const auto headersChanged = differs (headerState, paintedHeaderState);

    if (headersChanged || differs (meterState, paintedMeterState))
    {
        paintedMeterState = std::move (meterState);
        repaint (headerArea);
    }

    if (headersChanged)
    {
        paintedHeaderState = std::move (headerState);

        // Un gruppo chiuso mostra i clip delle sue tracce: la sua corsia può cambiare con loro
        repaint (laneArea);
    }

    // Il cursore: solo la sua striscia, dove era e dove è (ridisegnare tutte le corsie a ogni passo costa, nel visore
    // soprattutto). Registrando tutto: la ripresa cresce mentre suona
    const auto position = playheadPosition();

    if (! juce::exactlyEqual (position, lastPaintedPosition))
    {
        const auto x = laneArea.getX() + juce::roundToInt (view.beatToX (position));
        const auto strip = [this] (int atX) { return juce::Rectangle<int> (atX - 4, laneArea.getY(), 9, laneArea.getHeight()); };

        if (engine.isRecording() || lastPaintedPosition < 0.0)
        {
            repaint();
        }
        else
        {
            repaint (strip (lastPaintedX));
            repaint (strip (x));
        }

        lastPaintedPosition = position;
        lastPaintedX = x;
    }
}

//==============================================================================
// Mouse

void ArrangementView::mouseDown (const juce::MouseEvent& event)
{
    // Il bordo sotto del nome: si tira la traccia più alta o più bassa
    if (const auto edge = resizeEdgeAt (event.position.toInt()); edge >= 0 && ! event.mods.isPopupMenu())
    {
        resizingTrackId = engine.getTrack (edge).midi.getId();
        resizeStartHeight = heightOf (edge);
        dragMode = DragMode::none;
        return;
    }

    resizingTrackId = -1;
    automationDrag = AutomationDrag::none;
    automationEditStarted = false;

    // Una corsia di automazione
    if (const auto [automationTrack, automationLane] = automationAt (event.position.y); automationTrack >= 0)
    {
        const auto row = automationRow (automationTrack, automationLane);
        const auto header = row.withWidth (headerArea.getWidth());
        const auto point = event.position.toInt();

        if (event.mods.isPopupMenu())
        {
            showAutomationMenu (automationTrack, automationLane, event.position);
            return;
        }

        if (! editingEnabled)
            return;

        if (header.contains (point))
        {
            if (point.y < header.getY() + 27)
                showParameterMenu (automationTrack, automationLane);
            else
            {
                // "↕ tutta la curva": trascinando su e giù si sposta tutta la curva
                automationDrag = AutomationDrag::trim;
                dragAutomationTrack = automationTrack;
                dragAutomationLane = automationLane;
                trimOriginal = lanesOf (automationTrack)->getAutomation()[(size_t) automationLane].points;
            }

            return;
        }

        if (! laneArea.contains (point))
            return;

        dragAutomationTrack = automationTrack;
        dragAutomationLane = automationLane;
        dragPoint = pointAt (automationTrack, automationLane, event.position);

        // Clic fuori dai punti: un punto nuovo, che si trascina subito
        if (dragPoint < 0)
        {
            const auto beat = std::max (0.0, event.mods.isShiftDown() ? std::round (beatAt (event.position.x) * 4.0) / 4.0 : beatAt (event.position.x));
            const auto value = valueForY (row, event.position.y);

            changeAutomation (automationTrack, [automationLane, beat, value] (AutomationList& a)
            {
                a[(size_t) automationLane].points.push_back ({ beat, value, false });
            }, true);

            automationEditStarted = true;
            const auto& points = lanesOf (automationTrack)->getAutomation()[(size_t) automationLane].points;

            for (size_t p = 0; p < points.size(); ++p)
                if (juce::exactlyEqual (points[p].beat, beat) && juce::exactlyEqual (points[p].value, value))
                    dragPoint = (int) p;
        }

        automationDrag = AutomationDrag::point;
        repaint();
        return;
    }

    // La riga di un gruppo: triangolino (apre e chiude), M, S; tasto destro il suo menu
    if (const auto group = groupAt (event.position.y); group >= 0 && (headerArea.contains (event.position.toInt()) || laneArea.contains (event.position.toInt())))
    {
        auto& groupTrack = engine.getGroup (group);
        const auto header = groupHeaderBounds (group);
        const auto point = event.position.toInt();

        if (event.mods.isPopupMenu())
            showGroupMenu (group);
        else if (header.withTrimmedRight (80).removeFromRight (20).contains (point))
            groupTrack.channel.setMuted (! groupTrack.channel.isMuted());
        else if (header.withTrimmedRight (60).removeFromRight (20).contains (point))
            groupTrack.channel.setSoloed (! groupTrack.channel.isSoloed());
        else if (header.contains (point) && point.x < header.getX() + 24)
            groupTrack.open = ! groupTrack.open;
        else
            return;

        clampScroll();
        updateScrollBars();
        repaint();
        return;
    }

    // La riga di un ritorno o del Master (in fondo): il suo menu
    if (const auto bus = busAt (event.position.y); bus >= 0)
    {
        if (event.mods.isPopupMenu())
            showBusMenu (bus);

        return;
    }

    const auto index = trackIndexAt (event.position.y);

    // Sotto le tracce: tasto destro per aggiungerne una, o le corsie del Master e dei ritorni
    if (index < 0)
    {
        if (event.mods.isPopupMenu() && (headerArea.contains (event.position.toInt()) || laneArea.contains (event.position.toInt())))
        {
            juce::PopupMenu menu;
            addNewTrackItems (menu);
            menu.addSeparator();
            addBusAutomationItems (menu);
            menu.showMenuAsync (juce::PopupMenu::Options());
        }

        return;
    }

    const auto trackId = engine.getTrack (index).midi.getId();
    const auto point = event.position.toInt();

    const auto isAudio = engine.getTrack (index).isAudio;

    // Traccia audio: il pulsante dell'ingresso (non mentre registri)
    if (isAudio && synthButtonBounds (index).contains (point))
    {
        if (editingEnabled && onInputMenu != nullptr)
            onInputMenu (trackId);

        return;
    }

    // Lo strumento si può aprire anche mentre registri; tasto destro: cambia strumento
    if (! isAudio && synthButtonBounds (index).contains (point))
    {
        if (event.mods.isPopupMenu())
        {
            if (editingEnabled && onInstrumentMenu != nullptr)
                onInstrumentMenu (trackId);
        }
        else if (! engine.getTrack (index).hasInstrument())
        {
            if (editingEnabled && onInstrumentMenu != nullptr)
                onInstrumentMenu (trackId); // ancora nessuno strumento: la lista per sceglierlo
        }
        else if (onOpenSynth != nullptr)
        {
            onOpenSynth (trackId);
        }

        return;
    }

    // Muto e solo funzionano anche mentre registri
    if (! event.mods.isPopupMenu())
    {
        auto& channel = engine.getTrack (index).channel;

        if (muteButtonBounds (index).contains (point))
        {
            channel.setMuted (! channel.isMuted());
            repaint (headerArea);
            return;
        }

        if (soloButtonBounds (index).contains (point))
        {
            channel.setSoloed (! channel.isSoloed());
            repaint (headerArea);
            return;
        }
    }

    if (! editingEnabled)
        return;

    // Clic: arma solo questa traccia; Ctrl+clic: anche questa (più tracce audio registrano insieme)
    if (armButtonBounds (index).contains (point) && ! event.mods.isPopupMenu())
    {
        engine.clickArm (trackId, event.mods.isCommandDown());
        repaint();
        return;
    }

    if (headerArea.contains (point))
    {
        if (event.mods.isPopupMenu())
        {
            // Tasto destro su una delle tracce scelte: restano scelte tutte (il menu vale per tutte)
            if (! isChosen (trackId))
                selectTrack (trackId);

            showTrackMenu (trackId);
        }
        else if (event.mods.isCommandDown())
        {
            // Ctrl+clic: aggiunge la traccia alle scelte, o la toglie
            const auto current = engine.getSelectedTrackId();

            if (trackId == current)
            {
                if (! moreChosen.empty())
                {
                    const auto next = moreChosen.back();
                    moreChosen.pop_back();
                    chooseTrack (next);
                }
            }
            else if (const auto found = std::find (moreChosen.begin(), moreChosen.end(), trackId); found != moreChosen.end())
            {
                moreChosen.erase (found);
                repaint();
            }
            else
            {
                if (engine.findTrack (current) != nullptr)
                    moreChosen.push_back (current);

                chooseTrack (trackId);
            }
        }
        else
        {
            selectTrack (trackId);
            movingTrackId = editingEnabled ? trackId : -1; // se trascini, la sposti
            movingTrack = false;
        }

        return;
    }

    if (! laneArea.contains (event.position.toInt()))
        return;

    const auto beat = beatAt (event.position.x);
    cursorBeat = std::max (0.0, event.mods.isShiftDown() ? std::round (beat * 4.0) / 4.0 : beat);
    cursorTrackId = trackId;

    const auto* clip = clipAt (index, beat);

    if (clip == nullptr)
    {
        selectTrack (trackId);

        // Tenendo premuto e trascinando: il rettangolo che prende i clip
        if (! event.mods.isPopupMenu())
        {
            selectingArea = true;
            areaMoved = false;
            areaStart = areaEnd = event.position;
        }
        else
        {
            // Tasto destro in un punto vuoto: incollare lì (dall'inizio di quella battuta); la frase di Sol Voice
            juce::PopupMenu menu;
            const auto at = std::max (0.0, beatAt (event.position.x));
            const auto bar = (int) std::floor (at / Transport::beatsPerBar + 1.0e-9) + 1;
            const auto what = clipboard.size() > 1 ? "the " + juce::String ((int) clipboard.size()) + " clips" + (clipboardFromManyTracks() ? " (each on its own track)" : "")
                                                   : juce::String ("the clip");
            menu.addItem (clipboard.empty() ? juce::String ("Paste (copy a clip first)") : "Paste " + what + " here (bar " + juce::String (bar) + ")",
                          editingEnabled && canPaste(), false, [this, at] { pasteClip (at); });
           #if SOL_PERSONAL_VOICE
            if (onSpeakPhrase != nullptr)
                menu.addItem (engine.getTrack (index).isAudio ? "Speak a phrase here... (Sol Voice)" : "Speak a phrase here... (Sol Voice, on a new audio track)",
                              editingEnabled, false, [this, trackId, at = cursorBeat] { onSpeakPhrase (trackId, at); });
           #endif
            menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
        }

        return;
    }

    draggedClip = *clip;
    openBeforeClick = { openClipRef.getTrack() != nullptr ? openClipRef.getTrack()->getId() : -1, openClipRef.getClipId() };
    ctrlClicked = event.mods.isCommandDown() && ! event.mods.isPopupMenu();

    // Un clip del gruppo: il gruppo resta (si trascina tutto insieme). Un altro: un gruppo nuovo, con i clip nello
    // stesso tempo sulle altre tracce scelte. Con Ctrl si decide lasciando il tasto (entra o esce dal gruppo)
    if (! ctrlClicked && ! inClipGroup (trackId, draggedClip.id))
        groupClipsAt (trackId, draggedClip);

    focusTrack (trackId, ctrlClicked);
    openClip (trackId, draggedClip.id);

    if (event.mods.isPopupMenu())
    {
        showClipMenu();
        return;
    }

    // Le frecce delle take: il giro prima o dopo (dall'ultimo si torna al primo)
    const auto arrows = takeArrowsFor (draggedClip, clipBoundsFor (draggedClip, index));
    const auto step = arrows.previous.contains (event.position) ? -1 : arrows.next.contains (event.position) ? 1 : 0;

    if (step != 0)
    {
        const auto count = (int) draggedClip.takes.size();
        const auto chosen = (draggedClip.take + step + count) % count;
        changeOpenClip ([chosen] (Clip& c) { c.chooseTake (chosen); });
        dragMode = DragMode::none;
        dragChanged = false;
        repaint();
        return;
    }

    // Comincia un trascinamento: si ricordano i clip di tutte le tracce
    dragMode = dragModeAt (index, draggedClip, event.position.x);
    dragTrackIndex = index;
    dragStartBeat = beat;
    dragCopyId = dragMode == DragMode::move && event.mods.isCtrlDown() ? newClipId() : 0;
    dragChanged = false;
    draggedTrackIds.clear();
    dragOriginals.clear();

    for (int i = 0; i < engine.getNumTracks(); ++i)
        dragOriginals.push_back ({ engine.getTrack (i).midi.getId(), engine.getTrack (i).midi.getClips(), std::nullopt });
}

// I clip (di note e audio) si muovono liberi, con Shift ai sedicesimi
double ArrangementView::snapClip (const Clip&, double beat, bool shift)
{
    return shift ? std::round (beat * 4.0) / 4.0 : beat;
}

// Vicino ai bordi si allunga o si accorcia, nel mezzo si sposta
ArrangementView::DragMode ArrangementView::dragModeAt (int, const Clip& clip, float x) const
{
    const auto left = xForBeat (clip.start);
    const auto right = xForBeat (clip.end());
    const auto edge = std::min (6.0f, (right - left) / 4.0f);

    if (x >= right - edge)
        return DragMode::resizeEnd;

    if (x <= left + edge)
        return DragMode::resizeStart;

    return DragMode::move;
}

void ArrangementView::restoreDraggedTracks()
{
    for (const auto trackId : draggedTrackIds)
        for (const auto& original : dragOriginals)
            if (original.trackId == trackId)
                if (auto* track = engine.findTrack (trackId))
                    track->midi.setClips (original.clips);

    draggedTrackIds.clear();
}

// A ogni movimento si riparte dai clip com'erano e si rifà l'operazione: così i clip
// accorciati al passaggio tornano interi se il clip trascinato va altrove.
void ArrangementView::mouseDrag (const juce::MouseEvent& event)
{
    if (movingTrackId >= 0)
    {
        if (! movingTrack && std::abs (event.getDistanceFromDragStartY()) < 6)
            return;

        movingTrack = true;
        movingTo = dropPositionAt (event.position.y);
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
        repaint();
        return;
    }

    if (selectingArea)
    {
        areaEnd = { juce::jlimit ((float) laneArea.getX(), (float) laneArea.getRight(), event.position.x),
                    juce::jlimit ((float) laneArea.getY(), (float) laneArea.getBottom(), event.position.y) };
        areaMoved = areaMoved || event.getDistanceFromDragStart() > 4;

        if (areaMoved)
            selectArea();

        repaint();
        return;
    }

    if (automationDrag != AutomationDrag::none && lanesOf (dragAutomationTrack) != nullptr)
    {
        const auto row = automationRow (dragAutomationTrack, dragAutomationLane);
        const auto newStep = ! automationEditStarted;
        automationEditStarted = true;

        if (automationDrag == AutomationDrag::trim)
        {
            const auto delta = -(float) event.getDistanceFromDragStartY() / (float) (row.getHeight() - 12);

            changeAutomation (dragAutomationTrack, [this, delta] (AutomationList& a)
            {
                auto& points = a[(size_t) dragAutomationLane].points;

                for (size_t p = 0; p < points.size() && p < trimOriginal.size(); ++p)
                    points[p].value = juce::jlimit (0.0f, 1.0f, trimOriginal[p].value + delta);
            }, newStep);

            return;
        }

        // Un punto: libero (Shift: a sedicesimi), fra il punto prima e quello dopo
        auto beat = beatAt (event.position.x);

        if (event.mods.isShiftDown())
            beat = std::round (beat * 4.0) / 4.0;

        const auto value = valueForY (row, event.position.y);

        changeAutomation (dragAutomationTrack, [this, beat, value] (AutomationList& a)
        {
            auto& points = a[(size_t) dragAutomationLane].points;

            if (! juce::isPositiveAndBelow (dragPoint, (int) points.size()))
                return;

            const auto low = dragPoint > 0 ? points[(size_t) dragPoint - 1].beat : 0.0;
            const auto high = dragPoint + 1 < (int) points.size() ? points[(size_t) dragPoint + 1].beat : 1.0e9;
            points[(size_t) dragPoint].beat = juce::jlimit (low, high, std::max (0.0, beat));
            points[(size_t) dragPoint].value = value;
        }, newStep);

        return;
    }

    if (resizingTrackId >= 0)
    {
        if (auto* track = engine.findTrack (resizingTrackId))
        {
            track->height = juce::jlimit (trackHeight, maxTrackHeight, resizeStartHeight + event.getDistanceFromDragStartY());
            clampScroll();
            updateScrollBars();
            repaint();
        }

        return;
    }

    if (dragMode == DragMode::none || ! juce::isPositiveAndBelow (dragTrackIndex, (int) dragOriginals.size()))
        return;

    if (inClipGroup (dragOriginals[(size_t) dragTrackIndex].trackId, draggedClip.id) && ! groupedClips().empty())
    {
        dragGroup (event);
        return;
    }

    const auto delta = beatAt (event.position.x) - dragStartBeat;
    const auto minimumLength = std::min (1.0 / 16.0, draggedClip.length);
    const auto snap = [this, shift = event.mods.isShiftDown()] (double beat) { return snapClip (draggedClip, beat, shift); };
    auto moved = draggedClip;
    auto targetIndex = dragTrackIndex;

    if (dragMode == DragMode::move)
    {
        moved.start = std::max (0.0, snap (draggedClip.start + delta));

        // Solo su una traccia dello stesso tipo: le note sulle tracce di note, l'audio su quelle audio
        if (const auto index = trackIndexAt (event.position.y); index >= 0 && engine.getTrack (index).isAudio == draggedClip.isAudio())
            targetIndex = index;
    }
    else if (dragMode == DragMode::resizeEnd)
    {
        moved.length = std::max (draggedClip.start + minimumLength, snap (draggedClip.end() + delta)) - draggedClip.start;
    }
    else
    {
        const auto newStart = juce::jlimit (0.0, draggedClip.end() - minimumLength, snap (draggedClip.start + delta));
        moved = ClipEditing::withStart (draggedClip, newStart);
    }

    restoreDraggedTracks();

    // Fermo al punto di partenza: niente da fare (nemmeno una copia sopra l'originale)
    const auto unchanged = targetIndex == dragTrackIndex
                        && juce::exactlyEqual (moved.start, draggedClip.start) && juce::exactlyEqual (moved.length, draggedClip.length);

    if (unchanged)
    {
        dragChanged = false;
        openClip (dragOriginals[(size_t) dragTrackIndex].trackId, draggedClip.id);
        return;
    }

    const auto sourceId = dragOriginals[(size_t) dragTrackIndex].trackId;
    const auto targetId = dragOriginals[(size_t) targetIndex].trackId;

    if (dragCopyId != 0)
        moved.id = dragCopyId; // con Ctrl si trascina una copia: l'originale resta dov'è

    auto sourceClips = dragOriginals[(size_t) dragTrackIndex].clips;

    if (dragCopyId == 0)
        sourceClips = ClipEditing::without (std::move (sourceClips), draggedClip.id);

    auto targetClips = targetId == sourceId ? sourceClips : dragOriginals[(size_t) targetIndex].clips;
    targetClips = ClipEditing::placeClip (std::move (targetClips), moved);

    if (targetId != sourceId)
    {
        engine.findTrack (sourceId)->midi.setClips (std::move (sourceClips));
        draggedTrackIds.push_back (sourceId);
    }

    engine.findTrack (targetId)->midi.setClips (std::move (targetClips));
    draggedTrackIds.push_back (targetId);
    dragChanged = true;

    openClip (targetId, moved.id);
}

void ArrangementView::mouseUp (const juce::MouseEvent&)
{
    if (movingTrackId >= 0)
    {
        const auto id = movingTrackId;
        const auto moved = movingTrack;
        movingTrackId = -1;
        movingTrack = false;
        setMouseCursor (juce::MouseCursor::NormalCursor);

        if (moved)
            moveTrackTo (id, movingTo);

        repaint();
        return;
    }

    if (automationDrag != AutomationDrag::none)
    {
        automationDrag = AutomationDrag::none;
        repaint();
        return;
    }

    // Il rettangolo lasciato: le tracce dei clip presi diventano le scelte, si apre il primo clip. Il cursore
    // sparisce (Ctrl+E divide dove poi clicchi, non dove è cominciato il rettangolo)
    if (selectingArea)
    {
        selectingArea = false;

        if (areaMoved && ! clipGroup.empty())
        {
            const auto first = clipGroup.front();
            const auto group = clipGroup;
            moreChosen.clear();

            for (const auto& ref : group)
                if (ref.trackId != first.trackId && std::find (moreChosen.begin(), moreChosen.end(), ref.trackId) == moreChosen.end())
                    moreChosen.push_back (ref.trackId);

            cursorBeat = -1.0;
            openClip (first.trackId, first.clipId);
            clipGroup = group;
        }

        repaint();
        return;
    }

    resizingTrackId = -1;

    // Ctrl+clic su un clip, senza trascinarlo: entra nel gruppo (con il clip che era aperto), o ne esce
    if (ctrlClicked && ! dragChanged && dragMode != DragMode::none && juce::isPositiveAndBelow (dragTrackIndex, (int) dragOriginals.size()))
    {
        const ClipRef clicked { dragOriginals[(size_t) dragTrackIndex].trackId, draggedClip.id };
        auto group = groupedClips();

        if (group.empty() && ! (openBeforeClick == clicked) && engine.findTrack (openBeforeClick.trackId) != nullptr
            && ClipEditing::find (engine.findTrack (openBeforeClick.trackId)->midi.getClips(), openBeforeClick.clipId) != nullptr)
            group.push_back (openBeforeClick);

        if (const auto found = std::find (group.begin(), group.end(), clicked); found != group.end())
        {
            group.erase (found);

            if (! group.empty())
            {
                focusTrack (group.front().trackId, true);
                openClip (group.front().trackId, group.front().clipId);
            }
        }
        else
        {
            group.push_back (clicked);
        }

        clipGroup = std::move (group);
    }

    ctrlClicked = false;

    if (dragChanged && ! groupCopies.empty())
    {
        clipGroup.clear();

        for (const auto& [original, copyId] : groupCopies)
            clipGroup.push_back ({ original.trackId, copyId });
    }

    groupCopies.clear();

    if (dragChanged)
    {
        // Un solo Annulla rimette a posto tutte le tracce toccate
        std::vector<EditHistory::TrackClips> before;

        for (const auto& original : dragOriginals)
            if (std::find (draggedTrackIds.begin(), draggedTrackIds.end(), original.trackId) != draggedTrackIds.end())
                before.push_back (original);

        engine.history.addStep (std::move (before));
    }

    dragMode = DragMode::none;
    dragChanged = false;
    draggedTrackIds.clear();
    dragOriginals.clear();
    updateScrollBars();
    repaint();
}

void ArrangementView::mouseMove (const juce::MouseEvent& event)
{
    if (const auto [automationTrack, automationLane] = automationAt (event.position.y); automationTrack >= 0)
    {
        const auto header = automationRow (automationTrack, automationLane).withWidth (headerArea.getWidth());
        const auto inHeader = header.contains (event.position.toInt());
        setMouseCursor (inHeader ? (event.position.y >= (float) header.getY() + 27 ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::NormalCursor)
                        : pointAt (automationTrack, automationLane, event.position) >= 0 ? juce::MouseCursor::DraggingHandCursor
                                                                                         : juce::MouseCursor::CrosshairCursor);
        return;
    }

    if (resizeEdgeAt (event.position.toInt()) >= 0)
    {
        setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
        return;
    }

    const auto index = trackIndexAt (event.position.y);
    const auto* clip = index >= 0 && laneArea.contains (event.position.toInt()) ? clipAt (index, beatAt (event.position.x)) : nullptr;

    if (clip == nullptr || ! editingEnabled)
        setMouseCursor (juce::MouseCursor::NormalCursor);
    else if (dragModeAt (index, *clip, event.position.x) == DragMode::move)
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    else
        setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
}

bool ArrangementView::keyPressed (const juce::KeyPress& key)
{
    const auto ctrl = juce::ModifierKeys::commandModifier;

    if (! editingEnabled)
        return false;

    if (key == juce::KeyPress (juce::KeyPress::deleteKey) || key == juce::KeyPress (juce::KeyPress::backspaceKey)) { deleteOpenClip(); return true; }
    if (key == juce::KeyPress ('d', ctrl, 0)) { duplicateOpenClip(); return true; }
    if (key == juce::KeyPress ('e', ctrl, 0)) { splitOpenClip();     return true; }
    if (key == juce::KeyPress ('c', ctrl, 0)) { copyOpenClip();      return true; }
    if (key == juce::KeyPress ('x', ctrl, 0)) { cutOpenClip();       return true; }
    if (key == juce::KeyPress ('v', ctrl, 0)) { pasteClip();         return true; }
    if (key == juce::KeyPress ('j', ctrl, 0)) { consolidateClips();  return true; }

    return false;
}

//==============================================================================
// Operazioni sul clip aperto

void ArrangementView::deleteOpenClip()
{
    // Il gruppo: tutti i suoi clip, con un solo Annulla
    if (const auto byTrack = groupByTrack(); ! byTrack.empty())
    {
        std::vector<EditHistory::TrackClips> before;

        for (const auto& [trackId, ids] : byTrack)
        {
            auto& midi = engine.findTrack (trackId)->midi;
            before.push_back ({ trackId, midi.getClips(), std::nullopt });
            auto clips = midi.getClips();

            for (const auto id : ids)
                clips = ClipEditing::without (std::move (clips), id);

            midi.setClips (std::move (clips));
        }

        engine.history.addStep (std::move (before));
        clipGroup.clear();
        openClipRef.close();
        selectionChanged();
        return;
    }

    auto* track = openClipRef.getTrack();
    const auto* clip = openClipRef.getClip();

    if (track == nullptr || clip == nullptr)
        return;

    engine.history.beginEdit (*track);
    track->setClips (ClipEditing::without (track->getClips(), clip->id));
    openClipRef.close();
    selectionChanged();
}

// La copia va subito dopo il clip (e copre quello che c'era). Il gruppo: tutti i suoi clip insieme, subito dopo l'ultimo,
// alla stessa distanza fra loro, con un solo Annulla; il gruppo diventa quello delle copie (Ctrl+D ancora: altre copie)
void ArrangementView::duplicateOpenClip()
{
    if (const auto group = groupedClips(); ! group.empty())
    {
        std::vector<std::pair<int, Clip>> originals;
        std::vector<Clip> clips;

        for (const auto& ref : group)
        {
            originals.push_back ({ ref.trackId, *ClipEditing::find (engine.findTrack (ref.trackId)->midi.getClips(), ref.clipId) });
            clips.push_back (originals.back().second);
        }

        const auto [from, to] = ClipEditing::spanOf (clips);
        const auto opened = std::find (group.begin(), group.end(), ClipRef { openClipRef.getTrack() != nullptr ? openClipRef.getTrack()->getId() : -1,
                                                                             openClipRef.getClipId() });
        placeCopiesOnTracks (originals, to - from, opened != group.end() ? (int) (opened - group.begin()) : 0);
        return;
    }

    auto* track = openClipRef.getTrack();
    const auto* clip = openClipRef.getClip();

    if (track == nullptr || clip == nullptr)
        return;

    auto copy = *clip;
    copy.id = newClipId();
    copy.start = clip->end();

    engine.history.beginEdit (*track);
    track->setClips (ClipEditing::placeClip (track->getClips(), copy));
    openClip (track->getId(), copy.id);
    updateScrollBars();
}

bool ArrangementView::canSplitOpenClip() const
{
    return ! splitTargets().empty();
}

// Il clip aperto sotto il cursore; con più tracce scelte (e il cursore su una di loro) i clip di tutte quelle tracce
// sotto il cursore; e quelli del gruppo sotto il cursore
std::vector<ArrangementView::ClipRef> ArrangementView::splitTargets() const
{
    std::vector<ClipRef> targets;

    if (cursorBeat < 0.0)
        return targets;

    const auto add = [this, &targets] (int trackId, const std::vector<int>& onlyThese)
    {
        const auto* track = engine.findTrack (trackId);

        if (track == nullptr)
            return;

        for (const auto id : ClipEditing::overlapping (track->midi.getClips(), cursorBeat, cursorBeat))
            if (onlyThese.empty() || std::find (onlyThese.begin(), onlyThese.end(), id) != onlyThese.end())
                if (std::find (targets.begin(), targets.end(), ClipRef { trackId, id }) == targets.end())
                    targets.push_back ({ trackId, id });
    };

    if (const auto* track = openClipRef.getTrack(); track != nullptr && openClipRef.getClip() != nullptr && cursorTrackId == track->getId())
        add (track->getId(), { openClipRef.getClipId() });

    if (const auto chosen = getChosenTracks(); chosen.size() >= 2 && isChosen (cursorTrackId))
        for (const auto trackId : chosen)
            add (trackId, {});

    for (const auto& [trackId, ids] : groupByTrack())
        add (trackId, ids);

    return targets;
}

void ArrangementView::splitOpenClip()
{
    const auto targets = splitTargets();

    // Più clip: tutti nello stesso punto, con un solo Annulla
    if (targets.size() > 1)
    {
        std::map<int, std::vector<int>> byTrack;

        for (const auto& target : targets)
            byTrack[target.trackId].push_back (target.clipId);

        std::vector<EditHistory::TrackClips> before;

        for (const auto& [trackId, ids] : byTrack)
        {
            auto& midi = engine.findTrack (trackId)->midi;
            before.push_back ({ trackId, midi.getClips(), std::nullopt });
            midi.setClips (ClipEditing::splitAt (midi.getClips(), cursorBeat, ids));
        }

        engine.history.addStep (std::move (before));
        clipGroup.clear();
        selectionChanged();
        return;
    }

    auto* track = openClipRef.getTrack();
    const auto* clip = openClipRef.getClip();

    if (targets.empty() || track == nullptr || clip == nullptr || targets.front().clipId != clip->id)
        return;

    auto [first, second] = ClipEditing::split (*clip, cursorBeat, newClipId());
    auto clips = ClipEditing::without (track->getClips(), clip->id);
    clips.push_back (std::move (first));
    clips.push_back (std::move (second));

    engine.history.beginEdit (*track);
    track->setClips (std::move (clips));
    selectionChanged();
}

std::optional<Clip> ArrangementView::getClipboard() const
{
    return clipboard.size() == 1 ? std::optional<Clip> (clipboard.front().clip) : std::nullopt;
}

void ArrangementView::copyOpenClip()
{
    if (const auto group = groupedClips(); ! group.empty())
    {
        clipboard.clear();

        for (const auto& ref : group)
            clipboard.push_back ({ ref.trackId, *ClipEditing::find (engine.findTrack (ref.trackId)->midi.getClips(), ref.clipId) });

        return;
    }

    if (const auto* clip = openClipRef.getClip())
        clipboard = { { openClipRef.getTrack() != nullptr ? openClipRef.getTrack()->getId() : -1, *clip } };
}

void ArrangementView::cutOpenClip()
{
    if (openClipRef.getClip() == nullptr && groupedClips().empty())
        return;

    copyOpenClip();
    deleteOpenClip();
}

bool ArrangementView::clipboardFromManyTracks() const
{
    return std::any_of (clipboard.begin(), clipboard.end(), [this] (const Copied& c) { return c.trackId != clipboard.front().trackId; });
}

// Da una traccia sola: sulla traccia scelta (se è dello stesso tipo); da più tracce: ognuno sulla sua, se c'è ancora
int ArrangementView::pasteTrackFor (const Copied& copied) const
{
    const auto targetId = clipboardFromManyTracks() ? copied.trackId : engine.getSelectedTrackId();
    const auto* track = std::as_const (engine).findTrack (targetId);
    return track != nullptr && track->isAudio == copied.clip.isAudio() ? targetId : -1;
}

// Dall'inizio della battuta in cui sta la linea di riproduzione (o quella di atBeat): il primo clip lì, gli altri alla
// stessa distanza; più clip con un solo Annulla, e diventano il gruppo
void ArrangementView::pasteClip (double atBeat)
{
    if (! canPaste())
        return;

    const auto from = atBeat >= 0.0 ? atBeat : engine.transport.getPositionInBeats();
    const auto beat = std::floor (from / Transport::beatsPerBar + 1.0e-9) * Transport::beatsPerBar;
    std::vector<std::pair<int, Clip>> toPaste;
    std::vector<Clip> clips;

    for (const auto& copied : clipboard)
        if (const auto trackId = pasteTrackFor (copied); trackId >= 0)
        {
            toPaste.push_back ({ trackId, copied.clip });
            clips.push_back (copied.clip);
        }

    placeCopiesOnTracks (toPaste, beat - ClipEditing::spanOf (clips).first, 0);
}

// Le copie sulle loro tracce con un solo Annulla; più di una diventano il gruppo; si apre la copia numero opened
void ArrangementView::placeCopiesOnTracks (const std::vector<std::pair<int, Clip>>& clips, double delta, int opened)
{
    if (clips.empty())
        return;

    std::map<int, ClipList> tracks;
    std::vector<EditHistory::TrackClips> before;

    for (const auto& [trackId, clip] : clips)
        if (tracks.find (trackId) == tracks.end())
        {
            tracks[trackId] = engine.findTrack (trackId)->midi.getClips();
            before.push_back ({ trackId, tracks[trackId], std::nullopt });
        }

    const auto copies = ClipEditing::placeCopies (tracks, clips, delta, [] { return newClipId(); });

    for (auto& [trackId, list] : tracks)
        engine.findTrack (trackId)->midi.setClips (std::move (list));

    engine.history.addStep (std::move (before));
    clipGroup.clear();

    if (copies.size() > 1)
        for (const auto& [trackId, clipId] : copies)
            clipGroup.push_back ({ trackId, clipId });

    const auto& open = copies[(size_t) juce::jlimit (0, (int) copies.size() - 1, opened)];
    openClip (open.first, open.second);
    updateScrollBars();
}

bool ArrangementView::canPaste() const
{
    return std::any_of (clipboard.begin(), clipboard.end(), [this] (const Copied& copied) { return pasteTrackFor (copied) >= 0; });
}

bool ArrangementView::canPerform (EditCommand command) const
{
    if (! editingEnabled)
        return false;

    const auto hasClip = openClipRef.getClip() != nullptr || ! groupedClips().empty();

    switch (command)
    {
        case EditCommand::cut:
        case EditCommand::copy:
        case EditCommand::duplicate:
        case EditCommand::remove:    return hasClip;
        case EditCommand::paste:     return canPaste();
        case EditCommand::split:     return canSplitOpenClip();
        case EditCommand::undo:
        case EditCommand::redo:
        case EditCommand::selectAll:
        case EditCommand::quantize:  break; // Annulla e Ripeti li fa la finestra, per tutto il brano
    }

    return false;
}

void ArrangementView::perform (EditCommand command)
{
    if (! canPerform (command))
        return;

    switch (command)
    {
        case EditCommand::cut:       cutOpenClip();       break;
        case EditCommand::copy:      copyOpenClip();      break;
        case EditCommand::paste:     pasteClip();         break; // dalla linea di riproduzione
        case EditCommand::duplicate: duplicateOpenClip(); break;
        case EditCommand::remove:    deleteOpenClip();    break;
        case EditCommand::split:     splitOpenClip();     break;
        case EditCommand::undo:
        case EditCommand::redo:
        case EditCommand::selectAll:
        case EditCommand::quantize:  break;
    }
}

void ArrangementView::importMidi (const juce::File& file)
{
    dropMidi (file, -1, 0.0, true);
}

void ArrangementView::changeOpenClip (const std::function<void (Clip&)>& change)
{
    auto* track = openClipRef.getTrack();
    const auto* clip = openClipRef.getClip();

    if (track == nullptr || clip == nullptr)
        return;

    auto clips = track->getClips();

    for (auto& candidate : clips)
        if (candidate.id == clip->id)
            change (candidate);

    engine.history.beginEdit (*track);
    track->setClips (std::move (clips));
    selectionChanged();
}

juce::Rectangle<float> ArrangementView::clipBoundsFor (const Clip& clip, int index) const
{
    return { xForBeat (clip.start), (float) trackTop (index) + 2.0f, (float) (clip.length * view.pixelsPerBeat), (float) heightOf (index) - 5.0f };
}

ArrangementView::TakeArrows ArrangementView::takeArrowsFor (const Clip& clip, juce::Rectangle<float> clipBounds)
{
    constexpr float arrowWidth = 16.0f, labelWidth = 48.0f;

    if (! clip.hasTakes() || clipBounds.getWidth() < 2.0f * arrowWidth + labelWidth + 30.0f)
        return {};

    auto bar = clipBounds.removeFromTop (11.0f).withTrimmedRight (2.0f);
    TakeArrows arrows;
    arrows.next = bar.removeFromRight (arrowWidth);
    arrows.label = bar.removeFromRight (labelWidth);
    arrows.previous = bar.removeFromRight (arrowWidth);
    return arrows;
}

void ArrangementView::showClipMenu()
{
    const auto* clip = openClipRef.getClip();

    if (clip == nullptr)
        return;

    const auto canSplit = canSplitOpenClip();

    auto item = [] (const juce::String& text, const juce::String& shortcut, bool enabled, std::function<void()> action)
    {
        juce::PopupMenu::Item result (text);
        result.shortcutKeyDescription = shortcut;
        result.isEnabled = enabled;
        result.action = std::move (action);
        return result;
    };

    juce::PopupMenu colours;
    colours.addItem ("Same as track", [this] { changeOpenClip ([] (Clip& c) { c.colour = 0; }); });
    colours.addSeparator();

    for (const auto& [name, colour] : { std::pair { "Blue", 0xff4fa3e0u }, std::pair { "Orange", 0xffe0844fu },
                                        std::pair { "Green", 0xff6fcf6fu }, std::pair { "Purple", 0xffd36fd3u },
                                        std::pair { "Yellow", 0xffe0c94fu }, std::pair { "Turquoise", 0xff4fd3c4u },
                                        std::pair { "Red", 0xffe05f6fu }, std::pair { "Lavender", 0xff9a8cf0u } })
    {
        juce::PopupMenu::Item colourItem (name);
        colourItem.colour = juce::Colour (colour);
        colourItem.action = [this, value = colour] { changeOpenClip ([value] (Clip& c) { c.colour = value; }); };
        colours.addItem (std::move (colourItem));
    }

    juce::PopupMenu menu;

    // Le take: ogni giro registrato con il loop, quello che suona con il segno
    if (clip->hasTakes())
    {
        menu.addSectionHeader ("Take");

        for (int i = 0; i < (int) clip->takes.size(); ++i)
            menu.addItem ("Take " + juce::String (i + 1) + (i == (int) clip->takes.size() - 1 ? juce::String (" (the last one)") : juce::String()),
                          true, i == clip->take, [this, i] { changeOpenClip ([i] (Clip& c) { c.chooseTake (i); }); });

        menu.addItem ("Keep only this take", [this] { changeOpenClip ([] (Clip& c) { c.takes.clear(); c.take = 0; }); });
        menu.addSeparator();
    }

    // Il tempo di un clip audio: se segue i BPM del brano (time-stretching), a che tempo è il file, come si stira
    if (clip->isAudio())
    {
        using Mode = TimeStretch::Mode;
        const auto chosen = TimeStretch::chosenMode (*clip);
        const auto automaticName = juce::String ("Automatic")
                                 + (chosen == Mode::rhythm ? " (now: Rhythm)" : chosen == Mode::melodic ? " (now: Melodic)" : "");

        menu.addSectionHeader ("Tempo");
        menu.addItem ("Follow the song tempo", clip->fileBpm > 0.0, clip->followTempo,
                      [this] { changeOpenClip ([] (Clip& c) { c.followTempo = ! c.followTempo; }); });
        menu.addItem ("The file is at " + juce::String (clip->fileBpm, 1) + " BPM...", clip->fileBpm > 0.0, false,
                      [this, current = clip->fileBpm]
        {
            askForName ("File tempo (BPM)", juce::String (current, 2), [this] (juce::String text)
            {
                const auto bpm = text.replaceCharacter (',', '.').getDoubleValue();

                if (bpm >= 30.0 && bpm <= 300.0)
                    changeOpenClip ([bpm] (Clip& c) { c = ClipEditing::withFileBpm (c, bpm); });
            }, "What tempo is the file played at (for example 124):");
        });

        juce::PopupMenu modes;

        for (const auto& [name, mode] : { std::pair { automaticName, Mode::automatic },
                                          std::pair { juce::String ("Rhythm (drums, percussion)"), Mode::rhythm },
                                          std::pair { juce::String ("Melodic (vocals, bass, synth)"), Mode::melodic } })
            modes.addItem (name, clip->followTempo, clip->stretchMode == (int) mode,
                           [this, value = (int) mode] { changeOpenClip ([value] (Clip& c) { c.stretchMode = value; }); });

        menu.addSubMenu ("Stretch mode", modes, clip->followTempo);
        menu.addSeparator();
    }

    menu.addItem (item ("Rename...", {}, true, [this, current = clip->name]
    {
        askForName ("Rename clip", current, [this] (juce::String name) { changeOpenClip ([name] (Clip& c) { c.name = name; }); });
    }));
    menu.addSubMenu ("Colour", colours);

    if (const auto* track = openClipRef.getTrack(); ! clip->isAudio() && track != nullptr)
        menu.addItem (item ("Export clip as MIDI...", {}, ! clip->notes.empty(), [this, trackId = track->getId(), clipId = clip->id]
        {
            if (onExportClipMidi != nullptr)
                onExportClipMidi (trackId, clipId);
        }));

    menu.addSeparator();
    const auto selected = (int) groupedClips().size();
    const auto ofSelected = selected > 0 ? " the " + juce::String (selected) + " selected clips" : juce::String();
    menu.addItem (item ("Cut" + ofSelected, "Ctrl+X", true, [this] { cutOpenClip(); }));
    menu.addItem (item ("Copy" + ofSelected, "Ctrl+C", true, [this] { copyOpenClip(); }));
    menu.addItem (item (clipboard.size() > 1 ? "Paste the " + juce::String ((int) clipboard.size()) + " clips" + (clipboardFromManyTracks() ? " (each on its own track)" : "")
                                             : juce::String ("Paste"),
                        "Ctrl+V", canPaste(), [this] { pasteClip(); }));
    menu.addItem (item ("Duplicate" + ofSelected, "Ctrl+D", true, [this] { duplicateOpenClip(); }));
    menu.addItem (item (splitTargets().size() > 1 ? "Split here (all the chosen tracks)" : "Split here", "Ctrl+E", canSplit, [this] { splitOpenClip(); }));
    menu.addItem (item (canConsolidate() ? "Consolidate the " + juce::String ((int) groupedClips().size()) + " selected clips"
                                         : juce::String ("Consolidate (select two or more clips)"),
                        "Ctrl+J", canConsolidate(), [this] { consolidateClips(); }));
    menu.addItem (item (groupedClips().empty() ? juce::String ("Delete") : "Delete the " + juce::String ((int) groupedClips().size()) + " selected clips",
                        "Del", true, [this] { deleteOpenClip(); }));
    menu.addSeparator();
    menu.addItem (item ("Select from here to the end" + juce::String (getChosenTracks().size() > 1 ? " (chosen tracks)" : ""), {}, true,
                        [this] { groupToTheEnd(); }));
    menu.addItem (item ("Select only this clip", {}, ! groupedClips().empty(), [this] { clipGroup.clear(); repaint(); }));
    menu.showMenuAsync (juce::PopupMenu::Options());
}

void ArrangementView::mouseDoubleClick (const juce::MouseEvent& event)
{
    // Doppio clic su un punto di automazione: si toglie
    if (const auto [automationTrack, automationLane] = automationAt (event.position.y); automationTrack >= 0)
    {
        if (const auto point = pointAt (automationTrack, automationLane, event.position); point >= 0 && editingEnabled)
            changeAutomation (automationTrack, [automationLane, point] (AutomationList& a)
            {
                a[(size_t) automationLane].points.erase (a[(size_t) automationLane].points.begin() + point);
            }, true);

        return;
    }

    // Doppio clic sul nome di un gruppo: si apre o si chiude
    if (const auto group = groupAt (event.position.y);
        group >= 0 && headerArea.contains (event.position.toInt()) && event.position.x >= (float) (headerArea.getX() + 24))
    {
        engine.getGroup (group).open = ! engine.getGroup (group).open;
        clampScroll();
        updateScrollBars();
        repaint();
        return;
    }

    // Doppio clic sul bordo sotto del nome: la traccia torna bassa
    if (const auto edge = resizeEdgeAt (event.position.toInt()); edge >= 0)
    {
        engine.getTrack (edge).height = trackHeight;
        resizingTrackId = -1;
        clampScroll();
        updateScrollBars();
        repaint();
        return;
    }

    if (! editingEnabled || event.mods.isPopupMenu() || ! laneArea.contains (event.position.toInt()))
        return;

    const auto index = trackIndexAt (event.position.y);

    if (index < 0)
        return;

    if (clipAt (index, beatAt (event.position.x)) == nullptr)
    {
        if (! engine.getTrack (index).isAudio) // su una traccia audio i clip arrivano dai file
            createClipAt (index, beatAt (event.position.x));
    }
    else if (onClipDoubleClicked != nullptr)
        onClipDoubleClicked();
}

juce::String ArrangementView::getTooltip()
{
    const auto position = getMouseXYRelative();
    const auto index = trackIndexAt ((float) position.y);

    if (const auto group = groupAt ((float) position.y); group >= 0 && headerArea.contains (position))
    {
        const auto header = groupHeaderBounds (group);

        if (header.withTrimmedRight (80).removeFromRight (20).contains (position))
            return "Mute: the whole group is silent";

        if (header.withTrimmedRight (60).removeFromRight (20).contains (position))
            return "Solo: only this group plays (and the soloed tracks)";

        return "Group: click the small triangle or double-click the name to open and close it; right-click: rename, ungroup";
    }

    if (resizeEdgeAt (position) >= 0)
        return "Drag the edge to make the track taller or shorter (double-click: back to short)";

    if (index < 0)
        return {};

    if (armButtonBounds (index).contains (position))
        return engine.getTrack (index).isAudio
                   ? "Arm the track: Rec records here from its input (Ctrl+click: arm this one too, to record several tracks together)"
                   : "Arm the track: the MIDI keyboard plays and Rec records here (Ctrl+click: arm this one too)";

    if (headerBounds (index).withTrimmedRight (102).contains (position))
        return "Click: select the track. Ctrl+click: select it together with the others (right-click: Group, Delete... for all of them)";

    if (engine.getTrack (index).isAudio)
        return synthButtonBounds (index).contains (position)
                   ? "The interface input it records from; click: change it, or monitor it in headphones"
                   : juce::String();

    if (synthButtonBounds (index).contains (position))
        return engine.getTrack (index).hasInstrument() ? "Open this track's instrument in a window (right-click: change instrument)"
                                                      : "This track has no instrument yet: click to choose one (Sol Synth, Sol Sampler, Sol Drum, Sol Pad)";

    if (muteButtonBounds (index).contains (position))
        return "Mute: the track is silent";

    if (soloButtonBounds (index).contains (position))
        return "Solo: only the soloed tracks play";

    return {};
}

//==============================================================================
// Tracce e clip

void ArrangementView::selectionChanged()
{
    repaint();

    if (onSelectionChanged != nullptr)
        onSelectionChanged();
}

// Scegliendo una traccia si apre il suo primo clip, se il clip aperto è di un'altra traccia
void ArrangementView::selectTrack (int trackId)
{
    moreChosen.clear();
    clipGroup.clear();
    chooseTrack (trackId);
}

std::vector<int> ArrangementView::getChosenTracks() const
{
    std::vector<int> chosen;

    for (int i = 0; i < engine.getNumTracks(); ++i)
        if (isChosen (engine.getTrack (i).midi.getId()))
            chosen.push_back (engine.getTrack (i).midi.getId());

    return chosen;
}

bool ArrangementView::isChosen (int trackId) const
{
    return trackId == engine.getSelectedTrackId() || std::find (moreChosen.begin(), moreChosen.end(), trackId) != moreChosen.end();
}

void ArrangementView::chooseTrack (int trackId)
{
    engine.selectTrack (trackId);

    auto* track = engine.findTrack (trackId);

    if (track != nullptr && openClipRef.getTrack() != &track->midi)
    {
        const auto& clips = track->midi.getClips();

        if (clips.empty())
            openClipRef.close();
        else
            openClipRef.open (trackId, std::min_element (clips.begin(), clips.end(),
                                                         [] (const Clip& a, const Clip& b) { return a.start < b.start; })->id);
    }

    selectionChanged();
}

void ArrangementView::openClip (int trackId, int clipId)
{
    engine.selectTrack (trackId);
    openClipRef.open (trackId, clipId);
    selectionChanged();
}

void ArrangementView::selectArea()
{
    const auto area = juce::Rectangle<float> (areaStart, areaEnd);
    const auto from = std::max (0.0, beatAt (area.getX()));
    const auto to = beatAt (area.getRight());
    clipGroup.clear();

    for (int i = 0; i < engine.getNumTracks(); ++i)
    {
        const auto top = (float) trackTop (i);

        if (heightOf (i) == 0 || top > area.getBottom() || top + (float) heightOf (i) < area.getY())
            continue;

        const auto& midi = engine.getTrack (i).midi;

        // Un rettangolo stretto (un clic appena mosso) prende i clip che attraversa
        for (const auto id : ClipEditing::overlapping (midi.getClips(), from, std::max (to, from + 1.0e-6)))
            clipGroup.push_back ({ midi.getId(), id });
    }
}

void ArrangementView::focusTrack (int trackId, bool add)
{
    const auto current = engine.getSelectedTrackId();

    if (trackId == current)
        return;

    if (const auto found = std::find (moreChosen.begin(), moreChosen.end(), trackId); found != moreChosen.end())
    {
        moreChosen.erase (found);
        add = true;
    }

    if (! add)
        moreChosen.clear();
    else if (engine.findTrack (current) != nullptr)
        moreChosen.push_back (current);
}

std::vector<ArrangementView::ClipRef> ArrangementView::groupedClips() const
{
    std::vector<ClipRef> found;

    for (const auto& ref : clipGroup)
        if (const auto* track = engine.findTrack (ref.trackId); track != nullptr && ClipEditing::find (track->midi.getClips(), ref.clipId) != nullptr)
            found.push_back (ref);

    if (found.size() < 2)
        found.clear();

    return found;
}

bool ArrangementView::inClipGroup (int trackId, int clipId) const
{
    return std::find (clipGroup.begin(), clipGroup.end(), ClipRef { trackId, clipId }) != clipGroup.end();
}

std::map<int, std::vector<int>> ArrangementView::groupByTrack() const
{
    std::map<int, std::vector<int>> byTrack;

    for (const auto& ref : groupedClips())
        byTrack[ref.trackId].push_back (ref.clipId);

    return byTrack;
}

void ArrangementView::groupClipsAt (int trackId, const Clip& clip)
{
    clipGroup = { { trackId, clip.id } };
    const auto chosen = getChosenTracks();

    if (! isChosen (trackId) || chosen.size() < 2)
        return;

    for (const auto other : chosen)
        if (other != trackId)
            if (const auto* track = engine.findTrack (other))
                for (const auto id : ClipEditing::overlapping (track->midi.getClips(), clip.start, clip.end()))
                    clipGroup.push_back ({ other, id });
}

bool ArrangementView::canConsolidate() const
{
    const auto byTrack = groupByTrack();
    return std::any_of (byTrack.begin(), byTrack.end(), [] (const auto& entry) { return entry.second.size() > 1; });
}

void ArrangementView::consolidateClips()
{
    std::vector<EditHistory::TrackClips> before;
    ClipRef joinedRef;
    juce::String error;

    for (const auto& [trackId, chosenIds] : groupByTrack())
    {
        auto* track = engine.findTrack (trackId);

        if (track == nullptr || chosenIds.size() < 2)
            continue;

        auto& midi = track->midi;
        const auto ids = ClipEditing::toConsolidate (midi.getClips(), chosenIds);

        if (ids.size() < 2)
            continue;

        auto joined = track->isAudio ? consolidatedAudioClip (midi.getClips(), ids, error)
                                     : std::optional<Clip> (ClipEditing::consolidatedNotes (midi.getClips(), ids, newClipId()));

        if (! joined.has_value())
            continue;

        before.push_back ({ trackId, midi.getClips(), std::nullopt });
        auto clips = midi.getClips();

        for (const auto id : ids)
            clips = ClipEditing::without (std::move (clips), id);

        joinedRef = { trackId, joined->id };
        midi.setClips (ClipEditing::placeClip (std::move (clips), std::move (*joined)));
    }

    if (! before.empty())
    {
        engine.history.addStep (std::move (before));
        clipGroup.clear();
        openClip (joinedRef.trackId, joinedRef.clipId);
    }

    if (error.isNotEmpty())
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Consolidate failed", error);
}

// Il suono dei clip audio in un file nuovo, e il clip che lo suona al posto loro (nome e colore del primo)
std::optional<Clip> ArrangementView::consolidatedAudioClip (const ClipList& clips, const std::vector<int>& ids, juce::String& error)
{
    const auto* first = ClipEditing::find (clips, ids.front());
    auto end = 0.0, rate = 0.0;

    for (const auto id : ids)
        if (const auto* clip = ClipEditing::find (clips, id))
        {
            end = std::max (end, clip->end());

            if (const auto sound = TimeStretch::played (*clip); sound != nullptr && rate <= 0.0)
                rate = sound->sampleRate;
        }

    if (first == nullptr || rate <= 0.0)
    {
        error = "These clips have no sound to put together (their files are missing).";
        return std::nullopt;
    }

    const auto bpm = engine.transport.tempoAt (first->start);
    const auto name = ClipEditing::consolidatedName (first->name);
    const auto sample = AudioClips::writeNewSound (ClipEditing::consolidatedAudio (clips, ids, bpm, rate), rate,
                                                   getAudioFolder != nullptr ? getAudioFolder() : juce::File(), name, error);

    if (sample == nullptr)
        return std::nullopt;

    auto joined = AudioClips::makeClip (sample, first->start, bpm);
    joined.name = name;
    joined.length = end - first->start;
    joined.colour = first->colour;
    joined.followTempo = first->followTempo; // il file nuovo è già al tempo del brano: da qui segue come prima
    joined.stretchMode = first->stretchMode;
    return joined;
}

// "Select from here to the end": il clip aperto e tutti quelli che cominciano dal suo inizio in poi, sulle tracce
// scelte (o solo sulla sua). Poi si trascinano avanti tutti insieme, per fare spazio a battute nuove
void ArrangementView::groupToTheEnd()
{
    const auto* track = openClipRef.getTrack();
    const auto* clip = openClipRef.getClip();

    if (track == nullptr || clip == nullptr)
        return;

    const auto from = clip->start;
    auto trackIds = isChosen (track->getId()) ? getChosenTracks() : std::vector<int> { track->getId() };
    clipGroup.clear();

    for (const auto trackId : trackIds)
        if (const auto* other = engine.findTrack (trackId))
            for (const auto id : ClipEditing::startingFrom (other->midi.getClips(), from))
                clipGroup.push_back ({ trackId, id });

    repaint();
}

// Tutto il gruppo dello stesso tanto: spostato (con Ctrl una copia) o accorciato dallo stesso bordo. Si riparte
// sempre dai clip com'erano all'inizio del trascinamento
void ArrangementView::dragGroup (const juce::MouseEvent& event)
{
    const auto draggedTrackId = dragOriginals[(size_t) dragTrackIndex].trackId;
    const auto delta = beatAt (event.position.x) - dragStartBeat;
    const auto shift = event.mods.isShiftDown();
    const auto shortest = std::min (1.0 / 16.0, draggedClip.length);
    const auto byTrack = groupByTrack();

    const auto originalsOf = [this] (int trackId) -> const ClipList*
    {
        for (const auto& original : dragOriginals)
            if (original.trackId == trackId)
                return &original.clips;

        return nullptr;
    };

    auto change = 0.0;

    if (dragMode == DragMode::move)
    {
        // Nessuno prima dell'inizio del brano
        auto earliest = draggedClip.start;

        for (const auto& [trackId, ids] : byTrack)
            if (const auto* clips = originalsOf (trackId))
                for (const auto id : ids)
                    if (const auto* clip = ClipEditing::find (*clips, id))
                        earliest = std::min (earliest, clip->start);

        change = std::max (snapClip (draggedClip, draggedClip.start + delta, shift) - draggedClip.start, -earliest);
    }
    else if (dragMode == DragMode::resizeEnd)
    {
        change = std::max (draggedClip.start + shortest, snapClip (draggedClip, draggedClip.end() + delta, shift)) - draggedClip.end();
    }
    else
    {
        change = juce::jlimit (0.0, draggedClip.end() - shortest, snapClip (draggedClip, draggedClip.start + delta, shift)) - draggedClip.start;
    }

    restoreDraggedTracks();

    if (juce::exactlyEqual (change, 0.0))
    {
        dragChanged = false;
        openClip (draggedTrackId, draggedClip.id);
        return;
    }

    const auto copying = dragMode == DragMode::move && dragCopyId != 0;

    if (copying && groupCopies.empty())
        for (const auto& ref : groupedClips())
            groupCopies.push_back ({ ref, ref.trackId == draggedTrackId && ref.clipId == draggedClip.id ? dragCopyId : newClipId() });

    for (const auto& [trackId, ids] : byTrack)
    {
        const auto* originals = originalsOf (trackId);
        auto* track = engine.findTrack (trackId);

        if (originals == nullptr || track == nullptr)
            continue;

        ClipList clips;

        if (dragMode == DragMode::move)
        {
            std::vector<int> copyIds;

            if (copying)
                for (const auto id : ids)
                    for (const auto& [original, copyId] : groupCopies)
                        if (original.trackId == trackId && original.clipId == id)
                            copyIds.push_back (copyId);

            clips = ClipEditing::moveClips (*originals, ids, change, copyIds);
        }
        else
        {
            clips = ClipEditing::trimClips (*originals, ids, dragMode == DragMode::resizeStart, change, 1.0 / 16.0);
        }

        track->midi.setClips (std::move (clips));
        draggedTrackIds.push_back (trackId);
    }

    dragChanged = true;
    openClip (draggedTrackId, copying ? dragCopyId : draggedClip.id);
}

void ArrangementView::createClipAt (int trackIndex, double beat)
{
    auto& track = engine.getTrack (trackIndex).midi;
    auto clip = ClipEditing::makeEmptyClip (track.getClips(), beat, Transport::beatsPerBar);

    if (! clip.has_value())
        return;

    const auto clipId = clip->id;
    engine.history.beginEdit (track);
    track.addClip (std::move (*clip));
    openClip (track.getId(), clipId);
    updateScrollBars();
}

void ArrangementView::addTrack (bool audio, int belowIndex)
{
    if (! editingEnabled)
        return;

    auto& track = engine.addTrack (audio);
    const auto trackId = track.midi.getId();

    // Una traccia MIDI nuova parte senza strumento: lo scegli tu dalla lista (pagina Instrument o il pulsante)
    if (! audio)
        track.instrumentChosen.store (false);

    // Dal tasto destro su una traccia: va subito sotto quella; altrimenti in fondo, e la si mostra
    if (belowIndex >= 0 && belowIndex + 1 < engine.getNumTracks() - 1)
        engine.moveTrack (trackId, belowIndex + 1);
    else
        scrollY = contentHeight();

    selectTrack (trackId);
    clampScroll();
    updateScrollBars();
}

void ArrangementView::addNewTrackItems (juce::PopupMenu& menu, int belowIndex)
{
    menu.addItem ("New MIDI track", editingEnabled, false, [this, belowIndex] { addTrack (false, belowIndex); });
    menu.addItem ("New audio track", editingEnabled, false, [this, belowIndex] { addTrack (true, belowIndex); });
}

void ArrangementView::showTrackMenu (int trackId)
{
    const auto* track = engine.findTrack (trackId);

    if (track == nullptr)
        return;

    juce::PopupMenu menu;
    addNewTrackItems (menu, engine.indexOfTrack (trackId));
    menu.addSeparator();
    menu.addItem ("Rename...", [this, trackId] { renameTrack (trackId); });

   #if SOL_PERSONAL_VOICE
    menu.addItem (track->isAudio ? "Speak a phrase here... (Sol Voice)" : "Speak a phrase... (Sol Voice, on a new audio track)", editingEnabled, false,
                  [this, trackId]
    {
        if (onSpeakPhrase != nullptr)
            onSpeakPhrase (trackId, -1.0);
    });
   #endif

    // Lo strumento della traccia (anche dal tasto destro sul pulsante con l'onda)
    if (! track->isAudio)
    {
        juce::PopupMenu instruments;

        for (auto kind : { AudioEngine::InstrumentKind::synth, AudioEngine::InstrumentKind::sampler, AudioEngine::InstrumentKind::drum,
                           AudioEngine::InstrumentKind::pad })
            instruments.addItem (engine.findTrack (trackId)->instrumentFor (kind).getName(), true, track->plays (kind), [this, trackId, kind]
            {
                if (onChooseInstrument != nullptr)
                    onChooseInstrument (trackId, kind);
            });

        // I synth degli altri (Surge XT, OB-Xd...), quelli trovati in Settings → Plugins
        juce::SharedResourcePointer<PluginLibrary> library;
        const auto* current = track->plays (AudioEngine::InstrumentKind::plugin) ? &track->pluginInstrument.getDescription() : nullptr;
        instruments.addSeparator();
        instruments.addSubMenu ("Plugin", library->instrumentMenu (current, [this, trackId] (const juce::PluginDescription& chosen)
        {
            if (onChoosePluginInstrument != nullptr)
                onChoosePluginInstrument (trackId, chosen);
        }, [this] { if (onFindPlugins != nullptr) onFindPlugins(); }), true, nullptr, track->plays (AudioEngine::InstrumentKind::plugin));

        menu.addSubMenu ("Instrument", instruments, editingEnabled);
    }

    // Duplicare: la copia (clip, strumento, effetti, mixer) va subito sotto. Con più tracce scelte, tutte
    if (const auto chosen = getChosenTracks(); chosen.size() > 1)
        menu.addItem ("Duplicate the " + juce::String ((int) chosen.size()) + " selected tracks", editingEnabled, false, [this, chosen] { duplicateTracks (chosen); });
    else
        menu.addItem ("Duplicate track", editingEnabled, false, [this, trackId] { duplicateTracks ({ trackId }); });

    // Spostare la traccia (anche trascinando il suo nome su e giù)
    {
        const auto index = engine.indexOfTrack (trackId);
        const auto last = engine.getNumTracks() - 1;
        juce::PopupMenu moveMenu;
        moveMenu.addItem ("To the top", index > 0, false, [this, trackId] { moveTrackTo (trackId, 0); });
        moveMenu.addItem ("Up one", index > 0, false, [this, trackId, index] { moveTrackTo (trackId, index - 1); });
        moveMenu.addItem ("Down one", index < last, false, [this, trackId, index] { moveTrackTo (trackId, index + 2); });
        moveMenu.addItem ("To the bottom", index < last, false, [this, trackId, last] { moveTrackTo (trackId, last + 1); });
        menu.addSubMenu ("Move track", moveMenu, editingEnabled);
    }

    // Automazione: le corsie che si vedono hanno il segno; sceglierne una la mostra o la nasconde
    menu.addSubMenu ("Automation", parametersMenu (trackId, [track] (const juce::String& id)
    {
        for (const auto& lane : track->midi.getAutomation())
            if (lane.parameter == id)
                return lane.visible;

        return false;
    }, [this, trackId] (const juce::String& id) { toggleAutomationLane (trackId, id); }));
    menu.addSeparator();

    // I gruppi: tutto dalla tendina, senza tasti da ricordare. Con più tracce scelte (Ctrl+clic) vale per tutte
    {
        const auto chosen = getChosenTracks();
        const auto many = chosen.size() > 1;
        const auto current = track->group.load();
        menu.addItem (many ? "Group the " + juce::String ((int) chosen.size()) + " selected tracks..." : juce::String ("Group..."),
                      editingEnabled, false, [this, chosen] { showGroupDialog (chosen); });

        juce::PopupMenu groupsMenu;

        for (int g = 0; g < AudioEngine::maxGroups; ++g)
            if (engine.isGroup (g) && (many || g != current))
                groupsMenu.addItem (engine.getGroup (g).name, [this, chosen, g]
                {
                    for (const auto id : chosen)
                        engine.setTrackGroup (id, g);

                    updateScrollBars();
                    selectionChanged();
                });

        if (groupsMenu.getNumItems() > 0)
            menu.addSubMenu ("Add to group", groupsMenu, editingEnabled);

        const auto anyInGroup = std::any_of (chosen.begin(), chosen.end(), [this] (int id) { return engine.isGroup (engine.findTrack (id)->group.load()); });

        if (anyInGroup)
            menu.addItem (many ? juce::String ("Remove the selected tracks from their group") : "Remove from group \"" + engine.getGroup (current).name + "\"",
                          editingEnabled, false, [this, chosen]
            {
                for (const auto id : chosen)
                    engine.setTrackGroup (id, -1);

                updateScrollBars();
                selectionChanged();
            });

        menu.addSeparator();
    }

    if (! track->isAudio)
    {
        menu.addItem ("Convert to audio", track->midi.hasNotes(), false, [this, trackId]
        {
            if (onBounceTrack != nullptr)
                onBounceTrack (trackId);
        });
    }
    else
    {
        if (track->bouncedFromId >= 0)
        {
            const auto* source = engine.findTrack (track->bouncedFromId);
            const auto back = source != nullptr && source->isAudio ? juce::String ("Back to the original") : juce::String ("Back to MIDI");
            menu.addItem (source != nullptr ? back + " (turns \"" + source->midi.name + "\" back on)" : juce::String ("Back to the original (the track is gone)"),
                          source != nullptr, false, [this, trackId] { unbounceTrack (trackId); });
        }

        // Le note di quello che suonano i clip, su una traccia MIDI nuova sotto questa
        const auto clips = track->midi.getClips();
        const auto hasSound = std::any_of (clips.begin(), clips.end(), [] (const Clip& clip) { return clip.audio != nullptr; });
        juce::PopupMenu toMidi;
        using Kind = AudioToMidi::Kind;

        for (auto [name, kind] : { std::pair { "Drums", Kind::drums }, std::pair { "Melody", Kind::melody }, std::pair { "Harmony", Kind::harmony } })
        {
            toMidi.addItem (name, [this, trackId, kind = kind]
            {
                if (onTrackToMidi != nullptr)
                    onTrackToMidi (trackId, kind);
            });
        }

        menu.addSubMenu ("Convert to MIDI", toMidi, hasSound && ! engine.isRecording());
    }

    menu.addSeparator();
    if (const auto chosen = getChosenTracks(); chosen.size() > 1)
        menu.addItem ("Delete the " + juce::String ((int) chosen.size()) + " selected tracks", engine.getNumTracks() > (int) chosen.size(), false,
                      [this, chosen] { deleteTracks (chosen); });
    else
        menu.addItem ("Delete track", engine.getNumTracks() > 1, false, [this, trackId] { deleteTrack (trackId); });
    menu.showMenuAsync (juce::PopupMenu::Options());
}

int ArrangementView::dropPositionAt (float y) const
{
    for (int i = 0; i < engine.getNumTracks(); ++i)
    {
        if (heightOf (i) == 0)
            continue; // nascosta in un gruppo chiuso

        const auto bounds = headerBounds (i);

        if (y < (float) bounds.getCentreY())
            return i;
    }

    return engine.getNumTracks();
}

void ArrangementView::duplicateTracks (std::vector<int> trackIds)
{
    if (! editingEnabled)
        return;

    auto lastCopy = -1;

    for (const auto id : trackIds)
        if (auto* copy = engine.duplicateTrack (id))
            lastCopy = copy->midi.getId();

    if (lastCopy < 0)
        return;

    moreChosen.clear();
    selectTrack (lastCopy);
    clampScroll();
    updateScrollBars();
    selectionChanged();
}

void ArrangementView::moveTrackTo (int trackId, int position)
{
    const auto index = engine.indexOfTrack (trackId);

    if (index < 0 || position == index || position == index + 1)
        return; // resta dov'è

    engine.moveTrack (trackId, position);
    clampScroll();
    updateScrollBars();
    selectionChanged();
}

void ArrangementView::showGroupMenu (int group)
{
    if (! engine.isGroup (group))
        return;

    const auto open = engine.getGroup (group).open;
    juce::PopupMenu menu;
    menu.addSectionHeader ("Group \"" + engine.getGroup (group).name + "\"");
    menu.addItem ("Rename...", [this, group]
    {
        askForName ("Rename group", engine.getGroup (group).name, [this, group] (juce::String name)
        {
            if (engine.isGroup (group))
                engine.getGroup (group).name = name;

            selectionChanged();
        });
    });
    menu.addItem (open ? "Close (hide its tracks)" : "Open (show its tracks)", [this, group]
    {
        engine.getGroup (group).open = ! engine.getGroup (group).open;
        clampScroll();
        updateScrollBars();
        repaint();
    });
    // Le corsie del gruppo: sotto la sua riga, anche quando è chiuso
    {
        const auto lanesId = AudioEngine::groupLanesId (group);
        menu.addSubMenu ("Automation", parametersMenu (lanesId, [this, lanesId] (const juce::String& id)
        {
            if (auto* lanes = engine.findLanes (lanesId))
                for (const auto& lane : lanes->getAutomation())
                    if (lane.parameter == id)
                        return lane.visible;

            return false;
        }, [this, lanesId] (const juce::String& id) { toggleAutomationLane (lanesId, id); }));
    }

    menu.addSeparator();
    menu.addItem ("Ungroup (the tracks stay)", editingEnabled, false, [this, group]
    {
        engine.dissolveGroup (group);
        clampScroll();
        updateScrollBars();
        selectionChanged();
    });
    menu.showMenuAsync (juce::PopupMenu::Options());
}

// Raggruppa...: l'elenco delle tracce da spuntare (quella su cui hai cliccato già spuntata) e il nome del gruppo
void ArrangementView::showGroupDialog (std::vector<int> checkedIds)
{
    class TrackList final : public juce::Component
    {
    public:
        TrackList (AudioEngine& engineToShow, const std::vector<int>& checkedIds)
        {
            for (int i = 0; i < engineToShow.getNumTracks(); ++i)
            {
                const auto& track = engineToShow.getTrack (i);
                auto toggle = std::make_unique<juce::ToggleButton> (track.midi.name);
                toggle->setToggleState (std::find (checkedIds.begin(), checkedIds.end(), track.midi.getId()) != checkedIds.end(), juce::dontSendNotification);
                toggle->setColour (juce::ToggleButton::tickColourId, juce::Colour (0xff62c370));
                addAndMakeVisible (*toggle);
                ids.push_back (track.midi.getId());
                toggles.push_back (std::move (toggle));
            }

            setSize (300, (int) toggles.size() * 24);
        }

        void resized() override
        {
            for (size_t i = 0; i < toggles.size(); ++i)
                toggles[i]->setBounds (0, (int) i * 24, getWidth(), 24);
        }

        std::vector<int> checked() const
        {
            std::vector<int> result;

            for (size_t i = 0; i < toggles.size(); ++i)
                if (toggles[i]->getToggleState())
                    result.push_back (ids[i]);

            return result;
        }

    private:
        std::vector<std::unique_ptr<juce::ToggleButton>> toggles;
        std::vector<int> ids;
    };

    auto list = std::make_shared<TrackList> (engine, checkedIds);
    auto viewport = std::make_shared<juce::Viewport>();
    viewport->setViewedComponent (list.get(), false);
    viewport->setScrollBarsShown (true, false);
    viewport->setSize (310, std::min (list->getHeight(), 260));

    auto groupNumber = 1;

    for (int g = 0; g < AudioEngine::maxGroups; ++g)
        if (engine.isGroup (g))
            ++groupNumber;

    groupWindow = std::make_unique<juce::AlertWindow> ("Group", "Tick the tracks to put in the group:", juce::MessageBoxIconType::NoIcon, this);
    groupWindow->addCustomComponent (viewport.get());
    groupWindow->addTextEditor ("name", "Group " + juce::String (groupNumber), "Group name:");
    groupWindow->addButton ("Group", 1, juce::KeyPress (juce::KeyPress::returnKey));
    groupWindow->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    FileDialogs::placeInside (*groupWindow, this);

    groupWindow->enterModalState (true, juce::ModalCallbackFunction::create (
        [safeThis = juce::Component::SafePointer<ArrangementView> (this), list, viewport] (int result)
    {
        if (safeThis == nullptr || safeThis->groupWindow == nullptr)
            return;

        const auto name = safeThis->groupWindow->getTextEditorContents ("name").trim().substring (0, 40);
        safeThis->groupWindow->setVisible (false);
        const auto members = list->checked();

        if (result != 1 || members.empty())
            return;

        if (safeThis->engine.createGroup (members, name.isNotEmpty() ? name : juce::String ("Group")) < 0)
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::NoIcon, "Group",
                                                    "There are already 16 groups: ungroup one to make another.");
            return;
        }

        safeThis->updateScrollBars();
        safeThis->selectionChanged();
    }));
}

void ArrangementView::renameTrack (int trackId)
{
    if (auto* track = engine.findTrack (trackId))
    {
        askForName ("Rename track", track->midi.name, [this, trackId] (juce::String name)
        {
            if (auto* renamed = engine.findTrack (trackId))
                renamed->midi.name = name;

            selectionChanged();
        });
    }
}

// Una finestrella con il nome da cambiare; onName riceve il nome nuovo (non vuoto) se premi OK
void ArrangementView::askForName (const juce::String& title, const juce::String& current, std::function<void (juce::String)> onName,
                                  const juce::String& prompt)
{
    renameWindow = std::make_unique<juce::AlertWindow> (title, prompt, juce::MessageBoxIconType::NoIcon, this);
    renameWindow->addTextEditor ("name", current);
    renameWindow->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    renameWindow->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    FileDialogs::placeInside (*renameWindow, this);

    renameWindow->enterModalState (true, juce::ModalCallbackFunction::create (
        [safeThis = juce::Component::SafePointer<ArrangementView> (this), onName] (int result)
    {
        if (safeThis == nullptr || safeThis->renameWindow == nullptr)
            return;

        const auto name = safeThis->renameWindow->getTextEditorContents ("name").trim().substring (0, 100);
        safeThis->renameWindow->setVisible (false);

        if (result == 1 && name.isNotEmpty())
            onName (name);
    }));
}

// Più tracce insieme: una domanda sola, se qualcuna ha note o clip
void ArrangementView::deleteTracks (std::vector<int> trackIds)
{
    const auto anyContent = std::any_of (trackIds.begin(), trackIds.end(), [this] (int id)
    {
        const auto* track = engine.findTrack (id);
        return track != nullptr && track->midi.hasNotes();
    });

    const auto removeAll = [safeThis = juce::Component::SafePointer<ArrangementView> (this), trackIds]
    {
        if (safeThis == nullptr)
            return;

        for (const auto id : trackIds)
            if (safeThis->engine.getNumTracks() > 1)
                safeThis->removeTrackNow (id);

        safeThis->moreChosen.clear();
    };

    if (! anyContent)
    {
        removeAll();
        return;
    }

    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::WarningIcon)
                                      .withTitle ("Delete " + juce::String ((int) trackIds.size()) + " tracks?")
                                      .withMessage ("Some of the selected tracks contain notes or audio clips.\n"
                                                    "Deleting them loses those (the audio files stay where they are).")
                                      .withButton ("Delete", 1)
                                      .withButton ("Cancel", 0)
                                      .withAssociatedComponent (this),
                                  [removeAll] (int result)
    {
        if (result == 1)
            removeAll();
    });
}

void ArrangementView::deleteTrack (int trackId)
{
    auto* track = engine.findTrack (trackId);

    if (track == nullptr)
        return;

    if (! track->midi.hasNotes())
    {
        removeTrackNow (trackId);
        return;
    }

    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::WarningIcon)
                                      .withTitle ("Delete the track?")
                                      .withMessage (track->isAudio
                                                        ? "The track \"" + track->midi.name + "\" contains audio clips.\n"
                                                          "Deleting it loses the clips (the audio files stay where they are)."
                                                        : "The track \"" + track->midi.name + "\" contains notes.\n"
                                                          "Deleting it loses its notes and its sound.")
                                      .withButton ("Delete", 1)
                                      .withButton ("Cancel", 0)
                                      .withAssociatedComponent (this),
                                  [safeThis = juce::Component::SafePointer<ArrangementView> (this), trackId] (int result)
    {
        if (safeThis != nullptr && result == 1)
            safeThis->removeTrackNow (trackId);
    });
}

// La traccia audio sparisce e quella da cui era nata (MIDI, o audio col Drill) torna a suonare (il file resta nella cartella Audio)
void ArrangementView::unbounceTrack (int trackId)
{
    const auto* track = engine.findTrack (trackId);
    auto* source = track != nullptr ? engine.findTrack (track->bouncedFromId) : nullptr;

    if (source == nullptr)
        return;

    const auto sourceId = source->midi.getId();
    source->channel.setMuted (false);
    removeTrackNow (trackId);
    selectTrack (sourceId);
}

void ArrangementView::removeTrackNow (int trackId)
{
    if (auto* track = engine.findTrack (trackId); track != nullptr && openClipRef.getTrack() == &track->midi)
        openClipRef.close();

    engine.removeTrack (trackId);
    selectTrack (engine.getSelectedTrackId());
    clampScroll();
    updateScrollBars();
}

//==============================================================================
// Trascinamento dalla Libreria

bool ArrangementView::isInterestedInDragSource (const SourceDetails& details)
{
    return editingEnabled && LibraryPanel::Drag::fromDescription (details.description).kind != LibraryPanel::Drag::Kind::none;
}

// Dove cadrebbe: la traccia sotto il mouse (o una nuova sotto le tracce) e la battuta
void ArrangementView::updateDrop (const SourceDetails& details)
{
    drop = LibraryPanel::Drag::fromDescription (details.description);
    const auto position = details.localPosition.toFloat();

    dropTrackIndex = position.y < (float) laneArea.getY() ? (engine.getNumTracks() > 0 ? 0 : -1) : trackIndexAt (position.y);
    dropBeat = position.x >= (float) laneArea.getX()
                   ? std::max (0.0, std::floor (beatAt (position.x) / Transport::beatsPerBar) * Transport::beatsPerBar)
                   : 0.0;

    if (drop.kind == LibraryPanel::Drag::Kind::midi && drop.file != dropLengthFile)
    {
        dropLengthFile = drop.file;
        const auto notes = MidiImport::readNotes (drop.file);
        dropLength = MidiImport::makeClip (notes.value_or (NoteList {}), {}, 0.0).length;
    }

    repaint();
}

void ArrangementView::itemDragExit (const SourceDetails&)
{
    drop = {};
    repaint();
}

void ArrangementView::itemDropped (const SourceDetails& details)
{
    updateDrop (details);
    const auto dropped = drop;
    const auto trackIndex = dropTrackIndex;
    const auto beat = dropBeat;

    drop = {};
    repaint();

    if (! editingEnabled)
        return;

    if (dropped.kind != LibraryPanel::Drag::Kind::audio && trackIndex >= 0 && engine.getTrack (trackIndex).isAudio)
    {
        juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                          .withIconType (juce::MessageBoxIconType::InfoIcon)
                                          .withTitle ("Audio track")
                                          .withMessage ("Audio files go on an audio track. MIDI files, presets and instruments "
                                                        "go on a MIDI track (or below the tracks, for a new one).")
                                          .withButton ("OK", 0)
                                          .withAssociatedComponent (this),
                                      nullptr);
        return;
    }

    if (dropped.kind == LibraryPanel::Drag::Kind::midi)
    {
        dropMidi (dropped.file, trackIndex, beat);
        return;
    }

    if (dropped.kind == LibraryPanel::Drag::Kind::audio && onAudioDropped != nullptr)
    {
        onAudioDropped (dropped.file, trackIndex, beat);
        return;
    }

    // Preset, campione o strumento: sulla traccia, oppure su una traccia nuova
    const auto isNewTrack = trackIndex < 0;

    if (isNewTrack)
        addTrack();
    else
        selectTrack (engine.getTrack (trackIndex).midi.getId());

    if (onItemDropped != nullptr)
        onItemDropped (dropped, engine.getSelectedTrackId(), isNewTrack);
}

void ArrangementView::addClip (int trackId, Clip clip)
{
    auto* track = engine.findTrack (trackId);

    if (track == nullptr)
        return;

    const auto clipId = clip.id;
    engine.history.beginEdit (track->midi);
    track->midi.setClips (ClipEditing::placeClip (track->midi.getClips(), std::move (clip)));
    openClip (trackId, clipId);
    updateScrollBars();
    repaint();
}

void ArrangementView::dropMidi (const juce::File& file, int trackIndex, double beat, bool nameNewTrack)
{
    auto notes = MidiImport::readNotes (file);

    if (! notes.has_value() || notes->empty())
    {
        juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                          .withIconType (juce::MessageBoxIconType::WarningIcon)
                                          .withTitle ("MIDI file not used")
                                          .withMessage (notes.has_value() ? "There are no notes in \"" + file.getFileName() + "\"."
                                                                          : "\"" + file.getFileName() + "\" can't be read as a MIDI file.")
                                          .withButton ("OK", 0)
                                          .withAssociatedComponent (this),
                                      nullptr);
        return;
    }

    // Le note sono in battiti: seguono sempre il tempo del brano. Se il file dice un altro tempo si chiede se
    // portare il brano al tempo del file
    const auto trackId = juce::isPositiveAndBelow (trackIndex, engine.getNumTracks()) ? engine.getTrack (trackIndex).midi.getId() : -1;
    const auto songBpm = engine.transport.tempoAt (beat);
    const auto fileBpm = MidiImport::readTempo (file);
    const auto changes = MidiImport::readTempoChanges (file);
    auto clip = MidiImport::makeClip (std::move (*notes), file.getFileNameWithoutExtension(), beat);

    if (! fileBpm.has_value() || (std::abs (*fileBpm - songBpm) <= 0.05 && changes.size() < 2))
    {
        placeMidiClip (std::move (clip), trackId, nameNewTrack ? file.getFileNameWithoutExtension() : juce::String());
        return;
    }

    const auto tempoText = [] (double bpm) { return juce::String (bpm, std::abs (bpm - std::round (bpm)) < 0.05 ? 0 : 1); };
    juce::PopupMenu menu;
    menu.addSectionHeader ("How do I place \"" + file.getFileName() + "\"?");
    menu.addItem (1, "Follow the song tempo (it is at " + tempoText (*fileBpm) + " BPM, goes to " + tempoText (songBpm) + ")");
    menu.addItem (2, "Set the song to " + tempoText (*fileBpm) + " BPM (the file tempo)");

    if (changes.size() > 1)
        menu.addItem (3, "Take the file's tempo changes (TEMPO lane: " + juce::String ((int) changes.size()) + " points)");

    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition(),
                        [safeThis = juce::Component::SafePointer<ArrangementView> (this), clip, trackId, bpm = *fileBpm, changes, beat,
                         name = nameNewTrack ? file.getFileNameWithoutExtension() : juce::String()] (int result) mutable
    {
        if (safeThis == nullptr || result <= 0)
            return;

        if (result == 2 || result == 3)
        {
            auto& transport = safeThis->engine.transport;

            if (result == 2)
                transport.setBpm (bpm);
            else
                transport.setTempoMap (MidiImport::placedTempo (*transport.getTempoMap(), changes, beat));

            if (safeThis->onTempoChanged != nullptr)
                safeThis->onTempoChanged();
        }

        safeThis->placeMidiClip (std::move (clip), trackId, name);
    });
}

// Mette il clip sulla traccia (-1: su una traccia MIDI nuova, con quel nome se c'è)
void ArrangementView::placeMidiClip (Clip clip, int trackId, const juce::String& newTrackName)
{
    if (engine.findTrack (trackId) == nullptr)
    {
        const auto before = engine.getNumTracks();
        addTrack();

        if (engine.getNumTracks() == before)
            return; // non si poteva aggiungere (stai registrando)

        trackId = engine.getSelectedTrackId();
        engine.setInstrument (trackId, AudioEngine::InstrumentKind::synth); // un file MIDI si sente subito, con Sol Synth

        if (newTrackName.isNotEmpty())
            engine.findTrack (trackId)->midi.name = newTrackName.substring (0, 60);
    }

    auto& track = engine.findTrack (trackId)->midi;
    const auto clipId = clip.id;

    engine.history.beginEdit (track);
    track.setClips (ClipEditing::placeClip (track.getClips(), std::move (clip)));
    openClip (trackId, clipId);
    updateScrollBars();
    repaint();
}

void ArrangementView::paintDrop (juce::Graphics& g)
{
    if (drop.kind == LibraryPanel::Drag::Kind::none)
        return;

    juce::Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (headerArea.getUnion (laneArea));

    const auto row = dropTrackIndex >= 0 ? dropTrackIndex : engine.getNumTracks();
    const auto top = trackTop (row);

    if (drop.goesOnTrack())
    {
        const juce::Rectangle<int> rowArea (headerArea.getX(), top, laneArea.getRight() - headerArea.getX(), heightOf (row));
        g.setColour (SolColours::accent.withAlpha (0.12f));
        g.fillRect (rowArea);
        g.setColour (SolColours::accent);
        g.drawRect (rowArea, 1);
    }
    else
    {
        const juce::Rectangle<float> box (xForBeat (dropBeat), (float) top + 2.0f,
                                          (float) (dropLength * view.pixelsPerBeat), (float) heightOf (row) - 5.0f);
        g.setColour (SolColours::accent.withAlpha (0.25f));
        g.fillRect (box);
        g.setColour (SolColours::accentLight);
        g.drawRect (box, 1.0f);
    }

    if (dropTrackIndex < 0)
    {
        g.setColour (SolColours::text);
        g.setFont (juce::FontOptions (12.0f));
        g.drawText ("+ New track", headerArea.getX() + 8, top, headerWidth - 12, trackHeight, juce::Justification::centredLeft);
    }
}

//==============================================================================
// Automazione: corsie sotto la traccia, una per parametro. La linea ha il colore della traccia; i punti si
// aggiungono con un clic e si trascinano liberi (Shift: a sedicesimi); tutti i comandi anche dal tasto destro.

// Il colore della corsia: quello dei clip della traccia (se gliel'hai cambiato, quello che c'è di più), così la
// curva sotto la Drum rossa è rossa
juce::uint32 ArrangementView::automationColour (const MidiTrack& track)
{
    std::map<juce::uint32, int> counts;

    for (const auto& clip : track.getClips())
        ++counts[clip.colour != 0 ? clip.colour : track.colour];

    auto best = track.colour;
    auto most = 0;

    for (const auto& [colour, count] : counts)
    {
        if (count > most)
        {
            best = colour;
            most = count;
        }
    }

    return best;
}

float ArrangementView::yForValue (juce::Rectangle<int> row, float value) const
{
    return (float) row.getY() + 6.0f + (1.0f - value) * (float) (row.getHeight() - 12);
}

float ArrangementView::valueForY (juce::Rectangle<int> row, float y) const
{
    return juce::jlimit (0.0f, 1.0f, 1.0f - (y - (float) row.getY() - 6.0f) / (float) (row.getHeight() - 12));
}

int ArrangementView::pointAt (int index, int lane, juce::Point<float> position) const
{
    const auto* holder = lanesOf (index);

    if (holder == nullptr)
        return -1;

    const auto& automation = holder->getAutomation();

    if (! juce::isPositiveAndBelow (lane, (int) automation.size()))
        return -1;

    const auto row = automationRow (index, lane);
    const auto& points = automation[(size_t) lane].points;

    for (int p = (int) points.size() - 1; p >= 0; --p)
        if (position.getDistanceFrom ({ xForBeat (points[(size_t) p].beat), yForValue (row, points[(size_t) p].value) }) <= 7.0f)
            return p;

    return -1;
}

void ArrangementView::changeAutomation (int index, const std::function<void (AutomationList&)>& change, bool newStep)
{
    auto* holder = lanesOf (index);

    if (holder == nullptr)
        return;

    if (newStep)
        engine.history.beginEdit (*holder);

    auto automation = holder->getAutomation();
    change (automation);
    holder->setAutomation (std::move (automation));
    clampScroll();
    updateScrollBars();
    repaint();
}

void ArrangementView::paintAutomation (juce::Graphics& g, int index, int lane)
{
    const auto* holder = lanesOf (index);
    const auto target = targetOf (index);

    if (holder == nullptr || ! target.has_value())
        return;

    const auto& automation = holder->getAutomation()[(size_t) lane];
    const auto colour = juce::Colour (ownerColour (index));
    const auto row = automationRow (index, lane);
    const auto header = row.withWidth (headerArea.getWidth());
    const auto area = row.withLeft (laneArea.getX());

    // A sinistra: il parametro (una tendina), la scrittura o la maniglia per spostare tutta la curva, il valore
    g.setColour (SolColours::raised);
    g.fillRect (header.reduced (0, 1));
    g.setColour (colour);
    g.fillRect (header.reduced (0, 1).removeFromLeft (3));

    const auto nameBox = juce::Rectangle<int> (header.getX() + 12, header.getY() + 5, header.getWidth() - 24, 20);
    g.setColour (SolColours::window);
    g.fillRect (nameBox);
    g.setColour (SolColours::outline);
    g.drawRect (nameBox, 1);
    g.setColour (SolColours::text);
    g.setFont (juce::FontOptions (12.0f));
    g.drawText (Automation::nameOf (*target, automation.parameter) + juce::String::fromUTF8 (" \xe2\x96\xbe"), nameBox.reduced (6, 0),
                juce::Justification::centredLeft, true);

    const auto now = automation.valueAt (engine.transport.getPositionInBeats());
    const auto current = now.has_value() ? now : Automation::read (*target, automation.parameter);
    g.setFont (juce::FontOptions (11.0f));
    g.setColour (automation.writing ? SolColours::accentLight : SolColours::textDim);
    g.drawText (automation.writing ? juce::String::fromUTF8 ("\xe2\x97\x8f writing") : juce::String::fromUTF8 ("\xe2\x86\x95 whole curve"),
                header.getX() + 12, header.getY() + 30, 100, 14, juce::Justification::centredLeft, false);
    g.setColour (SolColours::textDim);
    g.drawText (current.has_value() ? Automation::text (*target, automation.parameter, *current) : juce::String(),
                header.getX() + 12, header.getY() + 45, header.getWidth() - 24, 14, juce::Justification::centredLeft, false);

    // A destra la curva
    juce::Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (area);
    g.setColour (colour.withAlpha (0.05f));
    g.fillRect (area);
    g.setColour (SolColours::outline);
    g.drawHorizontalLine (area.getBottom() - 1, (float) area.getX(), (float) area.getRight());

    if (automation.points.empty())
    {
        // Nessun punto: la linea tratteggiata al valore di adesso, e come si comincia
        if (current.has_value())
        {
            const auto y = yForValue (row, *current);
            const float dashes[] = { 4.0f, 4.0f };
            g.setColour (colour.withAlpha (0.6f));
            g.drawDashedLine (juce::Line<float> ((float) area.getX(), y, (float) area.getRight(), y), dashes, 2, 1.5f);
        }

        g.setColour (SolColours::textDim);
        g.drawText ("Click to add a point (right-click: the commands)", area.reduced (10, 0), juce::Justification::centredLeft, false);
        return;
    }

    juce::Path line, fill;
    auto first = true;

    for (auto x = (float) area.getX(); x <= (float) area.getRight(); x += 1.0f)
    {
        const auto y = yForValue (row, *automation.valueAt (beatAt (x)));

        if (first)
        {
            line.startNewSubPath (x, y);
            fill.startNewSubPath (x, (float) area.getBottom());
            fill.lineTo (x, y);
            first = false;
        }
        else
        {
            line.lineTo (x, y);
            fill.lineTo (x, y);
        }
    }

    fill.lineTo ((float) area.getRight(), (float) area.getBottom());
    fill.closeSubPath();
    g.setColour (colour.withAlpha (0.12f));
    g.fillPath (fill);
    g.setColour (colour.brighter (0.3f));
    g.strokePath (line, juce::PathStrokeType (2.0f));

    for (size_t p = 0; p < automation.points.size(); ++p)
    {
        const auto& point = automation.points[p];
        const auto centre = juce::Point<float> (xForBeat (point.beat), yForValue (row, point.value));
        const auto dragged = automationDrag == AutomationDrag::point && dragAutomationTrack == index && dragAutomationLane == lane && dragPoint == (int) p;

        g.setColour (dragged ? colour.brighter (0.3f) : SolColours::window);
        g.fillEllipse (juce::Rectangle<float> (10.0f, 10.0f).withCentre (centre));
        g.setColour (colour.brighter (0.3f));
        g.drawEllipse (juce::Rectangle<float> (10.0f, 10.0f).withCentre (centre), 2.0f);

        // Trascinandolo, il valore preciso accanto
        if (dragged)
        {
            g.setColour (colour.brighter (0.6f));
            g.drawText (Automation::text (*target, automation.parameter, point.value),
                        juce::Rectangle<float> (centre.x + 8.0f, centre.y - (centre.y > (float) row.getCentreY() ? 18.0f : -4.0f), 90.0f, 14.0f),
                        juce::Justification::centredLeft, false);
        }
    }
}

juce::PopupMenu ArrangementView::parametersMenu (int lanesId, std::function<bool (const juce::String&)> ticked,
                                                 std::function<void (const juce::String&)> chosen)
{
    // Il mixer subito; lo strumento e ogni effetto in un sottomenu con il suo nome
    juce::PopupMenu menu;
    std::vector<std::pair<juce::String, juce::PopupMenu>> sections;

    if (const auto target = targetOf (ownerOfLanes (lanesId)))
    {
        for (const auto& parameter : Automation::parametersOf (*target))
        {
            if (parameter.section == "Mixer")
            {
                menu.addItem (parameter.name, true, ticked (parameter.id), [chosen, id = parameter.id] { chosen (id); });
                continue;
            }

            if (sections.empty() || sections.back().first != parameter.section)
                sections.emplace_back (parameter.section, juce::PopupMenu());

            sections.back().second.addItem (parameter.name, true, ticked (parameter.id), [chosen, id = parameter.id] { chosen (id); });
        }
    }

    for (auto& [name, section] : sections)
        menu.addSubMenu (name, section);

    return menu;
}

// Dal menu della traccia: mostra la corsia di quel parametro (la crea, se non c'è) o la nasconde
void ArrangementView::toggleAutomationLane (int lanesId, const juce::String& parameter)
{
    const auto index = ownerOfLanes (lanesId);

    changeAutomation (index, [&parameter] (AutomationList& automation)
    {
        for (auto& lane : automation)
        {
            if (lane.parameter == parameter)
            {
                lane.visible = ! lane.visible;
                return;
            }
        }

        AutomationLane lane;
        lane.parameter = parameter;
        automation.push_back (std::move (lane));
    }, false);
}

void ArrangementView::stopAllWriting()
{
    for (const auto owner : automationOwners())
    {
        auto* lanes = lanesOf (owner);
        auto others = lanes->getAutomation();
        auto changed = false;

        for (auto& other : others)
            changed = std::exchange (other.writing, false) || changed;

        if (changed)
            lanes->setAutomation (std::move (others));
    }
}

void ArrangementView::writeBlend (int trackId)
{
    const auto* track = engine.findTrack (trackId);

    if (track == nullptr || ! track->plays (AudioEngine::InstrumentKind::pad))
        return;

    stopAllWriting();
    changeAutomation (ownerOfLanes (trackId), [] (AutomationList& automation)
    {
        for (const auto* parameter : { "pad:blendX", "pad:blendY" })
        {
            auto found = std::find_if (automation.begin(), automation.end(), [parameter] (const AutomationLane& lane) { return lane.parameter == parameter; });

            if (found == automation.end())
            {
                AutomationLane lane;
                lane.parameter = parameter;
                automation.push_back (std::move (lane));
                found = automation.end() - 1;
            }

            found->visible = true;
            found->writing = true;
        }
    }, false);
}

void ArrangementView::showAutomationLane (int trackId, const juce::String& parameter, bool write)
{
    if (engine.findTrack (trackId) == nullptr && trackId != AudioEngine::masterLanesId)
        return;

    if (write)
        stopAllWriting();

    changeAutomation (ownerOfLanes (trackId), [&parameter, write] (AutomationList& automation)
    {
        auto found = std::find_if (automation.begin(), automation.end(), [&parameter] (const AutomationLane& lane) { return lane.parameter == parameter; });

        if (found == automation.end())
        {
            AutomationLane lane;
            lane.parameter = parameter;
            automation.push_back (std::move (lane));
            found = automation.end() - 1;
        }

        found->visible = true;
        found->writing = write || found->writing;
    }, false);
}

// La tendina in alto a sinistra della corsia: la corsia passa a un altro parametro
void ArrangementView::showParameterMenu (int index, int lane)
{
    const auto* holder = lanesOf (index);

    if (holder == nullptr)
        return;

    const auto trackId = holder->getId();
    const auto current = holder->getAutomation()[(size_t) lane].parameter;

    auto menu = parametersMenu (trackId, [current] (const juce::String& id) { return id == current; },
                                [this, trackId, lane] (const juce::String& id)
    {
        changeAutomation (ownerOfLanes (trackId), [lane, &id] (AutomationList& automation)
        {
            if (! juce::isPositiveAndBelow (lane, (int) automation.size()) || automation[(size_t) lane].parameter == id)
                return;

            automation[(size_t) lane].visible = false;

            for (auto& other : automation)
            {
                if (other.parameter == id)
                {
                    other.visible = true;
                    return;
                }
            }

            AutomationLane added;
            added.parameter = id;
            automation.insert (automation.begin() + lane + 1, std::move (added));
        }, false);
    });

    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

void ArrangementView::showAutomationMenu (int index, int lane, juce::Point<float> position)
{
    const auto* holder = lanesOf (index);
    const auto target = targetOf (index);

    if (holder == nullptr || ! target.has_value())
        return;

    const auto& automation = holder->getAutomation()[(size_t) lane];
    const auto trackId = holder->getId();
    const auto onCurve = laneArea.contains (position.toInt());
    const auto point = onCurve ? pointAt (index, lane, position) : -1;
    const auto beat = std::max (0.0, beatAt (position.x));
    const auto value = valueForY (automationRow (index, lane), position.y);
    const auto find = [this, trackId] { return ownerOfLanes (trackId); };

    // Il tratto sotto il mouse comincia dal punto prima
    auto segment = -1;

    for (size_t p = 0; p < automation.points.size(); ++p)
        if (automation.points[p].beat <= beat)
            segment = (int) p;

    juce::PopupMenu menu;
    menu.addSectionHeader (Automation::nameOf (*target, automation.parameter));
    menu.addItem ("Add a point here", onCurve && editingEnabled, false, [this, find, lane, beat, value]
    {
        changeAutomation (find(), [lane, beat, value] (AutomationList& a) { a[(size_t) lane].points.push_back ({ beat, value, false }); }, true);
    });
    menu.addItem ("Delete this point", point >= 0 && editingEnabled, false, [this, find, lane, point]
    {
        changeAutomation (find(), [lane, point] (AutomationList& a) { a[(size_t) lane].points.erase (a[(size_t) lane].points.begin() + point); }, true);
    });

    const auto smooth = segment >= 0 && automation.points[(size_t) segment].smooth;
    menu.addItem (smooth ? "Straight curve from here" : "Smooth curve from here", segment >= 0 && segment + 1 < (int) automation.points.size() && editingEnabled, false,
                  [this, find, lane, segment]
    {
        changeAutomation (find(), [lane, segment] (AutomationList& a) { a[(size_t) lane].points[(size_t) segment].smooth = ! a[(size_t) lane].points[(size_t) segment].smooth; }, true);
    });
    menu.addSeparator();

    for (const auto direction : { 1, -1 })
    {
        menu.addItem (direction > 0 ? "Raise the whole curve" : "Lower the whole curve", ! automation.points.empty() && editingEnabled, false,
                      [this, find, lane, direction, parameter = automation.parameter]
        {
            changeAutomation (find(), [lane, direction, &parameter] (AutomationList& a)
            {
                for (auto& p : a[(size_t) lane].points)
                    p.value = Automation::shifted (parameter, p.value, direction);
            }, true);
        });
    }

    menu.addItem ("Write by moving the knob", editingEnabled, automation.writing, [this, find, lane, wasWriting = automation.writing]
    {
        // Una scrittura alla volta: le altre corsie smettono (anche quelle dei gruppi, dei ritorni, del Master)
        stopAllWriting();
        changeAutomation (find(), [lane, wasWriting] (AutomationList& a) { a[(size_t) lane].writing = ! wasWriting; }, false);
    });

    // BLEND di Sol Pad: X e Y si scrivono insieme, muovendo il punto nel quadrato
    if (automation.parameter == "pad:blendX" || automation.parameter == "pad:blendY")
        menu.addItem ("Write BLEND by moving the point (X and Y together)", editingEnabled, false, [this, trackId] { writeBlend (trackId); });
    menu.addSeparator();
    menu.addItem ("Clear the automation", ! automation.points.empty() && editingEnabled, false, [this, find, lane]
    {
        changeAutomation (find(), [lane] (AutomationList& a) { a[(size_t) lane].points.clear(); }, true);
    });
    menu.addItem ("Hide the lane", [this, find, lane]
    {
        changeAutomation (find(), [lane] (AutomationList& a) { a[(size_t) lane].visible = false; a[(size_t) lane].writing = false; }, false);
    });
    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

// "Scrivi muovendo la manopola": mentre suona, la curva prende il valore della manopola (che il thread audio
// lascia stare). Ogni giro del loop riscrive il suo tratto. Fermando, la scrittura finisce: un solo Annulla
void ArrangementView::updateAutomationWriting()
{
    const auto playing = engine.transport.isPlaying();
    const auto beat = engine.transport.getPositionInBeats();

    // Le corsie in scrittura, di una traccia o di un gruppo, un ritorno, il Master: di solito una sola; BLEND di
    // Sol Pad ne scrive due insieme (X e Y), della stessa traccia
    MidiTrack* holder = nullptr;
    int writer = -1;
    juce::StringArray parameters;

    for (const auto owner : automationOwners())
    {
        for (const auto& lane : lanesOf (owner)->getAutomation())
        {
            if (lane.writing)
            {
                holder = lanesOf (owner);
                writer = owner;
                parameters.addIfNotAlreadyThere (lane.parameter);
            }
        }

        if (holder != nullptr)
            break;
    }

    const auto target = writer >= 0 ? targetOf (writer) : std::nullopt;

    const auto finish = [this]
    {
        if (! writeStarted)
            return;

        writeStarted = false;

        if (auto* written = engine.findLanes (writingTrackId))
        {
            auto automation = written->getAutomation();

            for (auto& candidate : automation)
                for (const auto& pass : writePasses)
                    if (candidate.parameter == pass.parameter)
                        candidate.writing = false;

            written->setAutomation (std::move (automation));
        }

        writePasses.clear();
        repaint();
    };

    if (holder == nullptr || ! target.has_value() || ! playing || beat < 0.0)
    {
        if (! playing)
            finish();

        return;
    }

    auto laneOf = [holder] (const juce::String& parameter)
    {
        const auto& automation = holder->getAutomation();

        for (size_t k = 0; k < automation.size(); ++k)
            if (automation[k].parameter == parameter)
                return (int) k;

        return -1;
    };

    juce::StringArray writing;

    for (const auto& pass : writePasses)
        writing.add (pass.parameter);

    if (! writeStarted || writingTrackId != holder->getId() || writing != parameters)
    {
        engine.history.beginEdit (*holder);
        writeStarted = true;
        writingTrackId = holder->getId();
        writePasses.clear();

        for (const auto& parameter : parameters)
            writePasses.push_back ({ parameter, beat, holder->getAutomation()[(size_t) laneOf (parameter)].points, {} });
    }
    else if (beat < lastWriteBeat - 1.0e-6)
    {
        // Il loop è ripartito: quello scritto finora resta, si ricomincia a scrivere da qui
        for (auto& pass : writePasses)
        {
            pass.original = holder->getAutomation()[(size_t) laneOf (pass.parameter)].points;
            pass.start = beat;
            pass.points.clear();
        }
    }

    lastWriteBeat = beat;
    auto automation = holder->getAutomation();

    for (auto& pass : writePasses)
    {
        const auto value = Automation::read (*target, pass.parameter);
        const auto lane = laneOf (pass.parameter);

        if (! value.has_value() || lane < 0)
            continue;

        // Un punto nuovo solo se la manopola si è mossa (o ogni battito, per tenere la curva fedele)
        auto& written = pass.points;

        if (written.size() >= 2 && std::abs (written.back().value - *value) < 0.003f
            && std::abs (written[written.size() - 2].value - *value) < 0.003f && beat - written[written.size() - 2].beat < 1.0)
            written.back().beat = beat;
        else
            written.push_back ({ beat, *value, false });

        auto& points = automation[(size_t) lane].points;
        points.clear();

        for (const auto& point : pass.original)
            if (point.beat < pass.start - 1.0e-9 || point.beat > beat + 1.0e-9)
                points.push_back (point);

        points.insert (points.end(), written.begin(), written.end());
    }

    holder->setAutomation (std::move (automation));
    repaint();
}
