// Test delle tracce audio: una traccia audio suona il suo file al battito giusto e alla velocità del file,
// accorciata da sinistra parte più avanti nel file, passa dal mixer come le altre; nel brano si salva il
// file (relativo alla cartella del brano) e salvando i file finiscono nella cartella Audio.

#include "../src/AudioClips.h"
#include "../src/ClipEditing.h"
#include "../src/ProjectFile.h"
#include "TestCheck.h"

namespace
{
    constexpr double rate = 48000.0;
    constexpr int blockSize = 512;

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

    float loudest (const std::vector<float>& samples, size_t from, size_t to)
    {
        auto peak = 0.0f;

        for (auto i = from; i < to && i < samples.size(); ++i)
            peak = std::max (peak, std::abs (samples[i]));

        return peak;
    }

    // Un suono finto: una rampa che sale da 0 a 1 in un secondo (così il valore dice il punto del file)
    std::shared_ptr<const AudioSample> ramp (double sampleRate, const juce::File& file)
    {
        auto sample = std::make_shared<AudioSample>();
        sample->file = file;
        sample->sampleRate = sampleRate;
        sample->audio.setSize (2, (int) sampleRate);

        for (int i = 0; i < (int) sampleRate; ++i)
            for (int channel = 0; channel < 2; ++channel)
                sample->audio.setSample (channel, i, (float) i / (float) sampleRate);

        sample->peaks.assign (AudioSample::numPeaks, { 0.0f, 1.0f });
        return sample;
    }

    juce::File writeWav (const juce::File& folder, const juce::String& name)
    {
        const auto file = folder.getChildFile (name);
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (1).withBitsPerSample (16));
        juce::AudioBuffer<float> audio (1, 4800);

        for (int i = 0; i < audio.getNumSamples(); ++i)
            audio.setSample (0, i, 0.5f * std::sin ((float) i * 0.05f));

        writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
        return file;
    }
}

