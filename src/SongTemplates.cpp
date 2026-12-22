#include "SongTemplates.h"
#include "StepSequencer.h"
#include "drum/DrumKit.h"
#include "drum/DrumSounds.h"
#include "drum/SolDrumProcessor.h"
#include "effects/ChorusProcessor.h"
#include "effects/DelayProcessor.h"
#include "effects/DrumBusProcessor.h"
#include "effects/Effects.h"
#include "effects/LimiterProcessor.h"
#include "effects/LofiProcessor.h"
#include "effects/ReverbProcessor.h"
#include "effects/SaturationProcessor.h"
#include "synth/SolSynthProcessor.h"
#include "synth/SynthDesign.h"

#include <variant>

namespace SongTemplates
{
    namespace
    {
        using Steps::DrumStyle;
        using Steps::Line;

        // Un effetto su un punto di partenza del suo pannello (lo stesso che sceglieresti col tasto destro)
        struct Fx
        {
            juce::String type, point;
        };

        // Una traccia: il suono (un kit di Sol Drum o un suono di fabbrica di Sol Synth), il pattern, il mix
        struct Part
        {
            juce::String name;
            juce::String sound;                   // "kit:909 Techno" oppure il nome di un suono di Sol Synth
            std::variant<DrumStyle, Line> groove; // lo stile di Generate
            int steps = 64;                       // 16 = una battuta, 64 = quattro (gli accordi cambiano a ogni battuta)
            float volumeDb = 0.0f;
            float reverbDb = -60.0f, delayDb = -60.0f; // le mandate ai ritorni A e B
            std::vector<Fx> effects {};
            bool muted = false;                   // il lead: c'è, ma all'inizio tace
            bool evolves = false;                 // Evolution accesa: cambia un po' ogni 4 battute
        };

        struct Recipe
        {
            Genre genre;
            float swing = 0.5f;
            int root = 9, scale = Steps::minorScale;
            SongStructure::Style structureStyle = SongStructure::Style::electronic;
            juce::String structure;     // il modello della corsia STRUCTURE
            Fx reverb, delay;           // i ritorni A e B
            std::vector<Part> parts;
        };

