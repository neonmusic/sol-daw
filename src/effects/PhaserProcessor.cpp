#include "PhaserProcessor.h"
#include "SweepEditor.h"

namespace
{
    constexpr float octaves = 3.0f; // il controllo a 1: tre ottave sopra il Center

    juce::NormalisableRange<float> logRange (float low, float high)
    {
        return { low, high,
                 [] (float start, float end, float position) { return start * std::pow (end / start, position); },
                 [] (float start, float end, float value) { return std::log (value / start) / std::log (end / start); },
                 [] (float start, float end, float value) { return juce::jlimit (start, end, value); } };
    }

    // Con il Feedback le tacche risuonano e il volume medio sale: si riporta giù (sqrt (1 - fb²))
    float levelFor (float feedbackAmount) noexcept { return std::sqrt (1.0f - feedbackAmount * feedbackAmount); }
}

PhaserProcessor::PhaserProcessor()
    : SweepEffect ("Phaser", createLayout())
{
    center = parameters.getRawParameterValue ("center");
    notches = parameters.getRawParameterValue ("notches");
    feedback = parameters.getRawParameterValue ("feedback");
}

juce::AudioProcessorValueTreeState::ParameterLayout PhaserProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;
    addSharedParameters (layout, 2, 0.7f);
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID ("center", 1), "Center", logRange (50.0f, 5000.0f), 800.0f,
                                                       AudioParameterFloatAttributes().withStringFromValueFunction ([] (float value, int) { return EqFilters::hzText (value); })));
    layout.add (std::make_unique<AudioParameterInt> (ParameterID ("notches", 1), "Notches", 1, maxNotches, 4));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID ("feedback", 1), "Feedback", NormalisableRange<float> (-0.9f, 0.9f), 0.5f,
                                                       AudioParameterFloatAttributes().withStringFromValueFunction ([] (float value, int)
                                                       {
                                                           const auto amount = roundToInt (value * 100.0f);
                                                           return amount == 0 ? String ("0 %") : (amount > 0 ? "+" : "") + String (amount) + " %";
                                                       })));
    return layout;
}

SweepEffect::Look PhaserProcessor::look() const
{
    return { "SOL PHASER", { "center", "notches", "feedback" }, { "CENTER", "NOTCHES", "FEEDBACK" }, "NOTCHES", false };
}

juce::String PhaserProcessor::bigNumber() const
{
    return juce::String ((int) notches->load());
}

juce::String PhaserProcessor::statusText() const
{
    const auto which = (int) parameters.getRawParameterValue ("endless")->load();

    if (which == 1)
        return juce::String::fromUTF8 ("RISE \xe2\x86\x91");

    if (which == 2)
        return juce::String::fromUTF8 ("FALL \xe2\x86\x93");

    return EqFilters::hzText (getCoreValue (0, 0));
}

float PhaserProcessor::curveDb (int count, float feedbackAmount, float mixAmount, double centerHz, double hz, double sampleRate) noexcept
{
    // Gli allpass come li fa il suono: (a + z^-1) / (1 + a z^-1), 2 per tacca; il feedback ha un campione di ritardo
    const auto stages = 2 * juce::jlimit (1, maxNotches, count);
    const auto t = std::tan (juce::MathConstants<double>::pi * juce::jlimit (20.0, 0.45 * sampleRate, centerHz) / sampleRate);
    const auto a = (t - 1.0) / (t + 1.0);
    const auto omega = juce::MathConstants<double>::twoPi * std::min (hz, 0.5 * sampleRate) / sampleRate;
    const std::complex<double> back (std::cos (omega), -std::sin (omega));
    const auto pass = std::pow ((a + back) / (1.0 + a * back), stages);
    const auto wet = (double) levelFor (feedbackAmount) * pass / (1.0 - (double) feedbackAmount * pass * back);
    const auto dryGain = std::min (1.0, 2.0 * (1.0 - mixAmount)), wetGain = std::min (1.0, 2.0 * mixAmount);
    const auto total = (dryGain + wetGain * wet) / (dryGain + wetGain);
    return (float) juce::Decibels::gainToDecibels (std::abs (total), -120.0);
}

float PhaserProcessor::responseDb (double hz, double value) const
{
    return curveDb ((int) notches->load(), feedback->load(), parameters.getRawParameterValue ("mix")->load(), value, hz, sampleRate);
}

