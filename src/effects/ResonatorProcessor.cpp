#include "ResonatorProcessor.h"
#include "ResonatorEditor.h"
#include <complex>

namespace
{
    using Mode = ResonatorProcessor::Mode;
    using Object = ResonatorProcessor::Object;

    constexpr auto notesProperty = "notesTrack";   // la traccia MIDI che accorda il Resonator

    juce::String percent (float value, int) { return juce::String (juce::roundToInt (value * 100.0f)) + " %"; }

    juce::String seconds (float value, int)
    {
        return value >= 1.0f ? juce::String (value, 1) + " s" : juce::String (juce::roundToInt (value * 1000.0f)) + " ms";
    }

    juce::NormalisableRange<float> logRange (float low, float high)
    {
        return { low, high,
                 [] (float start, float end, float position) { return start * std::pow (end / start, position); },
                 [] (float start, float end, float value) { return std::log (value / start) / std::log (end / start); },
                 [] (float start, float end, float value) { return juce::jlimit (start, end, value); } };
    }

    float hzOf (float note) noexcept { return 440.0f * std::pow (2.0f, (note - 69.0f) / 12.0f); }

    // Sopra -1 dB il suono si piega piano, non supera mai 0 dB
    float protect (float x) noexcept
    {
        const auto size = std::abs (x);
        return size <= 0.9f ? x : std::copysign (0.9f + 0.1f * std::tanh ((size - 0.9f) / 0.1f), x);
    }

    // I gradi delle scale, dalla tonica
    const std::array<std::vector<int>, ResonatorProcessor::numScales>& scaleSteps()
    {
        static const std::array<std::vector<int>, ResonatorProcessor::numScales> steps {
            std::vector<int> { 0, 2, 4, 5, 7, 9, 11 }, { 0, 2, 3, 5, 7, 8, 10 }, { 0, 2, 3, 5, 7, 9, 10 }, { 0, 2, 3, 5, 7, 8, 11 },
            { 0, 2, 4, 7, 9 }, { 0, 3, 5, 7, 10 }, { 0, 4, 7 }, { 0, 3, 7 }, { 0, 7 }, { 0 }, { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 } };
        return steps;
    }

    // Unison: le corde un poco stonate fra loro (in centesimi), così non suonano come una sola
    constexpr std::array<float, ResonatorProcessor::numStrings> unisonCents { 0.0f, -5.0f, 5.0f, -9.0f, 9.0f };
}

ResonatorProcessor::ResonatorProcessor()
    : SolEffect ("Resonator", createLayout())
{
    const auto get = [this] (const char* id) { return parameters.getRawParameterValue (id); };
    mode = get ("mode");
    root = get ("root");
    chord = get ("chord");
    decay = get ("decay");
    bright = get ("bright");
    pluck = get ("pluck");
    spread = get ("spread");
    object = get ("object");
    tune = get ("tune");
    bodyDecay = get ("bodyDecay");
    material = get ("material");
    hit = get ("hit");
    inharm = get ("inharm");
    key = get ("key");
    scale = get ("scale");
    spectralDecay = get ("spectralDecay");
    focus = get ("focus");
    shimmer = get ("shimmer");
    blur = get ("blur");
    freeze = get ("freeze");
    inputCut = get ("inputCut");
    mix = get ("mix");
    width = get ("width");
    output = get ("output");
}

juce::String ResonatorProcessor::modeName (Mode which)
{
    static const std::array<const char*, numModes> names { "Strings", "Body", "Spectral" };
    return names[(size_t) juce::jlimit (0, numModes - 1, (int) which)];
}

juce::String ResonatorProcessor::objectName (Object which)
{
    static const std::array<const char*, numObjects> names { "Beam", "Marimba", "String", "Membrane", "Plate", "Pipe", "Tube" };
    return names[(size_t) juce::jlimit (0, numObjects - 1, (int) which)];
}

juce::String ResonatorProcessor::chordName (int which)
{
    static const std::array<const char*, numChords> names { "Unison", "Octaves", "Fifths", "Major", "Minor", "Sus4", "Major 7", "Minor 7" };
    return names[(size_t) juce::jlimit (0, numChords - 1, which)];
}

juce::String ResonatorProcessor::scaleName (int which)
{
    static const std::array<const char*, numScales> names { "Major", "Minor", "Dorian", "Harmonic minor", "Penta major", "Penta minor",
                                                            "Major chord", "Minor chord", "Fifths", "Octaves", "Chromatic" };
    return names[(size_t) juce::jlimit (0, numScales - 1, which)];
}

juce::String ResonatorProcessor::noteName (int note)
{
    return juce::MidiMessage::getMidiNoteName (note, true, true, 3);
}

const std::array<int, ResonatorProcessor::numStrings>& ResonatorProcessor::chordIntervals (int which)
{
    static const std::array<std::array<int, numStrings>, numChords> intervals { {
        { 0, 0, 0, 0, 0 }, { -12, 0, 12, 24, 36 }, { 0, 7, 12, 19, 26 }, { 0, 4, 7, 12, 16 },
        { 0, 3, 7, 12, 15 }, { 0, 5, 7, 12, 17 }, { 0, 4, 7, 11, 14 }, { 0, 3, 7, 10, 14 } } };
    return intervals[(size_t) juce::jlimit (0, numChords - 1, which)];
}