        const std::vector<Recipe>& recipes()
        {
            using S = SongStructure::Style;
            const Fx hall { "reverb", "Big hall" }, plate { "reverb", "Vocal plate" }, room { "reverb", "Drum room" },
                     chamber { "reverb", "Warm chamber" }, dark { "reverb", "Dark 70s" }, space { "reverb", "Endless space" };
            const Fx pingPong { "delay", "Ping-pong 1/8" }, dub { "delay", "Dub" }, tape { "delay", "Tape echo" }, analog { "delay", "Analog 1/4" },
                     dotted { "delay", "Vocal 1/8 dotted" };

            static const std::vector<Recipe> list {
                { { "Synthwave", 100.0, "Neon nights: gated snare, octave bass, pulsing chords, the arpeggio" }, 0.5f, 9, Steps::minorScale,
                  S::electronic, "Synthwave", hall, pingPong, {
                    { "Drums", "kit:Synthwave 84", DrumStyle::synthwave, 32, 0.0f, -18.0f, -60.0f, { { "drumBus", "Vintage Tape" } } },
                    { "Bass", "Outrun Bass", Line::synthwaveBass, 64, -3.0f, -60.0f, -60.0f, { { "saturation", "Warm bass" } } },
                    { "Chords", "Neon Highway", Line::synthwaveChords, 64, -9.0f, -10.0f, -60.0f, { { "chorus", "Wide pad" } } },
                    { "Arp", "Arp Neon", Line::outrunArp, 64, -11.0f, -14.0f, -12.0f },
                    { "Lead", "Laser Lead", Line::melody, 32, -8.0f, -10.0f, -12.0f, {}, true } } },

                { { "Outrun", 118.0, "Driving at night: four on the floor, sixteenth bass, wide strings" }, 0.5f, 4, Steps::minorScale,
                  S::electronic, "Synthwave", hall, pingPong, {
                    { "Drums", "kit:Synthwave 84", DrumStyle::outrun, 32, 0.0f, -18.0f, -60.0f, { { "drumBus", "Electronic Punch" } } },
                    { "Bass", "Pulse Runner", Line::italoBass, 64, -4.0f, -60.0f, -60.0f },
                    { "Chords", "Sunset Strings", Line::synthwaveChords, 64, -10.0f, -10.0f, -60.0f, { { "chorus", "Wide pad" } } },
                    { "Arp", "Neon Pluck", Line::outrunArp, 64, -11.0f, -14.0f, -12.0f },
                    { "Lead", "Hollow Square", Line::melody, 32, -9.0f, -10.0f, -12.0f, {}, true } } },

                { { "Darksynth", 110.0, "Dark and heavy: broken kicks, a nasty riff, distorted drums" }, 0.5f, 2, Steps::minorScale,
                  S::electronic, "Synthwave", dark, tape, {
                    { "Drums", "kit:Synthwave 84", DrumStyle::darksynth, 32, 0.0f, -16.0f, -60.0f, { { "saturation", "Drum smash" } } },
                    { "Bass", "Electro Saw Bass", Line::darksynthRiff, 16, -4.0f, -60.0f, -60.0f, { { "saturation", "Crunchy synth" } } },
                    { "Chords", "Dark Drone", Line::synthwaveChords, 64, -12.0f, -10.0f, -60.0f },
                    { "Lead", "Sync Scream", Line::melody, 32, -10.0f, -12.0f, -14.0f, {}, true } } },

                { { "Techno", 130.0, "Straight kick, rolling bass, a stab and a hypnotic loop that evolve" }, 0.5f, 5, Steps::minorScale,
                  S::electronic, "Techno", room, dub, {
                    { "Drums", "kit:909 Techno", DrumStyle::techno, 16, 0.0f, -24.0f, -60.0f, { { "drumBus", "Tight Techno" } }, false, true },
                    { "Bass", "Rubber Bass", Line::rollingBass, 16, -4.0f, -60.0f, -60.0f },
                    { "Stab", "Electro Stab", Line::dubChord, 64, -12.0f, -14.0f, -10.0f },
                    { "Loop", "Minimal Tick", Line::hypnoticLoop, 16, -13.0f, -16.0f, -14.0f, {}, false, true } } },

                { { "Acid techno", 135.0, "The 303 squelch over a hard 909" }, 0.5f, 9, Steps::minorScale,
                  S::electronic, "Techno", room, pingPong, {
                    { "Drums", "kit:909 Techno", DrumStyle::acidTechno, 16, 0.0f, -24.0f, -60.0f, { { "drumBus", "Tight Techno" } } },
                    { "Acid", "Acid Line", Line::acid, 16, -6.0f, -60.0f, -16.0f, { { "saturation", "Crunchy synth" } }, false, true },
                    { "Stab", "Electro Stab", Line::minimalStab, 16, -12.0f, -14.0f, -12.0f },
                    { "Loop", "Minimal Tick", Line::hypnoticLoop, 16, -14.0f, -16.0f, -14.0f } } },

                { { "Industrial", 138.0, "Hammering, metallic, distorted" }, 0.5f, 1, Steps::minorScale,
                  S::electronic, "Techno", dark, tape, {
                    { "Drums", "kit:909 Techno", DrumStyle::industrial, 16, 0.0f, -18.0f, -60.0f, { { "saturation", "Destroy" } } },
                    { "Bass", "Drill Bass", Line::industrialOstinato, 16, -5.0f, -60.0f, -60.0f, { { "saturation", "Crunchy synth" } } },
                    { "Stab", "Stab Brass", Line::minimalStab, 16, -12.0f, -12.0f, -12.0f },
                    { "Texture", "Dark Drone", Line::hypnoticLoop, 16, -14.0f, -10.0f, -60.0f, { { "lofi", "Broken Digital" } } } } },

                { { "Minimal", 124.0, "Less is more: a sub, a blip, a loop and a lot of space" }, 0.53f, 0, Steps::minorScale,
                  S::electronic, "Techno", room, dub, {
                    { "Drums", "kit:909 Techno", DrumStyle::minimal, 16, 0.0f, -22.0f, -60.0f, { { "drumBus", "Gentle Polish" } }, false, true },
                    { "Bass", "Minimal Sub", Line::houseBass, 16, -4.0f, -60.0f, -60.0f },
                    { "Blip", "Minimal Blip", Line::minimalStab, 16, -11.0f, -16.0f, -10.0f, {}, false, true },
                    { "Loop", "Glass Pluck", Line::hypnoticLoop, 16, -13.0f, -14.0f, -12.0f } } },

                { { "House", 124.0, "Offbeat hats, piano chords on the upbeat, a bouncing bass" }, 0.54f, 0, Steps::minorScale,
                  S::electronic, "House", chamber, dotted, {
                    { "Drums", "kit:707 Punch", DrumStyle::house, 16, 0.0f, -22.0f, -60.0f, { { "drumBus", "Electronic Punch" } } },
                    { "Bass", "Rubber Bass", Line::houseBass, 64, -4.0f, -60.0f, -60.0f },
                    { "Piano", "FM Piano", Line::housePiano, 64, -8.0f, -12.0f, -16.0f, { { "chorus", "Subtle thick" } } },
                    { "Lead", "Digital Keys", Line::melody, 32, -10.0f, -12.0f, -12.0f, {}, true } } },

                { { "Deep house", 120.0, "Seventh and ninth chords, a soft sub, the shaker a bit late" }, 0.56f, 2, Steps::minorScale,
                  S::electronic, "House", chamber, dotted, {
                    { "Drums", "kit:707 Punch", DrumStyle::deepHouse, 16, 0.0f, -22.0f, -60.0f, { { "drumBus", "Soft Glue" } } },
                    { "Bass", "Minimal Sub", Line::houseBass, 64, -4.0f, -60.0f, -60.0f },
                    { "Chords", "Dream Keys", Line::deepHouseChords, 64, -9.0f, -10.0f, -14.0f, { { "chorus", "Subtle thick" } } },
                    { "Pad", "Cold Air", Line::dubChord, 64, -14.0f, -8.0f, -60.0f } } },

                { { "UK garage", 132.0, "The skipping 2-step, swung hats, chopped chords" }, 0.6f, 7, Steps::minorScale,
                  S::electronic, "House", plate, dotted, {
                    { "Drums", "kit:707 Punch", DrumStyle::ukGarage, 16, 0.0f, -22.0f, -60.0f, { { "drumBus", "Electronic Punch" } } },
                    { "Bass", "808 Glide", Line::electroBass, 64, -4.0f, -60.0f, -60.0f },
                    { "Chords", "Digital Keys", Line::deepHouseChords, 64, -9.0f, -12.0f, -16.0f },
                    { "Stab", "Electro Stab", Line::minimalStab, 16, -12.0f, -14.0f, -12.0f } } },

                { { "Drum and bass", 174.0, "Liquid: two-step breaks, a long dark bass, wide chords" }, 0.5f, 6, Steps::minorScale,
                  S::electronic, "Liquid DnB", hall, pingPong, {
                    { "Drums", "kit:Drum and bass", DrumStyle::liquidDnb, 16, 0.0f, -20.0f, -60.0f, { { "drumBus", "Liquid DnB" } }, false, true },
                    { "Bass", "Minimal Sub", Line::reeseBass, 64, -4.0f, -60.0f, -60.0f, { { "saturation", "Warm bass" } } },
                    { "Chords", "Glass Cathedral", Line::synthwaveChords, 64, -12.0f, -8.0f, -60.0f },
                    { "Lead", "Bell Tower", Line::melody, 32, -11.0f, -10.0f, -12.0f, {}, true } } },

                { { "Trance", 138.0, "Gated chords, a running arpeggio, the build to the drop" }, 0.5f, 9, Steps::minorScale,
                  S::electronic, "EDM", hall, pingPong, {
                    { "Drums", "kit:909 Techno", DrumStyle::trance, 32, 0.0f, -22.0f, -60.0f, { { "drumBus", "Electronic Punch" } } },
                    { "Bass", "Pulse Runner", Line::rollingBass, 64, -5.0f, -60.0f, -60.0f },
                    { "Gate", "Neon Highway", Line::tranceGate, 64, -11.0f, -10.0f, -14.0f },
                    { "Arp", "Arp Neon", Line::tranceArp, 64, -11.0f, -12.0f, -12.0f } } },

                { { "Electro", 125.0, "Broken 808 groove, robots and lasers" }, 0.5f, 4, Steps::minorScale,
                  S::electronic, "IDM", room, pingPong, {
                    { "Drums", "kit:Electro", DrumStyle::electro, 32, 0.0f, -22.0f, -60.0f, { { "drumBus", "808 Boom" } } },
                    { "Bass", "Electro Saw Bass", Line::electroBass, 64, -5.0f, -60.0f, -60.0f },
                    { "Chords", "Robot Choir", Line::synthwaveChords, 64, -13.0f, -10.0f, -60.0f },
                    { "Arp", "Electro Arp", Line::berlinSchool, 64, -13.0f, -14.0f, -12.0f } } },

                { { "Lo-fi hip-hop", 85.0, "Lazy drums, dusty keys, a little music box" }, 0.6f, 5, Steps::minorScale,
                  S::hiphop, "Rap", chamber, tape, {
                    { "Drums", "kit:808 Classic", DrumStyle::lofi, 32, 0.0f, -22.0f, -60.0f, { { "lofi", "Vintage Drums" } } },
                    { "Bass", "808 Glide", Line::houseBass, 64, -5.0f, -60.0f, -60.0f },
                    { "Keys", "FM Piano", Line::deepHouseChords, 64, -8.0f, -12.0f, -16.0f, { { "lofi", "Dusty Vinyl" } } },
                    { "Melody", "Rusty Music Box", Line::melody, 32, -12.0f, -10.0f, -12.0f } } },

                { { "IDM", 110.0, "Broken hits, bursts and odd bells, a hypnotic sequence" }, 0.5f, 3, Steps::minorScale,
                  S::electronic, "IDM", space, analog, {
                    { "Drums", "kit:606 Thin", DrumStyle::idm, 16, 0.0f, -18.0f, -20.0f, {}, false, true },
                    { "Bass", "Drill Bass", Line::electroBass, 32, -6.0f, -60.0f, -60.0f },
                    { "Bells", "Gamelan Bells", Line::idmMelody, 32, -11.0f, -10.0f, -12.0f, {}, false, true },
                    { "Sequence", "Bit Arp", Line::berlinSchool, 64, -13.0f, -12.0f, -14.0f } } },
            };

            return list;
        }

