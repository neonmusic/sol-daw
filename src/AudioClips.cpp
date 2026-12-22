#include "AudioClips.h"
#include <map>

namespace AudioClips
{
    Clip makeClip (std::shared_ptr<const AudioSample> sound, double start, double bpm)
    {
        Clip clip;
        clip.id = newClipId();
        clip.name = sound->file.getFileNameWithoutExtension().substring (0, 60);
        clip.start = std::max (0.0, start);
        clip.length = clip.loopLength = std::max (1.0 / 16.0, sound->lengthInSeconds() * bpm / 60.0);
        clip.fileBpm = bpm;
        clip.audioFile = sound->file;
        clip.audio = std::move (sound);
        return clip;
    }

    Clip makeClip (std::shared_ptr<const AudioSample> sound, double start, const TempoMap& tempo)
    {
        const auto seconds = sound->lengthInSeconds();
        auto clip = makeClip (std::move (sound), start, tempo.bpmAt (std::max (0.0, start)));
        clip.length = std::max (1.0 / 16.0, tempo.beatsAfter (clip.start, seconds));
        return clip;
    }

    std::shared_ptr<const AudioSample> writeNewSound (const juce::AudioBuffer<float>& sound, double sampleRate,
                                                      const juce::File& folder, const juce::String& name, juce::String& error)
    {
        folder.createDirectory();
        const auto file = folder.getNonexistentChildFile (juce::File::createLegalFileName (name), ".wav", false);
        auto written = false;

        if (std::unique_ptr<juce::OutputStream> stream = file.createOutputStream())
        {
            juce::WavAudioFormat wav;

            if (auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (sampleRate)
                                                                                            .withNumChannels (2)
                                                                                            .withBitsPerSample (24)))
                written = writer->writeFromAudioSampleBuffer (sound, 0, sound.getNumSamples());
        }

        juce::AudioFormatManager formats;
        AudioSample::registerFormats (formats);
        auto sample = written ? AudioSample::load (file, formats, &error) : nullptr;

        if (sample == nullptr)
        {
            file.deleteFile();
            error = "I can't write \"" + file.getFullPathName() + "\". " + error;
        }

        return sample;
    }

    double fileTempo (double seconds, double guessed, double songBpm)
    {
        auto best = guessed;

        for (const auto candidate : { guessed * 2.0, guessed / 2.0 })
            if (std::abs (std::log (candidate / songBpm)) < std::abs (std::log (best / songBpm)))
                best = candidate;

        // Un loop dura battiti interi: il tempo si aggiusta di quel poco che serve (la stima non è mai esatta)
        if (seconds <= 60.0)
        {
            const auto beats = std::max (1.0, std::round (seconds * best / 60.0));
            const auto exact = beats * 60.0 / seconds;
            return std::abs (exact / best - 1.0) < 0.03 ? exact : best;
        }

        // Un pezzo lungo: quasi sempre un tempo intero
        return std::abs (best - std::round (best)) < 0.25 ? std::round (best) : best;
    }

    double loopTempo (double seconds, std::optional<double> guessed, double songBpm)
    {
        if (! guessed.has_value() || *guessed <= 0.0 || seconds <= 0.0)
            return songBpm;

        const auto tempo = fileTempo (seconds, *guessed, songBpm);
        return tempo / songBpm > 4.0 / 3.0 || songBpm / tempo > 4.0 / 3.0 ? songBpm : tempo;
    }

    std::optional<double> tempoFromName (const juce::String& name)
    {
        // "Things Change (90 bpm)", "loop_124BPM", "drums 166 bpm"
        const auto lower = name.toLowerCase();

        for (auto at = lower.indexOf ("bpm"); at >= 0; at = lower.indexOf (at + 3, "bpm"))
        {
            auto end = at;

            while (end > 0 && (lower[end - 1] == ' ' || lower[end - 1] == '_' || lower[end - 1] == '-'))
                --end;

            auto start = end;

            while (start > 0 && (juce::CharacterFunctions::isDigit (lower[start - 1]) || lower[start - 1] == '.'))
                --start;

            const auto value = lower.substring (start, end).getDoubleValue();

            if (end > start && value >= 40.0 && value <= 300.0)
                return value;
        }

        return std::nullopt;
    }

    juce::StringArray loadSounds (std::vector<TrackData>& tracks)
    {
        juce::AudioFormatManager formats;
        AudioSample::registerFormats (formats);
        std::map<juce::String, std::shared_ptr<const AudioSample>> loaded;
        juce::StringArray missing;

        for (auto& track : tracks)
        {
            for (auto& clip : track.clips)
            {
                if (! clip.isAudio())
                    continue;

                const auto path = clip.audioFile.getFullPathName();

                if (loaded.find (path) == loaded.end())
                {
                    loaded[path] = AudioSample::load (clip.audioFile, formats);

                    if (loaded[path] == nullptr)
                        missing.add (path);
                }

                clip.audio = loaded[path];

                // Un brano di prima del time-stretching: il tempo del file è quello a cui era stato messo
                if (clip.fileBpm <= 0.0 && clip.audio != nullptr && clip.audio->lengthInSeconds() > 0.0)
                    clip.fileBpm = clip.loopLength * 60.0 / clip.audio->lengthInSeconds();
            }
        }

        return missing;
    }

    juce::File folderFor (const juce::File& songFile)
    {
        return songFile.getParentDirectory().getChildFile ("Audio");
    }

    juce::StringArray collect (AudioEngine& engine, const juce::File& songFile)
    {
        const auto folder = folderFor (songFile);
        std::map<juce::String, juce::File> copies;
        juce::StringArray failed;

        for (int t = 0; t < engine.getNumTracks(); ++t)
        {
            auto& track = engine.getTrack (t);
            auto clips = track.midi.getClips();
            auto changed = false;

            for (auto& clip : clips)
            {
                if (! clip.isAudio() || clip.audioFile.isAChildOf (folder) || ! clip.audioFile.existsAsFile())
                    continue;

                const auto path = clip.audioFile.getFullPathName();

                if (copies.find (path) == copies.end())
                {
                    auto target = folder.getChildFile (clip.audioFile.getFileName());

                    if (target.existsAsFile() && target.getSize() != clip.audioFile.getSize())
                        target = folder.getNonexistentChildFile (clip.audioFile.getFileNameWithoutExtension(), clip.audioFile.getFileExtension(), false);

                    if (! target.existsAsFile() && ! (folder.createDirectory() && clip.audioFile.copyFileTo (target)))
                    {
                        failed.addIfNotAlreadyThere (path);
                        continue;
                    }

                    copies[path] = target;
                }

                clip.audioFile = copies[path];
                changed = true;
            }

            if (changed)
                track.midi.setClips (std::move (clips));
        }

        return failed;
    }
}
