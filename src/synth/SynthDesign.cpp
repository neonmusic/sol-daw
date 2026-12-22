#include "SynthDesign.h"

namespace SynthDesign
{
    namespace
    {
        constexpr auto nameProperty = "presetName";
        constexpr auto categoryProperty = "presetCategory";

        // I numeri delle scelte, per leggere meglio le patch
        enum Wave { sine = 0, triangle = 1, saw = 2, square = 3, table = 4 };
        enum Filter { lp24 = 1, lp12 = 2, hp = 3, bp = 4 };
        enum Mode { poly = 0, mono = 1, legato = 2 };
        enum Target { pitch = 0, osc2Pitch, cutoff, reso, position1, position2, pulse, fmTarget, osc2Level, noiseTarget, detuneTarget,
                      volume, pan, driveTarget, foldTarget, crushTarget, wowTarget };
        enum Scale { equalTuning = 0, justTuning, quarterTones, nineteenTone, slendroScale, pelogScale, brokenTuning };
        enum Chorus { chorusI = 0, chorusII, chorusBoth, chorusWide };
        enum Echo { half2 = 0, quarterDotted, quarter4, quarterTriplet4, eighthDotted, eighth8, eighthTriplet8, sixteenth16, sixteenthTriplet16 };
        enum Room { room = 0, plate, hall };

        // Gli effetti, scritti corti: un chorus, un delay a tempo (ping-pong), uno Space
        Patch chorus (int mode, float mix) { return { { "chorusOn", 1 }, { "chorusMode", (float) mode }, { "chorusMix", mix } }; }
        Patch echo (int division, float feedback, float mix)
        {
            return { { "delayOn", 1 }, { "delayDivision", (float) division }, { "delayFeedback", feedback }, { "delayMix", mix } };
        }
        Patch space (int type, float size, float mix) { return { { "spaceOn", 1 }, { "spaceType", (float) type }, { "spaceSize", size }, { "spaceMix", mix } }; }

        Patch operator+ (Patch a, const Patch& b)
        {
            for (const auto& [id, value] : b)
                a[id] = value;

            return a;
        }
        enum Division { twoBars = 0, whole, half, quarterTriplet, quarter, eighthTriplet, eighth, sixteenthTriplet, sixteenth, thirtySecond };
        enum Table { analog = 0, pulseTable, vocal, metal, bell, digital, glass, grit };

        // --- Il caso, con un po' di gusto (come in Sol Drum ENGINE) ---
        float between (juce::Random& random, float low, float high)    { return low + (high - low) * random.nextFloat(); }
        float logBetween (juce::Random& random, float low, float high) { return low * std::pow (high / low, random.nextFloat()); }
        bool chance (juce::Random& random, float probability)          { return random.nextFloat() < probability; }

        template <typename T>
        T pick (juce::Random& random, std::initializer_list<T> choices)
        {
            return *(choices.begin() + random.nextInt ((int) choices.size()));
        }

        float gaussian (juce::Random& random)
        {
            const auto u = std::max (1.0e-6f, random.nextFloat()), v = random.nextFloat();
            return std::sqrt (-2.0f * std::log (u)) * std::cos (juce::MathConstants<float>::twoPi * v);
        }

        juce::String nameFor (juce::Random& random, const juce::String& category)
        {
            static const juce::StringArray words { "Neon", "Velvet", "Chrome", "Midnight", "Laser", "Sunset", "Arcade", "Static", "Solar",
                                                   "Crystal", "Cobalt", "Electric", "Liquid", "Turbo", "Vapor", "Iron", "Silk", "Pixel",
                                                   "Ghost", "Ocean", "Retro", "Prism", "Nova", "Dusk" };
            // I suoni del laboratorio hanno i nomi strani
            if (category == "Lab")
            {
                static const juce::StringArray odd { "Rusty", "Melting", "Broken", "Bent", "Dusty", "Warped", "Haunted", "Crooked", "Sleepy",
                                                     "Feral", "Hollow", "Glitched", "Wonky", "Drowned" };
                static const juce::StringArray things { "music box", "choir", "radio", "toy piano", "machine", "signal", "lullaby", "engine",
                                                        "tape", "bells", "circuit", "ghost", "kettle", "satellite" };
                return odd[random.nextInt (odd.size())] + " " + things[random.nextInt (things.size())];
            }

            return words[random.nextInt (words.size())] + " " + category.toLowerCase();
        }
    }

    const juce::StringArray& categories()
    {
        static const juce::StringArray list { "Pad", "Bass", "Lead", "Pluck", "Keys", "Brass", "Arp", "FX", "Lab" };
        return list;
    }

    const juce::StringArray& styles()
    {
        static const juce::StringArray list { "Synthwave", "Darksynth", "Techno", "Minimal", "House", "Trance", "EDM", "Drum and bass", "Electro",
                                              "Lo-fi", "Ambient", "Industrial" };
        return list;
    }

    //==============================================================================
    // I suoni di fabbrica degli stili nuovi (13/12): Darksynth, Techno, House, Trance, EDM, Drum and bass, Lo-fi, Ambient,
    // Industrial, e qualcuno in più per Synthwave, Minimal ed Electro. Scritti corti con gli aiutanti qui sotto

    namespace
    {
        Patch osc (int wave, int unison = 1, float detune = 0.25f) { return { { "waveform", (float) wave }, { "unison", (float) unison }, { "detune", detune } }; }
        Patch wavetable (int table, float position, int unison = 1, float detune = 0.25f)
        {
            return osc (Wave::table, unison, detune) + Patch { { "osc1Table", (float) table }, { "osc1Position", position } };
        }
        Patch octave (int octave) { return { { "osc1Octave", (float) octave } }; }
        Patch osc2 (int wave, float level, float semitones, float cents = 0.0f)
        {
            return { { "osc2Wave", (float) wave }, { "osc2Level", level }, { "osc2Semitones", semitones }, { "osc2Cents", cents } };
        }
        Patch adsr (float a, float d, float s, float r) { return { { "attack", a }, { "decay", d }, { "sustain", s }, { "release", r } }; }
        Patch filter (int type, float cutoff, float resonance, float envelope = 0.0f, float decay = 0.3f, float sustain = 0.0f)
        {
            return { { "filterType", (float) type }, { "cutoff", cutoff }, { "resonance", resonance }, { "filterEnv", envelope },
                     { "filterDecay", decay }, { "filterSustain", sustain } };
        }
        // Un LFO a tempo (sync) o libero (rate in Hz); shape 0 sine, 1 triangolo, 2 saw, 3 quadro, 4 S&H
        Patch lfoSync (int n, int target, float amount, int division, int shape = 0, bool retrig = false)
        {
            const juce::String p = "lfo" + juce::String (n);
            return { { p + "On", 1 }, { p + "Sync", 1 }, { p + "Division", (float) division }, { p + "Amount", amount }, { p + "Target", (float) target },
                     { p + "Shape", (float) shape }, { p + "Retrig", retrig ? 1.0f : 0.0f }, { p + "Delay", 0.0f } };
        }
        Patch lfoFree (int n, int target, float amount, float rate, int shape = 0, bool retrig = false)
        {
            const juce::String p = "lfo" + juce::String (n);
            return { { p + "On", 1 }, { p + "Sync", 0 }, { p + "Rate", rate }, { p + "Amount", amount }, { p + "Target", (float) target },
                     { p + "Shape", (float) shape }, { p + "Retrig", retrig ? 1.0f : 0.0f }, { p + "Delay", 0.0f } };
        }
        Patch vibrato (float amount = 0.04f, float delay = 0.4f)
        {
            return { { "lfo2On", 1 }, { "lfo2Sync", 0 }, { "lfo2Rate", 5.5f }, { "lfo2Amount", amount }, { "lfo2Target", (float) Target::pitch },
                     { "lfo2Shape", 0 }, { "lfo2Delay", delay } };
        }
        Patch modEnv (int target, float amount, float decay, float attack = 0.001f)
        {
            return { { "modEnvOn", 1 }, { "modEnvTarget", (float) target }, { "modEnvAmount", amount }, { "modEnvDecay", decay }, { "modEnvAttack", attack } };
        }
        Patch monoVoice (float glide = 0.0f, bool legato = false) { return { { "voiceMode", (float) (legato ? Mode::legato : Mode::mono) }, { "glide", glide } }; }
        Patch level (float volume) { return { { "volume", volume } }; }
        Patch drive (float amount) { return { { "drive", amount } }; }
        Patch tape (float wow, float flutter, float age) { return { { "tapeOn", 1 }, { "wow", wow }, { "flutter", flutter }, { "age", age } }; }
        Patch crush (float bits, float rate, float mix) { return { { "crushOn", 1 }, { "bits", bits }, { "crushRate", rate }, { "crushMix", mix } }; }
        Patch fold (float amount, float shape = 0.5f) { return { { "foldOn", 1 }, { "fold", amount }, { "foldShape", shape } }; }

