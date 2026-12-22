// Test di Sol Synth: i brani di prima tornano al suono di Sol Synth 1 (niente filtro, una copia), l'Unison si apre in
// stereo e in mono resta pieno, il filtro toglie gli acuti e il suo inviluppo lo apre, il sub suona un'ottava sotto,
// OSC 2 sta dove dicono i semitoni, Mono e Legato (con il glide e il ritorno al tasto tenuto), la tastiera sullo
// schermo suona, il wavetable suona pulito. LAB (le scale storte, il nastro, l'onda piegata, i bit, il caso) e gli
// effetti (Chorus, Delay a tempo e ping-pong, Space). L'arpeggiatore con DRILL, il Render in WAV, il cassetto LIBRARY.

#include "../src/synth/SolSynthProcessor.h"
#include "../src/synth/SynthDesign.h"
#include "../src/synth/SynthLibrary.h"
#include "../src/synth/SynthRender.h"
#include "../src/SynthPresets.h"
#include "../src/LibraryPanel.h"
#include "TestCheck.h"
#include <set>

namespace
{
    constexpr double sampleRate = 48000.0;
    constexpr int blockSize = 256;

    void set (SolSynthProcessor& synth, const char* id, float value)
    {
        auto* parameter = synth.parameters.getParameter (id);
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
    }

    // Note (nota, campione, acceso) e i due canali per totalSamples
    std::pair<std::vector<float>, std::vector<float>> play (SolSynthProcessor& synth, std::vector<std::tuple<int, int, bool>> events, int totalSamples)
    {
        synth.prepareToPlay (sampleRate, blockSize);
        juce::AudioBuffer<float> buffer (2, blockSize);
        std::vector<float> left, right;

        for (int done = 0; done < totalSamples; done += blockSize)
        {
            juce::MidiBuffer midi;

            for (auto [note, at, on] : events)
                if (at >= done && at < done + blockSize)
                    midi.addEvent (on ? juce::MidiMessage::noteOn (1, note, 1.0f) : juce::MidiMessage::noteOff (1, note), at - done);

            synth.processBlock (buffer, midi);
            left.insert (left.end(), buffer.getReadPointer (0), buffer.getReadPointer (0) + blockSize);
            right.insert (right.end(), buffer.getReadPointer (1), buffer.getReadPointer (1) + blockSize);
        }

        return { left, right };
    }

    double frequency (const std::vector<float>& samples, size_t from, size_t to)
    {
        auto crossings = 0;

        for (auto i = from + 1; i < to; ++i)
            if (samples[i - 1] < 0.0f && samples[i] >= 0.0f)
                ++crossings;

        return crossings * sampleRate / (double) (to - from);
    }

    // L'energia di quanto cambia da un campione all'altro, rispetto a quella del suono: più acuti, più è alta
    double brightness (const std::vector<float>& samples, size_t from, size_t to)
    {
        double change = 0.0, level = 0.0;

        for (auto i = from + 1; i < to; ++i)
        {
            change += (samples[i] - samples[i - 1]) * (samples[i] - samples[i - 1]);
            level += samples[i] * samples[i];
        }

        return level > 0.0 ? change / level : 0.0;
    }

    // Un brano che suona a 120 BPM: la battuta va avanti con i blocchi
    struct SongHead final : public juce::AudioPlayHead
    {
        juce::int64 samples = 0;

        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo info;
            info.setBpm (120.0);
            info.setPpqPosition ((double) samples / sampleRate * 2.0);
            info.setIsPlaying (true);
            return info;
        }
    };

    // L'arpeggiatore da solo: le note suonate (nota, campione, acceso) e quello che esce, blocco per blocco
    struct ArpNote
    {
        int sample, note;
        bool on;
        float velocity;
    };

    std::vector<ArpNote> runArp (SynthArp& arp, const ArpSettings& settings, std::vector<std::tuple<int, int, bool>> events, int totalSamples,
                                 bool playing = false, double startBeat = 0.0)
    {
        std::vector<ArpNote> result;

        for (int done = 0; done < totalSamples; done += blockSize)
        {
            juce::MidiBuffer input, output;

            for (auto [note, at, on] : events)
                if (at >= done && at < done + blockSize)
                    input.addEvent (on ? juce::MidiMessage::noteOn (1, note, 0.8f) : juce::MidiMessage::noteOff (1, note), at - done);

            arp.process (input, output, blockSize, sampleRate, 120.0, playing, startBeat + done * 2.0 / sampleRate, settings);

            for (const auto metadata : output)
                if (const auto message = metadata.getMessage(); message.isNoteOnOrOff())
                    result.push_back ({ done + metadata.samplePosition, message.getNoteNumber(), message.isNoteOn(), message.getFloatVelocity() });
        }

        return result;
    }

    std::vector<int> notesOn (const std::vector<ArpNote>& notes, size_t count = 1000)
    {
        std::vector<int> result;

        for (const auto& note : notes)
            if (note.on && result.size() < count)
                result.push_back (note.note);

        return result;
    }

    std::vector<int> timesOn (const std::vector<ArpNote>& notes)
    {
        std::vector<int> result;

        for (const auto& note : notes)
            if (note.on)
                result.push_back (note.sample);

        return result;
    }

    // Il salto più grande da un campione al successivo: un "tac" è un salto molto più grande di quelli dell'onda
    float biggestStep (const std::vector<float>& samples, size_t from, size_t to)
    {
        auto biggest = 0.0f;

        for (auto i = std::max ((size_t) 1, from); i < std::min (to, samples.size()); ++i)
            biggest = std::max (biggest, std::abs (samples[i] - samples[i - 1]));

        return biggest;
    }

    float rms (const std::vector<float>& samples, size_t from, size_t to)
    {
        double sum = 0.0;

        for (auto i = from; i < to; ++i)
            sum += samples[i] * samples[i];

        return (float) std::sqrt (sum / (double) (to - from));
    }

    float peak (const std::vector<float>& samples, size_t from, size_t to)
    {
        auto highest = 0.0f;

        for (auto i = from; i < std::min (to, samples.size()); ++i)
            highest = std::max (highest, std::abs (samples[i]));

        return highest;
    }
}

