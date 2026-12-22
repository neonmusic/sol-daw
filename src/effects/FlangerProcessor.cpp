#include "FlangerProcessor.h"
#include "SweepEditor.h"

namespace
{
    constexpr float octaves = 2.0f;           // il controllo a 1: il ritardo diventa un quarto (le tacche salgono)
    constexpr double longestMs = 20.0, zeroTimeMs = 6.0;

    juce::NormalisableRange<float> logRange (float low, float high)
    {
        return { low, high,
                 [] (float start, float end, float position) { return start * std::pow (end / start, position); },
                 [] (float start, float end, float value) { return std::log (value / start) / std::log (end / start); },
                 [] (float start, float end, float value) { return juce::jlimit (start, end, value); } };
    }

    // Con il Feedback i picchi risuonano e il volume medio sale: si riporta giù (sqrt (1 - fb²))
    float levelFor (float feedbackAmount) noexcept { return std::sqrt (1.0f - feedbackAmount * feedbackAmount); }
}

FlangerProcessor::FlangerProcessor()
    : SweepEffect ("Flanger", createLayout())
{
    delay = parameters.getRawParameterValue ("delay");
    damp = parameters.getRawParameterValue ("damp");
    feedback = parameters.getRawParameterValue ("feedback");
    throughZero = parameters.getRawParameterValue ("throughZero");
}

juce::AudioProcessorValueTreeState::ParameterLayout FlangerProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;
    addSharedParameters (layout, 1, 0.7f);
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID ("delay", 1), "Delay", logRange (0.1f, 10.0f), 2.0f,
                                                       AudioParameterFloatAttributes().withStringFromValueFunction ([] (float value, int) { return String (value, value < 1.0f ? 2 : 1) + " ms"; })));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID ("damp", 1), "Damp", NormalisableRange<float> (0.0f, 1.0f), 0.3f,
                                                       AudioParameterFloatAttributes().withStringFromValueFunction ([] (float value, int) { return String (roundToInt (value * 100.0f)) + " %"; })));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID ("feedback", 1), "Feedback", NormalisableRange<float> (-0.95f, 0.95f), 0.5f,
                                                       AudioParameterFloatAttributes().withStringFromValueFunction ([] (float value, int)
                                                       {
                                                           const auto amount = roundToInt (value * 100.0f);
                                                           return amount == 0 ? String ("0 %") : (amount > 0 ? "+" : "") + String (amount) + " %";
                                                       })));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID ("throughZero", 1), "Through zero", false));
    return layout;
}

SweepEffect::Look FlangerProcessor::look() const
{
    return { "SOL FLANGER", { "delay", "damp", "feedback" }, { "DELAY", "DAMP", "FEEDBACK" }, "ms DELAY", true };
}

juce::String FlangerProcessor::bigNumber() const
{
    // Con Through zero il ritardo rispetto al pulito: passa per lo zero, prima o dopo
    const auto now = (double) getCoreValue (0, 0);

    if (throughZero->load() > 0.5f)
    {
        const auto relative = now - zeroMs;
        return (relative > 0.05 ? "+" : (relative < -0.05 ? "-" : "")) + juce::String (std::abs (relative), 1);
    }

    return juce::String (now, now < 1.0 ? 2 : 1);
}

juce::String FlangerProcessor::statusText() const
{
    const auto which = (int) parameters.getRawParameterValue ("endless")->load();

    if (which == 1)
        return juce::String::fromUTF8 ("RISE \xe2\x86\x91");

    if (which == 2)
        return juce::String::fromUTF8 ("FALL \xe2\x86\x93");

    return throughZero->load() > 0.5f ? "T. ZERO" : "CLASSIC";
}

float FlangerProcessor::curveDb (float feedbackAmount, float mixAmount, double delayMs, double hz) noexcept
{
    const auto turn = -juce::MathConstants<double>::twoPi * hz * std::abs (delayMs) * 0.001;
    const std::complex<double> late (std::cos (turn), std::sin (turn));
    const auto wet = (double) levelFor (feedbackAmount) * late / (1.0 - (double) feedbackAmount * late);
    const auto dryGain = std::min (1.0, 2.0 * (1.0 - mixAmount)), wetGain = std::min (1.0, 2.0 * mixAmount);
    const auto total = (dryGain + wetGain * wet) / (dryGain + wetGain);
    return (float) juce::Decibels::gainToDecibels (std::abs (total), -120.0);
}

float FlangerProcessor::responseDb (double hz, double value) const
{
    const auto relative = throughZero->load() > 0.5f ? value - zeroMs : value;
    return curveDb (feedback->load(), parameters.getRawParameterValue ("mix")->load(), relative, hz);
}

