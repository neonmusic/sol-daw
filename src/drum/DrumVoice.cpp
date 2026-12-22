#include "DrumVoice.h"
#include "DrumWavetables.h"

namespace
{
    using Sound = DrumKit::Sound;

    constexpr float silence = 0.0005f; // -66 dB: il colpo è finito
    constexpr double chokeSeconds = 0.005;
    constexpr double endFadeSeconds = 0.002;
    constexpr double twoPi = juce::MathConstants<double>::twoPi;

    // Le sei frequenze "metalliche" della 808 per charleston e piatti
    constexpr std::array<double, 6> metalFrequencies { 205.3, 304.4, 369.6, 522.7, 540.0, 800.0 };

    float square (double phase) { return phase - std::floor (phase) < 0.5 ? 1.0f : -1.0f; }

    // Le forme d'onda degli oscillatori di ENGINE (la fase in giri)
    float waveAt (DrumSounds::Recipe::Wave wave, double phase)
    {
        const auto p = phase - std::floor (phase);

        switch (wave)
        {
            case DrumSounds::Recipe::Wave::triangle: return (float) (p < 0.5 ? 4.0 * p - 1.0 : 3.0 - 4.0 * p);
            case DrumSounds::Recipe::Wave::square:   return p < 0.5 ? 1.0f : -1.0f;
            case DrumSounds::Recipe::Wave::saw:      return (float) (2.0 * p - 1.0);
            case DrumSounds::Recipe::Wave::table:    // la legge DrumWavetables
            case DrumSounds::Recipe::Wave::sine:     break;
        }

        return (float) std::sin (twoPi * p);
    }

    // Il volume di ogni suono, misurato: la cassa più forte, charleston e piatti più leggeri (come in un kit vero)
    float balanceFor (Sound sound)
    {
        switch (sound)
        {
            case Sound::kick:      return 0.8f;
            case Sound::rimshot:   return 0.6f;
            case Sound::snare:     return 0.55f;
            case Sound::clap:      return 0.62f;
            case Sound::lowTom:
            case Sound::midTom:
            case Sound::highTom:   return 0.72f;
            case Sound::closedHat:
            case Sound::openHat:   return 0.6f;
            case Sound::cymbal:    return 0.48f;
            case Sound::cowbell:   return 0.19f;
            case Sound::claves:    return 0.6f;
            case Sound::sample:    return 1.0f; // il campione suona com'è
            case Sound::synth:     return 1.0f; // ogni ricetta ha il suo (Recipe::balance)
            case Sound::none:      break;
        }

        return 0.0f;
    }
}

void DrumVoice::Filter::set (double cutoff, double q, double rateToUse)
{
    g = (float) std::tan (juce::MathConstants<double>::pi * juce::jlimit (20.0, rateToUse * 0.45, cutoff) / rateToUse);
    k = (float) (1.0 / q);
}

void DrumVoice::Filter::process (float input)
{
    const auto a1 = 1.0f / (1.0f + g * (g + k));
    const auto v3 = input - ic2;
    const auto v1 = a1 * ic1 + g * a1 * v3;
    const auto v2 = ic2 + g * v1;
    ic1 = 2.0f * v1 - ic1;
    ic2 = 2.0f * v2 - ic2;
    low = v2;
    band = v1;
    high = input - k * v1 - v2;
}

float DrumVoice::coefficientFor (double seconds, double rateToUse)
{
    return (float) std::exp (std::log (0.01) / (std::max (0.001, seconds) * rateToUse));
}

// Il colore del rumore: scuro, un passa-basso fino a 150 Hz; brillante, un passa-alto fino a 10 kHz (il volume resta
// più o meno quello)
void DrumVoice::setColor (float color)
{
    colorNow = color;
    const auto colorHz = color < 0.0f ? 20000.0 * std::pow (2.0, color * 7.0) : 20.0 * std::pow (2.0, color * 9.0);
    colorCoefficient = (float) (1.0 - std::exp (-twoPi * std::min (colorHz, rate * 0.45) / rate));
    colorGain = color < 0.0f ? 1.0f - 2.5f * color : 1.0f + 0.6f * color;
}

// Il pettine: il suono più la sua eco di combDelay campioni, che torna indietro (un po' scurita) e risuona
float DrumVoice::comb (std::vector<float>& line, float& damp, float input) const
{
    constexpr int size = 8192;
    auto where = (double) combIndex - combDelay;

    if (where < 0.0)
        where += size;

    const auto index = (int) where;
    const auto fraction = (float) (where - index);
    const auto a = line[(size_t) index], b = line[(size_t) ((index + 1) & (size - 1))];
    damp += 0.7f * (a + (b - a) * fraction - damp);
    const auto output = input + shaped.combFeedback * damp;
    line[(size_t) combIndex] = output;
    return output * (1.0f - 0.4f * shaped.combFeedback);
}