        // Lo stato di un effetto messo sul suo punto di partenza
        template <typename Processor>
        bool applyPoint (juce::AudioProcessor& processor, const juce::String& point)
        {
            auto* typed = dynamic_cast<Processor*> (&processor);

            if (typed == nullptr)
                return false;

            for (const auto& candidate : Processor::startingPoints())
                if (candidate.name == point)
                {
                    typed->applyStartingPoint (candidate);
                    return true;
                }

            return false;
        }

        EffectData effect (const Fx& fx)
        {
            EffectData data;
            data.type = fx.type;
            auto processor = Effects::create (fx.type);

            if (processor == nullptr)
                return data;

            const auto applied = applyPoint<ReverbProcessor> (*processor, fx.point) || applyPoint<DelayProcessor> (*processor, fx.point)
                              || applyPoint<DrumBusProcessor> (*processor, fx.point) || applyPoint<SaturationProcessor> (*processor, fx.point)
                              || applyPoint<ChorusProcessor> (*processor, fx.point) || applyPoint<LofiProcessor> (*processor, fx.point)
                              || applyPoint<LimiterProcessor> (*processor, fx.point);
            jassert (applied); // un nome sbagliato nella ricetta
            juce::ignoreUnused (applied);

            juce::MemoryBlock state;
            processor->getStateInformation (state);
            data.state = state.toBase64Encoding();
            return data;
        }

