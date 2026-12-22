#include "SolSamplerVoice.h"

namespace
{
    constexpr double endFadeSeconds = 0.002; // alla fine del tratto il suono sfuma: niente "clic"
    constexpr double minimumLoopSamples = 16.0;
}

// Sul canale 1 la rotella fa ±2 semitoni; sui canali degli effetti (U e D nel Tracker) ±48
double SolSamplerVoice::bendFromWheel (int wheelValue) const
{
    return fxChannel ? NoteChannel::semitonesOf (wheelValue) : (wheelValue - 8192) / 8192.0 * pitchBendRangeSemitones;
}

bool SolSamplerVoice::canPlaySound (juce::SynthesiserSound* sound)
{
    return dynamic_cast<SolSamplerSound*> (sound) != nullptr;
}

SolSamplerVoice::Region SolSamplerVoice::regionFor (const AudioSample& sample) const
{
    const auto length = (double) sample.audio.getNumSamples();

    // Una fetta: da dove comincia a dove comincia la successiva (l'ultima fino alla fine), senza giro
    if (settings.slices != nullptr)
    {
        const auto& slices = *settings.slices;

        if (! juce::isPositiveAndBelow (sliceIndex, (int) slices.size()))
            return { 0.0, 0.0, 0.0, 0.0, false };

        const auto from = (double) slices[(size_t) sliceIndex] * length;
        const auto to = sliceIndex + 1 < (int) slices.size() ? (double) slices[(size_t) sliceIndex + 1] * length : length;
        return { from, std::max (from, to), from, from, false };
    }

    const auto start = juce::jlimit (0.0, length, (double) settings.start * length);
    const auto end = juce::jlimit (start, length, (double) settings.end * length);

    // Il giro sta dentro il tratto che suona; se è troppo corto non si ripete
    const auto loopStart = juce::jlimit (start, end, (double) settings.loopStart * length);
    const auto loopEnd = juce::jlimit (loopStart, end, (double) settings.loopEnd * length);

    return { start, end, loopStart, loopEnd, settings.loop && loopEnd - loopStart >= minimumLoopSamples };
}

void SolSamplerVoice::startNote (int midiNoteNumber, float velocity, juce::SynthesiserSound*, int currentPitchWheelPosition)
{
    playing = settings.sample;

    if (playing == nullptr || playing->audio.getNumSamples() == 0)
    {
        playing = nullptr;
        clearCurrentNote();
        return;
    }

    noteNumber = midiNoteNumber;
    sliceIndex = midiNoteNumber - Slices::firstNote;

    // Un colpo con i suoi effetti: il suo canale dice quali
    hit = {};
    fxChannel = false;

    for (int channel = NoteChannel::firstFx; channel <= NoteChannel::lastFx && channelStates != nullptr; ++channel)
    {
        if (isPlayingChannel (channel))
        {
            hit = (*channelStates)[(size_t) channel];
            fxChannel = true;
            break;
        }
    }

    crusher.reset (hit.crush);
    const auto region = regionFor (*playing);

    if (region.end - region.start < 1.0) // fuori dalle fette, o un tratto vuoto
    {
        playing = nullptr;
        clearCurrentNote();
        return;
    }

    pitchBendSemitones = bendFromWheel (currentPitchWheelPosition);
    const auto skip = (region.end - region.start) * (double) hit.offset; // O: da un punto del suono
    position = reversed() ? region.end - 1.0 - skip : region.start + skip;
    velocityGain = 1.0f - settings.velocityAmount * (1.0f - velocity);
    startVelocity = std::max (1.0f / 127.0f, velocity);
    pressureNow = pressureTarget = 1.0f;
    keyReleased = false;
    updateStep();

    ic1 = {};
    ic2 = {};
    updateFilter();

    adsr.setSampleRate (getSampleRate());
    adsr.setParameters (settings.envelope);
    adsr.noteOn();
}

void SolSamplerVoice::stopNote (float, bool allowTailOff)
{
    if (! allowTailOff)
    {
        finish();
        return;
    }

    keyReleased = true;

    // "Un colpo" e le fette con "Fino alla fine" arrivano comunque alla fine; le altre si spengono col Rilascio
    const auto toTheEnd = settings.slices != nullptr ? settings.sliceToEnd : settings.oneShot;

    if (! toTheEnd)
        adsr.noteOff();
}

void SolSamplerVoice::finish()
{
    adsr.reset();
    playing = nullptr;
    clearCurrentNote();
}

void SolSamplerVoice::pitchWheelMoved (int newPitchWheelValue)
{
    pitchBendSemitones = bendFromWheel (newPitchWheelValue);
    updateStep();
}