std::vector<float> ResonatorProcessor::objectRatios (Object which)
{
    std::vector<float> ratios;

    switch (which)
    {
        case Object::beam:
        case Object::marimba:
        {
            // La barra libera ai due capi: (beta_n / beta_1)^2; la marimba ha i primi tre accordati 1 : 4 : 10
            const std::array<double, 4> first { 4.7300, 7.8532, 10.9956, 14.1372 };

            for (int k = 0; k < maxBodyModes; ++k)
            {
                const auto beta = k < 4 ? first[(size_t) k] : (2.0 * k + 3.0) * juce::MathConstants<double>::pi / 2.0;
                ratios.push_back ((float) std::pow (beta / first[0], 2.0));
            }

            if (which == Object::marimba)
            {
                const auto stretch = 10.0f / ratios[2];
                ratios[1] = 4.0f;

                for (size_t k = 2; k < ratios.size(); ++k)
                    ratios[k] *= stretch;
            }

            break;
        }

        case Object::membrane:
            // Gli zeri delle funzioni di Bessel, divisi per il primo
            ratios = { 1.000f, 1.594f, 2.136f, 2.296f, 2.653f, 2.918f, 3.156f, 3.501f, 3.600f, 3.652f, 4.060f, 4.154f,
                       4.480f, 4.601f, 4.832f, 4.903f, 5.131f, 5.412f, 5.553f, 5.650f, 5.871f, 5.977f, 6.020f, 6.153f };
            break;

        case Object::plate:
        {
            for (int k = 0; k < maxBodyModes; ++k)
            {
                const auto [m, n] = plateShape (k);
                ratios.push_back (((float) (m * m) + 1.9f * (float) (n * n)) / 2.9f);
            }

            break;
        }

        case Object::pipe:
            for (int k = 0; k < maxBodyModes; ++k)
                ratios.push_back ((float) (2 * k + 1));   // chiuso da una parte: solo i dispari

            break;

        case Object::string:
        case Object::tube:
            for (int k = 0; k < maxBodyModes; ++k)
                ratios.push_back ((float) (k + 1));

            break;
    }

    return ratios;
}

std::pair<int, int> ResonatorProcessor::plateShape (int which)
{
    // I modi di una lastra appoggiata (larga 1, alta 1/1.38), dal più basso: m pance in largo, n in alto
    static const std::vector<std::pair<int, int>> shapes = []
    {
        std::vector<std::pair<int, int>> all;

        for (int m = 1; m <= 8; ++m)
            for (int n = 1; n <= 6; ++n)
                all.push_back ({ m, n });

        std::sort (all.begin(), all.end(), [] (auto a, auto b)
        {
            return (float) (a.first * a.first) + 1.9f * (float) (a.second * a.second) < (float) (b.first * b.first) + 1.9f * (float) (b.second * b.second);
        });

        all.resize (maxBodyModes);
        return all;
    }();

    return shapes[(size_t) juce::jlimit (0, maxBodyModes - 1, which)];
}

juce::AudioProcessorValueTreeState::ParameterLayout ResonatorProcessor::createLayout()
{
    using namespace juce;
    using Float = AudioParameterFloat;
    using Attributes = AudioParameterFloatAttributes;
    AudioProcessorValueTreeState::ParameterLayout layout;

    StringArray modes, chords, objects, scales, keys;

    for (int i = 0; i < numModes; ++i)
        modes.add (modeName ((Mode) i));

    for (int i = 0; i < numChords; ++i)
        chords.add (chordName (i));

    for (int i = 0; i < numObjects; ++i)
        objects.add (objectName ((Object) i));

    for (int i = 0; i < numScales; ++i)
        scales.add (scaleName (i));

    const auto pc = Attributes().withStringFromValueFunction (percent);
    const auto unit = [&pc] (const char* id, const char* name, float initial)
    {
        return std::make_unique<Float> (ParameterID (id, 1), name, NormalisableRange<float> (0.0f, 1.0f), initial, pc);
    };
    const auto note = Attributes().withStringFromValueFunction ([] (float value, int) { return noteName (roundToInt (value)); });
    const auto time = Attributes().withStringFromValueFunction (seconds);

    layout.add (std::make_unique<AudioParameterChoice> (ParameterID ("mode", 1), "Mode", modes, 0),

                std::make_unique<Float> (ParameterID ("root", 1), "Root", NormalisableRange<float> (24.0f, 84.0f, 1.0f), 48.0f, note),
                std::make_unique<AudioParameterChoice> (ParameterID ("chord", 1), "Chord", chords, 2),
                std::make_unique<Float> (ParameterID ("decay", 1), "Decay", logRange (0.1f, 20.0f), 2.4f, time),
                unit ("bright", "Bright", 0.6f),
                unit ("pluck", "Pluck", 0.3f),
                unit ("spread", "Spread", 0.7f),

                std::make_unique<AudioParameterChoice> (ParameterID ("object", 1), "Object", objects, 4),
                std::make_unique<Float> (ParameterID ("tune", 1), "Tune", NormalisableRange<float> (24.0f, 96.0f, 1.0f), 60.0f, note),
                std::make_unique<Float> (ParameterID ("bodyDecay", 1), "Body decay", logRange (0.05f, 10.0f), 1.8f, time),
                unit ("material", "Material", 0.45f),
                unit ("hit", "Hit", 0.3f),
                unit ("inharm", "Inharm", 0.0f),

                std::make_unique<Float> (ParameterID ("key", 1), "Key", NormalisableRange<float> (0.0f, 11.0f, 1.0f), 0.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return MidiMessage::getMidiNoteName (roundToInt (value), true, false, 3); })),
                std::make_unique<AudioParameterChoice> (ParameterID ("scale", 1), "Scale", scales, 1),
                std::make_unique<Float> (ParameterID ("spectralDecay", 1), "Spectral decay", logRange (0.1f, 30.0f), 4.0f, time),
                unit ("focus", "Focus", 0.7f),
                unit ("shimmer", "Shimmer", 0.2f),
                unit ("blur", "Blur", 0.35f),
                std::make_unique<AudioParameterBool> (ParameterID ("freeze", 1), "Freeze", false),

                std::make_unique<Float> (ParameterID ("inputCut", 1), "Input low cut", logRange (20.0f, 1000.0f), 80.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return EqFilters::hzText (value); })),
                unit ("mix", "Mix", 0.5f),
                std::make_unique<Float> (ParameterID ("width", 1), "Width", NormalisableRange<float> (0.0f, 2.0f), 1.0f, pc),
                std::make_unique<Float> (ParameterID ("output", 1), "Output", NormalisableRange<float> (-24.0f, 12.0f, 0.1f), 0.0f,
                                         Attributes().withStringFromValueFunction ([] (float value, int) { return (value > 0.05f ? "+" : "") + String (value, 1) + " dB"; })));
    return layout;
}

