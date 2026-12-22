// Test delle tracce gruppo: le tracce di un gruppo suonano nel canale del gruppo (il suo volume, muto e solo valgono
// per tutte), le altre restano dritte nel Master; raggruppando le tracce vanno una dopo l'altra; mettere, togliere,
// sciogliere; l'ultima traccia tolta porta via il gruppo; il brano ricorda gruppi, aperti o chiusi, e mixer.

#include "../src/AudioClips.h"
#include "../src/ProjectFile.h"
#include "TestCheck.h"

namespace
{
    constexpr double rate = 48000.0;
    constexpr int blockSize = 512;

    // Un suono fermo a un valore: così all'uscita si legge quanto ne arriva
    std::shared_ptr<const AudioSample> flat (float value, const juce::String& name)
    {
        juce::AudioBuffer<float> audio (2, (int) rate * 4);

        for (int c = 0; c < 2; ++c)
            juce::FloatVectorOperations::fill (audio.getWritePointer (c), value, audio.getNumSamples());

        return AudioSample::fromBuffer (juce::File ("/prova/" + name + ".wav"), std::move (audio), rate);
    }

    // Il valore che esce, dopo un po' (i volumi scorrono morbidi)
    float output (AudioEngine& engine)
    {
        juce::AudioBuffer<float> buffer (2, blockSize);
        engine.transport.stop();
        engine.transport.play();

        for (int i = 0; i < 40; ++i)
            engine.getNextAudioBlock (juce::AudioSourceChannelInfo (buffer));

        return buffer.getSample (0, blockSize - 1);
    }

    AudioEngine::Track& audioTrack (AudioEngine& engine, float value, const juce::String& name)
    {
        auto& track = engine.addTrack (true);
        track.midi.name = name;
        auto clip = AudioClips::makeClip (flat (value, name), 0.0, 120.0);
        clip.followTempo = false;
        track.midi.setClips ({ clip });
        return track;
    }
}

