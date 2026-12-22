#include "SolBridge.h"
#include "Manual.h"
#include "ManualData.h"

namespace SolBridge
{
    namespace
    {
        constexpr int maxNotesPerClip = 400;   // oltre, Sol vede solo l'inizio (il testo resta corto)
        constexpr int maxNotesInSong = 2000;

        // 0.5 → "0.5", 2 → "2", 1.333333 → "1.333"
        juce::String number (double value, int decimals = 3)
        {
            auto text = juce::String (value, decimals);

            if (text.containsChar ('.'))
                text = text.trimCharactersAtEnd ("0").trimCharactersAtEnd (".");

            return text == "-0" ? juce::String ("0") : text;
        }

        // "1 bar", "4 bars"
        juce::String bars (double count)
        {
            return number (count) + (juce::approximatelyEqual (count, 1.0) ? " bar" : " bars");
        }

        // Un campo della proposta con il suo nome inglese, o quello italiano delle conversazioni di prima
        juce::var field (const juce::var& json, const char* english, const char* italian, const juce::var& otherwise = {})
        {
            return json.hasProperty (english) ? json.getProperty (english, otherwise) : json.getProperty (italian, otherwise);
        }

        // "120 BPM", o con la corsia TEMPO: "120 BPM at the start; bar 9 jumps to 128 BPM; bar 15 ramps to 100 BPM"
        juce::String tempoText (const TempoMap& tempo)
        {
            const auto& points = tempo.getPoints();
            auto text = number (points.front().bpm, 2) + " BPM";

            if (tempo.isConstant())
                return text;

            text << " at the start";

            for (size_t i = 1; i < points.size(); ++i)
                text << "; bar " << number (points[i].beat / Transport::beatsPerBar + 1.0, 2)
                     << (points[i].ramp ? " ramps (gradually, from bar " + number (points[i - 1].beat / Transport::beatsPerBar + 1.0, 2) + ") to "
                                        : juce::String (" jumps to "))
                     << number (points[i].bpm, 2) << " BPM";

            return text;
        }

        juce::String decibels (double value)
        {
            return value <= -59.9 ? juce::String ("-inf dB") : number (value, 1) + " dB";
        }

        juce::String panText (float pan)
        {
            if (std::abs (pan) < 0.005f)
                return "centre";

            return juce::String (juce::roundToInt (std::abs (pan) * 100.0f)) + "% " + (pan < 0.0f ? "left" : "right");
        }

        juce::String parameterText (juce::AudioProcessorValueTreeState& parameters, const char* id)
        {
            auto* parameter = parameters.getParameter (id);
            return parameter != nullptr ? parameter->getCurrentValueAsText() + parameter->getLabel() : juce::String();
        }

        juce::String instrumentText (AudioEngine::Track& track)
        {
            if (track.isAudio)
                return "audio track (plays audio files, no instrument: you don't hear the sound, you only see the clips)";

            switch (track.getInstrumentKind())
            {
                case AudioEngine::InstrumentKind::synth:
                {
                    auto& p = track.synth.parameters;
                    return "Sol Synth 1 (16-voice synth: OSC 1 " + parameterText (p, "waveform") + ", unison " + parameterText (p, "unison")
                         + ", OSC 2 level " + parameterText (p, "osc2Level") + ", sub " + parameterText (p, "sub")
                         + ", filter " + parameterText (p, "filterType") + " at " + parameterText (p, "cutoff")
                         + ", attack " + parameterText (p, "attack") + ", decay " + parameterText (p, "decay")
                         + ", sustain " + parameterText (p, "sustain") + ", release " + parameterText (p, "release")
                         + ", voices " + parameterText (p, "voiceMode") + ")";
                }

                case AudioEngine::InstrumentKind::sampler:
                {
                    auto& p = track.sampler.parameters;
                    const auto file = track.sampler.getSampleFile();
                    return "Sol Sampler (sample \"" + (file == juce::File() ? juce::String ("none") : file.getFileName())
                         + "\", mode " + parameterText (p, "mode") + ", root note " + noteName ((int) p.getRawParameterValue ("root")->load()) + ")";
                }

                case AudioEngine::InstrumentKind::drum:
                    return "Sol Drum (16-pad drum machine, kit \"" + track.drum.getKitName() + "\")";

                case AudioEngine::InstrumentKind::plugin:
                    return track.pluginInstrument.getName() + " (a plugin by " + track.pluginInstrument.getDescription().manufacturerName
                         + (track.pluginInstrument.isMissing() ? juce::String (", missing on this computer: silent)") : juce::String (")"));

                case AudioEngine::InstrumentKind::pad:
                {
                    auto& p = track.pad.parameters;
                    return "Sol Pad (pad synth, sound \"" + track.pad.getSoundName() + "\": layer A table " + parameterText (p, "aTable")
                         + ", filter " + parameterText (p, "filterType") + " at " + parameterText (p, "cutoff")
                         + ", attack " + parameterText (p, "attack") + ", release " + parameterText (p, "release")
                         + ", chord " + parameterText (p, "chord") + ")";
                }
            }

            return {};
        }

