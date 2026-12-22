// Test del motore audio: lo facciamo suonare senza scheda audio e controlliamo il suono.

#include <juce_events/juce_events.h>
#include "../src/AudioEngine.h"
#include "../src/ProjectFile.h"
#include "TestCheck.h"

namespace
{
    constexpr double sampleRate = 48000.0;
    constexpr int blockSize = 512;

    // Fa suonare il motore per numSamples e restituisce il canale sinistro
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

    bool isSilent (const std::vector<float>& samples, size_t from, size_t to)
    {
        for (auto i = from; i < to && i < samples.size(); ++i)
            if (! juce::exactlyEqual (samples[i], 0.0f))
                return false;

        return true;
    }

    bool isSilentAtEnd (const std::vector<float>& samples)
    {
        return isSilent (samples, samples.size() - (size_t) blockSize, samples.size());
    }

    // Primo campione non muto a partire da 'from', oppure -1
    long firstSound (const std::vector<float>& samples, size_t from)
    {
        for (auto i = from; i < samples.size(); ++i)
            if (! juce::exactlyEqual (samples[i], 0.0f))
                return (long) i;

        return -1;
    }

    // Una traccia con un solo clip che contiene queste note
    void setNotes (AudioEngine::Track& track, NoteList notes, double clipLength = 16.0)
    {
        Clip clip;
        clip.id = newClipId();
        clip.length = clipLength;
        clip.notes = std::move (notes);
        track.midi.setClips ({ clip });
    }

    juce::RangedAudioParameter* volumeOf (AudioEngine::Track& track)
    {
        return track.synth.parameters.getParameter ("volume");
    }

    juce::MidiMessage now (juce::MidiMessage message)
    {
        message.setTimeStamp (juce::Time::getMillisecondCounterHiRes() * 0.001);
        return message;
    }

    void testSilenceWhenStopped()
    {
        AudioEngine engine;
        engine.prepareToPlay (blockSize, sampleRate);

        const auto output = render (engine, (int) sampleRate);
        check (isSilent (output, 0, output.size()), "motore fermo e senza note: silenzio");
    }

    void testMetronomeTiming()
    {
        AudioEngine engine;
        check (! engine.metronome.isEnabled(), "all'avvio il metronomo è spento");
        engine.metronome.setEnabled (true); // acceso a mano
        engine.prepareToPlay (blockSize, sampleRate);
        engine.transport.setBpm (120.0); // un battito ogni 24000 campioni
        engine.transport.play();

        const auto output = render (engine, 30000);

        // La sinusoide del click parte da zero: il primo campione udibile è quello dopo il battito
        check (std::abs (firstSound (output, 0) - 1) <= 1, "il primo click parte subito");
        check (isSilent (output, 2000, 24000), "tra un click e l'altro c'e' silenzio");
        check (std::abs (firstSound (output, 2000) - 24001) <= 1, "il secondo click parte al campione 24000");
    }

    void testTrackNoteStopsAtStop()
    {
        AudioEngine engine;
        engine.prepareToPlay (blockSize, sampleRate);
        engine.metronome.setEnabled (false);
        setNotes (engine.getTrack (0), { { 60, 0.0, 4.0, 100 } });
        engine.transport.play();

        check (! isSilentAtEnd (render (engine, 12000)), "la nota della traccia suona");

        engine.transport.stop();
        check (isSilentAtEnd (render (engine, (int) sampleRate)), "a Stop la nota della traccia si spegne");
    }

    void testKeyboardNote()
    {
        AudioEngine engine;
        engine.prepareToPlay (blockSize, sampleRate);
        engine.metronome.setEnabled (false);

        engine.addMidiMessage (now (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 100)));
        check (! isSilentAtEnd (render (engine, 4800)), "una nota della tastiera suona anche a motore fermo");