        std::vector<Preset> moreSounds()
        {

            return {
                // --- Synthwave, qualcuno in più ---
                { "Outrun Sync Lead", "Lead", "Synthwave", osc (saw) + osc2 (saw, 0.8f, 7) + Patch { { "osc2Sync", 1 } } + modEnv (osc2Pitch, 0.45f, 0.5f)
                    + filter (lp24, 4500, 0.2f) + adsr (0.005f, 0.3f, 0.8f, 0.3f) + monoVoice (0.06f, true) + vibrato() + echo (eighthDotted, 0.35f, 0.25f)
                    + space (plate, 0.5f, 0.2f) + level (0.42f) },
                { "Juno Pad", "Pad", "Synthwave", osc (saw, 2, 0.15f) + osc2 (square, 0.5f, 0) + filter (lp24, 2800, 0.15f, 0.2f, 1.2f, 0.6f)
                    + adsr (0.4f, 1.0f, 0.85f, 1.6f) + chorus (chorusBoth, 0.6f) + space (hall, 0.6f, 0.3f) + level (0.5f) },
                { "Night Drive Bass", "Bass", "Synthwave", osc (saw, 2, 0.12f) + octave (-1) + Patch { { "sub", 0.4f } } + filter (lp24, 480, 0.3f, 0.45f, 0.2f, 0.15f)
                    + adsr (0.001f, 0.3f, 0.7f, 0.12f) + monoVoice() + level (0.6f) },
                { "Retro Organ", "Keys", "Synthwave", osc (square) + osc2 (sine, 0.6f, 12) + filter (lp12, 3500, 0.1f) + adsr (0.003f, 0.1f, 1.0f, 0.15f)
                    + chorus (chorusI, 0.45f) + space (room, 0.5f, 0.2f) + level (0.5f) },
                { "Sax Synth", "Brass", "Synthwave", osc (saw) + osc2 (square, 0.3f, 0) + filter (lp24, 1400, 0.25f, 0.35f, 0.5f, 0.5f) + Patch { { "filterAttack", 0.1f } }
                    + adsr (0.04f, 0.4f, 0.8f, 0.25f) + monoVoice (0.05f, true) + vibrato (0.035f, 0.35f) + space (plate, 0.5f, 0.25f) + level (0.5f) },
                { "Chromatic Bells", "Pluck", "Synthwave", osc (sine) + osc2 (sine, 0.5f, 24) + Patch { { "fm", 0.2f } } + adsr (0.001f, 0.8f, 0.0f, 0.7f)
                    + echo (eighthDotted, 0.4f, 0.3f) + space (hall, 0.6f, 0.3f) + level (0.6f) },
                { "Neon Rain Arp", "Arp", "Synthwave", osc (saw, 2, 0.12f) + filter (lp24, 1800, 0.25f, 0.35f, 0.15f) + adsr (0.001f, 0.2f, 0.0f, 0.15f)
                    + echo (eighthDotted, 0.5f, 0.3f) + chorus (chorusI, 0.3f) + level (0.55f) },

                // --- Minimal ed Electro, qualcuno in più ---
                { "Click Bass", "Bass", "Minimal", osc (sine) + octave (-1) + modEnv (pitch, 0.2f, 0.03f) + adsr (0.001f, 0.2f, 0.0f, 0.05f) + monoVoice() + level (0.8f) },
                { "Kraftwerk Lead", "Lead", "Electro", osc (square) + filter (lp24, 3000, 0.15f) + adsr (0.002f, 0.2f, 0.8f, 0.1f) + monoVoice()
                    + echo (eighth8, 0.25f, 0.15f) + level (0.5f) },
                { "Vocoder Pad", "Pad", "Electro", wavetable (vocal, 0.35f, 3, 0.2f) + filter (lp24, 3200, 0.15f) + adsr (0.3f, 1.0f, 0.9f, 1.2f)
                    + lfoFree (1, position1, 0.3f, 0.15f) + chorus (chorusWide, 0.4f) + space (plate, 0.5f, 0.25f) + level (0.55f) },
                { "Electro Funk Bass", "Bass", "Electro", osc (square) + octave (-1) + filter (lp24, 600, 0.45f, 0.5f, 0.15f) + adsr (0.001f, 0.25f, 0.4f, 0.08f)
                    + monoVoice (0.04f, true) + drive (0.2f) + level (0.6f) },
                { "Zap Perc", "FX", "Electro", osc (sine) + modEnv (pitch, 1.0f, 0.05f) + adsr (0.001f, 0.12f, 0.0f, 0.05f) + echo (sixteenth16, 0.3f, 0.2f)
                    + level (0.7f) },

                // --- Darksynth ---
                { "Doom Saw Bass", "Bass", "Darksynth", osc (saw) + octave (-1) + osc2 (saw, 0.6f, -12) + filter (lp24, 350, 0.35f, 0.5f, 0.25f, 0.2f)
                    + adsr (0.001f, 0.3f, 0.7f, 0.1f) + monoVoice() + drive (0.5f) + level (0.5f) },
                { "Overdrive Pulse", "Bass", "Darksynth", osc (square) + Patch { { "pulseWidth", 0.3f } } + octave (-1) + filter (lp24, 600, 0.3f, 0.4f, 0.18f)
                    + adsr (0.001f, 0.25f, 0.5f, 0.08f) + monoVoice() + drive (0.7f) + level (0.45f) },
                { "Carpenter Lead", "Lead", "Darksynth", osc (saw, 3, 0.25f) + osc2 (square, 0.5f, -12) + filter (lp24, 2200, 0.3f) + adsr (0.005f, 0.3f, 0.85f, 0.3f)
                    + monoVoice (0.06f, true) + vibrato() + drive (0.3f) + echo (eighthDotted, 0.35f, 0.25f) + space (plate, 0.5f, 0.2f) + level (0.4f) },
                { "Blood Moon Lead", "Lead", "Darksynth", wavetable (grit, 0.6f) + filter (lp24, 3000, 0.35f, 0.3f, 0.4f, 0.5f) + adsr (0.003f, 0.3f, 0.8f, 0.25f)
                    + monoVoice (0.04f, true) + drive (0.45f) + echo (eighth8, 0.3f, 0.2f) + level (0.42f) },
                { "Black Fog", "Pad", "Darksynth", osc (saw, 6, 0.45f) + filter (lp24, 900, 0.25f) + adsr (1.2f, 1.5f, 0.9f, 3.0f) + lfoSync (1, cutoff, 0.25f, twoBars)
                    + chorus (chorusWide, 0.4f) + space (hall, 0.85f, 0.4f) + level (0.45f) },
                { "Cathedral Ruins", "Pad", "Darksynth", wavetable (metal, 0.3f, 4, 0.3f) + filter (lp12, 2500, 0.2f) + adsr (1.5f, 1.5f, 0.9f, 3.5f)
                    + lfoFree (1, position1, 0.3f, 0.08f) + space (hall, 0.9f, 0.45f) + level (0.45f) },
                { "Razor Pluck", "Pluck", "Darksynth", osc (saw, 2, 0.15f) + filter (lp24, 400, 0.45f, 0.7f, 0.18f) + adsr (0.001f, 0.3f, 0.0f, 0.2f) + drive (0.4f)
                    + echo (sixteenth16, 0.4f, 0.25f) + level (0.5f) },
                { "Night Stalker Arp", "Arp", "Darksynth", osc (square) + Patch { { "pulseWidth", 0.25f } } + filter (lp24, 1500, 0.4f, 0.5f, 0.12f)
                    + adsr (0.001f, 0.15f, 0.0f, 0.1f) + drive (0.3f) + echo (eighth8, 0.35f, 0.25f) + level (0.5f) },
                { "Doom Brass", "Brass", "Darksynth", osc (saw, 4, 0.3f) + osc2 (saw, 0.6f, -12) + filter (lp24, 700, 0.2f, 0.55f, 0.6f, 0.4f) + Patch { { "filterAttack", 0.1f } }
                    + adsr (0.03f, 0.5f, 0.8f, 0.35f) + drive (0.35f) + space (hall, 0.6f, 0.25f) + level (0.42f) },
                { "Haunted Piano", "Keys", "Darksynth", osc (sine) + osc2 (sine, 1.0f, 7) + Patch { { "fm", 0.45f } } + modEnv (fmTarget, 0.4f, 0.6f)
                    + adsr (0.001f, 1.8f, 0.1f, 1.2f) + tape (0.3f, 0.15f, 0.4f) + space (hall, 0.8f, 0.4f) + Patch { { "velocity", 0.6f } } + level (0.6f) },
                { "Hellgate Riser", "FX", "Darksynth", osc (saw, 3, 0.4f) + Patch { { "noise", 0.5f } } + filter (lp24, 500, 0.5f) + modEnv (cutoff, 0.8f, 4.0f, 3.0f)
                    + adsr (1.0f, 1.0f, 1.0f, 2.0f) + space (hall, 0.8f, 0.4f) + level (0.45f) },
                { "Possessed Tape", "Lab", "Darksynth", osc (saw, 2, 0.2f) + tape (0.8f, 0.3f, 0.8f) + crush (8, 0.3f, 0.4f) + fold (0.2f) + filter (lp24, 2000, 0.3f)
                    + adsr (0.4f, 1.0f, 0.8f, 1.5f) + space (hall, 0.7f, 0.35f) + level (0.5f) },

                // --- Techno ---
                { "Rumble Sub", "Bass", "Techno", osc (sine) + octave (-1) + Patch { { "sub", 0.5f } } + filter (lp24, 200, 0.1f) + adsr (0.005f, 0.6f, 0.5f, 0.3f)
                    + monoVoice() + drive (0.35f) + space (room, 0.3f, 0.15f) + level (0.75f) },
                { "Berlin Pulse", "Bass", "Techno", osc (saw) + octave (-1) + filter (lp24, 260, 0.5f, 0.45f, 0.1f) + adsr (0.001f, 0.2f, 0.0f, 0.1f) + monoVoice()
                    + drive (0.25f) + level (0.65f) },
                { "Warehouse Bass", "Bass", "Techno", osc (square) + octave (-1) + osc2 (saw, 0.4f, -12) + filter (lp24, 450, 0.3f, 0.35f, 0.15f, 0.1f)
                    + adsr (0.001f, 0.25f, 0.4f, 0.1f) + monoVoice() + drive (0.3f) + level (0.55f) },
                { "Hoover Lead", "Lead", "Techno", osc (saw, 7, 0.6f) + osc2 (saw, 0.5f, -12) + modEnv (pitch, -0.15f, 0.25f) + filter (lp24, 4000, 0.1f)
                    + adsr (0.01f, 0.4f, 0.9f, 0.4f) + monoVoice (0.15f, true) + chorus (chorusWide, 0.5f) + level (0.35f) },
                { "Dub Chord Pad", "Pad", "Techno", osc (saw, 3, 0.2f) + filter (lp12, 1100, 0.3f) + adsr (0.05f, 0.8f, 0.4f, 0.8f) + echo (quarterDotted, 0.55f, 0.35f)
                    + space (hall, 0.7f, 0.35f) + level (0.5f) },
                { "Dub Stab", "Pluck", "Techno", osc (saw) + osc2 (saw, 0.5f, 7) + filter (lp24, 900, 0.35f, 0.45f, 0.2f) + adsr (0.001f, 0.3f, 0.0f, 0.25f)
                    + echo (quarterDotted, 0.6f, 0.35f) + space (room, 0.5f, 0.2f) + level (0.55f) },
                { "Metal Stab", "Pluck", "Techno", wavetable (metal, 0.5f) + filter (bp, 1500, 0.5f) + adsr (0.001f, 0.15f, 0.0f, 0.1f) + drive (0.3f)
                    + echo (eighth8, 0.35f, 0.2f) + level (0.65f) },
                { "Detroit Chords", "Keys", "Techno", osc (saw) + osc2 (square, 0.5f, 0, 7) + filter (lp24, 1400, 0.2f, 0.3f, 0.4f, 0.3f) + adsr (0.003f, 0.5f, 0.3f, 0.3f)
                    + chorus (chorusI, 0.4f) + space (room, 0.5f, 0.25f) + level (0.5f) },
                { "Rave Stab", "Brass", "Techno", osc (saw, 4, 0.35f) + osc2 (saw, 0.5f, 12) + filter (lp24, 2000, 0.2f, 0.4f, 0.25f, 0.2f) + adsr (0.002f, 0.3f, 0.2f, 0.2f)
                    + drive (0.3f) + space (room, 0.4f, 0.2f) + level (0.42f) },
                { "Hypnotic Tick", "Arp", "Techno", wavetable (digital, 0.7f) + filter (hp, 350, 0.2f) + adsr (0.001f, 0.07f, 0.0f, 0.05f) + echo (sixteenth16, 0.5f, 0.35f)
                    + level (1.0f) },
                { "Acid Sequence", "Arp", "Techno", osc (saw) + filter (lp24, 500, 0.8f, 0.6f, 0.15f) + adsr (0.001f, 0.2f, 0.5f, 0.08f) + monoVoice (0.05f, true)
                    + drive (0.4f) + echo (eighthDotted, 0.35f, 0.2f) + level (0.5f) },
                { "Tunnel Sweep", "FX", "Techno", osc (saw, 1) + Patch { { "osc1Level", 0.0f }, { "noise", 1.0f } } + filter (bp, 900, 0.65f)
                    + lfoSync (1, cutoff, 0.7f, whole, 1) + adsr (0.5f, 1.0f, 1.0f, 2.0f) + space (hall, 0.8f, 0.4f) + level (0.6f) },
                { "Glitch Signal", "Lab", "Techno", osc (square) + crush (6, 0.4f, 0.6f) + lfoSync (1, cutoff, 0.6f, sixteenth, 4) + filter (lp24, 2000, 0.4f)
                    + Patch { { "chaosOn", 1 }, { "chaos", 0.3f } } + adsr (0.001f, 0.2f, 0.6f, 0.15f) + echo (sixteenth16, 0.3f, 0.2f) + level (0.5f) },
                { "Cold Steel Pad", "Pad", "Techno", wavetable (metal, 0.4f, 3, 0.25f) + filter (lp24, 1800, 0.2f) + adsr (0.8f, 1.0f, 0.9f, 2.5f)
                    + lfoFree (1, position1, 0.35f, 0.1f) + space (hall, 0.8f, 0.4f) + level (0.5f) },

                // --- House ---
                { "Organ Bass", "Bass", "House", osc (sine) + octave (-1) + osc2 (sine, 0.6f, 12) + adsr (0.002f, 0.3f, 0.6f, 0.1f) + monoVoice() + drive (0.15f) + level (0.7f) },
                { "Garage Wobble", "Bass", "House", osc (saw) + octave (-1) + filter (lp24, 400, 0.4f) + lfoSync (1, cutoff, 0.45f, eighth, 0, true)
                    + adsr (0.002f, 0.3f, 0.8f, 0.1f) + monoVoice() + level (0.55f) },
                { "Deep Sub House", "Bass", "House", osc (triangle) + octave (-1) + filter (lp24, 600, 0.1f) + adsr (0.005f, 0.4f, 0.6f, 0.2f) + monoVoice() + level (0.75f) },
                { "House Piano", "Keys", "House", osc (sine) + osc2 (sine, 1.0f, 12) + Patch { { "fm", 0.25f } } + modEnv (fmTarget, 0.5f, 0.4f)
                    + adsr (0.001f, 1.2f, 0.15f, 0.5f) + Patch { { "velocity", 0.7f } } + chorus (chorusI, 0.3f) + space (room, 0.4f, 0.2f) + level (0.65f) },
                { "Deep Chord", "Keys", "House", osc (saw) + osc2 (square, 0.5f, 0, -7) + filter (lp12, 1200, 0.15f, 0.25f, 0.5f, 0.4f) + adsr (0.01f, 0.6f, 0.4f, 0.4f)
                    + chorus (chorusII, 0.45f) + space (hall, 0.6f, 0.3f) + level (0.5f) },
                { "M1 Organ", "Keys", "House", osc (square) + osc2 (square, 0.6f, 12) + Patch { { "sub", 0.3f } } + filter (lp24, 3500, 0.1f) + adsr (0.002f, 0.1f, 1.0f, 0.1f)
                    + chorus (chorusI, 0.4f) + space (room, 0.4f, 0.2f) + level (0.42f) },
                { "Rhodes Night", "Keys", "House", osc (sine) + osc2 (triangle, 0.6f, 12) + Patch { { "fm", 0.2f } } + lfoFree (1, Target::volume, 0.15f, 4.5f)
                    + adsr (0.002f, 1.6f, 0.25f, 0.6f) + Patch { { "velocity", 0.7f } } + chorus (chorusII, 0.4f) + space (room, 0.5f, 0.25f) + level (0.65f) },
                { "Warm Strings", "Pad", "House", osc (saw, 4, 0.25f) + filter (lp12, 2200, 0.15f) + adsr (0.5f, 1.0f, 0.9f, 1.5f) + chorus (chorusII, 0.5f)
                    + space (hall, 0.65f, 0.3f) + level (0.5f) },
                { "Sunday Pad", "Pad", "House", osc (triangle, 4, 0.2f) + filter (lp24, 3000, 0.1f) + adsr (0.8f, 1.0f, 0.9f, 2.0f) + chorus (chorusWide, 0.45f)
                    + space (hall, 0.7f, 0.35f) + level (0.55f) },
                { "Disco Pluck", "Pluck", "House", osc (square) + Patch { { "pulseWidth", 0.45f } } + filter (lp24, 1100, 0.25f, 0.5f, 0.15f) + adsr (0.001f, 0.2f, 0.0f, 0.15f)
                    + echo (eighth8, 0.3f, 0.2f) + level (0.6f) },
                { "Funk Stab", "Brass", "House", osc (saw, 2, 0.15f) + filter (lp24, 1800, 0.2f, 0.5f, 0.2f, 0.2f) + adsr (0.003f, 0.25f, 0.2f, 0.15f)
                    + space (room, 0.4f, 0.2f) + level (0.5f) },
                { "Whistle Lead", "Lead", "House", osc (sine) + adsr (0.02f, 0.2f, 0.9f, 0.3f) + monoVoice (0.04f, true) + vibrato (0.035f, 0.3f)
                    + echo (quarterDotted, 0.4f, 0.25f) + space (hall, 0.6f, 0.25f) + level (0.6f) },
                { "Bouncy Arp", "Arp", "House", osc (square) + Patch { { "pulseWidth", 0.3f } } + filter (lp24, 2200, 0.2f, 0.3f, 0.12f) + adsr (0.001f, 0.12f, 0.0f, 0.1f)
                    + echo (eighthTriplet8, 0.35f, 0.25f) + level (0.55f) },
                { "Filter Riser", "FX", "House", osc (saw, 3, 0.3f) + Patch { { "noise", 0.6f } } + filter (hp, 200, 0.3f) + lfoSync (1, cutoff, 0.8f, twoBars, 2, true)
                    + adsr (0.5f, 1.0f, 1.0f, 1.5f) + space (hall, 0.7f, 0.35f) + level (0.45f) },

                // --- Trance ---
                { "Supersaw Anthem", "Pad", "Trance", osc (saw, 8, 0.55f) + osc2 (saw, 0.5f, 12) + filter (lp24, 6000, 0.1f) + adsr (0.02f, 0.5f, 0.9f, 0.8f)
                    + chorus (chorusWide, 0.35f) + space (hall, 0.7f, 0.3f) + level (0.35f) },
                { "Euphoria Pad", "Pad", "Trance", osc (saw, 6, 0.4f) + filter (lp12, 3500, 0.15f) + adsr (0.9f, 1.0f, 0.9f, 2.5f) + lfoSync (1, cutoff, 0.2f, twoBars)
                    + space (hall, 0.8f, 0.4f) + level (0.42f) },
                { "Gate Pluck", "Pluck", "Trance", osc (saw, 4, 0.35f) + filter (lp24, 900, 0.2f, 0.6f, 0.15f) + adsr (0.001f, 0.2f, 0.0f, 0.15f)
                    + echo (eighthDotted, 0.4f, 0.3f) + level (0.45f) },
                { "Trance Pluck", "Pluck", "Trance", osc (square) + osc2 (saw, 0.5f, 12) + filter (lp24, 1500, 0.25f, 0.55f, 0.2f) + adsr (0.001f, 0.25f, 0.0f, 0.2f)
                    + echo (eighthDotted, 0.45f, 0.3f) + space (hall, 0.6f, 0.25f) + level (0.5f) },
                { "Uplifting Lead", "Lead", "Trance", osc (saw, 5, 0.3f) + osc2 (saw, 0.4f, 12) + filter (lp24, 5000, 0.15f) + adsr (0.005f, 0.3f, 0.85f, 0.4f)
                    + monoVoice (0.07f, true) + vibrato (0.04f, 0.5f) + echo (eighthDotted, 0.4f, 0.25f) + space (hall, 0.6f, 0.25f) + level (0.38f) },
                { "Psy Lead", "Lead", "Trance", osc (saw) + filter (lp24, 1200, 0.5f, 0.5f, 0.15f, 0.3f) + lfoSync (1, cutoff, 0.3f, sixteenth, 1) + adsr (0.002f, 0.3f, 0.7f, 0.15f)
                    + monoVoice (0.03f, true) + drive (0.3f) + echo (eighthDotted, 0.4f, 0.2f) + level (0.45f) },
                { "Rolling Trance Bass", "Bass", "Trance", osc (saw) + octave (-1) + filter (lp24, 500, 0.3f, 0.4f, 0.1f) + adsr (0.001f, 0.15f, 0.0f, 0.08f) + monoVoice()
                    + level (0.65f) },
                { "Psy Bass", "Bass", "Trance", osc (saw) + octave (-1) + filter (lp24, 380, 0.45f, 0.55f, 0.08f) + adsr (0.001f, 0.12f, 0.0f, 0.06f) + monoVoice()
                    + drive (0.2f) + level (0.65f) },
                { "Gated Arp", "Arp", "Trance", osc (saw, 3, 0.25f) + filter (lp24, 2000, 0.2f) + lfoSync (1, Target::volume, 0.8f, sixteenth, 3, true)
                    + adsr (0.005f, 0.3f, 0.8f, 0.2f) + echo (eighthDotted, 0.3f, 0.2f) + level (0.45f) },
                { "Crystal Arp", "Arp", "Trance", wavetable (glass, 0.6f) + adsr (0.001f, 0.25f, 0.0f, 0.2f) + echo (eighthDotted, 0.45f, 0.3f) + space (hall, 0.6f, 0.25f)
                    + level (0.95f) },
                { "Trance Piano", "Keys", "Trance", osc (sine) + osc2 (sine, 1.0f, 24) + Patch { { "fm", 0.3f } } + modEnv (fmTarget, 0.4f, 0.5f)
                    + adsr (0.001f, 1.4f, 0.1f, 0.8f) + space (hall, 0.7f, 0.35f) + level (0.6f) },
                { "Hands Up Brass", "Brass", "Trance", osc (saw, 5, 0.3f) + filter (lp24, 2400, 0.15f, 0.3f, 0.4f, 0.6f) + adsr (0.04f, 0.4f, 0.8f, 0.3f)
                    + space (hall, 0.6f, 0.25f) + level (0.4f) },
                { "Uplifter", "FX", "Trance", osc (saw, 3, 0.3f) + Patch { { "noise", 0.6f } } + filter (lp24, 600, 0.3f) + modEnv (cutoff, 0.85f, 4.0f, 3.0f)
                    + adsr (1.0f, 1.0f, 1.0f, 2.0f) + space (hall, 0.8f, 0.4f) + level (0.42f) },
                { "Downlifter", "FX", "Trance", osc (saw, 3, 0.3f) + modEnv (pitch, -0.8f, 2.0f) + filter (lp24, 3000, 0.2f) + adsr (0.001f, 2.0f, 0.0f, 1.0f)
                    + space (hall, 0.8f, 0.4f) + level (0.45f) },

                // --- EDM ---
                { "Big Room Bass", "Bass", "EDM", osc (saw, 3, 0.2f) + octave (-1) + filter (lp24, 700, 0.2f, 0.4f, 0.15f, 0.3f) + adsr (0.001f, 0.25f, 0.6f, 0.12f)
                    + monoVoice() + drive (0.5f) + level (0.45f) },
                { "Wobble Bass", "Bass", "EDM", osc (saw) + octave (-1) + filter (lp24, 350, 0.55f) + lfoSync (1, cutoff, 0.55f, eighth, 0, true)
                    + adsr (0.002f, 0.3f, 0.9f, 0.1f) + monoVoice() + drive (0.4f) + level (0.5f) },
                { "Future Bass Saw", "Bass", "EDM", osc (saw, 6, 0.45f) + filter (lp24, 2500, 0.15f) + lfoSync (1, Target::volume, 0.6f, quarter, 2, true)
                    + adsr (0.005f, 0.4f, 0.8f, 0.3f) + level (0.4f) },
                { "Festival Lead", "Lead", "EDM", osc (saw, 7, 0.5f) + osc2 (square, 0.5f, 12) + filter (lp24, 8000, 0.1f) + adsr (0.003f, 0.3f, 0.85f, 0.3f)
                    + chorus (chorusWide, 0.3f) + space (plate, 0.5f, 0.2f) + level (0.33f) },
                { "Screech Lead", "Lead", "EDM", osc (square) + fold (0.35f) + filter (lp24, 4000, 0.3f) + adsr (0.002f, 0.2f, 0.8f, 0.15f) + monoVoice (0.03f, true)
                    + drive (0.3f) + level (0.4f) },
                { "Tropical Pluck", "Pluck", "EDM", osc (sine) + osc2 (triangle, 0.4f, 12) + Patch { { "fm", 0.15f } } + adsr (0.001f, 0.25f, 0.0f, 0.2f)
                    + echo (eighth8, 0.35f, 0.3f) + space (room, 0.5f, 0.25f) + level (0.65f) },
                { "Pluck Drop", "Pluck", "EDM", osc (saw, 4, 0.3f) + filter (lp24, 1200, 0.25f, 0.6f, 0.18f) + adsr (0.001f, 0.25f, 0.0f, 0.2f)
                    + echo (eighthDotted, 0.4f, 0.3f) + level (0.45f) },
                { "Pump Pad", "Pad", "EDM", osc (saw, 6, 0.4f) + filter (lp24, 3000, 0.15f) + lfoSync (1, Target::volume, 0.7f, quarter, 2) + adsr (0.2f, 1.0f, 0.9f, 1.0f)
                    + space (hall, 0.6f, 0.25f) + level (0.42f) },
                { "Supersaw Chords", "Keys", "EDM", osc (saw, 7, 0.45f) + filter (lp24, 5000, 0.1f) + adsr (0.005f, 0.6f, 0.6f, 0.4f) + chorus (chorusWide, 0.3f)
                    + space (room, 0.5f, 0.2f) + level (0.35f) },
                { "Brass Drop", "Brass", "EDM", osc (saw, 3, 0.25f) + filter (lp24, 1500, 0.2f, 0.5f, 0.4f, 0.5f) + Patch { { "filterAttack", 0.05f } }
                    + adsr (0.01f, 0.4f, 0.6f, 0.25f) + drive (0.3f) + level (0.45f) },
                { "White Noise Build", "FX", "EDM", osc (sine) + Patch { { "osc1Level", 0.0f }, { "noise", 1.0f } } + filter (lp24, 900, 0.2f)
                    + modEnv (cutoff, 0.9f, 4.0f, 4.0f) + adsr (0.8f, 1.0f, 1.0f, 1.5f) + space (hall, 0.7f, 0.3f) + level (0.65f) },
                { "Chip Arp", "Arp", "EDM", osc (square) + Patch { { "pulseWidth", 0.125f } } + adsr (0.001f, 0.08f, 0.0f, 0.05f) + echo (sixteenth16, 0.35f, 0.25f)
                    + level (0.5f) },

                // --- Drum and bass ---
                { "Reese Monster", "Bass", "Drum and bass", osc (saw, 2, 0.25f) + octave (-1) + osc2 (saw, 0.8f, 0, 12) + filter (lp24, 800, 0.3f)
                    + lfoFree (1, cutoff, 0.3f, 0.2f) + adsr (0.005f, 0.3f, 1.0f, 0.15f) + monoVoice (0.0f, true) + drive (0.4f) + level (0.45f) },
                { "Liquid Sub", "Bass", "Drum and bass", osc (sine) + octave (-1) + adsr (0.005f, 0.3f, 0.8f, 0.2f) + monoVoice (0.05f, true) + level (0.75f) },
                { "Neuro Growl", "Bass", "Drum and bass", wavetable (grit, 0.5f) + octave (-1) + fold (0.4f) + lfoSync (1, position1, 0.5f, sixteenth, 4)
                    + filter (lp24, 1200, 0.4f) + adsr (0.002f, 0.3f, 0.9f, 0.1f) + monoVoice() + drive (0.5f) + level (0.42f) },
                { "Jungle Sub", "Bass", "Drum and bass", osc (sine) + osc2 (triangle, 0.3f, 0) + octave (-1) + modEnv (pitch, 0.15f, 0.05f)
                    + adsr (0.001f, 0.5f, 0.4f, 0.2f) + monoVoice() + level (0.75f) },
                { "Liquid Pad", "Pad", "Drum and bass", osc (saw, 5, 0.3f) + filter (lp12, 2800, 0.15f) + adsr (0.8f, 1.0f, 0.9f, 2.5f) + chorus (chorusII, 0.45f)
                    + space (hall, 0.8f, 0.4f) + level (0.45f) },
                { "Atmos Strings", "Pad", "Drum and bass", osc (triangle, 6, 0.35f) + filter (lp24, 3000, 0.1f) + adsr (1.0f, 1.0f, 0.9f, 3.0f)
                    + lfoSync (1, cutoff, 0.2f, twoBars) + space (hall, 0.85f, 0.45f) + level (0.5f) },
                { "Liquid Rhodes", "Keys", "Drum and bass", osc (sine) + osc2 (sine, 0.8f, 12) + Patch { { "fm", 0.18f } } + lfoFree (1, Target::volume, 0.12f, 4.0f)
                    + adsr (0.002f, 1.5f, 0.3f, 0.7f) + chorus (chorusII, 0.4f) + space (plate, 0.6f, 0.3f) + level (0.65f) },
                { "Glass Bell DnB", "Pluck", "Drum and bass", osc (sine) + osc2 (sine, 0.6f, 19) + Patch { { "osc2Ring", 1 } } + adsr (0.001f, 0.5f, 0.0f, 0.5f)
                    + echo (quarterDotted, 0.45f, 0.3f) + space (hall, 0.7f, 0.35f) + level (0.65f) },
                { "Neuro Lead", "Lead", "Drum and bass", osc (saw) + filter (lp24, 1500, 0.5f) + lfoSync (1, cutoff, 0.4f, eighthTriplet, 1) + adsr (0.002f, 0.3f, 0.8f, 0.15f)
                    + monoVoice (0.03f, true) + drive (0.4f) + level (0.45f) },
                { "Halftime Arp", "Arp", "Drum and bass", osc (square) + Patch { { "pulseWidth", 0.35f } } + filter (lp24, 1800, 0.2f, 0.3f, 0.15f)
                    + adsr (0.001f, 0.15f, 0.0f, 0.12f) + echo (quarterTriplet4, 0.4f, 0.3f) + level (0.55f) },
                { "Amen Siren", "FX", "Drum and bass", osc (saw, 2, 0.2f) + lfoFree (1, pitch, 0.5f, 0.8f, 1) + filter (lp24, 3500, 0.2f) + adsr (0.1f, 1.0f, 1.0f, 0.8f)
                    + space (hall, 0.7f, 0.3f) + level (0.42f) },
                { "Jump Up Stab", "Brass", "Drum and bass", osc (saw, 3, 0.25f) + filter (lp24, 1500, 0.3f, 0.5f, 0.15f, 0.1f) + adsr (0.002f, 0.2f, 0.1f, 0.12f)
                    + drive (0.45f) + level (0.45f) },

                // --- Lo-fi ---
                { "Dusty Rhodes", "Keys", "Lo-fi", osc (sine) + osc2 (sine, 0.8f, 12) + Patch { { "fm", 0.2f } } + modEnv (fmTarget, 0.3f, 0.5f) + filter (lp24, 2500, 0.1f)
                    + adsr (0.002f, 1.4f, 0.25f, 0.6f) + tape (0.35f, 0.2f, 0.6f) + crush (12, 0.15f, 0.3f) + chorus (chorusI, 0.35f) + level (0.65f) },
                { "Cassette Piano", "Keys", "Lo-fi", osc (sine) + osc2 (sine, 1.0f, 12) + Patch { { "fm", 0.3f } } + modEnv (fmTarget, 0.4f, 0.5f)
                    + adsr (0.001f, 1.5f, 0.15f, 0.6f) + tape (0.4f, 0.25f, 0.7f) + space (room, 0.4f, 0.2f) + Patch { { "velocity", 0.7f } } + level (0.65f) },
                { "Lofi Organ", "Keys", "Lo-fi", osc (square) + osc2 (sine, 0.6f, 12) + filter (lp24, 1800, 0.1f) + adsr (0.005f, 0.1f, 1.0f, 0.2f)
                    + tape (0.3f, 0.2f, 0.6f) + chorus (chorusI, 0.4f) + level (0.45f) },
                { "Mellow Bass", "Bass", "Lo-fi", osc (triangle) + octave (-1) + filter (lp24, 500, 0.1f) + adsr (0.01f, 0.6f, 0.3f, 0.2f) + tape (0.15f, 0.1f, 0.3f)
                    + monoVoice() + level (0.75f) },
                { "Tape Sub", "Bass", "Lo-fi", osc (sine) + octave (-1) + adsr (0.005f, 0.5f, 0.6f, 0.2f) + tape (0.2f, 0.1f, 0.4f) + monoVoice() + level (0.75f) },
                { "Bedroom Pad", "Pad", "Lo-fi", osc (triangle, 3, 0.2f) + filter (lp24, 1500, 0.1f) + adsr (0.6f, 1.0f, 0.9f, 1.5f) + tape (0.5f, 0.2f, 0.5f)
                    + chorus (chorusII, 0.4f) + space (room, 0.5f, 0.25f) + level (0.6f) },
                { "Rainy Window", "Pad", "Lo-fi", osc (saw, 4, 0.25f) + Patch { { "noise", 0.1f }, { "noiseColor", 0.2f } } + filter (lp12, 1200, 0.1f)
                    + adsr (1.0f, 1.0f, 0.9f, 2.0f) + tape (0.6f, 0.2f, 0.6f) + space (hall, 0.7f, 0.35f) + level (0.5f) },
                { "Kalimba Lofi", "Pluck", "Lo-fi", osc (sine) + osc2 (sine, 0.6f, 24) + Patch { { "fm", 0.25f } } + adsr (0.001f, 0.35f, 0.0f, 0.3f) + tape (0.2f, 0.1f, 0.4f)
                    + space (room, 0.5f, 0.25f) + level (0.7f) },
                { "Sleepy Lead", "Lead", "Lo-fi", osc (triangle) + filter (lp24, 2000, 0.1f) + adsr (0.03f, 0.3f, 0.8f, 0.4f) + monoVoice (0.06f, true) + vibrato (0.03f, 0.4f)
                    + tape (0.3f, 0.2f, 0.4f) + space (room, 0.5f, 0.25f) + level (0.65f) },
                { "Toy Arp", "Arp", "Lo-fi", osc (square) + Patch { { "pulseWidth", 0.25f } } + filter (lp24, 3000, 0.1f) + adsr (0.001f, 0.12f, 0.0f, 0.1f)
                    + crush (8, 0.3f, 0.5f) + tape (0.2f, 0.2f, 0.5f) + echo (eighthDotted, 0.3f, 0.2f) + level (0.5f) },
                { "Vinyl Crackle", "FX", "Lo-fi", osc (sine) + Patch { { "osc1Level", 0.0f }, { "noise", 0.7f }, { "noiseColor", 0.8f } } + filter (hp, 3000, 0.1f)
                    + crush (6, 0.6f, 0.7f) + adsr (0.01f, 0.5f, 1.0f, 0.5f) + level (0.85f) },
                { "Lofi Horns", "Brass", "Lo-fi", osc (saw) + filter (lp24, 1200, 0.15f, 0.2f, 0.5f, 0.6f) + adsr (0.1f, 0.5f, 0.8f, 0.4f) + tape (0.3f, 0.2f, 0.5f)
                    + chorus (chorusI, 0.35f) + space (room, 0.5f, 0.25f) + level (0.55f) },

                // --- Ambient ---
                { "Endless Horizon", "Pad", "Ambient", osc (saw, 6, 0.3f) + filter (lp12, 2000, 0.15f) + adsr (3.0f, 2.0f, 0.9f, 4.0f) + lfoFree (1, cutoff, 0.25f, 0.05f)
                    + echo (quarterDotted, 0.5f, 0.25f) + space (hall, 0.95f, 0.5f) + level (0.42f) },
                { "Glass Ocean", "Pad", "Ambient", wavetable (glass, 0.4f, 4, 0.2f) + lfoFree (1, position1, 0.35f, 0.07f) + adsr (2.5f, 2.0f, 0.9f, 4.0f)
                    + space (hall, 0.9f, 0.5f) + level (0.5f) },
                { "Aurora", "Pad", "Ambient", osc (triangle, 5, 0.25f) + osc2 (sine, 0.4f, 19) + adsr (2.0f, 2.0f, 0.9f, 4.0f) + chorus (chorusWide, 0.5f)
                    + space (hall, 0.9f, 0.5f) + level (0.5f) },
                { "Breathing Choir", "Pad", "Ambient", wavetable (vocal, 0.3f, 4, 0.25f) + lfoFree (1, position1, 0.4f, 0.1f) + filter (lp24, 3000, 0.1f)
                    + adsr (2.0f, 2.0f, 0.9f, 4.0f) + space (hall, 0.9f, 0.5f) + level (0.5f) },
                { "Distant Bells", "Keys", "Ambient", osc (sine) + osc2 (sine, 0.5f, 24) + Patch { { "fm", 0.2f } } + adsr (0.001f, 3.0f, 0.0f, 3.0f)
                    + echo (quarterDotted, 0.5f, 0.3f) + space (hall, 0.9f, 0.5f) + level (0.6f) },
                { "Felt Piano", "Keys", "Ambient", osc (triangle) + filter (lp12, 1200, 0.1f) + adsr (0.003f, 2.0f, 0.1f, 1.5f) + Patch { { "velocity", 0.7f } }
                    + space (hall, 0.7f, 0.35f) + level (0.7f) },
                { "Raindrops", "Pluck", "Ambient", osc (sine) + osc2 (sine, 0.5f, 12) + Patch { { "fm", 0.3f } } + adsr (0.001f, 0.4f, 0.0f, 0.4f)
                    + echo (eighthDotted, 0.55f, 0.4f) + space (hall, 0.8f, 0.4f) + level (0.6f) },
                { "Whale Song", "Lead", "Ambient", osc (sine) + adsr (0.5f, 1.0f, 0.9f, 2.0f) + monoVoice (0.4f, true) + vibrato (0.06f, 0.6f) + space (hall, 0.95f, 0.6f)
                    + level (0.6f) },
                { "Wind Texture", "FX", "Ambient", osc (sine) + Patch { { "osc1Level", 0.0f }, { "noise", 1.0f } } + filter (bp, 600, 0.6f) + lfoFree (1, cutoff, 0.6f, 0.07f)
                    + adsr (2.0f, 1.0f, 1.0f, 4.0f) + space (hall, 0.9f, 0.5f) + level (0.6f) },
                { "Deep Space Drone", "FX", "Ambient", osc (saw, 4, 0.6f) + octave (-2) + filter (lp24, 250, 0.4f) + adsr (3.0f, 2.0f, 1.0f, 6.0f)
                    + lfoFree (1, cutoff, 0.3f, 0.05f) + space (hall, 0.95f, 0.5f) + level (0.55f) },
                { "Slow Motion Arp", "Arp", "Ambient", osc (triangle) + adsr (0.005f, 0.6f, 0.0f, 0.6f) + echo (quarterDotted, 0.6f, 0.45f) + space (hall, 0.85f, 0.45f)
                    + level (0.65f) },
                { "Frozen Tape", "Lab", "Ambient", wavetable (glass, 0.5f, 3, 0.2f) + tape (0.9f, 0.2f, 0.6f) + adsr (1.5f, 1.0f, 0.9f, 3.0f) + space (hall, 0.9f, 0.5f)
                    + level (0.5f) },

                // --- Industrial ---
                { "Factory Bass", "Bass", "Industrial", osc (square) + octave (-1) + fold (0.4f) + filter (lp24, 600, 0.3f, 0.5f, 0.12f) + adsr (0.001f, 0.25f, 0.5f, 0.1f)
                    + monoVoice() + drive (0.6f) + level (0.42f) },
                { "Grinder Bass", "Bass", "Industrial", wavetable (grit, 0.7f) + octave (-1) + crush (7, 0.3f, 0.5f) + filter (lp24, 1000, 0.3f)
                    + adsr (0.001f, 0.3f, 0.8f, 0.1f) + monoVoice() + drive (0.5f) + level (0.45f) },
                { "Metal Scream", "Lead", "Industrial", wavetable (metal, 0.6f) + fold (0.5f) + filter (lp24, 5000, 0.3f) + adsr (0.002f, 0.3f, 0.8f, 0.2f)
                    + monoVoice (0.02f, true) + drive (0.4f) + level (0.38f) },
                { "Rust Pad", "Pad", "Industrial", wavetable (metal, 0.35f, 4, 0.4f) + filter (lp24, 1500, 0.2f) + adsr (1.0f, 1.0f, 0.9f, 2.5f) + tape (0.3f, 0.2f, 0.7f)
                    + space (hall, 0.8f, 0.4f) + level (0.45f) },
                { "Anvil Hit", "Pluck", "Industrial", wavetable (metal, 0.6f) + osc2 (square, 0.5f, 7) + Patch { { "osc2Ring", 1 } } + filter (bp, 1800, 0.5f)
                    + adsr (0.001f, 0.25f, 0.0f, 0.2f) + space (room, 0.5f, 0.25f) + level (0.7f) },
                { "Steam Burst", "FX", "Industrial", osc (sine) + Patch { { "osc1Level", 0.0f }, { "noise", 1.0f } } + filter (hp, 1000, 0.2f)
                    + adsr (0.001f, 0.5f, 0.0f, 0.3f) + space (hall, 0.6f, 0.3f) + level (0.9f) },
                { "Machine Hum", "FX", "Industrial", osc (saw) + octave (-2) + osc2 (square, 0.5f, 0, 30) + filter (lp24, 300, 0.3f) + lfoSync (1, cutoff, 0.4f, quarter, 4)
                    + adsr (0.5f, 1.0f, 1.0f, 1.5f) + drive (0.3f) + level (0.55f) },
                { "Piston Arp", "Arp", "Industrial", osc (square) + Patch { { "pulseWidth", 0.2f } } + crush (6, 0.3f, 0.6f) + adsr (0.001f, 0.06f, 0.0f, 0.05f)
                    + echo (sixteenth16, 0.35f, 0.2f) + level (0.5f) },
                { "Broken Organ", "Keys", "Industrial", osc (square) + osc2 (square, 0.5f, 7) + crush (8, 0.3f, 0.5f) + tape (0.5f, 0.3f, 0.7f) + adsr (0.005f, 0.2f, 0.9f, 0.3f)
                    + level (0.42f) },
                { "Chainsaw Choir", "Lab", "Industrial", wavetable (vocal, 0.5f, 3, 0.3f) + fold (0.6f) + Patch { { "chaosOn", 1 }, { "chaos", 0.3f } } + crush (7, 0.3f, 0.4f)
                    + adsr (0.3f, 1.0f, 0.9f, 1.0f) + space (hall, 0.6f, 0.3f) + level (0.42f) },
            };
        }
    }

