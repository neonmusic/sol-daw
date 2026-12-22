#include "SolPadVoice.h"
#include "PadWavetables.h"

namespace
{
    constexpr double twoPi = juce::MathConstants<double>::twoPi;
    constexpr int controlInterval = 16;
    constexpr float outputScale = 0.3f; // un accordo di cinque note con tutti gli strati resta sotto lo zero

    double frequencyOf (double note) { return 440.0 * std::pow (2.0, (note - 69.0) / 12.0); }

    double polyBlep (double t, double dt)
    {
        if (t < dt)
        {
            t /= dt;
            return t + t - t * t - 1.0;
        }

        if (t > 1.0 - dt)
        {
            t = (t - 1.0) / dt;
            return t * t + t + t + 1.0;
        }

        return 0.0;
    }

    // Warp: la fase si piega (più veloce in un punto, più lenta in un altro), l'onda diventa più chiara
    double warped (double phase, float amount)
    {
        if (amount <= 0.0f)
            return phase;

        const auto p = phase - std::floor (phase);
        return p - 3.0 * amount * (-p * p * p + 1.5 * p * p - 0.5 * p);
    }

    // Il bilanciamento di uno strato: al centro tutti e due a 1, tutto da una parte l'altro lato si spegne
    std::array<float, 2> balance (float pan)
    {
        pan = juce::jlimit (-1.0f, 1.0f, pan);
        return { std::min (1.0f, 1.0f - pan), std::min (1.0f, 1.0f + pan) };
    }
}

//==============================================================================

void SolPadVoice::Svf::set (double cutoff, double q, double sampleRate)
{
    g = (float) std::tan (juce::MathConstants<double>::pi * juce::jlimit (20.0, sampleRate * 0.45, cutoff) / sampleRate);
    k = (float) (1.0 / std::max (0.1, q));
}

float SolPadVoice::Svf::process (float input)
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
    return band;
}

void SolPadVoice::Envelope::set (const juce::ADSR::Parameters& parameters, double sampleRate)
{
    sampleRate = std::max (1.0, sampleRate);
    attack = parameters.attack < 0.0005f ? 1.0f : (float) (1.0 - std::exp (-1.466 / (parameters.attack * sampleRate)));
    decay = (float) std::exp (-3.0 / (std::max (0.001f, parameters.decay) * sampleRate));
    release = (float) std::exp (-3.0 / (std::max (0.003f, parameters.release) * sampleRate));
    sustain = juce::jlimit (0.0f, 1.0f, parameters.sustain);
}

float SolPadVoice::Envelope::next()
{
    switch (stage)
    {
        case Stage::attack:
            value += (1.3f - value) * attack;

            if (value >= 1.0f)
            {
                value = 1.0f;
                stage = Stage::decay;
            }
            break;

        case Stage::decay:
            value = sustain + (value - sustain) * decay;

            if (std::abs (value - sustain) < 1.0e-3f)
            {
                value = sustain;
                stage = sustain > 0.0f ? Stage::sustain : Stage::idle;
            }
            break;

        case Stage::sustain:
            value += (sustain - value) * 0.002f;
            break;

        case Stage::release:
            value *= release;

            if (value < 1.0e-3f)
                reset();
            break;

        case Stage::idle:
            break;
    }

    return value;
}

//==============================================================================

void SolPadVoice::setSettings (const PadSettings& newSettings)
{
    settings = newSettings;
    rate = std::max (1.0, getSampleRate());
    ampEnvelope.set (settings.amp, rate);
    fadeInLength = std::max (1, (int) (0.002 * rate));
    fadeOutLength = std::max (1, (int) (0.003 * rate));
}

bool SolPadVoice::canPlaySound (juce::SynthesiserSound* sound)
{
    return dynamic_cast<SolPadSound*> (sound) != nullptr;
}

float SolPadVoice::nextRandom()
{
    random ^= random << 13;
    random ^= random >> 17;
    random ^= random << 5;
    return (float) ((double) random / 2147483648.0 - 1.0);
}

