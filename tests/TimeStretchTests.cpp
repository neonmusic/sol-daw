// Test del time-stretching: un suono intonato stirato più lento o più veloce dura quanto deve, resta alla sua
// altezza e al suo volume (Melodico); una batteria stirata ha i colpi ai posti nuovi, netti (Ritmo); un clip che
// segue il tempo suona la versione stirata quando il brano cambia BPM; nel brano si salvano tempo del file e modo.

#include "../src/AudioClips.h"
#include "../src/AudioToMidi.h"
#include "../src/ClipEditing.h"
#include "../src/ProjectFile.h"
#include "../src/TimeStretch.h"
#include "TestCheck.h"

namespace
{
    constexpr double rate = 48000.0;

    juce::AudioBuffer<float> tone (double hz, double seconds)
    {
        juce::AudioBuffer<float> audio (2, (int) (seconds * rate));

        for (int i = 0; i < audio.getNumSamples(); ++i)
            for (int c = 0; c < 2; ++c)
                audio.setSample (c, i, (float) (0.4 * std::sin (juce::MathConstants<double>::twoPi * hz * i / rate)
                                                + 0.2 * std::sin (juce::MathConstants<double>::twoPi * 2.0 * hz * i / rate)));

        return audio;
    }

    // Un colpo ogni mezzo secondo: rumore che si spegne in fretta
    juce::AudioBuffer<float> hits (double seconds)
    {
        juce::AudioBuffer<float> audio (2, (int) (seconds * rate));
        audio.clear();
        juce::Random random (3);

        for (double at = 0.1; at < seconds - 0.2; at += 0.5)
            for (int i = 0; i < (int) (0.08 * rate); ++i)
                for (int c = 0; c < 2; ++c)
                    audio.setSample (c, (int) (at * rate) + i, (float) ((random.nextFloat() * 2.0 - 1.0) * 0.8 * std::exp (-i / (0.01 * rate))));

        return audio;
    }

    double rms (const juce::AudioBuffer<float>& audio, int from, int length)
    {
        return audio.getRMSLevel (0, from, length);
    }

    std::vector<float> mono (const juce::AudioBuffer<float>& audio, int from, int length)
    {
        return std::vector<float> (audio.getReadPointer (0, from), audio.getReadPointer (0, from) + length);
    }

    // Dove parte ogni colpo: il primo campione forte dopo un tratto quieto
    std::vector<double> hitTimes (const juce::AudioBuffer<float>& audio)
    {
        std::vector<double> times;
        auto quiet = audio.getNumSamples(); // prima dell'inizio è come silenzio

        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            if (std::abs (audio.getSample (0, i)) > 0.3f)
            {
                if (quiet > (int) (0.1 * rate))
                    times.push_back (i / rate);

                quiet = 0;
            }
            else
            {
                ++quiet;
            }
        }

        return times;
    }
}

