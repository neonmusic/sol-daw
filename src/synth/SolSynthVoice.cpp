#include "SolSynthVoice.h"
#include "../NoteChannel.h"
#include "../drum/DrumWavetables.h"

namespace
{
    constexpr double twoPi = juce::MathConstants<double>::twoPi;

    // Ammorbidisce i salti bruschi della forma d'onda, che altrimenti producono
    // armoniche sopra Nyquist che "ripiegano" (aliasing) e suonano metalliche.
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

    double pitchBendFromWheel (int wheelValue)
    {
        return (wheelValue - 8192) / 8192.0 * SolSynthVoice::pitchBendRangeSemitones;
    }

    // Con 8 voci a velocity piena il segnale resta sotto la saturazione
    constexpr float voiceHeadroom = 0.2f;
    constexpr int controlInterval = 16;

    // Un'onda di un oscillatore: t la fase (da 0 a 1), dt quanto avanza a ogni campione
    float oscillator (Waveform wave, int table, float position, double t, double dt, float pulseWidth, double frequency, double rate)
    {
        switch (wave)
        {
            case Waveform::sine:     return (float) std::sin (twoPi * t);
            case Waveform::triangle: return (float) (4.0 * std::abs (t - 0.5) - 1.0);
            case Waveform::saw:      return (float) (2.0 * t - 1.0 - polyBlep (t, dt));
            case Waveform::square:
            {
                const auto width = (double) pulseWidth;
                return (float) ((t < width ? 1.0 : -1.0) + polyBlep (t, dt) - polyBlep (std::fmod (t + 1.0 - width, 1.0), dt));
            }
            case Waveform::table:    return DrumWavetables::sample (table, position, t, frequency, rate);
        }

        return 0.0f;
    }

    double wrap (double t) { return t - std::floor (t); }
}

bool SynthSettings::isClassic() const
{
    return legacy && wave1 != Waveform::table && octave1 == 0 && level1 >= 1.0f && unison <= 1 && level2 <= 0.0f && fm <= 0.0f
           && sub <= 0.0f && noise <= 0.0f && filterType == 0 && drive <= 0.0f && std::abs (pulseWidth - 0.5f) < 1.0e-6f
           && glide < 0.001f && ! lfos[0].on && ! lfos[1].on && ! modEnv.on && ! tuning && ! tape && ! fold && ! crush && ! chaos;
}

double SynthSettings::tunedPitch (int key) const
{
    if (! tuning || scale == 0)
        return key;

    // Quarter e 19-Tone: da Root (il Do centrale, o la nota scelta) ogni tasto sale di un passo della scala
    const auto anchor = 60 + root;

    if (scale == 2)
        return anchor + (key - anchor) * 0.5;

    if (scale == 3)
        return anchor + (key - anchor) * 12.0 / 19.0;

    const auto degree = ((key - anchor) % 12 + 12) % 12;
    const auto base = (double) (key - degree);

    switch (scale)
    {
        case 1:
        {
            // Gli intervalli puri (5/4, 3/2...): quanti cent si spostano da quelli soliti
            static constexpr std::array<double, 12> just { 0.0, 11.73, 3.91, 15.64, -13.69, -1.96, -9.78, 1.96, 13.69, -15.64, 17.6, -11.73 };
            return key + just[(size_t) degree] / 100.0;
        }

        case 4:
        case 5:
        {
            // Le scale del gamelan (in cent dalla tonica): il tasto va alla nota più vicina
            static const std::vector<double> slendro { 0.0, 240.0, 480.0, 720.0, 960.0, 1200.0 };
            static const std::vector<double> pelog { 0.0, 120.0, 270.0, 540.0, 670.0, 785.0, 950.0, 1200.0 };
            const auto& notes = scale == 4 ? slendro : pelog;
            auto nearest = 0.0;

            for (auto cents : notes)
                if (std::abs (cents - degree * 100.0) < std::abs (nearest - degree * 100.0))
                    nearest = cents;

            return base + nearest / 100.0;
        }

        case 6:
        {
            // Broken: ogni tasto ha la sua stonatura (sempre la stessa), fino a mezzo semitono con Spread al massimo
            auto h = (juce::uint32) (key + 7) * 2654435761u;
            h ^= h >> 15;
            h *= 0x2c1b3c6du;
            h ^= h >> 12;
            return key + ((float) (h % 20001u) / 10000.0f - 1.0f) * spread * 0.5;
        }

        default:
            break;
    }

    return key;
}

