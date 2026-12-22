#include "StepSequencer.h"
#include <map>
#include <numeric>

namespace Steps
{
    namespace
    {
        const std::array<const char*, numScales> scaleIds { "chromatic", "major", "minor", "dorian", "phrygian", "lydian", "mixolydian",
                                                            "harmonicMinor", "minorPentatonic", "majorPentatonic", "blues" };
        const std::array<const char*, numRates> rateIds { "1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32" };
        const std::array<const char*, 3> voiceIds { "poly", "mono", "chord" };
        const std::array<const char*, numChords> chordIds { "triad", "seventh", "fifth", "octave" };

        // Lo step assoluto n (contato dall'inizio del brano): quale pattern e quale suo step. Con la catena ogni pattern
        // suona tutti i suoi step, poi tocca al successivo
        Position locate (const State& state, juce::int64 n)
        {
            if (state.chain.empty())
            {
                const auto steps = std::max (1, state.current().steps);
                return { juce::jlimit (0, numPatterns - 1, state.pattern), (int) (n % steps) };
            }

            juce::int64 total = 0;

            for (auto index : state.chain)
                total += std::max (1, state.patterns[(size_t) juce::jlimit (0, numPatterns - 1, index)].steps);

            auto k = n % total;

            for (auto index : state.chain)
            {
                index = juce::jlimit (0, numPatterns - 1, index);
                const auto steps = std::max (1, state.patterns[(size_t) index].steps);

                if (k < steps)
                    return { index, (int) k };

                k -= steps;
            }

            return {};
        }

        bool before (const Hit& a, int step, int pitch)
        {
            return a.step < step || (a.step == step && a.pitch < pitch);
        }

        // Un numero da 0 a 1 che dipende solo da seme, step e nota: Chance decide sempre allo stesso modo
        float roll (juce::uint32 seed, juce::int64 step, int pitch)
        {
            auto x = (juce::uint64) seed * 0x9e3779b97f4a7c15ull ^ (juce::uint64) step * 0xbf58476d1ce4e5b9ull
                     ^ (juce::uint64) (pitch + 1) * 0x94d049bb133111ebull;
            x ^= x >> 30;
            x *= 0xbf58476d1ce4e5b9ull;
            x ^= x >> 27;
            x *= 0x94d049bb133111ebull;
            x ^= x >> 31;
            return (float) (x >> 40) / (float) (1 << 24);
        }

        juce::String numbers (const std::vector<int>& values)
        {
            juce::StringArray texts;

            for (auto value : values)
                texts.add (juce::String (value));

            return texts.joinIntoString (" ");
        }

        std::vector<int> readNumbers (const juce::String& text)
        {
            std::vector<int> values;

            for (const auto& token : juce::StringArray::fromTokens (text, " ", ""))
                if (token.isNotEmpty())
                    values.push_back (juce::jlimit (0, 127, token.getIntValue()));

            return values;
        }

        bool contains (const std::vector<int>& values, int value)
        {
            return std::find (values.begin(), values.end(), value) != values.end();
        }
    }

    const Hit* Pattern::find (int step, int pitch) const
    {
        const auto at = std::lower_bound (hits.begin(), hits.end(), std::pair (step, pitch),
                                          [] (const Hit& hit, std::pair<int, int> key) { return before (hit, key.first, key.second); });
        return at != hits.end() && at->step == step && at->pitch == pitch ? &*at : nullptr;
    }

    Hit* Pattern::find (int step, int pitch)
    {
        return const_cast<Hit*> (std::as_const (*this).find (step, pitch));
    }

    void Pattern::set (const Hit& hit)
    {
        const auto at = std::lower_bound (hits.begin(), hits.end(), std::pair (hit.step, hit.pitch),
                                          [] (const Hit& h, std::pair<int, int> key) { return before (h, key.first, key.second); });

        if (at != hits.end() && at->step == hit.step && at->pitch == hit.pitch)
            *at = hit;
        else
            hits.insert (at, hit);
    }

    void Pattern::remove (int step, int pitch)
    {
        hits.erase (std::remove_if (hits.begin(), hits.end(), [=] (const Hit& h) { return h.step == step && h.pitch == pitch; }), hits.end());
    }

    //==============================================================================

    double beatsOf (Rate rate)
    {
        switch (rate)
        {
            case Rate::quarter:          return 1.0;
            case Rate::eighth:           return 0.5;
            case Rate::eighthTriplet:    return 1.0 / 3.0;
            case Rate::sixteenth:        return 0.25;
            case Rate::sixteenthTriplet: return 1.0 / 6.0;
            case Rate::thirtySecond:     return 0.125;
        }

        return 0.25;
    }

    juce::String nameOf (Rate rate)
    {
        switch (rate)
        {
            case Rate::quarter:          return "1/4";
            case Rate::eighth:           return "1/8";
            case Rate::eighthTriplet:    return "1/8 triplet";
            case Rate::sixteenth:        return "1/16";
            case Rate::sixteenthTriplet: return "1/16 triplet";
            case Rate::thirtySecond:     return "1/32";
        }

        return {};
    }

    juce::String voiceName (Voice voice)
    {
        return voice == Voice::mono ? "Mono" : voice == Voice::chord ? "Chord" : "Poly";
    }

    juce::String chordName (Chord chord)
    {
        switch (chord)
        {
            case Chord::triad:   return "Triad";
            case Chord::seventh: return "Seventh";
            case Chord::fifth:   return "Fifth (power)";
            case Chord::octave:  return "Octave";
        }

        return {};
    }

    bool isTriplet (Rate rate)
    {
        return rate == Rate::eighthTriplet || rate == Rate::sixteenthTriplet;
    }

    juce::String scaleName (int scale)
    {
        static const std::array<const char*, numScales> names { "Chromatic", "Major", "Minor", "Dorian", "Phrygian", "Lydian", "Mixolydian",
                                                                "Harmonic minor", "Minor pentatonic", "Major pentatonic", "Blues" };
        return names[(size_t) juce::jlimit (0, numScales - 1, scale)];
    }

    const std::vector<int>& scaleSteps (int scale)
    {
        static const std::array<std::vector<int>, numScales> scales {{
            { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 },
            { 0, 2, 4, 5, 7, 9, 11 },
            { 0, 2, 3, 5, 7, 8, 10 },
            { 0, 2, 3, 5, 7, 9, 10 },
            { 0, 1, 3, 5, 7, 8, 10 },
            { 0, 2, 4, 6, 7, 9, 11 },
            { 0, 2, 4, 5, 7, 9, 10 },
            { 0, 2, 3, 5, 7, 8, 11 },
            { 0, 3, 5, 7, 10 },
            { 0, 2, 4, 7, 9 },
            { 0, 3, 5, 6, 7, 10 } }};

        return scales[(size_t) juce::jlimit (0, numScales - 1, scale)];
    }

