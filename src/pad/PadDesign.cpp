#include "PadDesign.h"
#include "SolPadProcessor.h"
#include <map>

namespace PadDesign
{
    namespace
    {
        // Come è fatto uno stile: fra che cosa scegliere e fra quali valori
        struct Recipe
        {
            std::vector<int> tables, analogShapes, textures, depthOctaves;
            juce::Range<float> cutoff, attack, release, depthLevel, textureLevel, detune;
            juce::Range<int> unison;
            float analogChance = 0.7f, warpMax = 0.15f, delayChance = 0.25f, chorusChance = 0.7f, orbitMax = 0.5f;
            float octaveUpChance = 0.15f, fifthChance = 0.2f;
            int spaceType = 2;
            juce::Range<float> spaceSize { 0.75f, 1.0f };
        };

        const std::map<juce::String, Recipe>& recipes()
        {
            // Le tabelle: 0 Ghosts, 1 Abyss, 2 Glass Choir, 3 Cold Organ, 4 Dead Signal, 5 Ash Bells, 6 Drowned Choir,
            // 7 Iron Lung, 8 Night Ferry, 9 Sea of Glass, 10 Static Saints, 11 Void Strings.
            // B: 0 saw, 1 square, 2 triangle, 3 sine, 4 saw + square. C: 0 Breath, 1 Wind, 2 Tape, 3 Rain, 4 Ocean
            static const std::map<juce::String, Recipe> list {
                { "Dark", { { 1, 0, 6, 11, 9 }, { 0, 1, 2 }, { 4, 1, 2 }, { -1, -2 }, { 700.0f, 2200.0f }, { 0.8f, 3.5f }, { 3.0f, 8.0f },
                            { 0.35f, 0.6f }, { 0.12f, 0.35f }, { 0.25f, 0.5f }, { 3, 7 } } },
                { "Deep", { { 1, 3, 8, 6 }, { 1, 2, 3 }, { 4, 0 }, { -2 }, { 450.0f, 1500.0f }, { 1.5f, 5.0f }, { 4.0f, 10.0f },
                            { 0.5f, 0.7f }, { 0.15f, 0.4f }, { 0.2f, 0.4f }, { 3, 5 } } },
                { "Warm", { { 8, 3, 11 }, { 0, 0, 4 }, { 2, 0 }, { -1 }, { 1500.0f, 4000.0f }, { 0.4f, 2.0f }, { 2.0f, 5.0f },
                            { 0.3f, 0.5f }, { 0.1f, 0.25f }, { 0.3f, 0.5f }, { 5, 7 }, 0.95f, 0.1f, 0.2f, 1.0f } },
                { "Alien", { { 7, 4, 0, 10 }, { 1, 4, 3 }, { 1, 3 }, { -1, -2 }, { 900.0f, 3000.0f }, { 0.5f, 3.0f }, { 3.0f, 8.0f },
                             { 0.25f, 0.5f }, { 0.2f, 0.45f }, { 0.2f, 0.6f }, { 3, 7 }, 0.5f, 0.6f, 0.35f, 0.5f, 0.8f } },
                { "Cinematic", { { 11, 3, 2, 9 }, { 0, 2 }, { 1, 0, 4 }, { -1, -2 }, { 1800.0f, 5000.0f }, { 2.0f, 6.0f }, { 4.0f, 10.0f },
                                 { 0.35f, 0.55f }, { 0.1f, 0.25f }, { 0.35f, 0.55f }, { 7, 9 }, 0.8f, 0.1f, 0.25f, 0.8f } },
                { "Lab", { { 4, 10, 7, 5, 0 }, { 0, 1, 2, 3, 4 }, { 0, 1, 2, 3, 4 }, { -1, -2, 0 }, { 600.0f, 6000.0f }, { 0.05f, 3.0f },
                           { 1.0f, 8.0f }, { 0.2f, 0.5f }, { 0.15f, 0.45f }, { 0.1f, 0.8f }, { 1, 9 }, 0.6f, 0.8f, 0.4f, 0.5f, 1.0f } },
                { "Glass", { { 5, 9, 2 }, { 3, 2 }, { 0, 3 }, { -1 }, { 3000.0f, 9000.0f }, { 0.3f, 2.0f }, { 3.0f, 9.0f },
                             { 0.2f, 0.35f }, { 0.08f, 0.2f }, { 0.15f, 0.35f }, { 3, 5 }, 0.6f, 0.2f, 0.35f, 0.6f, 0.4f, 0.6f, 0.1f, 1 } },
                { "Choir", { { 2, 6, 0 }, { 2, 3 }, { 0 }, { -1 }, { 1500.0f, 4500.0f }, { 1.0f, 3.5f }, { 3.0f, 7.0f },
                             { 0.3f, 0.45f }, { 0.15f, 0.3f }, { 0.2f, 0.4f }, { 5, 7 }, 0.5f, 0.15f, 0.2f, 0.7f } },
                { "Synthwave", { { 8, 11 }, { 0, 4 }, { 2 }, { -1 }, { 2500.0f, 5500.0f }, { 0.2f, 1.5f }, { 1.5f, 4.0f },
                                 { 0.3f, 0.45f }, { 0.05f, 0.15f }, { 0.4f, 0.6f }, { 7, 9 }, 1.0f, 0.1f, 0.6f, 1.0f, 0.3f } },
                { "Ambient", { { 9, 8, 2, 5 }, { 3, 2, 0 }, { 3, 4, 0 }, { -1, -2 }, { 1500.0f, 5000.0f }, { 1.5f, 5.0f }, { 5.0f, 12.0f },
                               { 0.3f, 0.5f }, { 0.2f, 0.4f }, { 0.25f, 0.45f }, { 3, 7 }, 0.6f, 0.2f, 0.6f, 0.6f, 0.9f } } };
            return list;
        }