//==============================================================================

const std::vector<ResonatorProcessor::StartingPoint>& ResonatorProcessor::startingPoints()
{
    // Ogni punto parte dai valori iniziali, poi cambia quello che serve
    const auto point = [] (const char* name, std::initializer_list<std::pair<const char*, float>> changes)
    {
        std::vector<std::pair<juce::String, float>> values {
            { "mode", 0.0f }, { "root", 48.0f }, { "chord", 2.0f }, { "decay", 2.4f }, { "bright", 0.6f }, { "pluck", 0.3f }, { "spread", 0.7f },
            { "object", 4.0f }, { "tune", 60.0f }, { "bodyDecay", 1.8f }, { "material", 0.45f }, { "hit", 0.3f }, { "inharm", 0.0f },
            { "key", 0.0f }, { "scale", 1.0f }, { "spectralDecay", 4.0f }, { "focus", 0.7f }, { "shimmer", 0.2f }, { "blur", 0.35f }, { "freeze", 0.0f },
            { "inputCut", 80.0f }, { "mix", 0.5f }, { "width", 1.0f }, { "output", 0.0f } };

        for (const auto& [id, value] : changes)
            for (auto& each : values)
                if (each.first == id)
                    each.second = value;

        return StartingPoint { name, values };
    };

    static const std::vector<StartingPoint> points {
        point ("Open Fifths", {}),
        point ("Minor Harp", { { "chord", 4 }, { "decay", 4.0f }, { "bright", 0.8f }, { "pluck", 0.7f } }),
        point ("Dark Drone", { { "chord", 1 }, { "root", 36.0f }, { "decay", 12.0f }, { "bright", 0.2f }, { "pluck", 0.0f }, { "mix", 0.4f } }),
        point ("Bright Sus", { { "chord", 5 }, { "decay", 1.5f }, { "bright", 1.0f }, { "pluck", 0.5f }, { "spread", 1.0f } }),
        point ("Steel Plate", { { "mode", 1 } }),
        point ("Wood Marimba", { { "mode", 1 }, { "object", 1 }, { "material", 0.1f }, { "bodyDecay", 0.8f }, { "hit", 0.2f } }),
        point ("Big Membrane", { { "mode", 1 }, { "object", 3 }, { "tune", 36.0f }, { "bodyDecay", 1.2f }, { "material", 0.3f } }),
        point ("Glass Bell", { { "mode", 1 }, { "object", 0 }, { "tune", 72.0f }, { "bodyDecay", 4.0f }, { "material", 0.9f }, { "inharm", 0.4f } }),
        point ("Hollow Pipe", { { "mode", 1 }, { "object", 5 }, { "tune", 48.0f }, { "bodyDecay", 3.0f }, { "material", 0.6f }, { "mix", 0.4f } }),
        point ("Glass Choir", { { "mode", 2 } }),
        point ("Frozen Shimmer", { { "mode", 2 }, { "scale", 6 }, { "shimmer", 0.7f }, { "spectralDecay", 10.0f }, { "mix", 0.6f } }),
        point ("Soft Wash", { { "mode", 2 }, { "scale", 5 }, { "focus", 0.3f }, { "blur", 0.7f }, { "spectralDecay", 6.0f } }),
    };

    return points;
}

void ResonatorProcessor::applyStartingPoint (const StartingPoint& point)
{
    for (const auto& [id, value] : point.values)
        if (auto* parameter = parameters.getParameter (id))
        {
            parameter->beginChangeGesture();
            parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
            parameter->endChangeGesture();
        }

    parameters.state.setProperty ("startingPoint", point.name, nullptr);
}

Mode ResonatorProcessor::currentMode() const
{
    return (Mode) juce::jlimit (0, numModes - 1, (int) mode->load());
}

bool ResonatorProcessor::isNoteAllowed (int note) const
{
    if (note < 0 || note > 127)
        return false;

    const auto bits = note < 64 ? allowedLow.load() : allowedHigh.load();
    return ((bits >> (juce::uint64) (note % 64)) & 1u) != 0;
}

//==============================================================================

