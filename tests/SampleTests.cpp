// Test dei campioni: lettura dei file audio (mono, stereo, rotti), la lettura in sottofondo
// e il preascolto (suona il file com'è, ricampiona, si ferma senza scatti, esce dopo il Master).
// I file vanno in una cartella temporanea, cancellata alla fine.

#include "../src/AudioEngine.h"
#include "../src/AudioSample.h"
#include "../src/SamplePreview.h"
#include "TestCheck.h"

namespace
{
    constexpr int blockSize = 512;

    // Un wav con una sinusoide a 0,5: mono o stereo (lato destro a metà volume)
    juce::File writeWav (const juce::File& folder, const juce::String& name, double rate, int channels, int length)
    {
        auto file = folder.getChildFile (name);
        juce::AudioBuffer<float> audio (channels, length);

        for (int i = 0; i < length; ++i)
        {
            const auto value = 0.5f * std::sin ((float) i * 0.05f);
            audio.setSample (0, i, value);

            if (channels > 1)
                audio.setSample (1, i, value * 0.5f);
        }

        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate)
                                                       .withNumChannels (channels).withBitsPerSample (24));
        writer->writeFromAudioSampleBuffer (audio, 0, length);
        return file;
    }

    // Quanti campioni suona il preascolto prima di fermarsi da solo
    int samplesUntilFinished (SamplePreview& preview)
    {
        juce::AudioBuffer<float> buffer (2, blockSize);
        int total = 0;

        while (preview.isPlaying() && total < 10000000)
        {
            buffer.clear();
            preview.render (buffer, 0, blockSize);
            total += blockSize;
        }

        return total;
    }
}

