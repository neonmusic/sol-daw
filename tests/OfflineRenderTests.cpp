// Test di "suonare di nascosto": l'esportazione scrive il brano in un file (lungo quanto il brano più la coda,
// oppure esatto per il loop), Converti in audio prende la traccia prima del volume, Annulla cancella il file;
// mentre si suona di nascosto la scheda audio riceve silenzio, e alla fine tutto torna com'era.

#include "../src/OfflineRender.h"
#include "../src/effects/DrillProcessor.h"
#include "../src/effects/MorphProcessor.h"
#include "TestCheck.h"

namespace
{
    constexpr double rate = 48000.0;

    // Un brano a 120: una nota lunga una battuta nella battuta 1, su Sol Synth
    void makeSong (AudioEngine& engine)
    {
        engine.prepareToPlay (512, rate);
        engine.transport.setBpm (120.0);
        engine.transport.setLoop (true, 16.0);
        engine.metronome.setEnabled (true);

        Clip clip;
        clip.id = newClipId();
        clip.start = 0.0;
        clip.length = clip.loopLength = 4.0;
        clip.notes.push_back ({ 57, 0.0, 3.5, 110 });
        engine.getTrack (0).midi.setClips ({ clip });
    }

    std::unique_ptr<juce::AudioFormatReader> read (const juce::File& file)
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        return std::unique_ptr<juce::AudioFormatReader> (formats.createReaderFor (file));
    }

    float loudness (juce::AudioFormatReader& reader)
    {
        juce::AudioBuffer<float> audio (2, (int) reader.lengthInSamples);
        reader.read (&audio, 0, (int) reader.lengthInSamples, 0, true, true);
        return audio.getMagnitude (0, audio.getNumSamples());
    }
}