        bool isDrum (AudioEngine::Track& track) { return ! track.isAudio && track.getInstrumentKind() == AudioEngine::InstrumentKind::drum; }

        void describeListening (juce::String& text, const Listening& listening)
        {
            if (listening.referenceName.isEmpty())
            {
                text << "Reference track: none.\n";
            }
            else
            {
                text << "Reference track (a song Francesco uses as a yardstick): \"" << listening.referenceName << "\"\n";

                if (const auto& measures = listening.reference; measures.has_value())
                {
                    text << "  estimated tempo: " << (measures->bpm.has_value() ? "~" + number (*measures->bpm, 1) + " BPM" : juce::String ("unclear"))
                         << "; estimated key: "
                         << (measures->key.has_value() ? Analysis::keyName (*measures->key) + (measures->key->confidence < 0.03 ? " (uncertain)" : "")
                                                       : juce::String ("unclear"))
                         << "\n";

                    if (measures->balance.valid)
                    {
                        text << "  stereo: " << Analysis::widthName (measures->balance.width) << " (" << number (measures->balance.width, 2) << ")";

                        if (listening.referenceLufs.has_value())
                            text << "; loudness " << number (*listening.referenceLufs, 1) << " LUFS; dynamics: "
                                 << Analysis::dynamicsName (measures->balance.peakDb - *listening.referenceLufs);

                        text << "\n  energy per band (dB relative to the total): ";

                        for (int band = 0; band < Analysis::numBands; ++band)
                            text << (band > 0 ? ", " : "") << Analysis::bandNames[(size_t) band] << " " << number (measures->balance.bandsDb[(size_t) band], 1);

                        text << "\n";
                    }
                }
                else
                {
                    text << "  (the measurements are not ready yet)\n";
                }
            }

            if (listening.mix.valid)
            {
                text << "Francesco's song, measured while it played (last 30 seconds): stereo " << Analysis::widthName (listening.mix.width)
                     << " (" << number (listening.mix.width, 2) << ")";

                if (listening.mixLufs.has_value())
                    text << "; loudness " << number (*listening.mixLufs, 1) << " LUFS; dynamics: "
                         << Analysis::dynamicsName (listening.mix.peakDb - *listening.mixLufs);

                text << "\n  energy per band (dB relative to the total): ";

                for (int band = 0; band < Analysis::numBands; ++band)
                    text << (band > 0 ? ", " : "") << Analysis::bandNames[(size_t) band] << " " << number (listening.mix.bandsDb[(size_t) band], 1);

                text << "\n  (bands: Sub below 60 Hz, Lows 60-250, Mids 250-2000, Presence 2000-6000, Air above 6000)\n";
            }
            else
            {
                text << "Francesco's song hasn't played yet: no measurements of its sound.\n";
            }
        }
    }

