#include "DrumDesign.h"
#include "DrumVoice.h"
#include "DrumWavetables.h"

namespace DrumDesign
{
    namespace
    {
        using Recipe = DrumSounds::Recipe;
        using Wave = Recipe::Wave;

        // --- Il caso, con un po' di gusto ---
        float between (juce::Random& random, float low, float high)     { return low + (high - low) * random.nextFloat(); }
        float logBetween (juce::Random& random, float low, float high)  { return low * std::pow (high / low, random.nextFloat()); }
        bool chance (juce::Random& random, float probability)           { return random.nextFloat() < probability; }

        template <typename T>
        T pick (juce::Random& random, std::initializer_list<T> choices)
        {
            return *(choices.begin() + random.nextInt ((int) choices.size()));
        }

        // Un'onda WT a caso fra le tabelle che stanno bene a quella famiglia
        void tableWave (juce::Random& random, Wave& wave, Recipe::Table& table, std::initializer_list<int> tables, float maxSweep)
        {
            wave = Wave::table;
            table.index = pick (random, tables);
            table.position = between (random, 0.0f, 0.6f);
            table.sweep = between (random, -maxSweep, maxSweep);
            table.sweepSeconds = logBetween (random, 0.02f, 0.4f);
        }

        // I nomi: un aggettivo e la famiglia ("Neon kick"), per riconoscerli nella libreria
        juce::String nameFor (juce::Random& random, const juce::String& family)
        {
            static const juce::StringArray words { "Neon", "Velvet", "Chrome", "Dusty", "Laser", "Midnight", "Rusty", "Glass", "Turbo",
                                                   "Liquid", "Arcade", "Static", "Solar", "Hollow", "Cobalt", "Electric", "Paper",
                                                   "Granite", "Pixel", "Thunder", "Silk", "Acid", "Vapor", "Iron" };
            return words[random.nextInt (words.size())] + " " + family.toLowerCase();
        }

        juce::String shortNameOf (const juce::String& name)
        {
            juce::String letters;

            for (auto character : name)
                if (juce::CharacterFunctions::isLetterOrDigit (character) && letters.length() < 3)
                    letters << juce::String::charToString (character);

            return letters.toUpperCase().paddedRight (' ', 3);
        }

        // --- Le famiglie: dentro quali confini si pesca ---

        void kick (juce::Random& random, DrumSounds::Custom& s)
        {
            auto& r = s.recipe;
            r.body = logBetween (random, 40.0f, 70.0f);
            r.drop = logBetween (random, 1.5f, 6.0f);
            r.dropSeconds = logBetween (random, 0.01f, 0.08f);
            r.drive = chance (random, 0.4f) ? between (random, 0.2f, 2.0f) : 0.0f;

            if (chance (random, 0.15f))
                tableWave (random, r.bodyWave, r.bodyTable, { 0, 1, 7 }, 0.5f);
            else if (chance (random, 0.15f))
                r.bodyWave = Wave::triangle;

            r.click = between (random, 0.1f, 0.8f);
            r.clickSeconds = logBetween (random, 0.002f, 0.008f);
            r.clickHz = chance (random, 0.4f) ? logBetween (random, 1500.0f, 4000.0f) : 0.0f;

            if (chance (random, 0.4f))
            {
                r.noise = between (random, 0.05f, 0.15f);
                r.filter = 'l';
                r.noiseHz = logBetween (random, 2000.0f, 5000.0f);
                r.noiseSeconds = logBetween (random, 0.005f, 0.02f);
            }

            r.outDrive = chance (random, 0.3f) ? between (random, 0.1f, 0.4f) : 0.0f;
            r.knob = Recipe::Knob::drop;
            s.decaySeconds = logBetween (random, 0.25f, 1.2f);
            s.character = "Punch";
        }