void runAudioTrackTests()
{
    std::cout << "Tracce audio: la traccia\n";
    {
        AudioEngine engine;
        auto& audio = engine.addTrack (true);
        check (audio.isAudio && audio.midi.name == "Audio 1" && ! engine.getTrack (0).isAudio,
               "una traccia audio nuova si chiama Audio 1; la prima traccia del brano resta MIDI");

        engine.armTrack (audio.midi.getId());
        check (engine.getArmedTrackId() == -1, "la tastiera MIDI non va su una traccia audio");
    }

    std::cout << "Tracce audio: il suono\n";
    {
        AudioEngine engine;
        engine.prepareToPlay (blockSize, rate);
        engine.metronome.setEnabled (false);
        engine.transport.setBpm (120.0); // un battito ogni mezzo secondo
        auto& track = engine.addTrack (true);

        // Un secondo di rampa a 48000 dalla battuta 2 (battito 4): suona da 2 s a 3 s
        const auto clip = AudioClips::makeClip (ramp (rate, juce::File ("/prova/rampa.wav")), 4.0, 120.0);
        check (juce::exactlyEqual (clip.length, 2.0) && juce::exactlyEqual (clip.loopLength, 2.0) && clip.isAudio() && clip.name == "rampa",
               "il clip dura quanto il file al tempo del brano (1 s a 120 = 2 battiti) e ha il nome del file");

        track.midi.setClips ({ clip });
        engine.transport.play();
        const auto output = render (engine, (int) (3.5 * rate));
        const auto at = [&output] (double seconds) { return output[(size_t) (seconds * rate)]; };

        check (loudest (output, 0, (size_t) (2.0 * rate) - 1) < 1.0e-6f, "prima del clip: silenzio");
        check (std::abs (at (2.25) - 0.25f) < 0.01f && std::abs (at (2.75) - 0.75f) < 0.01f,
               "nel clip suona il punto giusto del file (" + juce::String (at (2.25), 3) + ", " + juce::String (at (2.75), 3) + ")");
        check (loudest (output, (size_t) (3.0 * rate) + 2, output.size()) < 1.0e-6f, "dopo il clip: silenzio");

        // Accorciato da sinistra di un battito: parte da 2,5 s con il punto 0,5 s del file
        engine.transport.stop();
        track.midi.setClips ({ ClipEditing::withStart (clip, 5.0) });
        engine.transport.play();
        const auto trimmed = render (engine, (int) (3.5 * rate));
        check (loudest (trimmed, 0, (size_t) (2.5 * rate) - 1) < 1.0e-6f
                   && std::abs (trimmed[(size_t) (2.6 * rate)] - 0.6f) < 0.01f,
               "accorciato da sinistra parte dopo, dal punto giusto del file");

        // Un file a 24000 campioni al secondo suona alla sua velocità, non al doppio
        engine.transport.stop();
        track.midi.setClips ({ AudioClips::makeClip (ramp (24000.0, juce::File ("/prova/lenta.wav")), 0.0, 120.0) });
        engine.transport.play();
        const auto slow = render (engine, (int) (0.6 * rate));
        check (std::abs (slow[(size_t) (0.5 * rate)] - 0.5f) < 0.01f, "un file a un'altra frequenza suona alla sua velocità");

        // Passa dal mixer come le altre tracce
        engine.transport.stop();
        track.channel.setMuted (true);
        engine.transport.play();
        const auto muted = render (engine, (int) (0.6 * rate));
        check (loudest (muted, (size_t) (0.1 * rate), muted.size()) < 1.0e-6f, "con M la traccia audio tace");

        // Un clip allungato oltre il file ricomincia il file (il giro)
        engine.transport.stop();
        track.channel.setMuted (false);
        auto longer = AudioClips::makeClip (ramp (rate, juce::File ("/prova/rampa.wav")), 0.0, 120.0);
        longer.length = 4.0;
        track.midi.setClips ({ longer });
        engine.transport.play();
        const auto looped = render (engine, (int) (2.0 * rate));
        check (std::abs (looped[(size_t) (1.25 * rate)] - 0.25f) < 0.01f, "allungato, il file ricomincia da capo");
    }

    std::cout << "Tracce audio: volume del clip, dissolvenze, tratti\n";
    {
        AudioEngine engine;
        engine.prepareToPlay (blockSize, rate);
        engine.metronome.setEnabled (false);
        engine.transport.setBpm (120.0);
        auto& track = engine.addTrack (true);
        const auto sound = ramp (rate, juce::File ("/prova/rampa.wav"));

        // Volume del clip -6 dB: la rampa a metà
        auto quiet = AudioClips::makeClip (sound, 0.0, 120.0);
        quiet.gainDb = -6.0206f;
        track.midi.setClips ({ quiet });
        engine.transport.play();
        const auto halved = render (engine, (int) (1.0 * rate));
        check (std::abs (halved[(size_t) (0.5 * rate)] - 0.25f) < 0.01f, "il volume del clip a -6 dB dimezza il suono");

        // Dissolvenza in entrata di un battito: parte da zero, a metà della dissolvenza è sin(45 gradi)
        engine.transport.stop();
        auto faded = AudioClips::makeClip (sound, 0.0, 120.0);
        faded.fadeIn = 1.0;
        faded.fadeOut = 0.5;
        track.midi.setClips ({ faded });
        engine.transport.play();
        const auto fadedOut = render (engine, (int) (1.0 * rate));
        check (std::abs (fadedOut[(size_t) (0.25 * rate)] - 0.25f * std::sin (juce::MathConstants<float>::pi / 4.0f)) < 0.01f
                   && std::abs (fadedOut[(size_t) (0.6 * rate)] - 0.6f) < 0.01f,
               "la dissolvenza in entrata sale morbida, poi il suono resta com'è");
        check (std::abs (fadedOut[(size_t) (0.875 * rate)] - 0.875f * std::sin (juce::MathConstants<float>::pi / 4.0f)) < 0.01f,
               "la dissolvenza in uscita scende alla fine del clip");

        const auto region = audioRegionOf ([&] { auto c = faded; c.fadeIn = 3.0; c.fadeOut = 1.0; return c; }());
        check (std::abs (region.fadeIn - 1.5) < 1.0e-9 && std::abs (region.fadeOut - 0.5) < 1.0e-9,
               "dissolvenze più lunghe del clip: se lo dividono");

        // Dividendo, dove si taglia non c'è dissolvenza
        const auto [left, right] = ClipEditing::split (faded, 1.0, 99);
        check (juce::exactlyEqual (left.fadeIn, 1.0) && juce::exactlyEqual (left.fadeOut, 0.0)
                   && juce::exactlyEqual (right.fadeIn, 0.0) && juce::exactlyEqual (right.fadeOut, 0.5),
               "dividendo, ogni pezzo tiene la sua dissolvenza esterna");

        // Silenzio in un tratto: il clip si divide in due e in mezzo non c'è niente
        auto whole = AudioClips::makeClip (sound, 0.0, 120.0);
        whole.id = 7;
        auto removed = ClipEditing::removeRange ({ whole }, 0.5, 1.0);
        std::sort (removed.begin(), removed.end(), [] (const Clip& a, const Clip& b) { return a.start < b.start; });
        check (removed.size() == 2 && removed[0].id == 7 && juce::exactlyEqual (removed[0].length, 0.5)
                   && juce::exactlyEqual (removed[1].start, 1.0) && juce::exactlyEqual (removed[1].offset, 1.0) && removed[1].id != 7,
               "togliendo un tratto in mezzo il clip si divide e resta silenzio");

        const auto fromStart = ClipEditing::removeRange ({ whole }, 0.0, 0.5);
        check (fromStart.size() == 1 && fromStart[0].id == 7 && juce::exactlyEqual (fromStart[0].start, 0.5),
               "togliendo l'inizio il clip resta lui, accorciato");

        const auto piece = ClipEditing::pieceOf (faded, 0.5, 1.5, 42);
        check (piece.id == 42 && juce::exactlyEqual (piece.start, 0.5) && juce::exactlyEqual (piece.length, 1.0)
                   && juce::exactlyEqual (piece.offset, 0.5) && juce::exactlyEqual (piece.fadeIn, 0.0) && juce::exactlyEqual (piece.fadeOut, 0.0),
               "il pezzo di un tratto: dal punto giusto del file, senza dissolvenze");

        // Normalizza: il punto più forte (la fine della rampa, quasi 1) a -0,3 dB; un tratto più basso sale di più
        const auto gain = ClipEditing::normalizedGainDb (whole, 120.0);
        const auto lowGain = ClipEditing::normalizedGainDb (ClipEditing::pieceOf (whole, 0.0, 0.5, 1), 120.0);
        check (gain.has_value() && std::abs (*gain + 0.3f) < 0.01f && lowGain.has_value() && std::abs (*lowGain - (-0.3f + 12.04f)) < 0.05f,
               "normalizza: il punto più forte arriva a -0,3 dB");

        // Al contrario: la rampa scende
        const auto reversed = ClipEditing::reversedAudio (whole, 120.0);
        check (reversed.getNumSamples() == (int) rate && reversed.getSample (0, 0) > 0.99f && reversed.getSample (0, (int) rate - 1) < 0.01f,
               "al contrario la rampa che saliva scende");

        // Spostare un pezzo: sopra l'altro nasce la dissolvenza incrociata, staccandolo se ne va
        auto first = AudioClips::makeClip (sound, 0.0, 120.0);
        first.id = 1;
        auto second = AudioClips::makeClip (sound, 3.0, 120.0);
        second.id = 2;
        const auto findIn = [] (const ClipList& list, int id) { return ClipEditing::find (list, id); };

        const auto crossed = ClipEditing::moveAudioClip ({ first, second }, 2, 1.5);
        check (crossed.size() == 2 && juce::exactlyEqual (findIn (crossed, 2)->start, 1.5)
                   && juce::exactlyEqual (findIn (crossed, 1)->fadeOut, 0.5) && juce::exactlyEqual (findIn (crossed, 2)->fadeIn, 0.5),
               "sovrapposto di mezzo battito: dissolvenza incrociata di mezzo battito");

        const auto apart = ClipEditing::moveAudioClip (crossed, 2, 2.5);
        check (juce::exactlyEqual (findIn (apart, 1)->fadeOut, 0.0) && juce::exactlyEqual (findIn (apart, 2)->fadeIn, 0.0),
               "staccandolo, la dissolvenza incrociata se ne va");

        const auto touching = ClipEditing::moveAudioClip ({ first, second }, 2, 2.0);
        check (touching.size() == 2 && juce::exactlyEqual (findIn (touching, 2)->start, 2.0) && juce::exactlyEqual (findIn (touching, 1)->fadeOut, 0.0),
               "accostato: niente buco e niente dissolvenza");

        const auto covered = ClipEditing::moveAudioClip ({ first, second }, 2, 0.0);
        check (covered.size() == 1 && covered[0].id == 2, "coperto tutto, l'altro pezzo sparisce");

        auto small = ClipEditing::pieceOf (first, 0.0, 0.5, 3);
        auto big = AudioClips::makeClip (sound, 10.0, 120.0);
        big.id = 4;
        const auto inside = ClipEditing::moveAudioClip ({ big, small }, 3, 10.75);
        check (inside.size() == 3 && findIn (inside, 4) != nullptr && juce::exactlyEqual (findIn (inside, 4)->length, 0.75),
               "dentro un altro pezzo: quello si divide intorno");

        // Consolidate: i pezzi messi insieme suonano come prima, nel buco silenzio, con il loro volume
        {
            auto song = AudioClips::makeClip (sound, 0.0, 120.0); // 1 secondo = 2 battiti
            auto [head, tail] = ClipEditing::split (song, 1.0, 50);
            head.id = 51;
            tail.start = 3.0;       // spostato: un battito di buco
            head.gainDb = -6.0206f; // metà volume
            const ClipList pieces { head, tail };
            const auto ids = ClipEditing::toConsolidate (pieces, { 51, 50 });
            const auto joined = ClipEditing::consolidatedAudio (pieces, ids, 120.0, rate);
            const auto at = [&] (double seconds) { return joined.getSample (1, (int) (seconds * rate)); };

            check (joined.getNumSamples() == (int) (2.0 * rate) && joined.getNumChannels() == 2,
                   "consolidate: lungo dal primo inizio all'ultima fine (4 battiti = 2 secondi)");
            check (std::abs (at (0.25) - 0.125f) < 0.01f && std::abs (at (1.75) - 0.75f) < 0.01f,
                   "consolidate: ogni pezzo suona il suo punto del file, con il suo volume");
            check (std::abs (at (0.75)) < 1.0e-6f && std::abs (at (1.25)) < 1.0e-6f, "consolidate: nel buco c'è silenzio");
            check (std::abs (at (0.4995)) < 0.05f, "consolidate: ai bordi dei pezzi i 3 millesimi di dissolvenza");
        }

        // Come suona: nella parte in comune si sentono tutti e due, uno che scende e uno che sale
        engine.transport.stop();
        auto flat = std::make_shared<AudioSample>();
        flat->file = juce::File ("/prova/fermo.wav");
        flat->sampleRate = rate;
        flat->audio.setSize (2, (int) rate);
        flat->audio.clear();

        for (int channel = 0; channel < 2; ++channel)
            juce::FloatVectorOperations::fill (flat->audio.getWritePointer (channel), 0.5f, (int) rate);

        auto one = AudioClips::makeClip (flat, 0.0, 120.0);
        one.id = 1;
        auto two = AudioClips::makeClip (flat, 3.0, 120.0);
        two.id = 2;
        track.midi.setClips (ClipEditing::moveAudioClip ({ one, two }, 2, 1.0)); // in comune da 1 a 2 battiti (0,5-1 s)
        engine.transport.play();
        const auto blended = render (engine, (int) (1.5 * rate));
        const auto middle = blended[(size_t) (0.75 * rate)];
        check (std::abs (blended[(size_t) (0.25 * rate)] - 0.5f) < 0.01f && std::abs (middle - 0.5f * 2.0f * std::sin (juce::MathConstants<float>::pi / 4.0f)) < 0.01f
                   && std::abs (blended[(size_t) (1.25 * rate)] - 0.5f) < 0.01f,
               "nella parte in comune suonano tutti e due, a curva (" + juce::String (middle, 3) + ")");

        // Nel brano: volume, dissolvenze, altezza della traccia
        ProjectData project;
        auto& data = project.tracks.emplace_back();
        data.audio = true;
        data.height = 120;
        data.clips.push_back (faded);
        data.clips.back().gainDb = -3.5f;
        const auto read = ProjectFile::fromXml (*ProjectFile::toXml (project));
        const auto* readClip = read.has_value() && ! read->tracks.empty() && ! read->tracks[0].clips.empty() ? &read->tracks[0].clips[0] : nullptr;
        check (readClip != nullptr && std::abs (readClip->gainDb + 3.5f) < 1.0e-4f && juce::exactlyEqual (readClip->fadeIn, 1.0)
                   && juce::exactlyEqual (readClip->fadeOut, 0.5) && read->tracks[0].height == 120,
               "il brano ricorda volume del clip, dissolvenze e l'altezza della traccia");
    }

    std::cout << "Tracce audio: nel brano\n";
    {
        const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("SolDawTracceAudio", "", false);
        const auto elsewhere = folder.getChildFile ("Scaricati");
        elsewhere.createDirectory();
        const auto song = folder.getChildFile ("Brano.soldaw");
        const auto source = writeWav (elsewhere, "riff.wav");

        juce::AudioFormatManager formats;
        AudioSample::registerFormats (formats);

        AudioEngine engine;
        auto& track = engine.addTrack (true);
        track.midi.setClips ({ AudioClips::makeClip (AudioSample::load (source, formats), 8.0, 120.0) });

        // Salvando: il file va nella cartella Audio accanto al brano, e il brano lo scrive relativo
        const auto failed = AudioClips::collect (engine, song);
        const auto copy = folder.getChildFile ("Audio").getChildFile ("riff.wav");
        check (failed.isEmpty() && copy.existsAsFile() && source.existsAsFile() && track.midi.getClips()[0].audioFile == copy,
               "salvando, il file si copia nella cartella Audio del brano (l'originale resta)");

        const auto xml = ProjectFile::toXml (engine.captureProject(), folder);
        const juce::XmlElement* trackXml = nullptr;

        for (auto* element : xml->getChildWithTagNameIterator ("Track"))
            if (element->getStringAttribute ("kind") == "audio")
                trackXml = element;

        check (trackXml != nullptr && trackXml->getChildByName ("Instrument") == nullptr
                   && trackXml->getChildByName ("Clip")->getStringAttribute ("audio") == "Audio/riff.wav",
               "nel brano: traccia audio, senza strumento, con il file relativo alla cartella del brano");

        // Il brano spostato con la sua cartella si riapre: il file si cerca accanto
        auto project = ProjectFile::fromXml (*xml, folder);
        const auto missing = project.has_value() ? AudioClips::loadSounds (project->tracks) : juce::StringArray { "?" };
        check (project.has_value() && project->tracks.size() == 2 && project->tracks[1].audio && missing.isEmpty()
                   && project->tracks[1].clips.size() == 1 && project->tracks[1].clips[0].audio != nullptr
                   && juce::exactlyEqual (project->tracks[1].clips[0].start, 8.0),
               "riaprendo, il clip ritrova il suo file e il suo posto");

        AudioEngine reopened;
        reopened.applyProject (std::move (*project));
        check (reopened.getTrack (1).isAudio && reopened.getTrack (1).midi.getAudioSnapshot()->size() == 1,
               "e la traccia riaperta lo suona");

        // Salvando di nuovo: lo stesso file non si copia due volte
        AudioClips::collect (reopened, song);
        check (folder.getChildFile ("Audio").getNumberOfChildFiles (juce::File::findFiles) == 1, "salvando di nuovo non si copia un'altra volta");

        // Un file che non c'è più: il clip resta, muto
        auto lost = ProjectFile::fromXml (*xml, elsewhere);
        const auto lostMissing = lost.has_value() ? AudioClips::loadSounds (lost->tracks) : juce::StringArray();
        check (lost.has_value() && lostMissing.size() == 1 && lost->tracks[1].clips.size() == 1 && lost->tracks[1].clips[0].audio == nullptr,
               "un file mancante: il clip resta, senza suono, e Sol DAW lo dice");

        folder.deleteRecursively();
    }
}