    juce::String noteName (int pitch)
    {
        static const std::array<const char*, 12> names { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        pitch = juce::jlimit (0, 127, pitch);
        return juce::String (names[(size_t) (pitch % 12)]) + juce::String (pitch / 12 - 1);
    }

    std::optional<int> pitchOf (const juce::String& rawName)
    {
        const auto name = rawName.trim();

        if (name.isEmpty())
            return std::nullopt;

        if (name.containsOnly ("0123456789"))
        {
            const auto value = name.getIntValue();
            return juce::isPositiveAndBelow (value, 128) ? std::optional<int> (value) : std::nullopt;
        }

        static const std::array<int, 7> semitones { 9, 11, 0, 2, 4, 5, 7 }; // A B C D E F G
        const auto letter = juce::CharacterFunctions::toUpperCase (name[0]);

        if (letter < 'A' || letter > 'G')
            return std::nullopt;

        auto semitone = semitones[(size_t) (letter - 'A')];
        auto rest = name.substring (1);

        if (rest.startsWithChar ('#'))      { ++semitone; rest = rest.substring (1); }
        else if (rest.startsWithChar ('b')) { --semitone; rest = rest.substring (1); }

        if (rest.isEmpty() || ! rest.containsOnly ("-0123456789") || rest.lastIndexOfChar ('-') > 0)
            return std::nullopt;

        const auto pitch = (rest.getIntValue() + 1) * 12 + semitone;
        return juce::isPositiveAndBelow (pitch, 128) ? std::optional<int> (pitch) : std::nullopt;
    }

    juce::String describe (AudioEngine& engine, const Context& context)
    {
        juce::String text;
        const auto bar = (double) Transport::beatsPerBar;

        text << "FRANCO'S SONG, IN SOL DAW\n"
             << "How to read it: notes have their name with the octave (C4 = middle C = MIDI 60, C#4 = 61). "
             << "The song is in 4/4; times are in beats (quarter notes): bar 1 goes from beat 0 to 4, "
             << "bar 2 from 4 to 8. Each note is \"start length note velocity\", "
             << "with the start counted from the start of its clip's loop; velocity goes from 1 to 127.\n\n";

        text << "Tempo: " << tempoText (*engine.transport.getTempoMap()) << ". Loop: "
             << (engine.transport.isLooping() ? "on, from bar " + number (engine.transport.getLoopStart() / bar + 1.0) + ", "
                                                    + bars (engine.transport.getLoopLengthBeats() / bar) + " long"
                                             : juce::String ("off"))
             << ".\n";

        text << (context.artist.trim().isNotEmpty() ? "Reference artist chosen by Francesco: " + context.artist.trim() + ".\n"
                                                    : juce::String ("Francesco hasn't named a reference artist.\n"));

        // La tonalità delle note scritte (la batteria non conta)
        std::vector<const NoteList*> tonalNotes;

        for (int i = 0; i < engine.getNumTracks(); ++i)
            if (! isDrum (engine.getTrack (i)))
                for (const auto& clip : engine.getTrack (i).midi.getClips())
                    tonalNotes.push_back (&clip.notes);

        const auto key = Analysis::keyOfNotes (tonalNotes);
        text << "Key of the written notes (estimate): "
             << (key.has_value() ? Analysis::keyName (*key) : juce::String ("no notes to tell from")) << ".\n";

        describeListening (text, context.listening);

        // La struttura (Intro, Verse, Drop...): quando Francesco dice "il bridge" o "il secondo drop", è qui
        text << "\nSONG STRUCTURE\n" << SongStructure::describe (engine.structure);

        // Il video su cui Francesco compone: dove comincia e dove sono i tagli di scena, in battute (per i colpi a tempo)
        if (const auto& picture = engine.picture; ! picture.isEmpty())
        {
            const auto barOf = [&] (double songSeconds)
            {
                return juce::String (engine.transport.beatAt (songSeconds) / Transport::beatsPerBar + 1.0, 2);
            };

            text << "\nPICTURE (the video Francesco is scoring): \"" << picture.file.getFileName() << "\", "
                 << Video::timecode (picture.info.durationSeconds, picture.info.fps) << " long, " << juce::String (picture.info.fps, 3)
                 << " fps, starts at bar " << barOf (picture.startSeconds) << " and ends at bar " << barOf (picture.endSeconds()) << "\n";

            // Il montaggio di Francesco: i pezzi, dove stanno nel brano, le dissolvenze
            if (picture.isEdited())
            {
                text << "  edited by Francesco into " << (int) picture.pieces.size() << " pieces (video time -> song bars):\n";

                for (size_t i = 0; i < picture.pieces.size(); ++i)
                {
                    const auto& piece = picture.pieces[i];
                    text << "    piece " << (int) i + 1 << ": " << Video::timecode (piece.in, picture.info.fps) << "-" << Video::timecode (piece.out, picture.info.fps)
                         << " at bars " << barOf (piece.at) << "-" << barOf (piece.end());

                    if (! piece.isNormalSpeed())
                        text << ", speed " << juce::roundToInt (piece.speed * 100.0) << "% (" << (piece.speed < 1.0 ? "slow motion" : "faster") << ")";

                    if (! piece.guideAudio)
                        text << ", guide audio silent";

                    if (const auto fadeIn = picture.effectiveFadeIn (picture.pieces, i); fadeIn > 0.0)
                        text << ", " << juce::String (fadeIn, 2) << " s " << (fadeIn > piece.fadeIn + 1.0e-6 ? "dissolve in" : "fade in");

                    if (piece.fadeOut > 0.0)
                        text << ", " << juce::String (piece.fadeOut, 2) << " s fade out";

                    text << "\n";
                }
            }

            if (picture.cuts.empty())
            {
                text << "  no scene cuts found\n";
            }
            else
            {
                text << "  scene cuts (video timecode = song bar):";

                for (auto cut : picture.cuts)
                    text << " " << Video::timecode (cut, picture.info.fps) << " = bar " << barOf (picture.startSeconds + cut) << ";";

                text << "\n";
            }
        }

        text << "\nTRACKS (" << engine.getNumTracks() << ")\n";
        auto notesShown = 0;

        for (int i = 0; i < engine.getNumTracks(); ++i)
        {
            auto& track = engine.getTrack (i);
            const auto id = track.midi.getId();

            text << "\nTrack " << (i + 1) << ": \"" << track.midi.name << "\" - " << instrumentText (track);

            if (id == engine.getSelectedTrackId())
                text << " [selected by Francesco]";

            if (id == engine.getArmedTrackId())
                text << " [armed: the MIDI keyboard plays here]";

            text << "\n  mixer: volume " << decibels (track.channel.getVolumeDb()) << ", pan " << panText (track.channel.getPan())
                 << (track.channel.isMuted() ? ", MUTED" : "") << (track.channel.isSoloed() ? ", SOLOED" : "") << "\n";

            if (isDrum (track))
            {
                text << "  pads (note = sound): ";

                for (int pad = 0; pad < DrumKit::numPads; ++pad)
                    text << (pad > 0 ? ", " : "") << noteName (DrumKit::firstNote + pad) << " = " << track.drum.getPadName (pad);

                text << "\n";
            }

            // Sol Sequencer: i quadratini accesi del pattern che suona (step da 1, nota, velocity, Chance sotto il 100%)
            if (const auto& steps = track.steps.getState(); ! track.isAudio && ! steps.isEmpty())
            {
                const auto& pattern = steps.current();
                text << "  Sol Sequencer (step sequencer, plays this track's instrument with the clips, looping from bar 1): "
                     << (steps.on ? "ON" : "off") << ", pattern " << juce::String::charToString ((juce::juce_wchar) ('A' + steps.pattern))
                     << " of 8, " << pattern.steps << " steps of " << Steps::nameOf (steps.rate) << ", swing "
                     << juce::roundToInt (steps.swing * 100.0f) << "%, scale " << Steps::rootName (steps.root) << " "
                     << Steps::scaleName (steps.scale).toLowerCase() << ", voice " << Steps::voiceName (steps.voice)
                     << (steps.voice == Steps::Voice::chord ? " (" + Steps::chordName (steps.chord).toLowerCase() + ")" : juce::String());

                if (! steps.chain.empty())
                {
                    text << ", chain";

                    for (auto index : steps.chain)
                        text << " " << juce::String::charToString ((juce::juce_wchar) ('A' + index));
                }

                if (! steps.alsoPlays.empty())
                {
                    juce::StringArray names;

                    for (auto targetId : steps.alsoPlays)
                        if (const auto* target = std::as_const (engine).findTrack (targetId))
                            names.add ("\"" + target->midi.name + "\"");

                    if (! names.isEmpty())
                        text << ", the same notes also play on " << names.joinIntoString (", ");
                }

                if (const auto& e = steps.evolution; e.on)
                {
                    juce::StringArray kinds;

                    if (e.notes && ! track.steps.isDrumKit()) kinds.add ("notes");
                    if (e.velocity)                           kinds.add ("velocity");
                    if (e.rhythm)                             kinds.add ("rhythm");
                    if (e.repeats)                            kinds.add ("repeats");

                    text << ", EVOLUTION on (every " << e.everyBars << " bars the pattern changes a little: " << kinds.joinIntoString ("/")
                         << ", amount " << juce::roundToInt (e.amount * 100.0f) << "%, identity " << juce::roundToInt (e.identity * 100.0f)
                         << "%, back to the original after " << e.generations << " generations; pinned steps never change)";
                }

                text << "\n    lit steps (step:note:velocity[:chance][:xrepeats][:nudge][:pinned]):";

                for (const auto& hit : pattern.hits)
                    if (hit.step < pattern.steps)
                        text << " " << (hit.step + 1) << ":" << noteName (hit.pitch) << ":" << hit.velocity
                             << (hit.chance < 1.0f ? ":" + juce::String (juce::roundToInt (hit.chance * 100.0f)) + "%" : juce::String())
                             << (hit.repeats > 1 ? ":x" + juce::String (hit.repeats) : juce::String())
                             << (juce::exactlyEqual (hit.nudge, 0.0f) ? juce::String()
                                                                      : ":" + juce::String (hit.nudge > 0.0f ? "+" : "") + juce::String (juce::roundToInt (hit.nudge * 100.0f)) + "%")
                             << (hit.pinned ? ":pinned" : "");

                text << "\n";
            }

            auto clips = track.midi.getClips();
            std::sort (clips.begin(), clips.end(), [] (const Clip& a, const Clip& b) { return a.start < b.start; });

            if (clips.empty())
                text << "  no clips\n";

            for (const auto& clip : clips)
            {
                text << "  clip " << (clip.name.isNotEmpty() ? "\"" + clip.name + "\"" : juce::String ("without a name"))
                     << ": from bar " << number (clip.start / bar + 1.0) << ", " << bars (clip.length / bar) << " long";

                if (clip.loopLength < clip.length - 1.0e-6)
                    text << "; its content is a loop of " << number (clip.loopLength) << " beats that repeats";

                if (clip.offset > 1.0e-6)
                    text << ", starting from beat " << number (clip.offset) << " of the loop";

                if (clip.id == context.openClipId)
                    text << " [open now in the bottom panel]";

                text << "\n";

                if (clip.isAudio())
                {
                    text << "    audio file \"" << clip.audioFile.getFileName() << "\"" << (clip.audio == nullptr ? " (missing: the clip is silent)" : "") << "\n";
                    continue;
                }

                auto notes = clip.notes;
                std::sort (notes.begin(), notes.end(), [] (const MidiNote& a, const MidiNote& b)
                           { return a.start < b.start || (juce::exactlyEqual (a.start, b.start) && a.pitch < b.pitch); });

                if (notes.empty())
                    text << "    (empty)\n";

                auto shownHere = 0;

                for (const auto& note : notes)
                {
                    if (shownHere >= maxNotesPerClip || notesShown >= maxNotesInSong)
                    {
                        text << "    (and " << (int) notes.size() - shownHere << " more notes not shown)\n";
                        break;
                    }

                    text << "    " << number (note.start) << " " << number (note.length) << " " << noteName (note.pitch) << " " << note.velocity << "\n";
                    ++shownHere;
                    ++notesShown;
                }
            }
        }

        text << "\nMaster: volume " << decibels (engine.master.getVolumeDb()) << ".\n";
        return text;
    }

    std::optional<Proposal> parseProposal (const juce::var& json, juce::String& error)
    {
        if (! json.isObject())
        {
            error = "the proposal doesn't have the right shape";
            return std::nullopt;
        }

        Proposal proposal;
        proposal.title = field (json, "title", "titolo", "AI proposal").toString().trim().substring (0, 60);

        if (proposal.title.isEmpty())
            proposal.title = "AI proposal";

        const auto instrument = field (json, "instrument", "strumento", "synth").toString().trim().toLowerCase();

        if (instrument.contains ("drum") || instrument.contains ("batteria"))
            proposal.instrument = AudioEngine::InstrumentKind::drum;
        else if (instrument.contains ("sampler"))
            proposal.instrument = AudioEngine::InstrumentKind::sampler;

        proposal.startBar = std::max (1, (int) field (json, "start_bar", "battuta_inizio", 1));
        proposal.bars = (int) field (json, "bars", "battute", 4);

        if (proposal.bars < 1 || proposal.bars > maxBars)
        {
            error = "the proposal must be from 1 to " + juce::String (maxBars) + " bars long";
            return std::nullopt;
        }

        const auto* notes = field (json, "notes", "note").getArray();

        if (notes == nullptr || notes->isEmpty())
        {
            error = "the proposal has no notes";
            return std::nullopt;
        }

        if (notes->size() > maxNotes)
        {
            error = "the proposal has too many notes (at most " + juce::String (maxNotes) + ")";
            return std::nullopt;
        }

        const auto length = proposal.lengthBeats();

        for (const auto& item : *notes)
        {
            const auto pitch = pitchOf (field (item, "pitch", "nota").toString());

            if (! pitch.has_value())
            {
                error = "a note has a name I don't understand: \"" + field (item, "pitch", "nota").toString() + "\"";
                return std::nullopt;
            }

            const auto start = (double) field (item, "start", "inizio", -1.0);

            if (start < 0.0 || start >= length)
                continue; // fuori dalla proposta: si lascia stare

            auto duration = (double) field (item, "length", "durata", 0.25);

            if (duration <= 0.0)
                duration = 0.25;

            MidiNote note;
            note.pitch = *pitch;
            note.start = start;
            note.length = std::min (duration, length - start);
            note.velocity = juce::jlimit (1, 127, (int) item.getProperty ("velocity", 100));
            proposal.notes.push_back (note);
        }

        if (proposal.notes.empty())
        {
            error = "no note falls inside the bars of the proposal";
            return std::nullopt;
        }

        return proposal;
    }

    juce::var proposalSchema()
    {
        return juce::JSON::parse (R"json({
            "type": "object",
            "properties": {
                "title": { "type": "string", "description": "A short name for the proposal (it becomes the track name)" },
                "instrument": { "type": "string", "enum": ["synth", "sampler", "drum"],
                                "description": "The new track's instrument: synth (Sol Synth 1), sampler (Sol Sampler), drum (Sol Drum, pads from C2 to D#3)" },
                "start_bar": { "type": "integer", "minimum": 1, "description": "The song bar where the proposal starts" },
                "bars": { "type": "integer", "minimum": 1, "maximum": 64, "description": "How many bars the proposal lasts" },
                "notes": {
                    "type": "array",
                    "items": {
                        "type": "object",
                        "properties": {
                            "pitch": { "type": "string", "description": "Name with octave, C4 = middle C (MIDI 60)" },
                            "start": { "type": "number", "description": "In beats (quarter notes) from the start of the proposal" },
                            "length": { "type": "number", "description": "In beats (quarter notes)" },
                            "velocity": { "type": "integer", "minimum": 1, "maximum": 127 }
                        },
                        "required": ["pitch", "start", "length"]
                    }
                }
            },
            "required": ["title", "instrument", "bars", "notes"]
        })json");
    }