void SolPadVoice::startNote (int midiNoteNumber, float velocity, juce::SynthesiserSound*, int currentPitchWheelPosition)
{
    rate = std::max (1.0, getSampleRate());
    const auto sounding = ampEnvelope.isActive() && fadeOut < 0;

    noteNumber = midiNoteNumber;
    targetNote = midiNoteNumber;
    currentNote = glideFrom >= 0.0 && settings.glide > 0.0f ? glideFrom : (double) midiNoteNumber;
    glideFrom = -1.0;
    velocityGain = 1.0f - settings.velocity * (1.0f - juce::jlimit (0.0f, 1.0f, velocity));
    pitchWheelMoved (currentPitchWheelPosition);
    noteSeconds = 0.0;
    fadeOut = -1;

    // Una voce nuova parte pulita, con le copie a fasi diverse (il pad si apre subito, senza il "phaser" dell'inizio);
    // una voce che suonava ancora prosegue da dov'è (niente scatti)
    if (! sounding)
    {
        for (size_t i = 0; i < maxUnison; ++i)
        {
            wavePhases[i] = (nextRandom() + 1.0f) * 0.5f;
            analogPhases[i] = (nextRandom() + 1.0f) * 0.5f;
            drift[i] = driftTarget[i] = nextRandom();
        }

        depthPhase = fifthPhase = subPhase = 0.0;

        for (auto& filter : filters)
            filter.reset();

        for (auto* bank : { &textureBand, &textureBand2, &dropBand })
            for (auto& filter : *bank)
                filter.reset();

        textureLow = {};
        crackle = {};
        dropEnergy = {};
        ampEnvelope.reset();
        fadeIn = 0;
        textureTime = (nextRandom() + 1.0f) * 20.0f;
    }

    ampEnvelope.set (settings.amp, rate);
    ampEnvelope.noteOn();
    controlCountdown = 0;
}

void SolPadVoice::glideTo (int midiNoteNumber)
{
    noteNumber = midiNoteNumber;
    targetNote = midiNoteNumber;

    if (settings.glide <= 0.0f)
        currentNote = targetNote;
}

void SolPadVoice::stopNote (float, bool allowTailOff)
{
    if (allowTailOff)
        ampEnvelope.noteOff();
    else if (fadeOut < 0)
        fadeOut = fadeOutLength;
}

void SolPadVoice::pitchWheelMoved (int newPitchWheelValue)
{
    bendSemitones = (newPitchWheelValue - 8192) / 8192.0 * pitchBendRangeSemitones;
}

//==============================================================================