        float between (juce::Random& random, juce::Range<float> range)
        {
            return range.getStart() + random.nextFloat() * range.getLength();
        }

        // Un tempo lungo più spesso vicino all'inizio (la scala è a orecchio)
        float betweenSkewed (juce::Random& random, juce::Range<float> range)
        {
            return range.getStart() * std::pow (range.getEnd() / std::max (0.001f, range.getStart()), random.nextFloat());
        }

        int pick (juce::Random& random, const std::vector<int>& choices)
        {
            return choices[(size_t) random.nextInt ((int) choices.size())];
        }

        bool chance (juce::Random& random, float probability)
        {
            return random.nextFloat() < probability;
        }
    }

    const juce::StringArray& styles()
    {
        static const juce::StringArray list { "Dark", "Deep", "Warm", "Alien", "Cinematic", "Lab", "Glass", "Choir", "Synthwave", "Ambient" };
        return list;
    }

    Values generate (const juce::String& style, juce::Random& random)
    {
        const auto found = recipes().find (style);
        const auto& r = found != recipes().end() ? found->second : recipes().at ("Dark");
        const auto restless = style == "Alien" || style == "Lab"; // LFO più veloci e strani
        Values v;
        auto add = [&v] (const char* id, float value) { v.emplace_back (id, value); };

        // A · WAVE
        add ("aTable", (float) pick (random, r.tables));
        add ("aPosition", random.nextFloat());
        add ("aSweep", chance (random, 0.75f) ? between (random, { -0.5f, 0.8f }) : 0.0f);
        add ("aSweepTime", betweenSkewed (random, { 3.0f, 20.0f }));
        add ("aWarp", chance (random, 0.4f) ? random.nextFloat() * r.warpMax : 0.0f);
        add ("aLevel", between (random, { 0.6f, 0.9f }));
        add ("aPan", between (random, { -0.15f, 0.15f }));

        // B · ANALOG
        add ("bOn", chance (random, r.analogChance) ? 1.0f : 0.0f);
        add ("bShape", (float) pick (random, r.analogShapes));
        add ("bLevel", between (random, { 0.25f, 0.6f }));
        add ("bOctave", chance (random, r.octaveUpChance) ? 1.0f : chance (random, 0.2f) ? -1.0f : 0.0f);
        add ("bFine", between (random, { 0.0f, 12.0f }));
        add ("bDrift", between (random, { 0.15f, 0.6f }));
        add ("bPulse", between (random, { 0.2f, 0.8f }));
        add ("bPan", between (random, { -0.2f, 0.2f }));

        // C · TEXTURE
        add ("cType", (float) pick (random, r.textures));
        add ("cLevel", between (random, r.textureLevel));
        add ("cTone", between (random, { -0.6f, 0.4f }));
        add ("cMotion", between (random, { 0.2f, 0.8f }));
        add ("cKey", between (random, { 0.3f, 0.95f }));

        // D · DEPTH
        add ("dOctave", (float) pick (random, r.depthOctaves));
        add ("dShape", (float) random.nextInt (3));
        add ("dLevel", between (random, r.depthLevel));
        add ("dFifth", chance (random, r.fifthChance) ? between (random, { 0.2f, 0.5f }) : 0.0f);
        add ("dWarmth", between (random, { 0.1f, 0.5f }));

        // UNISON, FILTER, AMP
        add ("unison", (float) (r.unison.getStart() + random.nextInt (r.unison.getLength() + 1)));
        add ("detune", between (random, r.detune));
        add ("spread", between (random, { 0.6f, 1.0f }));
        add ("filterType", chance (random, 0.85f) ? 0.0f : 1.0f);
        add ("cutoff", betweenSkewed (random, r.cutoff));
        add ("resonance", between (random, { 0.1f, 0.45f }));
        add ("filterEnv", between (random, { 0.0f, 0.4f }));
        add ("keyTrack", between (random, { 0.2f, 0.6f }));
        add ("attack", betweenSkewed (random, r.attack));
        add ("decay", between (random, { 1.0f, 4.0f }));
        add ("sustain", between (random, { 0.7f, 1.0f }));
        add ("release", betweenSkewed (random, r.release));

        // BLEND
        add ("blendX", between (random, { 0.2f, 0.8f }));
        add ("blendY", between (random, { 0.2f, 0.8f }));
        add ("orbitSize", chance (random, 0.7f) ? random.nextFloat() * r.orbitMax : 0.0f);
        add ("orbitRate", betweenSkewed (random, { 0.02f, restless ? 0.6f : 0.2f }));

        // MOTION: LFO 1 lento sul suono, LFO 2 libero su un dettaglio
        static const std::vector<int> slowTargets { 0, 0, 5, 6, 2 }; // A Position (due volte), Blend X, Blend Y, Cutoff
        add ("lfo1Shape", (float) pick (random, restless ? std::vector<int> { 4, 5, 3, 1 } : std::vector<int> { 0, 1, 4, 5 }));
        add ("lfo1Sync", 1.0f);
        add ("lfo1Division", (float) (restless ? 2 + random.nextInt (4) : 4 + random.nextInt (6)));
        add ("lfo1Amount", between (random, { 0.15f, 0.5f }));
        add ("lfo1Target", (float) pick (random, slowTargets));

        const auto detail = pick (random, { 2, 1, 14, 11, 4 }); // Cutoff, A Warp, C Tone, Pan, Pitch
        add ("lfo2Shape", (float) pick (random, { 4, 5, 0 }));
        add ("lfo2Sync", 0.0f);
        add ("lfo2Rate", betweenSkewed (random, { 0.05f, restless ? 4.0f : 0.5f }));
        add ("lfo2Amount", detail == 4 ? between (random, { 0.01f, restless ? 0.15f : 0.04f }) : between (random, { 0.05f, 0.3f }));
        add ("lfo2Target", (float) detail);

        // EFFECTS
        add ("chorusOn", chance (random, r.chorusChance) ? 1.0f : 0.0f);
        add ("chorusMode", (float) random.nextInt (4));
        add ("chorusMix", between (random, { 0.25f, 0.45f }));
        add ("delayOn", chance (random, r.delayChance) ? 1.0f : 0.0f);
        add ("delayDivision", (float) random.nextInt (6));
        add ("delayFeedback", between (random, { 0.3f, 0.6f }));
        add ("delayMix", between (random, { 0.15f, 0.3f }));
        add ("spaceOn", 1.0f);
        add ("spaceType", (float) r.spaceType);
        add ("spaceSize", between (random, r.spaceSize));
        add ("spaceDamp", between (random, { 0.3f, 0.6f }));
        add ("spaceMix", between (random, { 0.3f, 0.55f }));

        // EVOLVE, ogni tanto (più spesso nei pad da film e d'ambiente): un viaggio lento su due bersagli
        if (chance (random, style == "Cinematic" || style == "Ambient" ? 0.6f : 0.3f))
        {
            static const std::vector<int> journeys { 0, 2, 5, 6, 16, 19, 21 }; // A Position, Cutoff, Blend X/Y, Shimmer, Dark, Air
            add ("evolveOn", 1.0f);
            add ("evolveLength", (float) (1 + random.nextInt (3)));
            add ("evolveShape", (float) random.nextInt (4));
            add ("evolveTarget1", (float) pick (random, journeys));
            add ("evolveAmount1", between (random, { 0.25f, 0.6f }) * (chance (random, 0.25f) ? -1.0f : 1.0f));
            add ("evolveTarget2", (float) pick (random, journeys));
            add ("evolveAmount2", between (random, { 0.2f, 0.5f }));
            add ("evolveAmount3", 0.0f);
            add ("evolveAmount4", 0.0f);
        }

        return v;
    }