    Clip clipOf (const Proposal& proposal)
    {
        Clip clip;
        clip.id = newClipId();
        clip.name = proposal.title;
        clip.start = proposal.startBeat();
        clip.length = proposal.lengthBeats();
        clip.loopLength = clip.length;
        clip.notes = proposal.notes;
        return clip;
    }

    juce::String character()
    {
        for (int i = 0; i < ManualData::namedResourceListSize; ++i)
        {
            if (juce::String (ManualData::getNamedResourceOriginalFilename (ManualData::namedResourceList[i])) == "character.txt")
            {
                auto size = 0;
                const auto* data = ManualData::getNamedResource (ManualData::namedResourceList[i], size);
                return juce::String::fromUTF8 (data, size);
            }
        }

        return "You are the music teacher inside Sol DAW. Reply in the language Francesco writes in, in simple words.";
    }

    juce::String manualText()
    {
        juce::String text ("THE SOL DAW MANUAL (the one Francesco reads with F1)\n");

        for (const auto& chapter : Manual::chapters())
            if (chapter.written)
                text << "\n=== " << chapter.title << (chapter.place.isNotEmpty() ? " (" + chapter.place + ")" : juce::String()) << " ===\n"
                     << Manual::plainText (chapter).fromFirstOccurrenceOf ("\n", false, false);

        return text;
    }