void ResonatorProcessor::prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock)
{
    currentSampleRate = sampleRate;
    maxBlock = std::max (32, maximumExpectedSamplesPerBlock);
    wetBuffer.setSize (2, maxBlock);
    inputBuffer.assign ((size_t) maxBlock, 0.0f);

    for (auto& strand : strings)
        strand.line.assign ((size_t) (sampleRate / 20.0) + 8, 0.0f);

    fft = std::make_unique<juce::dsp::FFT> (fftOrder);
    window.assign (fftSize, 0.0f);

    for (int n = 0; n < fftSize; ++n)
        window[(size_t) n] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) n / (float) fftSize);

    ring.assign (fftSize, 0.0f);
    frame.assign (2 * fftSize, 0.0f);
    power.assign (fftSize / 2 + 1, 0.0f);

    for (auto* smoothed : { &smoothMix, &smoothOutput, &smoothWidth })
        smoothed->reset (sampleRate, 0.05);

    setLatencySamples (0);
    reset();
}

void ResonatorProcessor::reset()
{
    for (auto& state : cutStates)
        state.reset();

    for (auto& strand : strings)
    {
        std::fill (strand.line.begin(), strand.line.end(), 0.0f);
        strand.write = 0;
        strand.apIn = strand.apOut = strand.previous = strand.level = 0.0f;
        strand.note = -1;
    }

    fastEnvelope = slowEnvelope = 0.0f;

    for (auto& each : bodyModes)
        each.re = each.im = each.level = 0.0f;

    designed.fill (-1.0f);

    for (int n = 0; n < 128; ++n)
    {
        auto& voice = voices[(size_t) n];
        const auto phase = (float) n * 2.39996f; // l'angolo d'oro: le note non partono tutte insieme
        voice.re = voice.octaveRe = std::cos (phase);
        voice.im = voice.octaveIm = std::sin (phase);
        voice.amplitude = voice.target = voice.held = 0.0f;
        const auto pan = 0.5f + 0.35f * std::sin ((float) n * 1.7f);
        voice.panLeft = std::cos (pan * juce::MathConstants<float>::halfPi);
        voice.panRight = std::sin (pan * juce::MathConstants<float>::halfPi);
    }

    std::fill (ring.begin(), ring.end(), 0.0f);
    ringWrite = 0;
    untilAnalysis = hop;

    smoothMix.setCurrentAndTargetValue (mix->load());
    smoothOutput.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (output->load()));
    smoothWidth.setCurrentAndTargetValue (width->load());
}

//==============================================================================
// Le note

void ResonatorProcessor::readNotes (const juce::MidiBuffer& midi)
{
    auto changed = false;

    for (const auto metadata : midi)
    {
        const auto message = metadata.getMessage();

        if (message.isNoteOn())
        {
            held[(size_t) message.getNoteNumber()] = true;
            lastNote = message.getNoteNumber();
            changed = true;
        }
        else if (message.isNoteOff())
        {
            held[(size_t) message.getNoteNumber()] = false;
            changed = true;
        }
        else if (message.isAllNotesOff() || message.isAllSoundOff())
        {
            held.fill (false);
            changed = true;
        }
    }

    if (! changed)
        return;

    heldNotes.clear();

    for (int n = 0; n < 128; ++n)
        if (held[(size_t) n])
            heldNotes.push_back (n);

    // Quando si lasciano i tasti le corde restano accordate sulle ultime note
    if (! heldNotes.empty())
        playedChord = heldNotes;
}

void ResonatorProcessor::chooseNotes()
{
    // Le note che lo spettro può suonare: la scala, o le note suonate (in tutte le ottave)
    std::array<bool, 12> classes {};

    if (playingNotes.load() && ! playedChord.empty())
    {
        for (auto note : playedChord)
            classes[(size_t) (note % 12)] = true;
    }
    else
    {
        const auto tonic = juce::roundToInt (key->load());

        for (auto step : scaleSteps()[(size_t) juce::jlimit (0, numScales - 1, (int) scale->load())])
            classes[(size_t) ((tonic + step) % 12)] = true;
    }

    juce::uint64 low = 0, high = 0;

    for (int n = 0; n < 128; ++n)
    {
        allowed[(size_t) n] = n >= lowestNote && n <= highestNote && classes[(size_t) (n % 12)] && hzOf ((float) n) < currentSampleRate * 0.45;

        if (allowed[(size_t) n])
            (n < 64 ? low : high) |= (juce::uint64) 1 << (juce::uint64) (n % 64);
    }

    allowedLow.store (low);
    allowedHigh.store (high);
}

//==============================================================================
// Strings