        void snare (juce::Random& random, DrumSounds::Custom& s)
        {
            auto& r = s.recipe;
            r.body = logBetween (random, 160.0f, 300.0f);
            r.bodyLevel = between (random, 0.5f, 0.9f);
            r.second = r.body * between (random, 1.6f, 2.0f);
            r.secondLevel = between (random, 0.3f, 0.7f);
            r.bodySeconds = logBetween (random, 0.03f, 0.12f);
            r.drop = chance (random, 0.5f) ? between (random, 0.1f, 0.6f) : 0.0f;
            r.dropSeconds = logBetween (random, 0.005f, 0.02f);
            r.noise = between (random, 0.6f, 1.1f);
            r.filter = pick (random, { 'h', 'h', 'b' });
            r.noiseHz = logBetween (random, 1500.0f, 6000.0f);
            r.noiseQ = between (random, 0.5f, 1.2f);
            r.color = between (random, -0.3f, 0.5f);
            r.digital = chance (random, 0.1f);
            r.click = chance (random, 0.5f) ? between (random, 0.1f, 0.4f) : 0.0f;
            s.decaySeconds = logBetween (random, 0.12f, 0.45f);

            // Il rullante grosso anni '80: lungo, e il gate lo chiude
            if (chance (random, 0.3f))
            {
                s.decaySeconds = between (random, 0.5f, 0.8f);
                r.gate = between (random, 0.2f, 0.4f);
            }

            r.outDrive = chance (random, 0.3f) ? between (random, 0.05f, 0.3f) : 0.0f;
            r.knob = Recipe::Knob::noise;
            s.character = "Snappy";
        }

        void clap (juce::Random& random, DrumSounds::Custom& s)
        {
            auto& r = s.recipe;
            r.hands = random.nextInt (juce::Range<int> (3, 7));
            r.handSpacing = between (random, 0.006f, 0.014f);
            r.noise = 1.0f;
            r.filter = 'b';
            r.noiseHz = logBetween (random, 900.0f, 2000.0f);
            r.noiseQ = between (random, 0.8f, 1.8f);
            r.color = between (random, -0.2f, 0.4f);
            s.decaySeconds = logBetween (random, 0.2f, 0.6f);

            if (chance (random, 0.2f))
                r.gate = between (random, 0.25f, 0.4f);

            r.knob = Recipe::Knob::hands;
            s.character = "Hands";
        }

        void hat (juce::Random& random, DrumSounds::Custom& s)
        {
            auto& r = s.recipe;
            r.metal = between (random, 0.5f, 1.0f);
            r.metalScale = between (random, 1.0f, 2.4f);
            r.metalHz = logBetween (random, 6000.0f, 10000.0f);
            r.noise = between (random, 0.2f, 1.0f);
            r.filter = 'h';
            r.noiseHz = logBetween (random, 7000.0f, 11000.0f);
            r.color = between (random, 0.0f, 0.6f);
            const auto open = chance (random, 0.3f);
            s.decaySeconds = open ? logBetween (random, 0.25f, 0.6f) : logBetween (random, 0.03f, 0.08f);
            s.chokeGroup = 1;
            r.knob = Recipe::Knob::bright;
            s.character = "Brightness";
        }

        void tom (juce::Random& random, DrumSounds::Custom& s)
        {
            auto& r = s.recipe;
            r.body = logBetween (random, 70.0f, 260.0f);
            r.drop = logBetween (random, 0.3f, 2.0f);
            r.dropSeconds = logBetween (random, 0.05f, 0.2f);
            r.noise = chance (random, 0.6f) ? between (random, 0.05f, 0.2f) : 0.0f;
            r.filter = 'l';
            r.noiseHz = logBetween (random, 1200.0f, 3000.0f);
            r.noiseSeconds = logBetween (random, 0.02f, 0.08f);
            r.drive = chance (random, 0.4f) ? between (random, 0.1f, 0.5f) : 0.0f;

            if (chance (random, 0.25f))
                tableWave (random, r.bodyWave, r.bodyTable, { 0, 2, 6 }, 0.7f);

            s.decaySeconds = logBetween (random, 0.3f, 0.8f);
            r.knob = Recipe::Knob::drop;
            s.character = "Pitch drop";
        }

