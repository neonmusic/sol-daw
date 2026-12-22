#include "OfflineRender.h"

namespace OfflineRender
{
    namespace
    {
        constexpr double maxTailSeconds = 10.0;
        constexpr double silentTailSeconds = 0.5;  // la coda è finita quando c'è silenzio per mezzo secondo
        constexpr float silence = 1.0e-4f;         // -80 dB

        std::unique_ptr<juce::AudioFormatWriter> writerFor (const juce::File& file, Format format, double sampleRate)
        {
            std::unique_ptr<juce::AudioFormat> type;
            auto options = juce::AudioFormatWriterOptions().withSampleRate (sampleRate).withNumChannels (2);

            switch (format)
            {
                case Format::wav16:  type = std::make_unique<juce::WavAudioFormat>();  options = options.withBitsPerSample (16); break;
                case Format::wav24:  type = std::make_unique<juce::WavAudioFormat>();  options = options.withBitsPerSample (24); break;
                case Format::wav32:  type = std::make_unique<juce::WavAudioFormat>();
                                     options = options.withBitsPerSample (32).withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint); break;
                case Format::flac16: type = std::make_unique<juce::FlacAudioFormat>(); options = options.withBitsPerSample (16); break;
                case Format::flac24: type = std::make_unique<juce::FlacAudioFormat>(); options = options.withBitsPerSample (24); break;
                case Format::ogg:    type = std::make_unique<juce::OggVorbisAudioFormat>();
                                     options = options.withBitsPerSample (32).withQualityOptionIndex (8); break; // 256 kbps
                case Format::mp3:
                {
                    if (lameProgram() == juce::File())
                        return nullptr;

                    type = std::make_unique<juce::LAMEEncoderAudioFormat> (lameProgram());
                    options = options.withBitsPerSample (16)
                                     .withQualityOptionIndex (type->getQualityOptions().indexOf ("320 Kb/s CBR"));
                    break;
                }
            }

            file.deleteFile();
            std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();

            if (stream == nullptr)
                return nullptr;