// Le modulazioni, un campione avanti: quanto muove ognuna la sua manopola adesso
void DrumVoice::advanceMods()
{
    using Mod = DrumSounds::Recipe::Mod;
    modSum.fill (0.0f);

    for (size_t i = 0; i < shaped.mods.size(); ++i)
    {
        const auto& mod = shaped.mods[i];

        if (! mod.on || std::abs (mod.amount) < 0.001f)
            continue;

        auto& state = modStates[i];
        auto value = 0.0f;

        if (mod.source == Mod::Source::lfo)
        {
            const auto p = state.phase;

            switch (mod.shape)
            {
                case Mod::Shape::sine:     value = (float) std::sin (twoPi * p); break;
                case Mod::Shape::triangle: value = (float) (p < 0.25 ? 4.0 * p : p < 0.75 ? 2.0 - 4.0 * p : 4.0 * p - 4.0); break;
                case Mod::Shape::square:   value = p < 0.5 ? 1.0f : -1.0f; break;
                case Mod::Shape::random:   value = state.held; break;
            }

            state.phase += state.increment;

            if (state.phase >= 1.0)
            {
                state.phase -= std::floor (state.phase);
                modRandom ^= modRandom << 13;
                modRandom ^= modRandom >> 17;
                modRandom ^= modRandom << 5;
                state.held = (float) modRandom / 2147483648.0f - 1.0f;
            }
        }
        else
        {
            value = state.level;

            if (state.rising)
            {
                state.level += state.attackStep;

                if (state.level >= 1.0f)
                {
                    state.level = 1.0f;
                    state.rising = false;
                }
            }
            else
            {
                state.level *= state.decayCoefficient;
            }
        }

        modSum[(size_t) mod.target] += value * mod.amount;
    }
}

float DrumVoice::noise()
{
    // xorshift: rumore bianco veloce e sempre uguale per lo stesso seme
    random ^= random << 13;
    random ^= random >> 17;
    random ^= random << 5;
    return (float) random / 2147483648.0f - 1.0f;
}