        engine.addMidiMessage (now (juce::MidiMessage::noteOff (1, 64)));
        check (isSilentAtEnd (render (engine, (int) sampleRate)), "rilasciato il tasto, la nota si spegne");
    }

    void testProjectRoundTrip()
    {
        AudioEngine engine;

        ProjectData project;
        project.bpm = 90.0;
        project.loopEnabled = false;
        project.loopLengthBeats = 8.0;
        project.metronomeEnabled = true; // salvato acceso: aprendo il brano resta spento lo stesso
        project.selectedTrack = 1;
        project.armedTrack = 0;

        for (const auto* name : { "Basso", "Accordi" })
        {
            TrackData track;
            track.name = name;
            Clip clip;
            clip.start = 4.0;
            clip.notes = { { 60, 0.0, 1.0, 100 }, { 67, 2.0, 0.5, 80 } };
            track.clips.push_back (clip);
            project.tracks.push_back (std::move (track));
        }

        engine.applyProject (std::move (project));

        const auto captured = engine.captureProject();
        check (juce::exactlyEqual (captured.bpm, 90.0) && ! captured.loopEnabled
                 && juce::exactlyEqual (captured.loopLengthBeats, 8.0) && ! captured.metronomeEnabled,
               "il motore riprende BPM e loop del brano; il metronomo resta spento (si accende a mano)");
        check (captured.tracks.size() == 2 && captured.tracks[1].name == "Accordi" && captured.selectedTrack == 1
                 && captured.armedTrack == 0,
               "il motore riprende le tracce, quella scelta e quella armata");
        check (captured.tracks[1].clips.size() == 1 && juce::exactlyEqual (captured.tracks[1].clips[0].start, 4.0)
                 && captured.tracks[1].clips[0].notes.size() == 2,
               "il motore riprende i clip e le loro note");

        volumeOf (engine.getTrack (1))->setValueNotifyingHost (0.1f);
        auto withSynth = engine.captureProject();

        engine.applyProject (ProjectData {});
        check (engine.getNumTracks() == 1, "un brano nuovo ha una traccia");
        auto* volume = volumeOf (engine.getTrack (0));
        check (juce::exactlyEqual (volume->getValue(), volume->getDefaultValue()),
               "un brano nuovo ha il synth ai valori iniziali");

        engine.applyProject (std::move (withSynth));
        check (std::abs (volumeOf (engine.getTrack (1))->getValue() - 0.1f) < 0.001f
                 && ! juce::exactlyEqual (volumeOf (engine.getTrack (0))->getValue(), 0.1f),
               "ogni traccia ritrova i parametri del suo synth");
    }

    // Il pannello del synth si apre e si chiude a ogni cambio di traccia. JUCE vuole che chi lo chiude
    // avvisi il synth: senza avviso il synth non crea un pannello nuovo (e Sol DAW si chiudeva).
    void testSynthPanelReopens()
    {
        SolSynthProcessor synth;

        std::unique_ptr<juce::AudioProcessorEditor> panel (synth.createEditorAndMakeActive());
        panel->processor.editorBeingDeleted (panel.get());
        panel.reset();

        panel.reset (synth.createEditorAndMakeActive());
        check (panel != nullptr, "il pannello del synth si riapre dopo averlo chiuso avvisando il synth");

        if (panel != nullptr)
            panel->processor.editorBeingDeleted (panel.get());
    }

    void testTracks()
    {
        AudioEngine engine;
        engine.prepareToPlay (blockSize, sampleRate);
        engine.metronome.setEnabled (false);

        auto& first = engine.getTrack (0);
        auto& second = engine.addTrack();
        check (engine.getNumTracks() == 2 && first.midi.name != second.midi.name && first.midi.colour != second.midi.colour,
               "una traccia nuova ha nome e colore suoi");

        // La seconda traccia ha il volume a zero: si sente solo la prima
        volumeOf (second)->setValueNotifyingHost (0.0f);
        render (engine, blockSize * 8); // il volume del synth cambia dolcemente

        check (engine.getArmedTrackId() == first.midi.getId(), "in un brano nuovo la prima traccia e' armata");

        // Armata la seconda (muta) ma scelta la prima: la tastiera segue l'armata, non la scelta
        engine.armTrack (second.midi.getId());
        engine.selectTrack (first.midi.getId());
        engine.addMidiMessage (now (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 100)));
        check (isSilentAtEnd (render (engine, 4800)), "la tastiera suona la traccia armata (qui muta), non quella scelta");
        engine.addMidiMessage (now (juce::MidiMessage::noteOff (1, 64)));
        render (engine, (int) sampleRate);

        engine.armTrack (-1);
        engine.addMidiMessage (now (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 100)));
        check (isSilentAtEnd (render (engine, 4800)), "senza tracce armate la tastiera non suona");
        engine.addMidiMessage (now (juce::MidiMessage::noteOff (1, 64)));
        check (! engine.startRecording (false) && ! engine.transport.isPlaying(),
               "senza tracce armate Rec non parte");

        engine.armTrack (first.midi.getId());
        engine.addMidiMessage (now (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 100)));
        check (! isSilentAtEnd (render (engine, 4800)), "armando un'altra traccia la tastiera suona quella");

        // Cambio di traccia armata con il tasto ancora premuto: la traccia di prima rilascia la nota
        engine.armTrack (second.midi.getId());
        check (isSilentAtEnd (render (engine, (int) sampleRate)), "cambiando traccia armata con un tasto premuto non resta niente appeso");

        // Le note di prova del piano roll suonano con la traccia indicata, armata o no
        engine.previewNote (first.midi.getId(), 67, true);
        check (! isSilentAtEnd (render (engine, 4800)), "le note di prova suonano con il synth della traccia del clip");
        engine.previewNote (first.midi.getId(), 67, false);
        render (engine, (int) sampleRate);

        // Due tracce suonano insieme; togliendone una mentre suona, il suo suono sparisce
        volumeOf (second)->setValueNotifyingHost (volumeOf (second)->getDefaultValue());
        setNotes (first, { { 60, 0.0, 16.0, 100 } });
        setNotes (second, { { 72, 0.0, 16.0, 100 } });
        engine.transport.play();
        check (! isSilentAtEnd (render (engine, 4800)), "due tracce suonano insieme");

        const auto secondId = second.midi.getId();
        engine.removeTrack (secondId);
        check (engine.getNumTracks() == 1 && engine.findTrack (secondId) == nullptr && engine.getSelectedTrackId() == first.midi.getId(),
               "togliendo la traccia scelta si passa a quella rimasta");
        check (engine.getArmedTrackId() == -1, "togliendo la traccia armata non resta armato niente");
        render (engine, blockSize * 4);

        engine.removeTrack (first.midi.getId());
        check (engine.getNumTracks() == 1, "l'ultima traccia non si puo' togliere");
        engine.transport.stop();
        check (isSilentAtEnd (render (engine, (int) sampleRate)), "dopo lo Stop silenzio anche con una traccia tolta");
    }
}