    Values mutate (const SolPadProcessor& pad, float amount, juce::Random& random)
    {
        amount = juce::jlimit (0.0f, 1.0f, amount);
        static const juce::StringArray fixed { "solo", "voiceMode", "chord", "hold", "volume", "lfo1Sync", "lfo2Sync", "delaySync",
                                               "mDark", "mDepth", "mMotion", "mDrift", "mAir", "mSpace", "mShimmer", "mFreeze",
                                               "evolveStart" };
        static const juce::StringArray switchable { "aTable", "bShape", "cType", "dShape", "lfo1Shape", "lfo2Shape", "lfo1Target",
                                                    "lfo2Target", "chorusMode", "filterType" };
        Values v;

        for (auto* parameter : pad.getParameters())
        {
            auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter);

            if (ranged == nullptr || fixed.contains (ranged->getParameterID()))
                continue;

            const auto id = ranged->getParameterID();
            auto normalised = ranged->getValue();

            if (dynamic_cast<juce::AudioParameterChoice*> (ranged) != nullptr || dynamic_cast<juce::AudioParameterBool*> (ranged) != nullptr)
            {
                // Le scelte cambiano di rado (le tabelle, i rumori, le forme); le accensioni quasi mai
                const auto odds = switchable.contains (id) ? amount * 0.3f : amount * 0.05f;

                if (! chance (random, odds) || id == "spaceOn")
                    continue;

                normalised = random.nextFloat();
            }
            else
            {
                normalised = juce::jlimit (0.0f, 1.0f, normalised + (random.nextFloat() * 2.0f - 1.0f) * amount * 0.35f);
            }

            v.emplace_back (id, ranged->convertFrom0to1 (normalised));
        }