void DrumVoice::start (const DrumSettings& newSettings, int padIndex, double newSampleRate, juce::uint32 seed)
{
    settings = newSettings;
    pad = padIndex;
    pressureNow = pressureTarget = 1.0f;
    rate = newSampleRate > 0.0 ? newSampleRate : 44100.0;
    random = seed != 0 ? seed : 1;
    age = 0;
    ratio = baseRatio = std::pow (2.0f, settings.tuneSemitones / 12.0f);
    bend = bendTarget = 1.0f;
    crusher.reset (0.0f);
    reversedData = nullptr;
    phases = {};
    chokeGain = 1.0f;
    chokeStep = 0.0f;
    attackGain = settings.attackSeconds > 0.0005f ? 0.0f : 1.0f;
    attackStep = (float) (1.0 / (std::max (0.0005, (double) settings.attackSeconds) * rate));
    decays = true;
    tone = {};
    outputFilter = {};
    outputFilterRight = {};
    metalFilter = {};
    envelope = 1.0f;
    shortEnvelope = 1.0f;
    pitchEnvelope = noiseEnvelope = secondEnvelope = postEnvelope = 0.0f;
    pitchCoefficient = noiseCoefficient = secondCoefficient = postCoefficient = 0.0f;
    gateGain = 1.0f;
    gateStep = 0.0f;
    endAge = -1;
    modulated = wide = false;
    sideValue = ringing = 0.0f;
    // Il Tono funziona come per un campione (un nastro più lento o più veloce): abbassandolo, oltre all'altezza
    // si allungano anche tutti i tempi del suono (decadimento, schiocco, colpi del clap); alzandolo si accorciano
    const auto soundRate = rate / ratio;
    envelopeCoefficient = coefficientFor (settings.decaySeconds, soundRate);
    active = settings.sound != Sound::none;

    const auto c = settings.character;
    shortCoefficient = 0.0f; // i suoni senza parte breve: subito a zero
    outputFilter.set (settings.cutoff, 0.707, rate);
    outputFilterRight.set (settings.cutoff, 0.707, rate);

    // Un campione: legge da Inizio a Fine (al contrario: da Fine a Inizio), più veloce se è più alto.
    // Il Decadimento qui va a tempo vero; al massimo non sfuma e il campione suona tutto.
    if (settings.sound == Sound::sample)
    {
        const auto length = settings.sample != nullptr ? settings.sample->audio.getNumSamples() : 0;
        const auto from = (double) juce::jlimit (0.0f, 1.0f, settings.start) * length;
        const auto to = (double) juce::jlimit (0.0f, 1.0f, settings.end) * length;

        if (to - from < 1.0)
        {
            stop();
            return;
        }

        step = settings.sample->sampleRate / rate * ratio;
        position = settings.reverse ? to - 1.0 : from;
        stopAt = settings.reverse ? from - 1.0 : to;
        step = settings.reverse ? -step : step;
        decays = settings.decaySeconds < DrumKit::maxDecaySeconds - 0.01f;
        envelopeCoefficient = decays ? coefficientFor (settings.decaySeconds, rate) : 1.0f;
        return;
    }

    if (settings.sound == Sound::synth)
    {
        if (settings.recipe == nullptr)
        {
            stop();
            return;
        }

        // La quarta manopola: al centro il suono com'è, a sinistra meno e a destra di più di un ingrediente
        shaped = *settings.recipe;
        const auto amount = 0.2f + 1.6f * c; // da 0,2 a 1,8 volte
        const auto octaves = std::pow (2.0f, (c - 0.5f) * 2.0f);

        switch (shaped.knob)
        {
            case DrumSounds::Recipe::Knob::drop:   shaped.drop *= amount; break;
            case DrumSounds::Recipe::Knob::noise:  shaped.noise *= amount; shaped.bodyLevel *= 1.4f - 0.8f * c; break;
            case DrumSounds::Recipe::Knob::bright: shaped.noiseHz *= octaves; shaped.metalHz *= octaves; break;
            case DrumSounds::Recipe::Knob::hands:  shaped.handSpacing *= 0.5f + c; break;
            case DrumSounds::Recipe::Knob::drive:  shaped.drive *= amount; break;
            case DrumSounds::Recipe::Knob::tone:   shaped.body *= std::sqrt (octaves); shaped.second *= std::sqrt (octaves); break;
        }

        // Il Decay del pad allunga anche i tempi propri degli strati, tanto quanto
        if (shaped.decay > 0.0f)
        {
            const auto stretch = settings.decaySeconds / shaped.decay;
            shaped.bodySeconds *= stretch;
            shaped.secondSeconds *= stretch;
            shaped.noiseSeconds *= stretch;
        }

        // Il tono dura bodySeconds (o quanto il Decay), Tone 2 secondSeconds (o come il primo), il rumore noiseSeconds
        // (o quanto il Decay)
        auto own = [soundRate] (float seconds, float& level, float& coefficient)
        {
            level = seconds > 0.0f ? 1.0f : 0.0f;
            coefficient = seconds > 0.0f ? coefficientFor (seconds, soundRate) : 0.0f;
        };

        own (shaped.bodySeconds, shortEnvelope, shortCoefficient);
        bodySweep = secondSweep = 1.0f;
        bodySweepCoefficient = coefficientFor (shaped.bodyTable.sweepSeconds, soundRate);
        secondSweepCoefficient = coefficientFor (shaped.secondTable.sweepSeconds, soundRate);
        own (shaped.secondSeconds, secondEnvelope, secondCoefficient);
        own (shaped.noiseSeconds, noiseEnvelope, noiseCoefficient);
        pitchEnvelope = 1.0f;
        pitchCoefficient = coefficientFor (shaped.dropSeconds, soundRate);
        postEnvelope = 1.0f;
        postCoefficient = coefficientFor (shaped.postEnvSeconds, soundRate);
        postFilter = {};
        postCountdown = 0;

        const auto filterRatio = (double) ratio;
        tone.set (shaped.noiseHz * filterRatio, shaped.noiseQ, rate);
        metalFilter.set (shaped.metalHz * filterRatio, 0.8, rate);

        colorState = 0.0f;
        heldCount = 0;
        setColor (shaped.color);

        // Le modulazioni: LFO al tempo vero (o del brano, con SYNC), ENV con i tempi del suono
        using Mod = DrumSounds::Recipe::Mod;
        modRandom = (seed ^ 0x9e3779b9u) != 0 ? (seed ^ 0x9e3779b9u) : 1;
        modCountdown = 0;
        auto widthMoves = false;

        for (size_t i = 0; i < shaped.mods.size(); ++i)
        {
            const auto& mod = shaped.mods[i];
            auto& state = modStates[i];
            state = {};

            if (! mod.on || std::abs (mod.amount) < 0.001f)
                continue;

            modulated = true;
            widthMoves = widthMoves || mod.target == Mod::Target::width;
            const auto& divisions = DrumSounds::syncDivisions();
            const auto hz = mod.sync ? settings.bpm / 60.0 / divisions[(size_t) juce::jlimit (0, (int) divisions.size() - 1, mod.division)].beats
                                     : (double) mod.rate;
            state.increment = hz / rate;
            modRandom ^= modRandom << 13;
            modRandom ^= modRandom >> 17;
            modRandom ^= modRandom << 5;
            state.held = (float) modRandom / 2147483648.0f - 1.0f;
            state.rising = mod.attack > 0.0005f;
            state.level = state.rising ? 0.0f : 1.0f;
            state.attackStep = (float) (1.0 / (std::max (0.0005, (double) mod.attack) * soundRate));
            state.decayCoefficient = coefficientFor (mod.decay, soundRate);
        }

        // Width: tre passa-tutto (0,7, 2,1 e 4,3 millesimi) sciolgono la parte che va ai lati
        wide = shaped.width > 0.0f || widthMoves;

        if (wide)
        {
            std::fill (sideLines.begin(), sideLines.end(), 0.0f);
            sideIndex = {};
            sidePost = {};
            const std::array<double, 3> milliseconds { 0.7, 2.1, 4.3 };

            for (size_t i = 0; i < sideLengths.size(); ++i)
                sideLengths[i] = juce::jlimit (1, 1023, (int) (milliseconds[i] * 0.001 * rate));
        }

        if (shaped.post == 'c')
        {
            std::fill (combLine.begin(), combLine.end(), 0.0f);
            std::fill (combSide.begin(), combSide.end(), 0.0f);
            combIndex = 0;
            combDamp = combSideDamp = 0.0f;
        }

        applyTrim();
        return;
    }

    switch (settings.sound)
    {
        case Sound::kick:      shortCoefficient = coefficientFor (0.03 + 0.05 * c, soundRate); break;
        case Sound::snare:     shortCoefficient = coefficientFor (settings.decaySeconds * 0.6, soundRate);
                               tone.set (1500.0 * ratio, 0.7, rate); break;
        case Sound::clap:      shortCoefficient = coefficientFor (0.012, soundRate);
                               tone.set (1100.0 * ratio, 1.5, rate); break;
        case Sound::rimshot:   shortCoefficient = coefficientFor (0.01, soundRate);
                               tone.set (1700.0 * ratio, 2.0, rate); break;
        case Sound::lowTom:
        case Sound::midTom:
        case Sound::highTom:   shortCoefficient = coefficientFor (0.08, soundRate); break;
        case Sound::closedHat:
        case Sound::openHat:   tone.set ((5500.0 + 5000.0 * c) * ratio, 0.9, rate); break;
        case Sound::cymbal:    tone.set ((3500.0 + 5000.0 * c) * ratio, 0.8, rate); break;
        case Sound::cowbell:   shortCoefficient = coefficientFor (0.04, soundRate);
                               tone.set (900.0 * ratio, 2.0 + 3.0 * c, rate); break;
        case Sound::claves:
        case Sound::sample:
        case Sound::synth:
        case Sound::none:      break;
    }

    applyTrim();
}