void runSampleTests()
{
    const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory)
                            .getNonexistentChildFile ("SolDawCampioni", "", false);
    folder.createDirectory();

    juce::AudioFormatManager formats;
    AudioSample::registerFormats (formats);

    std::cout << "Campioni: lettura dei file\n";
    {
        const auto mono = AudioSample::load (writeWav (folder, "mono.wav", 48000.0, 1, 24000), formats);
        check (mono != nullptr && mono->audio.getNumChannels() == 2 && mono->audio.getNumSamples() == 24000
                   && juce::exactlyEqual (mono->sampleRate, 48000.0) && mono->fileChannels == 1,
               "un wav mono si legge tutto, con la sua frequenza, su due lati");
        check (mono != nullptr && std::abs (mono->audio.getSample (0, 100) - mono->audio.getSample (1, 100)) < 1.0e-6f
                   && std::abs (mono->audio.getSample (0, 100) - 0.5f * std::sin (5.0f)) < 1.0e-4f,
               "i due lati di un mono sono uguali al file");
        check (mono != nullptr && mono->describe() == juce::String::fromUTF8 ("0.50 s \xc2\xb7 48 kHz \xc2\xb7 mono"),
               "la descrizione: durata, frequenza, mono");

        auto highest = 0.0f;

        if (mono != nullptr)
            for (const auto& peak : mono->peaks)
                highest = std::max (highest, peak.second);

        check (mono != nullptr && (int) mono->peaks.size() == AudioSample::numPeaks && std::abs (highest - 0.5f) < 0.01f,
               "la forma d'onda è pronta e arriva al volume del file");

        const auto stereo = AudioSample::load (writeWav (folder, "stereo.wav", 44100.0, 2, 4410), formats);
        check (stereo != nullptr && stereo->fileChannels == 2
                   && std::abs (stereo->audio.getSample (1, 100) - 0.5f * stereo->audio.getSample (0, 100)) < 1.0e-4f
                   && stereo->describe().contains ("44.1 kHz") && stereo->describe().endsWith ("stereo"),
               "un wav stereo tiene i suoi due lati");

        auto broken = folder.getChildFile ("rotto.wav");
        broken.replaceWithText ("non sono un suono");
        juce::String error;
        check (AudioSample::load (broken, formats, &error) == nullptr && error.isNotEmpty(),
               "un file che non è audio non si legge, e si sa perché");

        error = {};
        check (AudioSample::load (folder.getChildFile ("manca.wav"), formats, &error) == nullptr && error.isNotEmpty(),
               "un file che non c'è non si legge");

        check (AudioSample::load (folder.getChildFile ("mono.wav"), formats, nullptr, [] { return true; }) == nullptr,
               "una lettura si può interrompere");
    }

    std::cout << "Campioni: lettura in sottofondo\n";
    {
        AudioSample::Loader loader;
        loader.request (folder.getChildFile ("rotto.wav"));
        loader.request (folder.getChildFile ("mono.wav")); // prende il posto della prima

        juce::File file;
        std::shared_ptr<const AudioSample> sample;
        juce::String error;
        auto done = false;

        for (int wait = 0; wait < 500 && ! done; ++wait)
        {
            done = loader.takeResult (file, sample, error);

            if (! done)
                juce::Thread::sleep (10);
        }

        check (done && file.getFileName() == "mono.wav" && sample != nullptr && sample->audio.getNumSamples() == 24000,
               "il campione arriva letto, ed è l'ultimo chiesto");
        check (! loader.takeResult (file, sample, error), "il risultato si prende una volta sola");
    }

    std::cout << "Campioni: preascolto\n";
    {
        const auto sample = AudioSample::load (folder.getChildFile ("mono.wav"), formats);

        SamplePreview preview;
        preview.prepare (48000.0);
        check (! preview.isPlaying(), "all'inizio non suona niente");

        preview.play (sample);
        juce::AudioBuffer<float> buffer (2, blockSize);
        buffer.clear();
        preview.render (buffer, 0, blockSize);

        auto same = true;

        for (int i = 0; i < blockSize; ++i)
            same = same && std::abs (buffer.getSample (0, i) - sample->audio.getSample (0, i)) < 1.0e-6f
                        && std::abs (buffer.getSample (1, i) - sample->audio.getSample (1, i)) < 1.0e-6f;

        check (same && preview.isPlaying(), "alla stessa frequenza suona il file così com'è");
        check (std::abs (preview.getPosition() - blockSize / 24000.0) < 1.0e-6, "la posizione avanza");

        const auto rest = samplesUntilFinished (preview);
        check (! preview.isPlaying() && rest >= 24000 - blockSize && rest <= 24000, "finito il file si ferma da solo");

        preview.prepare (96000.0);
        preview.play (sample);
        const auto doubled = samplesUntilFinished (preview);
        check (doubled >= 48000 && doubled <= 48000 + blockSize, "con la scheda al doppio della frequenza dura uguale (ricampionato)");

        preview.prepare (48000.0);
        preview.play (sample, 0.5);
        check (std::abs (preview.getPosition() - 0.5) < 1.0e-9, "può partire da metà");
        const auto half = samplesUntilFinished (preview);
        check (half >= 12000 && half <= 12000 + blockSize, "da metà suona solo la seconda metà");

        preview.play (sample);
        preview.render (buffer, 0, blockSize);
        preview.stop();
        buffer.clear();
        preview.render (buffer, 0, blockSize);
        const auto fadeLength = (int) (0.005 * 48000.0);
        check (! preview.isPlaying() && buffer.getMagnitude (0, fadeLength + 1, blockSize - fadeLength - 1) < 1.0e-9f
                   && std::abs (buffer.getSample (0, fadeLength / 2)) <= std::abs (sample->audio.getSample (0, blockSize + fadeLength / 2)),
               "Stop: si spegne in 5 millesimi, sfumando");

        preview.stop();
        preview.play (sample);
        check (preview.isPlaying(), "uno stop vecchio non ferma il play nuovo");
    }

    std::cout << "Campioni: preascolto nel motore\n";
    {
        AudioEngine engine;
        engine.prepareToPlay (blockSize, 48000.0);
        engine.metronome.setEnabled (false);
        engine.master.setVolumeDb (MixerChannel::minimumDb); // il Master non c'entra

        engine.samplePreview.play (AudioSample::load (folder.getChildFile ("mono.wav"), formats));
        juce::AudioBuffer<float> buffer (2, blockSize);
        engine.getNextAudioBlock (juce::AudioSourceChannelInfo (buffer));
        check (buffer.getMagnitude (0, 0, blockSize) > 0.4f, "si sente anche con il Master abbassato");
    }

    folder.deleteRecursively();
}
