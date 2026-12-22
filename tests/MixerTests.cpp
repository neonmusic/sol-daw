// Test del mixer: volume, pan, muto, meter di un canale; muto, solo e Master nel motore;
// il mixer nel file del progetto (versione 3) e i file della versione 2.

#include "../src/AudioEngine.h"
#include "../src/MixerChannel.h"
#include "../src/ProjectFile.h"
#include "TestCheck.h"

namespace
{
    constexpr double sampleRate = 48000.0;
    constexpr int blockSize = 512;

    // Un blocco lungo (più dei 20 ms dei cambi di volume) pieno di 0,5 passato nel canale
    juce::AudioBuffer<float> processHalf (MixerChannel& channel, bool silenced = false)
    {
        juce::AudioBuffer<float> buffer (2, 4096);

        for (int pass = 0; pass < 2; ++pass) // il secondo passaggio è a volume già fermo
        {
            for (int c = 0; c < 2; ++c)
                juce::FloatVectorOperations::fill (buffer.getWritePointer (c), 0.5f, buffer.getNumSamples());

            channel.process (buffer, buffer.getNumSamples(), silenced);
        }

        return buffer;
    }

    bool near (float a, float b, float tolerance = 1.0e-4f)
    {
        return std::abs (a - b) < tolerance;
    }

    bool isSilentAtEnd (AudioEngine& engine, int numSamples)
    {
        juce::AudioBuffer<float> buffer (2, blockSize);

        for (int done = 0; done < numSamples; done += blockSize)
            engine.getNextAudioBlock (juce::AudioSourceChannelInfo (buffer));

        return juce::exactlyEqual (buffer.getMagnitude (0, blockSize), 0.0f);
    }

    void setNote (AudioEngine::Track& track)
    {
        Clip clip;
        clip.id = newClipId();
        clip.length = 16.0;
        clip.loopLength = 16.0;
        clip.notes = { { 60, 0.0, 16.0, 100 } };
        track.midi.setClips ({ clip });
    }
}