            return type->createWriterFor (stream, options);
        }
    }

    juce::String formatName (Format format)
    {
        switch (format)
        {
            case Format::wav16:  return "WAV 16 bit";
            case Format::wav24:  return "WAV 24 bit";
            case Format::wav32:  return "WAV 32 bit (floating point)";
            case Format::flac16: return "FLAC 16 bit";
            case Format::flac24: return "FLAC 24 bit";
            case Format::ogg:    return "OGG (256 kbps)";
            case Format::mp3:    return "MP3 (320 kbps)";
        }

        return {};
    }

    juce::String extensionOf (Format format)
    {
        return format == Format::flac16 || format == Format::flac24 ? ".flac"
             : format == Format::ogg ? ".ogg"
             : format == Format::mp3 ? ".mp3" : ".wav";
    }

    // LAME per gli MP3: su Linux quello del sistema; su Windows accanto a Sol DAW (l'installer lo può mettere lì) o nel PATH
    juce::File lameProgram()
    {
       #if JUCE_WINDOWS
        if (const auto installed = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getSiblingFile ("lame.exe"); installed.existsAsFile())
            return installed;

        for (const auto& folder : juce::StringArray::fromTokens (juce::SystemStats::getEnvironmentVariable ("PATH", {}), ";", {}))
            if (const auto file = juce::File::createFileWithoutCheckingPath (folder).getChildFile ("lame.exe"); folder.isNotEmpty() && file.existsAsFile())
                return file;
       #else
        for (auto path : { "/usr/bin/lame", "/usr/local/bin/lame" })
            if (juce::File (path).existsAsFile())
                return juce::File (path);
       #endif

        return {};
    }

    double songEnd (const AudioEngine& engine, int trackId)
    {
        auto end = 0.0;

        for (int t = 0; t < engine.getNumTracks(); ++t)
        {
            const auto& track = engine.getTrack (t);

            if (trackId < 0 || track.midi.getId() == trackId)
                for (const auto& clip : track.midi.getClips())
                    end = std::max (end, clip.end());
        }

        return end;
    }

    double songStart (const AudioEngine& engine, int trackId)
    {
        const auto* track = engine.findTrack (trackId);

        if (track == nullptr || track->midi.getClips().empty())
            return 0.0;

        auto start = track->midi.getClips().front().start;

        for (const auto& clip : track->midi.getClips())
            start = std::min (start, clip.start);

        return std::floor (start / Transport::beatsPerBar) * Transport::beatsPerBar;
    }

    bool needsDither (Format format)
    {
        return format == Format::wav16 || format == Format::flac16 || format == Format::mp3;
    }

    void addDither (juce::AudioBuffer<float>& audio, int length, juce::Random& random)
    {
        constexpr auto lsb = 1.0f / 32768.0f;

        for (int c = 0; c < audio.getNumChannels(); ++c)
        {
            auto* data = audio.getWritePointer (c);

            for (int i = 0; i < length; ++i)
                data[i] += (random.nextFloat() - random.nextFloat()) * lsb;
        }
    }

    juce::Result render (AudioEngine& engine, const Job& asked, Progress& progress)
    {
        auto job = asked;

        if (job.format == Format::mp3)
            job.sampleRate = std::min (job.sampleRate, 48000.0); // l'MP3 arriva al massimo a 48 kHz

        if (job.outputs.empty() || job.endBeat <= job.startBeat)
            return juce::Result::fail ("There is nothing to play.");

        std::vector<std::unique_ptr<juce::AudioFormatWriter>> writers;

        for (const auto& output : job.outputs)
        {
            output.file.getParentDirectory().createDirectory();
            writers.push_back (writerFor (output.file, job.format, job.sampleRate));

            if (writers.back() == nullptr)
            {
                for (const auto& written : job.outputs)
                    written.file.deleteFile();

                return juce::Result::fail ("I can't write the file " + output.file.getFullPathName());
            }
        }

        std::vector<int> trackIds;

        for (const auto& output : job.outputs)
            if (output.trackId >= 0)
                trackIds.push_back (output.trackId);

        const auto mainSamples = (juce::int64) std::ceil (engine.transport.getTempoMap()->secondsBetween (job.startBeat, job.endBeat) * job.sampleRate);
        const auto maxSamples = mainSamples + (job.withTail ? (juce::int64) (maxTailSeconds * job.sampleRate) : 0);
        const auto silentNeeded = (juce::int64) (silentTailSeconds * job.sampleRate);
        auto cancelled = false;

        {
            AudioEngine::OfflineSession session (engine, job.sampleRate, job.startBeat);
            session.capture (trackIds, job.preFader);

            juce::AudioBuffer<float> mix (2, AudioEngine::OfflineSession::blockSize);
            juce::AudioBuffer<float> dithered;
            juce::Random random (1); // sempre lo stesso rumore: due esportazioni uguali danno file uguali
            const auto dither = job.dither && needsDither (job.format);
            juce::int64 done = 0, silentFor = 0;

            while (done < maxSamples)
            {
                if (progress.cancelled.load())
                {
                    cancelled = true;
                    break;
                }

                const auto length = (int) std::min ((juce::int64) AudioEngine::OfflineSession::blockSize, maxSamples - done);
                session.render (mix, length);

                auto loudest = 0.0f;
                size_t captured = 0;

                for (size_t i = 0; i < job.outputs.size(); ++i)
                {
                    const auto& audio = job.outputs[i].trackId < 0 ? mix : session.captured()[captured++];
                    if (dither)
                    {
                        dithered.makeCopyOf (audio, true);
                        addDither (dithered, length, random);
                        writers[i]->writeFromAudioSampleBuffer (dithered, 0, length);
                    }
                    else
                    {
                        writers[i]->writeFromAudioSampleBuffer (audio, 0, length);
                    }

                    loudest = std::max (loudest, audio.getMagnitude (0, length));
                }

                done += length;
                progress.done.store ((float) std::min (1.0, (double) done / (double) std::max ((juce::int64) 1, mainSamples)));

                // Dopo la fine: la coda, finché tutto tace
                if (done >= mainSamples)
                {
                    silentFor = loudest < silence ? silentFor + length : 0;

                    if (! job.withTail || silentFor >= silentNeeded)
                        break;
                }
            }
        }

        writers.clear(); // chiude i file (per l'MP3: qui lame lo scrive)

        if (! cancelled)
            for (const auto& output : job.outputs)
                if (output.file.getSize() == 0)
                {
                    for (const auto& written : job.outputs)
                        written.file.deleteFile();

                    return juce::Result::fail ("I can't write the file " + output.file.getFullPathName());
                }

        if (cancelled)
        {
            for (const auto& output : job.outputs)
                output.file.deleteFile();

            return juce::Result::fail ("Cancelled.");
        }

        return juce::Result::ok();
    }
}