void SolSamplerVoice::updateStep()
{
    if (playing == nullptr)
        return;

    // Nel modo Fette il tasto sceglie la fetta, non l'altezza
    const auto keyShift = settings.slices != nullptr ? 0.0 : (double) (noteNumber - settings.rootNote);
    const auto semitones = keyShift + settings.tuneSemitones + pitchBendSemitones;
    step = std::pow (2.0, semitones / 12.0) * playing->sampleRate / getSampleRate();
}

void SolSamplerVoice::updateFilter()
{
    const auto rate = getSampleRate() > 0.0 ? getSampleRate() : 44100.0;
    const auto cutoff = juce::jlimit (20.0, rate * 0.45, (double) std::min (settings.cutoff, hit.tone < 1.0f ? NoteChannel::cutoffFor (hit.tone) : 20000.0f));
    const auto q = 0.707 + (double) settings.resonance * 11.3; // da morbido (0,7) a molto risonante (12)

    filterG = (float) std::tan (juce::MathConstants<double>::pi * cutoff / rate);
    filterK = (float) (1.0 / q);
}

float SolSamplerVoice::getPosition() const
{
    if (playing == nullptr || ! isVoiceActive())
        return -1.0f;

    return (float) (position / playing->audio.getNumSamples());
}

void SolSamplerVoice::aftertouchChanged (int newAftertouchValue)
{
    pressureTarget = juce::jlimit (0.0f, 4.0f, (float) newAftertouchValue / 127.0f / startVelocity);
}

void SolSamplerVoice::renderNextBlock (juce::AudioBuffer<float>& outputBuffer, int startSample, int numSamples)
{
    if (playing == nullptr)
        return;

    // I valori cambiati mentre la nota suona (manopole) valgono da subito
    adsr.setParameters (settings.envelope);
    updateStep();
    updateFilter();

    const auto& audio = playing->audio;
    const auto length = audio.getNumSamples();
    const auto region = regionFor (*playing);
    const auto loopLength = region.loopEnd - region.loopStart;
    const auto loopsNow = region.loops && ! settings.oneShot;
    const auto fadeLength = endFadeSeconds * getSampleRate();
    const auto bypassFilter = settings.cutoff >= 19900.0f && settings.resonance <= 0.0f && hit.tone >= 1.0f;
    const auto backwards = reversed();
    const auto panLeft = hit.panned && hit.pan > 0.0f ? 1.0f - hit.pan : 1.0f;   // P: a bilanciamento, come nel mixer
    const auto panRight = hit.panned && hit.pan < 0.0f ? 1.0f + hit.pan : 1.0f;
    const auto outputs = std::min (outputBuffer.getNumChannels(), 2);
    const auto a1 = 1.0f / (1.0f + filterG * (filterG + filterK));

    for (int i = 0; i < numSamples; ++i)
    {
        // Il giro: arrivato in fondo riparte dall'inizio del giro (al contrario: dalla fine)
        if (loopsNow)
        {
            if (! backwards && position >= region.loopEnd)
                position -= loopLength;
            else if (backwards && position < region.loopStart)
                position += loopLength;
        }

        const auto distanceToEnd = backwards ? position - region.start : region.end - position;

        if (distanceToEnd <= 0.0)
        {
            finish();
            return;
        }

        const auto envelope = adsr.getNextSample();

        if (! adsr.isActive())
        {
            finish();
            return;
        }

        pressureNow += (pressureTarget - pressureNow) * 0.002f;
        auto gain = envelope * velocityGain * pressureNow;

        if (! loopsNow && distanceToEnd / step < fadeLength)
            gain *= (float) (distanceToEnd / step / fadeLength);

        std::array<float, 2> values {};

        for (int channel = 0; channel < 2; ++channel)
        {
            auto value = AudioSample::valueAt (audio.getReadPointer (channel), length, position);

            if (! bypassFilter)
            {
                // Passa-basso a variabili di stato (Zavalishin/Cytomic)
                const auto v3 = value - ic2[(size_t) channel];
                const auto v1 = a1 * ic1[(size_t) channel] + filterG * a1 * v3;
                const auto v2 = ic2[(size_t) channel] + filterG * v1;
                ic1[(size_t) channel] = 2.0f * v1 - ic1[(size_t) channel];
                ic2[(size_t) channel] = 2.0f * v2 - ic2[(size_t) channel];
                value = v2;
            }

            values[(size_t) channel] = value * gain;
        }

        crusher.process (values[0], values[1]);

        if (outputs == 1)
            outputBuffer.addSample (0, startSample + i, values[0]);
        else if (outputs == 2)
        {
            outputBuffer.addSample (0, startSample + i, values[0] * panLeft);
            outputBuffer.addSample (1, startSample + i, values[1] * panRight);
        }

        position += backwards ? -step : step;
    }
}