    juce::String rootName (int root)
    {
        static const std::array<const char*, 12> names { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        return names[(size_t) ((root % 12 + 12) % 12)];
    }

    juce::String noteName (int pitch)
    {
        return juce::MidiMessage::getMidiNoteName (pitch, true, true, 4);
    }

    std::vector<int> scaleRows (int root, int scale, int low, int high)
    {
        std::vector<int> rows;
        const auto& steps = scaleSteps (scale);

        for (auto pitch = high; pitch >= low; --pitch)
            if (contains (steps, ((pitch - root) % 12 + 12) % 12))
                rows.push_back (pitch);

        return rows;
    }

    //==============================================================================

    bool State::isMuted (int pitch) const  { return contains (muted, pitch); }
    bool State::isSoloed (int pitch) const { return contains (soloed, pitch); }

    bool State::isAudible (int pitch) const
    {
        return ! isMuted (pitch) && (soloed.empty() || isSoloed (pitch));
    }

    bool State::isEmpty() const
    {
        return std::all_of (patterns.begin(), patterns.end(), [] (const Pattern& p) { return p.hits.empty(); });
    }

    bool State::isDefault() const
    {
        const auto stepsUntouched = std::all_of (patterns.begin(), patterns.end(), [] (const Pattern& p) { return p.steps == 16; });
        return ! on && isEmpty() && stepsUntouched && pattern == 0 && rate == Rate::sixteenth && juce::exactlyEqual (swing, 0.5f)
               && root == 9 && scale == minorScale && muted.empty() && soloed.empty() && voice == Voice::poly && chord == Chord::triad
               && chain.empty() && evolution == Evolution {} && alsoPlays.empty();
    }

    std::unique_ptr<juce::XmlElement> toXml (const State& state)
    {
        auto xml = std::make_unique<juce::XmlElement> ("Sequencer");
        xml->setAttribute ("on", state.on);
        xml->setAttribute ("pattern", state.pattern);
        xml->setAttribute ("rate", rateIds[(size_t) state.rate]);
        xml->setAttribute ("swing", (double) state.swing);
        xml->setAttribute ("root", state.root);
        xml->setAttribute ("scale", scaleIds[(size_t) juce::jlimit (0, numScales - 1, state.scale)]);
        xml->setAttribute ("seed", juce::String ((juce::int64) state.seed));

        if (! state.muted.empty())
            xml->setAttribute ("muted", numbers (state.muted));

        if (! state.soloed.empty())
            xml->setAttribute ("soloed", numbers (state.soloed));

        if (state.voice != Voice::poly)
            xml->setAttribute ("voice", voiceIds[(size_t) state.voice]);

        if (state.chord != Chord::triad)
            xml->setAttribute ("chord", chordIds[(size_t) state.chord]);

        if (! state.chain.empty())
            xml->setAttribute ("chain", numbers (state.chain));

        if (! state.alsoPlays.empty())
            xml->setAttribute ("alsoPlays", numbers (state.alsoPlays));

        if (! (state.evolution == Evolution {}))
        {
            const auto& e = state.evolution;
            auto* element = xml->createNewChildElement ("Evolution");
            element->setAttribute ("on", e.on);
            element->setAttribute ("everyBars", e.everyBars);
            element->setAttribute ("notes", e.notes);
            element->setAttribute ("velocity", e.velocity);
            element->setAttribute ("rhythm", e.rhythm);
            element->setAttribute ("repeats", e.repeats);
            element->setAttribute ("amount", (double) e.amount);
            element->setAttribute ("identity", (double) e.identity);
            element->setAttribute ("generations", e.generations);
        }

        for (int i = 0; i < numPatterns; ++i)
        {
            const auto& pattern = state.patterns[(size_t) i];

            if (pattern.hits.empty() && pattern.steps == 16)
                continue;

            auto* element = xml->createNewChildElement ("Pattern");
            element->setAttribute ("index", i);
            element->setAttribute ("steps", pattern.steps);

            // step:nota:velocity:gate:chance[:repeat:nudge], uno dopo l'altro
            juce::StringArray hits;

            for (const auto& hit : pattern.hits)
            {
                auto text = juce::String (hit.step) + ":" + juce::String (hit.pitch) + ":" + juce::String (hit.velocity) + ":"
                            + juce::String (hit.gate, 3) + ":" + juce::String (hit.chance, 3);

                if (hit.repeats != 1 || ! juce::exactlyEqual (hit.nudge, 0.0f) || hit.pinned)
                    text << ":" << hit.repeats << ":" << juce::String (hit.nudge, 3);

                if (hit.pinned)
                    text << ":pin";

                hits.add (text);
            }

            element->setAttribute ("hits", hits.joinIntoString (" "));
        }

        return xml;
    }

    State fromXml (const juce::XmlElement& xml)
    {
        State state;
        state.on = xml.getBoolAttribute ("on", false);
        state.pattern = juce::jlimit (0, numPatterns - 1, xml.getIntAttribute ("pattern", 0));
        state.swing = juce::jlimit (0.5f, 0.75f, (float) xml.getDoubleAttribute ("swing", 0.5));
        state.root = juce::jlimit (0, 11, xml.getIntAttribute ("root", 9));
        state.seed = (juce::uint32) xml.getStringAttribute ("seed", "1").getLargeIntValue();
        state.muted = readNumbers (xml.getStringAttribute ("muted"));
        state.soloed = readNumbers (xml.getStringAttribute ("soloed"));

        for (int i = 0; i < numRates; ++i)
            if (xml.getStringAttribute ("rate") == rateIds[(size_t) i])
                state.rate = (Rate) i;

        for (int i = 0; i < numScales; ++i)
            if (xml.getStringAttribute ("scale") == scaleIds[(size_t) i])
                state.scale = i;

        for (int i = 0; i < (int) voiceIds.size(); ++i)
            if (xml.getStringAttribute ("voice") == voiceIds[(size_t) i])
                state.voice = (Voice) i;

        for (int i = 0; i < numChords; ++i)
            if (xml.getStringAttribute ("chord") == chordIds[(size_t) i])
                state.chord = (Chord) i;

        if (auto* element = xml.getChildByName ("Evolution"))
        {
            auto& e = state.evolution;
            e.on = element->getBoolAttribute ("on", false);
            e.everyBars = juce::jlimit (1, 16, element->getIntAttribute ("everyBars", 4));
            e.notes = element->getBoolAttribute ("notes", true);
            e.velocity = element->getBoolAttribute ("velocity", true);
            e.rhythm = element->getBoolAttribute ("rhythm", false);
            e.repeats = element->getBoolAttribute ("repeats", true);
            e.amount = juce::jlimit (0.0f, 1.0f, (float) element->getDoubleAttribute ("amount", 0.25));
            e.identity = juce::jlimit (0.0f, 1.0f, (float) element->getDoubleAttribute ("identity", 0.7));
            e.generations = juce::jlimit (2, 32, element->getIntAttribute ("generations", 8));
        }

        for (auto index : readNumbers (xml.getStringAttribute ("alsoPlays")))
            if ((int) state.alsoPlays.size() < maxTargets)
                state.alsoPlays.push_back (index);

        for (auto index : readNumbers (xml.getStringAttribute ("chain")))
            if (index < numPatterns && (int) state.chain.size() < maxChain)
                state.chain.push_back (index);

        for (auto* element : xml.getChildWithTagNameIterator ("Pattern"))
        {
            const auto index = element->getIntAttribute ("index", -1);

            if (! juce::isPositiveAndBelow (index, numPatterns))
                continue;

            auto& pattern = state.patterns[(size_t) index];
            pattern.steps = juce::jlimit (1, maxSteps, element->getIntAttribute ("steps", 16));

            for (const auto& token : juce::StringArray::fromTokens (element->getStringAttribute ("hits"), " ", ""))
            {
                const auto parts = juce::StringArray::fromTokens (token, ":", "");

                if (parts.size() < 2)
                    continue;

                Hit hit;
                hit.step = parts[0].getIntValue();
                hit.pitch = parts[1].getIntValue();

                if (! juce::isPositiveAndBelow (hit.step, maxSteps) || ! juce::isPositiveAndBelow (hit.pitch, 128))
                    continue;

                if (parts.size() > 2) hit.velocity = juce::jlimit (1, 127, parts[2].getIntValue());
                if (parts.size() > 3) hit.gate = juce::jlimit (0.05f, 1.0f, parts[3].getFloatValue());
                if (parts.size() > 4) hit.chance = juce::jlimit (0.01f, 1.0f, parts[4].getFloatValue());
                if (parts.size() > 5) hit.repeats = juce::jlimit (1, 8, parts[5].getIntValue());
                if (parts.size() > 6) hit.nudge = juce::jlimit (-0.5f, 0.5f, parts[6].getFloatValue());
                if (parts.size() > 7) hit.pinned = parts[7] == "pin";

                pattern.set (hit);
            }
        }

        return state;
    }

    //==============================================================================

    void clearRow (Pattern& pattern, int pitch)
    {
        pattern.hits.erase (std::remove_if (pattern.hits.begin(), pattern.hits.end(), [=] (const Hit& h) { return h.pitch == pitch; }),
                            pattern.hits.end());
    }

    void fillRow (Pattern& pattern, int pitch, int every, const Hit& like)
    {
        clearRow (pattern, pitch);

        for (int step = 0; step < pattern.steps; step += std::max (1, every))
        {
            auto hit = like;
            hit.step = step;
            hit.pitch = pitch;
            pattern.set (hit);
        }
    }

    void shiftRow (Pattern& pattern, int pitch, int by)
    {
        std::vector<Hit> moved;

        for (const auto& hit : pattern.hits)
            if (hit.pitch == pitch && hit.step < pattern.steps)
                moved.push_back (hit);

        for (const auto& hit : moved)
            pattern.remove (hit.step, hit.pitch);

        for (auto hit : moved)
        {
            hit.step = ((hit.step + by) % pattern.steps + pattern.steps) % pattern.steps;
            pattern.set (hit);
        }
    }

    void shiftPattern (Pattern& pattern, int by)
    {
        std::vector<int> pitches;

        for (const auto& hit : pattern.hits)
            if (! contains (pitches, hit.pitch))
                pitches.push_back (hit.pitch);

        for (auto pitch : pitches)
            shiftRow (pattern, pitch, by);
    }

    void changeScale (State& state, int root, int scale)
    {
        root = ((root % 12) + 12) % 12;
        scale = juce::jlimit (0, numScales - 1, scale);

        const auto& oldSteps = scaleSteps (state.scale);
        const auto& newSteps = scaleSteps (scale);

        // La tonica nuova più vicina: la melodia resta alla stessa altezza, più o meno
        auto shift = root - state.root;

        if (shift > 5)  shift -= 12;
        if (shift < -6) shift += 12;

        for (auto& pattern : state.patterns)
        {
            const auto old = pattern.hits;
            pattern.hits.clear();

            for (auto hit : old)
            {
                const auto relative = hit.pitch - state.root;
                const auto octave = (int) std::floor (relative / 12.0);
                const auto within = relative - octave * 12;

                // Il grado della scala vecchia (una nota fuori scala prende quello sotto)
                size_t degree = 0;

                for (size_t i = 0; i < oldSteps.size(); ++i)
                    if (oldSteps[i] <= within)
                        degree = i;

                // Lo stesso grado nella scala nuova; se hanno un numero di note diverso, la nota più vicina
                auto newWithin = 0;

                if (oldSteps.size() == newSteps.size())
                {
                    newWithin = newSteps[degree];
                }
                else
                {
                    auto best = 99;

                    for (auto candidate : newSteps)
                        if (std::abs (candidate - oldSteps[degree]) < best)
                        {
                            best = std::abs (candidate - oldSteps[degree]);
                            newWithin = candidate;
                        }
                }

                hit.pitch = juce::jlimit (0, 127, state.root + shift + octave * 12 + newWithin);

                if (pattern.find (hit.step, hit.pitch) == nullptr)
                    pattern.set (hit);
            }
        }

        // Le righe spente o sole non hanno più senso con le note nuove
        state.muted.clear();
        state.soloed.clear();
        state.root = root;
        state.scale = scale;
    }

    int chordTones (const State& state, int pitch, std::array<int, 4>& tones)
    {
        const auto add = [&] (int count, std::initializer_list<int> intervals)
        {
            for (auto interval : intervals)
                tones[(size_t) count++] = std::min (127, pitch + interval);

            return count;
        };

        if (state.chord == Chord::octave) return add (0, { 0, 12 });
        if (state.chord == Chord::fifth)  return add (0, { 0, 7 });

        const auto& steps = scaleSteps (state.scale);
        const auto relative = pitch - state.root;
        const auto octave = (int) std::floor (relative / 12.0);
        const auto within = relative - octave * 12;
        const auto degree = (int) (std::find (steps.begin(), steps.end(), within) - steps.begin());
        const auto seventh = state.chord == Chord::seventh;

        // Le scale di 7 note: si salta una nota sì e una no (la terza, la quinta, la settima della scala)
        if (steps.size() == 7 && degree < 7)
        {
            const auto count = seventh ? 4 : 3;

            for (int k = 0; k < count; ++k)
            {
                const auto d = degree + 2 * k;
                tones[(size_t) k] = std::min (127, state.root + (octave + d / 7) * 12 + steps[(size_t) (d % 7)]);
            }

            return count;
        }

        // Le altre (pentatoniche, blues, cromatica) o una nota fuori scala: terza minore se la scala ce l'ha, se no maggiore
        const auto has = [&] (int interval) { return std::find (steps.begin(), steps.end(), (within + interval) % 12) != steps.end(); };
        const auto third = has (3) && ! has (4) ? 3 : 4;
        return seventh ? add (0, { 0, third, 7, has (11) && ! has (10) ? 11 : 10 }) : add (0, { 0, third, 7 });
    }

    void collect (const State& state, double startBeat, double endBeat, NoteList& out, size_t limit, const Evolved* evolved)
    {
        if (! state.on || endBeat <= 0.0)
            return;

        const auto length = beatsOf (state.rate);
        const auto swingDelay = isTriplet (state.rate) ? 0.0 : (2.0 * (double) state.swing - 1.0) * length;

        // Nudge, swing e Repeat spostano le note fino a mezzo step prima e quasi due dopo: si guardano anche gli step vicini
        const auto first = std::max ((juce::int64) 0, (juce::int64) std::floor (startBeat / length) - 2);
        const auto last = (juce::int64) std::floor (endBeat / length) + 1;

        for (auto n = first; n <= last; ++n)
        {
            const auto position = locate (state, n);

            if (position.pattern < 0)
                continue;

            // Con Evolution: la generazione di quel momento
            const auto generation = evolved != nullptr && ! evolved->generations.empty() ? generationAt (state, (double) n * length) : 0;
            const auto& pattern = generation > 0 && generation < (int) evolved->generations.size()
                                      ? evolved->generations[(size_t) generation][(size_t) position.pattern]
                                      : state.patterns[(size_t) position.pattern];
            const auto base = (double) n * length + ((n & 1) != 0 ? swingDelay : 0.0);
            const auto from = std::lower_bound (pattern.hits.begin(), pattern.hits.end(), position.step,
                                                [] (const Hit& h, int s) { return h.step < s; });

            // Mono: solo il più alto dello step (fra quelli che si sentono)
            const Hit* only = nullptr;

            if (state.voice == Voice::mono)
                for (auto hit = from; hit != pattern.hits.end() && hit->step == position.step; ++hit)
                    if (state.isAudible (hit->pitch))
                        only = &*hit;

            for (auto hit = from; hit != pattern.hits.end() && hit->step == position.step; ++hit)
            {
                if (! state.isAudible (hit->pitch) || (state.voice == Voice::mono && &*hit != only))
                    continue;

                if (hit->chance < 1.0f && roll (state.seed, n, hit->pitch) >= hit->chance)
                    continue;

                std::array<int, 4> tones { hit->pitch };
                const auto numTones = state.voice == Voice::chord ? chordTones (state, hit->pitch, tones) : 1;
                const auto repeats = juce::jlimit (1, 8, hit->repeats);
                const auto piece = length / repeats;

                for (int r = 0; r < repeats; ++r)
                {
                    const auto time = base + (double) hit->nudge * length + r * piece;

                    if (time < startBeat || time >= endBeat || time < 0.0)
                        continue;

                    for (int t = 0; t < numTones; ++t)
                    {
                        if (out.size() >= limit)
                            return;

                        MidiNote note;
                        note.pitch = tones[(size_t) t];
                        note.start = time;
                        note.length = std::max (0.01, (double) hit->gate * piece);
                        note.velocity = hit->velocity;
                        out.push_back (note);
                    }
                }
            }
        }
    }

    //==============================================================================
    // Evolution e Variation: piccoli cambiamenti, mai ai quadratini con il chiodo

    namespace
    {
        // La nota della scala "degrees" gradini sopra (o sotto) pitch; pitch se non è nella scala
        int moveInScale (const State& state, int pitch, int degrees)
        {
            const auto rows = scaleRows (state.root, state.scale, 0, 127); // dalla più alta
            const auto at = std::find (rows.begin(), rows.end(), pitch);

            if (at == rows.end())
                return pitch;

            const auto index = (int) (at - rows.begin()) - degrees;
            return juce::isPositiveAndBelow (index, (int) rows.size()) ? rows[(size_t) index] : pitch;
        }

        // Un quadratino a caso fra quelli che si possono toccare (-1 se nessuno)
        int pickFree (const Pattern& pattern, juce::Random& random)
        {
            std::vector<int> free;

            for (int i = 0; i < (int) pattern.hits.size(); ++i)
                if (! pattern.hits[(size_t) i].pinned && pattern.hits[(size_t) i].step < pattern.steps)
                    free.push_back (i);

            return free.empty() ? -1 : free[(size_t) random.nextInt ((int) free.size())];
        }

        // Un cambiamento di uno dei tipi accesi
        void mutateOnce (Pattern& pattern, const State& state, bool drumKit, const Evolution& kinds, juce::Random& random)
        {
            std::vector<int> choices;

            if (kinds.notes && ! drumKit) choices.push_back (0);
            if (kinds.velocity)           choices.push_back (1);
            if (kinds.rhythm)             choices.push_back (2);
            if (kinds.repeats)            choices.push_back (3);

            const auto index = pickFree (pattern, random);

            if (choices.empty() || index < 0)
                return;

            auto hit = pattern.hits[(size_t) index];

            switch (choices[(size_t) random.nextInt ((int) choices.size())])
            {
                case 0: // un gradino della scala, a volte due
                {
                    const auto degrees = (random.nextBool() ? 1 : -1) * (random.nextFloat() < 0.7f ? 1 : 2);
                    const auto pitch = moveInScale (state, hit.pitch, degrees);

                    if (pitch != hit.pitch && pattern.find (hit.step, pitch) == nullptr)
                    {
                        pattern.remove (hit.step, hit.pitch);
                        hit.pitch = pitch;
                        pattern.set (hit);
                    }

                    return;
                }

                case 1: // più forte o più piano
                {
                    const auto change = (15 + random.nextInt (21)) * (random.nextBool() ? 1 : -1);
                    pattern.find (hit.step, hit.pitch)->velocity = juce::jlimit (25, 127, hit.velocity + change);
                    return;
                }

                case 2: // il ritmo: spostare di uno step, aggiungere un colpo leggero, togliere un colpo
                {
                    const auto what = random.nextInt (3);

                    if (what == 0)
                    {
                        const auto step = ((hit.step + (random.nextBool() ? 1 : -1)) % pattern.steps + pattern.steps) % pattern.steps;

                        if (pattern.find (step, hit.pitch) == nullptr)
                        {
                            pattern.remove (hit.step, hit.pitch);
                            hit.step = step;
                            pattern.set (hit);
                        }
                    }
                    else if (what == 1)
                    {
                        const auto step = random.nextInt (pattern.steps);

                        if (pattern.find (step, hit.pitch) == nullptr)
                        {
                            hit.step = step;
                            hit.velocity = 45 + random.nextInt (31);
                            hit.repeats = 1;
                            hit.nudge = 0.0f;
                            pattern.set (hit);
                        }
                    }
                    else if (pattern.hits.size() > 2)
                    {
                        pattern.remove (hit.step, hit.pitch);
                    }

                    return;
                }

                default: // un rullino che compare, o che sparisce
                {
                    pattern.find (hit.step, hit.pitch)->repeats = hit.repeats == 1 ? 2 + random.nextInt (2) : 1;
                    return;
                }
            }
        }

        // Un passo indietro verso l'originale: un quadratino diverso torna com'era
        void revertOne (Pattern& pattern, const Pattern& original, juce::Random& random)
        {
            std::vector<std::pair<int, int>> different; // step e nota

            for (const auto& hit : pattern.hits)
            {
                const auto* before = original.find (hit.step, hit.pitch);

                if (before == nullptr || before->velocity != hit.velocity || before->repeats != hit.repeats)
                    different.push_back ({ hit.step, hit.pitch });
            }

            for (const auto& hit : original.hits)
                if (pattern.find (hit.step, hit.pitch) == nullptr)
                    different.push_back ({ hit.step, hit.pitch });

            if (different.empty())
                return;

            const auto [step, pitch] = different[(size_t) random.nextInt ((int) different.size())];

            if (const auto* before = original.find (step, pitch))
                pattern.set (*before);
            else
                pattern.remove (step, pitch);
        }

        juce::int64 mix (juce::uint32 seed, int a, int b)
        {
            auto x = (juce::uint64) seed * 0x9e3779b97f4a7c15ull + (juce::uint64) (a + 1) * 0xbf58476d1ce4e5b9ull + (juce::uint64) (b + 1) * 0x94d049bb133111ebull;
            x ^= x >> 31;
            return (juce::int64) (x & 0x7fffffffffffffffull);
        }
    }

    int distance (const Pattern& a, const Pattern& b)
    {
        auto count = 0;

        for (const auto& hit : a.hits)
        {
            const auto* other = b.find (hit.step, hit.pitch);

            if (other == nullptr || other->velocity != hit.velocity || other->repeats != hit.repeats)
                ++count;
        }

        for (const auto& hit : b.hits)
            if (a.find (hit.step, hit.pitch) == nullptr)
                ++count;

        return count;
    }

    Evolved evolve (const State& state, bool drumKit)
    {
        Evolved evolved;
        const auto& e = state.evolution;

        if (! e.on || e.generations < 2)
            return evolved;

        evolved.generations.resize ((size_t) e.generations);
        evolved.generations[0] = state.patterns;

        for (int p = 0; p < numPatterns; ++p)
        {
            const auto& original = state.patterns[(size_t) p];
            auto current = original;

            // Quanto cambia a ogni generazione, e quanto lontano può andare dall'originale
            const auto size = std::max (4, (int) original.hits.size());
            const auto changes = std::max (1, juce::roundToInt (e.amount * (float) size * 0.5f));
            const auto budget = std::max (1, juce::roundToInt ((1.0f - e.identity) * (float) size));

            for (int g = 1; g < e.generations; ++g)
            {
                if (! original.hits.empty())
                {
                    juce::Random random (mix (state.seed, p, g));

                    for (int c = 0; c < changes; ++c)
                        mutateOnce (current, state, drumKit, e, random);

                    for (int guard = 0; distance (current, original) > budget && guard < 64; ++guard)
                        revertOne (current, original, random);
                }

                evolved.generations[(size_t) g][(size_t) p] = current;
            }
        }

        return evolved;
    }

    int generationAt (const State& state, double beat)
    {
        const auto& e = state.evolution;

        if (! e.on || e.generations < 2 || beat < 0.0)
            return 0;

        const auto bar = (juce::int64) std::floor (beat / 4.0);
        return (int) ((bar / std::max (1, e.everyBars)) % e.generations);
    }

    Pattern vary (const Pattern& pattern, Variation how, const State& state, bool drumKit, juce::uint32 seed)
    {
        auto result = pattern;
        juce::Random random ((juce::int64) seed);

        if (how == Variation::fill)
        {
            // Negli ultimi 4 step: nella batteria una rullata sulla riga più "da rullo" (rullante, clap, tom), che cresce;
            // nelle note una scala che sale dall'ultima nota
            const auto from = std::max (0, pattern.steps - 4);

            for (int step = from; step < pattern.steps; ++step)
                for (const auto& hit : std::vector<Hit> (result.hits))
                    if (hit.step == step && ! hit.pinned)
                        result.remove (hit.step, hit.pitch);

            if (pattern.hits.empty())
                return result;

            auto pitch = pattern.hits.back().pitch;

            if (drumKit)
            {
                // Il rullante: la riga (non la più bassa, di solito la cassa) con più colpi sul 2 e sul 4; a pari merito
                // quella con più colpi
                std::map<int, int> counts;

                for (const auto& hit : pattern.hits)
                    counts[hit.pitch] += hit.step % 8 == 4 ? 100 : 1;

                auto best = 0;
                const auto lowest = pattern.hits.empty() ? 0 : std::min_element (pattern.hits.begin(), pattern.hits.end(),
                                                                                  [] (const Hit& a, const Hit& b) { return a.pitch < b.pitch; })->pitch;

                for (const auto& [rowPitch, count] : counts)
                    if (rowPitch != lowest && count > best)
                    {
                        best = count;
                        pitch = rowPitch;
                    }
            }

            for (int step = from, k = 0; step < pattern.steps; ++step, ++k)
            {
                if (result.find (step, pitch) != nullptr)
                    continue;

                Hit hit;
                hit.step = step;
                hit.pitch = drumKit ? pitch : moveInScale (state, pitch, k + 1);
                hit.velocity = 70 + k * 15;
                hit.gate = drumKit ? 1.0f : 0.6f;
                hit.repeats = drumKit ? (k < 2 ? 2 : (k == 2 ? 3 : 4)) : (k == 3 ? 2 : 1);
                result.set (hit);
            }

            return result;
        }

        Evolution kinds;
        kinds.rhythm = true;
        const auto changes = how == Variation::light ? 2 + random.nextInt (2) : 5 + random.nextInt (4);

        for (int c = 0; c < changes; ++c)
            mutateOnce (result, state, drumKit, kinds, random);

        return result;
    }

    //==============================================================================
    // Generate

    juce::String styleName (DrumStyle style)
    {
        static const std::array<const char*, numDrumStyles> names {
            "Techno", "Minimal", "House", "Trance", "Synthwave", "Breakbeat", "Trap",
            "Outrun", "Darksynth", "Italo disco", "Dreamwave", "Acid techno", "Industrial", "Dub techno", "Underground", "Hardgroove",
            "Deep house", "Tech house", "Progressive house", "Psytrance", "EDM (big room)", "Electro", "Liquid drum and bass", "Jungle",
            "UK garage", "IDM", "Downtempo", "Lo-fi hip-hop" };
        return names[(size_t) style];
    }

    juce::String lineName (Line line)
    {
        static const std::array<const char*, numLines> names {
            "Acid bassline", "Synthwave bass", "Trance arpeggio", "Minimal stab", "Melody",
            "Outrun arpeggio", "Italo octave bass", "Synthwave chords", "Darksynth riff", "Rolling bass", "Dub chord stab",
            "Industrial ostinato", "Hypnotic loop", "Deep house chords", "House piano", "House bass", "Trance gate", "EDM lead",
            "Supersaw chords", "Reese bass", "Electro bass", "IDM melody", "Berlin school" };
        return names[(size_t) line];
    }

    juce::String familyName (int family)
    {
        static const std::array<const char*, numFamilies> names { "Synthwave", "Techno", "House", "Trance and EDM", "Breaks and bass", "Experimental" };
        return names[(size_t) juce::jlimit (0, numFamilies - 1, family)];
    }

    std::vector<DrumStyle> drumStylesIn (int family)
    {
        using S = DrumStyle;
        static const std::array<std::vector<DrumStyle>, numFamilies> families {
            std::vector<DrumStyle> { S::synthwave, S::outrun, S::darksynth, S::italo, S::dreamwave },
            std::vector<DrumStyle> { S::techno, S::minimal, S::acidTechno, S::industrial, S::dubTechno, S::underground, S::hardgroove },
            std::vector<DrumStyle> { S::house, S::deepHouse, S::techHouse, S::progressiveHouse },
            std::vector<DrumStyle> { S::trance, S::psytrance, S::edm },
            std::vector<DrumStyle> { S::breakbeat, S::electro, S::liquidDnb, S::jungle, S::ukGarage },
            std::vector<DrumStyle> { S::idm, S::downtempo, S::lofi, S::trap } };
        return families[(size_t) juce::jlimit (0, numFamilies - 1, family)];
    }

    std::vector<Line> linesIn (int family)
    {
        using L = Line;
        static const std::array<std::vector<Line>, numFamilies> families {
            std::vector<Line> { L::synthwaveBass, L::outrunArp, L::italoBass, L::synthwaveChords, L::darksynthRiff },
            std::vector<Line> { L::acid, L::rollingBass, L::minimalStab, L::dubChord, L::industrialOstinato, L::hypnoticLoop },
            std::vector<Line> { L::deepHouseChords, L::housePiano, L::houseBass },
            std::vector<Line> { L::tranceArp, L::tranceGate, L::edmLead, L::supersawChords },
            std::vector<Line> { L::reeseBass, L::electroBass },
            std::vector<Line> { L::idmMelody, L::berlinSchool, L::melody } };
        return families[(size_t) juce::jlimit (0, numFamilies - 1, family)];
    }

    Pattern generateDrums (DrumStyle style, const std::array<juce::String, 16>& padNames, int firstPadNote, int steps, juce::uint32 seed)
    {
        juce::Random random ((juce::int64) seed);

        // I pad dal nome; se non c'è, il posto del kit 808 di Sol Drum
        const auto pad = [&] (std::initializer_list<const char*> words, std::initializer_list<const char*> without, int fallback)
        {
            for (int i = 0; i < 16; ++i)
            {
                const auto name = padNames[(size_t) i].toLowerCase();
                auto found = false;

                for (auto* word : words)
                    found = found || name.contains (word);

                for (auto* word : without)
                    found = found && ! name.contains (word);

                if (found)
                    return firstPadNote + i;
            }

            return firstPadNote + fallback;
        };

        const auto kick = pad ({ "kick", "bd" }, {}, 0);
        const auto snare = pad ({ "snare", "sd" }, {}, 2);
        const auto clap = pad ({ "clap" }, {}, 3);
        const auto closedHat = pad ({ "closed", "chh", "hat", "hh" }, { "open", "ohh" }, 6);
        const auto openHat = pad ({ "open", "ohh" }, {}, 10);
        const auto rim = pad ({ "rim", "perc", "cowbell", "shaker" }, {}, 1);
        const auto tom = pad ({ "tom" }, {}, 5);
        const auto lowTom = pad ({ "low tom", "lt" }, {}, 5);
        const auto midTom = pad ({ "mid tom", "mt" }, {}, 9);
        const auto highTom = pad ({ "high tom", "hi tom", "ht" }, {}, 13);
        const auto crash = pad ({ "crash" }, {}, 14);
        const auto ride = pad ({ "ride" }, {}, 15);

        Pattern pattern;
        pattern.steps = juce::jlimit (1, maxSteps, steps);

        const auto put = [&] (int pitch, int step, int velocity, float chance = 1.0f, int repeats = 1, float nudge = 0.0f)
        {
            if (step >= pattern.steps)
                return;

            Hit hit;
            hit.step = step;
            hit.pitch = pitch;
            hit.velocity = juce::jlimit (1, 127, velocity);
            hit.gate = 1.0f;
            hit.chance = chance;
            hit.repeats = repeats;
            hit.nudge = nudge;
            pattern.set (hit);
        };

        // Battuta dopo battuta (16 step l'una), con qualche differenza fra una battuta e l'altra
        for (int bar = 0; bar * 16 < pattern.steps; ++bar)
        {
            const auto at = [bar] (int s) { return bar * 16 + s; };
            const auto last = (bar + 1) * 16 >= pattern.steps;

            const auto first = bar == 0;
            const auto fourOnTheFloor = [&] (int velocity) { for (int s : { 0, 4, 8, 12 }) put (kick, at (s), velocity); };
            const auto offbeatOpen = [&] (int velocity) { for (int s : { 2, 6, 10, 14 }) put (openHat, at (s), velocity); };
            const auto sixteenths = [&] (int pitch, int strong, int weak, bool skipOffbeats)
            {
                for (int s = 0; s < 16; ++s)
                    if (! skipOffbeats || s % 4 != 2)
                        put (pitch, at (s), s % 2 == 0 ? strong : weak);
            };

            switch (style)
            {
                // --- Synthwave ---

                case DrumStyle::outrun:
                    fourOnTheFloor (118);
                    for (int s : { 4, 12 }) put (snare, at (s), 127);
                    sixteenths (closedHat, 80, 55, false);
                    if (random.nextBool()) put (openHat, at (14), 85);
                    if (first) put (crash, at (0), 90);
                    if (last) { put (highTom, at (12), 100); put (midTom, at (13), 105); put (lowTom, at (14), 110); put (lowTom, at (15), 115); }
                    break;

                case DrumStyle::darksynth:
                    put (kick, at (0), 127);
                    put (kick, at (8), 125);
                    put (kick, at (random.nextBool() ? 3 : 10), 118);
                    if (random.nextBool()) put (kick, at (14), 110);
                    for (int s : { 4, 12 }) { put (snare, at (s), 127); put (clap, at (s), 110); }
                    for (int s = 0; s < 16; s += 2) put (closedHat, at (s), s % 4 == 0 ? 95 : 75);
                    if (last) for (int s : { 12, 13, 14, 15 }) put (snare, at (s), 90 + (s - 12) * 10, 1.0f, s >= 14 ? 2 : 1);
                    break;

                case DrumStyle::italo:
                    fourOnTheFloor (115);
                    for (int s : { 4, 12 }) { put (snare, at (s), 110); put (clap, at (s), 95); }
                    offbeatOpen (95);
                    for (int s = 1; s < 16; s += 2) put (closedHat, at (s), 45 + random.nextInt (15));
                    put (rim, at (random.nextBool() ? 6 : 14), 75); // il campanaccio
                    break;

                case DrumStyle::dreamwave:
                    put (kick, at (0), 105);
                    put (kick, at (8), 100);
                    if (random.nextBool()) put (kick, at (11), 85);
                    for (int s : { 4, 12 }) put (snare, at (s), 110);
                    for (int s = 0; s < 16; s += 2) put (closedHat, at (s), 55 + random.nextInt (15), 0.9f);
                    if (first) put (crash, at (0), 70);
                    if (random.nextBool()) put (rim, at (2 * random.nextInt (8) + 1), 50);
                    break;

                // --- Techno ---

                case DrumStyle::acidTechno:
                    fourOnTheFloor (125);
                    for (int s : { 4, 12 }) put (clap, at (s), 100);
                    offbeatOpen (95);
                    sixteenths (closedHat, 85, 60, true);

                    for (int k = 0; k < 2; ++k)
                        put (rim, at (2 * random.nextInt (8) + 1), 70 + random.nextInt (30), 1.0f, random.nextFloat() < 0.3f ? 2 : 1);

                    break;

                case DrumStyle::industrial:
                    fourOnTheFloor (127);
                    if (random.nextBool()) put (kick, at (random.nextBool() ? 14 : 15), 115);
                    for (int s : { 4, 12 }) put (snare, at (s), 120);
                    put (clap, at (12), 110, 1.0f, 2);
                    sixteenths (closedHat, 100, 80, false);
                    for (int k = 0; k < 3; ++k) put (rim, at (random.nextInt (16)), 90 + random.nextInt (30), 1.0f, 1 + random.nextInt (3));
                    put (lowTom, at (random.nextBool() ? 7 : 11), 110);
                    break;

                case DrumStyle::dubTechno:
                    fourOnTheFloor (110);
                    for (int s : { 2, 6, 10, 14 }) put (closedHat, at (s), 60, 1.0f, 1, 0.05f);
                    put (clap, at (12), 70, 0.5f);
                    for (int k = 0; k < 2; ++k) put (rim, at (2 * random.nextInt (8) + 1), 50 + random.nextInt (20), 0.5f);
                    break;

                case DrumStyle::underground:
                {
                    fourOnTheFloor (120);
                    // Una figura di percussione che gira su sé stessa: uguale in ogni battuta, ipnotica
                    static const std::array<std::array<int, 3>, 3> figures { { { 3, 6, 11 }, { 3, 7, 10 }, { 1, 6, 13 } } };
                    const auto& figure = figures[(size_t) (seed % 3)];
                    for (auto s : figure) put (rim, at (s), 75);
                    for (int s = 0; s < 16; ++s) if (s % 4 != 0) put (closedHat, at (s), 50 + random.nextInt (20), 0.8f);
                    put (openHat, at (10), 80);
                    if (random.nextBool()) put (clap, at (12), 80);
                    break;
                }

                case DrumStyle::hardgroove:
                    fourOnTheFloor (122);
                    for (int s : { 4, 12 }) put (clap, at (s), 90);
                    offbeatOpen (85);
                    sixteenths (closedHat, 75, 60, true);
                    for (int s : { 1, 3, 6, 9, 11, 14 }) put (rim, at (s), 60 + random.nextInt (30));
                    for (int s : { 3, 7, 11, 15 }) put (s % 8 == 3 ? lowTom : midTom, at (s), 80, 0.7f);
                    break;

                // --- House ---

                case DrumStyle::deepHouse:
                    fourOnTheFloor (108);
                    for (int s : { 4, 12 }) put (clap, at (s), 85, 1.0f, 1, 0.04f);
                    for (int s : { 2, 6, 10, 14 }) put (closedHat, at (s), 75);
                    for (int s = 1; s < 16; s += 2) put (rim, at (s), 40 + random.nextInt (15), 0.7f, 1, 0.1f); // lo shaker, un po' dopo
                    break;

                case DrumStyle::techHouse:
                    fourOnTheFloor (118);
                    for (int s : { 4, 12 }) put (clap, at (s), 100);
                    offbeatOpen (90);
                    sixteenths (closedHat, 70, 50, true);
                    for (int s : { 3, 7, 11 }) if (random.nextFloat() < 0.6f) put (rim, at (s), 70 + random.nextInt (25));
                    break;

                case DrumStyle::progressiveHouse:
                    fourOnTheFloor (120);
                    for (int s : { 4, 12 }) put (clap, at (s), 95);
                    offbeatOpen (85);
                    sixteenths (closedHat, 65, 45, true);
                    for (int s : { 0, 4, 8, 12 }) put (ride, at (s), 60);
                    if (first) put (crash, at (0), 95);
                    break;

                // --- Trance and EDM ---

                case DrumStyle::psytrance:
                    fourOnTheFloor (127);
                    offbeatOpen (100);
                    for (int s : { 1, 3, 5, 7, 9, 11, 13, 15 }) put (closedHat, at (s), 60 + random.nextInt (15));
                    if (random.nextBool()) put (clap, at (12), 90);
                    if (last) put (snare, at (14), 95, 1.0f, 3);
                    break;

                case DrumStyle::edm:
                    fourOnTheFloor (127);
                    for (int s : { 4, 12 }) { put (clap, at (s), 125); put (snare, at (s), 115); }
                    offbeatOpen (100);
                    for (int s = 1; s < 16; s += 2) put (closedHat, at (s), 50);
                    if (first) put (crash, at (0), 110);

                    // L'ultima battuta prepara il drop: il rullante si infittisce e cresce
                    if (last && pattern.steps >= 32)
                        for (int s = 8; s < 16; ++s) put (snare, at (s), 80 + (s - 8) * 6, 1.0f, s < 12 ? 1 : (s < 14 ? 2 : 4));
                    break;

                // --- Breaks and bass ---

                case DrumStyle::electro:
                    put (kick, at (0), 120);
                    put (kick, at (6), 110);
                    put (kick, at (10), 115);
                    for (int s : { 4, 12 }) { put (snare, at (s), 115); put (clap, at (s), 95); }
                    sixteenths (closedHat, 80, 55, false);
                    if (random.nextBool()) put (rim, at (3), 80);
                    if (random.nextBool()) put (rim, at (11), 75);
                    if (last) { put (highTom, at (13), 95); put (midTom, at (14), 100); put (lowTom, at (15), 105); }
                    break;

                case DrumStyle::liquidDnb:
                    put (kick, at (0), 115);
                    put (kick, at (10), 105);
                    if (random.nextBool()) put (kick, at (random.nextBool() ? 2 : 11), 90);
                    for (int s : { 4, 12 }) put (snare, at (s), 115);
                    for (int s : { 7, 9, 15 }) put (snare, at (s), 40, 0.6f); // i colpi fantasma
                    for (int s = 0; s < 16; s += 2) put (random.nextFloat() < 0.3f ? ride : closedHat, at (s), 70);
                    for (int s = 1; s < 16; s += 2) put (closedHat, at (s), 40, 0.5f);
                    break;

                case DrumStyle::jungle:
                    put (kick, at (0), 120);
                    put (kick, at (10), 115);
                    if (random.nextBool()) put (kick, at (2), 100);
                    put (snare, at (4), 120);
                    put (snare, at (12), 120);
                    for (int s : { 7, 9, 14 }) put (snare, at (s), 55 + random.nextInt (25), 1.0f, random.nextFloat() < 0.25f ? 2 : 1);
                    if (random.nextBool()) put (snare, at (15), 70);
                    for (int s = 0; s < 16; s += 2) put (ride, at (s), 65);
                    break;

                case DrumStyle::ukGarage:
                    put (kick, at (0), 118);
                    put (kick, at (random.nextBool() ? 10 : 11), 105);
                    for (int s : { 4, 12 }) { put (snare, at (s), 105); put (clap, at (s), 95); }

                    // I charleston saltellanti: quelli in levare arrivano tardi (lo swing del 2-step)
                    for (int s = 0; s < 16; ++s) put (closedHat, at (s), s % 2 == 0 ? 70 : 45, 1.0f, 1, s % 2 == 1 ? 0.15f : 0.0f);
                    if (random.nextBool()) put (openHat, at (14), 75);
                    if (random.nextBool()) put (rim, at (random.nextBool() ? 7 : 15), 60);
                    break;

                // --- Experimental ---

                case DrumStyle::idm:
                {
                    // Colpi spezzati: la cassa dove capita, il rullante spostato, i charleston a raffica e un po' fuori posto
                    put (kick, at (0), 120);
                    const auto kicks = 2 + random.nextInt (3);
                    for (int k = 0; k < kicks; ++k) put (kick, at (random.nextInt (16)), 90 + random.nextInt (30), 0.8f);
                    for (int s : { 4, 12 }) put (snare, at (juce::jlimit (0, 15, s + random.nextInt (3) - 1)), 110);

                    for (int s = 0; s < 16; ++s)
                        if (random.nextFloat() < 0.6f)
                            put (closedHat, at (s), 50 + random.nextInt (60), 0.5f + 0.5f * random.nextFloat(),
                                 random.nextFloat() < 0.3f ? 2 + random.nextInt (5) : 1, (random.nextFloat() - 0.5f) * 0.4f);

                    for (int k = 0; k < 2; ++k) put (rim, at (random.nextInt (16)), 70 + random.nextInt (50), 1.0f, 4 + random.nextInt (5));
                    break;
                }

                case DrumStyle::downtempo:
                    put (kick, at (0), 110);
                    if (random.nextBool()) put (kick, at (7), 90);
                    put (kick, at (10), 100);
                    put (snare, at (8), 110);
                    for (int s = 0; s < 16; s += 2) put (closedHat, at (s), 60, 1.0f, 1, s % 4 == 2 ? 0.12f : 0.0f);
                    put (rim, at (12), 45, 0.7f);
                    break;

                case DrumStyle::lofi:
                    put (kick, at (0), 105 + random.nextInt (15));
                    put (kick, at (10), 95 + random.nextInt (15));
                    if (random.nextBool()) put (kick, at (random.nextBool() ? 3 : 7), 80);
                    for (int s : { 4, 12 }) put (snare, at (s), 95 + random.nextInt (20), 1.0f, 1, 0.08f); // pigro, un po' dopo
                    for (int s = 0; s < 16; s += 2) put (closedHat, at (s), 50 + random.nextInt (30), 1.0f, 1, s % 4 == 2 ? 0.15f : 0.0f);
                    if (random.nextBool()) put (openHat, at (14), 65);
                    break;

                case DrumStyle::techno:
                    for (int s : { 0, 4, 8, 12 }) put (kick, at (s), 120);
                    for (int s : { 4, 12 }) put (clap, at (s), 100);
                    for (int s : { 2, 6, 10, 14 }) put (openHat, at (s), 90);

                    // I charleston tutti al loro posto (con Chance i sedicesimi saltavano e il groove zoppicava):
                    // l'accento solo con la velocity
                    for (int s = 0; s < 16; ++s)
                        if (s % 4 != 2)
                            put (closedHat, at (s), s % 2 == 0 ? 85 : 60);

                    put (rim, at (7 + 8 * random.nextInt (2)), 70);
                    break;

                case DrumStyle::minimal:
                    for (int s : { 0, 4, 8, 12 }) put (kick, at (s), 115);
                    for (int s : { 2, 6, 10, 14 }) put (closedHat, at (s), 70, 1.0f, 1, -0.06f);
                    put (clap, at (12), 90, 0.75f);

                    for (int k = 0; k < 3; ++k)
                        put (rim, at (1 + 2 * random.nextInt (8)), 55 + random.nextInt (30), 0.5f + 0.1f * (float) random.nextInt (4), 1, 0.08f);

                    break;

                case DrumStyle::house:
                    for (int s : { 0, 4, 8, 12 }) put (kick, at (s), 118);
                    for (int s : { 4, 12 }) put (clap, at (s), 105);
                    for (int s : { 2, 6, 10, 14 }) put (openHat, at (s), 85);
                    for (int s : { 1, 3, 5, 7, 9, 11, 13, 15 }) put (closedHat, at (s), 50 + random.nextInt (20));
                    if (random.nextBool()) put (rim, at (7), 60);
                    break;

                case DrumStyle::trance:
                    for (int s : { 0, 4, 8, 12 }) put (kick, at (s), 122);
                    for (int s : { 4, 12 }) put (clap, at (s), 95);
                    for (int s : { 2, 6, 10, 14 }) put (openHat, at (s), 95);
                    for (int s = 0; s < 16; ++s) if (s % 4 != 2) put (closedHat, at (s), s % 4 == 0 ? 75 : 55);
                    if (last) put (snare, at (15), 90, 1.0f, 2);
                    break;

                case DrumStyle::synthwave:
                    put (kick, at (0), 120);
                    put (kick, at (8), 115);
                    if (random.nextBool()) put (kick, at (10), 100);
                    for (int s : { 4, 12 }) put (snare, at (s), 125);
                    for (int s = 0; s < 16; s += 2) put (closedHat, at (s), s % 4 == 0 ? 85 : 65);
                    if (last) { put (tom, at (13), 90); put (tom, at (14), 100); put (tom, at (15), 110); }
                    break;

                case DrumStyle::breakbeat:
                    put (kick, at (0), 120);
                    put (kick, at (10), 110);
                    if (random.nextBool()) put (kick, at (3), 95);
                    for (int s : { 4, 12 }) put (snare, at (s), 120);
                    put (snare, at (random.nextBool() ? 7 : 15), 50);
                    for (int s = 0; s < 16; s += 2) put (closedHat, at (s), 75, 1.0f, 1, 0.0f);
                    break;

                case DrumStyle::trap:
                    put (kick, at (0), 125);
                    put (kick, at (random.nextBool() ? 7 : 11), 115);
                    if (random.nextBool()) put (kick, at (14), 105);
                    put (clap, at (8), 120);

                    for (int s = 0; s < 16; s += 2)
                    {
                        const auto roll = random.nextFloat() < 0.3f;
                        put (closedHat, at (s), 80, 1.0f, roll ? 2 + random.nextInt (2) : 1);
                    }

                    if (random.nextBool()) put (openHat, at (14), 80);
                    break;
            }
        }

        return pattern;
    }

    Pattern generateLine (Line line, const State& state, int steps, juce::uint32 seed)
    {
        juce::Random random ((juce::int64) seed);
        Pattern pattern;
        pattern.steps = juce::jlimit (1, maxSteps, steps);

        // Le note della scala, dal basso: degree 0 è la tonica dell'ottava "octave" (La 2 = ottava 2)
        const auto& scale = scaleSteps (state.scale);
        const auto n = (int) scale.size();
        const auto note = [&] (int octave, int degree)
        {
            const auto o = octave + (int) std::floor ((double) degree / n);
            const auto d = ((degree % n) + n) % n;
            return juce::jlimit (0, 127, state.root + 12 * (o + 1) + scale[(size_t) d]);
        };

        const auto put = [&] (int step, int pitch, int velocity, float gate, int repeats = 1)
        {
            if (step >= pattern.steps)
                return;

            Hit hit;
            hit.step = step;
            hit.pitch = pitch;
            hit.velocity = juce::jlimit (1, 127, velocity);
            hit.gate = gate;
            hit.repeats = repeats;
            pattern.set (hit);
        };

        // Gli accordi delle battute (gradi della scala): i - VI - III - VII nelle scale di 7 note, la tonica nelle altre
        const auto chordOf = [&] (int bar)
        {
            static const std::array<int, 4> progression { 0, 5, 2, 6 };
            return n == 7 ? progression[(size_t) (bar % 4)] : 0;
        };

        // Un accordo della scala su uno step: la nota del grado e poi una sì e una no (terza, quinta, settima, nona)
        const auto chord = [&] (int step, int octave, int degree, int notes, int velocity, float gate)
        {
            for (int k = 0; k < notes; ++k)
                put (step, note (octave, degree + 2 * k), velocity, gate);
        };

        const auto bars = std::max (1, (pattern.steps + 15) / 16);

        switch (line)
        {
            // --- Synthwave ---

            case Line::outrunArp:
            {
                static const std::array<int, 4> shape { 0, 2, 4, 7 }; // tonica, terza, quinta, ottava (gradi di 7 note)

                for (int s = 0; s < pattern.steps; ++s)
                {
                    const auto up = (s / 4) % 2 == 0;
                    const auto k = up ? s % 4 : 3 - s % 4;
                    put (s, note (3, chordOf (s / 16) + (n == 7 ? shape[(size_t) k] : k * 2)), s % 4 == 0 ? 110 : 80, 0.5f);
                }
                break;
            }

            case Line::italoBass:
                for (int s = 0; s < pattern.steps; ++s)
                    put (s, note (s % 2 == 0 ? 1 : 2, chordOf (s / 16)), s % 2 == 0 ? 105 : 80, 0.5f);
                break;

            case Line::synthwaveChords:
                // Gli accordi che pulsano a ottavi, uno per battuta (i - VI - III - VII)
                for (int s = 0; s < pattern.steps; s += 2)
                    chord (s, 3, chordOf (s / 16), 3, s % 4 == 0 ? 95 : 75, 1.0f);
                break;

            case Line::darksynthRiff:
            {
                // Un riff cattivo di 8 sedicesimi sulla tonica, ripetuto: la stessa nota con qualche salto
                std::array<int, 8> riff {};
                std::array<bool, 8> plays {};

                for (size_t i = 0; i < riff.size(); ++i)
                {
                    const auto r = random.nextFloat();
                    riff[i] = i == 0 || r < 0.55f ? 0 : r < 0.7f ? n : r < 0.82f ? 1 : r < 0.92f ? -1 : 2;
                    plays[i] = i == 0 || random.nextFloat() < 0.8f;
                }

                for (int s = 0; s < pattern.steps; ++s)
                    if (plays[(size_t) (s % 8)])
                        put (s, note (1, riff[(size_t) (s % 8)]), s % 4 == 0 ? 120 : 90, 0.6f);
                break;
            }

            // --- Techno ---

            case Line::rollingBass:
                // Il basso che rotola: i sedicesimi fra una cassa e l'altra
                for (int s = 0; s < pattern.steps; ++s)
                    if (s % 4 != 0)
                        put (s, note (1, s % 4 == 3 && random.nextFloat() < 0.25f ? n : 0), s % 4 == 2 ? 100 : 80, 0.45f);
                break;

            case Line::dubChord:
                for (int bar = 0; bar < bars; ++bar)
                {
                    static const std::array<int, 4> places { 3, 6, 10, 11 };
                    chord (bar * 16 + places[(size_t) random.nextInt (4)], 3, 0, 3 + random.nextInt (2), 75 + random.nextInt (20), 0.3f);

                    if (random.nextBool())
                        chord (bar * 16 + 14, 3, 0, 3, 60, 0.3f);
                }
                break;

            case Line::industrialOstinato:
                // Sedicesimi martellanti, accenti a gruppi di 3 + 3 + 2
                for (int s = 0; s < pattern.steps; ++s)
                {
                    const auto accent = s % 8 == 0 || s % 8 == 3 || s % 8 == 6;
                    put (s, note (1, accent && random.nextFloat() < 0.2f ? 1 : 0), accent ? 120 : 65, accent ? 0.7f : 0.35f);
                }
                break;

            case Line::hypnoticLoop:
            {
                // Una figura corta (3, 5 o 7 step) che gira contro la battuta: torna al suo posto solo ogni tanto
                const auto length = 3 + 2 * random.nextInt (3);
                std::vector<int> figure;

                for (int i = 0; i < length; ++i)
                    figure.push_back (i == 0 || random.nextFloat() < 0.5f ? (int) (random.nextInt (4) == 0 ? n : 2 * random.nextInt (3)) : -100);

                for (int s = 0; s < pattern.steps; ++s)
                    if (const auto d = figure[(size_t) (s % length)]; d > -100)
                        put (s, note (3, d), s % length == 0 ? 100 : 80, 0.4f);
                break;
            }

            // --- House ---

            case Line::deepHouseChords:
            {
                static const std::array<std::array<int, 4>, 3> rhythms { { { 0, 3, 6, 10 }, { 2, 6, 10, 14 }, { 0, 6, 10, -1 } } };
                const auto& rhythm = rhythms[(size_t) random.nextInt (3)];

                for (int bar = 0; bar < bars; ++bar)
                    for (const auto s : rhythm)
                        if (s >= 0)
                            chord (bar * 16 + s, 3, chordOf (bar), 4 + random.nextInt (2), 80 + random.nextInt (15), 0.6f); // settime e none
                break;
            }

            case Line::housePiano:
                for (int bar = 0; bar < bars; ++bar)
                {
                    for (const auto s : { 2, 6, 10, 14 })
                        chord (bar * 16 + s, 3, chordOf (bar), 3, 100, 0.4f);

                    if (random.nextBool())
                        chord (bar * 16 + 15, 3, chordOf (bar + 1), 3, 85, 0.4f); // l'accordo dopo arriva in anticipo
                }
                break;

            case Line::houseBass:
                for (int s = 2; s < pattern.steps; s += 4)
                {
                    put (s, note (1, chordOf (s / 16)), 105, 0.6f);

                    if (random.nextFloat() < 0.4f)
                        put (s + 1, note (2, chordOf (s / 16)), 80, 0.4f);
                }
                break;

            // --- Trance and EDM ---

            case Line::tranceGate:
            {
                // L'accordo tagliato a sedicesimi da una maschera fissa: il "gate" della trance
                std::array<bool, 16> mask {};

                for (size_t i = 0; i < mask.size(); ++i)
                    mask[i] = i % 4 == 0 || random.nextFloat() < 0.65f;

                for (int s = 0; s < pattern.steps; ++s)
                    if (mask[(size_t) (s % 16)])
                        chord (s, 3, chordOf (s / 16), 3, s % 4 == 0 ? 100 : 80, 0.6f);
                break;
            }

            case Line::edmLead:
            {
                // Un ritornello di due battute, a salti sulle note dell'accordo
                static const std::array<int, 7> places { 0, 3, 6, 8, 10, 12, 14 };
                std::array<int, 7> tones {};

                for (auto& tone : tones)
                    tone = 2 * random.nextInt (4); // tonica, terza, quinta, settima

                for (int s = 0; s < pattern.steps; ++s)
                    for (size_t i = 0; i < places.size(); ++i)
                        if (s % 16 == places[i] && (i == 0 || random.nextFloat() < 0.85f))
                            put (s, note (4, chordOf (s / 16) + tones[i]), i == 0 ? 115 : 100, 0.8f);
                break;
            }

            case Line::supersawChords:
                for (int bar = 0; bar < bars; ++bar)
                {
                    chord (bar * 16, 3, chordOf (bar), 4, 95, 1.0f);

                    for (const auto s : { 2, 6, 10, 14 })
                        chord (bar * 16 + s, 3, chordOf (bar), 4, 115, 1.0f); // forti in levare, dove la cassa non schiaccia
                }
                break;

            // --- Breaks and bass ---

            case Line::reeseBass:
                // Note lunghe e scure: sedicesimi legati che cambiano ogni mezza battuta
                for (int s = 0; s < pattern.steps; ++s)
                {
                    const auto half = s / 8;
                    const auto degree = half % 2 == 0 ? chordOf (s / 16) : chordOf (s / 16) + (random.nextFloat() < 0.5f ? -1 : 0);

                    if (s % 8 < 6)
                        put (s, note (1, degree), s % 8 == 0 ? 110 : 70, 1.0f);
                }
                break;

            case Line::electroBass:
            {
                static const std::array<int, 6> places { 0, 3, 6, 10, 11, 14 };

                for (int s = 0; s < pattern.steps; ++s)
                    for (const auto place : places)
                        if (s % 16 == place && (place == 0 || random.nextFloat() < 0.75f))
                            put (s, note (random.nextFloat() < 0.2f ? 2 : 1, random.nextFloat() < 0.2f ? 4 % n : 0), place == 0 ? 115 : 95, 0.5f);
                break;
            }

            // --- Experimental ---

            case Line::idmMelody:
                // Salti grandi, raffiche e note che a volte non suonano
                for (int s = 0; s < pattern.steps; ++s)
                {
                    if (s % 16 != 0 && random.nextFloat() < 0.45f)
                        continue;

                    Hit hit;
                    hit.step = s;
                    hit.pitch = note (4, random.nextInt (2 * n + 1) - n / 2);
                    hit.velocity = 60 + random.nextInt (60);
                    hit.gate = 0.2f + 0.8f * random.nextFloat();
                    hit.chance = random.nextFloat() < 0.3f ? 0.6f : 1.0f;
                    hit.repeats = random.nextFloat() < 0.2f ? 2 + random.nextInt (3) : 1;

                    if (s < pattern.steps)
                        pattern.set (hit);
                }
                break;

            case Line::berlinSchool:
            {
                // La sequenza ipnotica: una nota bassa e una che sale e scende per l'accordo, a sedicesimi
                static const std::array<int, 8> walk { 0, 2, 4, 7, 9, 7, 4, 2 };

                for (int s = 0; s < pattern.steps; ++s)
                {
                    const auto root = chordOf (s / 16);
                    put (s, s % 2 == 0 ? note (2, root) : note (3, root + walk[(size_t) ((s / 2) % 8)]), s % 2 == 0 ? 95 : 75, 0.5f);
                }
                break;
            }

            case Line::acid:
                for (int s = 0; s < pattern.steps; ++s)
                {
                    if (random.nextFloat() > 0.72f && s % 4 != 0)
                        continue;

                    const auto r = random.nextFloat();
                    const auto degree = r < 0.55f ? 0 : r < 0.7f ? n : r < 0.85f ? 2 : (r < 0.93f ? n - 1 : 4 % n);
                    put (s, note (2, degree), random.nextFloat() < 0.3f ? 120 : 85, random.nextFloat() < 0.25f ? 1.0f : 0.4f);
                }
                break;

            case Line::synthwaveBass:
                for (int s = 0; s < pattern.steps; s += 2)
                {
                    const auto root = chordOf (s / 16);
                    put (s, note ((s / 2) % 2 == 0 ? 1 : 2, root), (s % 4 == 0) ? 105 : 85, 0.7f);
                }
                break;

            case Line::tranceArp:
            {
                static const std::array<int, 8> shape { 0, 2, 4, 7, 9, 7, 4, 2 }; // su e giù per l'accordo (gradi)

                for (int s = 0; s < pattern.steps; ++s)
                    put (s, note (3, chordOf (s / 16) + shape[(size_t) (s % 8)]), s % 4 == 0 ? 110 : 80, 0.5f);

                break;
            }

            case Line::minimalStab:
            {
                const auto hits = 2 + random.nextInt (3);

                for (int k = 0; k < hits; ++k)
                {
                    const auto step = 2 * random.nextInt (pattern.steps / 2 > 0 ? pattern.steps / 2 : 1) + 1;
                    put (step, note (3, random.nextBool() ? 0 : 4 % n), 70 + random.nextInt (30), 0.25f);
                }
                break;
            }

            case Line::melody:
            {
                // Un motivo di 8 step (passi piccoli nella scala), ripetuto con qualche variazione; l'ultima nota torna
                // alla tonica
                std::array<int, 8> motif {};
                std::array<bool, 8> plays {};
                auto degree = 0;

                for (size_t i = 0; i < motif.size(); ++i)
                {
                    degree = juce::jlimit (-2, n + 2, degree + random.nextInt (5) - 2);
                    motif[i] = degree;
                    plays[i] = i == 0 || random.nextFloat() < 0.55f;
                }

                for (int s = 0; s < pattern.steps; ++s)
                {
                    const auto i = (size_t) (s % 8);

                    if (! plays[i])
                        continue;

                    const auto second = (s / 8) % 2 == 1;
                    const auto d = motif[i] + (second && i >= 4 ? (random.nextBool() ? 1 : -1) : 0);
                    put (s, note (4, s == pattern.steps - 2 ? 0 : d), i == 0 ? 105 : 85, 0.9f);
                }
                break;
            }
        }

        return pattern;
    }

    double cycleBeats (const State& state)
    {
        // In ventiquattresimi di battito: tutte le Rate ci stanno intere (1/32 = 3, 1/16 terzina = 4)
        constexpr juce::int64 perBeat = 24;
        const auto step = (juce::int64) juce::roundToInt (beatsOf (state.rate) * (double) perBeat);
        juce::int64 steps = 0;

        if (state.chain.empty())
            steps = std::max (1, state.current().steps);
        else
            for (auto index : state.chain)
                steps += std::max (1, state.patterns[(size_t) juce::jlimit (0, numPatterns - 1, index)].steps);

        auto total = std::lcm (steps * step, (juce::int64) 4 * perBeat); // a battute intere

        if (state.evolution.on)
            total = std::lcm (total, (juce::int64) state.evolution.everyBars * 4 * perBeat * state.evolution.generations);

        return (double) std::min (total, (juce::int64) 1024 * perBeat) / (double) perBeat;
    }

    Clip printClip (const State& state, const Evolved& evolved, double start, double length)
    {
        auto playing = state;
        playing.on = true;
        NoteList notes;
        collect (playing, start, start + length, notes, 200000, &evolved);

        Clip clip;
        clip.id = newClipId();
        clip.name = "Sequencer " + juce::String::charToString ((juce::juce_wchar) ('A' + state.pattern));
        clip.start = start;
        clip.length = length;
        clip.loopLength = length;

        for (auto note : notes)
        {
            note.start -= start;
            note.length = std::min (note.length, length - note.start);

            if (note.length > 0.0)
                clip.notes.push_back (note);
        }

        return clip;
    }

    Position positionAt (const State& state, double beat)
    {
        if (beat < 0.0)
            return {};

        return locate (state, (juce::int64) std::floor (beat / beatsOf (state.rate)));
    }

    int stepAt (const State& state, double beat)
    {
        return positionAt (state, beat).step;
    }
}

//==============================================================================

StepSequencer::StepSequencer()
{
    state.seed = (juce::uint32) juce::Random::getSystemRandom().nextInt();
    published = std::make_shared<const Snapshot> (Snapshot { state, {} });
    scratch.reserve (512);
    targetIds.fill (-1);
    discarded.ensureSize (2048);
}

void StepSequencer::setState (Steps::State newState)
{
    state = std::move (newState);
    publish();
}

void StepSequencer::setDrumKit (bool isDrumKit)
{
    if (drumKit == isDrumKit)
        return;

    drumKit = isDrumKit;
    publish();
}

void StepSequencer::edit (const std::function<void (Steps::State&)>& change)
{
    beginEdit();
    auto changed = state;
    change (changed);
    setState (std::move (changed));
}

void StepSequencer::beginEdit()
{
    undoStack.push_back (state);
    redoStack.clear();

    if (undoStack.size() > 100)
        undoStack.erase (undoStack.begin());
}

void StepSequencer::undo()
{
    if (undoStack.empty())
        return;

    redoStack.push_back (state);
    auto previous = std::move (undoStack.back());
    undoStack.pop_back();
    setState (std::move (previous));
}

void StepSequencer::redo()
{
    if (redoStack.empty())
        return;

    undoStack.push_back (state);
    auto next = std::move (redoStack.back());
    redoStack.pop_back();
    setState (std::move (next));
}

void StepSequencer::clearHistory()
{
    undoStack.clear();
    redoStack.clear();
}

void StepSequencer::publish()
{
    evolved = Steps::evolve (state, drumKit);
    retired.push_back (std::atomic_load (&published));
    std::atomic_store (&published, std::make_shared<const Snapshot> (Snapshot { state, evolved }));

    // Una copia tenuta solo da "retired" non è più usata dal thread audio
    retired.erase (std::remove_if (retired.begin(), retired.end(), [] (const auto& s) { return s.use_count() == 1; }), retired.end());
}

void StepSequencer::render (int offset, int length, double startBeat, double endBeat, double beatsPerSample, juce::MidiBuffer& output,
                            const FindBuffer& findBuffer)
{
    const auto current = std::atomic_load (&published);
    scratch.clear();
    Steps::collect (current->state, startBeat, endBeat, scratch, scratch.capacity(), &current->evolved);

    // Il lettore dei clip fa il resto: le note al campione giusto, gli spegnimenti, i salti del loop
    player.render (scratch, offset, length, startBeat, endBeat, beatsPerSample, output);

    // Also plays: le stesse note sulle altre tracce, ognuna con il suo lettore (così ognuna spegne le sue)
    if (findBuffer == nullptr)
        return;

    const auto& targets = current->state.alsoPlays;

    for (size_t i = 0; i < targetPlayers.size(); ++i)
    {
        const auto wanted = i < targets.size() ? targets[i] : -1;

        // Un'altra traccia al posto di questa: prima si spengono le note che suonava quella di prima
        if (wanted != targetIds[i])
        {
            if (targetIds[i] >= 0)
            {
                auto* previous = findBuffer (targetIds[i]);
                discarded.clear();
                targetPlayers[i].allNotesOff (previous != nullptr ? *previous : discarded, offset);
            }

            targetIds[i] = wanted;
        }

        if (wanted >= 0)
            if (auto* buffer = findBuffer (wanted); buffer != nullptr && buffer != &output)
                targetPlayers[i].render (scratch, offset, length, startBeat, endBeat, beatsPerSample, *buffer);
    }
}

void StepSequencer::allNotesOff (juce::MidiBuffer& output, int sampleOffset, const FindBuffer& findBuffer)
{
    player.allNotesOff (output, sampleOffset);

    if (findBuffer == nullptr)
        return;

    for (size_t i = 0; i < targetPlayers.size(); ++i)
        if (targetIds[i] >= 0)
            if (auto* buffer = findBuffer (targetIds[i]))
                targetPlayers[i].allNotesOff (*buffer, sampleOffset);
}

//==============================================================================
// Le versioni di Generate

namespace Steps
{
    namespace
    {
        int padNote (const std::array<juce::String, 16>& padNames, int firstPadNote,
                     std::initializer_list<const char*> words, std::initializer_list<const char*> without, int fallback)
        {
            for (int i = 0; i < 16; ++i)
            {
                const auto name = padNames[(size_t) i].toLowerCase();
                auto found = false;

                for (auto* word : words)
                    found = found || name.contains (word);

                for (auto* word : without)
                    found = found && ! name.contains (word);

                if (found)
                    return firstPadNote + i;
            }

            return firstPadNote + fallback;
        }