juce::int64 DrumVoice::naturalLength() const
{
    // Ogni inviluppo che parte da 1 arriva al silenzio dopo log(silenzio) / log(coefficiente) campioni: vale il più lungo
    auto samplesFor = [] (float level, float coefficient) -> double
    {
        if (level <= 0.0f)
            return 0.0;

        return coefficient <= 0.0f ? 1.0 : coefficient >= 1.0f ? 1.0e12 : std::log (silence) / std::log ((double) coefficient);
    };

    auto length = std::max ({ samplesFor (envelope, envelopeCoefficient), samplesFor (shortEnvelope, shortCoefficient),
                              samplesFor (noiseEnvelope, noiseCoefficient), samplesFor (secondEnvelope, secondCoefficient) });

    // Il gate lo chiude prima
    if (settings.sound == Sound::synth && shaped.gate > 0.0f)
        length = std::min (length, shaped.gate * rate / ratio + 0.01 * rate);

    return (juce::int64) std::ceil (std::min (length, 30.0 * rate));
}

double DrumVoice::naturalSeconds (const DrumSettings& settings)
{
    DrumVoice voice;
    auto whole = settings;
    whole.start = 0.0f;
    whole.end = 1.0f;
    whole.fadeOutSeconds = 0.0f;
    voice.start (whole, 0, 48000.0, 1);
    return voice.active ? (double) voice.naturalLength() / 48000.0 : 0.0;
}

// Inizio e Fine di un suono fatto dal codice: si salta avanti fino all'Inizio (il colpo si calcola e non si sente),
// e alla Fine si spegne, sfumando in Fade out (almeno 2 ms)
void DrumVoice::applyTrim()
{
    const auto start = juce::jlimit (0.0f, 1.0f, settings.start), end = juce::jlimit (0.0f, 1.0f, settings.end);
    const auto trimmed = start > 0.0005f || end < 0.9995f || settings.fadeOutSeconds > 0.0005f;

    if (! active || ! trimmed)
        return;

    const auto length = naturalLength();
    endAge = std::max ((juce::int64) 1, (juce::int64) (end * (double) length));
    fadeOutSamples = std::max ((double) endFadeSeconds, (double) settings.fadeOutSeconds) * rate;

    // Al massimo 2 secondi da saltare: un colpo che parte a metà di un piatto lunghissimo comincia un po' prima
    const auto skip = std::min ((juce::int64) (start * (double) length), (juce::int64) (2.0 * rate));

    for (juce::int64 i = 0; i < skip; ++i)
        next();
}

void DrumVoice::stop()
{
    active = false;
    settings.sample.reset(); // non è mai l'ultima copia: Sol Drum ne tiene una sul thread della finestra
}

void DrumVoice::choke()
{
    if (active && chokeStep <= 0.0f)
        chokeStep = (float) (1.0 / (chokeSeconds * rate));
}

// Release: la stessa discesa del choke, lunga quanto Release (un choke già partito resta, è più corto)
void DrumVoice::release()
{
    if (active && settings.releaseSeconds >= 0.0f)
        chokeStep = std::max (chokeStep, (float) (1.0 / (std::max (0.002, (double) settings.releaseSeconds) * rate)));
}

