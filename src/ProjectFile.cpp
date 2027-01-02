#include "ProjectFile.h"
#include "TrackerFx.h"

namespace ProjectFile
{

juce::File defaultFolder()
{
    return juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Sol DAW");
}

namespace
{
    juce::File& chosenSongsFolder()
    {
        static juce::File folder;
        return folder;
    }
}

juce::File songsFolder()
{
    return chosenSongsFolder() != juce::File() ? chosenSongsFolder() : defaultFolder();
}

void setSongsFolder (const juce::File& folder)
{
    chosenSongsFolder() = folder;
}

juce::File autosaveFile()
{
   #if SOL_VR
    return defaultFolder().getChildFile (".autosave-vr.soldaw"); // provata sul PC: non tocca quello della Sol DAW vera
   #else
    return defaultFolder().getChildFile (".autosave.soldaw");
   #endif
}

namespace
{
    constexpr double bar = 4.0; // battiti per battuta

    void writeNotes (juce::XmlElement& parent, const NoteList& notes)
    {
        for (const auto& note : notes)
        {
            auto* element = parent.createNewChildElement ("Note");
            element->setAttribute ("pitch", note.pitch);
            element->setAttribute ("start", note.start);
            element->setAttribute ("length", note.length);
            element->setAttribute ("velocity", note.velocity);

            if (note.trackerColumn >= 0)
                element->setAttribute ("column", note.trackerColumn);

            if (TrackerFx::isNoteCommand (note.fx))
            {
                element->setAttribute ("fx", juce::String::charToString (note.fx));
                element->setAttribute ("fxValue", note.fxValue);
                element->setAttribute ("fxRow", note.fxRow);
            }
        }
    }

    // Valori fuori misura vengono riportati nei limiti, così un file ritoccato a mano non fa danni
    NoteList readNotes (const juce::XmlElement& parent)
    {
        NoteList notes;

        for (auto* element : parent.getChildWithTagNameIterator ("Note"))
        {
            MidiNote note;
            note.pitch = juce::jlimit (0, 127, element->getIntAttribute ("pitch", 60));
            note.start = std::max (0.0, element->getDoubleAttribute ("start", 0.0));
            note.length = std::max (1.0 / 64.0, element->getDoubleAttribute ("length", 0.25));
            note.velocity = juce::jlimit (1, 127, element->getIntAttribute ("velocity", 100));
            note.trackerColumn = juce::jlimit (-1, 63, element->getIntAttribute ("column", -1));

            if (const auto fx = element->getStringAttribute ("fx"); fx.length() == 1 && TrackerFx::isNoteCommand (fx[0]))
            {
                note.fx = (char) fx[0];
                note.fxValue = juce::jlimit (0, 99, element->getIntAttribute ("fxValue", 0));
                note.fxRow = juce::jlimit (1.0 / 64.0, 4.0, element->getDoubleAttribute ("fxRow", 0.25));
            }
            notes.push_back (note);
        }

        return notes;
    }

    std::unique_ptr<juce::XmlElement> readInstrumentState (const juce::XmlElement* instrument)
    {
        if (instrument != nullptr)
            if (auto* state = instrument->getFirstChildElement())
                return std::make_unique<juce::XmlElement> (*state);

        return nullptr;
    }

    // Colonne del Tracker (muto, solo): "0 2 5"
    juce::String writeColumns (const std::vector<int>& columns)
    {
        juce::StringArray parts;

        for (auto column : columns)
            parts.add (juce::String (column));

        return parts.joinIntoString (" ");
    }

    std::vector<int> readColumns (const juce::String& text)
    {
        std::vector<int> columns;

        for (const auto& part : juce::StringArray::fromTokens (text, " ", {}))
            if (const auto column = part.getIntValue(); part.containsOnly ("0123456789") && column < 64)
                columns.push_back (column);

        std::sort (columns.begin(), columns.end());
        columns.erase (std::unique (columns.begin(), columns.end()), columns.end());
        return columns;
    }