//==============================================================================

void SolSynthVoice::Filter::set (double cutoff, double q, double rate)
{
    g = (float) std::tan (juce::MathConstants<double>::pi * juce::jlimit (20.0, rate * 0.45, cutoff) / rate);
    k = (float) (1.0 / q);
}

float SolSynthVoice::Filter::process (float input, int type)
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
    return type == 3 ? high : type == 4 ? band : low;
}

//==============================================================================

void SolSynthVoice::Envelope::set (const juce::ADSR::Parameters& parameters, double rate)
{
    rate = std::max (1.0, rate);
    attack = parameters.attack < 0.0005f ? 1.0f : (float) (1.0 - std::exp (-1.466 / (parameters.attack * rate)));
    decay = (float) std::exp (-3.0 / (std::max (0.001f, parameters.decay) * rate));
    release = (float) std::exp (-3.0 / (std::max (0.003f, parameters.release) * rate));
    sustain = juce::jlimit (0.0f, 1.0f, parameters.sustain);
}

float SolSynthVoice::Envelope::next()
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

            // Arrivato: resta lì (a zero, -60 dB, la nota è finita, anche con il tasto giù)
            if (std::abs (value - sustain) < 1.0e-3f)
            {
                value = sustain;
                stage = sustain > 0.0f ? Stage::sustain : Stage::idle;
            }
            break;

        case Stage::sustain:
            value += (sustain - value) * 0.002f; // segue Sustain se lo giri, senza scalini
            break;

        case Stage::release:
            value *= release;

            if (value < 1.0e-3f) // -60 dB: finita
                reset();
            break;

        case Stage::idle:
            break;
    }

    return value;
}

// Come prima: gli inviluppi prendono i tempi all'inizio del blocco (anche durante il rilascio)
void SolSynthVoice::setSettings (const SynthSettings& newSettings)
{
    settings = newSettings;
    adsr.setParameters (settings.ampEnvelope);
    ampCurve.set (settings.ampEnvelope, getSampleRate());
    filterCurve.set (settings.filterEnvelope, getSampleRate());
    fadeInLength = std::max (1, (int) (0.002 * getSampleRate()));
}

bool SolSynthVoice::canPlaySound (juce::SynthesiserSound* sound)
{
    return dynamic_cast<SolSynthSound*> (sound) != nullptr;
}