float DrumVoice::next()
{
    const auto t = (double) age / rate * baseRatio; // il tempo del suono: scorre più piano con il Tono abbassato (non con la rotella)
    const auto c = settings.character;
    auto value = 0.0f;

    auto sine = [this] (size_t index, double frequency)
    {
        phases[index] += frequency / rate;
        return (float) std::sin (twoPi * phases[index]);
    };

    switch (settings.sound)
    {
        case Sound::kick:
        {
            // Il tono parte alto e scende in fretta: più Punch, più salto e più schiocco
            const auto frequency = 50.0 * ratio * (1.0 + (1.5 + 4.0 * c) * shortEnvelope);
            const auto click = t < 0.003 ? noise() * c * 0.5f * (float) (1.0 - t / 0.003) : 0.0f;
            auto body = sine (0, frequency);

            // Abbassata, la cassa scende dove le casse non arrivano: un po' di saturazione aggiunge
            // armoniche più alte e si continua a sentirla
            if (ratio < 0.99f)
            {
                const auto amount = 1.0f + 4.0f * (1.0f - ratio);
                body = std::tanh (body * amount) / std::tanh (amount);
            }

            value = body * envelope + click;
            break;
        }

        case Sound::snare:
        {
            tone.process (noise());
            const auto body = (sine (0, 185.0 * ratio) + 0.6f * sine (1, 330.0 * ratio)) * 0.5f * shortEnvelope;
            value = body * (1.0f - 0.5f * c) + tone.high * envelope * (0.3f + 0.9f * c);
            break;
        }

        case Sound::clap:
        {
            // Quattro "mani" vicine, poi la coda: Mani allarga lo spazio tra una e l'altra
            const auto spacing = 0.006 + 0.01 * c;
            const auto burst = t < spacing * 4.0 ? (float) std::pow (1.0 - std::fmod (t, spacing) / spacing, 3.0) : 0.0f;
            tone.process (noise());
            value = tone.band * (burst * 1.4f + envelope * (t >= spacing * 3.0 ? 1.0f : 0.0f)) * 1.6f;
            break;
        }

        case Sound::rimshot:
        {
            tone.process (noise());
            value = (sine (0, 1700.0 * ratio) * 0.6f + sine (1, 455.0 * ratio) * 0.5f) * envelope * (1.0f - 0.5f * c)
                    + tone.band * shortEnvelope * (0.5f + c);
            break;
        }

        case Sound::lowTom:
        case Sound::midTom:
        case Sound::highTom:
        {
            const auto base = settings.sound == Sound::lowTom ? 95.0 : settings.sound == Sound::midTom ? 140.0 : 200.0;
            const auto frequency = base * ratio * (1.0 + 0.8 * c * shortEnvelope);
            value = (sine (0, frequency) + noise() * 0.04f) * envelope;
            break;
        }

        case Sound::closedHat:
        case Sound::openHat:
        case Sound::cymbal:
        {
            auto metal = 0.0f;

            for (size_t i = 0; i < metalFrequencies.size(); ++i)
            {
                phases[i] += metalFrequencies[i] * ratio * (settings.sound == Sound::cymbal ? 1.3 : 1.0) / rate;
                metal += square (phases[i]);
            }

            tone.process (metal / 6.0f + (settings.sound == Sound::cymbal ? noise() * 0.15f : 0.0f));
            value = tone.high * envelope * 1.6f;
            break;
        }

        case Sound::cowbell:
        {
            phases[0] += 540.0 * ratio / rate;
            phases[1] += 800.0 * ratio / rate;
            tone.process ((square (phases[0]) + square (phases[1])) * 0.5f);
            value = tone.band * (0.6f * shortEnvelope + 0.4f * envelope) * 1.4f;
            break;
        }

        case Sound::claves:
            value = sine (0, 2500.0 * ratio) * envelope * (0.7f + 0.3f * c);
            break;

        case Sound::synth:
            value = nextFromRecipe (t);
            break;

        case Sound::sample:
        case Sound::none:
            break;
    }

    envelope *= envelopeCoefficient;
    shortEnvelope *= shortCoefficient;
    ++age;

    if (settings.cutoff < 19900.0f)
    {
        outputFilter.process (value);
        value = outputFilter.low;

        if (wide)
        {
            outputFilterRight.process (sideValue); // (per i campioni è il canale destro)
            sideValue = outputFilterRight.low;
        }
    }

    return value;
}