    // Versione 1: le note stavano direttamente nella traccia. Diventano un clip
    // che parte dall'inizio e arriva alla fine della battuta dell'ultima nota.
    TrackData readVersion1 (const juce::XmlElement& xml)
    {
        TrackData track;
        track.name = "Track 1";

        if (auto* element = xml.getChildByName ("Track"))
        {
            Clip clip;
            clip.notes = readNotes (*element);

            if (! clip.notes.empty())
            {
                auto lastEnd = 0.0;

                for (const auto& note : clip.notes)
                    lastEnd = std::max (lastEnd, note.end());

                clip.length = std::max (bar, std::ceil (lastEnd / bar - 1.0e-9) * bar);
                clip.loopLength = clip.length;
                track.clips.push_back (std::move (clip));
            }
        }

        track.instrumentState = readInstrumentState (xml.getChildByName ("Instrument"));
        return track;
    }

    // tag: "Effect" (gli effetti di Sol DAW) o "Plugin" (i plugin degli altri)
    void writeEffects (juce::XmlElement& parent, const std::vector<EffectData>& effects, const juce::String& tag = "Effect")
    {
        for (const auto& effect : effects)
        {
            auto* element = parent.createNewChildElement (tag);
            element->setAttribute ("type", effect.type);
            element->setAttribute ("id", effect.id);

            if (! effect.on)
                element->setAttribute ("on", false);

            element->setAttribute ("state", effect.state);
        }
    }

    std::vector<EffectData> readEffects (const juce::XmlElement& parent, const juce::String& tag = "Effect")
    {
        std::vector<EffectData> effects;

        for (auto* element : parent.getChildWithTagNameIterator (tag))
            if (const auto type = element->getStringAttribute ("type"); type.isNotEmpty())
                effects.push_back ({ type, element->getIntAttribute ("id", -1), element->getBoolAttribute ("on", true), element->getStringAttribute ("state") });

        return effects;
    }

    void writeChannel (juce::XmlElement& parent, const ChannelData& channel)
    {
        auto* element = parent.createNewChildElement ("Channel");
        element->setAttribute ("volume", channel.volumeDb);
        element->setAttribute ("pan", channel.pan);
        element->setAttribute ("mute", (int) channel.muted);
        element->setAttribute ("solo", (int) channel.soloed);

        for (size_t i = 0; i < channel.sends.size(); ++i)
        {
            const auto& send = channel.sends[i];

            if (send.levelDb > -60.0f || send.preFader)
            {
                auto* sendElement = element->createNewChildElement ("Send");
                sendElement->setAttribute ("index", (int) i);
                sendElement->setAttribute ("level", send.levelDb);
                sendElement->setAttribute ("pre", (int) send.preFader);
            }
        }
    }

    // Senza <Channel> (file della versione 2): 0 dB, al centro, acceso
    ChannelData readChannel (const juce::XmlElement* element)
    {
        ChannelData channel;

        if (element != nullptr)
        {
            channel.volumeDb = juce::jlimit (-60.0f, 6.0f, (float) element->getDoubleAttribute ("volume", 0.0));
            channel.pan = juce::jlimit (-1.0f, 1.0f, (float) element->getDoubleAttribute ("pan", 0.0));
            channel.muted = element->getBoolAttribute ("mute", false);
            channel.soloed = element->getBoolAttribute ("solo", false);

            for (auto* sendElement : element->getChildWithTagNameIterator ("Send"))
            {
                const auto index = sendElement->getIntAttribute ("index", -1);

                if (juce::isPositiveAndBelow (index, (int) channel.sends.size()))
                {
                    auto& send = channel.sends[(size_t) index];
                    send.levelDb = juce::jlimit (-60.0f, 6.0f, (float) sendElement->getDoubleAttribute ("level", -60.0));
                    send.preFader = sendElement->getBoolAttribute ("pre", false);
                }
            }
        }

        return channel;
    }