void runMixerTests()
{
    std::cout << "Mixer: un canale\n";
    {
        check (juce::exactlyEqual (MixerChannel::gainForDb (MixerChannel::minimumDb), 0.0f)
                 && juce::exactlyEqual (MixerChannel::gainForDb (0.0f), 1.0f)
                 && near (MixerChannel::gainForDb (6.0f), 1.9953f),
               "da dB a volume: -60 = silenzio, 0 dB = uguale, +6 dB = quasi il doppio");

        MixerChannel channel;
        channel.prepare (sampleRate);
        auto buffer = processHalf (channel);
        check (juce::exactlyEqual (buffer.getSample (0, 100), 0.5f) && juce::exactlyEqual (buffer.getSample (1, 4000), 0.5f),
               "a 0 dB e al centro il suono resta identico");
        check (near (channel.getLevel (0), 0.5f) && near (channel.getLevel (1), 0.5f), "il meter segna il livello del suono");

        channel.setVolumeDb (-6.0f);
        buffer = processHalf (channel);
        check (near (buffer.getSample (0, 4000), 0.5f * 0.50119f) && near (buffer.getSample (1, 4000), 0.5f * 0.50119f),
               "a -6 dB il suono è circa a metà");

        channel.setVolumeDb (0.0f);
        channel.setPan (1.0f);
        buffer = processHalf (channel);
        check (near (buffer.getSample (0, 4000), 0.0f) && near (buffer.getSample (1, 4000), 0.5f),
               "pan tutto a destra: tace il lato sinistro, il destro resta com'è");

        channel.setPan (-0.5f);
        buffer = processHalf (channel);
        check (near (buffer.getSample (0, 4000), 0.5f) && near (buffer.getSample (1, 4000), 0.25f),
               "pan a metà verso sinistra: il destro scende a metà");

        channel.setPan (0.0f);
        buffer = processHalf (channel, true);
        check (juce::exactlyEqual (buffer.getMagnitude (0, 4096), 0.0f), "un canale da far tacere arriva a silenzio");
        check (channel.getLevel (0) < 0.5f, "senza suono il meter scende");
        check (near (channel.getPeak(), 0.5f), "il picco invece resta al punto più alto");

        channel.resetPeak();
        processHalf (channel, true);
        check (channel.getPeak() < 0.001f, "azzerato, il picco riparte da quello che esce adesso");

        channel.setVolumeDb (-100.0f);
        check (juce::exactlyEqual (channel.getVolumeDb(), MixerChannel::minimumDb), "il volume resta tra -60 e +6 dB");
    }

    std::cout << "Mixer: muto, solo e Master nel motore\n";
    {
        AudioEngine engine;
        engine.prepareToPlay (blockSize, sampleRate);
        engine.metronome.setEnabled (false);
        engine.addTrack();
        setNote (engine.getTrack (1)); // suona solo la seconda traccia
        engine.transport.play();

        check (! isSilentAtEnd (engine, 9600), "la traccia con la nota suona");

        engine.getTrack (1).channel.setMuted (true);
        check (isSilentAtEnd (engine, 9600), "in muto la traccia tace");

        engine.getTrack (1).channel.setMuted (false);
        engine.getTrack (0).channel.setSoloed (true);
        check (isSilentAtEnd (engine, 9600), "con un'altra traccia in solo, la traccia tace");

        engine.getTrack (1).channel.setSoloed (true);
        check (! isSilentAtEnd (engine, 9600), "con la traccia in solo anche lei, si sente");

        engine.getTrack (0).channel.setSoloed (false);
        engine.getTrack (1).channel.setSoloed (false);
        engine.master.setVolumeDb (MixerChannel::minimumDb);
        check (isSilentAtEnd (engine, 9600), "Master a -inf: silenzio");
        check (engine.getTrack (1).channel.getLevel (0) > 0.0f, "il meter della traccia segna anche con il Master abbassato");

        engine.metronome.setEnabled (true);
        engine.transport.stop();
        engine.transport.play();
        juce::AudioBuffer<float> buffer (2, blockSize);
        engine.getNextAudioBlock (juce::AudioSourceChannelInfo (buffer));
        check (buffer.getMagnitude (0, blockSize) > 0.0f, "il metronomo non passa dal Master: si sente lo stesso");
    }

    std::cout << "Mixer: nel file del progetto\n";
    {
        AudioEngine engine;
        engine.addTrack();
        engine.getTrack (0).channel.setVolumeDb (-12.5f);
        engine.getTrack (0).channel.setPan (0.25f);
        engine.getTrack (1).channel.setMuted (true);
        engine.getTrack (1).channel.setSoloed (true);
        engine.master.setVolumeDb (-3.0f);

        const auto xml = ProjectFile::toXml (engine.captureProject());
        auto loaded = ProjectFile::fromXml (*xml);

        AudioEngine other;
        check (loaded.has_value() && xml->getIntAttribute ("version") == ProjectFile::currentVersion, "il progetto si salva nella versione attuale");

        if (loaded.has_value())
            other.applyProject (std::move (*loaded));

        check (other.getNumTracks() == 2 && near (other.getTrack (0).channel.getVolumeDb(), -12.5f)
                 && near (other.getTrack (0).channel.getPan(), 0.25f) && ! other.getTrack (0).channel.isMuted()
                 && other.getTrack (1).channel.isMuted() && other.getTrack (1).channel.isSoloed()
                 && near (other.master.getVolumeDb(), -3.0f),
               "volume, pan, muto, solo e Master tornano uguali");

        // Un file della versione 2: niente <Channel> né <Master>
        juce::XmlElement old ("SolDawProject");
        old.setAttribute ("version", 2);
        old.createNewChildElement ("Track")->setAttribute ("name", "Vecchia");
        const auto fromOld = ProjectFile::fromXml (old);

        check (fromOld.has_value() && fromOld->tracks.size() == 1 && juce::exactlyEqual (fromOld->tracks[0].channel.volumeDb, 0.0f)
                 && juce::exactlyEqual (fromOld->tracks[0].channel.pan, 0.0f) && ! fromOld->tracks[0].channel.muted
                 && juce::exactlyEqual (fromOld->masterVolumeDb, 0.0f),
               "un brano della versione 2 si apre a 0 dB, al centro, acceso");
    }
}

