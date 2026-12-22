// Test di "Converti in MIDI": un loop di batteria fatto qui (cassa, rullante, charleston a 100 BPM) diventa
// le note giuste dei pad, al posto giusto; il consiglio (batteria o suono intonato) e il tempo del file;
// il clip parte all'inizio della battuta in cui si lascia il file. La melodia: un giro di basso con le note
// ripetute e un lead legato diventano le loro note. L'armonia: Am F C G diventano quattro accordi vicini.

#include "../src/AudioToMidi.h"
#include "TestCheck.h"

namespace
{
    constexpr double rate = 44100.0;

    void addKick (juce::AudioBuffer<float>& audio, int at)
    {
        for (int i = 0; i < (int) (0.25 * rate) && at + i < audio.getNumSamples(); ++i)
        {
            const auto t = i / rate;
            const auto value = 0.9f * (float) (std::sin (juce::MathConstants<double>::twoPi * (50.0 + 60.0 * std::exp (-t * 30.0)) * t) * std::exp (-t * 12.0));
            audio.addSample (0, at + i, value);
            audio.addSample (1, at + i, value);
        }
    }

    void addSnare (juce::AudioBuffer<float>& audio, int at, juce::Random& random)
    {
        for (int i = 0; i < (int) (0.2 * rate) && at + i < audio.getNumSamples(); ++i)
        {
            const auto t = i / rate;
            const auto value = (float) (0.4 * std::sin (juce::MathConstants<double>::twoPi * 190.0 * t) * std::exp (-t * 25.0)
                                        + 0.5 * (random.nextFloat() * 2.0 - 1.0) * std::exp (-t * 18.0));
            audio.addSample (0, at + i, value);
            audio.addSample (1, at + i, value);
        }
    }

    void addHat (juce::AudioBuffer<float>& audio, int at, juce::Random& random, double decay)
    {
        auto previous = 0.0f;

        for (int i = 0; i < (int) (decay * 6.0 * rate) && at + i < audio.getNumSamples(); ++i)
        {
            const auto noise = random.nextFloat() * 2.0f - 1.0f;
            const auto value = 0.35f * (noise - previous) * (float) std::exp (-(i / rate) / decay); // solo gli acuti
            previous = noise;
            audio.addSample (0, at + i, value);
            audio.addSample (1, at + i, value);
        }
    }

    // Quattro battute a 100 BPM: cassa su 1 e 3, rullante su 2 e 4, charleston chiuso in levare
    AudioSample drumLoop()
    {
        AudioSample sample;
        sample.sampleRate = rate;
        const auto beat = 60.0 / 100.0 * rate;
        sample.audio.setSize (2, (int) (16 * beat));
        sample.audio.clear();
        juce::Random random (5);

        for (int b = 0; b < 16; ++b)
        {
            const auto at = (int) (b * beat);

            if (b % 2 == 0)
                addKick (sample.audio, at);
            else
                addSnare (sample.audio, at, random);

            addHat (sample.audio, (int) ((b + 0.5) * beat), random, 0.02);
        }

        return sample;
    }

    // Un rullante synthwave: rumore brillante con un corpo e una lunga coda di riverbero che copre il charleston
    void addBrightSnare (juce::AudioBuffer<float>& audio, int at, juce::Random& random)
    {
        auto previous = 0.0f;

        for (int i = 0; i < (int) (0.6 * rate) && at + i < audio.getNumSamples(); ++i)
        {
            const auto t = i / rate;
            const auto noise = random.nextFloat() * 2.0f - 1.0f;
            const auto bright = noise - 0.5f * previous; // più acuti
            previous = noise;
            const auto value = (float) (0.35 * std::sin (juce::MathConstants<double>::twoPi * 180.0 * t) * std::exp (-t * 30.0)
                                        + 0.45 * bright * std::exp (-t * 20.0)
                                        + 0.12 * bright * std::exp (-t * 5.0)); // la coda del riverbero
            audio.addSample (0, at + i, value);
            audio.addSample (1, at + i, value);
        }
    }

    // Come drumLoop, ma synthwave: rullante brillante con il riverbero, charleston più piano e su tutti gli ottavi
    AudioSample synthwaveLoop()
    {
        AudioSample sample;
        sample.sampleRate = rate;
        const auto beat = 60.0 / 110.0 * rate;
        sample.audio.setSize (2, (int) (16 * beat));
        sample.audio.clear();
        juce::Random random (9);

        for (int b = 0; b < 16; ++b)
        {
            const auto at = (int) (b * beat);

            if (b % 2 == 0)
                addKick (sample.audio, at);
            else
                addBrightSnare (sample.audio, at, random);

            addHat (sample.audio, (int) ((b + 0.5) * beat), random, 0.015);
        }

        return sample;
    }

