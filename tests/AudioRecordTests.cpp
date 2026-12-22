// Test della registrazione audio: quello che entra dagli ingressi della traccia armata finisce in un file WAV
// a 24 bit, e il clip cade dove l'hai suonato (tolto il ritardo della scheda); con il loop il clip è l'ultimo
// giro; il conteggio non si registra; armare con clic e Ctrl+clic; il livello e l'ascolto dell'ingresso.

#include "../src/AudioEngine.h"
#include "../src/ProjectFile.h"
#include "TestCheck.h"

namespace
{
    constexpr double rate = 48000.0;
    constexpr int blockSize = 512;
    constexpr int latency = 300;

    // Un blocco con gli ingressi della scheda nei primi canali (come li passa la scheda), poi il suono che esce.
    // Gli ingressi: un valore fisso per ognuno (ingresso n vale 0,1 × (n+1)).
    std::vector<float> play (AudioEngine& engine, int numSamples, int numInputs)
    {
        juce::AudioBuffer<float> buffer (std::max (2, numInputs), blockSize);
        std::vector<float> output;

        for (int done = 0; done < numSamples; done += blockSize)
        {
            for (int input = 0; input < numInputs; ++input)
                juce::FloatVectorOperations::fill (buffer.getWritePointer (input), 0.1f * (float) (input + 1), blockSize);

            engine.renderBlock (juce::AudioSourceChannelInfo (buffer), {}, true);
            output.insert (output.end(), buffer.getReadPointer (0), buffer.getReadPointer (0) + blockSize);
        }

        return output;
    }

    std::unique_ptr<juce::AudioFormatReader> read (const juce::File& file)
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        return std::unique_ptr<juce::AudioFormatReader> (formats.createReaderFor (file));
    }

    void prepare (AudioEngine& engine, int numInputs)
    {
        engine.prepareToPlay (blockSize, rate);
        engine.metronome.setEnabled (false);
        engine.transport.setBpm (120.0); // un battito = 24000 campioni
        engine.transport.setLoop (false, 16.0);
        engine.setInputLatency (latency);
        juce::BigInteger inputs;
        inputs.setRange (0, numInputs, true);
        engine.setActiveInputs (inputs);
    }

    std::vector<AudioEngine::RecordedAudio> stopAndCollect (AudioEngine& engine)
    {
        engine.stopRecording();
        engine.transport.stop();
        return engine.collectRecordedAudio();
    }
}