void SolSynthVoice::startNote (int midiNoteNumber, float velocity, juce::SynthesiserSound*, int currentPitchWheelPosition)
{
    // La voce suona ancora (in Mono la nota di prima, o una voce rubata): la nota nuova riprende da dove è
    const auto continuing = ! settings.isClassic() && ampCurve.isActive() && ampCurve.value > 1.0e-4f;

    noteNumber = midiNoteNumber;
    pitchBendSemitones = bendFromWheel (currentPitchWheelPosition);
    level = settings.velocity >= 1.0f ? velocity * voiceHeadroom : (1.0f - settings.velocity * (1.0f - velocity)) * voiceHeadroom;
    fadeOut = -1;
    startVelocity = std::max (1.0f / 127.0f, velocity);
    pressureNow = pressureTarget = 1.0f;

    // Da zero le onde partono dove passano per lo zero (il triangolo a metà salita, il dente di sega a metà)
    auto quiet = [this] (Waveform wave)
    {
        return settings.isClassic() ? 0.0 : wave == Waveform::triangle ? 0.75 : wave == Waveform::saw ? 0.5 : 0.0;
    };

    if (! continuing)
    {
        phase = quiet (settings.wave1);
        levelNow = level;
        fadeIn = 0;
    }

    updatePhaseIncrement();

    // La nota nuova (in Mono e Legato può partire da quella di prima e scivolare), con la scala di TUNING
    targetNote = settings.tunedPitch (midiNoteNumber);
    currentNote = glideFrom >= 0.0 && settings.glide >= 0.001f ? glideFrom : targetNote;
    glideFrom = -1.0;
    rollNote (midiNoteNumber);

    // Le copie dell'Unison partono da punti diversi (se no suonerebbero come una sola, all'inizio)
    random = ((juce::uint32) midiNoteNumber * 2654435761u) ^ 0x5bd1e995u;

    for (size_t u = 1; u < unisonPhases.size(); ++u)
    {
        random ^= random << 13;
        random ^= random >> 17;
        random ^= random << 5;

        if (! continuing)
            unisonPhases[u] = (double) (random % 10000u) / 10000.0;
    }

    if (! continuing)
    {
        phase2 = quiet (settings.wave2);
        subPhase = 0.0;
        colorState = 0.0f;
        filters = {};
        foldIn = foldOut = held = {};
        crushPhase = 1.0;
        volumeNow = volumeTarget = 1.0f;
        panNow = panTarget = 0.0f;
        ampCurve.reset();
        filterCurve.reset();
    }

    controlCountdown = 0;

    // Le modulazioni ripartono (gli LFO senza RETRIG continuano da dove sono)
    noteAge = 0;

    for (size_t i = 0; i < lfoPhases.size(); ++i)
    {
        lfoPhases[i] = settings.lfos[i].retrig ? 0.0 : settings.freePhases[i];
        random ^= random << 13;
        random ^= random >> 17;
        random ^= random << 5;
        lfoHeld[i] = (float) random / 2147483648.0f - 1.0f;
    }

    modEnvRising = settings.modEnv.attack > 0.0005f;
    modEnvLevel = modEnvRising ? 0.0f : 1.0f;
    modulation.fill (0.0f);

    adsr.setSampleRate (getSampleRate());
    adsr.noteOn();
    ampCurve.noteOn();
    filterCurve.noteOn();
}

void SolSynthVoice::glideTo (int midiNoteNumber)
{
    noteNumber = midiNoteNumber;
    targetNote = settings.tunedPitch (midiNoteNumber);

    if (settings.glide < 0.001f)
        currentNote = targetNote;

    updatePhaseIncrement();
}

void SolSynthVoice::stopNote (float, bool allowTailOff)
{
    if (allowTailOff)
    {
        adsr.noteOff();
        ampCurve.noteOff();
        filterCurve.noteOff();
        return;
    }

    // Fermata di colpo mentre suona: sfuma in 3 millesimi invece di tagliare (se arriva subito una nota, riprende lei)
    if (! settings.isClassic() && ampCurve.isActive() && ampCurve.value > 1.0e-4f)
    {
        fadeOutLength = fadeOut = std::max (1, (int) (0.003 * getSampleRate()));
        return;
    }

    adsr.reset();
    ampCurve.reset();
    filterCurve.reset();
    clearCurrentNote();
}

void SolSynthVoice::pitchWheelMoved (int newPitchWheelValue)
{
    pitchBendSemitones = bendFromWheel (newPitchWheelValue);
    updatePhaseIncrement();
}

void SolSynthVoice::updatePhaseIncrement()
{
    const auto frequency = 440.0 * std::pow (2.0, (noteNumber + pitchBendSemitones - 69.0) / 12.0);
    phaseIncrement = frequency / getSampleRate();
}

// Sol Synth 1 di prima: un'onda sola
float SolSynthVoice::nextOscillatorSample()
{
    const auto t = phase;
    const auto dt = phaseIncrement;
    double value = 0.0;

    switch (settings.wave1)
    {
        case Waveform::sine:
            value = std::sin (juce::MathConstants<double>::twoPi * t);
            break;

        case Waveform::triangle:
            value = 4.0 * std::abs (t - 0.5) - 1.0;
            break;

        case Waveform::saw:
            value = 2.0 * t - 1.0 - polyBlep (t, dt);
            break;

        case Waveform::square:
        case Waveform::table:
            value = (t < 0.5 ? 1.0 : -1.0)
                  + polyBlep (t, dt)
                  - polyBlep (std::fmod (t + 0.5, 1.0), dt);
            break;
    }

    phase += dt;

    if (phase >= 1.0)
        phase -= 1.0;

    return (float) value;
}