        void perc (juce::Random& random, DrumSounds::Custom& s)
        {
            auto& r = s.recipe;
            r.body = logBetween (random, 200.0f, 1200.0f);
            r.bodyWave = pick (random, { Wave::sine, Wave::sine, Wave::triangle, Wave::square, Wave::table });

            if (r.bodyWave == Wave::table)
                tableWave (random, r.bodyWave, r.bodyTable, { 2, 3, 4, 6 }, 0.5f);

            r.second = r.body * between (random, 1.2f, 3.7f);
            r.secondLevel = between (random, 0.0f, 0.6f);
            r.secondWave = pick (random, { Wave::sine, Wave::triangle, Wave::square });

            if (chance (random, 0.3f))
                r.ring = true;
            else if (chance (random, 0.5f))
                r.fm = between (random, 0.5f, 4.0f);

            r.drop = chance (random, 0.4f) ? between (random, 0.05f, 0.5f) : 0.0f;
            r.dropSeconds = logBetween (random, 0.005f, 0.05f);

            if (chance (random, 0.5f))
            {
                r.noise = between (random, 0.1f, 0.3f);
                r.filter = 'b';
                r.noiseHz = logBetween (random, 2000.0f, 8000.0f);
                r.noiseSeconds = logBetween (random, 0.005f, 0.04f);
            }

            r.click = chance (random, 0.5f) ? between (random, 0.1f, 0.5f) : 0.0f;
            s.decaySeconds = logBetween (random, 0.05f, 0.35f);
            r.knob = Recipe::Knob::tone;
            s.character = "Tone";
        }

        void effect (juce::Random& random, DrumSounds::Custom& s)
        {
            auto& r = s.recipe;
            r.body = logBetween (random, 100.0f, 900.0f);
            r.drop = logBetween (random, 2.0f, 10.0f);
            r.dropSeconds = logBetween (random, 0.03f, 0.2f);

            if (chance (random, 0.5f))
                tableWave (random, r.bodyWave, r.bodyTable, { 0, 1, 2, 3, 4, 5, 6, 7 }, 1.0f);
            else
                r.bodyWave = pick (random, { Wave::square, Wave::saw, Wave::triangle });

            if (chance (random, 0.5f))
            {
                r.second = r.body * between (random, 0.5f, 4.0f);
                r.secondLevel = between (random, 0.0f, 0.5f);
                r.fm = chance (random, 0.5f) ? between (random, 1.0f, 8.0f) : 0.0f;
                r.ring = r.fm <= 0.0f && chance (random, 0.5f);
            }

            if (chance (random, 0.4f))
            {
                r.noise = between (random, 0.1f, 0.5f);
                r.digital = chance (random, 0.6f);
                r.filter = pick (random, { 'l', 'b', 'h' });
                r.noiseHz = logBetween (random, 500.0f, 8000.0f);
            }

            if (chance (random, 0.6f))
            {
                r.post = pick (random, { 'l', 'b', 'h' });
                r.postHz = logBetween (random, 300.0f, 6000.0f);
                r.postQ = between (random, 0.7f, 6.0f);
                r.postEnv = between (random, -5.0f, 5.0f);
                r.postEnvSeconds = logBetween (random, 0.02f, 0.5f);
            }

            r.crush = chance (random, 0.4f) ? between (random, 0.2f, 0.7f) : 0.0f;
            r.outDrive = chance (random, 0.4f) ? between (random, 0.1f, 0.6f) : 0.0f;
            s.decaySeconds = logBetween (random, 0.1f, 0.8f);
            r.knob = Recipe::Knob::drop;
            s.character = "Zap";
        }

        // Un numero a caso a campana intorno a 0 (Box-Muller), mai oltre ±3
        float gaussian (juce::Random& random)
        {
            const auto u = std::max (1.0e-6f, random.nextFloat());
            const auto v = random.nextFloat();
            return juce::jlimit (-3.0f, 3.0f, std::sqrt (-2.0f * std::log (u)) * std::cos (juce::MathConstants<float>::twoPi * v));
        }

        // Spostare un numero di un po': moltiplicato (frequenze, tempi) o sommato (le cose da 0 a 1)
        float scaled (juce::Random& random, float value, float amount, float octaves, float low, float high)
        {
            return juce::jlimit (low, high, value * std::pow (2.0f, gaussian (random) * amount * octaves));
        }