    juce::String shortManualText()
    {
        juce::String text ("THE SOL DAW MANUAL, SHORT VERSION. You are a small model running on Francesco's computer, so you don't have the "
                           "full manual, only the list of its chapters. When he asks how to do something in Sol DAW, give him the idea in a "
                           "few words and tell him which chapter to read (Help, Manual, or F1). Don't invent buttons or menus.\n\nChapters:\n");

        for (const auto& chapter : Manual::chapters())
            if (chapter.written)
                text << "- " << chapter.title << (chapter.place.isNotEmpty() ? " (" + chapter.place + ")" : juce::String()) << "\n";

        return text;
    }

    juce::var proposalTool()
    {
        auto tool = juce::var (new juce::DynamicObject());
        auto* fields = tool.getDynamicObject();
        fields->setProperty ("name", proposalToolName);
        fields->setProperty ("description",
            "Propose to Francesco some notes to listen to for a new track: a bassline, a melody, a chord "
            "progression or a beat for Sol Drum. Sol DAW shows him the proposal with Listen, Accept, Redo and Reject, and "
            "puts it into the song only if he accepts. Use it when Francesco asks you for notes to play; one proposal per "
            "answer. First write one or two sentences about what you propose and with what idea. For Sol Drum the notes are the pads "
            "(C2 kick, D2 snare, F#2 closed hi-hat, A#2 open hi-hat: see the list of pads in the song).");
        fields->setProperty ("input_schema", proposalSchema());
        fields->setProperty ("eager_input_streaming", true);
        return tool;
    }

    std::unique_ptr<juce::XmlElement> soundFor (AudioEngine& engine, AudioEngine::InstrumentKind kind)
    {
        if (auto* selected = engine.findTrack (engine.getSelectedTrackId()); selected != nullptr && selected->plays (kind))
            return selected->instrumentState();

        for (int i = 0; i < engine.getNumTracks(); ++i)
            if (engine.getTrack (i).plays (kind))
                return engine.getTrack (i).instrumentState();

        return nullptr;
    }

    juce::String instrumentName (AudioEngine::InstrumentKind kind)
    {
        return kind == AudioEngine::InstrumentKind::drum ? "Sol Drum" : kind == AudioEngine::InstrumentKind::sampler ? "Sol Sampler"
             : kind == AudioEngine::InstrumentKind::pad ? "Sol Pad" : kind == AudioEngine::InstrumentKind::plugin ? "a plugin synth" : "Sol Synth";
    }
}