void runMixerReturnTests()
{
    std::cout << "Mixer: mandate di un canale\n";
    {
        MixerChannel channel;
        channel.prepare (sampleRate);
        channel.setVolumeDb (-6.0f);

        juce::AudioBuffer<float> returnA (2, 4096), returnB (2, 4096);
        juce::AudioBuffer<float>* returns[] { &returnA, &returnB };

        // Due passaggi: il secondo con il volume delle mandate già fermo
        auto sendOnce = [&] (bool silenced)
        {
            for (int pass = 0; pass < 2; ++pass)
            {
                returnA.clear();
                returnB.clear();
                juce::AudioBuffer<float> source (2, 4096);

                for (int c = 0; c < 2; ++c)
                    juce::FloatVectorOperations::fill (source.getWritePointer (c), 0.5f, 4096);

                channel.addSends (source, 4096, silenced, true, returns, 2);
                channel.process (source, 4096, silenced);
                channel.addSends (source, 4096, silenced, false, returns, 2);
            }
        };

        sendOnce (false);
        check (juce::exactlyEqual (returnA.getMagnitude (0, 4096), 0.0f) && juce::exactlyEqual (returnB.getMagnitude (0, 4096), 0.0f),
               "all'inizio le mandate sono chiuse");

        channel.setSendDb (0, 0.0f);
        sendOnce (false);
        check (near (returnA.getSample (0, 4000), 0.5f * 0.50119f), "una mandata dopo il fader segue il volume del canale");

        channel.setSendPreFader (0, true);
        channel.setSendDb (1, -6.0f);
        sendOnce (false);
        check (near (returnA.getSample (0, 4000), 0.5f) && near (returnB.getSample (1, 4000), 0.5f * 0.50119f * 0.50119f),
               "prima del fader la mandata non sente il volume; ogni mandata va al suo ritorno");

        sendOnce (true);
        check (juce::exactlyEqual (returnA.getMagnitude (0, 4096), 0.0f), "un canale in muto non manda niente, nemmeno prima del fader");
    }

    std::cout << "Mixer: tracce di ritorno nel motore\n";
    {
        AudioEngine engine;
        engine.prepareToPlay (blockSize, sampleRate);
        engine.metronome.setEnabled (false);
        setNote (engine.getTrack (0));
        engine.transport.play();

        check (engine.getNumReturns() == 2, "un brano nuovo ha i ritorni A e B");

        auto& channel = engine.getTrack (0).channel;
        channel.setVolumeDb (MixerChannel::minimumDb);
        check (isSilentAtEnd (engine, 9600), "traccia a -inf, mandate chiuse: silenzio");

        channel.setSendDb (0, 0.0f);
        channel.setSendPreFader (0, true);
        check (! isSilentAtEnd (engine, 9600), "con la mandata prima del fader si sente il ritorno A");
        check (engine.getReturn (0).channel.getLevel (0) > 0.0f && engine.getReturn (1).channel.getLevel (0) < 0.001f,
               "il meter del ritorno A si muove, quello di B no");

        engine.getReturn (0).channel.setMuted (true);
        check (isSilentAtEnd (engine, 9600), "ritorno A in muto: silenzio");

        // Ritorno in solo: si sente solo lui, e le tracce gli mandano ancora il suono
        engine.getReturn (0).channel.setMuted (false);
        channel.setVolumeDb (0.0f);
        channel.setSendPreFader (0, false);
        engine.getReturn (0).channel.setSoloed (true);
        engine.getReturn (0).channel.setVolumeDb (MixerChannel::minimumDb);
        check (isSilentAtEnd (engine, 9600), "con il ritorno A in solo il suono diretto della traccia non arriva al Master");

        engine.getReturn (0).channel.setVolumeDb (0.0f);
        check (! isSilentAtEnd (engine, 9600), "e il ritorno A in solo si sente");

        check (engine.addReturn() && engine.addReturn() && ! engine.addReturn() && engine.getNumReturns() == 4,
               "si arriva a 4 ritorni (A-D), non di più");
        check (juce::exactlyEqual (channel.getSendDb (3), MixerChannel::minimumDb), "verso un ritorno nuovo le mandate sono chiuse");

        engine.removeLastReturn();
        check (engine.getNumReturns() == 3, "si toglie l'ultimo ritorno");
    }

    std::cout << "Mixer: ritorni e mandate nel file\n";
    {
        AudioEngine engine;
        engine.addReturn();
        engine.getReturn (0).name = "Riverbero";
        engine.getReturn (2).channel.setVolumeDb (-9.0f);
        engine.getTrack (0).channel.setSendDb (1, -4.5f);
        engine.getTrack (0).channel.setSendPreFader (2, true);

        auto loaded = ProjectFile::fromXml (*ProjectFile::toXml (engine.captureProject()));
        AudioEngine other;

        if (loaded.has_value())
            other.applyProject (std::move (*loaded));

        check (other.getNumReturns() == 3 && other.getReturn (0).name == "Riverbero"
                 && near (other.getReturn (2).channel.getVolumeDb(), -9.0f)
                 && near (other.getTrack (0).channel.getSendDb (1), -4.5f) && other.getTrack (0).channel.isSendPreFader (2)
                 && ! other.getTrack (0).channel.isSendPreFader (1),
               "ritorni (nome, volume) e mandate (livello, prima o dopo il fader) tornano uguali");

        juce::XmlElement withoutReturns ("SolDawProject");
        withoutReturns.setAttribute ("version", 3);
        withoutReturns.createNewChildElement ("Track");
        const auto fromOld = ProjectFile::fromXml (withoutReturns);
        check (fromOld.has_value() && fromOld->returns.size() == 2, "un brano salvato prima dei ritorni si apre con A e B");
    }
}