        const SynthDesign::Preset* factorySound (const juce::String& name)
        {
            for (const auto& preset : SynthDesign::factory())
                if (preset.name == name)
                    return &preset;

            return nullptr;
        }

        // Tutte le tracce un po' più basse, e sul Master il Limiter "Safety": il brano non va mai oltre lo 0
        constexpr float headroomDb = 4.0f;

        TrackData track (const Part& part, const Recipe& recipe, juce::Random& random)
        {
            TrackData data;
            data.name = part.name;
            data.channel.volumeDb = part.volumeDb - headroomDb;
            data.channel.muted = part.muted;
            data.channel.sends[0].levelDb = part.reverbDb;
            data.channel.sends[1].levelDb = part.delayDb;

            for (const auto& fx : part.effects)
                data.effects.push_back (effect (fx));

            auto& steps = data.steps;
            steps.on = true;
            steps.swing = recipe.swing;
            steps.root = recipe.root;
            steps.scale = recipe.scale;
            steps.seed = (juce::uint32) random.nextInt();
            steps.evolution.on = part.evolves;
            steps.evolution.rhythm = std::holds_alternative<DrumStyle> (part.groove);

            const auto seed = (juce::uint32) random.nextInt();

            if (part.sound.startsWith ("kit:"))
            {
                SolDrumProcessor drum;

                if (const auto* kit = DrumSounds::findKit (part.sound.fromFirstOccurrenceOf ("kit:", false, false)))
                    drum.loadReadyKit (*kit);

                std::array<juce::String, 16> pads;

                for (int i = 0; i < DrumKit::numPads; ++i)
                    pads[(size_t) i] = drum.getPadName (i);

                steps.patterns[0] = Steps::generateDrums (std::get<DrumStyle> (part.groove), pads, DrumKit::firstNote, part.steps, seed);
                data.instrumentState = drum.getStateXml();
            }
            else
            {
                SolSynthProcessor synth;

                if (const auto* sound = factorySound (part.sound))
                    SynthDesign::apply (synth, sound->values, sound->name, sound->category);

                steps.patterns[0] = Steps::generateLine (std::get<Line> (part.groove), steps, part.steps, seed);
                data.instrumentState = synth.parameters.copyState().createXml();
            }

            return data;
        }
    }