float DrumVoice::nextFromRecipe (double t)
{
    using Wave = DrumSounds::Recipe::Wave;
    using Target = DrumSounds::Recipe::Mod::Target;
    const auto& r = shaped;
    auto value = 0.0f, sides = 0.0f; // sides: rumore, mani e metallo (con Width vanno ai lati)

    if (modulated)
        advanceMods();

    auto moved = [this] (Target target) { return modSum[(size_t) target]; };

    // Tone 1 e Tone 2, che partono drop volte più alti e scendono. Tone 2 può muovere Tone 1 (FM) o moltiplicarsi
    // con lui (ring); con il suo tempo suona a parte, se no sta dentro Tone 1
    if (r.body > 0.0f)
    {
        const auto glide = 1.0 + (double) r.drop * pitchEnvelope;
        auto second = 0.0f;

        // L'onda WT: dalla sua posizione si sposta di Sweep (arrivandoci in Sweep time)
        auto oscillator = [this] (Wave wave, const DrumSounds::Recipe::Table& table, float sweep, float moveBy, double phase, double frequency)
        {
            if (wave != Wave::table)
                return waveAt (wave, phase);

            return DrumWavetables::sample (table.index, table.position + table.sweep * (1.0f - sweep) + moveBy, phase, frequency, rate);
        };

        if (r.second > 0.0f)
        {
            auto frequency = r.second * ratio * glide;

            if (modulated)
                frequency *= std::pow (2.0, 2.0 * moved (Target::tone2Pitch)); // Amount al massimo: due ottave

            phases[1] += frequency / rate;
            second = oscillator (r.secondWave, r.secondTable, secondSweep, modulated ? moved (Target::position2) : 0.0f, phases[1], frequency);
        }

        auto frequency = r.body * ratio * glide;
        auto fm = r.fm;

        if (modulated)
        {
            frequency *= std::pow (2.0, 2.0 * moved (Target::tone1Pitch));
            fm = std::max (0.0f, fm + 5.0f * moved (Target::fm));
        }

        phases[0] += frequency / rate;
        const auto first = oscillator (r.bodyWave, r.bodyTable, bodySweep, modulated ? moved (Target::position1) : 0.0f,
                                       phases[0] + (fm > 0.0f ? fm * second / twoPi : 0.0), frequency);
        const auto secondPart = r.second > 0.0f ? r.secondLevel * (r.ring ? first * second : second) : 0.0f;
        const auto ownSecond = r.secondSeconds > 0.0f;
        auto body = first + (ownSecond ? 0.0f : secondPart);

        if (r.drive > 0.0f)
            body = std::tanh (body * (1.0f + r.drive)) / std::tanh (1.0f + r.drive);

        value += r.bodyLevel * body * (r.bodySeconds > 0.0f ? shortEnvelope : envelope);

        if (ownSecond)
            value += secondPart * secondEnvelope;
    }

    // Il colore e il filtro del rumore mossi dalle modulazioni (ricalcolati ogni 16 campioni)
    if (modulated && modCountdown-- <= 0)
    {
        modCountdown = 15;

        setColor (juce::jlimit (-1.0f, 1.0f, r.color + moved (Target::noiseColor)));

        tone.set (r.noiseHz * (double) ratio * std::pow (2.0, 4.0 * moved (Target::noiseCutoff)), r.noiseQ, rate);
    }

    // Il rumore (con il suo colore, granuloso se digitale) filtrato; con le mani: colpi vicini, poi la coda
    if (r.noise > 0.0f)
    {
        auto source = 0.0f;

        if (r.digital)
        {
            if (heldCount-- <= 0)
            {
                heldNoise = noise();
                heldCount = 7;
            }

            source = heldNoise;
        }
        else
        {
            source = noise();
        }

        if (colorNow < -0.001f)
        {
            colorState += colorCoefficient * (source - colorState);
            source = colorState * colorGain;
        }
        else if (colorNow > 0.001f)
        {
            colorState += colorCoefficient * (source - colorState);
            source = (source - colorState) * colorGain;
        }

        tone.process (source);
        const auto filtered = r.filter == 'l' ? tone.low : r.filter == 'b' ? tone.band * 1.6f : tone.high;
        auto level = r.noiseSeconds > 0.0f ? noiseEnvelope : envelope;

        if (r.hands > 0)
        {
            const auto spacing = (double) r.handSpacing;
            const auto burst = t < spacing * r.hands ? (float) std::pow (1.0 - std::fmod (t, spacing) / spacing, 3.0) * 1.4f : 0.0f;
            level = burst + (t >= spacing * (r.hands - 1) ? level : 0.0f);
        }

        const auto part = r.noise * filtered * level;
        value += part;
        sides += part;
    }

    // Il metallo: le sei quadre della 808, più alte, e un passa-alto (con il tempo del rumore, se ne ha uno)
    if (r.metal > 0.0f)
    {
        auto metal = 0.0f;

        for (size_t i = 0; i < metalFrequencies.size(); ++i)
        {
            phases[i + 2] += metalFrequencies[i] * r.metalScale * ratio / rate; // 0 e 1 sono dei toni
            metal += square (phases[i + 2]);
        }

        metalFilter.process (metal / 6.0f);
        const auto part = r.metal * metalFilter.high * (r.noiseSeconds > 0.0f ? noiseEnvelope : envelope) * 1.6f;
        value += part;
        sides += part;
    }

    // Lo schiocco: un soffio di rumore, o un colpo intonato
    if (r.click > 0.0f && t < r.clickSeconds)
    {
        const auto fade = (float) (1.0 - t / r.clickSeconds);
        value += (r.clickHz > 0.0f ? (float) std::sin (twoPi * r.clickHz * t) : noise()) * r.click * fade;
    }

    // Width: la parte ai lati passa dai tre passa-tutto (diventa diversa da quella al centro, ma in mono si annulla)
    auto side = 0.0f;

    if (wide)
    {
        const auto width = modulated ? juce::jlimit (0.0f, 1.0f, r.width + moved (Target::width)) : r.width;
        auto x = sides;

        for (size_t i = 0; i < sideLengths.size(); ++i)
        {
            auto& slot = sideLines[i * 1024 + (size_t) sideIndex[i]];
            const auto delayed = slot;
            const auto w = x + 0.6f * delayed;
            x = delayed - 0.6f * w;
            slot = w;
            sideIndex[i] = (sideIndex[i] + 1) % sideLengths[i];
        }

        side = x * width;
    }

    // Il filtro di tutto il suono, che si apre o si chiude con il suo inviluppo (ricalcolato ogni 16 campioni); il
    // pettine invece risuona all'altezza che l'inviluppo sposta
    if (r.post != 0)
    {
        if (postCountdown-- <= 0)
        {
            const auto moveBy = modulated ? moved (Target::filterCutoff) : 0.0f;

            if (r.post == 'c')
                combDelay = juce::jlimit (2.0, 8190.0, rate / (r.combHz * ratio * std::pow (2.0, (double) r.postEnv * postEnvelope + 2.0 * moveBy)));
            else
                postFilter.set (r.postHz * ratio * std::pow (2.0, (double) r.postEnv * postEnvelope) * (modulated ? std::pow (2.0, 4.0 * moveBy) : 1.0),
                                r.postQ, rate);

            if (wide)
            {
                sidePost.g = postFilter.g; // gli stessi coefficienti, il suo stato
                sidePost.k = postFilter.k;
            }

            postCountdown = 15;
        }

        if (r.post == 'c')
        {
            value = comb (combLine, combDamp, value);
            ringing = std::max (std::abs (value), ringing * 0.999f); // quanto risuona ancora (il colpo finisce dopo)

            if (wide)
                side = comb (combSide, combSideDamp, side);

            combIndex = (combIndex + 1) & 8191;
        }
        else
        {
            postFilter.process (value);
            value = r.post == 'l' ? postFilter.low : r.post == 'h' ? postFilter.high : r.post == 'b' ? postFilter.band * 1.6f
                                                                                     : postFilter.low + postFilter.high;

            if (wide)
            {
                sidePost.process (side);
                side = r.post == 'l' ? sidePost.low : r.post == 'h' ? sidePost.high : r.post == 'b' ? sidePost.band * 1.6f
                                                                                    : sidePost.low + sidePost.high;
            }
        }
    }

    // Drive: anche i lati si schiacciano quanto il centro
    if (r.outDrive > 0.0f)
    {
        const auto amount = 1.0f + r.outDrive * 8.0f;
        const auto before = value;
        value = std::tanh (value * amount) / std::tanh (amount);

        if (wide)
            side *= std::abs (before) > 1.0e-6f ? value / before : amount / std::tanh (amount);
    }

    // Crush: meno bit, a scalini (al massimo 3 bit)
    const auto crush = modulated ? juce::jlimit (0.0f, 1.0f, r.crush + moved (Target::crush)) : r.crush;

    if (crush > 0.0f)
    {
        const auto steps = std::pow (2.0f, 16.0f - 13.0f * crush);
        value = std::round (value * steps) / steps;
    }

    // Il gate: passato il suo tempo il suono si chiude in 10 millesimi
    if (r.gate > 0.0f && t >= r.gate)
    {
        if (gateStep <= 0.0f)
            gateStep = (float) (1.0 / (0.01 * rate));

        gateGain = std::max (0.0f, gateGain - gateStep);
    }

    pitchEnvelope *= pitchCoefficient;
    noiseEnvelope *= noiseCoefficient;
    secondEnvelope *= secondCoefficient;
    postEnvelope *= postCoefficient;
    bodySweep *= bodySweepCoefficient;
    secondSweep *= secondSweepCoefficient;

    const auto level = modulated ? std::max (0.0f, 1.0f + moved (Target::level)) : 1.0f;
    sideValue = side * gateGain * r.balance * level;

    if (modulated)
        return value * gateGain * r.balance * level;

    return value * gateGain * r.balance;
}