    AudioSample chords()
    {
        AudioSample sample;
        sample.sampleRate = rate;
        sample.audio.setSize (2, (int) (8.0 * rate));

        for (int i = 0; i < sample.audio.getNumSamples(); ++i)
        {
            auto value = 0.0;

            for (auto midi : { 57, 60, 64 })
                value += 0.15 * std::sin (juce::MathConstants<double>::twoPi * 440.0 * std::pow (2.0, (midi - 69) / 12.0) * i / rate);

            sample.audio.setSample (0, i, (float) value);
            sample.audio.setSample (1, i, (float) value);
        }

        return sample;
    }

    // Una voce sola: ogni nota (altezza, inizio e durata in battiti) come un'onda a dente di sega con l'attacco
    // e il rilascio, a tempo bpm. Con legato le note si toccano e cambia solo l'altezza (un synth lead).
    struct Played { int pitch; double start, length; };

    AudioSample voice (const std::vector<Played>& notes, double bpm, double beats, bool legato)
    {
        AudioSample sample;
        sample.sampleRate = rate;
        const auto beat = 60.0 / bpm * rate;
        sample.audio.setSize (2, (int) (beats * beat));
        sample.audio.clear();
        auto phase = 0.0;

        for (const auto& note : notes)
        {
            const auto from = (int) (note.start * beat), to = std::min (sample.audio.getNumSamples(), (int) ((note.start + note.length) * beat));
            const auto hz = 440.0 * std::pow (2.0, (note.pitch - 69) / 12.0);

            if (! legato)
                phase = 0.0;

            for (int i = from; i < to; ++i)
            {
                const auto t = (i - from) / rate, left = (to - i) / rate;
                const auto envelope = legato ? 1.0 : std::min ({ 1.0, t / 0.005, left / 0.01 }) * (0.7 + 0.3 * std::exp (-t * 20.0));
                phase = std::fmod (phase + hz / rate, 1.0);
                const auto value = (float) (0.4 * envelope * (2.0 * phase - 1.0));
                sample.audio.setSample (0, i, value);
                sample.audio.setSample (1, i, value);
            }
        }

        return sample;
    }

    juce::String heard (const NoteList& notes)
    {
        juce::StringArray names;

        for (const auto& note : notes)
            names.add (juce::String (note.pitch) + "@" + juce::String (note.start, 2));

        return names.joinIntoString (" ");
    }

    int count (const NoteList& notes, int pitch)
    {
        return (int) std::count_if (notes.begin(), notes.end(), [pitch] (const MidiNote& note) { return note.pitch == pitch; });
    }
}

