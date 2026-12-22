// Test della traccia di riferimento: la misura del volume (LUFS) su suoni noti, il silenzio scartato,
// la misura mentre suona uguale a quella del suono intero; il riferimento che suona al posto del tuo
// pezzo solo con B e solo mentre il brano va, dal punto scelto, con il volume pareggiato e senza scatti;
// il riferimento salvato nel brano.

#include "../src/AudioEngine.h"
#include "../src/Loudness.h"
#include "TestCheck.h"

namespace
{
    constexpr double sampleRate = 48000.0;
    constexpr int blockSize = 512;

    juce::AudioBuffer<float> sine (double frequency, float amplitude, double seconds, double rate = sampleRate)
    {
        juce::AudioBuffer<float> audio (2, (int) (seconds * rate));

        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            const auto value = amplitude * (float) std::sin (juce::MathConstants<double>::twoPi * frequency * i / rate);
            audio.setSample (0, i, value);
            audio.setSample (1, i, value);
        }

        return audio;
    }

    // Un riferimento finto: ogni campione vale la sua posizione in secondi / 100, così si sa da dove suona
    std::shared_ptr<const AudioSample> rampSample (double seconds)
    {
        auto sample = std::make_shared<AudioSample>();
        sample->sampleRate = sampleRate;
        sample->audio.setSize (2, (int) (seconds * sampleRate));

        for (int i = 0; i < sample->audio.getNumSamples(); ++i)
            for (int channel = 0; channel < 2; ++channel)
                sample->audio.setSample (channel, i, (float) (i / sampleRate / 100.0));

        return sample;
    }

    std::vector<float> render (AudioEngine& engine, int numSamples)
    {
        juce::AudioBuffer<float> buffer (2, blockSize);
        std::vector<float> output;

        for (int done = 0; done < numSamples; done += blockSize)
        {
            engine.getNextAudioBlock (juce::AudioSourceChannelInfo (buffer));
            output.insert (output.end(), buffer.getReadPointer (0), buffer.getReadPointer (0) + blockSize);
        }

        output.resize ((size_t) numSamples);
        return output;
    }

    bool near (double a, double b, double tolerance) { return std::abs (a - b) <= tolerance; }
}