        float nudged (juce::Random& random, float value, float amount, float spread, float low, float high)
        {
            return juce::jlimit (low, high, value + gaussian (random) * amount * spread);
        }
    }

    const juce::StringArray& families()
    {
        static const juce::StringArray list { "Kick", "Snare", "Clap", "Hat", "Tom", "Perc", "FX" };
        return list;
    }

    void normaliseLevel (DrumSounds::Custom& sound)
    {
        DrumWavetables::prepare();
        sound.recipe.decay = sound.decaySeconds;
        sound.recipe.balance = 1.0f;

        DrumSettings settings;
        settings.sound = DrumKit::Sound::synth;
        settings.recipe = &sound.recipe;
        settings.decaySeconds = sound.decaySeconds;
        juce::AudioBuffer<float> shape;
        DrumVoice::renderShape (settings, 48000.0, 2.0, shape);
        const auto peak = shape.getMagnitude (0, shape.getNumSamples());
        sound.recipe.balance = juce::jlimit (0.05f, 2.0f, peak > 1.0e-4f ? 0.85f / peak : 0.6f);
    }

    // Un suono pescato una volta (può venire troppo debole: un filtro strettissimo, un'onda quasi muta)
    static DrumSounds::Custom generateOnce (const juce::String& family, juce::Random& random)
    {
        DrumSounds::Custom sound;
        sound.family = families().contains (family) ? family : juce::String ("Perc");
        sound.recipe.bodyLevel = 1.0f;

        switch (families().indexOf (sound.family))
        {
            case 0:  kick (random, sound); break;
            case 1:  snare (random, sound); break;
            case 2:  clap (random, sound); break;
            case 3:  hat (random, sound); break;
            case 4:  tom (random, sound); break;
            case 6:  effect (random, sound); break;
            default: perc (random, sound); break;
        }

        // Gli strati che non suonano hanno comunque un tono da cui ripartire in ENGINE
        auto& r = sound.recipe;

        // Lo spazio e il movimento: il rumore spesso si allarga, ogni tanto un riverbero; gli effetti si muovono
        using Mod = Recipe::Mod;
        const auto effect = sound.family == "FX";

        if ((r.noise > 0.0f || r.metal > 0.0f) && chance (random, 0.6f))
            r.width = between (random, 0.2f, 0.7f);

        if (chance (random, effect ? 0.6f : 0.15f))
        {
            r.space = pick (random, { Recipe::Space::room, Recipe::Space::plate, Recipe::Space::echo });
            r.spaceSize = between (random, 0.2f, 0.7f);
            r.spaceMix = between (random, 0.15f, 0.4f);
        }

        if (effect && chance (random, 0.5f))
        {
            auto& mod = r.mods[0];
            mod.on = true;
            mod.source = Mod::Source::lfo;
            mod.shape = pick (random, { Mod::Shape::sine, Mod::Shape::triangle, Mod::Shape::square, Mod::Shape::random });
            mod.sync = chance (random, 0.5f);
            mod.division = pick (random, { 6, 7, 8, 9 });
            mod.rate = logBetween (random, 3.0f, 30.0f);
            mod.amount = between (random, -0.6f, 0.6f);
            mod.target = pick (random, { Mod::Target::tone1Pitch, Mod::Target::filterCutoff, Mod::Target::noiseCutoff, Mod::Target::fm });

            if (mod.target == Mod::Target::filterCutoff && r.post == 0)
                r.post = 'l';
        }

        if (r.body <= 0.0f)
        {
            r.body = 200.0f;
            r.bodyLevel = 0.0f;
        }

        if (r.second <= 0.0f)
        {
            r.second = r.body * 1.5f;
            r.secondLevel = 0.0f;
        }

        sound.name = nameFor (random, sound.family);
        sound.shortName = shortNameOf (sound.name);
        normaliseLevel (sound);
        return sound;
    }

    DrumSounds::Custom generate (const juce::String& family, juce::Random& random)
    {
        // Se il volume non basta nemmeno al massimo, si pesca di nuovo
        auto sound = generateOnce (family, random);

        for (int attempt = 0; attempt < 8 && sound.recipe.balance >= 1.99f; ++attempt)
            sound = generateOnce (family, random);

        return sound;
    }