void ResonatorProcessor::tuneStrings()
{
    const auto useChord = playingNotes.load() && playedChord.size() > 1;
    const auto base = playingNotes.load() && ! playedChord.empty() ? playedChord.front() : juce::roundToInt (root->load());
    const auto& intervals = chordIntervals ((int) chord->load());
    const auto unison = (int) chord->load() == 0;
    const auto time = decay->load(), brightness = bright->load();
    const auto sr = (float) currentSampleRate;

    for (int s = 0; s < numStrings; ++s)
    {
        auto& strand = strings[(size_t) s];
        const auto count = (int) playedChord.size();
        auto note = useChord ? playedChord[(size_t) (s % count)] + 12 * (s / count) : base + intervals[(size_t) s];

        while (note > 108)
            note -= 12;

        note = std::max (note, 12);
        stringNotes[(size_t) s].store (note);
        const auto pan = juce::jmap ((float) s / (float) (numStrings - 1), -1.0f, 1.0f) * spread->load();
        strand.pan = pan;

        if (note == strand.note && juce::exactlyEqual (time, strand.tunedDecay) && juce::exactlyEqual (brightness, strand.tunedBright))
            continue;

        strand.note = note;
        strand.tunedDecay = time;
        strand.tunedBright = brightness;

        const auto hz = hzOf ((float) note + (unison ? unisonCents[(size_t) s] / 100.0f : 0.0f));
        strand.smoothing = juce::jmap (brightness, 0.5f, 0.02f);
        const auto rest = juce::jlimit (2.6f, (float) strand.line.size() - 3.0f, sr / hz - strand.smoothing);
        strand.length = (int) (rest - 0.5f);
        const auto fraction = rest - (float) strand.length;
        strand.allpass = (1.0f - fraction) / (1.0f + fraction);
        strand.feedback = std::pow (10.0f, -3.0f / (time * hz));

        // Il volume: con un rumore la corda dà quanto riceve. Ogni armonica risuona per conto suo, con la sua perdita
        // (il filtro scurisce le alte): l'energia è la media di 1 / (1 - g² |L|²) sulle armoniche
        const auto harmonics = std::max (1, (int) (sr / hz / 2.0f));
        const auto g2 = (double) strand.feedback * strand.feedback, smooth = (double) strand.smoothing;
        auto energy = 0.0;

        for (int k = 1; k <= harmonics; ++k)
        {
            const auto loss = (1.0 - smooth) * (1.0 - smooth) + smooth * smooth
                            + 2.0 * smooth * (1.0 - smooth) * std::cos (juce::MathConstants<double>::twoPi * k * hz / sr);
            energy += 1.0 / (1.0 - g2 * loss);
        }

        strand.gain = (float) (1.0 / std::sqrt (energy / harmonics * numStrings));
    }
}

void ResonatorProcessor::processStrings (const float* input, float* left, float* right, int numSamples) noexcept
{
    tuneStrings();

    const auto sr = (float) currentSampleRate;
    const auto follow = [sr] (float secondsValue) { return 1.0f - std::exp (-1.0f / (secondsValue * sr)); };
    const auto fastAttack = follow (0.0005f), fastRelease = follow (0.015f), slowCoefficient = follow (0.04f);
    const auto plucked = pluck->load();

    std::array<float, numStrings> panLeft {}, panRight {};

    for (int s = 0; s < numStrings; ++s)
    {
        const auto angle = (strings[(size_t) s].pan + 1.0f) * juce::MathConstants<float>::pi / 4.0f;
        panLeft[(size_t) s] = std::cos (angle) * 1.4142f;
        panRight[(size_t) s] = std::sin (angle) * 1.4142f;
    }

    std::array<float, numStrings> peaks {};

    for (int i = 0; i < numSamples; ++i)
    {
        // Pluck: solo gli attacchi (il suono che sale in fretta) pizzicano le corde
        const auto x = input[i];
        const auto size = std::abs (x);
        fastEnvelope += (size - fastEnvelope) * (size > fastEnvelope ? fastAttack : fastRelease);
        slowEnvelope += (size - slowEnvelope) * slowCoefficient;
        const auto attackAmount = juce::jlimit (0.0f, 4.0f, fastEnvelope / (slowEnvelope + 1.0e-5f) - 1.0f);
        const auto excite = x * ((1.0f - plucked) + plucked * attackAmount * 0.8f);

        auto sumLeft = 0.0f, sumRight = 0.0f;

        for (int s = 0; s < numStrings; ++s)
        {
            auto& strand = strings[(size_t) s];
            const auto size2 = (int) strand.line.size();
            auto read = strand.write - strand.length;

            if (read < 0)
                read += size2;

            const auto delayed = strand.line[(size_t) read];
            const auto shifted = strand.allpass * delayed + strand.apIn - strand.allpass * strand.apOut;
            strand.apIn = delayed;
            strand.apOut = shifted;
            const auto filtered = (1.0f - strand.smoothing) * shifted + strand.smoothing * strand.previous;
            strand.previous = shifted;

            // Nel giro una piega morbida: un suono fermo proprio sulla nota non cresce all'infinito
            auto y = strand.feedback * filtered + excite * strand.gain;
            y = 2.0f * std::tanh (0.5f * y);
            strand.line[(size_t) strand.write] = y;

            if (++strand.write >= size2)
                strand.write = 0;

            sumLeft += y * panLeft[(size_t) s];
            sumRight += y * panRight[(size_t) s];
            peaks[(size_t) s] = std::max (peaks[(size_t) s], std::abs (y));
        }

        left[i] = sumLeft * 0.7071f;
        right[i] = sumRight * 0.7071f;
    }

    for (int s = 0; s < numStrings; ++s)
    {
        auto& strand = strings[(size_t) s];
        strand.level = std::max (peaks[(size_t) s] * std::sqrt ((float) numStrings), strand.level * 0.85f);
        stringLevels[(size_t) s].store (strand.level);
    }
}

//==============================================================================
// Body

