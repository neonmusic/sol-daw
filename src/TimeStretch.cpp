#include "TimeStretch.h"
#include "AudioEngine.h"
#include "AudioToMidi.h"
#include "Onsets.h"

namespace TimeStretch
{
    namespace
    {
        // Il pezzo [from, to) del suono rifatto lungo outLength campioni (WSOLA). frame: la lunghezza dei
        // pezzettini; tolerance: quanto si può spostare ognuno per combaciare con quello di prima.
        // Il primo pezzettino parte esattamente da from: l'attacco resta com'è.
        // La guida in mono per cercare dove combacia: si prepara una volta sola per tutto il suono
        std::vector<float> guideOf (const juce::AudioBuffer<float>& input)
        {
            std::vector<float> guide ((size_t) input.getNumSamples(), 0.0f);

            for (int c = 0; c < input.getNumChannels(); ++c)
                juce::FloatVectorOperations::add (guide.data(), input.getReadPointer (c), input.getNumSamples());

            return guide;
        }

        // inputAt (se c'è): il punto del suono (campione) che va a outPos campioni dall'inizio del pezzo rifatto, quando
        // la velocità cambia strada facendo (il tempo con le rampe); senza, la velocità è sempre la stessa
        using InputAt = std::function<double (int outPos)>;

        void wsola (const juce::AudioBuffer<float>& input, const std::vector<float>& mono, int from, int to, juce::AudioBuffer<float>& output,
                    int outStart, int outLength, int frame, int tolerance, const InputAt& inputAt = nullptr)
        {
            const auto channels = output.getNumChannels();
            const auto hop = frame / 2;
            const auto length = to - from;

            if (outLength <= 0 || length <= 0)
                return;

            // Troppo corto per i pezzettini: si copia com'è (accorciato o con silenzio dopo)
            if (length < frame * 2 || outLength < frame * 2)
            {
                const auto copied = std::min (length, outLength);

                for (int c = 0; c < channels; ++c)
                    output.copyFrom (c, outStart, input, std::min (c, input.getNumChannels() - 1), from, copied);

                return;
            }

            // Si cerca guardando un campione ogni 4: basta, ed è veloce
            constexpr int step = 4;
            const auto* guide = mono.data();

            std::vector<float> window ((size_t) frame);

            for (int i = 0; i < frame; ++i)
                window[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) frame);

            juce::AudioBuffer<float> sum (channels, outLength + frame);
            std::vector<float> weight ((size_t) (outLength + frame), 0.0f);
            sum.clear();

            const auto speed = (double) length / (double) outLength;
            const auto lastStart = to - frame;
            auto previous = from;

            for (int outPos = 0; outPos < outLength; outPos += hop)
            {
                auto position = from;

                if (outPos > 0)
                {
                    // Dove dovrebbe essere, e dove continuerebbe naturalmente il pezzettino di prima
                    const auto wanted = inputAt != nullptr ? inputAt (outPos) : from + outPos * speed;
                    const auto nominal = juce::jlimit (from, lastStart, (int) std::llround (wanted));
                    const auto natural = std::min (previous + hop, lastStart);
                    const auto low = std::max (from, nominal - tolerance), high = std::min (lastStart, nominal + tolerance);
                    auto bestScore = -1.0e30;
                    auto best = nominal;

                    const auto score = [&] (int candidate, int stride)
                    {
                        auto total = 0.0;

                        for (int i = 0; i < hop; i += stride)
                            total += (double) guide[natural + i] * guide[candidate + i];

                        return total;
                    };

                    for (int candidate = low; candidate <= high; candidate += step)
                    {
                        const auto s = score (candidate, step);

                        if (s > bestScore)
                        {
                            bestScore = s;
                            best = candidate;
                        }
                    }

                    // Più fine intorno al migliore
                    const auto coarse = best;
                    bestScore = -1.0e30;

                    for (int candidate = std::max (low, coarse - step); candidate <= std::min (high, coarse + step); ++candidate)
                    {
                        const auto s = score (candidate, 2);

                        if (s > bestScore)
                        {
                            bestScore = s;
                            best = candidate;
                        }
                    }

                    position = best;
                }

                for (int c = 0; c < channels; ++c)
                {
                    const auto* source = input.getReadPointer (std::min (c, input.getNumChannels() - 1));
                    auto* destination = sum.getWritePointer (c);

                    for (int i = 0; i < frame && position + i < to; ++i)
                        destination[outPos + i] += source[position + i] * window[(size_t) i];
                }

                for (int i = 0; i < frame && position + i < to; ++i)
                    weight[(size_t) (outPos + i)] += window[(size_t) i];

                previous = position;
            }