void runSynthTests()
{
    std::cout << "Sol Synth: il motore nuovo\n";
    {
        // Un brano di prima: lo stato ha solo onda e inviluppo; quello che c'era prima (filtro, Unison) sparisce
        SolSynthProcessor synth;
        set (synth, "filterType", 1.0f);
        set (synth, "unison", 5.0f);
        set (synth, "osc2Level", 0.5f);
        juce::XmlElement old ("SolSynth1");

        for (const auto& [id, value] : { std::pair<const char*, double> { "waveform", 3.0 }, { "attack", 0.2 }, { "decay", 0.3 },
                                         { "sustain", 0.5 }, { "release", 1.0 }, { "volume", 0.6 } })
        {
            auto* parameter = old.createNewChildElement ("PARAM");
            parameter->setAttribute ("id", id);
            parameter->setAttribute ("value", value);
        }

        const auto loaded = synth.setStateXml (old);
        const auto settings = synth.currentSettings();
        check (loaded && settings.isClassic() && settings.wave1 == Waveform::square && std::abs (settings.ampEnvelope.attack - 0.2f) < 1.0e-5f
                   && ! synth.fxSettings().anyOn() && ! synth.setStateXml (juce::XmlElement ("SolDrum1")),
               "un brano di prima torna al suono di Sol Synth 1 (onda, inviluppo; niente filtro, una copia sola)");
    }

    {
        // Unison: sette copie aperte ai lati; in mono il suono resta pieno
        SolSynthProcessor one, seven;
        set (seven, "unison", 7.0f);
        set (seven, "detune", 0.4f);
        const auto [oneLeft, oneRight] = play (one, { { 57, 0, true } }, 24000);
        const auto [sevenLeft, sevenRight] = play (seven, { { 57, 0, true } }, 24000);
        auto side = 0.0, mono = 0.0, single = 0.0;

        for (size_t i = 4800; i < 24000; ++i)
        {
            side += std::abs (sevenLeft[i] - sevenRight[i]);
            mono += std::abs (sevenLeft[i] + sevenRight[i]) * 0.5;
            single += std::abs (oneLeft[i]);
        }

        check (oneLeft == oneRight && side > mono * 0.2 && mono > single * 0.4 && peak (sevenLeft, 0, 24000) < 1.0f,
               "Unison: sette copie si aprono a sinistra e a destra, e in mono il suono resta pieno");
    }

    {
        // Il filtro: chiuso, toglie gli acuti; il suo inviluppo lo apre all'inizio della nota
        SolSynthProcessor open, closed, enveloped;
        set (closed, "filterType", 1.0f);
        set (closed, "cutoff", 400.0f);
        set (enveloped, "filterType", 1.0f);
        set (enveloped, "cutoff", 300.0f);
        set (enveloped, "filterEnv", 0.8f);
        set (enveloped, "filterDecay", 0.15f);
        set (enveloped, "filterSustain", 0.0f);
        const auto bright = brightness (play (open, { { 45, 0, true } }, 24000).first, 4800, 24000);
        const auto dark = brightness (play (closed, { { 45, 0, true } }, 24000).first, 4800, 24000);
        const auto sweep = play (enveloped, { { 45, 0, true } }, 48000).first;
        check (dark < bright * 0.5 && brightness (sweep, 480, 2400) > brightness (sweep, 30000, 48000) * 1.8,
               "FILTER: LP 24 a 400 Hz toglie gli acuti; con Env l'inizio della nota è brillante e poi si chiude");
    }

    {
        // Il sub un'ottava sotto, OSC 2 dodici semitoni sopra (da soli)
        SolSynthProcessor sub, second;
        set (sub, "osc1Level", 0.0f);
        set (sub, "sub", 1.0f);
        set (second, "osc1Level", 0.0f);
        set (second, "osc2Level", 1.0f);
        set (second, "osc2Wave", 0.0f);
        set (second, "osc2Semitones", 12.0f);
        set (second, "osc2Cents", 0.0f);
        const auto subFrequency = frequency (play (sub, { { 57, 0, true } }, 48000).first, 4800, 48000);
        const auto secondFrequency = frequency (play (second, { { 57, 0, true } }, 48000).first, 4800, 48000);
        check (std::abs (subFrequency - 110.0) < 3.0 && std::abs (secondFrequency - 440.0) < 5.0,
               "SUB suona un'ottava sotto (110 Hz per l'A3), OSC 2 a +12 un'ottava sopra (440 Hz)");
    }

    {
        // Legato con il glide: la seconda nota non riparte, scivola; lasciata, torna al tasto tenuto
        SolSynthProcessor legato;
        set (legato, "voiceMode", 2.0f);
        set (legato, "glide", 0.2f);
        set (legato, "waveform", 0.0f);
        set (legato, "attack", 0.001f);
        set (legato, "sustain", 1.0f);
        const auto output = play (legato, { { 45, 0, true }, { 57, 24000, true }, { 57, 72000, false } }, 120000).first;
        const auto first = frequency (output, 4800, 23000);
        const auto during = frequency (output, 24000, 26400);
        const auto arrived = frequency (output, 48000, 71000);
        const auto back = frequency (output, 96000, 119000);
        auto steady = true;

        for (size_t i = 23900; i < 24600; ++i)
            steady = steady && peak (output, i, i + 220) > 0.1f;

        check (std::abs (first - 110.0) < 3.0 && during > 115.0 && during < 215.0 && std::abs (arrived - 220.0) < 4.0
                   && std::abs (back - 110.0) < 4.0 && steady,
               "Legato: la nota nuova scivola (glide) senza ripartire, lasciata torna a quella tenuta");

        // Mono senza glide: un tasto, una nota sola anche con due tasti giù
        SolSynthProcessor mono;
        set (mono, "voiceMode", 1.0f);
        set (mono, "waveform", 0.0f);
        set (mono, "sustain", 1.0f);
        const auto two = play (mono, { { 45, 0, true }, { 57, 0, true } }, 24000).first;
        check (std::abs (frequency (two, 4800, 24000) - 220.0) < 4.0, "Mono: con due tasti suona solo l'ultimo");
    }

    {
        // La tastiera sullo schermo suona; il wavetable suona pulito
        SolSynthProcessor keys;
        keys.keyboard.noteOn (1, 60, 1.0f);
        const auto fromKeyboard = play (keys, {}, 9600).first;
        keys.keyboard.allNotesOff (1);

        SolSynthProcessor table;
        set (table, "waveform", 4.0f);
        set (table, "osc1Table", 2.0f);
        set (table, "osc1Position", 0.5f);
        const auto wavetable = play (table, { { 60, 0, true } }, 24000).first;
        auto finite = true;

        for (auto value : wavetable)
            finite = finite && std::isfinite (value);

        check (peak (fromKeyboard, 0, 9600) > 0.05f && finite && peak (wavetable, 2400, 24000) > 0.05f && peak (wavetable, 0, 24000) < 1.0f,
               "la tastiera sullo schermo suona; OSC 1 con la tabella Vocal suona pulito");
    }

    std::cout << "Sol Synth: niente tac, gli inviluppi come quelli analogici\n";
    {
        // Un basso Mono, note attaccate (una finisce, l'altra parte nello stesso istante): niente salti
        SolSynthProcessor bass;
        set (bass, "waveform", 0.0f);
        set (bass, "voiceMode", 1.0f);
        set (bass, "attack", 0.001f);
        set (bass, "sustain", 1.0f);
        set (bass, "release", 0.05f);
        const auto line = play (bass, { { 33, 0, true }, { 33, 12000, false }, { 36, 12000, true }, { 36, 24000, false },
                                        { 33, 24000, true }, { 33, 36000, false } }, 48000).first;
        const auto steady = std::max (biggestStep (line, 4000, 11000), biggestStep (line, 16000, 23000));
        const auto joins = std::max (biggestStep (line, 11800, 12400), biggestStep (line, 23800, 24400));

        // Una nota da sola: il triangolo parte senza "tac" (prima partiva dal punto più alto)
        SolSynthProcessor triangle;
        set (triangle, "waveform", 1.0f);
        set (triangle, "attack", 0.001f);
        set (triangle, "sustain", 1.0f);
        const auto start = play (triangle, { { 45, 100, true } }, 9600).first;

        // Una voce rubata (diciassette note lunghe, sedici voci): niente taglio di colpo
        SolSynthProcessor crowd;
        set (crowd, "waveform", 0.0f);
        set (crowd, "sustain", 1.0f);
        set (crowd, "release", 3.0f);
        std::vector<std::tuple<int, int, bool>> notes;

        for (int i = 0; i < 17; ++i)
        {
            notes.push_back ({ 48 + i, i * 2400, true });
            notes.push_back ({ 48 + i, i * 2400 + 1200, false });
        }

        const auto stolen = play (crowd, notes, 48000).first;
        const auto before = biggestStep (stolen, 36000, 38300), during = biggestStep (stolen, 38390, 38800);

        // Il triangolo: il primo millesimo resta vicino allo zero (prima partiva dal punto più alto: il "tac" sordo)
        auto opening = 0.0f;

        for (size_t i = 100; i < 148; ++i)
            opening += std::abs (start[i]) / 48.0f;

        check (joins < steady * 1.6f && opening < peak (start, 4800, 9600) * 0.2f && during < before * 1.6f
                   && peak (line, 0, 48000) > 0.1f,
               "niente tac: un basso Mono con le note attaccate, il triangolo che parte, una voce rubata (salti "
                   + juce::String (joins / steady, 2) + ", " + juce::String (during / before, 2) + " rispetto all'onda; partenza "
                   + juce::String (juce::roundToInt (opening / peak (start, 4800, 9600) * 100.0f)) + " %)");
    }

    {
        // Gli inviluppi: Attack in curva (a metà tempo è già oltre il 60 %, pieno a fine Attack), Release in curva
        // (alla fine del Release resta circa il 5 %, poi sfuma fino al silenzio)
        SolSynthProcessor shaped;
        set (shaped, "waveform", 0.0f);
        set (shaped, "attack", 0.1f);
        set (shaped, "sustain", 1.0f);
        set (shaped, "release", 0.3f);
        const auto output = play (shaped, { { 69, 0, true }, { 69, 24000, false } }, 96000).first;
        const auto full = rms (output, 12000, 23000);
        const auto half = rms (output, 2160, 2640) / full, top = rms (output, 4560, 5040) / full;
        const auto afterRelease = rms (output, 24000 + 14160, 24000 + 14640) / full;
        check (half > 0.6f && half < 0.95f && top > 0.95f && afterRelease > 0.02f && afterRelease < 0.1f && peak (output, 90000, 96000) < 1.0e-4f,
               "inviluppi in curva: a metà Attack " + juce::String (juce::roundToInt (half * 100.0f)) + " %, alla fine del Release "
                   + juce::String (juce::roundToInt (afterRelease * 100.0f)) + " %, poi silenzio");

        // Un Sol Synth nuovo usa il motore nuovo; un brano di prima (senza "engine") resta come allora
        SolSynthProcessor fresh;
        check (! fresh.currentSettings().legacy, "un Sol Synth nuovo usa gli inviluppi nuovi; i brani di Sol Synth 1 restano identici");
    }

    std::cout << "Sol Synth: le modulazioni, i suoni di fabbrica, GENERATE e MUTATE\n";
    {
        // LFO 1 quadro sul volume, a tempo (1/4 a 120 BPM = mezzo secondo): metà giro muto, metà forte
        auto gated = [] (SolSynthProcessor& synth, bool retrig)
        {
            set (synth, "waveform", 0.0f);
            set (synth, "sustain", 1.0f);
            set (synth, "lfo1On", 1.0f);
            set (synth, "lfo1Shape", 3.0f);
            set (synth, "lfo1Sync", 1.0f);
            set (synth, "lfo1Retrig", retrig ? 1.0f : 0.0f);
            set (synth, "lfo1Division", 4.0f);
            set (synth, "lfo1Amount", -1.0f);
            set (synth, "lfo1Target", 11.0f);
        };

        SolSynthProcessor free;
        gated (free, true);
        const auto pulsing = play (free, { { 60, 0, true } }, 48000).first;
        check (peak (pulsing, 600, 11400) < 0.01f && peak (pulsing, 12600, 23400) > 0.1f && peak (pulsing, 24600, 35400) < 0.01f,
               "LFO con SYNC: 1/4 a 120 BPM, il volume si spegne e si accende ogni quarto di secondo");

        // Senza RETRIG, con il brano che suona, il giro segue la battuta: la nota che parte a metà aspetta la battuta
        SolSynthProcessor locked;
        gated (locked, false);
        SongHead head;
        locked.setPlayHead (&head);
        locked.prepareToPlay (sampleRate, blockSize);
        juce::AudioBuffer<float> buffer (2, blockSize);
        std::vector<float> output;

        for (int done = 0; done < 48000; done += blockSize)
        {
            juce::MidiBuffer midi;

            if (done <= 6000 && 6000 < done + blockSize)
                midi.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 6000 - done);

            head.samples = done;
            locked.processBlock (buffer, midi);
            output.insert (output.end(), buffer.getReadPointer (0), buffer.getReadPointer (0) + blockSize);
        }

        locked.setPlayHead (nullptr);
        check (peak (output, 6600, 11400) < 0.01f && peak (output, 12600, 23400) > 0.1f && peak (output, 24600, 35400) < 0.01f,
               "LFO senza RETRIG segue la battuta del brano: una nota a metà del quarto aspetta il suo giro");

        // LFO 2 sul pitch con il Delay: all'inizio la nota è ferma, dopo si muove (un'ottava su e giù)
        SolSynthProcessor vibrato;
        set (vibrato, "waveform", 0.0f);
        set (vibrato, "sustain", 1.0f);
        set (vibrato, "lfo2On", 1.0f);
        set (vibrato, "lfo2Shape", 3.0f);
        set (vibrato, "lfo2Rate", 2.0f);
        set (vibrato, "lfo2Delay", 1.0f);
        set (vibrato, "lfo2Amount", 1.0f);
        set (vibrato, "lfo2Target", 0.0f);
        const auto moving = play (vibrato, { { 57, 0, true } }, 96000).first;
        const auto early = frequency (moving, 0, 2400), up = frequency (moving, 48000 + 1200, 48000 + 10800), down = frequency (moving, 60000 + 1200, 60000 + 10800);
        check (std::abs (early - 220.0) < 25.0 && up > 380.0 && down < 130.0,
               "LFO 2 con il Delay: la nota parte ferma, dopo un secondo va su e giù di un'ottava");

        // MOD ENV sul filtro: l'inizio è brillante, poi si chiude
        SolSynthProcessor enveloped;
        set (enveloped, "filterType", 1.0f);
        set (enveloped, "cutoff", 300.0f);
        set (enveloped, "modEnvOn", 1.0f);
        set (enveloped, "modEnvAmount", 0.9f);
        set (enveloped, "modEnvDecay", 0.2f);
        set (enveloped, "modEnvTarget", 2.0f);
        const auto sweep = play (enveloped, { { 45, 0, true } }, 48000).first;
        check (brightness (sweep, 480, 2400) > brightness (sweep, 30000, 48000) * 1.8, "MOD ENV sul Cutoff: la nota parte aperta e si chiude");
    }

    std::cout << "Sol Synth: LAB e gli effetti\n";
    {
        // TUNING: dove vanno i tasti con ogni scala (Root = C)
        SynthSettings tuned;
        tuned.tuning = true;
        auto at = [&tuned] (int scale, int key) { tuned.scale = scale; return tuned.tunedPitch (key); };
        auto near = [] (double a, double b) { return std::abs (a - b) < 1.0e-6; };
        tuned.spread = 1.0f;
        auto brokenMoves = false, brokenSmall = true;

        for (int key = 48; key < 72; ++key)
        {
            const auto off = at (6, key) - key;
            brokenMoves = brokenMoves || std::abs (off) > 0.1;
            brokenSmall = brokenSmall && std::abs (off) <= 0.5 && near (at (6, key), at (6, key));
        }

        check (near (at (0, 64), 64.0) && near (at (1, 64), 64.0 - 0.1369) && near (at (1, 67), 67.0196) && near (at (2, 62), 61.0)
                   && near (at (3, 79), 72.0) && near (at (4, 61), 60.0) && near (at (4, 62), 62.4) && near (at (5, 63), 62.7)
                   && brokenMoves && brokenSmall && near ((tuned.tuning = false, at (2, 62)), 62.0),
               "TUNING: Just mette la terza pura, Quarter sale di quarti di tono, 19-Tone fa l'ottava in 19 tasti, Slendro e Pelog "
               "portano i tasti alle loro note, Broken stona ogni tasto sempre uguale (al massimo mezzo semitono)");

        // Quarter suonato davvero: il Re sopra il Do centrale suona un semitono sopra (Do#, 277 Hz)
        SolSynthProcessor quarter;
        set (quarter, "waveform", 0.0f);
        set (quarter, "sustain", 1.0f);
        set (quarter, "tuningOn", 1.0f);
        set (quarter, "scale", 2.0f);
        check (std::abs (frequency (play (quarter, { { 62, 0, true } }, 96000).first, 4800, 96000) - 277.18) < 1.0,
               "TUNING Quarter suonato: il tasto D4 suona 277 Hz (un quarto di tono per tasto)");

        // Drift: la stessa nota due volte non è mai uguale (ma resta vicina)
        SolSynthProcessor drifting;
        set (drifting, "waveform", 0.0f);
        set (drifting, "sustain", 1.0f);
        set (drifting, "tuningOn", 1.0f);
        set (drifting, "drift", 1.0f);
        const auto twice = play (drifting, { { 69, 0, true }, { 69, 48000, false }, { 69, 52800, true } }, 100800).first;
        const auto first = frequency (twice, 4800, 48000), second = frequency (twice, 57600, 100800);
        check (std::abs (first - second) > 2.0 && std::abs (first - 440.0) < 12.0 && std::abs (second - 440.0) < 12.0,
               "TUNING Drift: la stessa nota due volte esce un po' diversa (" + juce::String (first, 1) + " e " + juce::String (second, 1) + " Hz)");
    }

    {
        // TAPE: con Wow l'altezza ondeggia; Age scurisce, e nel silenzio non resta fruscio
        auto wobble = [] (bool on)
        {
            SolSynthProcessor synth;
            set (synth, "waveform", 0.0f);
            set (synth, "sustain", 1.0f);
            set (synth, "tapeOn", on ? 1.0f : 0.0f);
            set (synth, "wow", 1.0f);
            set (synth, "flutter", 0.0f);
            set (synth, "age", 0.0f);
            const auto output = play (synth, { { 93, 0, true } }, 96000).first;
            auto lowest = 1.0e9, highest = 0.0;

            for (size_t from = 4800; from + 4800 <= 96000; from += 4800)
            {
                lowest = std::min (lowest, frequency (output, from, from + 4800));
                highest = std::max (highest, frequency (output, from, from + 4800));
            }

            return highest - lowest;
        };

        auto aged = [] (float age)
        {
            SolSynthProcessor synth;
            set (synth, "tapeOn", 1.0f);
            set (synth, "wow", 0.0f);
            set (synth, "flutter", 0.0f);
            set (synth, "age", age);
            set (synth, "release", 0.05f);
            return play (synth, { { 57, 0, true }, { 57, 24000, false } }, 120000).first;
        };

        const auto steady = wobble (false), wavy = wobble (true);
        const auto fresh = aged (0.0f), old = aged (1.0f);
        check (wavy > 25.0 && steady <= 10.0 && brightness (old, 4800, 24000) < brightness (fresh, 4800, 24000) * 0.6
                   && peak (old, 100000, 120000) < 1.0e-3f,
               "TAPE: Wow fa ondeggiare l'altezza (" + juce::String (wavy, 0) + " Hz di differenza a 1760 Hz, fermo " + juce::String (steady, 0)
                   + "), Age scurisce (" + juce::String (brightness (old, 4800, 24000) / brightness (fresh, 4800, 24000), 2) + ") e nel silenzio tace ("
                   + juce::String (peak (old, 100000, 120000), 5) + ")");
    }

    {
        // FOLD: il seno piegato diventa brillante; MOD ENV sul Fold: l'inizio è piegato, poi torna liscio
        SolSynthProcessor plain, folded, moving;

        for (auto* synth : { &plain, &folded, &moving })
        {
            set (*synth, "waveform", 0.0f);
            set (*synth, "sustain", 1.0f);
        }

        set (folded, "foldOn", 1.0f);
        set (folded, "fold", 0.7f);
        set (moving, "foldOn", 1.0f);
        set (moving, "fold", 0.0f);
        set (moving, "modEnvOn", 1.0f);
        set (moving, "modEnvTarget", 14.0f);
        set (moving, "modEnvAmount", 1.0f);
        set (moving, "modEnvDecay", 0.2f);
        const auto smooth = brightness (play (plain, { { 45, 0, true } }, 24000).first, 4800, 24000);
        const auto bent = brightness (play (folded, { { 45, 0, true } }, 24000).first, 4800, 24000);
        const auto sweep = play (moving, { { 45, 0, true } }, 48000).first;
        check (bent > smooth * 3.0 && brightness (sweep, 480, 2400) > brightness (sweep, 30000, 48000) * 2.0,
               "FOLD: il seno piegato si riempie di armoniche; con MOD ENV sul Fold la nota parte piegata e si distende");
    }

    {
        // CRUSH: 2 bit, solo cinque gradini; Rate al massimo, un campione nuovo ogni 128
        SolSynthProcessor crushed, slow;

        for (auto* synth : { &crushed, &slow })
        {
            set (*synth, "waveform", 0.0f);
            set (*synth, "sustain", 1.0f);
            set (*synth, "crushOn", 1.0f);
        }

        set (crushed, "bits", 2.0f);
        set (crushed, "crushRate", 0.0f);
        set (slow, "bits", 16.0f);
        set (slow, "crushRate", 1.0f);
        const auto stepped = play (crushed, { { 57, 0, true } }, 48000).first;
        const auto held = play (slow, { { 57, 0, true } }, 48000).first;
        std::set<float> levels;
        auto changes = 0;

        for (size_t i = 24000; i < 48000; ++i)
        {
            levels.insert (stepped[i]);
            changes += std::abs (held[i] - held[i - 1]) > 1.0e-9f ? 1 : 0;
        }

        check (levels.size() <= 5 && changes > 150 && changes < 220,
               "CRUSH: a 2 bit restano " + juce::String ((int) levels.size()) + " gradini; Rate al massimo tiene ogni campione per 128 ("
                   + juce::String (changes) + " cambi in mezzo secondo)");
    }

    {
        // CHAOS: la stessa nota pesca ogni volta un'altezza diversa; con Glitch qualcuna salta di ottava o di quinta
        SolSynthProcessor scattered;
        set (scattered, "waveform", 0.0f);
        set (scattered, "sustain", 1.0f);
        set (scattered, "release", 0.01f);
        set (scattered, "chaosOn", 1.0f);
        set (scattered, "chaos", 1.0f);
        set (scattered, "glitch", 1.0f);
        std::vector<std::tuple<int, int, bool>> notes;

        for (int i = 0; i < 16; ++i)
        {
            notes.push_back ({ 57, i * 12000, true });
            notes.push_back ({ 57, i * 12000 + 9600, false });
        }

        const auto output = play (scattered, notes, 16 * 12000).first;
        auto lowest = 1.0e9, highest = 0.0;
        auto jumps = 0;

        for (int i = 0; i < 16; ++i)
        {
            const auto hz = frequency (output, (size_t) (i * 12000 + 1200), (size_t) (i * 12000 + 9600));
            lowest = std::min (lowest, hz);
            highest = std::max (highest, hz);
            jumps += hz > 220.0 * 1.4 || hz < 220.0 / 1.3 ? 1 : 0;
        }

        check (highest - lowest > 8.0 && jumps >= 2 && jumps <= 14,
               "CHAOS: sedici volte la stessa nota, sempre diversa; con Glitch " + juce::String (jumps) + " note saltano");
    }

    {
        // Gli effetti. CHORUS: un suono uguale a sinistra e a destra si apre
        SolSynthProcessor dry, wide;
        set (wide, "chorusOn", 1.0f);
        set (wide, "chorusMix", 1.0f);
        const auto [dryLeft, dryRight] = play (dry, { { 57, 0, true } }, 24000);
        const auto [wideLeft, wideRight] = play (wide, { { 57, 0, true } }, 24000);
        auto side = 0.0, level = 0.0;

        for (size_t i = 4800; i < 24000; ++i)
        {
            side += std::abs (wideLeft[i] - wideRight[i]);
            level += std::abs (wideLeft[i]);
        }

        check (dryLeft == dryRight && side > level * 0.2 && wide.getTailLengthSeconds() > 0.0 && dry.getTailLengthSeconds() < 1.0e-9,
               "CHORUS: la stessa onda a sinistra e a destra diventa larga (i due lati si muovono al contrario)");

        // DELAY 1/8 a 120 BPM (un quarto di secondo), ping-pong: la prima eco a sinistra, la seconda a destra
        SolSynthProcessor echo;
        set (echo, "waveform", 0.0f);
        set (echo, "decay", 0.03f);
        set (echo, "sustain", 0.0f);
        set (echo, "release", 0.01f);
        set (echo, "delayOn", 1.0f);
        set (echo, "delayDivision", 5.0f);
        set (echo, "delayFeedback", 0.5f);
        set (echo, "delayMix", 1.0f);
        const auto [left, right] = play (echo, { { 69, 0, true }, { 69, 2400, false } }, 48000);
        check (peak (left, 4800, 11800) < 0.01f && peak (left, 12000, 13800) > 0.05f && peak (right, 12000, 13800) < 0.01f
                   && peak (right, 24000, 25800) > 0.02f && peak (left, 24000, 25800) < 0.01f,
               "DELAY a tempo e ping-pong: 1/8 a 120 BPM, la prima eco a sinistra dopo 250 ms, la seconda a destra dopo 500 ms");

        // SPACE: Hall grande suona ancora dopo un secondo; Room piccola no
        auto tail = [] (int type, float size)
        {
            SolSynthProcessor synth;
            set (synth, "decay", 0.05f);
            set (synth, "sustain", 0.0f);
            set (synth, "release", 0.01f);
            set (synth, "spaceOn", 1.0f);
            set (synth, "spaceType", (float) type);
            set (synth, "spaceSize", size);
            set (synth, "spaceMix", 0.5f);
            const auto output = play (synth, { { 57, 0, true }, { 57, 2400, false } }, 96000).first;
            return peak (output, 48000, 72000);
        };

        const auto hall = tail (2, 0.8f), room = tail (0, 0.0f);
        check (hall > 0.003f && room < hall * 0.05f,
               "SPACE: dopo un secondo la Hall suona ancora (" + juce::String (hall, 3) + "), la Room piccola si è già spenta");
    }

    std::cout << "Sol Synth: ARP, Render e LIBRARY\n";
    {
        // ARP Up a 1/16 (a 120 BPM uno step ogni 6000 campioni): Do Mi Sol premuti a 1000, la prima nota subito
        const std::vector<std::tuple<int, int, bool>> chord { { 60, 1000, true }, { 64, 1000, true }, { 67, 1000, true } };
        ArpSettings up;
        up.on = true;
        SynthArp upArp;
        const auto upNotes = runArp (upArp, up, chord, 40000);
        const auto upTimes = timesOn (upNotes);
        auto gateOk = false;

        for (const auto& note : upNotes)
            gateOk = gateOk || (! note.on && note.note == 60 && std::abs (note.sample - (1000 + 3600)) <= 1);

        check (notesOn (upNotes, 6) == std::vector<int> { 60, 64, 67, 60, 64, 67 } && upTimes.size() >= 6 && upTimes[0] == 1000
                   && upTimes[1] == 7000 && upTimes[5] == 31000 && gateOk,
               "ARP Up a 1/16: Do Mi Sol Do Mi Sol, uno ogni 6000 campioni dal tasto premuto; Gate 60 % spegne dopo 3600");

        auto modeNotes = [&chord] (int mode, int octaves, size_t count)
        {
            ArpSettings settings;
            settings.on = true;
            settings.mode = mode;
            settings.octaves = octaves;
            SynthArp arp;
            return notesOn (runArp (arp, settings, chord, 80000), count);
        };

        check (modeNotes (1, 1, 4) == std::vector<int> { 67, 64, 60, 67 }
                   && modeNotes (2, 2, 12) == std::vector<int> { 60, 64, 67, 72, 76, 79, 76, 72, 67, 64, 60, 64 },
               "ARP Down scende; Up/Down con due ottave sale fino a 79 e torna giù senza ripetere gli estremi");

        ArpSettings played;
        played.on = true;
        played.mode = 4;
        SynthArp playedArp;
        const auto order = notesOn (runArp (playedArp, played, { { 67, 1000, true }, { 60, 1001, true }, { 64, 1002, true } }, 40000), 4);

        ArpSettings together;
        together.on = true;
        together.mode = 5;
        SynthArp chordArp;
        const auto chordTimes = timesOn (runArp (chordArp, together, chord, 12000));

        ArpSettings swung;
        swung.on = true;
        swung.swing = 0.5f;
        SynthArp swingArp;
        const auto swingTimes = timesOn (runArp (swingArp, swung, chord, 20000));

        check (order == std::vector<int> { 67, 60, 64, 67 } && chordTimes == std::vector<int> { 1000, 1000, 1000, 7000, 7000, 7000 }
                   && swingTimes.size() >= 3 && swingTimes[1] == 8500 && swingTimes[2] == 13000,
               "ARP Played nell'ordine premuto, Chord tutte insieme, Swing 50 % sposta gli step dispari di 1500 campioni");

        // HOLD: lasciati i tasti continua; un accordo nuovo prende il posto del vecchio
        ArpSettings holding;
        holding.on = true;
        holding.hold = true;
        SynthArp holdArp;
        const auto held = runArp (holdArp, holding, { { 60, 0, true }, { 64, 0, true }, { 60, 3000, false }, { 64, 3000, false },
                                                      { 67, 30000, true }, { 67, 31000, false } }, 60000);
        std::vector<int> early, late;

        for (const auto& note : held)
            if (note.on)
                (note.sample < 30000 ? early : late).push_back (note.note);

        check (early.size() == 5 && early[2] == 60 && early[3] == 64 && ! late.empty()
                   && std::all_of (late.begin(), late.end(), [] (int n) { return n == 67; }),
               "ARP HOLD: lasciati i tasti le note continuano; un accordo nuovo sostituisce il vecchio");

        // Con il brano che suona gli step stanno sulla griglia: il brano parte a 0,1 quarti, la prima nota al sedicesimo
        ArpSettings synced;
        synced.on = true;
        SynthArp syncArp;
        const auto gridTimes = timesOn (runArp (syncArp, synced, chord, 20000, true, 0.1));
        check (gridTimes.size() >= 2 && std::abs (gridTimes[0] - 3600) <= 1 && std::abs (gridTimes[1] - 9600) <= 1,
               "ARP con il brano che suona: le note cadono sulla griglia dei sedicesimi del brano");

        // DRILL: Chance a zero tace; Ratchet spezza ogni step in 2-4 colpi; Leap salta d'ottava; Accent fa le note piene
        auto drill = [&chord] (float chance, float ratchet, float leap, float accent)
        {
            ArpSettings settings;
            settings.on = true;
            settings.chance = chance;
            settings.ratchet = ratchet;
            settings.leap = leap;
            settings.accent = accent;
            SynthArp arp;
            return runArp (arp, settings, chord, 24000);
        };

        const auto silent = drill (0.0f, 0.0f, 0.0f, 0.0f);
        const auto ratcheted = timesOn (drill (1.0f, 1.0f, 0.0f, 0.0f));
        const auto leaping = notesOn (drill (1.0f, 0.0f, 1.0f, 0.0f));
        const auto accented = drill (1.0f, 0.0f, 0.0f, 1.0f);
        auto firstStepHits = 0;

        for (auto time : ratcheted)
            firstStepHits += time >= 1000 && time < 7000 ? 1 : 0;

        auto allLeap = ! leaping.empty();

        for (auto note : leaping)
            allLeap = allLeap && (note == 48 || note == 52 || note == 55 || note == 72 || note == 76 || note == 79);

        auto allLoud = true;

        for (const auto& note : accented)
            allLoud = allLoud && (! note.on || note.velocity > 0.99f);

        check (notesOn (silent).empty() && firstStepHits >= 2 && firstStepHits <= 4 && allLeap && allLoud,
               "DRILL: Chance 0 tace, Ratchet spezza lo step in " + juce::String (firstStepHits) + " colpi, Leap salta d'ottava, Accent suona pieno");

        // Spento: le note passano come sono; l'ultimo accordo si ricorda (per il Render)
        SynthArp off;
        const auto through = runArp (off, ArpSettings {}, { { 60, 100, true }, { 64, 100, true }, { 60, 5000, false }, { 64, 5000, false },
                                                           { 62, 9000, true } }, 10000);
        check (through.size() == 5 && through[0].sample == 100 && through[0].on && off.lastChord() == juce::Array<int> { 62 }
                   && upArp.lastChord() == juce::Array<int> { 60, 64, 67 },
               "ARP spento: le note passano come sono; l'ultimo accordo suonato si ricorda");

        // Nel synth: ARP acceso, l'accordo diventa una nota alla volta (prima il Do, poi il Mi)
        SolSynthProcessor arpeggiated;
        set (arpeggiated, "waveform", 0.0f);
        set (arpeggiated, "sustain", 1.0f);
        set (arpeggiated, "arpOn", 1.0f);
        set (arpeggiated, "arpGate", 1.0f);
        const auto sung = play (arpeggiated, { { 60, 0, true }, { 64, 0, true }, { 67, 0, true } }, 13000).first;
        check (std::abs (frequency (sung, 600, 5400) - 261.6) < 12.0 && std::abs (frequency (sung, 6600, 11400) - 329.6) < 12.0,
               "ARP nel synth: tre tasti, una nota alla volta (Do e poi Mi)");
    }

    {
        // Render: la nota tenuta due secondi, poi la coda finché tace; i file non si sovrascrivono
        const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("SolSynthRenderTest");
        folder.deleteRecursively();
        SolSynthProcessor synth;
        const auto* pluck = SynthLibrary::factoryPreset ("Neon Pluck");
        SynthDesign::apply (synth, pluck->values, pluck->name, pluck->category);
        const auto audio = SynthRender::render (synth, { 60 }, 48000.0);
        const auto first = SynthRender::renderToFile (synth, { 60 }, folder);
        const auto second = SynthRender::renderToFile (synth, { 60, 64, 67 }, folder);
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (first));
        auto loudest = 0.0f;

        for (int channel = 0; channel < 2; ++channel)
            loudest = std::max (loudest, audio.getMagnitude (channel, 0, audio.getNumSamples()));

        const auto tail = audio.getMagnitude (0, audio.getNumSamples() - 100, 100);
        check (audio.getNumSamples() > 96000 && audio.getNumSamples() < 30 * 48000 && loudest > 0.05f && tail < 0.01f
                   && first.getFileName() == "Neon Pluck C3.wav" && second.getFileName() == "Neon Pluck chord.wav"
                   && reader != nullptr && reader->bitsPerSample == 24 && reader->numChannels == 2,
               "Render: Neon Pluck in WAV a 24 bit con la coda del Delay (" + juce::String (audio.getNumSamples() / 48000.0, 1)
                   + " s), \"Neon Pluck C3\" e \"Neon Pluck chord\"");

        // Quattro variazioni di un suono con CHAOS: quattro file, tutti diversi
        SolSynthProcessor chaotic;
        const auto* chaos = SynthLibrary::factoryPreset ("Chaos Pluck");
        SynthDesign::apply (chaotic, chaos->values, chaos->name, chaos->category);
        juce::Random random (5);
        const auto files = SynthRender::renderVariations (chaotic, 60, 4, folder, random);
        auto different = true;

        for (int i = 0; i < files.size(); ++i)
            for (int k = i + 1; k < files.size(); ++k)
            {
                juce::MemoryBlock one, other;
                files[i].loadFileAsData (one);
                files[k].loadFileAsData (other);
                different = different && one != other;
            }

        reader.reset();
        check (files.size() == 4 && different && files[0].getFileName() == "Chaos Pluck C3 1.wav",
               "Render 4 variations: quattro file, ognuno diverso dagli altri");
        folder.deleteRecursively();
    }

    {
        // LIBRARY: un tuo suono si segna come preferito, si rinomina, si duplica, torna sul synth con il suo nome
        const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("SolSynthLibraryTest");
        folder.deleteRecursively();
        SolSynthProcessor maker;
        set (maker, "cutoff", 777.0f);
        set (maker, "filterType", 1.0f);
        auto mine = SynthPresets::fileFor (folder, "Dark pad");
        SynthPresets::save (mine, *maker.parameters.copyState().createXml());
        const auto starred = SynthLibrary::setFavourite (mine, true) && SynthLibrary::isFavourite (mine);
        const auto renamed = SynthLibrary::rename (mine, "Darker pad") && mine.getFileName() == "Darker pad.solpreset";
        const auto copy = SynthLibrary::duplicate (mine);
        SolSynthProcessor loaded;
        const auto back = SynthLibrary::loadMine (loaded, mine);
        const auto dragged = LibraryPanel::Drag::fromDescription (SynthLibrary::dragDescription ("Neon Pluck"));
        check (starred && renamed && copy.getFileName() == "Darker pad 2.solpreset" && SynthLibrary::isFavourite (mine) && back
                   && std::abs (loaded.parameters.getRawParameterValue ("cutoff")->load() - 777.0f) < 1.0f
                   && SynthDesign::nameOf (loaded) == "Darker pad" && dragged.kind == LibraryPanel::Drag::Kind::synthSound
                   && dragged.name == "Neon Pluck",
               "LIBRARY: il tuo suono con la stella, rinominato, duplicato, ricaricato con il suo nome; un suono di fabbrica si trascina sulle tracce");
        folder.deleteRecursively();
    }

    {
        // Load preset: rinominare con un nome già usato non tocca niente; il nome del preset che suona resta nel brano
        const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("SolLoadPresetTest");
        folder.deleteRecursively();
        SolSynthProcessor maker;
        auto first = SynthPresets::fileFor (folder, "Acid");
        const auto second = SynthPresets::fileFor (folder, "Bass");
        SynthPresets::save (first, *maker.parameters.copyState().createXml());
        SynthPresets::save (second, *maker.parameters.copyState().createXml());
        auto blocked = first;
        const auto refused = ! SynthPresets::rename (blocked, "Bass") && blocked == first && first.existsAsFile() && second.existsAsFile();
        const auto same = ! SynthPresets::rename (blocked, "Acid") && first.existsAsFile();
        const auto moved = SynthPresets::rename (first, "Acid 2") && first.getFileName() == "Acid 2.solpreset" && first.existsAsFile()
                           && SynthPresets::list (folder).size() == 2;

        SolSynthProcessor loaded;
        SynthLibrary::loadMine (loaded, first);
        SolSynthProcessor song;
        song.setStateXml (*loaded.parameters.copyState().createXml());
        check (refused && same && moved && SynthDesign::nameOf (song) == "Acid 2",
               "Load preset: un nome già usato non si prende, il preset rinominato si ricarica e il brano ricorda il suo nome");
        folder.deleteRecursively();
    }

    {
        // I suoni di fabbrica: tutte le categorie e i tre stili; ognuno suona pulito, non troppo forte né troppo piano
        juce::StringArray problems, categories, styles;

        for (const auto& preset : SynthDesign::factory())
        {
            SolSynthProcessor synth;
            SynthDesign::apply (synth, preset.values, preset.name, preset.category);
            categories.addIfNotAlreadyThere (preset.category);
            styles.addIfNotAlreadyThere (preset.style);
            const auto note = preset.category == "Bass" ? 40 : 60;
            const auto [left, right] = play (synth, { { note, 0, true }, { note, 36000, false } }, 72000);
            auto finite = true;

            for (size_t i = 0; i < left.size(); ++i)
                finite = finite && std::isfinite (left[i]) && std::isfinite (right[i]);

            const auto loudest = std::max (peak (left, 0, left.size()), peak (right, 0, right.size()));

            if (! finite || loudest < 0.03f || loudest > 1.2f || SynthDesign::nameOf (synth) != preset.name || SynthDesign::categoryOf (synth) != preset.category)
                problems.add (preset.name + " (" + juce::String (loudest, 2) + ")");
        }

        check (problems.isEmpty() && categories.size() == SynthDesign::categories().size() && styles.size() == SynthDesign::styles().size()
                   && SynthDesign::styles().size() == 12 && SynthDesign::factory().size() >= 160,
               "i " + juce::String ((int) SynthDesign::factory().size()) + " suoni di fabbrica: " + juce::String (SynthDesign::categories().size())
                   + " categorie, " + juce::String (styles.size()) + " stili, tutti puliti"
                   + (problems.isEmpty() ? juce::String() : ": " + problems.joinIntoString (", ")));

        // Nomi tutti diversi, stili tutti fra quelli del menu, e ogni regolazione è una manopola vera di Sol Synth
        {
            SolSynthProcessor reference;
            juce::StringArray ids, names, unknown;

            for (auto* parameter : reference.getParameters())
                if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter))
                    ids.add (ranged->paramID);

            for (const auto& preset : SynthDesign::factory())
            {
                if (names.contains (preset.name) || ! SynthDesign::styles().contains (preset.style))
                    unknown.add (preset.name);

                names.add (preset.name);

                for (const auto& [id, value] : preset.values)
                    if (! ids.contains (id))
                        unknown.add (preset.name + ": " + id);
            }

            check (unknown.isEmpty(), "i suoni di fabbrica hanno nomi diversi, stili del menu e solo manopole vere"
                                          + (unknown.isEmpty() ? juce::String() : ": " + unknown.joinIntoString (", ")));
        }

        // GENERATE: dieci suoni per categoria, puliti, con il nome; un basso suona un'ottava sotto
        juce::Random random (99);
        problems.clear();
        auto bassesLow = true;

        for (const auto& category : SynthDesign::categories())
        {
            for (int i = 0; i < 10; ++i)
            {
                juce::String name;
                const auto patch = SynthDesign::generate (category, random, name);
                SolSynthProcessor synth;
                SynthDesign::apply (synth, patch, name, category);
                const auto output = play (synth, { { 52, 0, true }, { 52, 24000, false } }, 48000).first;
                auto finite = true;

                for (auto value : output)
                    finite = finite && std::isfinite (value);

                const auto loudest = peak (output, 0, output.size());

                const auto named = category == "Lab" ? name.isNotEmpty() : name.endsWithIgnoreCase (category);
                auto strange = 0;

                for (const auto* id : { "tuningOn", "tapeOn", "foldOn", "crushOn", "chaosOn" })
                    strange += patch.count (id) > 0 && patch.at (id) > 0.5f ? 1 : 0;

                if (! finite || loudest < 0.01f || loudest > 1.3f || ! named || (category == "Lab" && strange < 2))
                    problems.add (category + " " + name + " (" + juce::String (loudest, 2) + ")");

                if (category == "Bass")
                    bassesLow = bassesLow && patch.at ("osc1Octave") < -0.5f;
            }
        }

        check (problems.isEmpty() && bassesLow, "GENERATE: 10 suoni per ognuna delle " + juce::String (SynthDesign::categories().size())
                                                    + " categorie, puliti e con il nome; i bassi un'ottava sotto, Lab con almeno due cose strane"
                                                    + (problems.isEmpty() ? juce::String() : ": " + problems.joinIntoString (", ")));

        // MUTATE: poco Amount, poco; tanto, tanto. "Back to a plain Sol Synth" torna al suono di Sol Synth 1
        SolSynthProcessor synth;
        const auto& start = SynthDesign::factory().front();
        SynthDesign::apply (synth, start.values, start.name, start.category);
        const auto base = SynthDesign::current (synth);
        auto distance = [&base] (const SynthDesign::Patch& other)
        {
            return std::abs (std::log (other.at ("cutoff") / base.at ("cutoff"))) + std::abs (std::log (other.at ("release") / base.at ("release")))
                   + std::abs (other.at ("detune") - base.at ("detune"));
        };

        auto little = 0.0f, lot = 0.0f;

        for (int i = 0; i < 40; ++i)
        {
            little += distance (SynthDesign::mutate (base, 0.05f, random));
            lot += distance (SynthDesign::mutate (base, 1.0f, random));
        }

        SynthDesign::apply (synth, {}, {}, {});
        check (lot > little * 6.0f && synth.currentSettings().filterType == 0 && synth.currentSettings().unison == 1 && ! synth.fxSettings().anyOn()
                   && ! synth.currentSettings().lfos[0].on && SynthDesign::nameOf (synth).isEmpty(),
               "MUTATE: Amount 100 % sposta il suono molto più del 5 %; senza patch Sol Synth torna quello di sempre");
    }
}