void SolPadVoice::updateControls()
{
    using T = PadSettings::Target;
    const auto& s = settings;

    // L'altezza che scivola (Glide)
    if (s.glide > 0.0f)
        currentNote = targetNote + (currentNote - targetNote) * std::exp (-controlInterval / (s.glide * rate));
    else
        currentNote = targetNote;

    const auto pitch = currentNote + bendSemitones + s.moved (T::pitch) * 2.0;

    // Le copie dell'Unison: stonate in modo simmetrico, aperte ai lati
    copies = juce::jlimit (1, maxUnison, s.unison);
    const auto detune = juce::jlimit (0.0f, 1.0f, s.detune + s.moved (T::detune) * 0.5f);
    const auto spreadCents = std::pow (detune, 1.5f) * 45.0f;
    const auto pitchA = pitch + 12.0 * s.wave.octave + s.wave.semitones + s.wave.cents / 100.0;
    const auto pitchB = pitch + 12.0 * s.analog.octave + s.analog.semitones + s.analog.cents / 100.0;
    const auto driftStep = 1.0f - std::exp (-(float) controlInterval / (0.4f * (float) rate));
    const auto rerollChance = 2.0f * controlInterval / (float) rate;

    for (int i = 0; i < copies; ++i)
    {
        const auto u = copies > 1 ? 2.0f * (float) i / (float) (copies - 1) - 1.0f : 0.0f;
        const auto offset = u * spreadCents / 100.0f;

        if ((nextRandom() + 1.0f) * 0.5f < rerollChance)
            driftTarget[(size_t) i] = nextRandom();

        drift[(size_t) i] += (driftTarget[(size_t) i] - drift[(size_t) i]) * driftStep;

        waveIncrements[(size_t) i] = frequencyOf (pitchA + offset) / rate;
        analogIncrements[(size_t) i] = frequencyOf (pitchB + offset + drift[(size_t) i] * s.analog.drift * 0.25) / rate;

        const auto angle = (u * s.spread + 1.0f) * juce::MathConstants<float>::pi * 0.25f;
        copyLeft[(size_t) i] = std::cos (angle) * juce::MathConstants<float>::sqrt2;
        copyRight[(size_t) i] = std::sin (angle) * juce::MathConstants<float>::sqrt2;
    }

    warp = juce::jlimit (0.0f, 1.0f, s.wave.warp + s.moved (T::aWarp));
    waveLevel = PadWavetables::levelFor (frequencyOf (pitchA + spreadCents / 100.0) * (1.0 + warp * 2.0), rate);
    const auto swept = s.wave.sweep * (float) std::min (1.0, noteSeconds / std::max (0.1f, s.wave.sweepTime));
    wavePosition = juce::jlimit (0.0f, 1.0f, s.wave.position + s.moved (T::aPosition) + swept);
    pulse = juce::jlimit (0.05f, 0.95f, s.analog.pulse + s.moved (T::pulse) * 0.4f);

    depthIncrement = frequencyOf (currentNote + bendSemitones + 12.0 * s.depth.octave) / rate;
    fifthIncrement = depthIncrement * std::pow (2.0, 7.0 / 12.0);

    // I livelli degli strati: il loro volume, BLEND, gli LFO, l'assolo
    auto layerGain = [&s] (int layer, bool on, float level, T moved)
    {
        if (! on || (s.solo != 0 && s.solo != layer + 1))
            return 0.0f;

        return level * s.blend[(size_t) layer] * std::max (0.0f, 1.0f + s.moved (moved));
    };

    const auto panMove = s.moved (T::pan);
    const auto norm = 1.0f / std::sqrt ((float) copies);
    gainA = layerGain (0, s.wave.on, s.wave.level, T::levelA) * norm;
    gainB = layerGain (1, s.analog.on, s.analog.level, T::levelB) * norm;
    gainD = layerGain (3, s.depth.on, s.depth.level, T::levelD);
    panA = balance (s.wave.pan + panMove);
    panB = balance (s.analog.pan + panMove);
    const auto texture = layerGain (2, s.texture.on, s.texture.level, T::levelC);
    const auto panC = balance (s.texture.pan + panMove);
    textureGainL = texture * panC[0];
    textureGainR = texture * panC[1];

    // Il rumore di C prende forma
    const auto tone = juce::jlimit (-1.0f, 1.0f, s.texture.tone + s.moved (T::textureTone));
    const auto noteHz = frequencyOf (currentNote);

    if (texture > 0.0f)
    {
        switch (s.texture.type)
        {
            case 0: // Breath: un soffio intonato (quanto dice Key) sulla nota
            {
                const auto centre = (900.0 * (1.0 - s.texture.key) + noteHz * 2.0 * s.texture.key) * std::pow (2.0, tone * 1.5);

                for (int c = 0; c < 2; ++c)
                {
                    textureBand[(size_t) c].set (centre, 3.0, rate);
                    textureBand2[(size_t) c].set (centre * 2.7, 4.0, rate);
                }
                break;
            }

            case 1: // Wind: un fischio che sale e scende piano, quando vuole lui
            {
                if ((nextRandom() + 1.0f) * 0.5f < controlInterval / (float) rate * (0.3f + 2.0f * s.texture.motion))
                    windTarget = nextRandom();

                windNow += (windTarget - windNow) * (1.0f - std::exp (-(float) controlInterval / (0.8f * (float) rate)));
                const auto centre = 500.0 * std::pow (2.0, tone * 1.5 + windNow * 1.6);

                for (int c = 0; c < 2; ++c)
                {
                    textureBand[(size_t) c].set (centre * (c == 0 ? 1.0 : 1.12), 5.0, rate);
                    textureBand2[(size_t) c].set (centre * 1.9, 6.0, rate);
                }
                break;
            }

            case 2: // Tape: il fruscio del nastro
                for (auto& band : textureBand)
                    band.set (2500.0 * std::pow (2.0, (double) tone), 0.7, rate);
                break;

            default:
                break;
        }
    }

    // Il filtro: l'inviluppo del volume lo apre (Env), le note alte di più (Key), gli LFO e la rotella lo muovono
    if (s.filterType != 4)
    {
        const auto octaves = s.filterEnv * ampEnvelope.value * 5.0f + s.keyTrack * (float) (currentNote - 60.0) / 12.0f
                           + s.moved (T::cutoff) * 4.0f + s.modWheel * 2.0f;
        const auto cutoff = s.cutoff * std::pow (2.0f, octaves);
        const auto reso = juce::jlimit (0.0f, 1.0f, s.resonance + s.moved (T::resonance) * 0.5f);

        if (s.filterType == 0)
        {
            filters[0].set (cutoff, 0.6, rate);
            filters[1].set (cutoff, 0.6, rate);
            filters[2].set (cutoff, 0.6 + reso * reso * 8.0, rate);
            filters[3].set (cutoff, 0.6 + reso * reso * 8.0, rate);
        }
        else
        {
            for (auto& filter : filters)
                filter.set (cutoff, 0.7 + reso * reso * 10.0, rate);
        }
    }

    volumeNow = std::max (0.0f, 1.0f + s.moved (T::volume));
}