            // Il primo mezzo pezzettino ha la finestra che sale: diviso per il peso torna com'era (l'attacco resta)
            for (int c = 0; c < channels; ++c)
            {
                const auto* source = sum.getReadPointer (c);
                auto* destination = output.getWritePointer (c, outStart);

                for (int i = 0; i < outLength; ++i)
                    destination[i] = weight[(size_t) i] > 1.0e-3f ? source[i] / weight[(size_t) i] : 0.0f;
            }
        }

        // I colpi del suono (Onsets): dove comincia ogni pezzo, in campioni, dal primo (0)
        std::vector<int> hitsOf (const juce::AudioBuffer<float>& input, double sampleRate)
        {
            std::vector<int> starts { 0 };

            for (const auto& onset : Onsets::find (input, sampleRate, 0.5f, 0.03))
                if (onset.sample > starts.back() + (int) (0.01 * sampleRate))
                    starts.push_back (onset.sample);

            return starts;
        }

        // I pezzi fra un colpo e l'altro (starts: campioni del suono, l'ultimo è la fine del tratto) messi ognuno al suo
        // posto nuovo (outOf: dove va un campione del suono); l'ultimo arriva fino a outEnd
        void placeHits (const juce::AudioBuffer<float>& input, const std::vector<float>& guide, double sampleRate,
                        const std::vector<int>& starts, const std::function<int (int)>& outOf, int outEnd, juce::AudioBuffer<float>& output)
        {
            const auto fade = (int) (0.002 * sampleRate);

            for (size_t i = 0; i + 1 < starts.size(); ++i)
            {
                const auto from = starts[i], to = starts[i + 1];
                const auto outFrom = outOf (from);
                const auto outTo = i + 2 == starts.size() ? outEnd : std::min (outEnd, outOf (to));

                if (outTo <= outFrom)
                    continue;

                // L'attacco (i primi 40 millesimi) si copia com'è: nessun pezzettino lo ripete o lo sbava;
                // si allunga o si accorcia solo quello che viene dopo
                const auto attack = std::min ({ to - from, outTo - outFrom, (int) (0.04 * sampleRate) });

                for (int c = 0; c < output.getNumChannels(); ++c)
                    output.copyFrom (c, outFrom, input, std::min (c, input.getNumChannels() - 1), from, attack);

                wsola (input, guide, from + attack, to, output, outFrom + attack, outTo - outFrom - attack,
                       (int) (0.025 * sampleRate) & ~1, (int) (0.006 * sampleRate));

                // Una dissolvenza brevissima alla fine di ogni pezzo: dove si taglia una coda non fa clic
                const auto fadeLength = std::min (fade, outTo - outFrom);

                if (i + 2 < starts.size())
                    for (int c = 0; c < output.getNumChannels(); ++c)
                        output.applyGainRamp (c, outTo - fadeLength, fadeLength, 1.0f, 0.0f);
            }
        }

        // --- Le versioni pronte ---

        struct Entry
        {
            std::shared_ptr<const AudioSample> source, result;
            int ratioKey = 0;
            Mode mode = Mode::melodic;
        };

        struct Store
        {
            juce::CriticalSection lock;
            std::vector<Entry> entries;
            std::map<const AudioSample*, std::pair<std::shared_ptr<const AudioSample>, Mode>> automaticModes;
            std::shared_ptr<const TempoMap> songTempo = std::make_shared<const TempoMap>(); // con std::atomic_load / atomic_store

            // I clip rifatti lungo la curva del tempo (uno per clip e per curva) e quelli che servono adesso
            struct CurveEntry
            {
                juce::String key;
                std::shared_ptr<const AudioSample> source, result;
            };

