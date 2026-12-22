#include "TremoloProcessor.h"
#include "MotionEditor.h"

TremoloProcessor::TremoloProcessor()
    : MotionEffect ("Tremolo", createLayout(), Kind::tremolo)
{
    mode = parameters.getRawParameterValue ("mode");
    symmetry = parameters.getRawParameterValue ("symmetry");
    stereo = parameters.getRawParameterValue ("stereo");
}

juce::String TremoloProcessor::modeName (Mode which)
{
    static const std::array<const char*, numModes> names { "Vintage", "Optical", "Hard", "Chop" };
    return names[(size_t) juce::jlimit (0, numModes - 1, (int) which)];
}

juce::AudioProcessorValueTreeState::ParameterLayout TremoloProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;
    addSharedParameters (layout, 10, 0.6f, 20.0f);

    StringArray modes;

    for (int i = 0; i < numModes; ++i)
        modes.add (modeName ((Mode) i));

    layout.add (std::make_unique<AudioParameterChoice> (ParameterID ("mode", 1), "Character", modes, 0));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID ("symmetry", 1), "Symmetry", NormalisableRange<float> (-1.0f, 1.0f), 0.0f,
                                                       AudioParameterFloatAttributes().withStringFromValueFunction ([] (float value, int)
                                                       {
                                                           return String (roundToInt (50.0f + 45.0f * value)) + " %";
                                                       })));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID ("stereo", 1), "Stereo", NormalisableRange<float> (0.0f, 180.0f, 1.0f), 0.0f,
                                                       AudioParameterFloatAttributes().withStringFromValueFunction ([] (float value, int) { return String (roundToInt (value)) + String::fromUTF8 ("\xc2\xb0"); })));
    return layout;
}

const std::vector<MotionEffect::StartingPoint>& TremoloProcessor::startingPoints() const
{
    static const std::vector<StartingPoint> points {
        { "Vintage Amp",     { { "mode", 0 }, { "shape", 0 }, { "sync", 0 }, { "rate", 5.0f }, { "depth", 0.5f }, { "symmetry", 0 }, { "smooth", 0 }, { "stereo", 0 }, { "mix", 1 } } },
        { "Optical Pulse",   { { "mode", 1 }, { "shape", 0 }, { "sync", 1 }, { "note", 10 }, { "depth", 0.7f }, { "symmetry", 0 }, { "smooth", 0 }, { "stereo", 0 }, { "mix", 1 } } },
        { "Hard Gate 1/16",  { { "mode", 2 }, { "shape", 2 }, { "sync", 1 }, { "note", 13 }, { "depth", 1 }, { "symmetry", 0 }, { "smooth", 0 }, { "stereo", 0 }, { "mix", 1 } } },
        { "Chop 1/8",        { { "mode", 3 }, { "shape", 2 }, { "sync", 1 }, { "note", 10 }, { "depth", 1 }, { "symmetry", -0.3f }, { "smooth", 0 }, { "stereo", 0 }, { "mix", 1 } } },
        { "Slow Breath",     { { "mode", 0 }, { "shape", 0 }, { "sync", 1 }, { "note", 2 }, { "depth", 0.4f }, { "symmetry", 0 }, { "smooth", 0.5f }, { "stereo", 0 }, { "mix", 1 } } },
        { "Stereo Pulse",    { { "mode", 1 }, { "shape", 0 }, { "sync", 1 }, { "note", 7 }, { "depth", 0.8f }, { "symmetry", 0 }, { "smooth", 0.2f }, { "stereo", 180 }, { "mix", 1 } } },
    };

    return points;
}

//==============================================================================

void TremoloProcessor::resetState()
{
    for (auto* smoothed : { &smoothDepth, &smoothSymmetry, &smoothStereo })
        smoothed->reset (sampleRate, 0.05);

    smoothDepth.setCurrentAndTargetValue (depth->load());
    smoothSymmetry.setCurrentAndTargetValue (symmetry->load());
    smoothStereo.setCurrentAndTargetValue (stereo->load());
    gains = { 1.0f, 1.0f };
}

void TremoloProcessor::readParameters (double secondsPerCycle)
{
    smoothDepth.setTargetValue (depth->load());
    smoothSymmetry.setTargetValue (symmetry->load());
    smoothStereo.setTargetValue (stereo->load());
    form = juce::jlimit (0, numShapes - 1, (int) shape->load());
    current = (Mode) juce::jlimit (0, numModes - 1, (int) mode->load());

    // Quanto veloce il volume segue: il minimo di ogni carattere (niente scatti) più Smooth (fino a un quarto di giro);
    // Optical torna giù lento, come una fotocellula
    const auto extra = (double) smooth->load() * secondsPerCycle * 0.25;
    const auto coefficient = [this] (double seconds) { return 1.0f - (float) std::exp (-1.0 / (std::max (0.0002, seconds) * sampleRate)); };

    switch (current)
    {
        case Mode::vintage: rise = fall = coefficient (0.004 + extra); break;
        case Mode::optical: rise = coefficient (0.003 + extra); fall = coefficient (0.02 + 0.12 * secondsPerCycle + extra); break;
        case Mode::hard:    rise = fall = coefficient (0.0015 + extra); break;
        case Mode::chop:    rise = fall = coefficient (0.0007 + extra); break;
    }
}

void TremoloProcessor::processFrame (float& left, float& right, double cycles, std::array<float, 2>& shown) noexcept
{
    const auto amount = smoothDepth.getNextValue();
    const auto skew = smoothSymmetry.getNextValue();
    const auto apart = (double) smoothStereo.getNextValue() / 360.0;

    for (size_t c = 0; c < 2; ++c)
    {
        const auto at = cycles + (c == 1 ? apart : 0.0);
        auto target = 1.0f;

        switch (current)
        {
            case Mode::vintage:
            {
                // In dB: morbido all'orecchio, mai del tutto spento
                const auto up = 0.5f + 0.5f * shapeValue (form, at, skew);
                target = juce::Decibels::decibelsToGain (-24.0f * amount * (1.0f - up));
                break;
            }

            case Mode::optical:
            {
                const auto up = 0.5f + 0.5f * shapeValue (form, at, skew);
                target = 1.0f - 0.99f * amount * (1.0f - up);
                break;
            }

            case Mode::hard:
            {
                const auto up = juce::jlimit (0.0f, 1.0f, 0.5f + 2.5f * shapeValue (form, at, skew));
                target = 1.0f - amount * (1.0f - up);
                break;
            }

            case Mode::chop:
            {
                // Acceso per una parte del giro (Symmetry: dal 5 al 95 %), poi spento
                const auto turn = (float) (at - std::floor (at));
                target = turn < 0.5f + 0.45f * skew ? 1.0f : 1.0f - amount;
                break;
            }
        }

        auto& gain = gains[c];
        gain += (target > gain ? rise : fall) * (target - gain);
        shown[c] = gain;
    }

    left *= gains[0];
    right *= gains[1];
}

juce::AudioProcessorEditor* TremoloProcessor::createEditor()
{
    return new MotionEditor (*this);
}