void runOfflineRenderTests()
{
    {
        // Il dithering: solo a 16 bit, un rumore di ±1 bit di 16 (TPDF), in media zero
        using F = OfflineRender::Format;
        check (OfflineRender::needsDither (F::wav16) && OfflineRender::needsDither (F::flac16) && OfflineRender::needsDither (F::mp3)
               && ! OfflineRender::needsDither (F::wav24) && ! OfflineRender::needsDither (F::wav32) && ! OfflineRender::needsDither (F::flac24),
               "Dither: solo nei formati a 16 bit");

        juce::AudioBuffer<float> silent (2, 48000);
        silent.clear();
        juce::Random random (1);
        OfflineRender::addDither (silent, silent.getNumSamples(), random);
        const auto peak = silent.getMagnitude (0, silent.getNumSamples());
        double sum = 0.0;

        for (int i = 0; i < silent.getNumSamples(); ++i)
            sum += silent.getSample (0, i);

        check (peak > 0.5f / 32768.0f && peak <= 1.0f / 32768.0f && std::abs (sum / silent.getNumSamples()) < 0.02 / 32768.0,
               "Dither: al massimo 1 bit di 16, in media zero");
    }

    const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("SolDawEsporta", "", false);

    std::cout << "Esporta audio: il brano in un file\n";
    {
        AudioEngine engine;
        makeSong (engine);
        check (juce::exactlyEqual (OfflineRender::songEnd (engine), 4.0), "il brano finisce alla fine dell'ultimo clip");

        OfflineRender::Job job;
        job.endBeat = OfflineRender::songEnd (engine);
        job.sampleRate = 44100.0;
        job.format = OfflineRender::Format::wav24;
        job.outputs.push_back ({ folder.getChildFile ("Brano.wav"), -1 });
        OfflineRender::Progress progress;
        const auto result = OfflineRender::render (engine, job, progress);

        auto reader = read (job.outputs[0].file);
        const auto seconds = reader != nullptr ? (double) reader->lengthInSamples / reader->sampleRate : 0.0;
        check (result.wasOk() && reader != nullptr && juce::exactlyEqual (reader->sampleRate, 44100.0) && reader->bitsPerSample == 24
                   && reader->numChannels == 2,
               "un WAV a 24 bit, stereo, alla frequenza chiesta");
        check (seconds > 2.0 && seconds < 2.0 + 10.5, "lungo quanto il brano (2 s) più la coda, che finisce da sola ("
                                                          + juce::String (seconds, 2) + " s)");
        check (reader != nullptr && loudness (*reader) > 0.05f, "e dentro c'è il suono");
        check (juce::exactlyEqual (progress.done.load(), 1.0f), "la barra arriva in fondo");

        check (engine.transport.isLooping() && juce::exactlyEqual (engine.transport.getLoopLengthBeats(), 16.0) && engine.metronome.isEnabled()
                   && ! engine.transport.isPlaying() && juce::exactlyEqual (engine.getSampleRate(), rate),
               "dopo, tutto torna com'era: loop, metronomo, frequenza della scheda, trasporto fermo");

        // Il loop: esatto, senza coda, così si ripete senza scatti
        job.endBeat = 4.0;
        job.withTail = false;
        job.outputs = { { folder.getChildFile ("Loop.wav"), -1 } };
        OfflineRender::render (engine, job, progress);
        auto loop = read (job.outputs[0].file);
        check (loop != nullptr && loop->lengthInSamples == (juce::int64) (2.0 * 44100.0), "il loop è lungo esatto, senza coda");

        // Gli altri formati
        for (auto format : { OfflineRender::Format::flac16, OfflineRender::Format::ogg, OfflineRender::Format::wav32 })
        {
            job.format = format;
            job.outputs = { { folder.getChildFile ("Formato" + OfflineRender::extensionOf (format)), -1 } };
            const auto ok = OfflineRender::render (engine, job, progress).wasOk();
            auto written = read (job.outputs[0].file);
            check (ok && written != nullptr && loudness (*written) > 0.05f, OfflineRender::formatName (format) + ": si scrive e si rilegge");
        }

        // L'MP3 lo scrive il programma lame (se c'è); sopra i 48 kHz si suona a 48 kHz
        if (OfflineRender::lameProgram() != juce::File())
        {
            job.format = OfflineRender::Format::mp3;
            job.sampleRate = 96000.0;
            job.outputs = { { folder.getChildFile ("Formato.mp3"), -1 } };
            const auto ok = OfflineRender::render (engine, job, progress).wasOk();
            auto written = read (job.outputs[0].file);
            check (ok && written != nullptr && loudness (*written) > 0.05f && juce::exactlyEqual (written->sampleRate, 48000.0)
                       && std::abs (written->lengthInSamples / 48000.0 - 2.0) < 0.1,
                   "MP3: lo scrive lame, a 48 kHz, lungo giusto, e si rilegge");
        }
        else
        {
            std::cout << "  (MP3 non provato: manca il programma lame)\n";
        }
    }

    std::cout << "Converti in audio: la traccia prima del volume\n";
    {
        AudioEngine engine;
        makeSong (engine);
        auto& track = engine.getTrack (0);
        track.channel.setVolumeDb (-30.0f);
        track.channel.setMuted (true);

        OfflineRender::Job job;
        job.endBeat = 4.0;
        job.withTail = false;
        job.preFader = true;
        job.format = OfflineRender::Format::wav32;
        job.sampleRate = rate;
        job.outputs = { { folder.getChildFile ("Prima.wav"), track.midi.getId() }, { folder.getChildFile ("Mix.wav"), -1 } };
        OfflineRender::Progress progress;
        OfflineRender::render (engine, job, progress);

        auto before = read (job.outputs[0].file);
        auto mix = read (job.outputs[1].file);
        check (before != nullptr && loudness (*before) > 0.05f && mix != nullptr && loudness (*mix) < 1.0e-6f,
               "la traccia muta e a -30 dB si prende piena (prima del volume), mentre il mix tace ("
                   + juce::String (before != nullptr ? loudness (*before) : -1.0f, 4) + ", " + juce::String (mix != nullptr ? loudness (*mix) : -1.0f, 6) + ")");

        track.channel.setMuted (false);
        job.preFader = false;
        job.outputs = { { folder.getChildFile ("Dopo.wav"), track.midi.getId() } };
        OfflineRender::render (engine, job, progress);
        auto after = read (job.outputs[0].file);
        check (after != nullptr && before != nullptr && loudness (*after) < loudness (*before) * 0.1f,
               "dopo il volume (le tracce dell'esportazione) è 30 dB più piano");

        engine.copyMixerSettings (track.midi.getId(), engine.addTrack (true).midi.getId());
        check (juce::approximatelyEqual (engine.getTrack (1).channel.getVolumeDb(), -30.0f) && ! engine.getTrack (1).channel.isMuted(),
               "la traccia audio nuova prende volume e pan (ma non il muto)");
    }

    std::cout << "Print del Drill: la traccia con i suoi effetti\n";
    {
        AudioEngine engine;
        makeSong (engine);
        engine.metronome.setEnabled (false);
        auto& track = engine.getTrack (0);

        const auto printed = [&engine, &track, &folder] (const juce::String& name)
        {
            OfflineRender::Job job;
            job.endBeat = 4.0;
            job.withTail = false;
            job.preFader = true;
            job.format = OfflineRender::Format::wav32;
            job.sampleRate = rate;
            job.outputs = { { folder.getChildFile (name), track.midi.getId() } };
            OfflineRender::Progress progress;
            OfflineRender::render (engine, job, progress);
            juce::AudioBuffer<float> audio;

            if (auto reader = read (job.outputs[0].file))
            {
                audio.setSize (2, (int) reader->lengthInSamples);
                reader->read (&audio, 0, (int) reader->lengthInSamples, 0, true, true);
            }

            return audio;
        };

        const auto difference = [] (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
        {
            auto worst = 0.0f;

            for (int i = 0; i < std::min (a.getNumSamples(), b.getNumSamples()); ++i)
                worst = std::max (worst, std::abs (a.getSample (0, i) - b.getSample (0, i)));

            return worst;
        };

        const auto plain = printed ("Senza drill.wav");
        auto* slot = track.effects.add ("drill");
        auto* drill = slot != nullptr ? dynamic_cast<DrillProcessor*> (slot->processor.get()) : nullptr;

        const auto set = [drill] (const char* id, float value)
        {
            if (auto* parameter = drill->parameters.getParameter (id))
                parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
        };

        if (drill != nullptr)
            set ("chance", 0.0f);

        const auto still = printed ("Drill fermo.wav");

        if (drill != nullptr)
        {
            set ("chance", 1.0f);
            set ("length", 0.0f);
            set ("reverse", 1.0f);
        }

        const auto drilled = printed ("Drill.wav");
        // Sol Synth non suona mai identico due volte (le fasi, il Drift): conta che il Drill fermo cambi poco e quello acceso tanto
        check (drill != nullptr && plain.getNumSamples() == 96000 && difference (plain, still) < 0.03f && difference (plain, drilled) > 0.1f
                   && drilled.getMagnitude (0, drilled.getNumSamples()) > 0.05f,
               "il Print prende la traccia con il Drill: con Chance 0 come prima, trapanata diversa (" + juce::String (plain.getNumSamples()) + " campioni, "
                   + juce::String (difference (plain, still), 7) + ", " + juce::String (difference (plain, drilled), 3) + ")");
    }

    std::cout << "RENDER di Sol Morph: la traccia con Morph, senza il suo ritardo\n";
    {
        AudioEngine engine;
        makeSong (engine);
        engine.metronome.setEnabled (false);
        auto& track = engine.getTrack (0);

        const auto rendered = [&engine, &track, &folder] (const juce::String& name)
        {
            OfflineRender::Job job;
            job.endBeat = 4.0;
            job.withTail = false;
            job.preFader = true;
            job.format = OfflineRender::Format::wav32;
            job.sampleRate = rate;
            job.outputs = { { folder.getChildFile (name), track.midi.getId() } };
            OfflineRender::Progress progress;
            OfflineRender::render (engine, job, progress);
            juce::AudioBuffer<float> audio;

            if (auto reader = read (job.outputs[0].file))
            {
                audio.setSize (2, (int) reader->lengthInSamples);
                reader->read (&audio, 0, (int) reader->lengthInSamples, 0, true, true);
            }

            return audio;
        };

        const auto difference = [] (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
        {
            auto worst = 0.0f;

            for (int i = 0; i < std::min (a.getNumSamples(), b.getNumSamples()); ++i)
                worst = std::max (worst, std::abs (a.getSample (0, i) - b.getSample (0, i)));

            return worst;
        };

        const auto plain = rendered ("Senza morph.wav");
        auto* slot = track.effects.add ("morph");
        auto* morph = slot != nullptr ? dynamic_cast<MorphProcessor*> (slot->processor.get()) : nullptr;
        const auto still = rendered ("Morph a zero.wav");

        if (morph != nullptr)
            if (auto* parameter = morph->parameters.getParameter ("morph"))
                parameter->setValueNotifyingHost (parameter->convertTo0to1 (1.0f));

        const auto melted = rendered ("Morph.wav");
        check (morph != nullptr && plain.getNumSamples() == 96000 && still.getNumSamples() == 96000 && difference (plain, still) < 0.03f
                   && difference (plain, melted) > 0.1f && melted.getMagnitude (0, melted.getNumSamples()) > 0.02f,
               "il RENDER prende la traccia con Morph: a MORPH 0 come prima (il ritardo di 2048 campioni compensato), sciolta diversa ("
                   + juce::String (difference (plain, still), 7) + ", " + juce::String (difference (plain, melted), 3) + ")");
    }

    std::cout << "Suonare di nascosto: la scheda tace, Annulla cancella\n";
    {
        AudioEngine engine;
        makeSong (engine);
        engine.transport.play();
        juce::AudioBuffer<float> fromCard (2, 512);
        float cardLevel = 1.0f;

        {
            AudioEngine::OfflineSession session (engine, rate, 0.0);
            juce::AudioBuffer<float> mix (2, 512);
            session.render (mix, 512);

            // La scheda chiede il suono da un altro thread, come fa davvero
            auto card = std::thread ([&]
            {
                fromCard.applyGain (0.0f);
                fromCard.setSample (0, 0, 1.0f);
                engine.getNextAudioBlock (juce::AudioSourceChannelInfo (fromCard));
                cardLevel = fromCard.getMagnitude (0, 512);
            });
            card.join();
        }

        check (cardLevel < 1.0e-6f, "mentre si suona di nascosto la scheda audio riceve silenzio");

        OfflineRender::Job job;
        job.endBeat = 4.0;
        job.outputs = { { folder.getChildFile ("Annullato.wav"), -1 } };
        OfflineRender::Progress progress;
        progress.cancelled.store (true);
        const auto result = OfflineRender::render (engine, job, progress);
        check (result.failed() && ! job.outputs[0].file.existsAsFile(), "Annulla: niente file a metà");
    }

    folder.deleteRecursively();
}