            std::vector<CurveEntry> curves;
            std::set<juce::String> wantedCurves;
        };

        Store& store()
        {
            static Store instance;
            return instance;
        }

        int ratioKeyOf (double ratio) { return (int) std::llround (ratio * 10000.0); }

        // Il clip va stirato a questo tempo? Il rapporto fra il tempo del brano (dove comincia il clip) e quello del file
        std::optional<double> ratioFor (const Clip& clip, const TempoMap& tempo)
        {
            const auto bpm = tempo.bpmAt (clip.start);

            if (clip.audio == nullptr || ! clip.followTempo || clip.fileBpm <= 0.0 || bpm <= 0.0)
                return std::nullopt;

            const auto ratio = bpm / clip.fileBpm;
            return std::abs (ratio - 1.0) < 1.0e-4 ? std::nullopt : std::optional<double> (ratio);
        }

        Mode resolved (const Clip& clip)
        {
            const auto asked = (Mode) juce::jlimit (0, 2, clip.stretchMode);

            if (asked != Mode::automatic || clip.audio == nullptr)
                return asked;

            const juce::ScopedLock sl (store().lock);
            const auto found = store().automaticModes.find (clip.audio.get());
            return found != store().automaticModes.end() ? found->second.second : Mode::automatic;
        }

        std::shared_ptr<const AudioSample> lookup (const AudioSample* source, int ratioKey, Mode mode)
        {
            const juce::ScopedLock sl (store().lock);

            for (const auto& entry : store().entries)
                if (entry.source.get() == source && entry.ratioKey == ratioKey && entry.mode == mode)
                    return entry.result;

            return nullptr;
        }

        // Automatico: batteria o no, deciso ascoltando il file una volta sola
        Mode decide (const std::shared_ptr<const AudioSample>& source, Mode mode)
        {
            if (mode != Mode::automatic)
                return mode;

            {
                const juce::ScopedLock sl (store().lock);

                if (const auto found = store().automaticModes.find (source.get()); found != store().automaticModes.end())
                    return found->second.second;
            }

            const auto guess = AudioToMidi::guess (*source);
            mode = guess.suggested == AudioToMidi::Kind::drums ? Mode::rhythm : Mode::melodic;
            const juce::ScopedLock sl (store().lock);
            store().automaticModes[source.get()] = { source, mode };
            return mode;
        }

        // Calcola una versione (anche il modo, se è automatico) e la mette con le altre
        void compute (std::shared_ptr<const AudioSample> source, double ratio, Mode mode)
        {
            mode = decide (source, mode);

            const auto key = ratioKeyOf (ratio);

            if (lookup (source.get(), key, mode) != nullptr)
                return;

            auto audio = mode == Mode::rhythm ? rhythm (source->audio, source->sampleRate, ratio)
                                              : melodic (source->audio, source->sampleRate, ratio);
            auto result = AudioSample::fromBuffer (source->file, std::move (audio), source->sampleRate);

            const juce::ScopedLock sl (store().lock);
            store().entries.push_back ({ std::move (source), std::move (result), key, mode });
        }

        // --- Lungo la curva del tempo ---

        bool needsCurve (const Clip& clip, const TempoMap& tempo)
        {
            return clip.audio != nullptr && clip.followTempo && clip.fileBpm > 0.0 && clip.length > 0.0
                && tempo.changesBetween (clip.start, clip.end());
        }

        // Tutto quello da cui dipende il clip rifatto: il file, dove sta, che pezzo suona, il modo e la curva
        juce::String curveKeyOf (const Clip& clip, const TempoMap& tempo)
        {
            auto key = juce::String::toHexString ((juce::pointer_sized_int) clip.audio.get()) + "/" + juce::String (clip.stretchMode);

            for (const auto value : { clip.start, clip.length, clip.offset, clip.loopLength, clip.fileBpm })
                key << "/" << juce::String (value, 9);

            for (const auto& point : tempo.getPoints())
                key << "/" << juce::String (point.beat, 9) << (point.ramp ? "~" : ":") << juce::String (point.bpm, 9);

            return key;
        }