void runGroupTests()
{
    std::cout << "Tracce gruppo: il suono\n";
    {
        AudioEngine engine;
        engine.prepareToPlay (blockSize, rate);
        engine.metronome.setEnabled (false);
        engine.transport.setBpm (120.0);
        engine.removeTrack (engine.getTrack (0).midi.getId()); // non si toglie: è l'unica
        auto& kick = audioTrack (engine, 0.1f, "Cassa");
        auto& snare = audioTrack (engine, 0.2f, "Rullante");
        auto& bass = audioTrack (engine, 0.4f, "Basso");
        engine.getTrack (0).channel.setMuted (true); // la traccia MIDI vuota di partenza non conta

        check (std::abs (output (engine) - 0.7f) < 0.001f, "senza gruppi tutte le tracce arrivano al Master");

        const auto group = engine.createGroup ({ kick.midi.getId(), snare.midi.getId() }, "Drum");
        check (engine.isGroup (group) && engine.getGroupMembers (group).size() == 2 && engine.getGroup (group).name == "Drum",
               "raggruppando nasce il gruppo con le sue tracce");
        check (std::abs (output (engine) - 0.7f) < 0.001f, "a 0 dB il gruppo lascia il suono com'è");

        engine.getGroup (group).channel.setVolumeDb (-6.0206f);
        check (std::abs (output (engine) - (0.15f + 0.4f)) < 0.002f, "il volume del gruppo vale per cassa e rullante, non per il basso");

        engine.getGroup (group).channel.setVolumeDb (0.0f);
        engine.getGroup (group).channel.setMuted (true);
        check (std::abs (output (engine) - 0.4f) < 0.001f, "con M il gruppo tace tutto");

        engine.getGroup (group).channel.setMuted (false);
        engine.getGroup (group).channel.setSoloed (true);
        check (std::abs (output (engine) - 0.3f) < 0.001f, "con S si sente solo il gruppo");

        engine.getGroup (group).channel.setSoloed (false);
        snare.channel.setSoloed (true);
        check (std::abs (output (engine) - 0.2f) < 0.001f, "una traccia del gruppo in solo passa dal gruppo, da sola");
        snare.channel.setSoloed (false);

        engine.setTrackGroup (bass.midi.getId(), group);
        check (engine.getGroupMembers (group).size() == 3, "mettere nel gruppo");

        engine.setTrackGroup (kick.midi.getId(), -1);
        check (engine.getGroupMembers (group).size() == 2 && kick.group.load() == -1, "togliere dal gruppo");

        engine.dissolveGroup (group);
        check (! engine.isGroup (group) && snare.group.load() == -1 && bass.group.load() == -1, "sciogliendo il gruppo le tracce tornano normali");
    }

    std::cout << "Tracce gruppo: l'ordine e il brano\n";
    {
        AudioEngine engine;
        const auto first = engine.getTrack (0).midi.getId();
        const auto a = engine.addTrack().midi.getId();
        const auto b = engine.addTrack().midi.getId();
        const auto c = engine.addTrack().midi.getId();

        // Raggruppando la prima e la terza, la terza va subito dopo la prima
        const auto group = engine.createGroup ({ first, b }, "Synth");
        check (engine.getTrack (0).midi.getId() == first && engine.getTrack (1).midi.getId() == b && engine.getTrack (2).midi.getId() == a
                   && engine.getTrack (3).midi.getId() == c,
               "le tracce di un gruppo vanno una dopo l'altra, dove sta la prima");

        engine.getGroup (group).open = false;
        engine.getGroup (group).channel.setVolumeDb (-3.0f);
        const auto xml = ProjectFile::toXml (engine.captureProject());
        auto read = ProjectFile::fromXml (*xml);

        AudioEngine loaded;

        if (read.has_value())
            loaded.applyProject (std::move (*read));

        const auto loadedGroup = loaded.getTrack (0).group.load();
        check (loaded.isGroup (loadedGroup) && loaded.getGroup (loadedGroup).name == "Synth" && ! loaded.getGroup (loadedGroup).open
                   && std::abs (loaded.getGroup (loadedGroup).channel.getVolumeDb() + 3.0f) < 0.01f
                   && loaded.getGroupMembers (loadedGroup).size() == 2 && loaded.getTrack (2).group.load() == -1,
               "il brano ricorda i gruppi, se sono chiusi, il loro volume e le loro tracce");

        engine.removeTrack (first);
        engine.removeTrack (b);
        check (! engine.isGroup (group), "tolte tutte le sue tracce, il gruppo se ne va");
    }

    std::cout << "Tracce: spostarle\n";
    {
        AudioEngine engine;
        const auto a = engine.getTrack (0).midi.getId();
        const auto b = engine.addTrack().midi.getId();
        const auto c = engine.addTrack().midi.getId();
        const auto d = engine.addTrack().midi.getId();
        const auto order = [&engine] { std::vector<int> ids; for (int i = 0; i < engine.getNumTracks(); ++i) ids.push_back (engine.getTrack (i).midi.getId()); return ids; };

        engine.moveTrack (d, 0);
        check (order() == std::vector<int> { d, a, b, c }, "l'ultima traccia portata in cima");

        engine.moveTrack (d, 4);
        check (order() == std::vector<int> { a, b, c, d }, "e riportata in fondo");

        const auto group = engine.createGroup ({ b, c }, "Drum");
        engine.moveTrack (a, 2); // fra le due tracce del gruppo
        check (engine.findTrack (a)->group.load() == group && engine.getGroupMembers (group).size() == 3, "messa in mezzo a un gruppo, ci entra");

        engine.moveTrack (b, 4); // in fondo, dopo d
        check (engine.findTrack (b)->group.load() == -1 && engine.getGroupMembers (group).size() == 2, "portata fuori dal suo gruppo, ne esce");
    }

    std::cout << "Righello: ascoltare da un punto\n";
    {
        AudioEngine engine;
        engine.prepareToPlay (512, 48000.0);
        engine.metronome.setEnabled (false);
        engine.transport.setBpm (120.0);
        juce::AudioBuffer<float> buffer (2, 512);

        engine.transport.setCue (16.0);
        engine.getNextAudioBlock (juce::AudioSourceChannelInfo (buffer));
        check (std::abs (engine.transport.getPositionInBeats() - 16.0) < 1.0e-9, "da fermo la posizione va dove hai cliccato");

        engine.transport.play (engine.transport.getCue());

        for (int i = 0; i < 94; ++i)
            engine.getNextAudioBlock (juce::AudioSourceChannelInfo (buffer));

        check (std::abs (engine.transport.getPositionInBeats() - 18.0) < 0.05, "Play parte da lì (un secondo dopo: due battiti più avanti)");

        engine.transport.stop();
        engine.getNextAudioBlock (juce::AudioSourceChannelInfo (buffer));
        check (std::abs (engine.transport.getPositionInBeats() - 16.0) < 1.0e-9, "Stop torna al punto scelto");
    }
}
