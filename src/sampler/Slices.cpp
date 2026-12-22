#include "Slices.h"
#include "../Onsets.h"

namespace Slices
{

namespace
{
    constexpr float minimumGap = 0.0005f; // due fette non possono essere più vicine di così
    constexpr int beatsPerBar = 4;
}

List tidy (List slices)
{
    for (auto& slice : slices)
        slice = juce::jlimit (0.0f, 1.0f, slice);

    slices.push_back (0.0f);
    std::sort (slices.begin(), slices.end());

    List result;

    for (auto slice : slices)
        if (slice < 1.0f - minimumGap && (result.empty() || slice - result.back() >= minimumGap))
            result.push_back (slice);

    if (result.size() > (size_t) maxSlices)
        result.resize ((size_t) maxSlices);

    return result;
}

List equal (int count)
{
    List slices;

    for (int i = 0; i < juce::jlimit (1, maxSlices, count); ++i)
        slices.push_back ((float) i / (float) juce::jlimit (1, maxSlices, count));

    return slices;
}

List fromOnsets (const AudioSample& sample, float sensitivity)
{
    const auto length = sample.audio.getNumSamples();

    if (length == 0)
        return { 0.0f };

    auto onsets = Onsets::find (sample.audio, sample.sampleRate, sensitivity);

    // Troppi colpi: restano i più netti (la prima fetta, a 0, c'è sempre)
    if (onsets.size() > (size_t) maxSlices - 1)
    {
        std::sort (onsets.begin(), onsets.end(), [] (const auto& a, const auto& b) { return a.strength > b.strength; });
        onsets.resize ((size_t) maxSlices - 1);
    }

    List slices;

    for (const auto& onset : onsets)
        if (onset.sample > (int) (0.02 * sample.sampleRate)) // un colpo proprio all'inizio è la prima fetta
            slices.push_back ((float) onset.sample / (float) length);

    return tidy (std::move (slices));
}

juce::String toText (const List& slices)
{
    juce::StringArray parts;

    for (auto slice : slices)
        parts.add (juce::String (slice, 6));

    return parts.joinIntoString (" ");
}

List fromText (const juce::String& text)
{
    List slices;

    for (const auto& part : juce::StringArray::fromTokens (text, " ", {}))
        if (part.isNotEmpty())
            slices.push_back (part.getFloatValue());

    return tidy (std::move (slices));
}

Clip makeClip (const List& slices, double sampleSeconds, double bpm, const juce::String& name)
{
    const auto totalBeats = sampleSeconds * bpm / 60.0;

    Clip clip;
    clip.id = newClipId();
    clip.name = name;
    clip.length = std::max ((double) beatsPerBar, std::ceil (totalBeats / beatsPerBar - 1.0e-9) * beatsPerBar);
    clip.loopLength = clip.length;
    clip.showInTracker = true;

    for (size_t i = 0; i < slices.size(); ++i)
    {
        MidiNote note;
        note.pitch = firstNote + (int) i;
        note.start = slices[i] * totalBeats;
        note.length = std::max (1.0 / 64.0, (i + 1 < slices.size() ? slices[i + 1] * totalBeats : totalBeats) - note.start);
        note.velocity = 100;
        note.trackerColumn = 0;
        clip.notes.push_back (note);
    }

    return clip;
}

}