    DrumSounds::Custom mutate (const DrumSounds::Custom& sound, float amount, juce::Random& random)
    {
        auto result = sound;
        auto& r = result.recipe;
        const auto a = juce::jlimit (0.0f, 1.0f, amount);

        // I numeri si spostano, di più con più Amount; gli strati spenti restano spenti
        r.body = scaled (random, r.body, a, 1.0f, 20.0f, 8000.0f);
        r.drop = r.drop > 0.0f ? scaled (random, r.drop, a, 1.0f, 0.0f, 12.0f) : r.drop;
        r.dropSeconds = scaled (random, r.dropSeconds, a, 1.0f, 0.001f, 0.3f);
        r.bodySeconds = r.bodySeconds > 0.0f ? scaled (random, r.bodySeconds, a, 1.0f, 0.005f, 2.0f) : r.bodySeconds;
        r.drive = r.drive > 0.0f ? scaled (random, r.drive, a, 1.0f, 0.0f, 10.0f) : r.drive;
        r.second = scaled (random, r.second, a, 1.0f, 20.0f, 12000.0f);
        r.secondLevel = r.secondLevel > 0.0f ? nudged (random, r.secondLevel, a, 0.3f, 0.02f, 1.5f) : r.secondLevel;
        r.fm = r.fm > 0.0f ? scaled (random, r.fm, a, 1.0f, 0.0f, 10.0f) : r.fm;
        r.noiseHz = scaled (random, r.noiseHz, a, 1.5f, 40.0f, 18000.0f);
        r.noiseSeconds = r.noiseSeconds > 0.0f ? scaled (random, r.noiseSeconds, a, 1.0f, 0.002f, 2.0f) : r.noiseSeconds;
        r.color = nudged (random, r.color, a, 0.4f, -1.0f, 1.0f);
        r.metalScale = r.metal > 0.0f ? scaled (random, r.metalScale, a, 0.5f, 0.3f, 4.0f) : r.metalScale;
        r.click = r.click > 0.0f ? scaled (random, r.click, a, 1.0f, 0.02f, 2.0f) : r.click;
        r.handSpacing = r.hands > 0 ? scaled (random, r.handSpacing, a, 0.7f, 0.002f, 0.04f) : r.handSpacing;
        r.postHz = r.post != 0 ? scaled (random, r.postHz, a, 1.5f, 40.0f, 18000.0f) : r.postHz;
        r.postEnv = r.post != 0 ? nudged (random, r.postEnv, a, 2.0f, -6.0f, 6.0f) : r.postEnv;
        r.crush = r.crush > 0.0f ? nudged (random, r.crush, a, 0.2f, 0.0f, 1.0f) : r.crush;
        r.outDrive = r.outDrive > 0.0f ? nudged (random, r.outDrive, a, 0.2f, 0.0f, 1.0f) : r.outDrive;
        result.decaySeconds = scaled (random, result.decaySeconds, a, 0.8f, 0.02f, DrumKit::maxDecaySeconds);
        r.width = r.width > 0.0f ? nudged (random, r.width, a, 0.3f, 0.0f, 1.0f) : r.width;
        r.combHz = r.post == 'c' ? scaled (random, r.combHz, a, 1.0f, 20.0f, 5000.0f) : r.combHz;
        r.combFeedback = r.post == 'c' ? nudged (random, r.combFeedback, a, 0.2f, 0.0f, 0.95f) : r.combFeedback;

        if (r.space != Recipe::Space::off)
        {
            r.spaceSize = nudged (random, r.spaceSize, a, 0.3f, 0.0f, 1.0f);
            r.spaceMix = nudged (random, r.spaceMix, a, 0.2f, 0.0f, 1.0f);
        }

        for (auto& mod : r.mods)
        {
            if (! mod.on)
                continue;

            mod.rate = scaled (random, mod.rate, a, 1.0f, 0.1f, 40.0f);
            mod.amount = nudged (random, mod.amount, a, 0.4f, -1.0f, 1.0f);
            mod.decay = scaled (random, mod.decay, a, 1.0f, 0.005f, 2.0f);
        }

        for (auto* table : { &r.bodyTable, &r.secondTable })
        {
            table->position = nudged (random, table->position, a, 0.3f, 0.0f, 1.0f);
            table->sweep = nudged (random, table->sweep, a, 0.4f, -1.0f, 1.0f);
        }

        // Più Amount, più spesso cambia anche qualcosa di intero: un'onda, una tabella, il tipo di filtro
        if (chance (random, a * 0.35f))
            r.bodyWave = pick (random, { Wave::sine, Wave::triangle, Wave::square, Wave::saw, Wave::table });

        if (chance (random, a * 0.35f))
            r.bodyTable.index = random.nextInt (DrumWavetables::numTables);

        if (r.noise > 0.0f && chance (random, a * 0.25f))
            r.filter = pick (random, { 'l', 'b', 'h' });

        if (chance (random, a * 0.15f))
            r.digital = ! r.digital;

        normaliseLevel (result);
        return result;
    }

