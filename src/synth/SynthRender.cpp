#include "SynthRender.h"
#include "../drum/DrumRender.h"
#include "../ProjectFile.h"

namespace SynthRender
{
    namespace
    {
        constexpr int blockSize = 512;
        constexpr float silence = 1.0e-5f;   // -100 dB: qui il suono è finito
        constexpr double quietSeconds = 1.0; // tanto silenzio di fila (le eco lunghe hanno pause)
        constexpr double maxSeconds = 30.0;

        juce::String nameOf (SolSynthProcessor& synth)
        {
            const auto name = SynthDesign::nameOf (synth);
            return name.isNotEmpty() ? name : juce::String ("Sol Synth");
        }
    }

    juce::File folder()
    {
        return ProjectFile::defaultFolder().getChildFile ("Samples").getChildFile ("Sol Synth");
    }

    double sampleRateOf (const SolSynthProcessor& synth)
    {
        return synth.getSampleRate() > 0.0 ? synth.getSampleRate() : 48000.0;
    }

    juce::String noteName (int note)
    {
        return juce::MidiMessage::getMidiNoteName (note, true, true, 3);
    }

    juce::AudioBuffer<float> render (SolSynthProcessor& synth, const juce::Array<int>& notes, double sampleRate, juce::uint32 serial,
                                     const SynthDesign::Patch* patch)
    {
        // Una copia del synth com'è adesso (o con la patch), che suona da sola
        auto copy = std::make_unique<SolSynthProcessor>();

        if (const auto state = synth.parameters.copyState().createXml())
            copy->setStateXml (*state);

        if (patch != nullptr)
            SynthDesign::apply (*copy, *patch, SynthDesign::nameOf (synth), SynthDesign::categoryOf (synth));

        copy->setRateAndBufferSizeDetails (sampleRate, blockSize);
        copy->prepareToPlay (sampleRate, blockSize);
        copy->setNoteSerial (serial);

        // Le note tenute, poi si va avanti finché tutto tace
        const auto maximum = (int) (maxSeconds * sampleRate);
        const auto hold = (int) (holdSeconds * sampleRate);
        const auto quiet = (int) (quietSeconds * sampleRate);
        juce::AudioBuffer<float> result (2, maximum);
        juce::AudioBuffer<float> block (2, blockSize);
        int done = 0, lastLoud = -1;

        while (done < maximum && (done < hold || done - lastLoud < quiet))
        {
            juce::MidiBuffer midi;

            for (auto note : notes)
            {
                if (done == 0)
                    midi.addEvent (juce::MidiMessage::noteOn (1, note, 1.0f), 0);

                if (done <= hold && hold < done + blockSize)
                    midi.addEvent (juce::MidiMessage::noteOff (1, note), hold - done);
            }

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

    juce::File renderToFile (SolSynthProcessor& synth, const juce::Array<int>& notes, const juce::File& where)
    {
        if (notes.isEmpty())
            return {};

        const auto rate = sampleRateOf (synth);
        const auto label = notes.size() == 1 ? noteName (notes[0]) : juce::String ("chord");
        const auto file = DrumRender::freeFile (where, nameOf (synth) + " " + label);
        return DrumRender::writeWav (render (synth, notes, rate), rate, file) ? file : juce::File();
    }

    juce::Array<juce::File> renderVariations (SolSynthProcessor& synth, int note, int count, const juce::File& where, juce::Random& random)
    {
        juce::Array<juce::File> files;
        const auto rate = sampleRateOf (synth);
        const auto base = SynthDesign::current (synth);

        for (int i = 0; i < count; ++i)
        {
            // La prima è il suono com'è; le altre un ritocco appena, e Drift e CHAOS pescano di nuovo
            const auto patch = i == 0 ? base : SynthDesign::mutate (base, 0.04f, random);
            const auto file = DrumRender::freeFile (where, nameOf (synth) + " " + noteName (note) + " " + juce::String (i + 1));

            if (DrumRender::writeWav (render (synth, { note }, rate, (juce::uint32) (i * 7919), &patch), rate, file))
                files.add (file);
        }

        return files;
    }
}
