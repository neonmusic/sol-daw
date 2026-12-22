#include "AutopanProcessor.h"
#include "MotionEditor.h"

namespace
{
    constexpr std::array<float, AutopanProcessor::numSteps> alternate { -1, 1, -1, 1, -1, 1, -1, 1, -1, 1, -1, 1, -1, 1, -1, 1 };
}

AutopanProcessor::AutopanProcessor()
    : MotionEffect ("Autopan", createLayout(), Kind::autopan)
{
    width = parameters.getRawParameterValue ("width");
    pattern = parameters.getRawParameterValue ("pattern");

    for (int i = 0; i < numSteps; ++i)
        steps[(size_t) i] = parameters.getRawParameterValue ("step" + juce::String (i + 1));
}

juce::AudioProcessorValueTreeState::ParameterLayout AutopanProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;
    addSharedParameters (layout, 2, 0.8f, 20.0f);
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID ("width", 1), "Width", NormalisableRange<float> (0.0f, 1.0f), 1.0f,
                                                       AudioParameterFloatAttributes().withStringFromValueFunction ([] (float value, int) { return String (roundToInt (value * 100.0f)) + " %"; })));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID ("pattern", 1), "Pattern", false));

    for (int i = 0; i < numSteps; ++i)
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID ("step" + String (i + 1), 1), "Step " + String (i + 1), NormalisableRange<float> (-1.0f, 1.0f),
                                                           alternate[(size_t) i],
                                                           AudioParameterFloatAttributes().withStringFromValueFunction ([] (float value, int)
                                                           {
                                                               const auto amount = roundToInt (std::abs (value) * 100.0f);
                                                               return amount == 0 ? String ("C") : String (amount) + (value < 0.0f ? "L" : "R");
                                                           })));
    return layout;
}

const std::vector<std::pair<juce::String, std::array<float, AutopanProcessor::numSteps>>>& AutopanProcessor::patterns()
{
    static const std::vector<std::pair<juce::String, std::array<float, numSteps>>> list {
        { "L/R alternate",      alternate },
        { "Two left, one right", { -1, -1, 1, -1, -1, 1, -1, -1, 1, -1, -1, 1, -1, -1, 1, 1 } },
        { "Quarters",           { -1, -1, -1, -1, 1, 1, 1, 1, -1, -1, -1, -1, 1, 1, 1, 1 } },
        { "Eighths",            { -1, -1, 1, 1, -1, -1, 1, 1, -1, -1, 1, 1, -1, -1, 1, 1 } },
        { "Left, centre, right", { -1, 0, 1, 0, -1, 0, 1, 0, -1, 0, 1, 0, -1, 0, 1, 0 } },
        { "Walk across",        { -1, -0.75f, -0.5f, -0.25f, 0, 0.25f, 0.5f, 0.75f, 1, 0.75f, 0.5f, 0.25f, 0, -0.25f, -0.5f, -0.75f } },
    };

    return list;
}

void AutopanProcessor::setSteps (const std::array<float, numSteps>& positions)
{
    for (int i = 0; i < numSteps; ++i)
        if (auto* parameter = parameters.getParameter ("step" + juce::String (i + 1)))
        {
            parameter->beginChangeGesture();
            parameter->setValueNotifyingHost (parameter->convertTo0to1 (positions[(size_t) i]));
            parameter->endChangeGesture();
        }
}

const std::vector<MotionEffect::StartingPoint>& AutopanProcessor::startingPoints() const
{
    static const std::vector<StartingPoint> points = []
    {
        const auto withSteps = [] (std::vector<std::pair<juce::String, float>> values, const std::array<float, numSteps>& positions)
        {
            for (int i = 0; i < numSteps; ++i)
                values.push_back ({ "step" + juce::String (i + 1), positions[(size_t) i] });

            return values;
        };

        return std::vector<StartingPoint> {
            { "Gentle Drift",        { { "pattern", 0 }, { "shape", 0 }, { "sync", 1 }, { "note", 1 }, { "depth", 0.5f }, { "width", 1 }, { "smooth", 0 }, { "phase", 0 }, { "mix", 1 } } },
            { "L/R Ping",            withSteps ({ { "pattern", 1 }, { "sync", 1 }, { "note", 10 }, { "depth", 1 }, { "width", 0.6f }, { "smooth", 0.1f }, { "phase", 0 }, { "mix", 1 } },
                                                patterns()[0].second) },
            { "Two Left One Right",  withSteps ({ { "pattern", 1 }, { "sync", 1 }, { "note", 13 }, { "depth", 0.9f }, { "width", 0.5f }, { "smooth", 0.1f }, { "phase", 0 }, { "mix", 1 } },
                                                patterns()[1].second) },
            { "Wide Circle",         { { "pattern", 0 }, { "shape", 0 }, { "sync", 1 }, { "note", 2 }, { "depth", 1 }, { "width", 1 }, { "smooth", 0 }, { "phase", 0 }, { "mix", 1 } } },
            { "Random Space",        { { "pattern", 0 }, { "shape", 3 }, { "sync", 1 }, { "note", 4 }, { "depth", 0.7f }, { "width", 0.8f }, { "smooth", 0.5f }, { "phase", 0 }, { "mix", 1 } } },
        };
    }();

    return points;
}

//==============================================================================

void AutopanProcessor::resetState()
{
    smoothDepth.reset (sampleRate, 0.05);
    smoothWidth.reset (sampleRate, 0.05);
    smoothDepth.setCurrentAndTargetValue (depth->load());
    smoothWidth.setCurrentAndTargetValue (width->load());
    position = 0.0f;
    currentStep.store (0);
}

void AutopanProcessor::readParameters (double secondsPerCycle)
{
    smoothDepth.setTargetValue (depth->load());
    smoothWidth.setTargetValue (width->load());
    form = juce::jlimit (0, numShapes - 1, (int) shape->load());
    usePattern = pattern->load() > 0.5f;

    for (size_t i = 0; i < stepValues.size(); ++i)
        stepValues[i] = steps[i]->load();

    // Smooth: da 1 ms (niente scatti) a metà di un giro (o di un passo)
    const auto time = std::max (0.001, (double) smooth->load() * secondsPerCycle * 0.5);
    follow = 1.0f - (float) std::exp (-1.0 / (time * sampleRate));
}

void AutopanProcessor::processFrame (float& left, float& right, double cycles, std::array<float, 2>& shown) noexcept
{
    float target = 0.0f;

    if (usePattern)
    {
        const auto step = (((int) (juce::int64) std::floor (cycles)) % numSteps + numSteps) % numSteps;
        currentStep.store (step, std::memory_order_relaxed);
        target = stepValues[(size_t) step];
    }
    else
    {
        target = shapeValue (form, cycles);
    }

    position += follow * (smoothDepth.getNextValue() * target - position);

    // Il centro e i lati: il centro va dove deve (potenza costante), i lati si stringono andando verso un bordo
    const auto middle = 0.5f * (left + right);
    const auto side = 0.5f * (left - right) * smoothWidth.getNextValue() * (1.0f - std::abs (position));
    const auto angle = (position + 1.0f) * juce::MathConstants<float>::pi * 0.25f;
    left = middle * juce::MathConstants<float>::sqrt2 * std::cos (angle) + side;
    right = middle * juce::MathConstants<float>::sqrt2 * std::sin (angle) - side;
    shown = { position, position };
}

juce::AudioProcessorEditor* AutopanProcessor::createEditor()
{
    return new MotionEditor (*this);
}