void ResonatorProcessor::designBody()
{
    const auto which = (Object) juce::jlimit (0, numObjects - 1, (int) object->load());
    const auto note = playingNotes.load() && lastNote >= 0 ? lastNote : juce::roundToInt (tune->load());
    bodyNote.store (note);

    const std::array<float, 7> wanted { (float) which, (float) note, bodyDecay->load(), material->load(), hit->load(), inharm->load(), (float) currentSampleRate };

    if (wanted == designed)
        return;

    designed = wanted;
    const auto ratios = objectRatios (which);
    const auto f0 = hzOf ((float) note);
    const auto sr = (float) currentSampleRate;
    const auto where = 0.03f + 0.47f * hit->load();
    const auto softness = 2.5f * (1.0f - material->load()) * (1.0f - material->load()) + 0.03f;
    const auto stretch = 1.0f + 0.35f * inharm->load();
    activeModes = 0;

    for (int k = 0; k < maxBodyModes && k < (int) ratios.size(); ++k)
    {
        const auto ratio = std::pow (ratios[(size_t) k], stretch);
        const auto hz = f0 * ratio;

        if (hz > sr * 0.45f)
            break;

        // Dove lo colpisci: un modo che ha un nodo proprio lì quasi non suona
        auto amount = std::abs (std::sin (juce::MathConstants<float>::pi * (float) (k + 1) * where));

        if (which == Object::plate)
        {
            const auto [m, n] = plateShape (k);
            amount = std::abs (std::sin (juce::MathConstants<float>::pi * (float) m * where)
                               * std::sin (juce::MathConstants<float>::pi * (float) n * (0.8f * where + 0.1f)));
        }

        if (which == Object::marimba || which == Object::tube)
            amount /= (float) (k + 1);       // il suono rotondo: i modi alti più deboli

        amount = std::max (amount, 0.04f);

        auto& each = bodyModes[(size_t) k];
        const auto time = bodyDecay->load() / (1.0f + (ratio - 1.0f) * softness);
        each.radius = std::exp (-6.9078f / (time * sr));
        const auto angle = juce::MathConstants<float>::twoPi * hz / sr;
        each.cosine = std::cos (angle);
        each.sine = std::sin (angle);
        each.gain = amount;
        const auto pan = 0.5f + (k % 2 == 0 ? -0.18f : 0.18f);
        each.panLeft = std::cos (pan * juce::MathConstants<float>::halfPi) * 1.4142f;
        each.panRight = std::sin (pan * juce::MathConstants<float>::halfPi) * 1.4142f;
        activeModes = k + 1;
    }

    // Il volume: con un rumore il corpo dà quanto riceve. I modi vicini (una membrana bassa, una lastra) si sommano
    // anche fra loro, quindi si conta tutto: per due giri p e q l'energia comune della parte reale è
    // ½ Re (1 / (1 - p q̄) + 1 / (1 - p q))
    using Complex = std::complex<double>;
    auto total = 0.0;

    for (int k = 0; k < activeModes; ++k)
        for (int j = 0; j < activeModes; ++j)
        {
            const auto& a = bodyModes[(size_t) k];
            const auto& b = bodyModes[(size_t) j];
            const auto p = Complex (a.radius * a.cosine, a.radius * a.sine), q = Complex (b.radius * b.cosine, b.radius * b.sine);
            total += 0.5 * (1.0 / (1.0 - p * std::conj (q)) + 1.0 / (1.0 - p * q)).real() * a.gain * b.gain;
        }

    const auto normal = (float) (1.0 / std::sqrt (std::max (total, 1.0e-9)));

    for (int k = 0; k < activeModes; ++k)
        bodyModes[(size_t) k].gain *= normal;

    for (int k = activeModes; k < maxBodyModes; ++k)
    {
        bodyModes[(size_t) k].re = bodyModes[(size_t) k].im = 0.0f;
        modeLevels[(size_t) k].store (0.0f);
    }

    bodyModesShown.store (activeModes);
}

void ResonatorProcessor::processBody (const float* input, float* left, float* right, int numSamples) noexcept
{
    designBody();
    std::fill (left, left + numSamples, 0.0f);
    std::fill (right, right + numSamples, 0.0f);

    for (int k = 0; k < activeModes; ++k)
    {
        auto& each = bodyModes[(size_t) k];
        auto re = each.re, im = each.im;
        const auto c = each.radius * each.cosine, s = each.radius * each.sine;

        for (int i = 0; i < numSamples; ++i)
        {
            const auto next = c * re - s * im + each.gain * input[i];
            im = s * re + c * im;
            re = next;
            left[i] += re * each.panLeft;
            right[i] += re * each.panRight;
        }

        // Un giro che ha finito di suonare torna a zero (niente numeri piccolissimi)
        if (std::abs (re) + std::abs (im) < 1.0e-12f)
            re = im = 0.0f;

        each.re = re;
        each.im = im;
        each.level = std::sqrt (re * re + im * im);
        modeLevels[(size_t) k].store (each.level);
    }

    for (int i = 0; i < numSamples; ++i)
    {
        left[i] = std::tanh (left[i] * 0.5f) * 2.0f;
        right[i] = std::tanh (right[i] * 0.5f) * 2.0f;
    }
}

//==============================================================================
// Spectral