        Hit makeHit (int step, int pitch, int velocity, float gate = 1.0f, int repeats = 1)
        {
            Hit hit;
            hit.step = step;
            hit.pitch = pitch;
            hit.velocity = juce::jlimit (1, 127, velocity);
            hit.gate = gate;
            hit.repeats = repeats;
            return hit;
        }

        void keepOnly (Pattern& pattern, const std::function<bool (const Hit&)>& keep)
        {
            pattern.hits.erase (std::remove_if (pattern.hits.begin(), pattern.hits.end(), [&] (const Hit& h) { return ! keep (h); }),
                                pattern.hits.end());
        }

        // Rimette i colpi in ordine dopo che uno ha cambiato nota o step (uno solo per quadratino)
        Pattern tidy (const Pattern& pattern)
        {
            auto result = pattern;
            result.hits.clear();

            for (const auto& h : pattern.hits)
                result.set (h);

            return result;
        }

        bool stepFree (const Pattern& pattern, int step)
        {
            return std::none_of (pattern.hits.begin(), pattern.hits.end(), [step] (const Hit& h) { return h.step == step; });
        }

        // Sposta tutto il pattern di qualche gradino della scala (per la risposta di Call and response)
        int moveInScale (int pitch, int degrees, const std::vector<int>& rows)
        {
            auto it = std::lower_bound (rows.begin(), rows.end(), pitch);

            if (it == rows.end())
                return pitch;

            const auto index = juce::jlimit (0, (int) rows.size() - 1, (int) (it - rows.begin()) + degrees);
            return rows[(size_t) index];
        }
    }