// Sul canale 1 la rotella fa ±2 semitoni; sui canali degli effetti del Tracker (U e D, vedi NoteChannel) ±48
double SolSynthVoice::bendFromWheel (int wheelValue) const
{
    for (int channel = NoteChannel::firstFx; channel <= NoteChannel::lastFx; ++channel)
        if (isPlayingChannel (channel))
            return NoteChannel::semitonesOf (wheelValue);

    return pitchBendFromWheel (wheelValue);
}

void SolSynthVoice::aftertouchChanged (int newAftertouchValue)
{
    pressureTarget = juce::jlimit (0.0f, 4.0f, (float) newAftertouchValue / 127.0f / startVelocity);
}

void SolSynthVoice::renderNextBlock (juce::AudioBuffer<float>& outputBuffer, int startSample, int numSamples)
{
    if (! isVoiceActive())
        return;

    // Il suono di prima: calcolato esattamente come allora (i brani vecchi suonano identici)
    if (! settings.isClassic())
    {
        renderFull (outputBuffer, startSample, numSamples);
        return;
    }

    for (int i = startSample; i < startSample + numSamples; ++i)
    {
        if (! adsr.isActive())
        {
            clearCurrentNote();
            return;
        }

        pressureNow += (pressureTarget - pressureNow) * 0.002f;
        const auto sample = nextOscillatorSample() * level * adsr.getNextSample() * pressureNow;

        for (int channel = 0; channel < outputBuffer.getNumChannels(); ++channel)
            outputBuffer.addSample (channel, i, sample);
    }
}

//==============================================================================
// Il suono intero

float SolSynthVoice::nextRandom()
{
    dice ^= dice << 13;
    dice ^= dice >> 17;
    dice ^= dice << 5;
    return (float) dice / 2147483648.0f - 1.0f;
}

// LAB: quello che la nota pesca a caso quando parte (Drift, CHAOS, Glitch). Il dado va avanti a ogni nota
void SolSynthVoice::rollNote (int midiNoteNumber)
{
    noteOffset = 0.0;
    chaosOctaves = chaosPosition = chaosPulse = chaosPanning = 0.0f;
    dice = noteSeed * 0x9e3779b9u ^ (juce::uint32) (midiNoteNumber + 1) * 0x85ebca6bu;

    if (dice == 0)
        dice = 0x2545f491u;

    nextRandom();

    if (settings.tuning && settings.drift > 0.0f)
        noteOffset += nextRandom() * settings.drift * 0.4; // fino a 40 cent

    if (! settings.chaos)
        return;

    const auto amount = settings.chaosAmount;

    if (settings.chaosPitch)
        noteOffset += nextRandom() * amount; // fino a un semitono

    if (settings.chaosCutoff)
        chaosOctaves = nextRandom() * amount * 2.0f;

    if (settings.chaosWave)
    {
        chaosPosition = nextRandom() * amount * 0.5f;
        chaosPulse = nextRandom() * amount * 0.3f;
    }

    if (settings.chaosPan)
        chaosPanning = nextRandom() * amount;

    // Glitch: con Glitch al massimo, una nota su due salta
    if (settings.glitch > 0.0f && nextRandom() * 0.5f + 0.5f < settings.glitch * 0.5f)
    {
        static constexpr std::array<double, 5> jumps { 12.0, -12.0, 7.0, 19.0, -5.0 };
        noteOffset += jumps[(size_t) (dice % jumps.size())];
    }
}