void runTimeStretchTests()
{
    std::cout << "Time-stretching: melodico\n";
    {
        const auto input = tone (220.0, 2.0);

        for (const auto speed : { 0.8, 1.25 })
        {
            const auto output = TimeStretch::melodic (input, rate, speed);
            const auto expected = (int) std::llround (input.getNumSamples() / speed);
            const auto middle = output.getNumSamples() / 2;
            const auto pitch = AudioToMidi::pitchNow (mono (output, middle, (int) (0.25 * rate)), rate);
            const auto level = rms (output, middle, (int) (0.25 * rate)) / rms (input, input.getNumSamples() / 2, (int) (0.25 * rate));

            check (output.getNumSamples() == expected && output.getNumChannels() == 2,
                   "a velocità " + juce::String (speed) + " dura quanto deve (" + juce::String (output.getNumSamples() / rate, 3) + " s)");
            check (pitch.has_value() && std::abs (*pitch - 57.0) < 0.05,
                   "e resta un La a 220 Hz (" + (pitch.has_value() ? juce::String (*pitch, 3) : juce::String ("niente")) + ")");
            check (level > 0.85 && level < 1.15, "e allo stesso volume (" + juce::String (level, 2) + ")");
        }
    }

    std::cout << "Time-stretching: ritmo\n";
    {
        const auto input = hits (4.0);
        const auto original = hitTimes (input);

        for (const auto speed : { 0.8, 1.25 })
        {
            const auto output = TimeStretch::rhythm (input, rate, speed);
            const auto times = hitTimes (output);
            auto onTime = times.size() == original.size();

            for (size_t i = 0; onTime && i < times.size(); ++i)
                onTime = std::abs (times[i] - original[i] / speed) < 0.004;

            check (output.getNumSamples() == (int) std::llround (input.getNumSamples() / speed) && onTime,
                   "a velocità " + juce::String (speed) + " ogni colpo cade al suo posto nuovo (" + juce::String ((int) times.size())
                       + " colpi su " + juce::String ((int) original.size()) + ")");

            const auto inputPeak = input.getMagnitude (0, (int) (original[1] * rate), (int) (0.02 * rate));
            const auto outputPeak = output.getMagnitude (0, (int) (original[1] / speed * rate), (int) (0.02 * rate));
            check (std::abs (outputPeak - inputPeak) < 1.0e-4f, "e l'attacco del colpo è forte come prima (copiato com'è)");
        }
    }

    std::cout << "Time-stretching: un clip che segue il tempo\n";
    {
        AudioEngine engine;
        engine.prepareToPlay (512, rate);
        engine.transport.setBpm (120.0);
        auto& track = engine.addTrack (true);
        const auto sound = AudioSample::fromBuffer (juce::File ("/prova/la.wav"), tone (220.0, 2.0), rate);
        auto clip = AudioClips::makeClip (sound, 0.0, 120.0);
        clip.stretchMode = (int) TimeStretch::Mode::melodic;
        track.midi.setClips ({ clip });
        check (juce::exactlyEqual (clip.fileBpm, 120.0) && clip.followTempo && TimeStretch::played (clip) == sound,
               "un clip nuovo ha il tempo del brano: suona il file com'è");

        TimeStretch::Worker worker;
        engine.transport.setBpm (100.0);
        worker.finishNow (engine);
        const auto played = TimeStretch::played (track.midi.getClips().front());
        check (played != sound && played != nullptr && std::abs (played->lengthInSeconds() - 2.4) < 0.001,
               "a 100 BPM suona la versione stirata: 2 secondi diventano 2,4");

        auto fixed = clip;
        fixed.followTempo = false;
        check (TimeStretch::played (fixed) == sound, "un clip che non segue il tempo resta com'è");

        engine.transport.setBpm (120.0);
        worker.update (engine);
        check (TimeStretch::played (track.midi.getClips().front()) == sound, "tornati a 120 BPM, di nuovo il file com'è");

        // Il tempo del file sbagliato si corregge: stesso suono, misurato in battiti al tempo giusto
        auto wrong = clip;
        wrong.offset = 1.0;
        wrong.length = 2.0;
        wrong.fadeIn = 0.5;
        const auto corrected = ClipEditing::withFileBpm (wrong, 96.0);
        check (juce::exactlyEqual (corrected.fileBpm, 96.0) && std::abs (corrected.loopLength - 3.2) < 1.0e-9 && std::abs (corrected.offset - 0.8) < 1.0e-9
                   && std::abs (corrected.length - 1.6) < 1.0e-9 && std::abs (corrected.fadeIn - 0.4) < 1.0e-9,
               "correggendo il tempo del file, giro, inizio, lunghezza e dissolvenze si misurano al tempo nuovo");

        // Un loop dalla Libreria: il suo tempo, aggiustato ai battiti interi
        check (std::abs (AudioClips::loopTempo (60.0 / 124.0 * 16.0, 123.6, 120.0) - 124.0) < 1.0e-9,
               "un loop di 4 battute a 124 BPM stimato 123,6: 124 esatti");
        check (std::abs (AudioClips::loopTempo (60.0 / 140.0 * 16.0, 70.0, 128.0) - 140.0) < 1.0e-9, "stimato la metà: si prende il doppio, più vicino al brano");
        check (juce::exactlyEqual (AudioClips::loopTempo (4.0, std::nullopt, 120.0), 120.0)
                   && juce::exactlyEqual (AudioClips::loopTempo (4.0, 60.0 * 1.0, 180.0), 180.0),
               "senza un tempo chiaro, o troppo lontano dal brano, il loop suona com'è");

        // Il tempo scritto nel nome del file, e quello di un pezzo lontano dal brano
        check (AudioClips::tempoFromName ("Mic Geronimo - Things Change Acapella (90 bpm)") == 90.0
                   && AudioClips::tempoFromName ("loop_124BPM") == 124.0 && ! AudioClips::tempoFromName ("Voce rec").has_value(),
               "il tempo scritto nel nome del file si legge");
        check (std::abs (AudioClips::fileTempo (200.0, 83.0, 120.0) - 166.0) < 1.0e-9,
               "un pezzo a 166 stimato la metà: 166 (il più vicino al brano), anche se il brano è a 120");

        ProjectData project;
        auto& data = project.tracks.emplace_back();
        data.audio = true;
        data.clips.push_back (fixed);
        data.clips.back().audioFile = juce::File ("/prova/la.wav");
        data.clips.back().fileBpm = 124.0;
        data.clips.back().stretchMode = 1;
        const auto read = ProjectFile::fromXml (*ProjectFile::toXml (project));
        const auto* readClip = read.has_value() && ! read->tracks.empty() && ! read->tracks[0].clips.empty() ? &read->tracks[0].clips[0] : nullptr;
        check (readClip != nullptr && juce::exactlyEqual (readClip->fileBpm, 124.0) && ! readClip->followTempo && readClip->stretchMode == 1,
               "il brano ricorda il tempo del file, se segue il tempo e il modo");
    }
    std::cout << "Time-stretching: lungo la curva del tempo\n";
    {
        const TempoMap ramp ({ { 0.0, 120.0, false }, { 8.0, 180.0, true } });
        const TempoMap jump ({ { 0.0, 120.0, false }, { 8.0, 140.0, false } });
        check (ramp.changesBetween (0.0, 4.0) && ! ramp.changesBetween (10.0, 20.0)
                   && ! jump.changesBetween (0.0, 4.0) && jump.changesBetween (4.0, 12.0) && ! jump.changesBetween (8.0, 12.0),
               "si sa dove il tempo cambia: dentro una rampa o su un salto, non dopo l'ultimo punto");

        // Un loop di 4 battiti (un colpo ogni battito, 0,2 dopo) in un clip di 8, sotto una rampa da 120 a 180
        Clip clip;
        clip.start = 0.0;
        clip.length = 8.0;
        clip.loopLength = 4.0;
        clip.fileBpm = 120.0;
        const auto drums = hits (2.0);
        const auto output = TimeStretch::alongCurve (drums, rate, TimeStretch::Mode::rhythm, clip, ramp);
        const auto times = hitTimes (output);
        auto worst = 0.0;

        for (size_t i = 0; i < times.size(); ++i)
            worst = std::max (worst, std::abs (times[i] - ramp.secondsAt (0.2 + (double) i)));

        check (output.getNumSamples() == (int) std::ceil (ramp.secondsBetween (0.0, 8.0) * rate) && times.size() == 8 && worst < 0.004,
               "batteria: tutti gli 8 colpi cadono sul loro battito mentre il tempo sale (" + juce::String ((int) times.size())
                   + " colpi, il più lontano a " + juce::String (worst * 1000.0, 1) + " ms)");

        const auto melody = TimeStretch::alongCurve (tone (220.0, 2.0), rate, TimeStretch::Mode::melodic, clip, ramp);
        auto holes = 0;

        for (int from = 0; from + (int) (0.1 * rate) <= melody.getNumSamples(); from += (int) (0.1 * rate))
            if (rms (melody, from, (int) (0.1 * rate)) < 0.15)
                ++holes;

        const auto early = AudioToMidi::pitchNow (mono (melody, (int) (0.3 * rate), (int) (0.25 * rate)), rate);
        const auto late = AudioToMidi::pitchNow (mono (melody, melody.getNumSamples() - (int) (0.5 * rate), (int) (0.25 * rate)), rate);
        check (holes == 0 && early.has_value() && late.has_value() && std::abs (*early - 57.0) < 0.05 && std::abs (*late - 57.0) < 0.05,
               "melodia: accelera senza buchi e resta un La dall'inizio alla fine");

        // Nel brano: il clip sopra la rampa suona la versione lungo la curva, i colpi sui battiti
        AudioEngine engine;
        engine.prepareToPlay (512, rate);
        engine.transport.setTempoMap (ramp);
        engine.metronome.setEnabled (false);
        auto& track = engine.addTrack (true);
        auto loop = AudioClips::makeClip (AudioSample::fromBuffer (juce::File ("/prova/colpi.wav"), drums, rate), 0.0, 120.0);
        loop.length = 8.0;
        loop.stretchMode = (int) TimeStretch::Mode::rhythm;
        track.midi.setClips ({ loop });
        TimeStretch::Worker worker;
        worker.finishNow (engine);
        const auto& placed = track.midi.getClips().front();
        check (TimeStretch::curveVersion (placed) != nullptr && ! TimeStretch::isWaiting (placed),
               "il clip sopra la rampa ha la sua versione lungo la curva");

        auto fixed = placed;
        fixed.followTempo = false;
        check (TimeStretch::curveVersion (fixed) == nullptr, "un clip che non segue il tempo resta in secondi");

        engine.transport.play();
        juce::AudioBuffer<float> block (2, 512), heard (2, (int) (ramp.secondsAt (8.0) * rate));
        heard.clear();

        for (int done = 0; done + 512 <= heard.getNumSamples(); done += 512)
        {
            block.clear();
            engine.getNextAudioBlock (juce::AudioSourceChannelInfo (block));
            heard.copyFrom (0, done, block, 0, 0, 512);
        }

        const auto heardTimes = hitTimes (heard);
        auto heardWorst = 0.0;

        for (size_t i = 0; i < heardTimes.size(); ++i)
            heardWorst = std::max (heardWorst, std::abs (heardTimes[i] - ramp.secondsAt (0.2 + (double) i)));

        check (heardTimes.size() == 8 && heardWorst < 0.004,
               "suonando, i colpi del loop restano sui battiti per tutta la rampa (" + juce::String (heardWorst * 1000.0, 1) + " ms)");
    }
}