float SolPadVoice::analogSample (double& phase, double increment) const
{
    const auto t = phase;
    const auto dt = increment;
    double value;

    switch (settings.analog.shape)
    {
        case 1:
            value = (t < pulse ? 1.0 : -1.0) + polyBlep (t, dt) - polyBlep (std::fmod (t + 1.0 - pulse, 1.0), dt);
            break;

        case 2:
            value = 4.0 * std::abs (t - 0.5) - 1.0;
            break;

        case 3:
            value = std::sin (twoPi * t);
            break;

        case 4:
            value = 0.6 * (2.0 * t - 1.0 - polyBlep (t, dt))
                  + 0.5 * ((t < pulse ? 1.0 : -1.0) + polyBlep (t, dt) - polyBlep (std::fmod (t + 1.0 - pulse, 1.0), dt));
            break;

        case 0:
        default:
            value = 2.0 * t - 1.0 - polyBlep (t, dt);
            break;
    }

    phase += increment;

    if (phase >= 1.0)
        phase -= 1.0;

    return (float) value;
}

void SolPadVoice::textureSample (float& left, float& right)
{
    const auto& texture = settings.texture;
    const auto tone = juce::jlimit (-1.0f, 1.0f, texture.tone + settings.moved (PadSettings::Target::textureTone));
    std::array<float, 2> out {};

    for (size_t c = 0; c < 2; ++c)
    {
        const auto noise = nextRandom();

        switch (texture.type)
        {
            case 0: // Breath
                textureBand[c].process (noise);
                textureBand2[c].process (noise);
                out[c] = textureBand[c].band * 1.6f + textureBand2[c].band * 0.5f;
                break;

            case 1: // Wind
                textureBand[c].process (noise);
                textureBand2[c].process (noise);
                out[c] = textureBand[c].band * 2.0f + textureBand2[c].band * 0.6f;
                break;

            case 2: // Tape: fruscio e qualche crepitio
            {
                textureBand[c].process (noise);

                if ((nextRandom() + 1.0f) * 0.5f < (0.3f + texture.motion) * 1.5f / (float) rate * 60.0f)
                    crackle[c] = 0.5f + 0.5f * std::abs (nextRandom());

                const auto pop = crackle[c] * nextRandom();
                crackle[c] *= 0.85f;
                out[c] = textureBand[c].high * 0.35f + pop * 0.6f;
                break;
            }

            case 3: // Rain: gocce che risuonano, a caso, su un letto di pioggia lontana
            {
                auto impulse = 0.0f;

                if ((nextRandom() + 1.0f) * 0.5f < (5.0f + 60.0f * texture.motion) / (float) rate)
                {
                    dropBand[c].set ((1500.0 + 4500.0 * (nextRandom() + 1.0) * 0.5) * std::pow (2.0, tone * 0.7), 12.0, rate);
                    impulse = 0.5f + 0.5f * std::abs (nextRandom());
                }

                dropBand[c].process (impulse);
                textureLow[c] += (noise - textureLow[c]) * 0.05f;
                out[c] = dropBand[c].band * 3.0f + textureLow[c] * 0.25f;
                break;
            }

            case 4: // Ocean: il mare che va e viene
            default:
            {
                const auto coefficient = (float) std::min (1.0, twoPi * 400.0 * std::pow (2.0, tone * 2.0) / rate);
                textureLow[c] += (noise - textureLow[c]) * coefficient;
                const auto swell = 0.55f + 0.45f * (float) std::sin (twoPi * (0.05 + 0.25 * texture.motion) * textureTime + (double) c * 1.3);
                out[c] = textureLow[c] * 2.5f * swell * swell;
                break;
            }
        }
    }

    textureTime += 1.0 / rate;
    left = out[0];
    right = out[1];
}

