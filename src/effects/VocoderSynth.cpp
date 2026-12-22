#include "VocoderSynth.h"

namespace
{
    constexpr double twoPi = juce::MathConstants<double>::twoPi;

    // I salti delle onde senza le frequenze "sbagliate" (polyBLEP)
    float blep (double t, double dt) noexcept
    {
        if (t < dt)
        {
            t /= dt;
            return (float) (t + t - t * t - 1.0);
        }

        if (t > 1.0 - dt)
        {
            t = (t - 1.0) / dt;
            return (float) (t * t + t + t + 1.0);
        }

        return 0.0f;
    }

    float frequencyOf (float note) noexcept
    {
        return 440.0f * std::pow (2.0f, (note - 69.0f) / 12.0f);
    }
}

juce::String VocoderSynth::waveName (Wave which)
{
    static const std::array<const char*, numWaves> names { "Saw", "Square", "Pulse", "Sine", "Noise" };
    return names[(size_t) juce::jlimit (0, numWaves - 1, (int) which)];
}

void VocoderSynth::prepare (double newSampleRate)
{
    sampleRate = newSampleRate;
    monoStack.reserve (128);
    reset();
}

void VocoderSynth::reset()
{
    for (auto& voice : voices)
        voice = {};

    monoStack.clear();

    for (auto& note : held)
        note.store (false);

    heldCount = 0;
    droneOn = false;
    droning.store (false);
}

float VocoderSynth::noise() noexcept
{
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return (float) seed * (2.0f / 4294967295.0f) - 1.0f;
}

void VocoderSynth::noteOn (int note, float velocity, const Settings& settings) noexcept
{
    const auto target = frequencyOf ((float) note + settings.transpose);

    if (settings.mono)
    {
        monoStack.erase (std::remove (monoStack.begin(), monoStack.end(), note), monoStack.end());

        if (monoStack.size() < 128)
            monoStack.push_back (note);

        auto& voice = voices[0];
        const auto gliding = voice.active && ! voice.releasing && settings.glide > 0.0005f;
        voice.note = note;
        voice.target = target;
        voice.frequency = gliding ? voice.frequency : target;
        voice.velocity = velocity;

        if (! voice.active || voice.releasing)
            voice.stage = Voice::Stage::attack;

        voice.active = true;
        voice.releasing = false;
        return;
    }

    // Poly: una voce libera, o quella che sta finendo da più tempo, o la più vecchia
    auto* chosen = &voices[0];

    for (auto& voice : voices)
    {
        if (! voice.active)
        {
            chosen = &voice;
            break;
        }

        const auto better = (voice.releasing && ! chosen->releasing) || (voice.releasing == chosen->releasing && voice.age < chosen->age);

        if (better)
            chosen = &voice;
    }

    if (! chosen->active)
        for (size_t i = 0; i < chosen->phases.size(); ++i)
            chosen->phases[i] = 0.5 * (noise() + 1.0f); // le voci dell'Unison non partono insieme

    chosen->note = note;
    chosen->target = chosen->frequency = target;
    chosen->velocity = velocity;
    chosen->stage = Voice::Stage::attack;
    chosen->active = true;
    chosen->releasing = false;
    chosen->age = ++counter;
}

void VocoderSynth::noteOff (int note, const Settings& settings) noexcept
{
    if (settings.mono)
    {
        monoStack.erase (std::remove (monoStack.begin(), monoStack.end(), note), monoStack.end());
        auto& voice = voices[0];

        if (voice.note != note)
            return;

        if (! monoStack.empty())
        {
            voice.note = monoStack.back();
            voice.target = frequencyOf ((float) voice.note + settings.transpose);

            if (settings.glide <= 0.0005f)
                voice.frequency = voice.target;
        }
        else
        {
            voice.releasing = true;
            voice.stage = Voice::Stage::release;
        }

        return;
    }

    for (auto& voice : voices)
        if (voice.active && ! voice.releasing && voice.note == note)
        {
            voice.releasing = true;
            voice.stage = Voice::Stage::release;
        }
}