void ResonatorProcessor::analyse() noexcept
{
    for (int n = 0; n < fftSize; ++n)
        frame[(size_t) n] = ring[(size_t) ((ringWrite + n) % fftSize)] * window[(size_t) n];

    std::fill (frame.begin() + fftSize, frame.end(), 0.0f);
    fft->performFrequencyOnlyForwardTransform (frame.data(), true);

    const auto half = fftSize / 2;

    for (int k = 0; k <= half; ++k)
        power[(size_t) k] = frame[(size_t) k] * frame[(size_t) k];

    const auto sr = (float) currentSampleRate;
    const auto binHz = sr / (float) fftSize;
    const auto sigmaSemitones = juce::jmap (focus->load(), 0.6f, 0.08f);
    const auto spread2 = blur->load();
    const auto frozen = freeze->load() > 0.5f;
    const auto seconds2 = (float) hop / sr;
    const auto fall = std::exp (-6.9078f * seconds2 / spectralDecay->load());
    const auto rise = 1.0f - std::exp (-seconds2 / (0.004f + 0.2f * spread2));

    // Quanto pesa ogni banda su ogni nota: una campana attorno alla nota (larga almeno un punto dello spettro).
    // Se più note si contendono la stessa banda se la dividono: l'energia non si conta due volte
    const auto weightOf = [binHz, sigmaSemitones] (int note, int bin)
    {
        const auto hz = hzOf ((float) note);
        const auto sigma = std::max (sigmaSemitones * hz * 0.0578f, 0.75f * binHz);
        const auto distance = ((float) bin * binHz - hz) / sigma;
        return distance * distance < 9.0f ? std::exp (-0.5f * distance * distance) : 0.0f;
    };
    const auto rangeOf = [binHz, sigmaSemitones, half] (int note)
    {
        const auto hz = hzOf ((float) note);
        const auto sigma = std::max (sigmaSemitones * hz * 0.0578f, 0.75f * binHz);
        return std::pair<int, int> { std::max (1, (int) ((hz - 3.0f * sigma) / binHz)), std::min (half, (int) ((hz + 3.0f * sigma) / binHz) + 1) };
    };

    std::vector<float>& shares = frame; // il frame non serve più: qui la somma dei pesi per banda
    std::fill (shares.begin(), shares.begin() + half + 1, 0.0f);

    for (int n = lowestNote; n <= highestNote; ++n)
        if (allowed[(size_t) n])
        {
            const auto [from, to] = rangeOf (n);

            for (int k = from; k <= to; ++k)
                shares[(size_t) k] += weightOf (n, k);
        }

    // Le note raccolgono solo una parte dello spettro (poche note, Focus stretto): il volume si rialza, fino a +6 dB
    auto covered = 0.0f;
    const auto fromBin = (int) (100.0f / binHz), toBin = std::min (half, (int) (8000.0f / binHz));

    for (int k = fromBin; k <= toBin; ++k)
        covered += std::min (1.0f, shares[(size_t) k]);

    spectralMakeup = std::min (2.0f, 1.0f / std::sqrt (std::max (0.01f, covered / (float) (toBin - fromBin + 1))));

    std::array<float, 128> found {};

    for (int n = lowestNote; n <= highestNote; ++n)
        if (allowed[(size_t) n])
        {
            const auto [from, to] = rangeOf (n);
            auto energy = 0.0f;

            for (int k = from; k <= to; ++k)
                energy += weightOf (n, k) * power[(size_t) k] / std::max (1.0f, shares[(size_t) k]);

            // Una finestra di Hann: un seno di ampiezza A dà N² A² 3/32 sulle frequenze positive
            found[(size_t) n] = std::sqrt (32.0f / 3.0f * energy) / (float) fftSize;
        }

    // Blur: ogni nota prende un po' delle vicine
    int previous = -1;

    for (int n = lowestNote; n <= highestNote; ++n)
    {
        auto& voice = voices[(size_t) n];

        if (! allowed[(size_t) n])
        {
            voice.target = 0.0f;
            voice.held *= frozen ? 1.0f : 0.5f;
            continue;
        }

        auto next = n + 1;

        while (next <= highestNote && ! allowed[(size_t) next])
            ++next;

        const auto neighbours = (previous >= 0 ? found[(size_t) previous] : 0.0f) + (next <= highestNote ? found[(size_t) next] : 0.0f);
        voice.target = (1.0f - 0.5f * spread2) * found[(size_t) n] + 0.25f * spread2 * neighbours;
        previous = n;

        // Freeze: tutto resta com'è. Altrimenti sale (piano con Blur) e scende con Decay
        if (! frozen)
            voice.held = voice.target > voice.held ? voice.held + (voice.target - voice.held) * rise : std::max (voice.target, voice.held * fall);
    }

    for (int n = 0; n < 128; ++n)
    {
        auto& voice = voices[(size_t) n];

        if (voice.held < 1.0e-7f)
            voice.held = 0.0f;

        noteLevels[(size_t) n].store (voice.held);

        // Gli oscillatori: il passo (la nota e l'ottava sopra), il giro rimesso a 1
        const auto angle = juce::MathConstants<float>::twoPi * hzOf ((float) n) / sr;
        voice.stepRe = std::cos (angle);
        voice.stepIm = std::sin (angle);
        voice.octaveStepRe = std::cos (2.0f * angle);
        voice.octaveStepIm = std::sin (2.0f * angle);

        const auto renormalise = [] (float& re, float& im)
        {
            const auto size = std::sqrt (re * re + im * im);

            if (size > 1.0e-6f)
            {
                re /= size;
                im /= size;
            }
        };

        renormalise (voice.re, voice.im);
        renormalise (voice.octaveRe, voice.octaveIm);
    }
}