        std::shared_ptr<const AudioSample> lookupCurve (const juce::String& key)
        {
            const juce::ScopedLock sl (store().lock);

            for (const auto& entry : store().curves)
                if (entry.key == key)
                    return entry.result;

            return nullptr;
        }

        void computeCurve (const Clip& clip, const TempoMap& tempo, const juce::String& key)
        {
            const auto mode = decide (clip.audio, (Mode) juce::jlimit (0, 2, clip.stretchMode));
            auto audio = alongCurve (clip.audio->audio, clip.audio->sampleRate, mode, clip, tempo);
            auto result = AudioSample::fromBuffer (clip.audio->file, std::move (audio), clip.audio->sampleRate);

            const juce::ScopedLock sl (store().lock);
            store().curves.push_back ({ key, clip.audio, std::move (result) });
        }

        template <typename Function>
        void forEachCurve (AudioEngine& engine, const TempoMap& tempo, Function&& function)
        {
            for (int i = 0; i < engine.getNumTracks(); ++i)
                if (engine.getTrack (i).isAudio)
                    for (const auto& clip : engine.getTrack (i).midi.getClips())
                        if (needsCurve (clip, tempo))
                            function (clip);
        }

        // Tutti i clip audio che a questo tempo vanno stirati
        template <typename Function>
        void forEachStretched (AudioEngine& engine, const TempoMap& tempo, Function&& function)
        {
            for (int i = 0; i < engine.getNumTracks(); ++i)
                if (engine.getTrack (i).isAudio)
                    for (const auto& clip : engine.getTrack (i).midi.getClips())
                        if (const auto ratio = ratioFor (clip, tempo))
                            function (clip, *ratio);
        }