void VocoderSynth::render (float* left, float* right, int numSamples, const juce::MidiBuffer& midi, const Settings& settings, int firstSample) noexcept
{
    auto position = 0;

    // Drone: senza note tenute suona la sua nota; appena arriva una nota vera si ferma
    const auto updateDrone = [this, &settings]
    {
        const auto wanted = settings.drone && heldCount == 0;

        if (droneOn && (! wanted || droneNote != settings.droneNote))
        {
            noteOff (droneNote, settings);
            droneOn = false;
        }

        if (wanted && ! droneOn)
        {
            droneNote = settings.droneNote;
            noteOn (droneNote, 0.8f, settings);
            droneOn = true;
        }

        droning.store (droneOn, std::memory_order_relaxed);
    };

    updateDrone();

    for (auto it = midi.findNextSamplePosition (firstSample); it != midi.cend(); ++it)
    {
        const auto metadata = *it;

        if (metadata.samplePosition >= firstSample + numSamples)
            break;

        const auto at = juce::jlimit (0, numSamples, metadata.samplePosition - firstSample);

        if (at > position)
        {
            renderVoices (left, right, position, at - position, settings);
            position = at;
        }

        const auto message = metadata.getMessage();

        if (message.isNoteOn())
        {
            if (droneOn)
            {
                noteOff (droneNote, settings);
                droneOn = false;
            }

            if (! held[(size_t) message.getNoteNumber()].exchange (true))
                ++heldCount;

            noteOn (message.getNoteNumber(), message.getFloatVelocity(), settings);
        }
        else if (message.isNoteOff())
        {
            if (held[(size_t) message.getNoteNumber()].exchange (false))
                --heldCount;

            noteOff (message.getNoteNumber(), settings);
        }
        else if (message.isAllNotesOff() || message.isAllSoundOff())
        {
            for (int note = 0; note < 128; ++note)
                if (held[(size_t) note].exchange (false))
                    noteOff (note, settings);

            heldCount = 0;
        }

        updateDrone();
    }

    if (position < numSamples)
        renderVoices (left, right, position, numSamples - position, settings);
}