void ResonatorProcessor::processSpectral (const float* input, float* left, float* right, int numSamples) noexcept
{
    chooseNotes();

    const auto octave = shimmer->load();
    const auto nyquistNote = 69.0f + 12.0f * std::log2 ((float) currentSampleRate * 0.45f / 440.0f);
    std::array<int, 128> active {};
    int count = 0;
    std::array<float, 128> step {};

    const auto collect = [&]
    {
        count = 0;

        for (int n = 0; n < 128; ++n)
        {
            auto& voice = voices[(size_t) n];

            if (voice.held > 0.0f || voice.amplitude > 1.0e-7f)
            {
                active[(size_t) count++] = n;
                step[(size_t) n] = (voice.held - voice.amplitude) / (float) untilAnalysis;
            }
            else
            {
                voice.amplitude = 0.0f;
            }
        }
    };

    collect();

    for (int i = 0; i < numSamples; ++i)
    {
        ring[(size_t) ringWrite] = input[i];

        if (++ringWrite >= fftSize)
            ringWrite = 0;

        auto sumLeft = 0.0f, sumRight = 0.0f;

        for (int a = 0; a < count; ++a)
        {
            const auto n = active[(size_t) a];
            auto& voice = voices[(size_t) n];
            voice.amplitude += step[(size_t) n];

            const auto re = voice.re * voice.stepRe - voice.im * voice.stepIm;
            voice.im = voice.re * voice.stepIm + voice.im * voice.stepRe;
            voice.re = re;
            auto sound = voice.im;

            // Shimmer: la stessa nota un'ottava sopra
            if (octave > 0.001f && (float) n + 12.0f < nyquistNote)
            {
                const auto up = voice.octaveRe * voice.octaveStepRe - voice.octaveIm * voice.octaveStepIm;
                voice.octaveIm = voice.octaveRe * voice.octaveStepIm + voice.octaveIm * voice.octaveStepRe;
                voice.octaveRe = up;
                sound += octave * voice.octaveIm;
            }

            sound *= voice.amplitude;
            sumLeft += sound * voice.panLeft;
            sumRight += sound * voice.panRight;
        }

        left[i] = sumLeft * 1.4142f * spectralMakeup;
        right[i] = sumRight * 1.4142f * spectralMakeup;

        if (--untilAnalysis <= 0)
        {
            untilAnalysis = hop;
            analyse();
            collect();
        }
    }
}

//==============================================================================

void ResonatorProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    const auto numSamples = buffer.getNumSamples();

    if (buffer.getNumChannels() < 2 || numSamples == 0)
        return;

    if (numSamples > maxBlock)
    {
        // Un blocco più grande del previsto: a pezzi
        for (int start = 0; start < numSamples; start += maxBlock)
        {
            const auto length = std::min (maxBlock, numSamples - start);
            juce::AudioBuffer<float> part (buffer.getArrayOfWritePointers(), 2, start, length);
            juce::MidiBuffer notes;
            notes.addEvents (midiMessages, start, length, -start);
            processBlock (part, notes);
        }

        return;
    }

    // Le note: cambiata la traccia (o tolta) si ricomincia da capo
    const auto from = notesFrom.load();

    if (from != listeningTo)
    {
        listeningTo = from;
        held.fill (false);
        heldNotes.clear();
        playedChord.clear();
        lastNote = -1;
    }

    if (from != Sidechain::noNotes)
        readNotes (midiMessages);

    playingNotes.store (from != Sidechain::noNotes && lastNote >= 0);

    const auto which = currentMode();

    // L'ingresso: mono, senza i bassi sotto Input
    const auto cut = EqFilters::highPass (currentSampleRate, inputCut->load(), 0.71);

    for (int i = 0; i < numSamples; ++i)
    {
        auto x = 0.5f * (buffer.getSample (0, i) + buffer.getSample (1, i));
        x = cutStates[0].process (cut, x);
        inputBuffer[(size_t) i] = cutStates[1].process (cut, x);
    }

    auto* wetLeft = wetBuffer.getWritePointer (0);
    auto* wetRight = wetBuffer.getWritePointer (1);

    switch (which)
    {
        case Mode::strings:  processStrings (inputBuffer.data(), wetLeft, wetRight, numSamples); break;
        case Mode::body:     processBody (inputBuffer.data(), wetLeft, wetRight, numSamples); break;
        case Mode::spectral: processSpectral (inputBuffer.data(), wetLeft, wetRight, numSamples); break;
    }

    // I modi spenti tacciono: quando si torna su di loro ripartono dal silenzio
    if (which != Mode::strings)
        for (auto& strand : strings)
            if (strand.level > 0.0f)
            {
                std::fill (strand.line.begin(), strand.line.end(), 0.0f);
                strand.apIn = strand.apOut = strand.previous = strand.level = 0.0f;
            }

    if (which != Mode::body)
        for (auto& each : bodyModes)
            each.re = each.im = 0.0f;

    if (which != Mode::spectral)
        for (auto& voice : voices)
            voice.amplitude = voice.held = voice.target = 0.0f;

    for (int s = 0; s < numStrings; ++s)
        if (which != Mode::strings)
            stringLevels[(size_t) s].store (0.0f);

    smoothMix.setTargetValue (mix->load());
    smoothOutput.setTargetValue (juce::Decibels::decibelsToGain (output->load()));
    smoothWidth.setTargetValue (width->load());

    auto* left = buffer.getWritePointer (0);
    auto* right = buffer.getWritePointer (1);

    for (int i = 0; i < numSamples; ++i)
    {
        const auto wet = smoothMix.getNextValue();
        const auto gain = smoothOutput.getNextValue();
        const auto spread2 = smoothWidth.getNextValue();

        auto l = protect (wetLeft[i]), r = protect (wetRight[i]);
        const auto mid = 0.5f * (l + r), side = 0.5f * (l - r) * spread2;
        l = mid + side;
        r = mid - side;

        left[i] = (left[i] * (1.0f - wet) + l * wet) * gain;
        right[i] = (right[i] * (1.0f - wet) + r * wet) * gain;
    }
}

//==============================================================================

void ResonatorProcessor::setNotesTrack (int trackId)
{
    notesFrom.store (trackId);
    parameters.state.setProperty (notesProperty, trackId, nullptr);
}

void ResonatorProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    SolEffect::setStateInformation (data, sizeInBytes);
    notesFrom.store ((int) parameters.state.getProperty (notesProperty, Sidechain::noNotes));
}

juce::AudioProcessorEditor* ResonatorProcessor::createEditor()
{
    return new ResonatorEditor (*this);
}