    juce::String drumFlavourName (int flavour)
    {
        static const juce::StringArray names { "Classic", "Minimal", "Busy", "Half-time", "Swing",
                                               "Ghost", "Broken", "Percussive", "Rolls", "Fill" };
        return names[juce::jlimit (0, numFlavours - 1, flavour)];
    }

    juce::String lineFlavourName (int flavour)
    {
        static const juce::StringArray names { "Classic", "Sparse", "Busy", "Low", "High",
                                               "Staccato", "Legato", "Syncopated", "Rising", "Call and response" };
        return names[juce::jlimit (0, numFlavours - 1, flavour)];
    }

    juce::uint32 presetSeed (int what, int flavour)
    {
        return (juce::uint32) (what * 7919 + flavour * 104729 + 12345);
    }

    Pattern generateDrums (DrumStyle style, int flavour, const std::array<juce::String, 16>& padNames, int firstPadNote, int steps, juce::uint32 seed)
    {
        auto pattern = generateDrums (style, padNames, firstPadNote, steps, seed);
        juce::Random random ((juce::int64) seed + 77);

        const auto pad = [&] (std::initializer_list<const char*> words, std::initializer_list<const char*> without, int fallback)
        {
            return padNote (padNames, firstPadNote, words, without, fallback);
        };

        const auto kick = pad ({ "kick", "bd" }, {}, 0);
        const auto snare = pad ({ "snare", "sd" }, {}, 2);
        const auto clap = pad ({ "clap" }, {}, 3);
        const auto closedHat = pad ({ "closed", "chh", "hat", "hh" }, { "open", "ohh" }, 6);
        const auto openHat = pad ({ "open", "ohh" }, {}, 10);
        const auto rim = pad ({ "rim", "perc", "cowbell", "shaker" }, {}, 1);
        const auto lowTom = pad ({ "low tom", "lt" }, {}, 5);
        const auto midTom = pad ({ "mid tom", "mt" }, {}, 9);
        const auto highTom = pad ({ "high tom", "hi tom", "ht" }, {}, 13);

        const auto put = [&] (int pitch, int step, int velocity, float chance = 1.0f, int repeats = 1)
        {
            if (step < 0 || step >= pattern.steps)
                return;

            auto hit = makeHit (step, pitch, velocity, 1.0f, repeats);
            hit.chance = chance;
            pattern.set (hit);
        };

        const auto bars = (pattern.steps + 15) / 16;

        switch (flavour)
        {
            case 1: // Minimal: cassa, rullante e i charleston sui quarti; niente di piccolo
                keepOnly (pattern, [&] (const Hit& h)
                {
                    const auto s = h.step % 16;

                    if (h.pitch == kick || h.pitch == snare || h.pitch == clap)
                        return h.velocity >= 70;

                    if (h.pitch == closedHat || h.pitch == openHat)
                        return s % 4 == 2;

                    return false;
                });
                break;

            case 2: // Busy: tutti i sedicesimi di charleston e qualche percussione in più
                for (int b = 0; b < bars; ++b)
                {
                    for (int s = 0; s < 16; ++s)
                        if (pattern.find (b * 16 + s, closedHat) == nullptr && pattern.find (b * 16 + s, openHat) == nullptr)
                            put (closedHat, b * 16 + s, 40 + random.nextInt (25));

                    for (int k = 0; k < 2; ++k)
                        put (rim, b * 16 + 2 * random.nextInt (8) + 1, 55 + random.nextInt (30));
                }
                break;

            case 3: // Half-time: il rullante sul 3, la cassa solo sull'1 (e poco dopo il rullante)
                keepOnly (pattern, [&] (const Hit& h)
                {
                    if (h.pitch == snare || h.pitch == clap)
                        return false;

                    if (h.pitch == kick)
                        return h.step % 16 < 8;

                    return true;
                });

                for (int b = 0; b < bars; ++b)
                {
                    put (snare, b * 16 + 8, 125);
                    put (clap, b * 16 + 8, 105);

                    if (random.nextBool())
                        put (kick, b * 16 + (random.nextBool() ? 11 : 14), 105);
                }
                break;

            case 4: // Swing: tutto quello che cade in levare arriva un po' dopo
                for (auto& h : pattern.hits)
                    if (h.step % 2 == 1)
                        h.nudge = 0.2f;
                break;

            case 5: // Ghost: colpi fantasma piano sul rullante
                for (int b = 0; b < bars; ++b)
                {
                    for (int s : { 7, 9, 15 })
                        if (pattern.find (b * 16 + s, snare) == nullptr)
                            put (snare, b * 16 + s, 32 + random.nextInt (16), 0.8f);

                    put (snare, b * 16 + 2 * random.nextInt (8) + 1, 30 + random.nextInt (15), 0.6f);
                }
                break;

            case 6: // Broken: la cassa resta solo sull'1, poi due o tre colpi in posti storti
                keepOnly (pattern, [&] (const Hit& h) { return h.pitch != kick || h.step % 16 == 0; });

                for (int b = 0; b < bars; ++b)
                {
                    static const std::array<int, 7> places { 3, 6, 7, 10, 11, 13, 14 };
                    const auto count = 2 + random.nextInt (2);

                    for (int k = 0; k < count; ++k)
                        put (kick, b * 16 + places[(size_t) random.nextInt ((int) places.size())], 95 + random.nextInt (25));
                }
                break;

            case 7: // Percussive: rim, tom e un charleston aperto
                for (int b = 0; b < bars; ++b)
                {
                    const auto rims = 3 + random.nextInt (2);

                    for (int k = 0; k < rims; ++k)
                        put (rim, b * 16 + random.nextInt (16), 55 + random.nextInt (40));

                    put (random.nextBool() ? lowTom : midTom, b * 16 + (random.nextBool() ? 7 : 11), 80 + random.nextInt (25));
                    put (highTom, b * 16 + (random.nextBool() ? 3 : 13), 70 + random.nextInt (25), 0.7f);
                    put (openHat, b * 16 + 14, 80);
                }
                break;

            case 8: // Rolls: i charleston a raffica qua e là, una rullata in fondo
                for (auto& h : pattern.hits)
                    if (h.pitch == closedHat && random.nextFloat() < 0.3f)
                        h.repeats = 2 + random.nextInt (3);

                put (snare, pattern.steps - 2, 95, 1.0f, 3);
                put (snare, pattern.steps - 1, 110, 1.0f, 4);
                break;

            case 9: // Fill: in fondo a ogni battuta un giro di tom e rullante
                for (int b = 0; b < bars; ++b)
                {
                    const auto from = b * 16 + 12;
                    keepOnly (pattern, [&] (const Hit& h)
                    {
                        return h.step < from || h.step >= from + 4 || h.pitch == kick;
                    });

                    if (b % 2 == 0)
                    {
                        put (snare, from, 85);
                        put (snare, from + 1, 95);
                        put (snare, from + 2, 105, 1.0f, 2);
                        put (snare, from + 3, 120, 1.0f, 2);
                    }
                    else
                    {
                        put (highTom, from, 95);
                        put (midTom, from + 1, 100);
                        put (lowTom, from + 2, 108);
                        put (snare, from + 3, 120, 1.0f, 2);
                    }
                }
                break;

            default:
                break;
        }

        return tidy (pattern);
    }