void VocoderSynth::renderVoices (float* left, float* right, int start, int count, const Settings& settings) noexcept
{
    const auto sr = (float) sampleRate;
    const auto unison = juce::jlimit (1, maxUnison, settings.unison);
    const auto attackStep = 1.0f / std::max (1.0f, settings.attack * sr);
    const auto decayCoefficient = 1.0f - std::exp (-1.0f / std::max (1.0f, settings.decay * sr * 0.3f));
    const auto releaseCoefficient = 1.0f - std::exp (-1.0f / std::max (1.0f, settings.release * sr * 0.3f));
    const auto glideCoefficient = settings.glide > 0.0005f ? 1.0f - std::exp (-1.0f / (settings.glide * sr * 0.3f)) : 1.0f;
    const auto g = (float) std::tan (juce::MathConstants<double>::pi * juce::jlimit (20.0, sampleRate * 0.45, (double) settings.cutoff) / sampleRate);
    const auto k = 2.0f - 1.94f * juce::jlimit (0.0f, 1.0f, settings.resonance);
    const auto a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;
    const auto level = 0.25f / std::sqrt ((float) unison);
    const std::array<float, 2> oscLevels { 1.0f - settings.oscMix, settings.oscMix };
    const std::array<Wave, 2> waves { settings.wave1, settings.wave2 };

    // Le voci dell'Unison: l'intonazione (±Detune/2) e il posto fra sinistra e destra
    std::array<float, maxUnison> ratios {}, gainsLeft {}, gainsRight {};

    for (int u = 0; u < unison; ++u)
    {
        const auto spread = unison > 1 ? (float) u / (float) (unison - 1) * 2.0f - 1.0f : 0.0f;
        ratios[(size_t) u] = std::pow (2.0f, spread * settings.detune * 0.5f / 1200.0f);
        gainsLeft[(size_t) u] = std::sqrt (0.5f * (1.0f - 0.8f * spread));
        gainsRight[(size_t) u] = std::sqrt (0.5f * (1.0f + 0.8f * spread));
    }

    const auto tune2 = std::pow (2.0f, settings.tune2 / 12.0f);

    for (auto& voice : voices)
    {
        if (! voice.active)
            continue;

        // Il Pitch e le note che cambiano: si segue il bersaglio (con il Glide in Mono)
        voice.target = frequencyOf ((float) voice.note + settings.transpose);

        for (int i = start; i < start + count; ++i)
        {
            voice.frequency += glideCoefficient * (voice.target - voice.frequency);

            switch (voice.stage)
            {
                case Voice::Stage::attack:
                    voice.envelope += attackStep;

                    if (voice.envelope >= 1.0f)
                    {
                        voice.envelope = 1.0f;
                        voice.stage = Voice::Stage::decay;
                    }
                    break;

                case Voice::Stage::decay:
                    voice.envelope += decayCoefficient * (settings.sustain - voice.envelope);

                    if (std::abs (voice.envelope - settings.sustain) < 1.0e-4f)
                        voice.stage = Voice::Stage::sustain;
                    break;

                case Voice::Stage::sustain:
                    voice.envelope = settings.sustain;
                    break;

                case Voice::Stage::release:
                    voice.envelope -= releaseCoefficient * voice.envelope;
                    break;
            }

            if (voice.stage == Voice::Stage::release && voice.envelope < 1.0e-4f)
            {
                voice.active = false;
                voice.envelope = 0.0f;
                voice.filter = {};
                break;
            }

            std::array<float, 2> out {};

            for (int o = 0; o < 2; ++o)
            {
                if (oscLevels[(size_t) o] <= 0.0f)
                    continue;

                const auto base = (double) voice.frequency * (o == 1 ? tune2 : 1.0f) / sampleRate;

                for (int u = 0; u < unison; ++u)
                {
                    auto& phase = voice.phases[(size_t) (o * maxUnison + u)];
                    const auto dt = std::min (0.45, base * ratios[(size_t) u]);
                    float value = 0.0f;

                    switch (waves[(size_t) o])
                    {
                        case Wave::saw:    value = (float) (2.0 * phase - 1.0) - blep (phase, dt); break;
                        case Wave::square: value = (phase < 0.5 ? 1.0f : -1.0f) + blep (phase, dt) - blep (std::fmod (phase + 0.5, 1.0), dt); break;
                        case Wave::pulse:  value = (phase < 0.25 ? 1.0f : -1.0f) + blep (phase, dt) - blep (std::fmod (phase + 0.75, 1.0), dt); break;
                        case Wave::sine:   value = (float) std::sin (twoPi * phase); break;
                        case Wave::noise:  value = noise(); break;
                    }

                    phase += dt;
                    phase -= std::floor (phase);
                    value *= oscLevels[(size_t) o];
                    out[0] += value * gainsLeft[(size_t) u];
                    out[1] += value * gainsRight[(size_t) u];
                }
            }

            // Il filtro passa-basso (state variable), per lato
            const auto gain = voice.envelope * voice.velocity * level;

            for (size_t c = 0; c < 2; ++c)
            {
                auto& state = voice.filter[c];
                const auto v3 = out[c] - state[1];
                const auto v1 = a1 * state[0] + a2 * v3;
                const auto v2 = state[1] + a2 * state[0] + a3 * v3;
                state[0] = 2.0f * v1 - state[0];
                state[1] = 2.0f * v2 - state[1];
                (c == 0 ? left : right)[i] += v2 * gain;
            }
        }
    }
}
