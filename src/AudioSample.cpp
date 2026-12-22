#include "AudioSample.h"

namespace
{
    constexpr int chunkSize = 65536; // si legge a pezzi, così una lettura lunga si può fermare

    std::vector<std::pair<float, float>> peaksOf (const juce::AudioBuffer<float>& audio)
    {
        // Almeno numPeaks colonne; un file lungo una ogni samplesPerColumn campioni, così una registrazione resta
        // precisa anche ingrandita sulla traccia
        const auto length = audio.getNumSamples();
        const auto columns = std::max (AudioSample::numPeaks, length / AudioSample::samplesPerColumn);
        std::vector<std::pair<float, float>> peaks ((size_t) columns, { 0.0f, 0.0f });

        if (length == 0)
            return peaks;

        for (int column = 0; column < columns; ++column)
        {
            const auto from = (int) ((juce::int64) length * column / columns);
            const auto to = std::max (from + 1, (int) ((juce::int64) length * (column + 1) / columns));
            auto low = 0.0f, high = 0.0f;

            for (int channel = 0; channel < audio.getNumChannels(); ++channel)
            {
                const auto range = juce::FloatVectorOperations::findMinAndMax (audio.getReadPointer (channel, from), std::min (to, length) - from);
                low = std::min (low, range.getStart());
                high = std::max (high, range.getEnd());
            }

            peaks[(size_t) column] = { juce::jlimit (-1.0f, 1.0f, low), juce::jlimit (-1.0f, 1.0f, high) };
        }

        return peaks;
    }
}

std::shared_ptr<const AudioSample> AudioSample::fromBuffer (const juce::File& file, juce::AudioBuffer<float> audio, double sampleRate)
{
    auto sample = std::make_shared<AudioSample>();
    sample->file = file;
    sample->sampleRate = sampleRate;
    sample->fileChannels = audio.getNumChannels();
    sample->audio = std::move (audio);
    sample->peaks = peaksOf (sample->audio);

    for (const auto& [low, high] : sample->peaks)
        sample->loudest = std::max ({ sample->loudest, -low, high });

    return sample;
}

void AudioSample::registerFormats (juce::AudioFormatManager& formats)
{
    formats.registerBasicFormats();
}

std::shared_ptr<const AudioSample> AudioSample::load (const juce::File& file, juce::AudioFormatManager& formats,
                                                      juce::String* error, const std::function<bool()>& shouldStop)
{
    auto fail = [error] (const juce::String& why) -> std::shared_ptr<const AudioSample>
    {
        if (error != nullptr)
            *error = why;

        return nullptr;
    };

    if (! file.existsAsFile())
        return fail ("The file is gone");

    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));

    if (reader == nullptr)
        return fail ("I can't read this audio file");

    if (reader->sampleRate <= 0.0 || reader->numChannels == 0 || reader->lengthInSamples <= 0)
        return fail ("The audio file is empty");

    auto sample = std::make_shared<AudioSample>();
    sample->file = file;
    sample->sampleRate = reader->sampleRate;
    sample->fileChannels = (int) reader->numChannels;

    const auto maxSamples = (juce::int64) (maxSeconds * reader->sampleRate);
    const auto length = (int) std::min (reader->lengthInSamples, maxSamples);
    sample->shortened = reader->lengthInSamples > maxSamples;
    sample->audio.setSize (2, length);

    for (int start = 0; start < length; start += chunkSize)
    {
        if (shouldStop != nullptr && shouldStop())
            return fail ("Reading interrupted");

        const auto count = std::min (chunkSize, length - start);
        reader->read (&sample->audio, start, count, start, true, true);
    }

    // Un file mono suona uguale dai due lati
    if (sample->fileChannels == 1)
        sample->audio.copyFrom (1, 0, sample->audio, 0, 0, length);

    sample->peaks = peaksOf (sample->audio);

    for (const auto& [low, high] : sample->peaks)
        sample->loudest = std::max ({ sample->loudest, -low, high });

    return sample;
}

juce::String AudioSample::describe() const
{
    auto decimal = [] (double value, int decimals) { return juce::String (value, decimals); };

    const auto seconds = lengthInSeconds();
    const auto length = seconds < 60.0 ? decimal (seconds, seconds < 10.0 ? 2 : 1) + " s"
                                       : juce::String ((int) seconds / 60) + ":" + juce::String ((int) seconds % 60).paddedLeft ('0', 2) + " min";
    const auto rate = decimal (sampleRate / 1000.0, juce::exactlyEqual (std::fmod (sampleRate, 1000.0), 0.0) ? 0 : 1) + " kHz";
    const auto channels = fileChannels == 1 ? "mono" : fileChannels == 2 ? "stereo" : juce::String (fileChannels) + " channels";

    return length + juce::String::fromUTF8 (" \xc2\xb7 ") + rate + juce::String::fromUTF8 (" \xc2\xb7 ") + channels;
}

//==============================================================================

AudioSample::Loader::Loader() : juce::Thread ("Sample loading")
{
    registerFormats (formats);
}

AudioSample::Loader::~Loader()
{
    stopThread (4000);
}

void AudioSample::Loader::request (const juce::File& file)
{
    cancel();

    {
        const juce::ScopedLock sl (lock);
        wanted = file;
    }

    startThread();
}

void AudioSample::Loader::cancel()
{
    stopThread (4000);

    const juce::ScopedLock sl (lock);
    finished = false;
    loaded = nullptr;
}

bool AudioSample::Loader::takeResult (juce::File& file, std::shared_ptr<const AudioSample>& sample, juce::String& error)
{
    const juce::ScopedLock sl (lock);

    if (! finished)
        return false;

    finished = false;
    file = loadedFile;
    sample = std::move (loaded);
    error = loadError;
    return true;
}

void AudioSample::Loader::run()
{
    juce::File file;

    {
        const juce::ScopedLock sl (lock);
        file = wanted;
    }

    juce::String error;
    auto sample = load (file, formats, &error, [this] { return threadShouldExit(); });

    if (threadShouldExit())
        return;

    const juce::ScopedLock sl (lock);
    loadedFile = file;
    loaded = std::move (sample);
    loadError = error;
    finished = true;
}