    const std::vector<Genre>& genres()
    {
        static const auto list = []
        {
            std::vector<Genre> found;

            for (const auto& recipe : recipes())
                found.push_back (recipe.genre);

            return found;
        }();

        return list;
    }

    ProjectData make (int index, juce::uint32 seed)
    {
        ProjectData project;

        if (! juce::isPositiveAndBelow (index, (int) recipes().size()))
            return project;

        const auto& recipe = recipes()[(size_t) index];
        juce::Random random ((juce::int64) seed);

        project.bpm = recipe.genre.bpm;
        project.loopEnabled = true;
        project.loopStartBeats = 0.0;
        project.loopLengthBeats = 16.0;
        project.metronomeEnabled = false;

        project.masterEffects.push_back (effect ({ "limiter", "Safety" }));

        // I ritorni: A Reverb, B Delay
        project.returns.clear();
        project.returns.push_back ({ "Reverb", {}, { effect (recipe.reverb) }, {} });
        project.returns.push_back ({ "Delay", {}, { effect (recipe.delay) }, {} });

        for (const auto& part : recipe.parts)
            project.tracks.push_back (track (part, recipe, random));

        project.selectedTrack = 0;
        project.armedTrack = 0;

        // La corsia STRUCTURE con le parti del genere
        project.structure.visible = true;
        project.structure.styleChosen = true;
        project.structure.style = recipe.structureStyle;

        for (const auto& chosen : SongStructure::templatesOf (recipe.structureStyle))
            if (chosen.name == recipe.structure)
                SongStructure::fill (project.structure, chosen);

        return project;
    }
}