        void republishAudioTracks (AudioEngine& engine)
        {
            for (int i = 0; i < engine.getNumTracks(); ++i)
                if (engine.getTrack (i).isAudio)
                    engine.getTrack (i).midi.republish();
        }
    }

    juce::AudioBuffer<float> melodic (const juce::AudioBuffer<float>& input, double sampleRate, double speed)
    {
        const auto length = input.getNumSamples();
        const auto outLength = std::max (1, (int) std::llround (length / std::max (0.05, speed)));
        juce::AudioBuffer<float> output (std::max (1, input.getNumChannels()), outLength);
        output.clear();
        wsola (input, guideOf (input), 0, length, output, 0, outLength, (int) (0.05 * sampleRate) & ~1, (int) (0.012 * sampleRate));
        return output;
    }

    juce::AudioBuffer<float> rhythm (const juce::AudioBuffer<float>& input, double sampleRate, double speed)
    {
        const auto length = input.getNumSamples();
        const auto outLength = std::max (1, (int) std::llround (length / std::max (0.05, speed)));
        juce::AudioBuffer<float> output (std::max (1, input.getNumChannels()), outLength);
        output.clear();

        // I colpi dividono il suono in pezzi; ognuno parte al suo posto nuovo
        auto starts = hitsOf (input, sampleRate);
        starts.push_back (length);
        placeHits (input, guideOf (input), sampleRate, starts, [speed] (int sample) { return (int) std::llround (sample / speed); },
                   outLength, output);

        return output;
    }

    juce::AudioBuffer<float> alongCurve (const juce::AudioBuffer<float>& input, double sampleRate, Mode mode, const Clip& clip,
                                         const TempoMap& tempo)
    {
        const auto inputLength = input.getNumSamples();
        const auto startSeconds = tempo.secondsAt (clip.start);
        const auto outLength = std::max (1, (int) std::ceil (tempo.secondsBetween (clip.start, clip.end()) * sampleRate));
        juce::AudioBuffer<float> output (std::max (1, input.getNumChannels()), outLength);
        output.clear();

        if (clip.fileBpm <= 0.0 || inputLength == 0)
            return output;

        const auto samplesPerFileBeat = 60.0 / clip.fileBpm * sampleRate;
        const auto fileBeats = inputLength / samplesPerFileBeat;
        const auto loop = clip.loopLength > 0.0 ? clip.loopLength : clip.length;
        const auto guide = guideOf (input);
        const auto hits = mode == Mode::rhythm ? hitsOf (input, sampleRate) : std::vector<int>();

        // Dove cade (campione d'uscita) un battito del clip, e il contrario
        const auto outAt = [&] (double clipBeat) { return (tempo.secondsAt (clip.start + clipBeat) - startSeconds) * sampleRate; };
        const auto clipBeatAt = [&] (double outPosition) { return tempo.beatAt (startSeconds + outPosition / sampleRate) - clip.start; };

        // Un giro alla volta: dentro un giro il suono va sempre avanti
        for (auto passStart = 0.0; passStart < clip.length - 1.0e-9;)
        {
            const auto fileBeat = wrapIntoLoop (clip.offset + passStart, loop);
            const auto passEnd = std::min (clip.length, passStart + std::max (1.0e-6, loop - fileBeat));
            const auto soundEnd = std::min (passEnd, passStart + std::max (0.0, fileBeats - fileBeat)); // dopo, il file è finito
            const auto from = juce::jlimit (0, inputLength, (int) std::llround (fileBeat * samplesPerFileBeat));
            const auto to = juce::jlimit (0, inputLength, (int) std::llround ((fileBeat + soundEnd - passStart) * samplesPerFileBeat));
            const auto outFrom = juce::jlimit (0, outLength, (int) std::llround (outAt (passStart)));
            const auto outTo = juce::jlimit (outFrom, outLength, (int) std::llround (outAt (soundEnd)));
            const auto inputAt = [&, passStart, fileBeat] (double outPosition)
            {
                return (fileBeat + clipBeatAt (outPosition) - passStart) * samplesPerFileBeat;
            };

            if (to > from && outTo > outFrom)
            {
                if (mode == Mode::rhythm)
                {
                    std::vector<int> starts { from };

                    for (const auto hit : hits)
                        if (hit > starts.back() + (int) (0.01 * sampleRate) && hit < to)
                            starts.push_back (hit);

                    starts.push_back (to);
                    placeHits (input, guide, sampleRate, starts, [&] (int sample)
                    {
                        return (int) std::llround (outAt (passStart + sample / samplesPerFileBeat - fileBeat));
                    }, outTo, output);
                }
                else
                {
                    wsola (input, guide, from, to, output, outFrom, outTo - outFrom, (int) (0.05 * sampleRate) & ~1, (int) (0.012 * sampleRate),
                           [&] (int outPosition) { return inputAt (outFrom + outPosition); });
                }
            }

            passStart = passEnd;
        }

        return output;
    }

    std::shared_ptr<const AudioSample> curveVersion (const Clip& clip)
    {
        const auto tempo = std::atomic_load (&store().songTempo);
        return needsCurve (clip, *tempo) ? lookupCurve (curveKeyOf (clip, *tempo)) : nullptr;
    }

    std::shared_ptr<const AudioSample> played (const Clip& clip)
    {
        const auto ratio = ratioFor (clip, *std::atomic_load (&store().songTempo));

        if (! ratio.has_value())
            return clip.audio;

        const auto mode = resolved (clip);

        if (mode == Mode::automatic)
            return clip.audio;

        const auto result = lookup (clip.audio.get(), ratioKeyOf (*ratio), mode);
        return result != nullptr ? result : clip.audio;
    }

    bool isWaiting (const Clip& clip)
    {
        const auto tempo = std::atomic_load (&store().songTempo);

        if (needsCurve (clip, *tempo))
            return lookupCurve (curveKeyOf (clip, *tempo)) == nullptr;

        return ratioFor (clip, *tempo).has_value() && played (clip) == clip.audio;
    }

    Mode chosenMode (const Clip& clip)
    {
        return resolved (clip);
    }

    Worker::Worker() = default;

    Worker::~Worker()
    {
        pool.removeAllJobs (true, 10000);
    }

    bool Worker::update (AudioEngine& engine)
    {
        const auto tempo = engine.transport.getTempoMap();
        std::atomic_store (&store().songTempo, tempo);
        auto changed = ! lastTempo.has_value() || *tempo != *lastTempo || fresh->exchange (false);
        lastTempo = *tempo;

        // Quello che manca va in coda, una volta sola
        std::set<std::pair<const AudioSample*, int>> needed;

        forEachStretched (engine, *tempo, [&] (const Clip& clip, double ratio)
        {
            const auto key = ratioKeyOf (ratio);
            needed.insert ({ clip.audio.get(), key });
            const auto mode = resolved (clip);
            const auto request = std::make_tuple (clip.audio.get(), key, clip.stretchMode);

            if ((mode != Mode::automatic && lookup (clip.audio.get(), key, mode) != nullptr) || queued.count (request) > 0)
                return;

            queued.insert (request);
            pool.addJob ([source = clip.audio, ratio, fileBpm = clip.fileBpm, start = clip.start, asked = (Mode) juce::jlimit (0, 2, clip.stretchMode), done = fresh]
            {
                // Hai già cambiato di nuovo i BPM (premendo + più volte): questo tempo non serve più
                if (ratioKeyOf (std::atomic_load (&store().songTempo)->bpmAt (start) / fileBpm) != ratioKeyOf (ratio))
                    return;

                compute (source, ratio, asked);
                done->store (true);
            });
        });

        // I clip sopra un cambio di tempo: rifatti lungo la curva, uno per uno (mentre li trascini, solo l'ultimo posto serve)
        std::set<juce::String> neededCurves;
        std::vector<std::pair<Clip, juce::String>> missingCurves;

        forEachCurve (engine, *tempo, [&] (const Clip& clip)
        {
            const auto key = curveKeyOf (clip, *tempo);
            neededCurves.insert (key);

            if (lookupCurve (key) == nullptr && queuedCurves.count (key) == 0)
                missingCurves.emplace_back (clip, key);
        });

        {
            const juce::ScopedLock sl (store().lock);
            store().wantedCurves = neededCurves;
        }

        for (auto& [clip, key] : missingCurves)
        {
            queuedCurves.insert (key);
            pool.addJob ([clip = std::move (clip), key = key, tempo, done = fresh]
            {
                {
                    const juce::ScopedLock sl (store().lock);

                    if (store().wantedCurves.count (key) == 0)
                        return;
                }

                computeCurve (clip, *tempo, key);
                done->store (true);
            });
        }

        if (changed)
        {
            // I clip rifatti per curve o posti che non ci sono più
            {
                const juce::ScopedLock sl (store().lock);
                auto& curves = store().curves;
                curves.erase (std::remove_if (curves.begin(), curves.end(), [&neededCurves] (const auto& entry)
                {
                    return neededCurves.count (entry.key) == 0;
                }), curves.end());
            }

            for (auto it = queuedCurves.begin(); it != queuedCurves.end();)
                it = neededCurves.count (*it) == 0 ? queuedCurves.erase (it) : std::next (it);

            // Le versioni per altri tempi non servono più
            {
                const juce::ScopedLock sl (store().lock);
                auto& entries = store().entries;
                entries.erase (std::remove_if (entries.begin(), entries.end(), [&needed] (const Entry& entry)
                {
                    return needed.count ({ entry.source.get(), entry.ratioKey }) == 0;
                }), entries.end());
            }

            // Si possono richiedere di nuovo (un Annulla, un tempo che torna)
            for (auto it = queued.begin(); it != queued.end();)
                it = needed.count ({ std::get<0> (*it), std::get<1> (*it) }) == 0 ? queued.erase (it) : std::next (it);

            republishAudioTracks (engine);
        }

        return changed;
    }

    void Worker::finishNow (AudioEngine& engine)
    {
        const auto tempo = engine.transport.getTempoMap();
        std::atomic_store (&store().songTempo, tempo);
        auto computed = false;

        forEachStretched (engine, *tempo, [&] (const Clip& clip, double ratio)
        {
            const auto mode = resolved (clip);

            if (mode != Mode::automatic && lookup (clip.audio.get(), ratioKeyOf (ratio), mode) != nullptr)
                return;

            compute (clip.audio, ratio, (Mode) juce::jlimit (0, 2, clip.stretchMode));
            computed = true;
        });

        forEachCurve (engine, *tempo, [&] (const Clip& clip)
        {
            const auto key = curveKeyOf (clip, *tempo);

            if (lookupCurve (key) != nullptr)
                return;

            computeCurve (clip, *tempo, key);
            computed = true;
        });

        if (computed)
            republishAudioTracks (engine);
    }
}