        return v;
    }

    juce::String nameFor (juce::Random& random)
    {
        static const juce::StringArray first { "Hollow", "Drowned", "Silent", "Frozen", "Ashen", "Distant", "Lunar", "Velvet", "Iron",
                                               "Pale", "Burning", "Sunken", "Blind", "Static", "Endless", "Glass", "Cold", "Black",
                                               "Violet", "Last", "Forgotten", "Sleeping", "Northern", "Empty", "Slow", "Broken", "Holy",
                                               "Hidden", "Faded", "Electric" };
        static const juce::StringArray second { "Harbour", "Cathedral", "Signal", "Tide", "Choir", "Orbit", "Machine", "Garden",
                                                "Mirror", "Horizon", "Archive", "Station", "Cloud", "Ritual", "Engine", "Shore", "Vault",
                                                "Dream", "Lantern", "Desert", "Moon", "Room", "Ocean", "Bloom", "Prayer", "Static",
                                                "Fields", "Light", "Veil", "Winter" };
        return first[random.nextInt (first.size())] + " " + second[random.nextInt (second.size())];
    }

    float levelledVolume (const Values& values, bool* quiet)
    {
        constexpr double rate = 48000.0;
        constexpr int block = 512;
        constexpr float target = 0.12f, measuredAt = 0.7f;

        SolPadProcessor probe;

        for (auto* parameter : probe.getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter))
                ranged->setValueNotifyingHost (ranged->getDefaultValue());

        for (const auto& [id, value] : values)
            if (auto* parameter = probe.parameters.getParameter (id))
                parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));

        // Misurato dopo l'attacco (un attacco di 6 secondi qui dura poco: conta quanto è forte, non quando arriva)
        for (const auto* id : { "attack", "volume" })
            if (auto* parameter = probe.parameters.getParameter (id))
                parameter->setValueNotifyingHost (parameter->convertTo0to1 (juce::String (id) == "attack" ? 0.2f : measuredAt));

        for (const auto* id : { "chord", "hold" })
            if (auto* parameter = probe.parameters.getParameter (id))
                parameter->setValueNotifyingHost (0.0f);

        probe.prepareToPlay (rate, block);
        juce::AudioBuffer<float> buffer (2, block);
        double sum = 0.0;
        int counted = 0;

        for (int done = 0; done < (int) (1.6 * rate); done += block)
        {
            juce::MidiBuffer midi;

            if (done == 0)
                for (const auto note : { 57, 60, 64 })
                    midi.addEvent (juce::MidiMessage::noteOn (1, note, 0.8f), 0);

            probe.processBlock (buffer, midi);

            if (done >= (int) (1.0 * rate))
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < block; ++i)
                    {
                        sum += buffer.getSample (c, i) * buffer.getSample (c, i);
                        ++counted;
                    }
        }

        const auto rms = (float) std::sqrt (sum / std::max (1, counted));
        const auto volume = measuredAt * target / std::max (1.0e-5f, rms);

        if (quiet != nullptr)
            *quiet = volume > 1.0f;

        return juce::jlimit (0.15f, 1.0f, volume);
    }
}
