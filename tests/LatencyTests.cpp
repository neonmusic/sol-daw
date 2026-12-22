// Test della compensazione del ritardo degli effetti: una traccia con un effetto lento (il Gate con Lookahead) e una
// senza suonano ancora insieme, anche dentro un gruppo, con le mandate verso un ritorno lento e con un effetto lento
// sul Master; il metronomo aspetta; un effetto spento non ritarda; l'esportazione e "Converti in audio" saltano il
// ritardo (il colpo resta al suo posto).

#include "../src/AudioClips.h"
#include "../src/AudioEngine.h"
#include "TestCheck.h"

namespace
{
    constexpr double rate = 48000.0;
    constexpr int blockSize = 512;
    constexpr int hitAt = 9600;   // il colpo, a 0.2 secondi
    constexpr int lookahead = 96; // il Gate con Lookahead 2 ms a 48 kHz

    // Un suono fatto di un colpo solo
    std::shared_ptr<const AudioSample> hit (float value, const juce::String& name)
    {
        juce::AudioBuffer<float> audio (2, (int) rate * 2);
        audio.clear();

        for (int c = 0; c < 2; ++c)
            audio.setSample (c, hitAt, value);

        return AudioSample::fromBuffer (juce::File ("/prova/" + name + ".wav"), std::move (audio), rate);
    }

    AudioEngine::Track& hitTrack (AudioEngine& engine, float value, const juce::String& name)
    {
        auto& track = engine.addTrack (true);
        track.midi.name = name;
        auto clip = AudioClips::makeClip (hit (value, name), 0.0, 120.0);
        clip.followTempo = false;
        track.midi.setClips ({ clip });
        return track;
    }

    void set (juce::AudioProcessor& processor, const juce::String& id, float plainValue)
    {
        for (auto* parameter : processor.getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter); ranged != nullptr && ranged->getParameterID() == id)
                ranged->setValueNotifyingHost (ranged->convertTo0to1 (plainValue));
    }

    // Un Gate che lascia passare tutto (Mix 0) ma con il Lookahead: lo stesso suono, 2 ms dopo
    EffectChain::Slot* slowEffect (EffectChain& chain)
    {
        auto* slot = chain.add ("gate");
        set (*slot->processor, "lookahead", 3);
        set (*slot->processor, "mix", 0);
        return slot;
    }

    AudioEngine& song (AudioEngine& engine)
    {
        engine.prepareToPlay (blockSize, rate);
        engine.metronome.setEnabled (false);
        engine.transport.setBpm (120.0);
        engine.getTrack (0).channel.setMuted (true); // la traccia MIDI vuota di partenza non conta
        return engine;
    }

    // Il suono che esce, da Play, per mezzo secondo
    std::vector<float> play (AudioEngine& engine)
    {
        juce::AudioBuffer<float> buffer (2, blockSize);
        std::vector<float> out;
        engine.transport.stop();
        engine.transport.play (0.0);

        for (int i = 0; i < 48; ++i)
        {
            engine.getNextAudioBlock (juce::AudioSourceChannelInfo (buffer));

            for (int s = 0; s < blockSize; ++s)
                out.push_back (buffer.getSample (0, s));
        }

        return out;
    }

    struct Peak
    {
        int at = -1;
        float value = 0.0f;
        int count = 0; // quanti campioni non sono silenzio
    };

    Peak peakOf (const std::vector<float>& samples)
    {
        Peak peak;

        for (int i = 0; i < (int) samples.size(); ++i)
        {
            if (std::abs (samples[(size_t) i]) > 1.0e-4f)
                ++peak.count;

            if (std::abs (samples[(size_t) i]) > std::abs (peak.value))
                peak = { i, samples[(size_t) i], peak.count };
        }

        for (int i = peak.at + 1; i < (int) samples.size(); ++i)
            if (std::abs (samples[(size_t) i]) > 1.0e-4f)
                ++peak.count;

        return peak;
    }

    juce::String describe (const Peak& peak)
    {
        return "il colpo a " + juce::String (peak.at) + ", " + juce::String (peak.value, 3) + ", campioni sonori " + juce::String (peak.count);
    }
}