void DrumVoice::render (float* left, float* right, int numSamples, float* spaceLeft, float* spaceRight)
{
    if (! active)
        return;

    // La rotella (U e D nel Tracker): l'altezza scivola, un passo per blocco; il tempo del suono no
    bend += (bendTarget - bend) * std::min (1.0f, (float) numSamples / 240.0f);
    ratio = baseRatio * bend;

    // Il volume che scivola (V nel Tracker): un passo per blocco, il blocco usa la media
    const auto pressureBefore = pressureNow;
    pressureNow += (pressureTarget - pressureNow) * std::min (1.0f, (float) numSamples / 480.0f);

    // Pan a bilanciamento, come nel mixer: al centro i due lati restano pieni
    const auto gain = settings.gain * balanceFor (settings.sound) * 0.5f * (pressureBefore + pressureNow);
    const auto leftGain = gain * (settings.pan > 0.0f ? 1.0f - settings.pan : 1.0f);
    const auto rightGain = gain * (settings.pan < 0.0f ? 1.0f + settings.pan : 1.0f);

    if (reversedData != nullptr)
    {
        renderReversed (left, right, numSamples, leftGain, rightGain);
        return;
    }

    if (settings.sound == Sound::sample)
    {
        renderSample (left, right, numSamples, leftGain, rightGain);
        return;
    }

    // Con lo Space una parte del colpo va lì (Mix), e quello diretto si abbassa un po'
    const auto spaced = spaceLeft != nullptr && spaceRight != nullptr && getSpace() != DrumSounds::Recipe::Space::off;
    const auto wet = spaced ? shaped.spaceMix : 0.0f;
    const auto dry = 1.0f - 0.5f * wet;
    const auto stereo = wide || spaced;

    for (int i = 0; i < numSamples; ++i)
    {
        // Accorciato: prima della Fine sfuma, alla Fine si spegne
        auto trimGain = 1.0f;

        if (endAge >= 0)
        {
            const auto remaining = (double) (endAge - age);

            if (remaining <= 0.0)
            {
                stop();
                return;
            }

            trimGain = (float) std::min (1.0, remaining / fadeOutSamples);
        }

        const auto value = next() * chokeGain * attackGain * trimGain;

        if (stereo)
        {
            // Width: la parte ai lati va a sinistra e (rovesciata) a destra
            const auto side = sideValue * chokeGain * attackGain * trimGain;
            auto valueLeft = (value + side) * leftGain, valueRight = (value - side) * rightGain;
            crush (valueLeft, valueRight);
            left[i] += valueLeft * dry;
            right[i] += valueRight * dry;

            if (spaced)
            {
                spaceLeft[i] += valueLeft * wet;
                spaceRight[i] += valueRight * wet;
            }
        }
        else
        {
            auto valueLeft = value * leftGain, valueRight = value * rightGain;
            crush (valueLeft, valueRight);
            left[i] += valueLeft;
            right[i] += valueRight;
        }

        if (chokeStep > 0.0f)
            chokeGain -= chokeStep;

        attackGain = std::min (1.0f, attackGain + attackStep);

        // Finito: inviluppi sotto -66 dB, chiuso da un altro pad o dal gate
        if (chokeGain <= 0.0f || gateGain <= 0.0f
            || (envelope < silence && shortEnvelope < silence && noiseEnvelope < silence && secondEnvelope < silence && ringing < silence))
        {
            stop();
            return;
        }
    }
}

