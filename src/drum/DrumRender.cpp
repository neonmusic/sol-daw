#include "DrumRender.h"
#include "DrumDesign.h"
#include "../ProjectFile.h"

namespace DrumRender
{
    namespace
    {
        constexpr int blockSize = 512;
        constexpr float silence = 1.0e-5f;   // -100 dB: qui il colpo è finito
        constexpr double quietSeconds = 1.0; // tanto silenzio di fila (l'eco più lunga ha pause di mezzo secondo)
        constexpr double maxSeconds = 30.0;

        void setParameter (SolDrumProcessor& drum, const juce::String& id, float value)
        {
            if (auto* parameter = drum.parameters.getParameter (id))
                parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
        }
    }

    juce::File folder()
    {
        return ProjectFile::defaultFolder().getChildFile ("Samples").getChildFile ("Sol Drum");
    }

    juce::File freeFile (const juce::File& where, const juce::String& name, const juce::String& extension)
    {
        const auto legal = juce::File::createLegalFileName (name.trim());
        const auto base = legal.isNotEmpty() ? legal : juce::String ("Sol Drum");
        auto file = where.getChildFile (base + extension);

        for (int i = 2; file.exists(); ++i)
            file = where.getChildFile (base + " " + juce::String (i) + extension);

        return file;
    }

    double sampleRateOf (const SolDrumProcessor& drum)
    {
        return drum.getSampleRate() > 0.0 ? drum.getSampleRate() : 48000.0;
    }

    juce::AudioBuffer<float> renderPad (SolDrumProcessor& drum, int pad, const DrumSounds::Custom* sound, double sampleRate)
    {
        // Una copia del kit, con il suono puro del pad: senza Level, Pan, Cutoff, Volume e Drive, e nessuno muto o in solo
        auto copy = std::make_unique<SolDrumProcessor>();

        if (const auto state = drum.getStateXml(); state != nullptr)
            copy->setStateXml (*state);

        if (sound != nullptr)
            copy->setPadCustom (pad, *sound, false);

        for (int i = 0; i < DrumKit::numPads; ++i)
        {
            setParameter (*copy, DrumKit::parameterId (i, "mute"), 0.0f);
            setParameter (*copy, DrumKit::parameterId (i, "solo"), 0.0f);
        }

        setParameter (*copy, DrumKit::parameterId (pad, "level"), 0.0f);
        setParameter (*copy, DrumKit::parameterId (pad, "pan"), 0.0f);
        setParameter (*copy, DrumKit::parameterId (pad, "cutoff"), 20000.0f);
        setParameter (*copy, "volume", 0.0f);
        setParameter (*copy, "drive", 0.0f);
        copy->prepareToPlay (sampleRate, blockSize);

        // Il colpo, forte, e poi si va avanti finché tace del tutto
        const auto maximum = (int) (maxSeconds * sampleRate);
        const auto quiet = (int) (quietSeconds * sampleRate);
        juce::AudioBuffer<float> result (2, maximum);
        juce::AudioBuffer<float> block (2, blockSize);
        int done = 0, lastLoud = -1;

        while (done < maximum && done - lastLoud < quiet)
        {
            juce::MidiBuffer midi;

            if (done == 0)
                midi.addEvent (juce::MidiMessage::noteOn (1, DrumKit::firstNote + pad, 1.0f), 0);

            copy->processBlock (block, midi);
            const auto count = std::min (blockSize, maximum - done);

            for (int channel = 0; channel < 2; ++channel)
            {
                result.copyFrom (channel, done, block, channel, 0, count);

                for (int i = 0; i < count; ++i)
                    if (std::abs (block.getSample (channel, i)) > silence)
                        lastLoud = std::max (lastLoud, done + i);
            }

            done += count;
        }

        // Si taglia dove finisce (con un attimo di sfumatura, niente "clic")
        const auto length = std::max (1, lastLoud + 1);
        result.setSize (2, length, true);
        const auto fade = std::min (length, (int) (0.003 * sampleRate));
        result.applyGainRamp (length - fade, fade, 1.0f, 0.0f);
        return result;
    }

    bool writeWav (const juce::AudioBuffer<float>& audio, double sampleRate, const juce::File& file)
    {
        if (! file.getParentDirectory().createDirectory())
            return false;

        file.deleteFile();
        std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();

        if (stream == nullptr)
            return false;

        juce::WavAudioFormat wav;
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (sampleRate)
                                                       .withNumChannels (audio.getNumChannels()).withBitsPerSample (24));
        return writer != nullptr && writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
    }

    juce::File renderToFile (SolDrumProcessor& drum, int pad, const DrumSounds::Custom* sound, const juce::File& where)
    {
        const auto rate = sampleRateOf (drum);
        const auto name = sound != nullptr ? sound->name : drum.getPadName (pad);
        const auto file = freeFile (where, name);
        return writeWav (renderPad (drum, pad, sound, rate), rate, file) ? file : juce::File();
    }

    juce::Array<juce::File> renderVariations (SolDrumProcessor& drum, int pad, const DrumSounds::Custom& sound, int count,
                                              const juce::File& where, juce::Random& random)
    {
        juce::Array<juce::File> files;
        const auto rate = sampleRateOf (drum);

        for (int i = 0; i < count; ++i)
        {
            // La prima è il suono com'è; le altre un ritocco appena (ma forti uguali)
            auto variant = i == 0 ? sound : DrumDesign::mutate (sound, 0.05f, random);
            variant.name = sound.name;
            const auto file = freeFile (where, sound.name + " " + juce::String (i + 1));

            if (writeWav (renderPad (drum, pad, &variant, rate), rate, file))
                files.add (file);
        }

        return files;
    }

    juce::Array<juce::File> renderKit (SolDrumProcessor& drum, const juce::File& where)
    {
        juce::Array<juce::File> files;
        const auto rate = sampleRateOf (drum);
        const auto kitFolder = freeFile (where, drum.getKitName(), {});

        for (int pad = 0; pad < DrumKit::numPads; ++pad)
        {
            if (drum.getPadSound (pad) == DrumKit::Sound::none)
                continue;

            const auto file = freeFile (kitFolder, juce::String::formatted ("%02d ", pad + 1) + drum.getPadName (pad));

            if (writeWav (renderPad (drum, pad, nullptr, rate), rate, file))
                files.add (file);
        }

        return files;
    }
}