const std::vector<SweepEffect::StartingPoint>& PhaserProcessor::startingPoints() const
{
    static const std::vector<StartingPoint> points {
        { "70s Phaser",    { { "lfoOn", 1 }, { "shape", 0 }, { "sync", 0 }, { "rate", 0.4f }, { "depth", 0.8f }, { "stereo", 0 }, { "endless", 0 }, { "envOn", 0 },
                             { "center", 700 }, { "notches", 2 }, { "feedback", 0.3f }, { "mix", 0.5f }, { "warmth", 0.6f } } },
        { "Funky Guitar",  { { "lfoOn", 1 }, { "shape", 1 }, { "sync", 1 }, { "note", 7 }, { "depth", 0.6f }, { "stereo", 45 }, { "endless", 0 }, { "envOn", 0 },
                             { "center", 1000 }, { "notches", 4 }, { "feedback", 0.6f }, { "mix", 0.5f }, { "warmth", 0.3f } } },
        { "Subtle Motion", { { "lfoOn", 1 }, { "shape", 0 }, { "sync", 1 }, { "note", 0 }, { "depth", 0.35f }, { "stereo", 90 }, { "endless", 0 }, { "envOn", 0 },
                             { "center", 900 }, { "notches", 2 }, { "feedback", 0.1f }, { "mix", 0.35f }, { "warmth", 0.3f } } },
        { "Endless Rise",  { { "lfoOn", 1 }, { "sync", 1 }, { "note", 1 }, { "depth", 0.8f }, { "stereo", 45 }, { "endless", 1 }, { "envOn", 0 },
                             { "center", 800 }, { "notches", 4 }, { "feedback", 0.5f }, { "mix", 0.5f }, { "warmth", 0.3f } } },
        { "Wide Synth",    { { "lfoOn", 1 }, { "shape", 0 }, { "sync", 1 }, { "note", 2 }, { "depth", 0.6f }, { "stereo", 180 }, { "endless", 0 }, { "envOn", 0 },
                             { "center", 1200 }, { "notches", 3 }, { "feedback", 0.35f }, { "mix", 0.5f }, { "warmth", 0.3f } } },
    };

    return points;
}

//==============================================================================

void PhaserProcessor::prepareCores (double newSampleRate, int)
{
    smoothCenter.reset (newSampleRate, 0.05);
    smoothFeedback.reset (newSampleRate, 0.05);
    fadeStep = (float) (1.0 / (0.03 * newSampleRate)); // le tacche cambiano in 30 ms
}

void PhaserProcessor::resetCores()
{
    for (auto& pair : cores)
        for (auto& core : pair)
            core = {};

    smoothCenter.setCurrentAndTargetValue (center->load());
    smoothFeedback.setCurrentAndTargetValue (feedback->load());
    centerNow = center->load();
    feedbackNow = feedback->load();
    levelNow = levelFor (feedbackNow);
    notchesNow = notchesBefore = juce::jlimit (1, maxNotches, (int) notches->load());
    tapFade = 1.0f;
}

void PhaserProcessor::beginBlock()
{
    smoothCenter.setTargetValue (center->load());
    smoothFeedback.setTargetValue (feedback->load());
    const auto count = juce::jlimit (1, maxNotches, (int) notches->load());

    if (count != notchesNow)
    {
        notchesBefore = notchesNow;
        notchesNow = count;
        tapFade = 0.0f;
    }
}

void PhaserProcessor::nextSample() noexcept
{
    centerNow = smoothCenter.getNextValue();
    feedbackNow = smoothFeedback.getNextValue();
    levelNow = levelFor (feedbackNow);
    tapFade = std::min (1.0f, tapFade + fadeStep);
}

double PhaserProcessor::valueFor (float control) const noexcept
{
    return juce::jlimit (20.0, 0.45 * sampleRate, (double) centerNow * std::exp2 ((double) (octaves * control)));
}

float PhaserProcessor::processCore (int index, int channel, float input, double value) noexcept
{
    auto& core = cores[(size_t) index][(size_t) channel];
    const auto t = (float) std::tan (juce::MathConstants<double>::pi * value / sampleRate);
    const auto a = (t - 1.0f) / (t + 1.0f);

    // Il feedback, piegato (non cresce all'infinito); poi tutti gli allpass, le uscite dopo ogni coppia
    auto v = input + feedbackNow * std::tanh (core.last);
    auto now = 0.0f, before = 0.0f;

    for (int s = 0; s < maxStages; ++s)
    {
        auto& memory = core.memory[(size_t) s];
        const auto y = a * v + memory;
        memory = v - a * y;
        v = y;

        if (s == 2 * notchesNow - 1)
            now = v;

        if (s == 2 * notchesBefore - 1)
            before = v;
    }

    const auto out = before + (now - before) * tapFade;
    core.last = out;
    return out * levelNow;
}

juce::AudioProcessorEditor* PhaserProcessor::createEditor()
{
    return new SweepEditor (*this);
}