    DrumSounds::Custom withMacros (const DrumSounds::Custom& base, const Macros& m)
    {
        auto result = base;
        auto& r = result.recipe;

        // Pitch: tutti i toni insieme; il rumore e il metallo la metà
        const auto pitch = std::pow (2.0f, m.pitch / 12.0f);
        const auto halfPitch = std::pow (2.0f, m.pitch / 24.0f);
        r.body = juce::jlimit (20.0f, 12000.0f, r.body * pitch);
        r.second = juce::jlimit (20.0f, 16000.0f, r.second * pitch);
        r.clickHz = r.clickHz > 0.0f ? juce::jlimit (100.0f, 16000.0f, r.clickHz * pitch) : 0.0f;
        r.noiseHz = juce::jlimit (40.0f, 18000.0f, r.noiseHz * halfPitch);
        r.metalScale = juce::jlimit (0.3f, 4.0f, r.metalScale * halfPitch);

        // Punch: il salto del tono più grande e più rapido, lo schiocco più forte
        if (std::abs (m.punch) > 0.001f)
        {
            r.drop = r.drop > 0.0f ? juce::jlimit (0.0f, 12.0f, r.drop * std::pow (2.0f, m.punch * 1.5f))
                                   : (m.punch > 0.0f ? m.punch * 2.0f : 0.0f);
            r.dropSeconds = juce::jlimit (0.001f, 0.3f, r.dropSeconds * std::pow (2.0f, -m.punch * 0.5f));
            r.click = juce::jlimit (0.0f, 2.0f, r.click * (1.0f + m.punch));
        }

        // Tone: più scuro o più brillante (il rumore, il filtro, il metallo)
        if (std::abs (m.tone) > 0.001f)
        {
            r.noiseHz = juce::jlimit (40.0f, 18000.0f, r.noiseHz * std::pow (2.0f, m.tone * 2.0f));
            r.metalHz = juce::jlimit (500.0f, 18000.0f, r.metalHz * std::pow (2.0f, m.tone));
            r.postHz = juce::jlimit (40.0f, 18000.0f, r.postHz * std::pow (2.0f, m.tone * 2.0f));
            r.color = juce::jlimit (-1.0f, 1.0f, r.color + m.tone * 0.5f);
        }

        // Snap: l'attacco, lo schiocco della bacchetta
        if (std::abs (m.snap) > 0.001f)
        {
            r.click = r.click > 0.0f ? juce::jlimit (0.0f, 2.0f, r.click * std::pow (2.0f, m.snap * 2.0f)) : (m.snap > 0.0f ? m.snap * 0.6f : 0.0f);
            r.clickSeconds = juce::jlimit (0.0005f, 0.05f, r.clickSeconds * std::pow (2.0f, -m.snap * 0.5f));
        }

        // Drive: dal suono pulito fino a tutto sporco
        r.outDrive = juce::jlimit (0.0f, 1.0f, r.outDrive + (1.0f - r.outDrive) * std::max (0.0f, m.drive)
                                                 + r.outDrive * std::min (0.0f, m.drive));
        return result;
    }
}
