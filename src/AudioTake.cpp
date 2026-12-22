#include "AudioTake.h"

AudioTake::AudioTake (const juce::File& fileToWrite, int channels, double rate, int latencySamples, juce::TimeSliceThread& writerThread)
    : file (fileToWrite), numChannels (channels), sampleRate (rate), latency (std::max (0, latencySamples)),
      peaks (new std::atomic<float>[maxPeaks])
{
    file.getParentDirectory().createDirectory();
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();

    if (stream == nullptr)
        return;

    juce::WavAudioFormat wav;
    auto fileWriter = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (sampleRate)
                                                                                .withNumChannels (numChannels)
                                                                                .withBitsPerSample (24));

    // Spazio per qualche secondo: se il disco rallenta, il thread audio non aspetta
    if (fileWriter != nullptr)
        writer = std::make_unique<juce::AudioFormatWriter::ThreadedWriter> (fileWriter.release(), writerThread, (int) (sampleRate * 8));
}

AudioTake::~AudioTake()
{
    writer = nullptr; // scrive quello che resta e chiude il file
}

void AudioTake::write (const float* const* channels, int numSamples, double startBeat, double beatsPerSample)
{
    if (writer == nullptr || numSamples <= 0)
        return;

    const auto count = numPasses.load (std::memory_order_relaxed);
    const auto position = written.load (std::memory_order_relaxed);

    if (count == 0 || (startBeat < lastEndBeat - 1.0e-6 && count < maxPasses))
    {
        passStarts[(size_t) count].store (position, std::memory_order_relaxed);
        passBeats[(size_t) count].store (startBeat, std::memory_order_relaxed);
        numPasses.store (count + 1, std::memory_order_release);
    }

    writer->write (channels, numSamples);

    // La forma d'onda dal vivo: il picco di ogni samplesPerPeak campioni
    for (int i = 0; i < numSamples; ++i)
    {
        for (int c = 0; c < numChannels; ++c)
            currentPeak = std::max (currentPeak, std::abs (channels[c][i]));

        if (++samplesInPeak == samplesPerPeak)
        {
            const auto index = numPeaks.load (std::memory_order_relaxed);

            if (index < maxPeaks)
            {
                peaks[(size_t) index].store (currentPeak, std::memory_order_relaxed);
                numPeaks.store (index + 1, std::memory_order_release);
            }

            currentPeak = 0.0f;
            samplesInPeak = 0;
        }
    }

    lastEndBeat = startBeat + numSamples * beatsPerSample;
    written.store (position + numSamples, std::memory_order_release);
}

std::vector<AudioTake::Pass> AudioTake::getPasses() const
{
    std::vector<Pass> passes;
    const auto count = numPasses.load (std::memory_order_acquire);

    for (int i = 0; i < count; ++i)
        passes.push_back ({ passStarts[(size_t) i].load (std::memory_order_relaxed), passBeats[(size_t) i].load (std::memory_order_relaxed) });

    return passes;
}

std::optional<AudioTake::Result> AudioTake::result (const TempoMap& tempo) const
{
    const auto total = getNumWritten();
    const auto passes = getPasses();

    if (passes.empty())
        return std::nullopt;

    const auto beginOf = [&] (int i) { return passes[(size_t) i].fileStart + latency; };
    const auto endOf = [&] (int i) { return std::min (total, (i + 1 < (int) passes.size() ? passes[(size_t) i + 1].fileStart : total) + latency); };

    // Dall'ultima passata indietro: la prima lunga almeno un battito (un giro appena cominciato non conta)
    for (auto i = (int) passes.size() - 1; i >= 0; --i)
    {
        // Nel file si conta al tempo dell'inizio del clip (come suona: vedi AudioEngine::renderAudioClips); la
        // lunghezza sulla linea del tempo segue i cambi di tempo
        const auto start = passes[(size_t) i].beat;
        const auto samplesPerBeat = sampleRate * 60.0 / tempo.bpmAt (start);
        const auto length = endOf (i) - beginOf (i);

        if (! (length >= samplesPerBeat || (i == 0 && length > (juce::int64) (samplesPerBeat / 8.0))))
            continue;

        Result chosen { start, (double) beginOf (i) / samplesPerBeat, tempo.beatsAfter (start, (double) length / sampleRate), {}, 0 };

        // Le take: i giri che erano già cominciati dove comincia il clip, lunghi almeno un battito da lì
        for (int j = 0; j < (int) passes.size(); ++j)
        {
            const auto late = chosen.start - passes[(size_t) j].beat; // di quanto il giro era già partito

            if (late < -1.0e-6)
                continue;

            const auto lateSeconds = tempo.secondsBetween (passes[(size_t) j].beat, chosen.start);
            const auto takeLength = tempo.beatsAfter (chosen.start, (double) (endOf (j) - beginOf (j)) / sampleRate - lateSeconds);

            if (j != i && takeLength < 1.0)
                continue;

            if (j == i)
                chosen.take = (int) chosen.takes.size();

            chosen.takes.emplace_back ((double) beginOf (j) / samplesPerBeat + lateSeconds * sampleRate / samplesPerBeat, takeLength);
        }

        if (chosen.takes.size() < 2)
        {
            chosen.takes.clear();
            chosen.take = 0;
        }

        return chosen;
    }

    return std::nullopt;
}