    // L'automazione: una corsia per parametro, con i suoi punti (tracce, gruppi, ritorni, Master)
    void writeAutomation (juce::XmlElement& parent, const AutomationList& automation)
    {
        for (const auto& lane : automation)
        {
            auto* laneElement = parent.createNewChildElement ("Automation");
            laneElement->setAttribute ("parameter", lane.parameter);
            laneElement->setAttribute ("visible", lane.visible);

            for (const auto& point : lane.points)
            {
                auto* pointElement = laneElement->createNewChildElement ("Point");
                pointElement->setAttribute ("beat", point.beat);
                pointElement->setAttribute ("value", point.value);

                if (point.smooth)
                    pointElement->setAttribute ("smooth", true);
            }
        }
    }

    AutomationList readAutomation (const juce::XmlElement& element)
    {
        AutomationList automation;

        for (auto* laneElement : element.getChildWithTagNameIterator ("Automation"))
        {
            AutomationLane lane;
            lane.parameter = laneElement->getStringAttribute ("parameter").substring (0, 100);
            lane.visible = laneElement->getBoolAttribute ("visible", true);

            for (auto* point : laneElement->getChildWithTagNameIterator ("Point"))
                lane.points.push_back ({ std::max (0.0, point->getDoubleAttribute ("beat")),
                                         juce::jlimit (0.0f, 1.0f, (float) point->getDoubleAttribute ("value")),
                                         point->getBoolAttribute ("smooth", false) });

            if (lane.parameter.isNotEmpty())
                automation.push_back (std::move (lane));
        }

        return automation;
    }