float SolSynthVoice::noiseSample()
{
    random ^= random << 13;
    random ^= random >> 17;
    random ^= random << 5;
    auto value = (float) random / 2147483648.0f - 1.0f;

    // Il colore: scuro, un passa-basso; brillante, un passa-alto
    if (std::abs (settings.noiseColor) > 0.01f)
    {
        const auto hz = settings.noiseColor < 0.0f ? 20000.0 * std::pow (2.0, settings.noiseColor * 7.0) : 20.0 * std::pow (2.0, settings.noiseColor * 9.0);
        const auto coefficient = (float) (1.0 - std::exp (-twoPi * std::min (hz, getSampleRate() * 0.45) / getSampleRate()));
        colorState += coefficient * (value - colorState);
        value = settings.noiseColor < 0.0f ? colorState * (1.0f - 2.0f * settings.noiseColor) : (value - colorState);
    }

    return value;
}

// Le modulazioni, 16 campioni avanti: quanto muove ognuna il suo bersaglio adesso
void SolSynthVoice::advanceModulation (int sampleInBlock)
{
    using Target = SynthSettings::Target;
    const auto rate = getSampleRate();
    modulation.fill (0.0f);

    for (size_t i = 0; i < settings.lfos.size(); ++i)
    {
        const auto& lfo = settings.lfos[i];

        if (! lfo.on || std::abs (lfo.amount) < 0.001f)
            continue;

        // Con SYNC, senza RETRIG e con il brano che suona: il giro segue la battuta
        auto& p = lfoPhases[i];
        const auto beats = std::max (0.03125, lfo.beats);

        if (lfo.sync && ! lfo.retrig && settings.playing)
        {
            const auto where = (settings.ppq + sampleInBlock * settings.bpm / (60.0 * rate)) / beats;
            const auto next = where - std::floor (where);

            if (next < p - 0.5) // ripartito: un valore nuovo per S&H
                lfoHeld[i] = (float) ((random = random * 1664525u + 1013904223u) >> 8) / 8388608.0f - 1.0f;

            p = next;
        }
        else
        {
            const auto hz = lfo.sync ? settings.bpm / 60.0 / beats : (double) lfo.rate;
            p += hz * controlInterval / rate;

            if (p >= 1.0)
            {
                p -= std::floor (p);
                lfoHeld[i] = (float) ((random = random * 1664525u + 1013904223u) >> 8) / 8388608.0f - 1.0f;
            }
        }

        auto value = 0.0f;

        switch (lfo.shape)
        {
            case 1:  value = (float) (p < 0.25 ? 4.0 * p : p < 0.75 ? 2.0 - 4.0 * p : 4.0 * p - 4.0); break;
            case 2:  value = (float) (2.0 * p - 1.0); break;
            case 3:  value = p < 0.5 ? 1.0f : -1.0f; break;
            case 4:  value = lfoHeld[i]; break;
            default: value = (float) std::sin (twoPi * p); break;
        }

        // Delay: l'LFO arriva piano dopo l'inizio della nota
        const auto fade = lfo.delay > 0.001f ? (float) std::min (1.0, (double) noteAge / (lfo.delay * rate)) : 1.0f;
        modulation[(size_t) lfo.target] += value * lfo.amount * fade;
    }

    if (const auto& env = settings.modEnv; env.on && std::abs (env.amount) > 0.001f)
    {
        modulation[(size_t) env.target] += modEnvLevel * env.amount;

        if (modEnvRising)
        {
            modEnvLevel += (float) (controlInterval / (std::max (0.0005, (double) env.attack) * rate));

            if (modEnvLevel >= 1.0f)
            {
                modEnvLevel = 1.0f;
                modEnvRising = false;
            }
        }
        else
        {
            modEnvLevel *= (float) std::exp (std::log (0.01) * controlInterval / (std::max (0.001, (double) env.decay) * rate));
        }
    }

    noteAge += controlInterval;

    // I valori che si usano a ogni campione
    auto bounded = [this] (Target target, float base, float range, float low, float high)
    {
        return juce::jlimit (low, high, base + modulation[(size_t) target] * range);
    };

    moved.position1 = bounded (Target::position1, settings.position1 + chaosPosition, 1.0f, 0.0f, 1.0f);
    moved.position2 = bounded (Target::position2, settings.position2 + chaosPosition, 1.0f, 0.0f, 1.0f);
    moved.pulseWidth = bounded (Target::pulseWidth, settings.pulseWidth + chaosPulse, 0.45f, 0.05f, 0.95f);
    moved.fm = bounded (Target::fm, settings.fm, 1.0f, 0.0f, 1.0f);
    moved.level2 = bounded (Target::osc2Level, settings.level2, 1.0f, 0.0f, 1.0f);
    moved.noise = bounded (Target::noise, settings.noise, 1.0f, 0.0f, 1.0f);
    moved.drive = bounded (Target::drive, settings.drive, 1.0f, 0.0f, 1.0f);
    moved.fold = bounded (Target::fold, settings.foldAmount, 1.0f, 0.0f, 1.0f);
    moved.bits = bounded (Target::crush, settings.bits, -12.0f, 1.0f, 16.0f); // più Crush, meno bit
    moved.wow = bounded (Target::wow, settings.wow, 1.0f, 0.0f, 1.0f);
    volumeTarget = std::max (0.0f, 1.0f + modulation[(size_t) Target::volume]);
    panTarget = juce::jlimit (-1.0f, 1.0f, chaosPanning + modulation[(size_t) Target::pan]);
}