void SolPadVoice::renderNextBlock (juce::AudioBuffer<float>& outputBuffer, int startSample, int numSamples)
{
    if (! ampEnvelope.isActive() && fadeOut < 0)
        return;

    auto* outLeft = outputBuffer.getWritePointer (0);
    auto* outRight = outputBuffer.getWritePointer (outputBuffer.getNumChannels() > 1 ? 1 : 0);
    const auto& s = settings;
    const auto table = s.wave.table;
    const auto depthShape = s.depth.shape;
    const auto warmth = 1.0f + 3.0f * s.depth.warmth;
    const auto warmthNorm = 1.0f / std::tanh (warmth);

    for (int n = startSample; n < startSample + numSamples; ++n)
    {
        if (--controlCountdown <= 0)
        {
            updateControls();
            controlCountdown = controlInterval;
            noteSeconds += controlInterval / rate;
        }

        const auto envelope = ampEnvelope.next();

        if (! ampEnvelope.isActive())
        {
            clearCurrentNote();
            fadeOut = -1;
            return;
        }

        auto left = 0.0f, right = 0.0f;

        if (gainA > 0.0f)
        {
            for (int i = 0; i < copies; ++i)
            {
                auto& phase = wavePhases[(size_t) i];
                const auto value = PadWavetables::sample (table, wavePosition, warped (phase, warp), waveLevel) * gainA;
                left += value * copyLeft[(size_t) i] * panA[0];
                right += value * copyRight[(size_t) i] * panA[1];
                phase += waveIncrements[(size_t) i];

                if (phase >= 1.0)
                    phase -= 1.0;
            }
        }

        if (gainB > 0.0f)
        {
            for (int i = 0; i < copies; ++i)
            {
                const auto value = analogSample (analogPhases[(size_t) i], analogIncrements[(size_t) i]) * gainB;
                left += value * copyLeft[(size_t) i] * panB[0];
                right += value * copyRight[(size_t) i] * panB[1];
            }
        }

        if (gainD > 0.0f)
        {
            auto shapeOf = [depthShape] (double phase)
            {
                const auto sine = (float) std::sin (twoPi * phase);
                return depthShape == 1 ? (float) (4.0 * std::abs (phase - 0.5) - 1.0)
                     : depthShape == 2 ? std::tanh (3.0f * sine) * 1.0037f : sine;
            };

            auto depth = shapeOf (depthPhase);

            if (s.depth.fifth > 0.0f)
                depth += shapeOf (fifthPhase) * s.depth.fifth * 0.6f;

            if (s.depth.sub > 0.0f)
            {
                depth += (float) std::sin (twoPi * subPhase) * s.depth.sub * 0.8f;
                subPhase += depthIncrement * 0.5;
                subPhase -= std::floor (subPhase);
            }

            depth = std::tanh (depth * warmth) * warmthNorm * gainD;
            left += depth;
            right += depth;
            depthPhase += depthIncrement;
            fifthPhase += fifthIncrement;
            depthPhase -= std::floor (depthPhase);
            fifthPhase -= std::floor (fifthPhase);
        }

        if (textureGainL > 0.0f || textureGainR > 0.0f)
        {
            float textureLeft, textureRight;
            textureSample (textureLeft, textureRight);
            left += textureLeft * textureGainL;
            right += textureRight * textureGainR;
        }

        // Il filtro, con un po' di saturazione morbida prima (LP 24 warm)
        switch (s.filterType)
        {
            case 0:
                left = left / (1.0f + std::abs (left) * 0.3f);
                right = right / (1.0f + std::abs (right) * 0.3f);
                filters[0].process (left);
                filters[1].process (right);
                filters[2].process (filters[0].low);
                filters[3].process (filters[1].low);
                left = filters[2].low;
                right = filters[3].low;
                break;

            case 1:
                filters[0].process (left);
                filters[1].process (right);
                left = filters[0].low;
                right = filters[1].low;
                break;

            case 2:
                filters[0].process (left);
                filters[1].process (right);
                left = filters[0].high;
                right = filters[1].high;
                break;

            case 3:
                left = filters[0].process (left);
                right = filters[1].process (right);
                break;

            default:
                break;
        }

        auto gain = envelope * velocityGain * volumeNow * outputScale;

        if (fadeIn < fadeInLength)
            gain *= (float) fadeIn++ / (float) fadeInLength;

        if (fadeOut >= 0)
        {
            gain *= (float) fadeOut / (float) fadeOutLength;

            if (--fadeOut < 0)
            {
                ampEnvelope.reset();
                clearCurrentNote();
                return;
            }
        }

        outLeft[n] += left * gain;
        outRight[n] += right * gain;
    }
}