void runAudioRecordTests()
{
    const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("SolDawTestRegistrazione");
    folder.deleteRecursively();

    std::cout << "Registrazione audio: armare\n";
    {
        AudioEngine engine;
        const auto midiId = engine.getTrack (0).midi.getId();
        const auto audioA = engine.addTrack (true).midi.getId();
        const auto audioB = engine.addTrack (true).midi.getId();

        engine.clickArm (audioA, false);
        engine.clickArm (audioB, true);
        check (engine.isArmed (audioA) && engine.isArmed (audioB) && ! engine.isArmed (midiId), "con Ctrl+clic due tracce audio sono armate insieme");

        engine.clickArm (midiId, false);
        check (engine.isArmed (midiId) && ! engine.isArmed (audioA) && ! engine.isArmed (audioB), "un clic semplice arma solo quella traccia");

        engine.clickArm (audioA, true);
        check (engine.isArmed (midiId) && engine.isArmed (audioA) && engine.getArmedTrackId() == midiId,
               "la tastiera MIDI e un ingresso audio registrano insieme");

        engine.clickArm (audioA, true);
        engine.clickArm (midiId, false);
        check (! engine.anyArmed(), "un clic sull'unica traccia armata la disarma");
    }

    std::cout << "Registrazione audio: un ingresso stereo, a tempo\n";
    {
        AudioEngine engine;
        prepare (engine, 2);
        auto& track = engine.addTrack (true);
        track.midi.name = "Drum machine";
        const auto trackId = track.midi.getId();
        engine.clickArm (trackId, false);

        play (engine, blockSize * 4, 2);
        check (track.inputLevel.load() > 0.15f, "armata, il livello mostra quello che entra (ancora prima di registrare)");
        check (std::abs (track.inputLevels[0].load() - 0.1f) < 0.01f && std::abs (track.inputLevels[1].load() - 0.2f) < 0.01f,
               "il Mixer ha il livello di ogni lato: a sinistra l'ingresso 1, a destra il 2");
        check (std::abs (track.inputPeak.load() - 0.2f) < 1.0e-4f, "il picco tiene il punto più alto");

        track.inputPeak.store (0.0f);
        play (engine, blockSize, 2);
        check (std::abs (track.inputPeak.load() - 0.2f) < 1.0e-4f, "azzerato, il picco riparte da quello che entra adesso");

        check (engine.startRecording (false, folder), "Rec parte con una traccia audio armata");
        play (engine, 48000 * 2, 2); // 2 secondi = 4 battiti
        check (engine.getTake (trackId) != nullptr && engine.getTake (trackId)->getNumPeaks() > 100, "mentre registri c'è la forma d'onda dal vivo");

        const auto recorded = stopAndCollect (engine);
        check (recorded.size() == 1 && recorded[0].trackId == trackId && recorded[0].file.getFileName() == "Drum machine rec.wav",
               "fermando, la registrazione è un file con il nome della traccia");

        if (recorded.size() == 1)
        {
            const auto& clip = recorded[0].clip;
            check (std::abs (clip.start) < 1.0e-9 && std::abs (clip.offset - latency / 24000.0) < 1.0e-9
                       && std::abs (clip.length - (2.0 * 48000.0 - latency) / 24000.0) < 0.03,
                   "il clip parte dal battito 1 e salta il ritardo della scheda");

            auto reader = read (recorded[0].file);
            juce::AudioBuffer<float> audio (2, 100);

            if (reader != nullptr)
                reader->read (&audio, 0, 100, 1000, true, true);

            check (reader != nullptr && reader->numChannels == 2 && reader->bitsPerSample == 24 && juce::exactlyEqual (reader->sampleRate, rate)
                       && std::abs (audio.getSample (0, 50) - 0.1f) < 0.001f && std::abs (audio.getSample (1, 50) - 0.2f) < 0.001f,
                   "WAV 24 bit stereo: a sinistra l'ingresso 1, a destra il 2");
        }

        engine.clickArm (trackId, false);
        play (engine, blockSize * 40, 2);
        check (track.inputLevel.load() < 0.01f, "disarmata e senza ascolto, il livello torna a zero");
    }

    std::cout << "Registrazione audio: un ingresso mono, con il conteggio\n";
    {
        AudioEngine engine;
        prepare (engine, 4);
        auto& track = engine.addTrack (true);
        track.inputLeft.store (2);
        track.inputRight.store (-1);
        engine.clickArm (track.midi.getId(), false);

        engine.startRecording (true, folder);
        play (engine, 48000 * 4 + 48000, 4); // 4 secondi di conteggio (2 battute) e 1 secondo di musica
        const auto recorded = stopAndCollect (engine);
        auto reader = recorded.size() == 1 ? read (recorded[0].file) : nullptr;
        juce::AudioBuffer<float> audio (1, 10);

        if (reader != nullptr)
            reader->read (&audio, 0, 10, 100, true, false);

        check (reader != nullptr && reader->numChannels == 1 && std::abs ((double) reader->lengthInSamples - 48000.0) < blockSize
                   && std::abs (audio.getSample (0, 5) - 0.3f) < 0.001f,
               "file mono dall'ingresso 3; il conteggio non si registra");
        check (recorded.size() == 1 && std::abs (recorded[0].clip.start) < 1.0e-9, "il clip parte dal battito 1, dopo il conteggio");
    }

    std::cout << "Registrazione audio: con il loop\n";
    {
        AudioEngine engine;
        prepare (engine, 2);
        engine.transport.setLoop (true, 8.0); // 2 battute = 4 secondi
        auto& track = engine.addTrack (true);
        engine.clickArm (track.midi.getId(), false);

        engine.startRecording (false, folder);
        play (engine, 48000 * 5, 2); // un giro e un secondo
        const auto recorded = stopAndCollect (engine);
        check (recorded.size() == 1 && std::abs (recorded[0].clip.start) < 1.0e-9
                   && std::abs (recorded[0].clip.offset - (4.0 * 48000.0 + latency) / 24000.0) < 0.03
                   && std::abs (recorded[0].clip.length - (48000.0 - latency) / 24000.0) < 0.03,
               "il clip è l'ultimo giro (il primo resta nel file)");

        const auto& takes = recorded.empty() ? AudioTake::Result {}.takes : recorded[0].clip.takes;
        check (takes.size() == 2 && recorded[0].clip.take == 1
                   && std::abs (takes[0].first - latency / 24000.0) < 1.0e-6 && std::abs (takes[0].second - 8.0) < 0.03,
               "i due giri sono due take: il primo intero, il secondo scelto");
    }

    std::cout << "Registrazione audio: le take\n";
    {
        Clip clip;
        clip.audioFile = folder.getChildFile ("prova.wav");
        clip.start = 16.0;
        clip.loopLength = 40.0;
        clip.takes = { { 0.0, 8.0 }, { 8.0, 8.0 }, { 16.0, 3.0 } };
        clip.take = 2;
        clip.offset = 16.0;
        clip.length = 3.0;

        clip.chooseTake (0);
        check (clip.take == 0 && juce::exactlyEqual (clip.offset, 0.0) && juce::exactlyEqual (clip.length, 8.0) && juce::exactlyEqual (clip.start, 16.0),
               "scegliere una take: suona quel giro, nello stesso posto, lungo quanto il giro");

        clip.offset += 2.0; // accorciato da sinistra di due battiti
        clip.start += 2.0;
        clip.length -= 2.0;
        clip.chooseTake (1);
        check (juce::exactlyEqual (clip.offset, 10.0) && juce::exactlyEqual (clip.length, 6.0) && juce::exactlyEqual (clip.start, 18.0),
               "un clip accorciato resta accorciato anche con l'altra take");

        ProjectData project;
        auto& track = project.tracks.emplace_back();
        track.audio = true;
        track.clips.push_back (clip);
        const auto read = ProjectFile::fromXml (*ProjectFile::toXml (project));
        const auto* readClip = read.has_value() && ! read->tracks.empty() && ! read->tracks[0].clips.empty() ? &read->tracks[0].clips[0] : nullptr;
        check (readClip != nullptr && readClip->takes.size() == 3 && readClip->take == 1 && std::abs (readClip->takes[2].length - 3.0) < 1.0e-6,
               "il brano ricorda le take e quale suona");

        clip.takes.clear();
        clip.chooseTake (0);
        check (juce::exactlyEqual (clip.offset, 10.0) && ! clip.hasTakes(), "\"Tieni solo questa take\": il clip torna normale");
    }

    std::cout << "Accordatore: l'ingresso della traccia\n";
    {
        AudioEngine engine;
        prepare (engine, 2);
        auto& track = engine.addTrack (true);
        check (engine.readTuner (100).empty(), "spento, l'accordatore non sente niente");

        engine.setTuner (track.midi.getId(), false);
        play (engine, blockSize * 4, 2);
        const auto heard = engine.readTuner (1000);
        check (heard.size() == 1000 && std::abs (heard.back() - 0.15f) < 1.0e-6f,
               "acceso, sente l'ingresso della traccia (in mono) anche se non è armata");

        track.monitoring.store (true);
        engine.setTuner (track.midi.getId(), true);
        const auto quiet = play (engine, blockSize * 20, 2);
        check (std::abs (quiet.back()) < 1.0e-4f && engine.readTuner (10).size() == 10, "\"Silenzio mentre accordi\": l'ascolto tace, l'accordatore sente");

        engine.setTuner (-1, false);
        const auto loud = play (engine, blockSize * 20, 2);
        check (loud.back() > 0.05f, "chiuso l'accordatore, l'ascolto torna");
    }

    std::cout << "Registrazione audio: ascolto e brano\n";
    {
        AudioEngine engine;
        prepare (engine, 2);
        auto& track = engine.addTrack (true);
        track.monitoring.store (true);
        const auto output = play (engine, blockSize * 20, 2);
        check (output.back() > 0.05f, "in ascolto, l'ingresso esce dal canale della traccia anche da fermo");

        track.inputLeft.store (2);
        track.inputRight.store (-1);
        const auto xml = ProjectFile::toXml (engine.captureProject());
        const auto* element = xml->getChildByName ("Track") != nullptr ? xml->getChildByAttribute ("kind", "audio") : nullptr;
        check (element != nullptr && element->getStringAttribute ("input") == "3", "nel brano la traccia ricorda il suo ingresso");

        auto project = ProjectFile::fromXml (*xml);
        check (project.has_value() && project->tracks.size() == 2 && project->tracks[1].inputLeft == 2 && project->tracks[1].inputRight == -1,
               "e lo rilegge");
    }

    folder.deleteRecursively();
}