void runAudioToMidiTests()
{
    std::cout << "Converti in MIDI: il consiglio\n";
    {
        const auto loop = drumLoop();
        const auto drumGuess = AudioToMidi::guess (loop);
        check (drumGuess.suggested == AudioToMidi::Kind::drums, "un loop di batteria: consiglia Batteria (rumore " + juce::String (drumGuess.noisiness, 2) + ", periodo " + juce::String (drumGuess.periodic, 2) + ")");
        const auto swGuess = AudioToMidi::guess (synthwaveLoop());
        check (swGuess.suggested == AudioToMidi::Kind::drums, "anche quello synthwave (rumore " + juce::String (swGuess.noisiness, 2) + ", periodo " + juce::String (swGuess.periodic, 2) + ")");
        check (drumGuess.bpm.has_value() && std::abs (*drumGuess.bpm - 100.0) < 2.0, "e capisce che è a 100 BPM");

        const auto synth = AudioToMidi::guess (chords());
        check (synth.suggested == AudioToMidi::Kind::harmony && synth.noisiness < drumGuess.noisiness,
               "degli accordi di synth: consiglia Armonia");

        const std::vector<Played> line { { 33, 0.0, 0.9 }, { 36, 1.0, 0.9 }, { 40, 2.0, 0.9 }, { 43, 3.0, 0.9 } };
        const auto bassGuess = AudioToMidi::guess (voice (line, 110.0, 4.0, false));
        check (bassGuess.suggested == AudioToMidi::Kind::melody,
               "un basso a una voce: consiglia Melodia (rumore " + juce::String (bassGuess.noisiness, 2) + ", periodo " + juce::String (bassGuess.periodic, 2) + ", consiglio " + juce::String ((int) bassGuess.suggested) + ")");
    }

    std::cout << "Converti in MIDI: la batteria\n";
    {
        const auto result = AudioToMidi::drums (drumLoop(), 100.0);
        const auto kicks = count (result.notes, AudioToMidi::kickNote);
        const auto snares = count (result.notes, AudioToMidi::snareNote);
        const auto hats = count (result.notes, AudioToMidi::closedHatNote);
        check (kicks == 8, "le 8 casse, sul pad della cassa (trovate: " + juce::String (kicks) + ")");
        check (snares == 8, "gli 8 rullanti, sul pad del rullante (trovati: " + juce::String (snares) + ")");
        check (hats == 16, "i 16 charleston, sul charleston chiuso (trovati: " + juce::String (hats) + ")");

        auto onTime = true;

        for (const auto& note : result.notes)
        {
            const auto expected = note.pitch == AudioToMidi::closedHatNote ? std::floor (note.start) + 0.5 : std::round (note.start);
            onTime = onTime && std::abs (note.start - expected) < 0.03;
        }

        check (onTime, "ogni colpo cade al suo posto (entro tre centesimi di battito)");
        check (juce::exactlyEqual (result.lengthBeats, 16.0), "quattro battute, come il loop");

        // Letto a 120 invece che a 100: il ritmo si allunga, come deve
        const auto faster = AudioToMidi::drums (drumLoop(), 120.0);
        const auto span = [] (const NoteList& notes) { return notes.back().start - notes.front().start; };
        check (! faster.notes.empty() && std::abs (span (faster.notes) - span (result.notes) * 1.2) < 0.05,
               "il tempo con cui si legge il file cambia dove cadono le note");
        check (std::abs (result.shiftBeats) < 0.02, "un loop che parte sul battito non si sposta");

        // Il caso di Francesco: synthwave, rullante brillante con il riverbero sopra i charleston
        const auto synthwave = AudioToMidi::drums (synthwaveLoop(), 110.0);
        const auto swKicks = count (synthwave.notes, AudioToMidi::kickNote);
        const auto swSnares = count (synthwave.notes, AudioToMidi::snareNote);
        const auto swHats = count (synthwave.notes, AudioToMidi::closedHatNote) + count (synthwave.notes, AudioToMidi::openHatNote);
        check (swKicks == 8 && swSnares == 8 && swHats == 16,
               "synthwave: rullanti e charleston non si confondono (casse " + juce::String (swKicks) + ", rullanti "
                   + juce::String (swSnares) + ", charleston " + juce::String (swHats) + ")");

        // Un loop che parte dopo un pezzetto di silenzio: le casse tornano sui battiti
        auto late = drumLoop();
        juce::AudioBuffer<float> shifted (2, late.audio.getNumSamples() + (int) (0.2 * rate));
        shifted.clear();

        for (int channel = 0; channel < 2; ++channel)
            shifted.copyFrom (channel, (int) (0.2 * rate), late.audio, channel, 0, late.audio.getNumSamples());

        late.audio = shifted;
        const auto aligned = AudioToMidi::drums (late, 100.0);
        auto kicksOnBeats = ! aligned.notes.empty();

        for (const auto& note : aligned.notes)
            if (note.pitch == AudioToMidi::kickNote)
                kicksOnBeats = kicksOnBeats && std::abs (note.start - std::round (note.start)) < 0.03;

        check (kicksOnBeats && std::abs (aligned.shiftBeats - 0.2 * 100.0 / 60.0) < 0.03,
               "un loop che parte in ritardo si rimette con le casse sui battiti");

        const auto clip = AudioToMidi::clipOf (result, "Loop", 5.5, true);
        check (juce::exactlyEqual (clip.start, 4.0) && juce::exactlyEqual (clip.length, 16.0) && clip.showInTracker && clip.name == "Loop",
               "il clip parte all'inizio della battuta in cui lo lasci, e si apre nel Tracker");
    }

    std::cout << "Trasforma in MIDI: una traccia audio\n";
    {
        // Un clip registrato è già a tempo: i colpi in ritardo restano dove sono
        auto late = drumLoop();
        juce::AudioBuffer<float> shifted (2, late.audio.getNumSamples() + (int) (0.2 * rate));
        shifted.clear();

        for (int channel = 0; channel < 2; ++channel)
            shifted.copyFrom (channel, (int) (0.2 * rate), late.audio, channel, 0, late.audio.getNumSamples());

        late.audio = shifted;
        const auto asPlayed = AudioToMidi::drums (late, 100.0, false);
        auto kicksLate = ! asPlayed.notes.empty();

        for (const auto& note : asPlayed.notes)
            if (note.pitch == AudioToMidi::kickNote)
                kicksLate = kicksLate && std::abs (note.start - std::round (note.start) - 0.2 * 100.0 / 60.0) < 0.03;

        check (kicksLate && juce::exactlyEqual (asPlayed.shiftBeats, 0.0), "senza allineare, i colpi restano dove li hai suonati");

        // Un clip audio dalla battuta 3 che fa sentire il loop dal battito 4 (e poi da capo): sopra, le note di quello
        Clip audioClip;
        audioClip.name = "Drum machine rec";
        audioClip.audioFile = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("loop.wav");
        audioClip.audio = std::make_shared<AudioSample> (drumLoop());
        audioClip.start = 8.0;
        audioClip.offset = 4.0;
        audioClip.length = audioClip.loopLength = 16.0;

        const auto bpm = AudioToMidi::bpmOf (audioClip);
        check (std::abs (bpm - 100.0) < 0.01, "il tempo del file viene dal clip (16 battiti in 9,6 secondi: 100 BPM)");

        const auto over = AudioToMidi::clipOver (AudioToMidi::drums (*audioClip.audio, bpm, false), audioClip, true);
        auto kicksOnEven = true;

        for (const auto& note : over.notes)
            if (note.pitch == AudioToMidi::kickNote)
                kicksOnEven = kicksOnEven && std::abs (note.start / 2.0 - std::round (note.start / 2.0)) < 0.02;

        check (juce::exactlyEqual (over.start, 8.0) && juce::exactlyEqual (over.length, 16.0) && over.name == "Drum machine rec" && over.showInTracker,
               "il clip di note sta sopra il clip audio, lungo uguale");
        check (count (over.notes, AudioToMidi::kickNote) == 8 && kicksOnEven && count (over.notes, AudioToMidi::snareNote) == 8,
               "le note sono quelle che il clip fa sentire, dal battito 4 e poi da capo");

        audioClip.length = 40.0; // il clip allungato ripete il file
        const auto repeated = AudioToMidi::clipOver (AudioToMidi::drums (*audioClip.audio, bpm, false), audioClip, true);
        check (count (repeated.notes, AudioToMidi::kickNote) == 20, "un clip allungato ripete le note a ogni giro del file");
    }

    std::cout << "Accordatore: l'altezza di adesso\n";
    {
        const auto tone = [] (double hz, double sampleRate)
        {
            std::vector<float> samples ((size_t) (0.25 * sampleRate));

            for (size_t i = 0; i < samples.size(); ++i)
                samples[i] = (float) (0.3 * std::sin (juce::MathConstants<double>::twoPi * hz * (double) i / sampleRate)
                                      + 0.15 * std::sin (juce::MathConstants<double>::twoPi * 2.0 * hz * (double) i / sampleRate));

            return samples;
        };

        auto accurate = true;
        juce::String heard;

        for (const auto& [hz, midi] : { std::pair { 41.2034, 28.0 }, std::pair { 82.4069, 40.0 }, std::pair { 110.0, 45.0 },
                                       std::pair { 196.0, 55.0 }, std::pair { 329.628, 64.0 }, std::pair { 880.0, 81.0 } })
        {
            for (const auto sampleRate : { 44100.0, 48000.0 })
            {
                const auto pitch = AudioToMidi::pitchNow (tone (hz, sampleRate), sampleRate);
                accurate = accurate && pitch.has_value() && std::abs (*pitch - midi) < 0.02; // 2 cent
                heard << (pitch.has_value() ? juce::String (*pitch, 3) : juce::String ("-")) << " ";
            }
        }

        check (accurate, "dal Mi basso del basso al La acuto, entro 2 cent (" + heard.trim() + ")");

        const auto sharp = AudioToMidi::pitchNow (tone (110.0 * std::pow (2.0, 0.2 / 12.0), 48000.0), 48000.0);
        check (sharp.has_value() && std::abs ((*sharp - 45.0) * 100.0 - 20.0) < 2.0, "un La crescente di 20 cent si vede");

        check (! AudioToMidi::pitchNow (std::vector<float> (12000, 0.0f), 48000.0).has_value(), "nel silenzio nessuna nota");
    }

    std::cout << "Converti in MIDI: la melodia\n";
    {
        // Un giro di basso a 110: A1 ripetuto (le note ripetute!), poi C2, E2, G2; due battute
        std::vector<Played> bass;

        for (int bar = 0; bar < 2; ++bar)
            for (auto [step, pitch] : std::vector<std::pair<int, int>> { { 0, 33 }, { 1, 33 }, { 2, 33 }, { 3, 33 }, { 4, 36 }, { 5, 36 }, { 6, 40 }, { 7, 43 } })
                bass.push_back ({ pitch, bar * 4 + step * 0.5, 0.4 });

        const auto line = AudioToMidi::melody (voice (bass, 110.0, 8.0, false), 110.0);
        auto same = line.notes.size() == bass.size();

        for (size_t n = 0; same && n < bass.size(); ++n)
            same = line.notes[n].pitch == bass[n].pitch && std::abs (line.notes[n].start - bass[n].start) < 0.06
                   && std::abs (line.notes[n].length - bass[n].length) < 0.15;

        check (same, "un giro di basso: le 16 note, alla loro altezza e al loro posto, anche quelle ripetute ("
                         + juce::String ((int) line.notes.size()) + ": " + heard (line.notes) + ")");
        check (juce::exactlyEqual (line.lengthBeats, 8.0), "due battute, come il giro");

        // Un synth lead legato: E4 G4 A4 C5, le note si toccano e cambia solo l'altezza
        const std::vector<Played> lead { { 64, 0.0, 1.0 }, { 67, 1.0, 1.0 }, { 69, 2.0, 1.0 }, { 72, 3.0, 1.0 } };
        const auto legato = AudioToMidi::melody (voice (lead, 120.0, 4.0, true), 120.0);
        auto sameLead = legato.notes.size() == lead.size();

        for (size_t n = 0; sameLead && n < lead.size(); ++n)
            sameLead = legato.notes[n].pitch == lead[n].pitch && std::abs (legato.notes[n].start - lead[n].start) < 0.1;

        check (sameLead, "un lead legato: una nota nuova a ogni cambio di altezza (" + heard (legato.notes) + ")");

        AudioSample silence;
        silence.sampleRate = rate;
        silence.audio.setSize (2, (int) (2.0 * rate));
        silence.audio.clear();
        check (AudioToMidi::melody (silence, 120.0).notes.empty(), "nel silenzio nessuna nota");

        const auto lineClip = AudioToMidi::clipOf (line, "Basso", 9.0, false);
        check (juce::exactlyEqual (lineClip.start, 8.0) && ! lineClip.showInTracker, "la melodia si apre nel piano roll");
    }

    std::cout << "Converti in MIDI: l'armonia\n";
    {
        // Am F C G a 120, una battuta ciascuno, suonati da tre denti di sega insieme (con le loro armoniche)
        const std::vector<std::vector<int>> progression { { 57, 60, 64 }, { 53, 57, 60 }, { 48, 52, 55 }, { 55, 59, 62 } };
        std::vector<Played> played;

        for (size_t bar = 0; bar < progression.size(); ++bar)
            for (auto pitch : progression[bar])
                played.push_back ({ pitch, bar * 4.0, 4.0 });

        auto pad = voice ({}, 120.0, 16.0, true);

        for (const auto& note : played)
        {
            const auto single = voice ({ note }, 120.0, 16.0, true);

            for (int channel = 0; channel < 2; ++channel)
                pad.audio.addFrom (channel, 0, single.audio, channel, 0, pad.audio.getNumSamples(), 0.6f);
        }

        const auto chords = AudioToMidi::harmony (pad, 120.0);
        auto right = chords.notes.size() == 12;

        for (size_t n = 0; right && n < chords.notes.size(); ++n)
        {
            const auto bar = (size_t) (n / 3);
            const auto& wanted = progression[bar];
            right = std::any_of (wanted.begin(), wanted.end(), [&] (int pitch) { return pitch % 12 == chords.notes[n].pitch % 12; })
                    && juce::exactlyEqual (chords.notes[n].start, bar * 4.0) && juce::exactlyEqual (chords.notes[n].length, 4.0);
        }

        check (right, "Am F C G: quattro accordi di tre note, una battuta ciascuno (" + heard (chords.notes) + ")");

        auto close = true;

        for (size_t n = 3; right && n < chords.notes.size(); ++n)
            close = close && std::abs (chords.notes[n].pitch - chords.notes[n - 3].pitch) <= 5;

        check (right && close && chords.notes[1].pitch >= 55 && chords.notes[1].pitch <= 65,
               "le note stanno vicine al Do centrale e si muovono poco da un accordo all'altro");
        check (AudioToMidi::harmony (voice ({}, 120.0, 4.0, true), 120.0).notes.empty(), "nel silenzio nessun accordo");
    }
}