// Una traccia MIDI nuova senza strumento: tace anche con le note; scegliendo lo strumento suona; nel brano resta così
static void testTrackWithoutInstrument()
    {
        AudioEngine engine;
        engine.prepareToPlay (blockSize, sampleRate);
        engine.metronome.setEnabled (false);
        auto& track = engine.addTrack (false);
        check (track.hasInstrument(), "una traccia fatta dal motore (un brano, un import) ha subito il suo strumento");

        track.instrumentChosen.store (false);
        Clip clip;
        clip.start = 0.0;
        clip.length = clip.loopLength = 4.0;
        clip.notes = { { 60, 0.0, 3.0, 110 } };
        track.midi.setClips ({ clip });
        engine.transport.play();
        const auto silent = render (engine, (int) sampleRate / 2);
        check (! track.hasInstrument() && isSilent (silent, 0, silent.size()), "senza strumento la traccia tace, anche con le note");

        // Senza strumento la traccia è segnata come Sol Synth, ma non "lo suona": scegliere Sol Synth deve accenderlo
        check (track.getInstrumentKind() == AudioEngine::InstrumentKind::synth && ! track.plays (AudioEngine::InstrumentKind::synth),
               "senza strumento non suona Sol Synth: sceglierlo come primo strumento lo accende (prima non succedeva niente)");

        engine.setInstrument (track.midi.getId(), AudioEngine::InstrumentKind::synth);
        engine.transport.play (0.0);
        const auto played = render (engine, (int) sampleRate / 2);
        check (track.plays (AudioEngine::InstrumentKind::synth) && ! isSilent (played, 0, played.size()), "scelto Sol Synth, suona");

        // Nel brano: una traccia senza strumento resta senza; i brani di prima (senza la scritta) hanno lo strumento
        track.instrumentChosen.store (false);
        auto captured = engine.captureProject();
        const auto xml = ProjectFile::toXml (captured);
        auto read = ProjectFile::fromXml (*xml);
        check (! captured.tracks.empty() && ! captured.tracks.back().instrumentChosen && read.has_value() && ! read->tracks.back().instrumentChosen
                   && read->tracks.front().instrumentChosen,
               "nel brano la traccia senza strumento resta senza");

        for (auto* element : xml->getChildWithTagNameIterator ("Track"))
            if (auto* instrument = element->getChildByName ("Instrument"))
                instrument->removeAttribute ("chosen");

        const auto old = ProjectFile::fromXml (*xml);
        check (old.has_value() && old->tracks.back().instrumentChosen, "un brano di prima: le tracce hanno il loro strumento");
    }

void runAudioEngineTests()
{
    std::cout << "Motore audio\n";

    // Sol Synth 1 usa un timer: serve il gestore dei messaggi, anche senza finestra
    juce::ScopedJuceInitialiser_GUI juceInitialiser;

    testSilenceWhenStopped();
    testMetronomeTiming();
    testTrackNoteStopsAtStop();
    testKeyboardNote();
    testTracks();
    testSynthPanelReopens();
    testProjectRoundTrip();
    testTrackWithoutInstrument();
}