// Ogni 16 campioni: le modulazioni, la nota che scivola, le frequenze degli oscillatori, dove sta il filtro
void SolSynthVoice::updateControls (int sampleInBlock)
{
    using Target = SynthSettings::Target;
    const auto rate = getSampleRate();
    advanceModulation (sampleInBlock);

    if (std::abs (currentNote - targetNote) > 1.0e-4)
    {
        const auto glideSamples = std::max (1.0, (double) settings.glide * rate);
        currentNote = targetNote + (currentNote - targetNote) * std::exp (std::log (0.01) * controlInterval / glideSamples);
    }
    else
    {
        currentNote = targetNote;
    }

    auto note = currentNote + noteOffset + pitchBendSemitones + 12.0 * modulation[(size_t) Target::pitch];

    // TAPE: il nastro ondeggia, lento (Wow, due onde che non tornano mai uguali) e veloce (Flutter); tutte le voci insieme
    if (settings.tape)
    {
        const auto t = settings.tapeTime + sampleInBlock / rate;
        const auto wowWave = 0.7 * std::sin (twoPi * 0.55 * t) + 0.3 * std::sin (twoPi * 0.93 * t + 1.3);
        const auto flutterWave = 0.6 * std::sin (twoPi * 8.7 * t) + 0.4 * std::sin (twoPi * 13.1 * t + 0.7);
        note += moved.wow * 0.6 * wowWave + settings.flutter * 0.12 * flutterWave;
    }

    // CRUSH: ogni quanti campioni se ne tiene uno nuovo (Rate al massimo: uno ogni 128)
    crushIncrement = std::pow (2.0, -7.0 * settings.crushRate);
    const auto first = 440.0 * std::pow (2.0, (note + 12.0 * settings.octave1 - 69.0) / 12.0);
    const auto detune = juce::jlimit (0.0, 1.0, (double) settings.detune + modulation[(size_t) Target::detune]);
    const auto voices = juce::jlimit (1, maxUnison, settings.unison);
    const auto normalise = voices > 1 ? 1.0f / std::sqrt ((float) voices) : 1.0f;

    for (int u = 0; u < voices; ++u)
    {
        // Le copie: stonate di poco (fino a mezzo semitono ai lati), aperte da sinistra a destra
        const auto spread = voices > 1 ? (double) u / (voices - 1) * 2.0 - 1.0 : 0.0;
        unisonIncrements[(size_t) u] = first * std::pow (2.0, spread * detune * 50.0 / 1200.0) / rate;
        const auto angle = (spread * settings.width + 1.0) * juce::MathConstants<double>::pi / 4.0;
        unisonLeft[(size_t) u] = (float) (std::cos (angle) * juce::MathConstants<double>::sqrt2) * normalise;
        unisonRight[(size_t) u] = (float) (std::sin (angle) * juce::MathConstants<double>::sqrt2) * normalise;
    }

    increment2 = first * std::pow (2.0, (settings.semitones2 + settings.cents2 / 100.0 + 12.0 * modulation[(size_t) Target::osc2Pitch]) / 12.0) / rate;
    subIncrement = 440.0 * std::pow (2.0, (note - 69.0) / 12.0) / std::pow (2.0, settings.subOctaves) / rate;

    if (settings.filterType > 0)
    {
        const auto octaves = settings.filterEnv * 7.0 * filterLevel + settings.keyTrack * (note - 60.0) / 12.0
                             + 5.0 * modulation[(size_t) Target::cutoff] + chaosOctaves;
        const auto cutoff = settings.cutoff * std::pow (2.0, octaves);
        const auto resonance = juce::jlimit (0.0, 1.0, (double) settings.resonance + modulation[(size_t) Target::resonance]);
        const auto q = 0.707 + 14.0 * resonance * resonance;

        for (size_t channel = 0; channel < 2; ++channel)
        {
            filters[channel * 2].set (cutoff, settings.filterType == 1 ? 0.541 : q, rate);
            filters[channel * 2 + 1].set (cutoff, q, rate);
        }
    }
}