    //==============================================================================
    // I suoni di fabbrica: categoria per categoria, ognuno con il suo stile

    const std::vector<Preset>& factory()
    {
        static const auto presets = []
        {
        std::vector<Preset> list {
            // --- Pad ---
            { "Neon Highway", "Pad", "Synthwave", { { "waveform", saw }, { "unison", 6 }, { "detune", 0.35f }, { "osc2Level", 0.3f }, { "osc2Wave", saw },
                { "osc2Semitones", 12 }, { "filterType", lp24 }, { "cutoff", 1800 }, { "resonance", 0.2f }, { "filterEnv", 0.25f }, { "filterAttack", 0.8f },
                { "filterDecay", 2.0f }, { "filterSustain", 0.6f }, { "attack", 0.8f }, { "decay", 1.5f }, { "sustain", 0.85f }, { "release", 2.5f },
                { "lfo1On", 1 }, { "lfo1Sync", 1 }, { "lfo1Retrig", 0 }, { "lfo1Division", twoBars }, { "lfo1Amount", 0.2f }, { "lfo1Target", cutoff },
                { "width", 0.95f }, { "volume", 0.55f } } },
            { "Sunset Strings", "Pad", "Synthwave", { { "waveform", saw }, { "unison", 4 }, { "detune", 0.25f }, { "filterType", lp12 }, { "cutoff", 3000 },
                { "attack", 0.5f }, { "sustain", 0.9f }, { "release", 1.8f }, { "lfo2On", 1 }, { "lfo2Shape", 1 }, { "lfo2Rate", 5.0f }, { "lfo2Delay", 0.6f },
                { "lfo2Amount", 0.04f }, { "lfo2Target", pitch }, { "volume", 0.6f } } },
            { "Glass Cathedral", "Pad", "Minimal", { { "waveform", table }, { "osc1Table", glass }, { "osc1Position", 0.3f }, { "unison", 3 }, { "detune", 0.15f },
                { "filterType", lp24 }, { "cutoff", 5000 }, { "attack", 1.2f }, { "sustain", 0.9f }, { "release", 3.0f }, { "modEnvOn", 1 },
                { "modEnvAttack", 0.5f }, { "modEnvDecay", 3.0f }, { "modEnvAmount", 0.5f }, { "modEnvTarget", position1 }, { "volume", 0.6f } } },
            { "Cold Air", "Pad", "Minimal", { { "waveform", triangle }, { "noise", 0.3f }, { "noiseColor", 0.3f }, { "filterType", bp }, { "cutoff", 1200 },
                { "resonance", 0.4f }, { "lfo1On", 1 }, { "lfo1Rate", 0.15f }, { "lfo1Amount", 0.35f }, { "lfo1Target", cutoff }, { "lfo1Retrig", 0 },
                { "attack", 1.5f }, { "sustain", 1.0f }, { "release", 3.0f }, { "volume", 0.65f } } },
            { "Robot Choir", "Pad", "Electro", { { "waveform", table }, { "osc1Table", vocal }, { "osc1Position", 0.2f }, { "unison", 3 }, { "detune", 0.2f },
                { "filterType", lp24 }, { "cutoff", 4000 }, { "lfo1On", 1 }, { "lfo1Shape", 1 }, { "lfo1Sync", 1 }, { "lfo1Division", half },
                { "lfo1Amount", 0.4f }, { "lfo1Target", position1 }, { "attack", 0.3f }, { "sustain", 0.9f }, { "release", 1.5f }, { "volume", 0.6f } } },

            // --- Bass ---
            { "Outrun Bass", "Bass", "Synthwave", { { "waveform", saw }, { "osc1Octave", -1 }, { "voiceMode", mono }, { "sub", 0.5f }, { "filterType", lp24 },
                { "cutoff", 400 }, { "resonance", 0.3f }, { "filterEnv", 0.45f }, { "filterDecay", 0.25f }, { "filterSustain", 0.1f }, { "attack", 0.001f },
                { "decay", 0.3f }, { "sustain", 0.8f }, { "release", 0.15f }, { "drive", 0.2f }, { "volume", 0.7f } } },
            { "Pulse Runner", "Bass", "Synthwave", { { "waveform", square }, { "pulseWidth", 0.35f }, { "osc1Octave", -1 }, { "sub", 0.3f }, { "filterType", lp24 },
                { "cutoff", 600 }, { "filterEnv", 0.4f }, { "filterDecay", 0.18f }, { "filterSustain", 0.1f }, { "attack", 0.001f }, { "decay", 0.2f },
                { "sustain", 0.6f }, { "release", 0.1f }, { "volume", 0.65f } } },
            { "Minimal Sub", "Bass", "Minimal", { { "waveform", sine }, { "osc1Octave", -1 }, { "attack", 0.005f }, { "decay", 0.4f }, { "sustain", 0.9f },
                { "release", 0.2f }, { "drive", 0.15f }, { "voiceMode", mono }, { "volume", 0.8f } } },
            { "Rubber Bass", "Bass", "Minimal", { { "waveform", triangle }, { "osc1Octave", -1 }, { "filterType", lp24 }, { "cutoff", 300 }, { "resonance", 0.5f },
                { "filterEnv", 0.5f }, { "filterDecay", 0.12f }, { "filterSustain", 0.0f }, { "voiceMode", legato }, { "glide", 0.05f }, { "decay", 0.25f },
                { "sustain", 0.5f }, { "release", 0.12f }, { "volume", 0.75f } } },
            { "Electro Saw Bass", "Bass", "Electro", { { "waveform", saw }, { "osc1Octave", -1 }, { "osc2Level", 0.6f }, { "osc2Wave", square },
                { "osc2Semitones", -12 }, { "osc2Cents", 0 }, { "filterType", lp24 }, { "cutoff", 500 }, { "resonance", 0.55f }, { "filterEnv", 0.6f },
                { "filterDecay", 0.15f }, { "filterSustain", 0.05f }, { "drive", 0.35f }, { "voiceMode", mono }, { "attack", 0.001f }, { "decay", 0.3f },
                { "sustain", 0.7f }, { "release", 0.1f }, { "volume", 0.6f } } },
            { "808 Glide", "Bass", "Electro", { { "waveform", sine }, { "osc1Octave", -1 }, { "voiceMode", legato }, { "glide", 0.12f }, { "drive", 0.4f },
                { "attack", 0.001f }, { "decay", 1.5f }, { "sustain", 0.6f }, { "release", 0.3f }, { "volume", 0.75f } } },

            // --- Lead ---
            { "Laser Lead", "Lead", "Synthwave", { { "waveform", saw }, { "unison", 3 }, { "detune", 0.2f }, { "osc2Level", 0.4f }, { "osc2Wave", saw },
                { "osc2Semitones", 7 }, { "filterType", lp24 }, { "cutoff", 3500 }, { "resonance", 0.25f }, { "filterEnv", 0.3f }, { "voiceMode", legato },
                { "glide", 0.08f }, { "lfo2On", 1 }, { "lfo2Delay", 0.4f }, { "lfo2Amount", 0.05f }, { "release", 0.3f }, { "volume", 0.55f } } },
            { "Sync Scream", "Lead", "Electro", { { "waveform", saw }, { "osc1Level", 0.3f }, { "osc2Level", 0.8f }, { "osc2Wave", saw }, { "osc2Semitones", 12 },
                { "osc2Sync", 1 }, { "modEnvOn", 1 }, { "modEnvAmount", 0.6f }, { "modEnvDecay", 0.6f }, { "modEnvTarget", osc2Pitch }, { "filterType", lp24 },
                { "cutoff", 6000 }, { "voiceMode", mono }, { "release", 0.25f }, { "volume", 0.5f } } },
            { "Minimal Whistle", "Lead", "Minimal", { { "waveform", sine }, { "lfo2On", 1 }, { "lfo2Rate", 5.5f }, { "lfo2Delay", 0.3f }, { "lfo2Amount", 0.03f },
                { "attack", 0.05f }, { "sustain", 0.9f }, { "release", 0.4f }, { "voiceMode", legato }, { "glide", 0.04f }, { "volume", 0.7f } } },
            { "Hollow Square", "Lead", "Synthwave", { { "waveform", square }, { "lfo1On", 1 }, { "lfo1Rate", 0.5f }, { "lfo1Amount", 0.5f }, { "lfo1Target", pulse },
                { "filterType", lp12 }, { "cutoff", 4000 }, { "release", 0.3f }, { "volume", 0.5f } } },
            { "Acid Line", "Lead", "Electro", { { "waveform", saw }, { "voiceMode", legato }, { "glide", 0.06f }, { "filterType", lp24 }, { "cutoff", 350 },
                { "resonance", 0.75f }, { "filterEnv", 0.55f }, { "filterDecay", 0.2f }, { "filterSustain", 0.0f }, { "drive", 0.3f }, { "attack", 0.001f },
                { "decay", 0.3f }, { "sustain", 0.7f }, { "release", 0.1f }, { "volume", 0.55f } } },

            // --- Pluck ---
            { "Neon Pluck", "Pluck", "Synthwave", { { "waveform", saw }, { "unison", 3 }, { "detune", 0.2f }, { "filterType", lp24 }, { "cutoff", 500 },
                { "filterEnv", 0.6f }, { "filterDecay", 0.25f }, { "filterSustain", 0.0f }, { "attack", 0.001f }, { "decay", 0.35f }, { "sustain", 0.0f },
                { "release", 0.3f }, { "volume", 0.6f } } },
            { "Minimal Blip", "Pluck", "Minimal", { { "waveform", sine }, { "osc2Level", 0.3f }, { "osc2Wave", sine }, { "osc2Semitones", 12 }, { "osc2Cents", 0 },
                { "fm", 0.2f }, { "attack", 0.001f }, { "decay", 0.12f }, { "sustain", 0.0f }, { "release", 0.1f }, { "volume", 0.7f } } },
            { "Glass Pluck", "Pluck", "Minimal", { { "waveform", table }, { "osc1Table", glass }, { "osc1Position", 0.5f }, { "filterType", lp24 }, { "cutoff", 4000 },
                { "filterEnv", 0.3f }, { "filterDecay", 0.2f }, { "attack", 0.001f }, { "decay", 0.4f }, { "sustain", 0.0f }, { "release", 0.35f }, { "volume", 0.65f } } },
            { "Electro Stab", "Pluck", "Electro", { { "waveform", square }, { "osc2Level", 0.6f }, { "osc2Wave", saw }, { "osc2Semitones", 7 }, { "filterType", lp24 },
                { "cutoff", 900 }, { "resonance", 0.4f }, { "filterEnv", 0.5f }, { "filterDecay", 0.15f }, { "filterSustain", 0.0f }, { "attack", 0.001f },
                { "decay", 0.2f }, { "sustain", 0.0f }, { "release", 0.15f }, { "drive", 0.25f }, { "volume", 0.55f } } },

            // --- Keys ---
            { "Dream Keys", "Keys", "Synthwave", { { "waveform", triangle }, { "osc2Level", 0.4f }, { "osc2Wave", sine }, { "osc2Semitones", 12 }, { "osc2Cents", 0 },
                { "filterType", lp12 }, { "cutoff", 4000 }, { "filterEnv", 0.2f }, { "filterDecay", 1.0f }, { "attack", 0.005f }, { "decay", 1.2f },
                { "sustain", 0.3f }, { "release", 1.0f }, { "lfo1On", 1 }, { "lfo1Rate", 5.0f }, { "lfo1Amount", 0.1f }, { "lfo1Target", volume },
                { "velocity", 0.6f }, { "volume", 0.7f } } },
            { "Bell Tower", "Keys", "Minimal", { { "waveform", sine }, { "osc2Level", 0.6f }, { "osc2Wave", sine }, { "osc2Semitones", 19 }, { "osc2Cents", 0 },
                { "osc2Ring", 1 }, { "attack", 0.001f }, { "decay", 2.0f }, { "sustain", 0.0f }, { "release", 2.0f }, { "velocity", 0.6f }, { "volume", 0.7f } } },
            { "FM Piano", "Keys", "Synthwave", { { "waveform", sine }, { "osc2Wave", sine }, { "osc2Semitones", 12 }, { "osc2Cents", 0 }, { "fm", 0.35f },
                { "modEnvOn", 1 }, { "modEnvAmount", 0.4f }, { "modEnvDecay", 0.5f }, { "modEnvTarget", fmTarget }, { "attack", 0.001f }, { "decay", 1.5f },
                { "sustain", 0.2f }, { "release", 0.6f }, { "velocity", 0.7f }, { "volume", 0.7f } } },
            { "Digital Keys", "Keys", "Electro", { { "waveform", table }, { "osc1Table", digital }, { "osc1Position", 0.4f }, { "filterType", lp24 }, { "cutoff", 5000 },
                { "attack", 0.002f }, { "decay", 0.8f }, { "sustain", 0.3f }, { "release", 0.5f }, { "volume", 0.8f } } },

            // --- Brass ---
            { "Miami Brass", "Brass", "Synthwave", { { "waveform", saw }, { "unison", 3 }, { "detune", 0.2f }, { "osc2Level", 0.5f }, { "osc2Wave", saw },
                { "osc2Cents", 9 }, { "filterType", lp24 }, { "cutoff", 900 }, { "filterEnv", 0.5f }, { "filterAttack", 0.08f }, { "filterDecay", 0.5f },
                { "filterSustain", 0.4f }, { "attack", 0.05f }, { "sustain", 0.8f }, { "release", 0.3f }, { "volume", 0.5f } } },
            { "Stab Brass", "Brass", "Electro", { { "waveform", saw }, { "unison", 2 }, { "detune", 0.15f }, { "filterType", lp24 }, { "cutoff", 1200 },
                { "filterEnv", 0.45f }, { "filterDecay", 0.3f }, { "filterSustain", 0.2f }, { "attack", 0.005f }, { "decay", 0.3f }, { "sustain", 0.3f },
                { "release", 0.2f }, { "volume", 0.55f } } },
            { "Soft Horns", "Brass", "Minimal", { { "waveform", saw }, { "filterType", lp12 }, { "cutoff", 1500 }, { "resonance", 0.1f }, { "filterEnv", 0.3f },
                { "filterAttack", 0.15f }, { "attack", 0.12f }, { "sustain", 0.8f }, { "release", 0.5f }, { "lfo2On", 1 }, { "lfo2Delay", 0.5f },
                { "lfo2Amount", 0.03f }, { "volume", 0.6f } } },

            // --- Arp ---
            { "Arp Neon", "Arp", "Synthwave", { { "waveform", square }, { "pulseWidth", 0.4f }, { "osc2Level", 0.3f }, { "osc2Wave", saw }, { "osc2Semitones", 12 },
                { "filterType", lp24 }, { "cutoff", 2500 }, { "filterEnv", 0.3f }, { "filterDecay", 0.12f }, { "attack", 0.001f }, { "decay", 0.18f },
                { "sustain", 0.0f }, { "release", 0.15f }, { "lfo1On", 1 }, { "lfo1Sync", 1 }, { "lfo1Retrig", 0 }, { "lfo1Division", twoBars },
                { "lfo1Amount", 0.3f }, { "lfo1Target", cutoff }, { "volume", 0.55f } } },
            { "Minimal Tick", "Arp", "Minimal", { { "waveform", triangle }, { "filterType", hp }, { "cutoff", 300 }, { "attack", 0.001f }, { "decay", 0.08f },
                { "sustain", 0.0f }, { "release", 0.05f }, { "volume", 0.75f } } },
            { "Electro Arp", "Arp", "Electro", { { "waveform", saw }, { "filterType", lp24 }, { "cutoff", 800 }, { "resonance", 0.5f }, { "filterEnv", 0.5f },
                { "filterDecay", 0.1f }, { "filterSustain", 0.0f }, { "attack", 0.001f }, { "decay", 0.15f }, { "sustain", 0.0f }, { "release", 0.1f },
                { "lfo1On", 1 }, { "lfo1Shape", 4 }, { "lfo1Sync", 1 }, { "lfo1Retrig", 0 }, { "lfo1Division", sixteenth }, { "lfo1Amount", 0.25f },
                { "lfo1Target", cutoff }, { "volume", 0.55f } } },

            // --- FX ---
            { "Rising Siren", "FX", "Synthwave", { { "waveform", saw }, { "unison", 3 }, { "lfo1On", 1 }, { "lfo1Shape", 1 }, { "lfo1Rate", 0.3f },
                { "lfo1Amount", 0.6f }, { "lfo1Target", pitch }, { "filterType", lp24 }, { "cutoff", 3000 }, { "attack", 0.3f }, { "sustain", 1.0f },
                { "release", 1.5f }, { "volume", 0.45f } } },
            { "Noise Sweep", "FX", "Minimal", { { "osc1Level", 0.0f }, { "noise", 1.0f }, { "filterType", bp }, { "cutoff", 800 }, { "resonance", 0.6f },
                { "lfo1On", 1 }, { "lfo1Sync", 1 }, { "lfo1Division", whole }, { "lfo1Amount", 0.7f }, { "lfo1Target", cutoff }, { "attack", 0.5f },
                { "sustain", 1.0f }, { "release", 2.0f }, { "volume", 0.7f } } },
            { "Laser Zap", "FX", "Electro", { { "waveform", square }, { "modEnvOn", 1 }, { "modEnvAmount", 0.8f }, { "modEnvDecay", 0.15f }, { "modEnvTarget", pitch },
                { "attack", 0.001f }, { "decay", 0.2f }, { "sustain", 0.0f }, { "release", 0.1f }, { "volume", 0.55f } } },
            { "Robot Talk", "FX", "Electro", { { "waveform", table }, { "osc1Table", vocal }, { "lfo1On", 1 }, { "lfo1Shape", 4 }, { "lfo1Sync", 1 },
                { "lfo1Division", sixteenth }, { "lfo1Amount", 0.6f }, { "lfo1Target", position1 }, { "filterType", lp24 }, { "cutoff", 3000 },
                { "sustain", 0.9f }, { "release", 0.3f }, { "volume", 0.6f } } },
            { "Dark Drone", "FX", "Minimal", { { "waveform", saw }, { "osc1Octave", -1 }, { "unison", 5 }, { "detune", 0.5f }, { "filterType", lp24 },
                { "cutoff", 300 }, { "resonance", 0.6f }, { "lfo1On", 1 }, { "lfo1Rate", 0.1f }, { "lfo1Amount", 0.4f }, { "lfo1Target", cutoff },
                { "lfo1Retrig", 0 }, { "attack", 2.0f }, { "sustain", 1.0f }, { "release", 4.0f }, { "volume", 0.55f } } },

            // --- Lab: le cose strane ---
            { "Rusty Music Box", "Lab", "Minimal", Patch { { "waveform", sine }, { "osc2Level", 0.4f }, { "osc2Wave", sine }, { "osc2Semitones", 24 },
                { "osc2Cents", 0 }, { "fm", 0.15f }, { "attack", 0.001f }, { "decay", 0.9f }, { "sustain", 0.0f }, { "release", 0.8f },
                { "tuningOn", 1 }, { "scale", brokenTuning }, { "spread", 0.5f }, { "drift", 0.2f }, { "tapeOn", 1 }, { "wow", 0.45f }, { "flutter", 0.3f },
                { "age", 0.6f }, { "crushOn", 1 }, { "bits", 10 }, { "crushRate", 0.2f }, { "crushMix", 0.5f }, { "velocity", 0.6f },
                { "volume", 0.7f } } + space (plate, 0.5f, 0.3f) },
            { "Melting Choir", "Lab", "Synthwave", Patch { { "waveform", table }, { "osc1Table", vocal }, { "osc1Position", 0.3f }, { "unison", 4 },
                { "detune", 0.3f }, { "filterType", lp12 }, { "cutoff", 3500 }, { "attack", 1.0f }, { "sustain", 0.9f }, { "release", 2.5f },
                { "tapeOn", 1 }, { "wow", 0.7f }, { "flutter", 0.15f }, { "age", 0.4f }, { "lfo1On", 1 }, { "lfo1Rate", 0.2f }, { "lfo1Amount", 0.3f },
                { "lfo1Target", position1 }, { "lfo1Retrig", 0 }, { "volume", 0.55f } } + chorus (chorusWide, 0.5f) + space (hall, 0.8f, 0.45f) },
            { "Drill Bass", "Lab", "Electro", Patch { { "waveform", saw }, { "osc1Octave", -1 }, { "voiceMode", mono }, { "filterType", lp24 },
                { "cutoff", 300 }, { "resonance", 0.6f }, { "filterEnv", 0.6f }, { "filterDecay", 0.12f }, { "filterSustain", 0.0f }, { "foldOn", 1 },
                { "fold", 0.35f }, { "foldShape", 0.6f }, { "modEnvOn", 1 }, { "modEnvAmount", 0.6f }, { "modEnvDecay", 0.2f }, { "modEnvTarget", foldTarget },
                { "chaosOn", 1 }, { "chaos", 0.25f }, { "chaosPitch", 0 }, { "drive", 0.3f }, { "attack", 0.001f }, { "decay", 0.3f },
                { "sustain", 0.5f }, { "release", 0.08f }, { "volume", 0.6f } } },
            { "Broken Radio", "Lab", "Minimal", Patch { { "waveform", square }, { "noise", 0.2f }, { "noiseColor", 0.4f }, { "filterType", bp },
                { "cutoff", 1500 }, { "resonance", 0.5f }, { "crushOn", 1 }, { "bits", 5 }, { "crushRate", 0.55f }, { "crushMix", 0.8f },
                { "tapeOn", 1 }, { "wow", 0.2f }, { "flutter", 0.6f }, { "age", 0.9f }, { "lfo1On", 1 }, { "lfo1Shape", 4 }, { "lfo1Sync", 1 },
                { "lfo1Retrig", 0 }, { "lfo1Division", sixteenth }, { "lfo1Amount", 0.5f }, { "lfo1Target", cutoff }, { "sustain", 0.9f },
                { "release", 0.3f }, { "volume", 0.7f } } },
            { "Gamelan Bells", "Lab", "Minimal", Patch { { "waveform", sine }, { "osc2Level", 0.5f }, { "osc2Wave", sine }, { "osc2Semitones", 14 },
                { "osc2Cents", 0 }, { "fm", 0.3f }, { "tuningOn", 1 }, { "scale", pelogScale }, { "attack", 0.001f }, { "decay", 1.6f }, { "sustain", 0.0f },
                { "release", 1.6f }, { "velocity", 0.6f }, { "volume", 0.7f } } + space (hall, 0.6f, 0.3f) },
            { "Quarter Ghost", "Lab", "Synthwave", Patch { { "waveform", triangle }, { "unison", 2 }, { "detune", 0.1f }, { "tuningOn", 1 },
                { "scale", quarterTones }, { "tapeOn", 1 }, { "wow", 0.3f }, { "flutter", 0.1f }, { "age", 0.3f }, { "attack", 0.3f }, { "sustain", 0.8f },
                { "release", 1.5f }, { "volume", 0.6f } } + echo (quarterDotted, 0.45f, 0.3f) + space (hall, 0.7f, 0.35f) },
            { "Folded Lead", "Lab", "Electro", Patch { { "waveform", sine }, { "foldOn", 1 }, { "fold", 0.5f }, { "lfo1On", 1 }, { "lfo1Shape", 1 },
                { "lfo1Rate", 0.4f }, { "lfo1Amount", 0.4f }, { "lfo1Target", foldTarget }, { "voiceMode", legato }, { "glide", 0.05f }, { "lfo2On", 1 },
                { "lfo2Delay", 0.4f }, { "lfo2Amount", 0.04f }, { "release", 0.3f }, { "volume", 0.5f } } + echo (eighthDotted, 0.35f, 0.2f) },
            { "Bit Arp", "Lab", "Electro", Patch { { "waveform", square }, { "crushOn", 1 }, { "bits", 4 }, { "crushRate", 0.4f }, { "lfo1On", 1 },
                { "lfo1Shape", 4 }, { "lfo1Sync", 1 }, { "lfo1Retrig", 0 }, { "lfo1Division", sixteenth }, { "lfo1Amount", 0.4f },
                { "lfo1Target", crushTarget }, { "attack", 0.001f }, { "decay", 0.15f }, { "sustain", 0.0f }, { "release", 0.1f },
                { "volume", 0.5f } } + echo (sixteenth16, 0.3f, 0.2f) },
            { "Chaos Pluck", "Lab", "Minimal", Patch { { "waveform", saw }, { "filterType", lp24 }, { "cutoff", 700 }, { "filterEnv", 0.5f },
                { "filterDecay", 0.2f }, { "filterSustain", 0.0f }, { "chaosOn", 1 }, { "chaos", 0.5f }, { "chaosPan", 1 }, { "glitch", 0.4f },
                { "attack", 0.001f }, { "decay", 0.3f }, { "sustain", 0.0f }, { "release", 0.3f }, { "volume", 0.6f } }
                + echo (eighthTriplet8, 0.4f, 0.3f) + space (room, 0.4f, 0.2f) },
            { "Seasick Pad", "Lab", "Synthwave", Patch { { "waveform", saw }, { "unison", 5 }, { "detune", 0.4f }, { "tapeOn", 1 }, { "wow", 1.0f },
                { "flutter", 0.3f }, { "age", 0.5f }, { "filterType", lp24 }, { "cutoff", 1800 }, { "attack", 1.2f }, { "sustain", 0.9f },
                { "release", 3.0f }, { "volume", 0.5f } } + chorus (chorusII, 0.5f) + space (hall, 0.8f, 0.4f) },
            { "Nineteen Keys", "Lab", "Minimal", Patch { { "waveform", triangle }, { "osc2Level", 0.3f }, { "osc2Wave", sine }, { "osc2Semitones", 12 },
                { "osc2Cents", 0 }, { "tuningOn", 1 }, { "scale", nineteenTone }, { "attack", 0.002f }, { "decay", 1.0f }, { "sustain", 0.3f },
                { "release", 0.8f }, { "volume", 0.65f } } + chorus (chorusI, 0.4f) + space (plate, 0.5f, 0.25f) },
        };

        // Gli effetti dei suoni di prima: i pad nella sala, i lead e i pluck con l'eco, le tastiere con il chorus
        const std::map<juce::String, Patch> effects {
            { "Neon Highway", chorus (chorusI, 0.5f) + space (hall, 0.7f, 0.35f) },
            { "Sunset Strings", chorus (chorusII, 0.5f) + space (hall, 0.6f, 0.3f) },
            { "Glass Cathedral", space (hall, 0.85f, 0.45f) + echo (quarterDotted, 0.35f, 0.2f) },
            { "Cold Air", space (hall, 0.7f, 0.4f) },
            { "Robot Choir", chorus (chorusWide, 0.4f) + space (plate, 0.5f, 0.25f) },
            { "Laser Lead", echo (eighthDotted, 0.35f, 0.25f) + space (plate, 0.5f, 0.2f) },
            { "Sync Scream", echo (eighth8, 0.3f, 0.2f) },
            { "Minimal Whistle", echo (quarterDotted, 0.4f, 0.25f) + space (hall, 0.6f, 0.25f) },
            { "Hollow Square", chorus (chorusI, 0.4f) + echo (eighthDotted, 0.3f, 0.2f) },
            { "Acid Line", echo (eighthDotted, 0.45f, 0.2f) },
            { "Neon Pluck", echo (eighthDotted, 0.4f, 0.3f) + space (hall, 0.6f, 0.25f) },
            { "Minimal Blip", echo (eighthTriplet8, 0.35f, 0.25f) + space (room, 0.4f, 0.2f) },
            { "Glass Pluck", space (plate, 0.6f, 0.3f) + echo (quarter4, 0.3f, 0.2f) },
            { "Electro Stab", space (room, 0.3f, 0.2f) + echo (eighth8, 0.25f, 0.15f) },
            { "Dream Keys", chorus (chorusII, 0.5f) + space (hall, 0.6f, 0.3f) },
            { "Bell Tower", space (hall, 0.8f, 0.35f) },
            { "FM Piano", chorus (chorusI, 0.4f) + space (room, 0.5f, 0.2f) },
            { "Digital Keys", chorus (chorusI, 0.35f) + space (plate, 0.5f, 0.2f) },
            { "Miami Brass", chorus (chorusI, 0.3f) + space (hall, 0.55f, 0.25f) },
            { "Stab Brass", space (room, 0.4f, 0.2f) },
            { "Soft Horns", space (hall, 0.6f, 0.3f) },
            { "Arp Neon", echo (eighthDotted, 0.4f, 0.3f) + chorus (chorusI, 0.3f) },
            { "Minimal Tick", echo (sixteenth16, 0.45f, 0.3f) + space (room, 0.3f, 0.15f) },
            { "Electro Arp", echo (eighth8, 0.35f, 0.25f) },
            { "Rising Siren", space (hall, 0.8f, 0.4f) + echo (quarter4, 0.5f, 0.3f) },
            { "Noise Sweep", space (hall, 0.7f, 0.4f) },
            { "Laser Zap", echo (eighthDotted, 0.5f, 0.3f) + space (plate, 0.5f, 0.2f) },
            { "Robot Talk", echo (sixteenth16, 0.3f, 0.2f) },
            { "Dark Drone", space (hall, 0.9f, 0.45f) + chorus (chorusWide, 0.4f) },
        };

        for (auto& preset : list)
            if (const auto found = effects.find (preset.name); found != effects.end())
                preset.values = preset.values + found->second;

        for (auto& preset : moreSounds())
            list.push_back (std::move (preset));

        return list;
        }();

        return presets;
    }