void DrumVoice::renderSample (float* left, float* right, int numSamples, float leftGain, float rightGain)
{
    const auto& audio = settings.sample->audio;
    const auto length = audio.getNumSamples();
    const auto* sourceLeft = audio.getReadPointer (0);
    const auto* sourceRight = audio.getReadPointer (audio.getNumChannels() > 1 ? 1 : 0);
    const auto fadeSamples = std::max ((double) endFadeSeconds, (double) settings.fadeOutSeconds) * rate; // Fade out (almeno 2 ms)
    const auto filtered = settings.cutoff < 19900.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        // Prima della Fine sfuma (Fade out, almeno 2 ms): tagliato a metà, il campione non fa "clic"
        const auto remaining = (settings.reverse ? position - stopAt : stopAt - position) / std::abs (step);

        if (remaining <= 0.0)
        {
            stop();
            return;
        }

        const auto gain = envelope * attackGain * chokeGain * (float) std::min (1.0, remaining / fadeSamples);
        auto valueLeft = AudioSample::valueAt (sourceLeft, length, position) * gain;
        auto valueRight = AudioSample::valueAt (sourceRight, length, position) * gain;

        if (filtered)
        {
            outputFilter.process (valueLeft);
            outputFilterRight.process (valueRight);
            valueLeft = outputFilter.low;
            valueRight = outputFilterRight.low;
        }

        crush (valueLeft, valueRight);
        left[i] += valueLeft * leftGain;
        right[i] += valueRight * rightGain;

        position += step * bend;
        envelope *= envelopeCoefficient;
        attackGain = std::min (1.0f, attackGain + attackStep);

        if (chokeStep > 0.0f)
            chokeGain -= chokeStep;

        if (chokeGain <= 0.0f || (decays && envelope < silence))
        {
            stop();
            return;
        }
    }
}

void DrumVoice::startReversed (const DrumSettings& newSettings, int padIndex, double newSampleRate, const float* buffer, int length)
{
    start (newSettings, padIndex, newSampleRate, 1); // il volume, il pan, l'attacco e la chiusura come un colpo normale
    reversedData = buffer;
    reversedLength = length;
    reversedPosition = 0.0;
    active = buffer != nullptr && length > 1;
}

// Dalla coda all'attacco: all'inizio c'è già il silenzio della coda, alla fine (l'attacco) sfuma in 3 ms (niente "clic")
void DrumVoice::renderReversed (float* left, float* right, int numSamples, float leftGain, float rightGain)
{
    const auto fadeSamples = 0.003 * rate;

    for (int i = 0; i < numSamples; ++i)
    {
        const auto remaining = (double) (reversedLength - 1) - reversedPosition;

        if (remaining <= 0.0)
        {
            stop();
            return;
        }

        const auto gain = chokeGain * (float) std::min (1.0, remaining / std::max (1.0, fadeSamples * bend));
        const auto value = AudioSample::valueAt (reversedData, reversedLength, remaining) * gain;
        auto valueLeft = value * leftGain, valueRight = value * rightGain;
        crush (valueLeft, valueRight);
        left[i] += valueLeft;
        right[i] += valueRight;
        reversedPosition += bend;

        if (chokeStep > 0.0f)
            chokeGain -= chokeStep;

        if (chokeGain <= 0.0f)
        {
            stop();
            return;
        }
    }
}

void DrumVoice::renderShape (const DrumSettings& settings, double sampleRate, double maxSeconds, juce::AudioBuffer<float>& out)
{
    DrumVoice voice;
    auto mono = settings;
    mono.pan = 0.0f;
    mono.gain = 1.0f;
    voice.start (mono, 0, sampleRate, 12345);

    const auto maximum = (int) (maxSeconds * sampleRate);
    out.setSize (1, maximum);
    out.clear();

    std::vector<float> scratch ((size_t) maximum, 0.0f);
    int length = 0;

    for (; length < maximum && voice.isActive(); length += 256)
        voice.render (out.getWritePointer (0, length), scratch.data() + length, std::min (256, maximum - length));

    out.setSize (1, std::max (1, std::min (length, maximum)), true);
}