void SolSynthVoice::renderFull (juce::AudioBuffer<float>& outputBuffer, int startSample, int numSamples)
{
    const auto rate = getSampleRate();
    const auto voices = juce::jlimit (1, maxUnison, settings.unison);
    const auto stereo = outputBuffer.getNumChannels() > 1;

    for (int i = startSample; i < startSample + numSamples; ++i)
    {
        if (! ampCurve.isActive() || fadeOut == 0)
        {
            ampCurve.reset();
            filterCurve.reset();
            fadeOut = -1;
            clearCurrentNote();
            return;
        }

        filterLevel = filterCurve.next();

        if (controlCountdown-- <= 0)
        {
            updateControls (i);
            controlCountdown = controlInterval - 1;
        }

        // Volume e pan mossi dalle modulazioni: scivolano piano da un ricalcolo all'altro (niente scalini)
        volumeNow += (volumeTarget - volumeNow) * (1.0f / controlInterval);
        panNow += (panTarget - panNow) * (1.0f / controlInterval);

        // OSC 2 prima: può muovere OSC 1 (FM)
        auto second = 0.0f;

        if (moved.level2 > 0.0f || moved.fm > 0.0f)
            second = oscillator (settings.wave2, settings.table2, moved.position2, phase2, increment2, moved.pulseWidth, increment2 * rate, rate);

        // OSC 1 con le sue copie (la prima usa la fase di sempre)
        auto left = 0.0f, right = 0.0f, firstAlone = 0.0f;
        auto wrapped = false;

        for (int u = 0; u < voices; ++u)
        {
            auto& p = u == 0 ? phase : unisonPhases[(size_t) u];
            const auto dt = unisonIncrements[(size_t) u];
            const auto t = moved.fm > 0.0f ? wrap (p + moved.fm * second) : p;
            const auto value = oscillator (settings.wave1, settings.table1, moved.position1, t, dt, moved.pulseWidth, dt * rate, rate);

            if (u == 0)
                firstAlone = value;

            left += value * unisonLeft[(size_t) u];
            right += value * unisonRight[(size_t) u];
            p += dt;

            if (p >= 1.0)
            {
                p -= 1.0;
                wrapped = wrapped || u == 0;
            }
        }

        phase2 += increment2;

        if (phase2 >= 1.0)
            phase2 -= 1.0;

        // SYNC: OSC 2 riparte ogni volta che riparte OSC 1
        if (settings.sync && wrapped)
            phase2 = phase * increment2 / std::max (1.0e-9, unisonIncrements[0]);

        auto centre = 0.0f;

        if (moved.level2 > 0.0f)
            centre += (settings.ring ? second * firstAlone : second) * moved.level2;

        if (settings.sub > 0.0f)
        {
            // La quadra del sub con l'anti-aliasing, come le altre (gli spigoli non "tickano" sulle note basse)
            centre += oscillator (Waveform::square, 0, 0.0f, subPhase, subIncrement, 0.5f, subIncrement * rate, rate) * settings.sub * 0.8f;
            subPhase += subIncrement;

            if (subPhase >= 1.0)
                subPhase -= 1.0;
        }

        if (moved.noise > 0.0f)
            centre += noiseSample() * moved.noise * 0.5f;

        left = left * settings.level1 + centre;
        right = right * settings.level1 + centre;

        // FOLD: l'onda passa per un seno che la ripiega (più Fold, più pieghe); Shape la sposta da una parte, e il filtrino
        // dopo toglie la corrente continua che ne viene. Appena acceso entra piano
        if (settings.fold)
        {
            const auto gain = 1.0f + moved.fold * 7.0f;
            const auto bias = (settings.foldShape - 0.5f) * 1.2f;
            const auto blend = std::min (1.0f, moved.fold * 5.0f);

            auto folded = [&] (float x, size_t channel)
            {
                const auto y = std::sin (juce::MathConstants<float>::halfPi * (x * gain + bias));
                foldOut[channel] = y - foldIn[channel] + 0.999f * foldOut[channel];
                foldIn[channel] = y;
                return x + (foldOut[channel] - x) * blend;
            };

            left = folded (left, 0);
            right = folded (right, 1);
        }

        // Il filtro: due stadi per il 24 dB
        if (const auto type = settings.filterType; type > 0)
        {
            if (type == 1)
            {
                left = filters[1].process (filters[0].process (left, 2), 2);
                right = filters[3].process (filters[2].process (right, 2), 2);
            }
            else
            {
                left = filters[1].process (left, type);
                right = filters[3].process (right, type);
            }
        }

        if (moved.drive > 0.0f)
        {
            const auto amount = 1.0f + moved.drive * 6.0f;
            const auto normalise = 1.0f / std::tanh (amount);
            left = std::tanh (left * amount) * normalise;
            right = std::tanh (right * amount) * normalise;
        }

        // CRUSH: un campione ogni tanto (Rate), con pochi gradini (Bits)
        if (settings.crush)
        {
            crushPhase += crushIncrement;

            if (crushPhase >= 1.0)
            {
                crushPhase -= std::floor (crushPhase);
                const auto steps = std::pow (2.0f, moved.bits - 1.0f);
                held[0] = std::round (left * steps) / steps;
                held[1] = std::round (right * steps) / steps;
            }

            left = left * (1.0f - settings.crushMix) + held[0] * settings.crushMix;
            right = right * (1.0f - settings.crushMix) + held[1] * settings.crushMix;
        }

        // Pan mosso dalle modulazioni: a bilanciamento (al centro i due lati restano pieni)
        // La forza della nota scivola (una nota nuova sulla voce che suona), l'attimo di dissolvenza all'inizio,
        // la sfumatura di una voce fermata di colpo
        levelNow += (level - levelNow) * 0.01f;
        pressureNow += (pressureTarget - pressureNow) * 0.002f;
        auto gain = levelNow * ampCurve.next() * volumeNow * pressureNow;

        if (fadeIn < fadeInLength)
        {
            gain *= 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * (float) fadeIn / (float) fadeInLength);
            ++fadeIn;
        }

        if (fadeOut > 0)
            gain *= (float) fadeOut-- / (float) fadeOutLength;

        const auto leftGain = panNow > 0.0f ? 1.0f - panNow : 1.0f;
        const auto rightGain = panNow < 0.0f ? 1.0f + panNow : 1.0f;
        outputBuffer.addSample (0, i, (stereo ? left * leftGain : (left + right) * 0.5f) * gain);

        if (stereo)
            outputBuffer.addSample (1, i, right * rightGain * gain);
    }
}