void runReferenceTests()
{
    std::cout << "Riferimento: la misura del volume\n";
    {
        const auto full = Loudness::integrated (Loudness::stepsOf (sine (1000.0, 1.0f, 5.0), sampleRate));
        check (full.has_value() && near (*full, 0.0, 0.2), "un tono a 1000 Hz al massimo, sui due lati: circa 0 LUFS");

        const auto quiet = Loudness::integrated (Loudness::stepsOf (sine (1000.0, 0.1f, 5.0), sampleRate));
        check (quiet.has_value() && full.has_value() && near (*quiet, *full - 20.0, 0.05), "10 volte più piano: 20 dB di meno");

        const auto at44 = Loudness::integrated (Loudness::stepsOf (sine (1000.0, 1.0f, 5.0, 44100.0), 44100.0));
        check (at44.has_value() && full.has_value() && near (*at44, *full, 0.05), "a 44,1 kHz la stessa misura");

        const auto low = Loudness::integrated (Loudness::stepsOf (sine (30.0, 1.0f, 5.0), sampleRate));
        check (low.has_value() && full.has_value() && *low < *full - 3.0, "i bassissimi contano meno per l'orecchio");

        juce::AudioBuffer<float> silence (2, (int) (5.0 * sampleRate));
        silence.clear();
        check (! Loudness::integrated (Loudness::stepsOf (silence, sampleRate)).has_value(), "il silenzio non ha una misura");

        auto half = sine (1000.0, 0.5f, 10.0);
        half.clear (half.getNumSamples() / 2, half.getNumSamples() / 2);
        const auto toneOnly = Loudness::integrated (Loudness::stepsOf (sine (1000.0, 0.5f, 5.0), sampleRate));
        const auto withSilence = Loudness::integrated (Loudness::stepsOf (half, sampleRate));
        check (toneOnly.has_value() && withSilence.has_value() && near (*toneOnly, *withSilence, 0.2),
               "le pause non abbassano la misura");

        // La misura mentre suona, a blocchi, dà lo stesso risultato
        Loudness::Meter meter;
        meter.prepare (sampleRate);
        const auto tone = sine (1000.0, 0.25f, 3.0);
        std::vector<double> steps;

        for (int start = 0; start + blockSize <= tone.getNumSamples(); start += blockSize)
        {
            juce::AudioBuffer<float> block (2, blockSize);

            for (int channel = 0; channel < 2; ++channel)
                block.copyFrom (channel, 0, tone, channel, start, blockSize);

            meter.process (block, blockSize);

            if (start % (blockSize * 20) == 0)
                meter.takeSteps (steps);
        }

        meter.takeSteps (steps);
        const auto whole = Loudness::integrated (Loudness::stepsOf (tone, sampleRate));
        const auto live = Loudness::integrated (steps);
        check (steps.size() >= 29 && whole.has_value() && live.has_value() && near (*whole, *live, 0.1),
               "la misura mentre suona è uguale a quella del suono intero");
    }

    std::cout << "Riferimento: A/B nel motore\n";
    {
        AudioEngine engine;
        engine.prepareToPlay (blockSize, sampleRate);
        engine.metronome.setEnabled (false);
        engine.transport.setLoop (false, 16.0);
        engine.reference.setSample (rampSample (60.0));
        engine.reference.setStartSeconds (10.0);

        engine.transport.play();
        auto output = render (engine, blockSize * 4);
        check (juce::exactlyEqual (output.back(), 0.0f), "con A si sente il tuo pezzo (qui silenzio), non il riferimento");

        engine.reference.setListening (true);
        output = render (engine, (int) sampleRate / 10); // 0,1 s: il passaggio dura 20 ms

        const auto seconds = engine.transport.getPositionInBeats() * 60.0 / engine.transport.getBpm();
        const auto expected = (float) ((10.0 + seconds) / 100.0);
        check (std::abs (output.back() - expected) < 0.0005f, "con B suona il riferimento, dal punto scelto più il tempo passato");
        check (output.front() < output.back() * 0.5f, "il passaggio da A a B è graduale (niente scatto)");

        auto rising = true;

        for (size_t i = 1; i < output.size(); ++i)
            rising = rising && output[i] >= output[i - 1] - 1.0e-6f;

        check (rising, "durante il passaggio il suono sale senza salti indietro");

        engine.reference.setGainDecibels (-6.0f);
        output = render (engine, (int) sampleRate / 5); // il volume cambia in 50 ms
        const auto nowSeconds = engine.transport.getPositionInBeats() * 60.0 / engine.transport.getBpm();
        const auto expectedQuieter = (float) ((10.0 + nowSeconds) / 100.0) * juce::Decibels::decibelsToGain (-6.0f);
        check (std::abs (output.back() - expectedQuieter) < 0.001f, "il volume pareggiato abbassa il riferimento");
        check (engine.reference.getPositionSeconds() > 10.0, "si sa dove sta suonando il riferimento");

        engine.transport.stop();
        output = render (engine, (int) sampleRate / 10);
        check (juce::exactlyEqual (output.back(), 0.0f) && engine.reference.getPositionSeconds() < 0.0,
               "da fermo il riferimento tace, anche con B");

        // Nel Loop il riferimento ricomincia con il brano
        engine.reference.setGainDecibels (0.0f);
        engine.transport.setLoop (true, 4.0);
        engine.transport.play (3.9);
        output = render (engine, (int) (sampleRate * 0.3));
        const auto loopSeconds = engine.transport.getPositionInBeats() * 60.0 / engine.transport.getBpm();
        check (engine.transport.getPositionInBeats() < 1.0 && std::abs (output.back() - (float) ((10.0 + loopSeconds) / 100.0)) < 0.002f,
               "nel Loop il riferimento torna indietro con il brano");

        engine.reference.setSample (nullptr);
        output = render (engine, blockSize * 8);
        check (juce::exactlyEqual (output.back(), 0.0f), "senza riferimento, B non suona niente di strano");
    }

    std::cout << "Riferimento: nel brano\n";
    {
        ProjectData project;
        project.referenceFile = juce::File ("/home/franco/Musica/riferimento.mp3");
        project.referenceStartSeconds = 42.5;
        const auto xml = ProjectFile::toXml (project);
        const auto loaded = ProjectFile::fromXml (*xml);
        check (loaded.has_value() && loaded->referenceFile == project.referenceFile && near (loaded->referenceStartSeconds, 42.5, 1.0e-9),
               "il riferimento e il suo punto di partenza si salvano nel brano");

        const auto empty = ProjectFile::fromXml (*ProjectFile::toXml (ProjectData {}));
        check (empty.has_value() && empty->referenceFile == juce::File() && xml->getChildByName ("Reference") != nullptr
                   && ProjectFile::toXml (ProjectData {})->getChildByName ("Reference") == nullptr,
               "un brano senza riferimento non ne ha");

        AudioEngine engine;
        engine.reference.setSample (rampSample (1.0));
        engine.reference.setListening (true);
        engine.applyProject (std::move (project));
        check (engine.reference.getFile() == juce::File ("/home/franco/Musica/riferimento.mp3")
                   && engine.reference.getSample() == nullptr && ! engine.reference.isListening(),
               "aprendo un brano il riferimento cambia e si riparte da A");
        check (engine.captureProject().referenceFile == engine.reference.getFile(), "e si risalva uguale");
    }
}