    TrackData readTrack (const juce::XmlElement& element, const juce::File& folder)
    {
        TrackData track;
        track.audio = element.getStringAttribute ("kind") == "audio";
        track.bouncedFrom = track.audio ? element.getIntAttribute ("bouncedFrom", -1) : -1;
        track.height = juce::jlimit (36, 240, element.getIntAttribute ("height", 36));
        track.group = element.getIntAttribute ("group", -1);
        track.effects = readEffects (element);
        track.plugins = readEffects (element, "Plugin");

        track.automation = readAutomation (element);

        // "1+2" (stereo) o "3" (mono), contati da 1
        if (const auto input = element.getStringAttribute ("input"); track.audio && input.isNotEmpty())
        {
            track.inputLeft = juce::jlimit (0, 63, input.upToFirstOccurrenceOf ("+", false, false).getIntValue() - 1);
            track.inputRight = input.contains ("+") ? juce::jlimit (0, 63, input.fromFirstOccurrenceOf ("+", false, false).getIntValue() - 1) : -1;
        }
        track.name = element.getStringAttribute ("name").substring (0, 100);
        track.colour = (juce::uint32) element.getStringAttribute ("colour").getHexValue32();

        for (auto* clipElement : element.getChildWithTagNameIterator ("Clip"))
        {
            Clip clip;
            clip.name = clipElement->getStringAttribute ("name").substring (0, 100);
            clip.start = std::max (0.0, clipElement->getDoubleAttribute ("start", 0.0));
            clip.length = std::max (1.0 / 16.0, clipElement->getDoubleAttribute ("length", bar));
            const auto offset = std::max (0.0, clipElement->getDoubleAttribute ("offset", 0.0));

            // Prima del giro (le prime versioni 2) il clip suonava il tratto da offset a offset + length
            clip.loopLength = std::max (1.0 / 16.0, clipElement->getDoubleAttribute ("loopLength", offset + clip.length));
            clip.offset = wrapIntoLoop (offset, clip.loopLength);
            clip.colour = (juce::uint32) clipElement->getStringAttribute ("colour").getHexValue32();
            clip.showInTracker = clipElement->getStringAttribute ("view") == "tracker";
            clip.mutedColumns = readColumns (clipElement->getStringAttribute ("mutedColumns"));
            clip.soloColumns = readColumns (clipElement->getStringAttribute ("soloColumns"));
            clip.notes = readNotes (*clipElement);

            // Le take: "punto nel file:lunghezza" separate da spazi
            for (const auto& item : juce::StringArray::fromTokens (clipElement->getStringAttribute ("takes"), " ", ""))
                if (item.contains (":"))
                    clip.takes.push_back ({ std::max (0.0, item.upToFirstOccurrenceOf (":", false, false).getDoubleValue()),
                                            std::max (1.0 / 16.0, item.fromFirstOccurrenceOf (":", false, false).getDoubleValue()) });

            clip.take = juce::jlimit (0, std::max (0, (int) clip.takes.size() - 1), clipElement->getIntAttribute ("take", 0));
            clip.gainDb = (float) juce::jlimit (-60.0, 24.0, clipElement->getDoubleAttribute ("gain", 0.0));
            clip.fadeIn = std::max (0.0, clipElement->getDoubleAttribute ("fadeIn", 0.0));
            clip.fadeOut = std::max (0.0, clipElement->getDoubleAttribute ("fadeOut", 0.0));
            clip.fileBpm = juce::jlimit (0.0, 999.0, clipElement->getDoubleAttribute ("fileBpm", 0.0));
            clip.followTempo = clipElement->getBoolAttribute ("followTempo", true);
            clip.stretchMode = juce::jlimit (0, 2, clipElement->getIntAttribute ("stretch", 0));

            if (const auto path = clipElement->getStringAttribute ("audio"); path.isNotEmpty())
            {
                if (juce::File::isAbsolutePath (path))
                    clip.audioFile = juce::File (path);
                else if (folder != juce::File())
                    clip.audioFile = folder.getChildFile (path);
                else
                    continue; // relativo a niente: non si sa dove sia

                clip.notes.clear();
            }

            if (clip.isAudio() != track.audio)
                continue; // un clip audio su una traccia di note (o il contrario) non si può suonare

            track.clips.push_back (std::move (clip));
        }

        track.instrumentState = readInstrumentState (element.getChildByName ("Instrument"));

        if (auto* instrument = element.getChildByName ("Instrument"); instrument != nullptr && ! track.audio)
            track.instrumentChosen = instrument->getBoolAttribute ("chosen", true);

        if (auto* sequencer = element.getChildByName ("Sequencer"); sequencer != nullptr && ! track.audio)
            track.steps = Steps::fromXml (*sequencer);

        track.channel = readChannel (element.getChildByName ("Channel"));
        return track;
    }
}

std::unique_ptr<juce::XmlElement> toXml (const ProjectData& project, const juce::File& folder)
{
    auto root = std::make_unique<juce::XmlElement> ("SolDawProject");
    root->setAttribute ("version", currentVersion);
    root->setAttribute ("selectedTrack", project.selectedTrack);
    root->setAttribute ("armedTrack", project.armedTrack);
    root->setAttribute ("effectTracks", "position");

    auto* transport = root->createNewChildElement ("Transport");
    transport->setAttribute ("bpm", project.bpm);
    transport->setAttribute ("loop", (int) project.loopEnabled);
    transport->setAttribute ("loopBeats", project.loopLengthBeats);
    transport->setAttribute ("loopStart", project.loopStartBeats);
    transport->setAttribute ("metronome", (int) project.metronomeEnabled);

    if (project.tempoLaneVisible)
        transport->setAttribute ("tempoLane", 1);

    if (project.tempoLaneHeight != ProjectData().tempoLaneHeight)
        transport->setAttribute ("tempoLaneHeight", project.tempoLaneHeight);

    for (const auto& change : project.tempoChanges)
    {
        auto* point = transport->createNewChildElement ("TempoChange");
        point->setAttribute ("beat", change.beat);
        point->setAttribute ("bpm", change.bpm);

        if (change.ramp)
            point->setAttribute ("ramp", 1);
    }

    for (const auto& trackData : project.tracks)
    {
        auto* track = root->createNewChildElement ("Track");

        if (trackData.audio)
            track->setAttribute ("kind", "audio");

        if (trackData.bouncedFrom >= 0)
            track->setAttribute ("bouncedFrom", trackData.bouncedFrom);

        if (trackData.height != 36)
            track->setAttribute ("height", trackData.height);

        if (trackData.group >= 0)
            track->setAttribute ("group", trackData.group);

        writeEffects (*track, trackData.plugins, "Plugin");
        writeEffects (*track, trackData.effects);

        writeAutomation (*track, trackData.automation);

        if (trackData.audio)
            track->setAttribute ("input", juce::String (trackData.inputLeft + 1)
                                              + (trackData.inputRight >= 0 ? "+" + juce::String (trackData.inputRight + 1) : juce::String()));

        track->setAttribute ("name", trackData.name);
        track->setAttribute ("colour", juce::String::toHexString ((int) trackData.colour));

        for (const auto& clipData : trackData.clips)
        {
            auto* clip = track->createNewChildElement ("Clip");
            clip->setAttribute ("name", clipData.name);
            clip->setAttribute ("start", clipData.start);
            clip->setAttribute ("length", clipData.length);
            clip->setAttribute ("loopLength", clipData.loopLength);
            clip->setAttribute ("offset", clipData.offset);

            if (clipData.colour != 0)
                clip->setAttribute ("colour", juce::String::toHexString ((int) clipData.colour));

            if (clipData.showInTracker)
                clip->setAttribute ("view", "tracker");

            if (! juce::exactlyEqual (clipData.gainDb, 0.0f))
                clip->setAttribute ("gain", clipData.gainDb);

            if (clipData.fadeIn > 0.0)
                clip->setAttribute ("fadeIn", clipData.fadeIn);

            if (clipData.fadeOut > 0.0)
                clip->setAttribute ("fadeOut", clipData.fadeOut);

            if (clipData.isAudio() && clipData.fileBpm > 0.0)
                clip->setAttribute ("fileBpm", clipData.fileBpm);

            if (clipData.isAudio() && ! clipData.followTempo)
                clip->setAttribute ("followTempo", false);

            if (clipData.isAudio() && clipData.stretchMode != 0)
                clip->setAttribute ("stretch", clipData.stretchMode);

            if (clipData.hasTakes())
            {
                juce::StringArray takes;

                for (const auto& take : clipData.takes)
                    takes.add (juce::String (take.offset, 6) + ":" + juce::String (take.length, 6));

                clip->setAttribute ("takes", takes.joinIntoString (" "));
                clip->setAttribute ("take", clipData.take);
            }

            if (! clipData.mutedColumns.empty())
                clip->setAttribute ("mutedColumns", writeColumns (clipData.mutedColumns));

            if (! clipData.soloColumns.empty())
                clip->setAttribute ("soloColumns", writeColumns (clipData.soloColumns));

            if (clipData.isAudio())
                clip->setAttribute ("audio", folder != juce::File() && clipData.audioFile.isAChildOf (folder)
                                                 ? clipData.audioFile.getRelativePathFrom (folder).replaceCharacter ('\\', '/')
                                                 : clipData.audioFile.getFullPathName());
            else
                writeNotes (*clip, clipData.notes);
        }

        if (! trackData.audio)
        {
            auto* instrument = track->createNewChildElement ("Instrument");
            instrument->setAttribute ("type", trackData.instrumentState != nullptr ? trackData.instrumentState->getTagName() : juce::String ("SolSynth1"));

            if (trackData.instrumentState != nullptr)
                instrument->addChildElement (new juce::XmlElement (*trackData.instrumentState));

            if (! trackData.instrumentChosen)
                instrument->setAttribute ("chosen", 0); // una traccia nuova senza strumento: resta così

            if (! trackData.steps.isDefault())
                track->addChildElement (Steps::toXml (trackData.steps).release());
        }

        writeChannel (*track, trackData.channel);
    }

    if (! project.groups.empty())
    {
        auto* groups = root->createNewChildElement ("Groups");

        for (const auto& groupData : project.groups)
        {
            auto* element = groups->createNewChildElement ("Group");
            element->setAttribute ("name", groupData.name);
            element->setAttribute ("colour", juce::String::toHexString ((int) groupData.colour));
            element->setAttribute ("open", groupData.open);
            writeChannel (*element, groupData.channel);
            writeEffects (*element, groupData.effects);
            writeAutomation (*element, groupData.automation);
        }
    }

    auto* returns = root->createNewChildElement ("Returns");

    for (const auto& returnData : project.returns)
    {
        auto* element = returns->createNewChildElement ("Return");
        element->setAttribute ("name", returnData.name);
        writeChannel (*element, returnData.channel);
        writeEffects (*element, returnData.effects);
        writeAutomation (*element, returnData.automation);
    }

    {
        auto* master = root->createNewChildElement ("Master");
        master->setAttribute ("volume", project.masterVolumeDb);
        writeEffects (*master, project.masterEffects);
        writeEffects (*master, project.masterPlugins, "Plugin");
        writeAutomation (*master, project.masterAutomation);
    }

    if (project.referenceFile != juce::File())
    {
        auto* reference = root->createNewChildElement ("Reference");
        reference->setAttribute ("file", project.referenceFile.getFullPathName());
        reference->setAttribute ("start", project.referenceStartSeconds);
    }

    // La struttura: si scrive solo se è stata aperta o ha delle parti
    if (! project.picture.isEmpty() || project.picture.timecodeRuler)
        root->addChildElement (Video::toXml (project.picture, folder).release());

    if (const auto& structure = project.structure; structure.visible || structure.styleChosen || ! structure.sections.empty())
    {
        auto* element = root->createNewChildElement ("Structure");
        element->setAttribute ("visible", structure.visible);
        element->setAttribute ("style", structure.styleChosen ? SongStructure::styleName (structure.style) : juce::String());

        for (const auto& section : structure.sections)
        {
            auto* part = element->createNewChildElement ("Part");
            part->setAttribute ("start", section.startBar);
            part->setAttribute ("bars", section.bars);
            part->setAttribute ("kind", section.kind);

            if (section.name.isNotEmpty())
                part->setAttribute ("name", section.name);

            if (section.colour != 0)
                part->setAttribute ("colour", juce::String::toHexString ((int) section.colour));

            if (section.notes.isNotEmpty())
                part->setAttribute ("notes", section.notes);
        }
    }

    if (project.solArtist.isNotEmpty() || project.solConversation.isNotEmpty() || project.solSpentDollars > 0.0)
    {
        auto* sol = root->createNewChildElement ("Sol");
        sol->setAttribute ("artist", project.solArtist);
        sol->setAttribute ("spent", project.solSpentDollars);

        if (project.solConversation.isNotEmpty())
            sol->createNewChildElement ("Conversation")->addTextElement (project.solConversation);
    }

    return root;
}

std::optional<ProjectData> fromXml (const juce::XmlElement& xml, const juce::File& folder)
{
    if (! xml.hasTagName ("SolDawProject"))
        return std::nullopt;

    const auto version = xml.getIntAttribute ("version", 0);

    if (version < 1 || version > currentVersion)
        return std::nullopt;

    ProjectData project;

    if (auto* transport = xml.getChildByName ("Transport"))
    {
        project.bpm = juce::jlimit (20.0, 300.0, transport->getDoubleAttribute ("bpm", 120.0));
        project.loopEnabled = transport->getBoolAttribute ("loop", true);
        project.loopLengthBeats = juce::jlimit (1.0, 256.0, transport->getDoubleAttribute ("loopBeats", 16.0));
        project.loopStartBeats = std::max (0.0, transport->getDoubleAttribute ("loopStart", 0.0));
        project.metronomeEnabled = transport->getBoolAttribute ("metronome", true);
        project.tempoLaneVisible = transport->getBoolAttribute ("tempoLane", false);
        project.tempoLaneHeight = juce::jlimit (48, 240, transport->getIntAttribute ("tempoLaneHeight", ProjectData().tempoLaneHeight));

        for (auto* point : transport->getChildWithTagNameIterator ("TempoChange"))
            project.tempoChanges.push_back ({ std::max (0.0, point->getDoubleAttribute ("beat")),
                                              juce::jlimit (TempoMap::minimumBpm, TempoMap::maximumBpm, point->getDoubleAttribute ("bpm", project.bpm)),
                                              point->getBoolAttribute ("ramp", false) });
    }

    if (version == 1)
    {
        project.tracks.push_back (readVersion1 (xml));
    }
    else
    {
        for (auto* element : xml.getChildWithTagNameIterator ("Track"))
            project.tracks.push_back (readTrack (*element, folder));

        project.selectedTrack = juce::jlimit (0, std::max (0, (int) project.tracks.size() - 1),
                                              xml.getIntAttribute ("selectedTrack", 0));
        project.armedTrack = juce::jlimit (-1, (int) project.tracks.size() - 1, xml.getIntAttribute ("armedTrack", 0));
        project.effectTracksByPosition = xml.getStringAttribute ("effectTracks") == "position";

        if (auto* master = xml.getChildByName ("Master"))
        {
            project.masterVolumeDb = juce::jlimit (-60.0f, 6.0f, (float) master->getDoubleAttribute ("volume", 0.0));
            project.masterEffects = readEffects (*master);
            project.masterPlugins = readEffects (*master, "Plugin");
            project.masterAutomation = readAutomation (*master);
        }

        if (auto* reference = xml.getChildByName ("Reference"); reference != nullptr && juce::File::isAbsolutePath (reference->getStringAttribute ("file")))
        {
            project.referenceFile = juce::File (reference->getStringAttribute ("file"));
            project.referenceStartSeconds = juce::jmax (0.0, reference->getDoubleAttribute ("start", 0.0));
        }

        if (auto* sol = xml.getChildByName ("Sol"))
        {
            project.solArtist = sol->getStringAttribute ("artist").substring (0, 100);
            project.solSpentDollars = juce::jmax (0.0, sol->getDoubleAttribute ("spent", 0.0));

            if (auto* conversation = sol->getChildByName ("Conversation"))
                project.solConversation = conversation->getAllSubText();
        }

        if (auto* element = xml.getChildByName ("Picture"))
            project.picture = Video::fromXml (*element, folder);

        if (auto* element = xml.getChildByName ("Structure"))
        {
            auto& structure = project.structure;
            structure.visible = element->getBoolAttribute ("visible", false);
            const auto style = element->getStringAttribute ("style");

            for (int i = 0; i < SongStructure::numStyles; ++i)
                if (style == SongStructure::styleName ((SongStructure::Style) i))
                {
                    structure.style = (SongStructure::Style) i;
                    structure.styleChosen = true;
                }

            // Le parti in ordine, mai una sopra l'altra (una che si sovrappone si accorcia, o si salta)
            for (auto* part : element->getChildWithTagNameIterator ("Part"))
            {
                SongStructure::Section section;
                section.startBar = std::max (0, part->getIntAttribute ("start"));
                section.bars = juce::jlimit (1, 10000, part->getIntAttribute ("bars", 8));
                section.kind = part->getStringAttribute ("kind").substring (0, 40);
                section.name = part->getStringAttribute ("name").substring (0, 60);
                section.colour = (juce::uint32) part->getStringAttribute ("colour").getHexValue32();
                section.notes = part->getStringAttribute ("notes").substring (0, 5000);

                if (section.kind.isNotEmpty())
                    structure.sections.push_back (section);
            }

            std::sort (structure.sections.begin(), structure.sections.end(), [] (const auto& a, const auto& b) { return a.startBar < b.startBar; });

            for (size_t i = 1; i < structure.sections.size();)
            {
                auto& previous = structure.sections[i - 1];

                if (structure.sections[i].startBar < previous.endBar())
                    previous.bars = structure.sections[i].startBar - previous.startBar;

                if (previous.bars < 1)
                    structure.sections.erase (structure.sections.begin() + (std::ptrdiff_t) i - 1);
                else
                    ++i;
            }
        }

        if (auto* groups = xml.getChildByName ("Groups"))
            for (auto* element : groups->getChildWithTagNameIterator ("Group"))
                project.groups.push_back ({ element->getStringAttribute ("name").substring (0, 100),
                                            (juce::uint32) element->getStringAttribute ("colour").getHexValue32(),
                                            element->getBoolAttribute ("open", true), readChannel (element->getChildByName ("Channel")),
                                            readEffects (*element), readAutomation (*element) });

        // Un numero di gruppo che non c'è: la traccia va dritta al Master
        for (auto& track : project.tracks)
            if (! juce::isPositiveAndBelow (track.group, (int) project.groups.size()))
                track.group = -1;

        // Senza <Returns> (file di prima dei ritorni): A e B, come in un brano nuovo
        if (auto* returns = xml.getChildByName ("Returns"))
        {
            project.returns.clear();

            for (auto* element : returns->getChildWithTagNameIterator ("Return"))
                if (project.returns.size() < 4)
                    project.returns.push_back ({ element->getStringAttribute ("name").substring (0, 100),
                                                 readChannel (element->getChildByName ("Channel")), readEffects (*element), readAutomation (*element) });
        }
    }

    return project;
}

bool save (const juce::XmlElement& xml, const juce::File& file, bool keepBackup)
{
    if (! file.getParentDirectory().createDirectory().wasOk())
        return false;

    if (keepBackup && file.existsAsFile())
        file.copyFileTo (file.withFileExtension ("soldaw.bak"));

    juce::TemporaryFile temporary (file);

    if (! xml.writeTo (temporary.getFile()))
        return false;

    return temporary.overwriteTargetFileWithTemporary();
}

#if SOL_VR
namespace
{
    // Un brano fatto sul PC e copiato nel visore ricorda i campioni col percorso del PC (/home/franco/Musica/...): se
    // il file non c'è, si cerca nello stesso posto dentro la cartella Musica di qui (manda-al-quest li copia così)
    void findMovedFiles (juce::XmlElement& element)
    {
        const auto music = juce::File::getSpecialLocation (juce::File::userMusicDirectory);

        for (int i = 0; i < element.getNumAttributes(); ++i)
        {
            const auto value = element.getAttributeValue (i);

            if (! juce::File::isAbsolutePath (value) || juce::File (value).exists())
                continue;

            for (const auto* folderName : { "/Musica/", "/Music/" })
                if (const auto at = value.indexOf (folderName); at >= 0)
                {
                    const auto here = music.getChildFile (value.substring (at + (int) std::strlen (folderName)));

                    if (here.exists())
                        element.setAttribute (element.getAttributeName (i), here.getFullPathName());

                    break;
                }
        }

        for (auto* child : element.getChildIterator())
            findMovedFiles (*child);
    }
}
#endif

std::unique_ptr<juce::XmlElement> load (const juce::File& file)
{
    auto xml = juce::parseXML (file);

   #if SOL_VR
    if (xml != nullptr)
        findMovedFiles (*xml);
   #endif

    return xml;
}

}
