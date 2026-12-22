#include "NoteChannel.h"

namespace NoteChannel
{
    namespace
    {
        int toController (float value) { return juce::jlimit (0, 127, juce::roundToInt (value * 127.0f)); }
        float fromController (int value) { return (float) value / 127.0f; }
    }

    bool isFxChannel (int channel)
    {
        return channel >= firstFx && channel <= lastFx;
    }

    bool read (States& states, const juce::MidiMessage& message)
    {
        const auto channel = message.getChannel();

        if (! isFxChannel (channel))
            return false;

        auto& state = states[(size_t) channel];

        if (message.isPitchWheel())
        {
            state.bend = semitonesOf (message.getPitchWheelValue());
            return true;
        }

        if (! message.isController())
            return false;

        const auto value = message.getControllerValue();

        switch (message.getControllerNumber())
        {
            case reverseCc: state.reverse = value >= 64; return true;
            case offsetCc:  state.offset = fromController (value); return true;
            case panCc:     state.panned = value > 0; state.pan = value > 0 ? (float) (value - 64) / 63.0f : 0.0f; return true;
            case toneCc:    state.tone = fromController (value); return true;
            case crushCc:   state.crush = fromController (value); return true;
            default:        return false;
        }
    }

    int wheelFor (double semitones)
    {
        return juce::jlimit (0, 16383, juce::roundToInt (8192.0 + semitones / bendRange * 8192.0));
    }

    double semitonesOf (int wheelValue)
    {
        return (wheelValue - 8192) / 8192.0 * bendRange;
    }

    void Crusher::process (float& left, float& right)
    {
        if (amount <= 0.0f)
            return;

        if (--count < 0)
        {
            const auto levels = std::pow (2.0f, 12.0f - 9.0f * amount);
            count = (int) (amount * 11.0f);
            heldLeft = std::round (left * levels) / levels;
            heldRight = std::round (right * levels) / levels;
        }

        left = heldLeft;
        right = heldRight;
    }

    float cutoffFor (float tone)
    {
        return 120.0f * std::pow (20000.0f / 120.0f, juce::jlimit (0.0f, 1.0f, tone));
    }

    void sendHit (juce::MidiBuffer& output, int channel, const NoteHit& hit, int sample)
    {
        output.addEvent (juce::MidiMessage::controllerEvent (channel, reverseCc, hit.reverse ? 127 : 0), sample);
        output.addEvent (juce::MidiMessage::controllerEvent (channel, offsetCc, toController (hit.offset)), sample);
        output.addEvent (juce::MidiMessage::controllerEvent (channel, panCc, hit.panned ? juce::jlimit (1, 127, 64 + juce::roundToInt (hit.pan * 63.0f)) : 0), sample);
        output.addEvent (juce::MidiMessage::controllerEvent (channel, toneCc, toController (hit.tone)), sample);
        output.addEvent (juce::MidiMessage::controllerEvent (channel, crushCc, toController (hit.crush)), sample);
        output.addEvent (juce::MidiMessage::pitchWheel (channel, wheelFor (hit.bendFrom)), sample);
    }
}