    //==============================================================================

    void apply (SolSynthProcessor& synth, const Patch& patch, const juce::String& name, const juce::String& category)
    {
        for (auto* parameter : synth.getParameters())
        {
            auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter);

            if (ranged == nullptr)
                continue;

            const auto found = patch.find (ranged->paramID);
            const auto normalised = found != patch.end() ? ranged->convertTo0to1 (found->second) : ranged->getDefaultValue();

            if (std::abs (normalised - ranged->getValue()) > 1.0e-7f)
            {
                ranged->beginChangeGesture();
                ranged->setValueNotifyingHost (normalised);
                ranged->endChangeGesture();
            }
        }

        synth.parameters.state.setProperty (nameProperty, name, nullptr);
        synth.parameters.state.setProperty (categoryProperty, category, nullptr);
    }

    Patch current (const SolSynthProcessor& synth)
    {
        Patch patch;

        for (auto* parameter : synth.getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter))
                patch[ranged->paramID] = ranged->convertFrom0to1 (ranged->getValue());

        return patch;
    }

    juce::String nameOf (const SolSynthProcessor& synth)     { return synth.parameters.state.getProperty (nameProperty).toString(); }
    juce::String categoryOf (const SolSynthProcessor& synth) { return synth.parameters.state.getProperty (categoryProperty).toString(); }

    //==============================================================================
    // GENERATE: gli ingredienti pescati dentro i confini della categoria

    Patch generate (const juce::String& wanted, juce::Random& random, juce::String& name)
    {
        const auto category = categories().contains (wanted) ? wanted : juce::String ("Pad");
        Patch p;
        name = nameFor (random, category);

        auto secondOscillator = [&] (std::initializer_list<int> semitones, float low, float high)
        {
            p["osc2Level"] = between (random, low, high);
            p["osc2Wave"] = (float) pick (random, { saw, square, sine, triangle });
            p["osc2Semitones"] = (float) pick (random, semitones);
            p["osc2Cents"] = between (random, -12.0f, 12.0f);
        };

        auto wavetable = [&]
        {
            p["waveform"] = table;
            p["osc1Table"] = (float) random.nextInt (8);
            p["osc1Position"] = between (random, 0.0f, 0.7f);
        };

        auto filter = [&] (std::initializer_list<int> types, float low, float high, float maxReso, float envLow, float envHigh)
        {
            p["filterType"] = (float) pick (random, types);
            p["cutoff"] = logBetween (random, low, high);
            p["resonance"] = between (random, 0.0f, maxReso);
            p["filterEnv"] = between (random, envLow, envHigh);
        };

        auto lfo = [&] (const char* prefix, std::initializer_list<int> targets, float low, float high, bool synced)
        {
            const juce::String name2 (prefix);
            p[name2 + "On"] = 1.0f;
            p[name2 + "Shape"] = (float) random.nextInt (5);
            p[name2 + "Sync"] = synced ? 1.0f : 0.0f;
            p[name2 + "Retrig"] = synced ? 0.0f : 1.0f;
            p[name2 + "Division"] = (float) pick (random, { twoBars, whole, half, quarter, eighth, sixteenth });
            p[name2 + "Rate"] = logBetween (random, 0.1f, 8.0f);
            p[name2 + "Amount"] = between (random, low, high) * (chance (random, 0.2f) ? -1.0f : 1.0f);
            p[name2 + "Target"] = (float) pick (random, targets);
        };

        auto vibrato = [&]
        {
            p["lfo2On"] = 1.0f;
            p["lfo2Shape"] = 1.0f;
            p["lfo2Rate"] = between (random, 4.5f, 6.5f);
            p["lfo2Delay"] = between (random, 0.2f, 0.7f);
            p["lfo2Amount"] = between (random, 0.02f, 0.06f);
            p["lfo2Target"] = (float) pitch;
        };

        switch (categories().indexOf (category))
        {
            case 0: // Pad: tante copie, lento, largo
                p["waveform"] = (float) pick (random, { saw, saw, triangle, square });
                if (chance (random, 0.3f)) wavetable();
                p["unison"] = (float) (3 + random.nextInt (5));
                p["detune"] = between (random, 0.15f, 0.45f);
                if (chance (random, 0.5f)) secondOscillator ({ 12, 7, 0, -12 }, 0.2f, 0.5f);
                filter ({ lp24, lp12 }, 800.0f, 4000.0f, 0.35f, 0.0f, 0.4f);
                p["filterAttack"] = between (random, 0.2f, 1.5f);
                p["filterDecay"] = between (random, 1.0f, 3.0f);
                p["filterSustain"] = between (random, 0.4f, 0.8f);
                p["attack"] = between (random, 0.3f, 1.5f);
                p["decay"] = between (random, 1.0f, 3.0f);
                p["sustain"] = between (random, 0.6f, 1.0f);
                p["release"] = between (random, 1.5f, 4.0f);
                if (chance (random, 0.6f)) lfo ("lfo1", { cutoff, position1, detuneTarget, pan }, 0.1f, 0.35f, chance (random, 0.6f));
                p["width"] = between (random, 0.7f, 1.0f);
                p["volume"] = 0.55f;
                break;

            case 1: // Bass: un'ottava sotto, corto, il filtro che si chiude
                p["waveform"] = (float) pick (random, { saw, square, sine, triangle });
                p["osc1Octave"] = -1.0f;
                if (chance (random, 0.5f)) p["sub"] = between (random, 0.2f, 0.6f);
                if (chance (random, 0.6f)) p["voiceMode"] = (float) pick (random, { mono, legato });
                p["glide"] = chance (random, 0.4f) ? between (random, 0.02f, 0.1f) : 0.0f;
                filter ({ lp24 }, 200.0f, 900.0f, 0.6f, 0.2f, 0.7f);
                p["filterDecay"] = between (random, 0.08f, 0.4f);
                p["filterSustain"] = between (random, 0.0f, 0.3f);
                p["attack"] = between (random, 0.001f, 0.01f);
                p["decay"] = between (random, 0.15f, 0.6f);
                p["sustain"] = between (random, 0.3f, 0.9f);
                p["release"] = between (random, 0.05f, 0.25f);
                p["drive"] = between (random, 0.0f, 0.4f);
                p["volume"] = 0.65f;
                break;

            case 2: // Lead: davanti, con il vibrato e il glide
                p["waveform"] = (float) pick (random, { saw, square, saw });
                if (chance (random, 0.2f)) wavetable();
                p["unison"] = (float) (1 + random.nextInt (3));
                p["detune"] = between (random, 0.1f, 0.25f);
                if (chance (random, 0.7f)) secondOscillator ({ 7, 12, 0, 5 }, 0.3f, 0.6f);
                if (chance (random, 0.25f)) p["osc2Sync"] = 1.0f;
                if (chance (random, 0.6f)) p["voiceMode"] = (float) legato;
                p["glide"] = between (random, 0.03f, 0.12f);
                filter ({ lp24, lp12 }, 2000.0f, 7000.0f, 0.4f, 0.1f, 0.4f);
                if (chance (random, 0.6f)) vibrato();
                p["attack"] = between (random, 0.005f, 0.05f);
                p["sustain"] = between (random, 0.7f, 1.0f);
                p["release"] = between (random, 0.2f, 0.6f);
                p["volume"] = 0.5f;
                break;

            case 3: // Pluck: un colpo che si spegne
                p["waveform"] = (float) pick (random, { saw, square, triangle, sine });
                if (chance (random, 0.3f)) wavetable();
                p["unison"] = (float) (1 + random.nextInt (3));
                filter ({ lp24 }, 400.0f, 2000.0f, 0.4f, 0.4f, 0.8f);
                p["filterDecay"] = between (random, 0.1f, 0.4f);
                p["filterSustain"] = 0.0f;
                p["attack"] = 0.001f;
                p["decay"] = between (random, 0.15f, 0.6f);
                p["sustain"] = 0.0f;
                p["release"] = between (random, 0.1f, 0.5f);
                p["volume"] = 0.6f;
                break;

            case 4: // Keys: morbido, con l'ottava sopra o un po' di FM
                p["waveform"] = (float) pick (random, { triangle, sine, triangle });
                if (chance (random, 0.3f)) wavetable();
                if (chance (random, 0.5f))
                {
                    secondOscillator ({ 12, 19, 24 }, 0.2f, 0.5f);
                    p["osc2Wave"] = (float) sine;
                }
                else
                {
                    p["osc2Wave"] = (float) sine;
                    p["osc2Semitones"] = 12.0f;
                    p["fm"] = between (random, 0.1f, 0.4f);
                }

                filter ({ lp12 }, 3000.0f, 6000.0f, 0.2f, 0.1f, 0.3f);
                p["attack"] = 0.002f;
                p["decay"] = between (random, 0.8f, 2.0f);
                p["sustain"] = between (random, 0.1f, 0.4f);
                p["release"] = between (random, 0.5f, 1.2f);
                p["velocity"] = 0.6f;
                p["volume"] = 0.65f;
                break;

            case 5: // Brass: le seghe, il filtro che si apre
                p["waveform"] = (float) saw;
                p["unison"] = (float) (2 + random.nextInt (2));
                p["detune"] = between (random, 0.1f, 0.25f);
                secondOscillator ({ 0 }, 0.3f, 0.6f);
                p["osc2Wave"] = (float) saw;
                p["osc2Cents"] = between (random, 5.0f, 12.0f);
                filter ({ lp24 }, 600.0f, 1500.0f, 0.2f, 0.35f, 0.6f);
                p["filterAttack"] = between (random, 0.03f, 0.15f);
                p["filterDecay"] = between (random, 0.3f, 0.7f);
                p["filterSustain"] = between (random, 0.3f, 0.5f);
                p["attack"] = between (random, 0.03f, 0.1f);
                p["sustain"] = between (random, 0.7f, 0.9f);
                p["release"] = between (random, 0.2f, 0.4f);
                p["volume"] = 0.5f;
                break;

            case 6: // Arp: cortissimo, che si muove a tempo
                p["waveform"] = (float) pick (random, { square, saw, triangle });
                filter ({ lp24 }, 1000.0f, 4000.0f, 0.5f, 0.2f, 0.5f);
                p["filterDecay"] = between (random, 0.05f, 0.2f);
                p["filterSustain"] = 0.0f;
                p["attack"] = 0.001f;
                p["decay"] = between (random, 0.08f, 0.25f);
                p["sustain"] = 0.0f;
                p["release"] = between (random, 0.05f, 0.2f);
                if (chance (random, 0.5f)) lfo ("lfo1", { cutoff, position1, pulse }, 0.15f, 0.35f, true);
                p["volume"] = 0.55f;
                break;

            case 8: // Lab: un suono di base, poi due o tre cose strane del laboratorio
            {
                p["waveform"] = (float) pick (random, { saw, square, sine, triangle, sine });
                if (chance (random, 0.35f)) wavetable();
                if (chance (random, 0.4f)) secondOscillator ({ 12, 19, 24, 7, 14 }, 0.2f, 0.5f);
                if (chance (random, 0.3f)) p["fm"] = between (random, 0.1f, 0.4f);

                // Che cosa diventa: un colpo, un pad, una tastiera, un basso
                switch (random.nextInt (4))
                {
                    case 0:
                        p["attack"] = 0.001f; p["decay"] = between (random, 0.15f, 1.2f); p["sustain"] = 0.0f; p["release"] = between (random, 0.1f, 1.0f);
                        break;
                    case 1:
                        p["attack"] = between (random, 0.3f, 1.5f); p["sustain"] = between (random, 0.7f, 1.0f); p["release"] = between (random, 1.0f, 3.5f);
                        p["unison"] = (float) (2 + random.nextInt (4));
                        break;
                    case 2:
                        p["attack"] = 0.002f; p["decay"] = between (random, 0.6f, 1.8f); p["sustain"] = between (random, 0.1f, 0.4f); p["release"] = between (random, 0.4f, 1.2f);
                        break;
                    default:
                        p["osc1Octave"] = -1.0f; p["voiceMode"] = (float) mono; p["decay"] = between (random, 0.2f, 0.5f); p["sustain"] = between (random, 0.3f, 0.8f);
                        p["release"] = between (random, 0.05f, 0.2f);
                        filter ({ lp24 }, 250.0f, 900.0f, 0.6f, 0.3f, 0.7f);
                        p["filterSustain"] = 0.0f;
                        p["filterDecay"] = between (random, 0.08f, 0.3f);
                        break;
                }

                if (p.count ("filterType") == 0 && chance (random, 0.6f))
                    filter ({ lp24, lp12, bp }, 800.0f, 5000.0f, 0.6f, 0.0f, 0.4f);

                // Le cose strane: almeno due
                auto used = 0;

                while (used < 2)
                {
                    if (chance (random, 0.45f))
                    {
                        p["tuningOn"] = 1.0f;
                        p["scale"] = (float) pick (random, { justTuning, quarterTones, nineteenTone, slendroScale, pelogScale, brokenTuning, brokenTuning });
                        p["spread"] = between (random, 0.3f, 0.9f);
                        p["drift"] = chance (random, 0.6f) ? between (random, 0.1f, 0.5f) : 0.0f;
                        ++used;
                    }

                    if (chance (random, 0.5f))
                    {
                        p["tapeOn"] = 1.0f;
                        p["wow"] = between (random, 0.1f, 0.9f);
                        p["flutter"] = between (random, 0.0f, 0.6f);
                        p["age"] = between (random, 0.1f, 0.9f);
                        ++used;
                    }

                    if (chance (random, 0.4f))
                    {
                        p["foldOn"] = 1.0f;
                        p["fold"] = between (random, 0.15f, 0.7f);
                        p["foldShape"] = between (random, 0.2f, 0.8f);
                        ++used;

                        if (chance (random, 0.5f))
                            lfo ("lfo1", { foldTarget }, 0.2f, 0.5f, chance (random, 0.5f));
                    }

                    if (chance (random, 0.4f))
                    {
                        p["crushOn"] = 1.0f;
                        p["bits"] = between (random, 3.0f, 10.0f);
                        p["crushRate"] = between (random, 0.0f, 0.6f);
                        p["crushMix"] = between (random, 0.5f, 1.0f);
                        ++used;
                    }

                    if (chance (random, 0.4f))
                    {
                        p["chaosOn"] = 1.0f;
                        p["chaos"] = between (random, 0.15f, 0.6f);
                        p["glitch"] = chance (random, 0.5f) ? between (random, 0.1f, 0.5f) : 0.0f;
                        p["chaosPitch"] = chance (random, 0.6f) ? 1.0f : 0.0f;
                        p["chaosCutoff"] = 1.0f;
                        p["chaosWave"] = chance (random, 0.4f) ? 1.0f : 0.0f;
                        p["chaosPan"] = chance (random, 0.5f) ? 1.0f : 0.0f;
                        ++used;
                    }
                }

                p["velocity"] = 0.7f;
                p["volume"] = 0.55f;
                break;
            }

            default: // FX: tutto può succedere
                p["waveform"] = (float) pick (random, { saw, square, sine, triangle });
                if (chance (random, 0.5f)) wavetable();
                if (chance (random, 0.4f)) p["noise"] = between (random, 0.1f, 0.6f);
                if (chance (random, 0.3f)) { secondOscillator ({ 7, 12, 19, -5 }, 0.4f, 0.8f); p["osc2Ring"] = 1.0f; }
                else if (chance (random, 0.3f)) { secondOscillator ({ 12, 24 }, 0.5f, 0.8f); p["osc2Sync"] = 1.0f; }

                if (chance (random, 0.5f))
                {
                    p["modEnvOn"] = 1.0f;
                    p["modEnvAmount"] = between (random, 0.3f, 0.9f) * (chance (random, 0.4f) ? -1.0f : 1.0f);
                    p["modEnvDecay"] = logBetween (random, 0.1f, 1.5f);
                    p["modEnvTarget"] = (float) pick (random, { pitch, cutoff, position1, osc2Pitch });
                }
                else
                {
                    lfo ("lfo1", { pitch, cutoff, position1, pan, volume }, 0.3f, 0.8f, chance (random, 0.5f));
                }

                filter ({ lp24, bp, lp12 }, 500.0f, 6000.0f, 0.7f, -0.3f, 0.5f);
                p["attack"] = logBetween (random, 0.001f, 1.0f);
                p["sustain"] = between (random, 0.0f, 1.0f);
                p["release"] = logBetween (random, 0.1f, 3.0f);
                p["volume"] = 0.5f;
                break;
        }

        // Gli effetti, come piacciono alla categoria (i bassi restano asciutti)
        auto addSpace = [&] (std::initializer_list<int> types, float low, float high, float mix)
        {
            p = p + space (pick (random, types), between (random, low, high), mix * between (random, 0.7f, 1.2f));
        };

        auto addEcho = [&] (float mix)
        {
            p = p + echo (pick (random, { quarterDotted, quarter4, eighthDotted, eighthDotted, eighth8, eighthTriplet8, sixteenth16 }),
                          between (random, 0.25f, 0.5f), mix * between (random, 0.7f, 1.2f));
        };

        switch (categories().indexOf (category))
        {
            case 0: // Pad
                if (chance (random, 0.6f))
                    p = p + chorus (pick (random, { chorusI, chorusII, chorusWide }), 0.5f);

                addSpace ({ hall }, 0.5f, 0.9f, 0.35f);
                break;

            case 1: // Bass
                if (chance (random, 0.15f))
                    p = p + chorus (chorusI, 0.25f);

                break;

            case 2: // Lead
            case 3: // Pluck
                if (chance (random, 0.65f))
                    addEcho (0.24f);

                if (chance (random, 0.55f))
                    addSpace ({ room, plate, hall }, 0.3f, 0.7f, 0.2f);

                break;

            case 4: // Keys
                if (chance (random, 0.6f))
                    p = p + chorus (pick (random, { chorusI, chorusII }), 0.4f);

                addSpace ({ room, plate, hall }, 0.4f, 0.7f, 0.22f);
                break;

            case 5: // Brass
                addSpace ({ room, hall }, 0.4f, 0.6f, 0.22f);
                break;

            case 6: // Arp
                if (chance (random, 0.7f))
                    addEcho (0.25f);

                break;

            default: // FX e Lab
                if (chance (random, 0.6f))
                    addEcho (0.3f);

                if (chance (random, 0.7f))
                    addSpace ({ plate, hall }, 0.5f, 0.9f, 0.35f);

                break;
        }

        return p;
    }

    //==============================================================================
    // MUTATE: i numeri si spostano (di più con più Amount), ogni tanto cambia qualcosa di intero

    Patch mutate (const Patch& patch, float amount, juce::Random& random)
    {
        auto p = patch;
        const auto a = juce::jlimit (0.0f, 1.0f, amount);

        // In ottave (frequenze e tempi) o di poco (le quantità da 0 a 1)
        auto octaves = [&] (const char* id, float range, float low, float high)
        {
            if (const auto found = p.find (id); found != p.end() && found->second > 0.0f)
                found->second = juce::jlimit (low, high, found->second * std::pow (2.0f, gaussian (random) * range * a));
        };

        auto nudge = [&] (const char* id, float spread, float low, float high, bool onlyIfOn = true)
        {
            if (const auto found = p.find (id); found != p.end() && (! onlyIfOn || std::abs (found->second) > 0.0001f))
                found->second = juce::jlimit (low, high, found->second + gaussian (random) * spread * a);
        };

        octaves ("cutoff", 1.5f, 40.0f, 18000.0f);
        nudge ("resonance", 0.2f, 0.0f, 0.9f, false);
        nudge ("filterEnv", 0.3f, -1.0f, 1.0f);
        octaves ("attack", 1.0f, 0.001f, 5.0f);
        octaves ("decay", 1.0f, 0.001f, 5.0f);
        nudge ("sustain", 0.2f, 0.0f, 1.0f);
        octaves ("release", 1.0f, 0.001f, 10.0f);
        octaves ("filterDecay", 1.0f, 0.001f, 5.0f);
        nudge ("detune", 0.15f, 0.0f, 1.0f);
        nudge ("osc2Level", 0.2f, 0.0f, 1.0f);
        nudge ("osc2Cents", 15.0f, -100.0f, 100.0f);
        nudge ("fm", 0.2f, 0.0f, 1.0f);
        nudge ("sub", 0.2f, 0.0f, 1.0f);
        nudge ("noise", 0.15f, 0.0f, 1.0f);
        nudge ("drive", 0.15f, 0.0f, 1.0f);
        nudge ("osc1Position", 0.2f, 0.0f, 1.0f, false);
        nudge ("pulseWidth", 0.15f, 0.05f, 0.95f, false);

        for (const auto* prefix : { "lfo1", "lfo2" })
        {
            const juce::String name (prefix);

            if (p[name + "On"] < 0.5f)
                continue;

            nudge ((name + "Amount").toRawUTF8(), 0.2f, -1.0f, 1.0f);
            octaves ((name + "Rate").toRawUTF8(), 1.0f, 0.05f, 40.0f);
        }

        nudge ("modEnvAmount", 0.2f, -1.0f, 1.0f);
        octaves ("modEnvDecay", 1.0f, 0.005f, 5.0f);

        // LAB e FX: si spostano solo quelli accesi
        auto whenOn = [&] (const char* onId, std::initializer_list<std::tuple<const char*, float, float, float>> values)
        {
            if (p[onId] < 0.5f)
                return;

            for (const auto& [id, spread, low, high] : values)
                nudge (id, spread, low, high, false);
        };

        whenOn ("tuningOn", { { "drift", 0.15f, 0.0f, 1.0f }, { "spread", 0.2f, 0.0f, 1.0f } });
        whenOn ("tapeOn", { { "wow", 0.2f, 0.0f, 1.0f }, { "flutter", 0.15f, 0.0f, 1.0f }, { "age", 0.2f, 0.0f, 1.0f } });
        whenOn ("foldOn", { { "fold", 0.2f, 0.0f, 1.0f }, { "foldShape", 0.2f, 0.0f, 1.0f } });
        whenOn ("crushOn", { { "bits", 2.5f, 1.0f, 16.0f }, { "crushRate", 0.15f, 0.0f, 1.0f } });
        whenOn ("chaosOn", { { "chaos", 0.15f, 0.0f, 1.0f }, { "glitch", 0.15f, 0.0f, 1.0f } });
        whenOn ("delayOn", { { "delayFeedback", 0.12f, 0.0f, 0.8f }, { "delayMix", 0.08f, 0.0f, 0.6f } });
        whenOn ("spaceOn", { { "spaceSize", 0.15f, 0.0f, 1.0f }, { "spaceMix", 0.08f, 0.0f, 0.7f } });
        whenOn ("chorusOn", { { "chorusMix", 0.12f, 0.0f, 1.0f } });

        if (p["tuningOn"] >= 0.5f && chance (random, a * 0.25f))
            p["scale"] = (float) (1 + random.nextInt (6));

        // Più Amount, più spesso cambia anche qualcosa di intero
        if (chance (random, a * 0.3f))
            p["waveform"] = (float) random.nextInt (5);

        if (p["osc2Level"] > 0.0f && chance (random, a * 0.3f))
            p["osc2Semitones"] = (float) pick (random, { 0, 5, 7, 12, -12, 19 });

        if (p["unison"] > 1.0f && chance (random, a * 0.3f))
            p["unison"] = (float) juce::jlimit (2, 7, juce::roundToInt (p["unison"]) + pick (random, { -2, -1, 1, 2 }));

        if (p["lfo1On"] >= 0.5f && chance (random, a * 0.3f))
            p["lfo1Shape"] = (float) random.nextInt (5);

        return p;
    }
}