void runLatencyTests()
{
    std::cout << "\nCompensazione del ritardo degli effetti\n";

    Peak reference;

    {
        AudioEngine engine;
        song (engine);
        hitTrack (engine, 0.25f, "Uno");
        reference = peakOf (play (engine));
        check (engine.getLatencySamples() == 0 && reference.count == 1 && std::abs (reference.value - 0.25f) < 1.0e-4f,
               "Senza effetti lenti nessun ritardo: " + describe (reference));
    }

    {
        AudioEngine engine;
        song (engine);
        hitTrack (engine, 0.25f, "Veloce");
        auto& slow = hitTrack (engine, 0.5f, "Lenta");
        slowEffect (slow.effects);
        const auto peak = peakOf (play (engine));
        check (engine.getLatencySamples() == lookahead && peak.count == 1 && std::abs (peak.value - 0.75f) < 1.0e-4f && peak.at == reference.at + lookahead,
               "Due tracce, una con un effetto lento: suonano insieme, 2 ms dopo (" + describe (peak) + ")");
    }

    {
        AudioEngine engine;
        song (engine);
        auto& inside = hitTrack (engine, 0.25f, "Nel gruppo");
        hitTrack (engine, 0.5f, "Fuori");
        const auto group = engine.createGroup ({ inside.midi.getId() }, "Lento");
        slowEffect (engine.getGroup (group).effects);
        const auto peak = peakOf (play (engine));
        check (engine.getLatencySamples() == lookahead && peak.count == 1 && std::abs (peak.value - 0.75f) < 1.0e-4f && peak.at == reference.at + lookahead,
               "Un gruppo con un effetto lento e una traccia fuori: insieme (" + describe (peak) + ")");
    }

    {
        // La traccia lenta, il suo gruppo lento e la mandata verso un ritorno lento: tutto arriva nello stesso campione
        AudioEngine engine;
        song (engine);
        auto& slow = hitTrack (engine, 0.2f, "Lenta");
        slowEffect (slow.effects);
        auto& sender = hitTrack (engine, 0.1f, "Manda");
        sender.channel.setSendDb (0, 0.0f);
        hitTrack (engine, 0.3f, "Sola");
        const auto group = engine.createGroup ({ slow.midi.getId() }, "Lento");
        slowEffect (engine.getGroup (group).effects);
        engine.getGroup (group).channel.setSendDb (0, 0.0f);
        slowEffect (engine.getReturn (0).effects);
        const auto peak = peakOf (play (engine));
        const auto expected = 0.2f + 0.1f + 0.3f + 0.1f + 0.2f; // le tre tracce, la mandata della traccia, quella del gruppo
        check (engine.getLatencySamples() == 3 * lookahead && peak.count == 1 && std::abs (peak.value - expected) < 1.0e-4f
                   && peak.at == reference.at + 3 * lookahead,
               "Traccia, gruppo, mandate e ritorno lenti: tutto nello stesso istante (" + describe (peak) + ")");
    }

    {
        AudioEngine engine;
        song (engine);
        hitTrack (engine, 0.25f, "Uno");
        slowEffect (engine.masterEffects);
        const auto peak = peakOf (play (engine));
        check (engine.getLatencySamples() == lookahead && peak.at == reference.at + lookahead, "Un effetto lento sul Master: conta nel ritardo totale");
    }

    {
        // Il metronomo aspetta il ritardo degli effetti: il click resta a tempo con quello che senti
        const auto firstClick = [] (bool slow)
        {
            AudioEngine engine;
            song (engine);
            engine.getTrack (0).channel.setMuted (true);
            engine.metronome.setEnabled (true);

            if (slow)
            {
                auto& track = engine.addTrack (true);
                slowEffect (track.effects);
            }

            // Il Gate dichiara il ritardo del Lookahead al primo pezzo di suono: prima si suona un po', poi si
            // aspetta da fermi che i click rimasti escano
            play (engine);
            engine.transport.stop();
            juce::AudioBuffer<float> silence (2, blockSize);

            for (int i = 0; i < 8; ++i)
                engine.getNextAudioBlock (juce::AudioSourceChannelInfo (silence));

            const auto out = play (engine);

            for (int i = 0; i < (int) out.size(); ++i)
                if (std::abs (out[(size_t) i]) > 1.0e-6f)
                    return i;

            return -1;
        };

        const auto plain = firstClick (false), waiting = firstClick (true);
        check (plain >= 0 && waiting == plain + lookahead, "Il metronomo aspetta: click a " + juce::String (plain) + " e " + juce::String (waiting));
    }

    {
        AudioEngine engine;
        song (engine);
        hitTrack (engine, 0.25f, "Veloce");
        auto& slow = hitTrack (engine, 0.5f, "Lenta");
        auto* slot = slowEffect (slow.effects);
        slot->on.store (false);
        const auto peak = peakOf (play (engine));
        check (engine.getLatencySamples() == 0 && peak.at == reference.at && std::abs (peak.value - 0.75f) < 1.0e-4f,
               "Un effetto spento non ritarda niente");
    }

    {
        // L'esportazione e "Converti in audio": il colpo resta al suo posto, anche con gruppo e ritorno lenti
        AudioEngine engine;
        song (engine);
        auto& slow = hitTrack (engine, 0.5f, "Lenta");
        slowEffect (slow.effects);
        hitTrack (engine, 0.25f, "Veloce");
        const auto group = engine.createGroup ({ slow.midi.getId() }, "Lento");
        slowEffect (engine.getGroup (group).effects);
        slowEffect (engine.getReturn (1).effects);
        std::vector<float> mix, taken;

        {
            AudioEngine::OfflineSession session (engine, rate, 0.0);
            session.capture ({ slow.midi.getId() }, true);
            juce::AudioBuffer<float> buffer (2, AudioEngine::OfflineSession::blockSize);

            for (int i = 0; i < 40; ++i)
            {
                session.render (buffer, AudioEngine::OfflineSession::blockSize);

                for (int s = 0; s < buffer.getNumSamples(); ++s)
                {
                    mix.push_back (buffer.getSample (0, s));
                    taken.push_back (session.captured()[0].getSample (0, s));
                }
            }
        }

        const auto mixPeak = peakOf (mix), takenPeak = peakOf (taken);
        check (mixPeak.at == reference.at && mixPeak.count == 1 && std::abs (mixPeak.value - 0.75f) < 1.0e-4f,
               "Esportazione: il colpo al suo posto, senza ritardo (" + describe (mixPeak) + ")");
        check (takenPeak.at == reference.at && std::abs (takenPeak.value - 0.5f) < 1.0e-4f,
               "Converti in audio: la traccia presa al suo posto (" + describe (takenPeak) + ")");
    }
}