const std::vector<SweepEffect::StartingPoint>& FlangerProcessor::startingPoints() const
{
    static const std::vector<StartingPoint> points {
        { "Slow Jet",         { { "lfoOn", 1 }, { "shape", 0 }, { "sync", 1 }, { "note", 0 }, { "depth", 0.8f }, { "stereo", 90 }, { "endless", 0 }, { "envOn", 0 },
                                { "delay", 2.5f }, { "damp", 0.2f }, { "feedback", 0.7f }, { "throughZero", 0 }, { "mix", 0.5f } } },
        { "Drum Flange",      { { "lfoOn", 1 }, { "shape", 1 }, { "sync", 1 }, { "note", 3 }, { "depth", 0.6f }, { "stereo", 90 }, { "endless", 0 }, { "envOn", 0 },
                                { "delay", 1.0f }, { "damp", 0.1f }, { "feedback", 0.5f }, { "throughZero", 0 }, { "mix", 0.4f } } },
        { "Through-Zero Jet", { { "lfoOn", 1 }, { "shape", 0 }, { "sync", 1 }, { "note", 1 }, { "depth", 0.7f }, { "stereo", 0 }, { "endless", 0 }, { "envOn", 0 },
                                { "delay", 2.0f }, { "damp", 0.3f }, { "feedback", 0.3f }, { "throughZero", 1 }, { "mix", 0.5f } } },
        { "Endless Fall",     { { "lfoOn", 1 }, { "sync", 1 }, { "note", 1 }, { "depth", 0.8f }, { "stereo", 45 }, { "endless", 2 }, { "envOn", 0 },
                                { "delay", 2.0f }, { "damp", 0.2f }, { "feedback", 0.6f }, { "throughZero", 0 }, { "mix", 0.5f } } },
        { "Subtle Motion",    { { "lfoOn", 1 }, { "shape", 0 }, { "sync", 1 }, { "note", 0 }, { "depth", 0.3f }, { "stereo", 90 }, { "endless", 0 }, { "envOn", 0 },
                                { "delay", 3.0f }, { "damp", 0.4f }, { "feedback", 0.2f }, { "throughZero", 0 }, { "mix", 0.3f } } },
    };

    return points;
}

//==============================================================================

void FlangerProcessor::prepareCores (double newSampleRate, int)
{
    zeroSamples = juce::roundToInt (zeroTimeMs * 0.001 * newSampleRate);
    zeroMs = zeroSamples * 1000.0 / newSampleRate;
    lineSamples = (int) ((zeroTimeMs + longestMs * 2.0) * 0.001 * newSampleRate) + 8;

    for (auto& pair : cores)
        for (auto& core : pair)
            core.line.allocate (lineSamples);

    for (auto& line : dryLines)
        line.allocate (zeroSamples + 8);

    smoothDelay.reset (newSampleRate, 0.05);
    smoothFeedback.reset (newSampleRate, 0.05);
    smoothDamp.reset (newSampleRate, 0.05);
    zeroFade = (float) (1.0 / (0.05 * newSampleRate)); // Through zero entra ed esce in 50 ms
}

void FlangerProcessor::resetCores()
{
    for (auto& pair : cores)
        for (auto& core : pair)
        {
            core.line.clear();
            core.damped = 0.0f;
        }

    for (auto& line : dryLines)
        line.clear();

    smoothDelay.setCurrentAndTargetValue (delay->load());
    smoothFeedback.setCurrentAndTargetValue (feedback->load());
    smoothDamp.setCurrentAndTargetValue (damp->load());
    delayNow = delay->load();
    feedbackNow = feedback->load();
    levelNow = levelFor (feedbackNow);
    zeroTarget = zeroWeight = throughZero->load() > 0.5f ? 1.0f : 0.0f;
    nextSample();
}

void FlangerProcessor::beginBlock()
{
    smoothDelay.setTargetValue (delay->load());
    smoothFeedback.setTargetValue (feedback->load());
    smoothDamp.setTargetValue (damp->load());
    zeroTarget = throughZero->load() > 0.5f ? 1.0f : 0.0f;
}

void FlangerProcessor::nextSample() noexcept
{
    delayNow = smoothDelay.getNextValue();
    feedbackNow = smoothFeedback.getNextValue();
    levelNow = levelFor (feedbackNow);

    // Damp: il passa-basso nel giro del feedback, da 20 kHz (0 %) a 1.5 kHz (100 %)
    const auto cutoff = 20000.0f * std::pow (0.075f, smoothDamp.getNextValue());
    dampNow = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * std::min (cutoff, 0.45f * (float) sampleRate) / (float) sampleRate);

    if (zeroWeight < zeroTarget)
        zeroWeight = std::min (zeroTarget, zeroWeight + zeroFade);
    else if (zeroWeight > zeroTarget)
        zeroWeight = std::max (zeroTarget, zeroWeight - zeroFade);
}

double FlangerProcessor::valueFor (float control) const noexcept
{
    const auto shortest = 2.5 * 1000.0 / sampleRate;

    // Classico: il ritardo si accorcia (le tacche salgono) con il controllo; Through zero: intorno allo zero del
    // pulito (ritardato di zeroMs), prima e dopo
    const auto classic = juce::jlimit (std::max (0.05, shortest), longestMs, (double) delayNow * std::exp2 ((double) (-octaves * control)));

    if (zeroWeight <= 0.0f)
        return classic;

    const auto crossing = juce::jlimit (shortest, zeroMs + longestMs, zeroMs - 1.5 * (double) delayNow * (double) control);
    return classic + (crossing - classic) * (double) zeroWeight;
}

float FlangerProcessor::processCore (int index, int channel, float input, double value) noexcept
{
    auto& core = cores[(size_t) index][(size_t) channel];
    const auto samples = juce::jlimit (2.0f, (float) (core.line.buffer.size() - 4), (float) (value * 0.001 * sampleRate));
    const auto late = core.line.cubic (samples);

    // Il feedback: piegato (non cresce all'infinito) e scurito da Damp
    core.damped += dampNow * (std::tanh (late) - core.damped);
    core.line.push (input + feedbackNow * core.damped);
    return late * levelNow;
}

float FlangerProcessor::alignDry (int channel, float input) noexcept
{
    auto& line = dryLines[(size_t) channel];
    const auto late = line.at (zeroSamples);
    line.push (input);

    if (zeroWeight <= 0.0f)
        return input;

    return input + (late - input) * zeroWeight;
}

int FlangerProcessor::latencyNow() const
{
    return throughZero->load() > 0.5f ? zeroSamples : 0;
}

juce::AudioProcessorEditor* FlangerProcessor::createEditor()
{
    return new SweepEditor (*this);
}