    Pattern generateLine (Line line, int flavour, const State& state, int steps, juce::uint32 seed)
    {
        auto pattern = generateLine (line, state, steps, seed);
        juce::Random random ((juce::int64) seed + 99);
        const auto rows = scaleRows (state.root, state.scale, 0, 127);

        switch (flavour)
        {
            case 1: // Sparse: restano le note sui quarti (e se resta troppo poco, una ogni due)
            {
                auto sparse = pattern;
                keepOnly (sparse, [] (const Hit& h) { return h.step % 4 == 0; });

                if (sparse.hits.size() < 3)
                {
                    sparse = pattern;
                    keepOnly (sparse, [] (const Hit& h) { return h.step % 2 == 0; });
                }

                if (! sparse.hits.empty())
                    pattern = sparse;

                for (auto& h : pattern.hits)
                    h.gate = std::max (h.gate, 0.9f);
                break;
            }

            case 2: // Busy: negli step vuoti la nota di prima ripetuta, più piano
            {
                const auto original = pattern;

                for (int s = 1; s < pattern.steps; ++s)
                {
                    if (! stepFree (original, s) || stepFree (original, s - 1) || random.nextFloat() < 0.35f)
                        continue;

                    for (const auto& h : original.hits)
                        if (h.step == s - 1)
                            pattern.set (makeHit (s, h.pitch, h.velocity * 3 / 4, 0.5f));
                }
                break;
            }

            case 3: // Low: un'ottava sotto
            case 4: // High: un'ottava sopra
            {
                const auto by = flavour == 3 ? -12 : 12;
                auto moved = pattern;
                moved.hits.clear();

                for (auto h : pattern.hits)
                {
                    if (h.pitch + by >= 12 && h.pitch + by <= 115)
                        h.pitch += by;

                    moved.set (h);
                }

                pattern = moved;
                break;
            }

            case 5: // Staccato
                for (auto& h : pattern.hits)
                    h.gate = 0.2f;
                break;

            case 6: // Legato: ogni nota dura fino alla prossima
                for (auto& h : pattern.hits)
                    h.gate = 1.0f;
                break;

            case 7: // Syncopated: le note sui battiti pari scivolano nel levare (la prima di ogni battuta resta)
            {
                auto moved = pattern;
                moved.hits.clear();

                for (auto h : pattern.hits)
                {
                    if (h.step % 2 == 0 && h.step % 16 != 0 && h.step + 1 < pattern.steps && stepFree (pattern, h.step + 1))
                        ++h.step;

                    moved.set (h);
                }

                pattern = moved;
                break;
            }

            case 8: // Rising: in ogni battuta le stesse note, dalla più bassa alla più alta
            {
                for (int b = 0; b * 16 < pattern.steps; ++b)
                {
                    std::vector<int> stepsInBar, lows;

                    for (int s = b * 16; s < std::min (pattern.steps, b * 16 + 16); ++s)
                    {
                        auto low = 1000;

                        for (const auto& h : pattern.hits)
                            if (h.step == s)
                                low = std::min (low, h.pitch);

                        if (low < 1000)
                        {
                            stepsInBar.push_back (s);
                            lows.push_back (low);
                        }
                    }

                    auto sorted = lows;
                    std::sort (sorted.begin(), sorted.end());

                    for (auto& h : pattern.hits)
                    {
                        const auto it = std::find (stepsInBar.begin(), stepsInBar.end(), h.step);

                        if (it != stepsInBar.end())
                        {
                            const auto i = (size_t) (it - stepsInBar.begin());
                            h.pitch = juce::jlimit (0, 127, h.pitch + sorted[i] - lows[i]);
                        }
                    }
                }
                break;
            }

            case 9: // Call and response: la seconda metà di ogni battuta risponde alla prima, due gradini sotto
            {
                if (pattern.steps < 16)
                    break;

                auto answered = pattern;

                for (int b = 0; b * 16 < pattern.steps; ++b)
                {
                    const auto start = b * 16;
                    const auto firstHalfEmpty = std::none_of (pattern.hits.begin(), pattern.hits.end(),
                                                              [start] (const Hit& h) { return h.step >= start && h.step < start + 8; });

                    if (firstHalfEmpty) // tutto nella seconda metà: allora è la prima metà a chiamare, due gradini sopra
                    {
                        for (const auto& h : pattern.hits)
                        {
                            if (h.step < start + 8 || h.step >= start + 16)
                                continue;

                            auto copy = h;
                            copy.step -= 8;
                            copy.pitch = moveInScale (h.pitch, 2, rows);
                            answered.set (copy);
                        }

                        continue;
                    }

                    keepOnly (answered, [start] (const Hit& h) { return h.step < start + 8 || h.step >= start + 16; });

                    for (const auto& h : pattern.hits)
                    {
                        if (h.step < start || h.step >= start + 8 || h.step + 8 >= pattern.steps)
                            continue;

                        auto copy = h;
                        copy.step += 8;
                        copy.pitch = moveInScale (h.pitch, -2, rows);
                        copy.velocity = std::max (1, h.velocity - 10);
                        answered.set (copy);
                    }
                }

                pattern = answered;
                break;
            }

            default:
                break;
        }

        return tidy (pattern);
    }
}
