// Test di Sol Drum: ogni suono 808 suona e poi si spegne, la cassa è intonata, i pad vuoti e le note fuori
// dai pad tacciono, chiusura (charleston), muto e solo, forza del tasto, drive, clic sul pad, stato e kit,
// lo strumento nelle tracce e nel brano. I campioni sui pad: suonano com'è il file, Inizio e Fine, al contrario,
// semitoni, attacco, decadimento, chiusura; svuota e torna all'808; nomi corti; stato e brano con i campioni
// (anche quelli che mancano). Fade out sfuma la fine; Release: One shot suona tutto, più corto sfuma lasciato il
// tasto (anche gli 808). I file vanno in una cartella temporanea, cancellata alla fine.

#include "../src/AudioEngine.h"
#include "../src/LibraryPanel.h"
#include "../src/ProjectFile.h"
#include "../src/drum/SolDrumProcessor.h"
#include "../src/drum/DrumWavetables.h"
#include "../src/drum/DrumDesign.h"
#include "../src/drum/DrumRender.h"
#include "TestCheck.h"

namespace
{
    constexpr double sampleRate = 48000.0;
    constexpr int blockSize = 512;

    void setParameter (SolDrumProcessor& drum, const juce::String& id, float value)
    {
        auto* parameter = drum.parameters.getParameter (id);
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
    }

    // Colpi (nota, campione) e restituisce il lato sinistro per totalSamples
    std::vector<float> play (SolDrumProcessor& drum, std::vector<std::pair<int, int>> hits, int totalSamples, float velocity = 1.0f)
    {
        juce::AudioBuffer<float> buffer (2, blockSize);
        std::vector<float> output;

        for (int done = 0; done < totalSamples; done += blockSize)
        {
            juce::MidiBuffer midi;

            for (auto [note, at] : hits)
                if (at >= done && at < done + blockSize)
                    midi.addEvent (juce::MidiMessage::noteOn (1, note, velocity), at - done);

            drum.processBlock (buffer, midi);
            output.insert (output.end(), buffer.getReadPointer (0), buffer.getReadPointer (0) + blockSize);
        }

        drum.reset();
        return output;
    }

    float peak (const std::vector<float>& samples, size_t from = 0, size_t to = SIZE_MAX)
    {
        auto highest = 0.0f;

        for (auto i = from; i < std::min (to, samples.size()); ++i)
            highest = std::max (highest, std::abs (samples[i]));

        return highest;
    }

    // Colpi e rilasci: (nota, campione, acceso)
    std::vector<float> playNotes (SolDrumProcessor& drum, std::vector<std::tuple<int, int, bool>> events, int totalSamples)
    {
        juce::AudioBuffer<float> buffer (2, blockSize);
        std::vector<float> output;

        for (int done = 0; done < totalSamples; done += blockSize)
        {
            juce::MidiBuffer midi;

            for (auto [note, at, on] : events)
                if (at >= done && at < done + blockSize)
                    midi.addEvent (on ? juce::MidiMessage::noteOn (1, note, 1.0f) : juce::MidiMessage::noteOff (1, note), at - done);

            drum.processBlock (buffer, midi);
            output.insert (output.end(), buffer.getReadPointer (0), buffer.getReadPointer (0) + blockSize);
        }

        drum.reset();
        return output;
    }

    // Quante volte passa per lo zero salendo, tra from e to: dà la frequenza
    double frequency (const std::vector<float>& samples, size_t from, size_t to)
    {
        auto crossings = 0;

        for (auto i = from + 1; i < to; ++i)
            if (samples[i - 1] < 0.0f && samples[i] >= 0.0f)
                ++crossings;

        return crossings * sampleRate / (double) (to - from);
    }

    // Un wav mono a 48 kHz: una rampa da 0 a 1 lunga rampLength (così si vede dove sta leggendo)
    constexpr int rampLength = 4800;

    juce::File writeRamp (const juce::File& folder, const juce::String& name)
    {
        auto file = folder.getChildFile (name);
        juce::AudioBuffer<float> audio (1, rampLength);

        for (int i = 0; i < rampLength; ++i)
            audio.setSample (0, i, (float) i / rampLength);

        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (sampleRate)
                                                       .withNumChannels (1).withBitsPerSample (24));
        writer->writeFromAudioSampleBuffer (audio, 0, rampLength);
        return file;
    }

    // Quanti campioni suonano (l'ultimo non muto + 1)
    int lengthOf (const std::vector<float>& samples)
    {
        for (auto i = (int) samples.size() - 1; i >= 0; --i)
            if (std::abs (samples[(size_t) i]) > 1.0e-6f)
                return i + 1;

        return 0;
    }

    bool near (float value, float expected, float tolerance) { return std::abs (value - expected) <= tolerance; }
}

void runDrumTests()
{
    std::cout << "Sol Drum: i suoni\n";
    {
        SolDrumProcessor drum;
        drum.prepareToPlay (sampleRate, blockSize);

        juce::StringArray levels;
        auto allGood = true;

        for (int pad = 0; pad < DrumKit::numPads; ++pad)
        {
            const auto& info = DrumKit::pad (pad);
            const auto sound = play (drum, { { DrumKit::firstNote + pad, 0 } }, (int) (sampleRate * 5.0));
            const auto loud = peak (sound, 0, (size_t) (sampleRate * 0.2));
            const auto end = peak (sound, (size_t) (sampleRate * 4.5));

            if (info.sound == DrumKit::Sound::none)
                allGood = allGood && loud < 1.0e-9f;
            else
                allGood = allGood && loud > 0.3f && loud < 0.95f && end < 1.0e-6f;

            if (info.sound != DrumKit::Sound::none)
                levels.add (juce::String (info.shortName).trim() + " " + juce::String (loud, 2));
        }

        check (allGood, "ogni suono 808 si sente (sotto 0 dB) e poi si spegne; i pad vuoti tacciono (" + levels.joinIntoString (", ") + ")");
        check (peak (play (drum, { { 35, 0 }, { 52, 0 }, { 60, 0 } }, 4800)) < 1.0e-9f, "le note fuori dai 16 pad tacciono");

        const auto kick = play (drum, { { DrumKit::firstNote, 0 } }, (int) sampleRate);
        const auto kickFrequency = frequency (kick, (size_t) (sampleRate * 0.25), (size_t) (sampleRate * 0.6));
        check (kickFrequency > 45.0 && kickFrequency < 60.0, "la cassa finisce intorno ai 50 Hz (" + juce::String (kickFrequency, 1) + " Hz)");

        setParameter (drum, DrumKit::parameterId (0, "tune"), 12.0f);
        // Alzata dura la metà: si misura nella metà del tempo
        const auto higher = frequency (play (drum, { { DrumKit::firstNote, 0 } }, (int) sampleRate), (size_t) (sampleRate * 0.125), (size_t) (sampleRate * 0.3));
        check (higher > kickFrequency * 1.8 && higher < kickFrequency * 2.2, "Tono +12: un'ottava sopra (" + juce::String (higher, 1) + " Hz)");
        setParameter (drum, DrumKit::parameterId (0, "tune"), 0.0f);

        // Tono abbassato come un campione: un'ottava sotto, e lungo il doppio
        auto soundingLength = [] (const std::vector<float>& samples)
        {
            for (auto i = samples.size(); i-- > 0;)
                if (std::abs (samples[i]) > 1.0e-4f)
                    return (int) i;

            return 0;
        };

        const auto kickLong = play (drum, { { DrumKit::firstNote, 0 } }, (int) (sampleRate * 4.0));
        setParameter (drum, DrumKit::parameterId (0, "tune"), -12.0f);
        const auto lower = play (drum, { { DrumKit::firstNote, 0 } }, (int) (sampleRate * 4.0));
        const auto lowerFrequency = frequency (lower, (size_t) (sampleRate * 0.5), (size_t) (sampleRate * 1.2));
        const auto stretch = (double) soundingLength (lower) / soundingLength (kickLong);
        check (lowerFrequency > kickFrequency * 0.45 && lowerFrequency < kickFrequency * 0.55 && stretch > 1.8 && stretch < 2.2,
               "Tono -12: un'ottava sotto e lunga il doppio, come un campione rallentato (" + juce::String (stretch, 2) + " volte)");
        check (peak (lower, (size_t) (sampleRate * 0.3), (size_t) (sampleRate * 0.6)) > peak (kickLong, (size_t) (sampleRate * 0.3), (size_t) (sampleRate * 0.6)),
               "la cassa abbassata resta forte, non si spegne prima");
        setParameter (drum, DrumKit::parameterId (0, "tune"), 0.0f);

        setParameter (drum, DrumKit::parameterId (0, "decay"), 0.1f);
        const auto shortKick = play (drum, { { DrumKit::firstNote, 0 } }, (int) sampleRate);
        check (peak (shortKick, (size_t) (sampleRate * 0.2)) < 0.01f && peak (kick, (size_t) (sampleRate * 0.2)) > 0.1f,
               "Decadimento corto: la cassa si spegne prima");
        setParameter (drum, DrumKit::parameterId (0, "decay"), DrumKit::pad (0).decaySeconds);
    }

    std::cout << "Sol Drum: chiusura, muto, solo, forza, drive\n";
    {
        SolDrumProcessor drum;
        drum.prepareToPlay (sampleRate, blockSize);
        const auto closed = DrumKit::firstNote + 6, open = DrumKit::firstNote + 10, snare = DrumKit::firstNote + 2;

        const auto openAlone = play (drum, { { open, 0 } }, (int) sampleRate);
        const auto choked = play (drum, { { open, 0 }, { closed, 4800 } }, (int) sampleRate);
        check (peak (openAlone, 9600, 14400) > 0.01f && peak (choked, 9600, 14400) < 1.0e-6f,
               "il charleston chiuso zittisce l'aperto (stesso gruppo di chiusura)");

        setParameter (drum, DrumKit::parameterId (10, "choke"), 0.0f);
        check (peak (play (drum, { { open, 0 }, { closed, 4800 } }, (int) sampleRate), 9600, 14400) > 0.01f,
               "senza gruppo l'aperto continua");

        setParameter (drum, DrumKit::parameterId (2, "mute"), 1.0f);
        check (peak (play (drum, { { snare, 0 } }, 9600)) < 1.0e-9f && drum.isPadSilent (2), "un pad muto non suona");
        setParameter (drum, DrumKit::parameterId (2, "mute"), 0.0f);

        setParameter (drum, DrumKit::parameterId (0, "solo"), 1.0f);
        check (peak (play (drum, { { snare, 0 } }, 9600)) < 1.0e-9f && peak (play (drum, { { DrumKit::firstNote, 0 } }, 9600)) > 0.1f,
               "con la cassa in solo suona solo la cassa");
        setParameter (drum, DrumKit::parameterId (0, "solo"), 0.0f);

        const auto full = peak (play (drum, { { DrumKit::firstNote, 0 } }, 9600, 1.0f));
        const auto soft = peak (play (drum, { { DrumKit::firstNote, 0 } }, 9600, 0.5f));
        check (std::abs (soft / full - 0.65f) < 0.02f, "forza a metà con Vel → livello al 70%: 65% del volume");

        setParameter (drum, "drive", 1.0f);
        setParameter (drum, DrumKit::parameterId (0, "level"), 6.0f);
        const auto driven = play (drum, { { DrumKit::firstNote, 0 }, { snare, 0 }, { DrumKit::firstNote + 3, 0 } }, 9600);
        check (peak (driven) <= 1.0001f && peak (driven) > 0.5f, "con il Drive al massimo il suono resta sotto 0 dB");
        setParameter (drum, "drive", 0.0f);
        setParameter (drum, DrumKit::parameterId (0, "level"), 0.0f);

        const auto before = drum.getHitCount (3);
        drum.audition (3);
        const auto clicked = play (drum, {}, 4800);
        check (peak (clicked) > 0.1f && drum.getHitCount (3) == before + 1, "un clic sul pad lo fa suonare (e lampeggiare)");

        juce::AudioBuffer<float> shape;
        DrumVoice::renderShape (drum.settingsFor (0, 1.0f), 22050.0, 4.0, shape);
        check (shape.getNumSamples() > 22050 * 0.4 && shape.getNumSamples() < 22050 * 1.5, "la forma della cassa dura quanto il suo decadimento");
    }

    std::cout << "Sol Drum: stato, kit, tracce\n";
    {
        SolDrumProcessor drum;
        check (drum.isAtDefaults() && drum.getKitName() == SolDrumProcessor::defaultKitName, "appena creata: kit 808 Classica");

        setParameter (drum, DrumKit::parameterId (5, "tune"), -5.0f);
        setParameter (drum, DrumKit::parameterId (5, "mute"), 1.0f);
        drum.setKitName ("Il mio kit");
        const auto state = drum.getStateXml();

        SolDrumProcessor copy;
        check (copy.setStateXml (*state) && copy.getKitName() == "Il mio kit"
                   && std::abs (copy.parameters.getRawParameterValue (DrumKit::parameterId (5, "tune"))->load() + 5.0f) < 0.01f
                   && copy.isPadSilent (5) && ! copy.isAtDefaults(),
               "dallo stato tornano kit, tono e muto dei pad");
        check (! copy.setStateXml (juce::XmlElement ("SolSynth1")), "lo stato di un altro strumento viene rifiutato");

        AudioEngine engine;
        engine.prepareToPlay (blockSize, sampleRate);
        engine.metronome.setEnabled (false);
        auto& track = engine.getTrack (0);
        engine.setInstrument (track.midi.getId(), AudioEngine::InstrumentKind::drum);
        check (&track.instrument() == &track.drum && track.isInstrumentAtDefaults(), "la traccia passa a Sol Drum");

        engine.previewNote (track.midi.getId(), DrumKit::firstNote, true);
        juce::AudioBuffer<float> buffer (2, blockSize);
        auto loudest = 0.0f;

        for (int i = 0; i < 8; ++i)
        {
            engine.getNextAudioBlock (juce::AudioSourceChannelInfo (buffer));
            loudest = std::max (loudest, buffer.getMagnitude (0, 0, blockSize));
        }

        check (loudest > 0.1f, "la cassa suona dalla traccia");

        track.drum.setKitName ("Kit del brano");
        AudioEngine reopened;
        reopened.applyProject (std::move (*ProjectFile::fromXml (*ProjectFile::toXml (engine.captureProject()))));
        check (reopened.getTrack (0).getInstrumentKind() == AudioEngine::InstrumentKind::drum
                   && reopened.getTrack (0).drum.getKitName() == "Kit del brano",
               "riaprendo il brano la traccia ha Sol Drum con il suo kit");

        using Drag = LibraryPanel::Drag;
        const auto dragged = Drag::fromDescription (Drag::describe (Drag::Kind::drum));
        check (dragged.kind == Drag::Kind::drum && dragged.goesOnTrack(), "Sol Drum si trascina dalla Libreria sulla traccia");
    }

    std::cout << "Sol Drum: i tuoi campioni sui pad\n";
    {
        const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory)
                                .getNonexistentChildFile ("SolDawDrum", "", false);
        folder.createDirectory();
        const auto ramp = writeRamp (folder, "kick_01.wav");
        const auto emptyNote = DrumKit::firstNote + 4; // E-2, un pad nato vuoto

        SolDrumProcessor drum;
        drum.prepareToPlay (sampleRate, blockSize);
        juce::String error;
        check (! drum.loadPadSample (4, folder.getChildFile ("non_esiste.wav"), &error) && error.isNotEmpty()
                   && drum.getPadSound (4) == DrumKit::Sound::synth && drum.getPadName (4) == "Low conga",
               "un file che non si legge non cambia il pad (la conga della 808 resta)");

        check (drum.loadPadSample (4, ramp) && drum.getPadSound (4) == DrumKit::Sound::sample
                   && drum.getPadName (4) == "kick_01" && drum.getPadShortName (4) == "KIC" && drum.getPadShortName (0) == "KCK",
               "il campione va sul pad: nome del file nel pannello, KIC nel Tracker");

        const auto played = play (drum, { { emptyNote, 0 } }, rampLength * 2);
        check (near (played[2400], 0.5f, 0.01f) && near (played[4000], 4000.0f / rampLength, 0.01f) && near ((float) lengthOf (played), rampLength, 2.0f),
               "il campione suona com'è, dall'inizio alla fine (" + juce::String (lengthOf (played)) + " campioni)");

        setParameter (drum, DrumKit::parameterId (4, "start"), 0.25f);
        setParameter (drum, DrumKit::parameterId (4, "end"), 0.5f);
        const auto part = play (drum, { { emptyNote, 0 } }, rampLength * 2);
        check (near (part[0], 0.25f, 0.01f) && near ((float) lengthOf (part), rampLength / 4.0f, 2.0f),
               "Inizio e Fine: suona solo il tratto in mezzo");

        setParameter (drum, DrumKit::parameterId (4, "reverse"), 1.0f);
        const auto backwards = play (drum, { { emptyNote, 0 } }, rampLength * 2);
        check (near (backwards[0], 0.5f, 0.01f) && backwards[100] < backwards[0] && near ((float) lengthOf (backwards), rampLength / 4.0f, 2.0f),
               "Al contrario: dalla Fine all'Inizio");
        setParameter (drum, DrumKit::parameterId (4, "reverse"), 0.0f);
        setParameter (drum, DrumKit::parameterId (4, "start"), 0.0f);
        setParameter (drum, DrumKit::parameterId (4, "end"), 1.0f);

        setParameter (drum, DrumKit::parameterId (4, "tune"), 12.0f);
        const auto higher = play (drum, { { emptyNote, 0 } }, rampLength * 2);
        check (near ((float) lengthOf (higher), rampLength / 2.0f, 3.0f) && near (higher[1200], 0.5f, 0.01f),
               "Semitoni +12: un'ottava sopra, lungo la metà");
        setParameter (drum, DrumKit::parameterId (4, "tune"), 0.0f);

        setParameter (drum, DrumKit::parameterId (4, "attack"), 0.05f);
        const auto slow = play (drum, { { emptyNote, 0 } }, rampLength * 2);
        check (slow[1200] < played[1200] * 0.6f && near (slow[3600], played[3600], 0.01f), "Attacco: il campione sale piano");
        setParameter (drum, DrumKit::parameterId (4, "attack"), 0.0f);

        setParameter (drum, DrumKit::parameterId (4, "decay"), 0.02f);
        const auto faded = play (drum, { { emptyNote, 0 } }, rampLength * 2);
        check (lengthOf (faded) < 2000 && lengthOf (faded) > 500, "Decadimento corto: il campione sfuma prima della fine");
        setParameter (drum, DrumKit::parameterId (4, "decay"), DrumKit::maxDecaySeconds);

        // Il charleston aperto (808) è zittito da un campione sul pad del chiuso
        check (drum.loadPadSample (6, ramp), "un campione anche su un pad 808 (charleston chiuso)");
        const auto open = DrumKit::firstNote + 10;
        const auto choked = play (drum, { { open, 0 }, { DrumKit::firstNote + 6, 2400 } }, (int) sampleRate);
        check (peak (choked, 9600, 14400) < 1.0e-6f, "il campione chiude il charleston aperto (stesso gruppo)");

        drum.clearPad (0);
        check (drum.getPadSound (0) == DrumKit::Sound::none && drum.getPadName (0) == "Empty" && drum.getPadShortName (0) == "---"
                   && peak (play (drum, { { DrumKit::firstNote, 0 } }, 9600)) < 1.0e-9f && drum.hasOwnSound (0),
               "Svuota pad: la cassa non suona più");

        // Lo stato si ricorda campioni e pad svuotati
        const auto state = drum.getStateXml();
        SolDrumProcessor copy;
        copy.prepareToPlay (sampleRate, blockSize);
        check (copy.setStateXml (*state) && copy.getPadSound (4) == DrumKit::Sound::sample && copy.getPadSampleFile (4) == ramp
                   && copy.getPadSound (6) == DrumKit::Sound::sample && copy.getPadSound (0) == DrumKit::Sound::none
                   && copy.getPadSound (2) == DrumKit::Sound::snare && ! copy.isAtDefaults()
                   && near (play (copy, { { emptyNote, 0 } }, rampLength * 2)[2400], 0.5f, 0.01f),
               "il kit si ricorda i campioni e i pad svuotati");

        drum.restorePad (0);
        drum.restorePad (6);
        drum.restorePad (4);
        check (drum.getPadSound (0) == DrumKit::Sound::kick && drum.getPadSound (6) == DrumKit::Sound::closedHat
                   && drum.getPadSound (4) == DrumKit::Sound::synth && drum.isAtDefaults()
                   && peak (play (drum, { { DrumKit::firstNote, 0 } }, 9600)) > 0.1f,
               "Torna al suo suono: la cassa, il charleston e la conga tornano come nuovi");

        // Un campione spostato o cancellato: il pad tace e lo si dice
        state->setAttribute (DrumKit::parameterId (4, "sample"), folder.getChildFile ("sparito.wav").getFullPathName());
        SolDrumProcessor lost;
        lost.prepareToPlay (sampleRate, blockSize);
        check (lost.setStateXml (*state) && lost.isPadSampleMissing (4) && lost.getMissingSamples().size() == 1
                   && lost.getPadSound (4) == DrumKit::Sound::none && peak (play (lost, { { emptyNote, 0 } }, 9600)) < 1.0e-9f
                   && lost.getPadName (4) == "sparito",
               "un campione che manca: il pad tace e Sol Drum lo segnala");

        // Nel brano
        AudioEngine engine;
        engine.prepareToPlay (blockSize, sampleRate);
        auto& track = engine.getTrack (0);
        engine.setInstrument (track.midi.getId(), AudioEngine::InstrumentKind::drum);
        track.drum.loadPadSample (4, ramp);
        AudioEngine reopened;
        reopened.applyProject (std::move (*ProjectFile::fromXml (*ProjectFile::toXml (engine.captureProject()))));
        check (reopened.getTrack (0).drum.getPadSampleFile (4) == ramp && reopened.getTrack (0).drum.getPadSound (4) == DrumKit::Sound::sample,
               "riaprendo il brano il pad ha ancora il suo campione");

        folder.deleteRecursively();
    }

    std::cout << "Sol Drum: Fade out e Release\n";
    {
        const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory)
                                .getNonexistentChildFile ("SolDawDrumRelease", "", false);
        folder.createDirectory();
        const auto ramp = writeRamp (folder, "snare_01.wav");
        const auto note = DrumKit::firstNote + 4;

        SolDrumProcessor drum;
        drum.prepareToPlay (sampleRate, blockSize);
        drum.loadPadSample (4, ramp);
        const auto plain = playNotes (drum, { { note, 0, true }, { note, 480, false } }, rampLength * 2);
        check (near ((float) lengthOf (plain), rampLength, 2.0f) && drum.parameters.getParameter (DrumKit::parameterId (4, "release"))->getCurrentValueAsText() == "One shot",
               "Release all'inizio è One shot: lasciato il tasto il colpo suona fino alla fine, come prima");

        setParameter (drum, DrumKit::parameterId (4, "fadeOut"), 0.05f); // 50 ms = 2400 campioni
        const auto faded = play (drum, { { note, 0 } }, rampLength * 2);
        const auto quarter = rampLength - 1200; // 25 ms prima della fine: a metà della sfumatura
        check (near (faded[1000], 1000.0f / rampLength, 0.01f) && near (faded[(size_t) quarter], 0.5f * (float) quarter / rampLength, 0.02f)
                   && std::abs (faded[(size_t) rampLength - 5]) < 0.01f,
               "Fade out 50 ms: prima suona com'è, poi sfuma fino a zero sulla Fine");
        setParameter (drum, DrumKit::parameterId (4, "fadeOut"), 0.0f);

        setParameter (drum, DrumKit::parameterId (4, "release"), 0.01f); // 10 ms = 480 campioni
        const auto released = playNotes (drum, { { note, 0, true }, { note, 480, false } }, rampLength * 2);
        check (near ((float) lengthOf (released), 960.0f, 4.0f) && near (released[400], 400.0f / rampLength, 0.01f),
               "Release 10 ms: lasciato il tasto il colpo sfuma e finisce (" + juce::String (lengthOf (released)) + " campioni)");

        setParameter (drum, DrumKit::parameterId (0, "release"), 0.02f); // la cassa 808, 20 ms
        const auto kick = playNotes (drum, { { DrumKit::firstNote, 0, true }, { DrumKit::firstNote, 1000, false } }, 48000);
        check (near ((float) lengthOf (kick), 1000.0f + 960.0f, 4.0f), "Release anche sugli 808: la cassa lasciata dopo 1000 campioni finisce 20 ms dopo");

        folder.deleteRecursively();
    }

    std::cout << "Sol Drum: i suoni e i kit gia' pronti\n";
    {
        // Il catalogo: nomi diversi, ogni kit ha 16 suoni che esistono
        juce::StringArray ids;
        auto unique = true;

        for (const auto& sound : DrumSounds::all())
        {
            unique = unique && ! ids.contains (sound.id);
            ids.add (sound.id);
        }

        auto complete = DrumSounds::kits().size() == 7;

        for (const auto& kit : DrumSounds::kits())
            for (const auto* id : kit.sounds)
                complete = complete && DrumSounds::find (id) != nullptr;

        check (unique && complete && DrumSounds::machines().size() == 7,
               "7 macchine, " + juce::String (ids.size()) + " suoni con nomi diversi, 7 kit con 16 suoni che esistono");

        // Ogni suono suona, senza esplodere, e finisce
        juce::StringArray problems;

        for (const auto& sound : DrumSounds::all())
        {
            DrumSettings settings;
            settings.sound = sound.classic;
            settings.recipe = &sound.recipe;
            settings.decaySeconds = sound.decaySeconds;
            juce::AudioBuffer<float> shape;
            DrumVoice::renderShape (settings, sampleRate, 6.0, shape);
            const auto loudest = shape.getMagnitude (0, shape.getNumSamples());
            auto finite = true;

            for (int i = 0; i < shape.getNumSamples(); ++i)
                finite = finite && std::isfinite (shape.getSample (0, i));

            if (! finite || loudest < 0.05f || loudest > 1.3f || shape.getNumSamples() >= (int) (5.9 * sampleRate))
                problems.add (juce::String (sound.id) + " (" + juce::String (loudest, 2) + ", "
                              + juce::String (shape.getNumSamples() / sampleRate, 2) + " s)");
        }

        check (problems.isEmpty(), "ogni suono si sente, non supera 1,3 e finisce da solo" + (problems.isEmpty() ? juce::String() : ": " + problems.joinIntoString (", ")));

        // Il gate: il rullante grosso della Synthwave si chiude a 0,29 s anche con il Decay a 0,6
        const auto& bigSnare = *DrumSounds::find ("Synthwave Big snare");
        DrumSettings gated;
        gated.sound = bigSnare.classic;
        gated.recipe = &bigSnare.recipe;
        gated.decaySeconds = bigSnare.decaySeconds;
        juce::AudioBuffer<float> gatedShape;
        DrumVoice::renderShape (gated, sampleRate, 2.0, gatedShape);
        check (gatedShape.getNumSamples() < (int) (0.31 * sampleRate) && gatedShape.getNumSamples() > (int) (0.27 * sampleRate),
               "il gate anni '80 chiude il rullante a " + juce::String (gatedShape.getNumSamples() / sampleRate, 3) + " s");

        // La quarta manopola cambia davvero il suono
        const auto& hardKick = *DrumSounds::find ("909 Kick");
        auto shapeWith = [&hardKick] (float character)
        {
            DrumSettings settings;
            settings.sound = hardKick.classic;
            settings.recipe = &hardKick.recipe;
            settings.decaySeconds = hardKick.decaySeconds;
            settings.character = character;
            juce::AudioBuffer<float> shape;
            DrumVoice::renderShape (settings, sampleRate, 1.0, shape);
            return shape;
        };

        const auto soft = shapeWith (0.0f), punchy = shapeWith (1.0f);
        auto difference = 0.0f;

        for (int i = 0; i < std::min (soft.getNumSamples(), punchy.getNumSamples()); ++i)
            difference = std::max (difference, std::abs (soft.getSample (0, i) - punchy.getSample (0, i)));

        check (difference > 0.2f, "Punch al minimo e al massimo: due casse diverse");
    }

    {
        SolDrumProcessor drum;
        drum.prepareToPlay (sampleRate, blockSize);
        drum.loadReadyKit (*DrumSounds::findKit ("909 Techno"));
        const auto choke = [&drum] (int pad) { return juce::roundToInt (drum.parameters.getRawParameterValue (DrumKit::parameterId (pad, "choke"))->load()); };
        const auto decay = [&drum] (int pad) { return drum.parameters.getRawParameterValue (DrumKit::parameterId (pad, "decay"))->load(); };

        check (drum.getKitName() == "909 Techno" && juce::String (drum.getPadBuiltIn (0).id) == "909 Kick" && drum.getPadName (0) == "Kick"
                   && drum.getPadSound (0) == DrumKit::Sound::synth && choke (6) == 1 && choke (10) == 1 && std::abs (decay (0) - 0.5f) < 0.01f,
               "il kit 909 Techno: la cassa della 909 con il suo Decay, i charleston che si chiudono a vicenda");
        check (peak (play (drum, { { DrumKit::firstNote, 0 } }, 9600)) > 0.2f
                   && peak (play (drum, { { DrumKit::firstNote + 6, 0 } }, 4800)) > 0.05f,
               "la cassa e il charleston della 909 suonano");

        SolDrumProcessor copy;
        const auto state = drum.getStateXml();
        check (copy.setStateXml (*state) && juce::String (copy.getPadBuiltIn (2).id) == "909 Snare" && copy.getKitName() == "909 Techno"
                   && ! copy.isAtDefaults(),
               "il kit salvato si ricorda i suoni della 909");

        drum.setPadSound (2, *DrumSounds::find ("Synthwave Big snare"));
        check (drum.getPadName (2) == "Big snare" && drum.getPadShortName (2) == "BSN" && ! drum.hasOwnSound (2)
                   && peak (play (drum, { { DrumKit::firstNote + 2, 0 } }, 9600)) > 0.05f,
               "Sound: il rullante grosso della Synthwave sul pad della 909, e suona");

        drum.loadReadyKit (*DrumSounds::findKit ("808 Classic"));
        check (drum.isAtDefaults() && drum.getPadName (4) == "Low conga" && drum.getPadName (7) == "Maracas",
               "808 Classic: come nuovo, con le conga e le maracas al posto dei pad vuoti");

        // I kit suonano tutti forti uguali, piu' o meno: la cassa di ognuno
        juce::StringArray levels;
        auto even = true;

        for (const auto& kit : DrumSounds::kits())
        {
            drum.loadReadyKit (kit);
            const auto loudest = peak (play (drum, { { DrumKit::firstNote, 0 } }, 9600));
            even = even && loudest > 0.3f && loudest < 1.3f;
            levels.add (juce::String (kit.name) + " " + juce::String (loudest, 2));
        }

        check (even, "la cassa di ogni kit fra 0,3 e 1,3 (" + levels.joinIntoString (", ") + ")");
    }

    std::cout << "Sol Drum: accorciare i suoni fatti dal codice\n";
    {
        auto shapeOf = [] (const char* id, float start, float end, float fadeOut)
        {
            const auto& sound = *DrumSounds::find (id);
            DrumSettings settings;
            settings.sound = sound.classic;
            settings.recipe = &sound.recipe;
            settings.decaySeconds = sound.decaySeconds;
            settings.start = start;
            settings.end = end;
            settings.fadeOutSeconds = fadeOut;
            juce::AudioBuffer<float> shape;
            DrumVoice::renderShape (settings, sampleRate, 6.0, shape);
            return std::make_pair (shape, DrumVoice::naturalSeconds (settings));
        };

        const auto [whole, natural] = shapeOf ("808 Kick", 0.0f, 1.0f, 0.0f);
        check (std::abs (whole.getNumSamples() / sampleRate - natural) < 0.01,
               "il colpo intero della cassa dura quanto dice naturalSeconds (" + juce::String (natural, 3) + " s)");

        const auto [quarter, unused1] = shapeOf ("808 Kick", 0.0f, 0.25f, 0.0f);
        check (std::abs (quarter.getNumSamples() / sampleRate - natural * 0.25) < 0.01,
               "Fine al 25 %: la cassa finisce a un quarto (" + juce::String (quarter.getNumSamples() / sampleRate, 3) + " s)");

        const auto [late, unused2] = shapeOf ("808 Kick", 0.5f, 1.0f, 0.0f);
        check (late.getNumSamples() < whole.getNumSamples() * 0.6 && late.getMagnitude (0, 200) < whole.getMagnitude (0, 2000) * 0.5f,
               "Inizio a metà: parte dalla coda, piano, e dura la metà");

        const auto [faded, unused3] = shapeOf ("909 Kick", 0.0f, 0.5f, 0.05f);
        const auto tail = faded.getMagnitude (0, faded.getNumSamples() - 200, 200);
        const auto beforeFade = faded.getMagnitude (0, faded.getNumSamples() - (int) (0.06 * sampleRate), 200);
        check (tail < beforeFade * 0.2f, "Fade out: prima della Fine la cassa della 909 sfuma (" + juce::String (tail, 3) + " contro "
                                             + juce::String (beforeFade, 3) + ")");

        const auto [bigSnare, gated] = shapeOf ("Synthwave Big snare", 0.0f, 1.0f, 0.0f);
        check (std::abs (gated - 0.29) < 0.01, "il colpo intero del rullante col gate finisce al gate (" + juce::String (gated, 3) + " s)");

        // Sul pad: la Fine al 30 % accorcia la cassa che suona
        SolDrumProcessor drum;
        drum.prepareToPlay (sampleRate, blockSize);
        const auto full = play (drum, { { DrumKit::firstNote, 0 } }, (int) (1.2 * sampleRate));
        drum.parameters.getParameter (DrumKit::parameterId (0, "end"))->setValueNotifyingHost (0.3f);
        const auto cut = play (drum, { { DrumKit::firstNote, 0 } }, (int) (1.2 * sampleRate));
        const auto cutAt = (size_t) (natural * 0.3 * sampleRate) + 100;
        check (peak (full, cutAt, cutAt + 4800) > 0.01f && peak (cut, cutAt, cut.size()) < 1.0e-6f && peak (cut, 0, 2000) > 0.2f,
               "sul pad: con la Fine al 30 % la cassa si ferma lì (prima suonava ancora)");
    }

    std::cout << "Sol Drum ENGINE\n";
    {
        auto shapeOf = [] (const DrumSounds::Recipe& recipe, float decay)
        {
            DrumSettings settings;
            settings.sound = DrumKit::Sound::synth;
            settings.recipe = &recipe;
            settings.decaySeconds = decay;
            juce::AudioBuffer<float> shape;
            DrumVoice::renderShape (settings, sampleRate, 4.0, shape);
            return shape;
        };

        // Quanto è brillante: quante volte la forma passa per lo zero
        auto crossings = [] (const juce::AudioBuffer<float>& shape)
        {
            auto count = 0;

            for (int i = 1; i < shape.getNumSamples(); ++i)
                count += (shape.getSample (0, i - 1) < 0.0f) != (shape.getSample (0, i) < 0.0f) ? 1 : 0;

            return count;
        };

        // Un suono si salva e si rilegge uguale, ogni ingrediente
        auto custom = DrumSounds::customFrom (*DrumSounds::find ("909 Snare"));
        auto& r = custom.recipe;
        r.bodyWave = DrumSounds::Recipe::Wave::square; r.secondWave = DrumSounds::Recipe::Wave::saw; r.fm = 2.5f; r.ring = true;
        r.secondSeconds = 0.12f; r.color = -0.4f; r.digital = true; r.clickHz = 3000.0f; r.post = 'n'; r.postHz = 1200.0f;
        r.postEnv = 2.0f; r.outDrive = 0.3f; r.crush = 0.2f; r.hands = 3; r.gate = 0.4f;
        custom.name = "Il mio rullante";
        const auto copy = DrumSounds::fromXml (*DrumSounds::toXml (custom));
        check (copy.has_value() && copy->name == "Il mio rullante" && copy->family == "Snare" && copy->recipe.bodyWave == r.bodyWave
                   && copy->recipe.secondWave == r.secondWave && copy->recipe.ring && copy->recipe.digital && copy->recipe.post == 'n'
                   && std::abs (copy->recipe.fm - 2.5f) < 1.0e-6f && std::abs (copy->recipe.color + 0.4f) < 1.0e-6f && copy->recipe.hands == 3
                   && std::abs (copy->recipe.decay - 0.25f) < 1.0e-6f && copy->recipe.knob == r.knob,
               "un suono di ENGINE si salva e si rilegge uguale (forme d'onda, FM, ring, colore, filtro, crush...)");

        // Aperto in ENGINE, un suono di Sol Drum suona uguale sul pad (due Sol Drum nuovi: il primo colpo ha lo stesso rumore)
        SolDrumProcessor original;
        original.prepareToPlay (sampleRate, blockSize);
        original.loadReadyKit (*DrumSounds::findKit ("909 Techno"));
        const auto before = play (original, { { DrumKit::firstNote + 2, 0 } }, 9600);

        SolDrumProcessor drum;
        drum.prepareToPlay (sampleRate, blockSize);
        drum.loadReadyKit (*DrumSounds::findKit ("909 Techno"));
        drum.setPadCustom (2, DrumSounds::customFrom (drum.getPadBuiltIn (2)), false);
        const auto after = play (drum, { { DrumKit::firstNote + 2, 0 } }, 9600);
        auto same = before.size() == after.size();

        for (size_t i = 0; i < before.size() && same; ++i)
            same = std::abs (before[i] - after[i]) < 1.0e-5f;

        check (same && drum.getPadName (2) == "909 Snare" && drum.getPadOrigin (2) == "ENGINE sound" && drum.hasOwnSound (2),
               "aperto in ENGINE, il rullante della 909 suona identico (e il pad dice ENGINE sound)");

        // Le 808 di sempre: una ricetta che gli somiglia
        const auto& classicKick = *DrumSounds::find ("808 Kick");
        DrumSettings classic;
        classic.sound = classicKick.classic;
        classic.decaySeconds = classicKick.decaySeconds;
        juce::AudioBuffer<float> classicShape;
        DrumVoice::renderShape (classic, sampleRate, 4.0, classicShape);
        const auto lookalike = shapeOf (DrumSounds::customFrom (classicKick).recipe, classicKick.decaySeconds);
        check (std::abs (lookalike.getMagnitude (0, lookalike.getNumSamples()) - classicShape.getMagnitude (0, classicShape.getNumSamples())) < 0.15f
                   && std::abs (lookalike.getNumSamples() - classicShape.getNumSamples()) < (int) (0.05 * sampleRate),
               "la cassa 808 di sempre aperta in ENGINE: forte e lunga uguale");

        // Gli ingredienti nuovi cambiano davvero il suono
        DrumSounds::Recipe tone;
        tone.body = 200.0f; tone.decay = 0.3f; tone.balance = 0.6f;
        const auto sine = shapeOf (tone, 0.3f);
        auto squareRecipe = tone; squareRecipe.bodyWave = DrumSounds::Recipe::Wave::square;
        auto fmRecipe = tone; fmRecipe.second = 310.0f; fmRecipe.fm = 4.0f;
        check (std::abs (shapeOf (squareRecipe, 0.3f).getRMSLevel (0, 0, 2400) - sine.getRMSLevel (0, 0, 2400)) > 0.05f
                   && crossings (shapeOf (fmRecipe, 0.3f)) > crossings (sine) + 20,
               "l'onda quadra è più piena della sinusoide, l'FM la riempie di armoniche");

        DrumSounds::Recipe hiss;
        hiss.noise = 1.0f; hiss.filter = 'l'; hiss.noiseHz = 18000.0f; hiss.decay = 0.3f;
        auto dark = hiss; dark.color = -0.9f;
        auto bright = hiss; bright.color = 0.9f;
        check (crossings (shapeOf (bright, 0.3f)) > crossings (shapeOf (dark, 0.3f)) * 3,
               "Color: il rumore scuro passa per lo zero molto meno di quello brillante");

        auto filtered = hiss; filtered.post = 'l'; filtered.postHz = 300.0f;
        auto crushed = tone; crushed.crush = 1.0f;
        check (crossings (shapeOf (filtered, 0.3f)) < crossings (shapeOf (hiss, 0.3f)) / 4
                   && shapeOf (crushed, 0.3f).getMagnitude (0, 0, 100) > 0.0f,
               "il filtro di tutto il suono toglie gli acuti; Crush suona a scalini");

        auto stretched = tone; stretched.bodySeconds = 0.1f;
        check (shapeOf (stretched, 0.6f).getNumSamples() > shapeOf (stretched, 0.3f).getNumSamples() * 3 / 2,
               "girando il Decay del pad, anche il tempo proprio di Tone 1 si allunga");

        // Il kit si ricorda il suono di ENGINE; "Back to its sound" lo toglie
        auto mine = DrumSounds::customFrom (drum.getPadBuiltIn (0));
        mine.name = "Cassa di Franco";
        mine.shortName = "CDF";
        mine.recipe.drop = 6.0f;
        drum.setPadCustom (0, mine, true);
        SolDrumProcessor reopened;
        check (reopened.setStateXml (*drum.getStateXml()) && reopened.getPadCustom (0) != nullptr && reopened.getPadName (0) == "Cassa di Franco"
                   && reopened.getPadShortName (0) == "CDF" && std::abs (reopened.getPadCustom (0)->recipe.drop - 6.0f) < 1.0e-6f
                   && reopened.getPadCustom (2) != nullptr && ! reopened.isAtDefaults(),
               "il kit salvato si ricorda i suoni fatti con ENGINE, interi");

        reopened.restorePad (0);
        check (reopened.getPadCustom (0) == nullptr && reopened.getPadName (0) == "Kick" && juce::String (reopened.getPadBuiltIn (0).id) == "909 Kick",
               "Back to its sound: via il suono di ENGINE, torna la cassa della 909");
    }

    std::cout << "Sol Drum ENGINE: il wavetable\n";
    {
        DrumWavetables::prepare();
        std::vector<float> first ((size_t) DrumWavetables::frameSize), last ((size_t) DrumWavetables::frameSize);
        auto healthy = DrumWavetables::names().size() == DrumWavetables::numTables;
        juce::StringArray still;

        for (int table = 0; table < DrumWavetables::numTables; ++table)
        {
            DrumWavetables::frameAt (table, 0.0f, first.data());
            DrumWavetables::frameAt (table, 1.0f, last.data());
            auto peak = 0.0f, difference = 0.0f;

            for (size_t i = 0; i < first.size(); ++i)
            {
                healthy = healthy && std::isfinite (first[i]) && std::isfinite (last[i]);
                peak = std::max ({ peak, std::abs (first[i]), std::abs (last[i]) });
                difference = std::max (difference, std::abs (first[i] - last[i]));
            }

            healthy = healthy && peak <= 1.001f && peak > 0.9f;

            if (difference < 0.1f)
                still.add (DrumWavetables::names()[table]);
        }

        check (healthy && still.isEmpty(), "8 tabelle, forme pulite fino a 1, e ognuna cambia da un capo all'altro"
                                               + (still.isEmpty() ? juce::String() : ": ferme " + still.joinIntoString (", ")));

        // Niente aliasing: a 15 kHz il dente di sega diventa una sinusoide (la seconda armonica passerebbe i 24 kHz); a 50 Hz ha tutte le sue armoniche
        auto likeSine = [] (double frequency)
        {
            auto product = 0.0, energy = 0.0, sineEnergy = 0.0;

            for (int i = 0; i < 512; ++i)
            {
                const auto phase = i / 512.0;
                const auto value = DrumWavetables::sample (0, 1.0f, phase, frequency, 48000.0);
                const auto reference = std::sin (juce::MathConstants<double>::twoPi * phase);
                product += value * reference;
                energy += value * value;
                sineEnergy += reference * reference;
            }

            return product / std::sqrt (energy * sineEnergy);
        };

        check (likeSine (15000.0) > 0.999 && likeSine (50.0) < 0.95,
               "a 15 kHz il dente di sega della tabella Analog è una sinusoide (niente fruscio), a 50 Hz è intero");

        // Lo Sweep: all'inizio la stessa onda, dopo un'altra
        auto shapeWithSweep = [] (float sweep)
        {
            DrumSounds::Recipe r;
            r.body = 110.0f; r.decay = 0.5f; r.balance = 0.6f;
            r.bodyWave = DrumSounds::Recipe::Wave::table;
            r.bodyTable.index = 2;
            r.bodyTable.sweep = sweep;
            r.bodyTable.sweepSeconds = 0.05f;
            DrumSettings settings;
            settings.sound = DrumKit::Sound::synth;
            settings.recipe = &r;
            settings.decaySeconds = 0.5f;
            juce::AudioBuffer<float> shape;
            DrumVoice::renderShape (settings, sampleRate, 1.0, shape);
            return shape;
        };

        const auto still2 = shapeWithSweep (0.0f), moving = shapeWithSweep (1.0f);
        auto differenceAt = [&] (int from, int count)
        {
            auto most = 0.0f;

            for (int i = from; i < from + count; ++i)
                most = std::max (most, std::abs (still2.getSample (0, i) - moving.getSample (0, i)) / std::max (0.05f, std::abs (still2.getSample (0, i)) + 0.05f));

            return most;
        };

        check (differenceAt (0, 20) < 0.05f && differenceAt ((int) (0.2 * sampleRate), 2000) > 0.5f,
               "Sweep: il colpo parte con la stessa onda e poi si trasforma");

        auto custom = DrumSounds::customFrom (*DrumSounds::find ("909 Kick"));
        custom.recipe.bodyWave = DrumSounds::Recipe::Wave::table;
        custom.recipe.bodyTable = { 6, 0.3f, -0.4f, 0.2f };
        custom.recipe.secondWave = DrumSounds::Recipe::Wave::table;
        custom.recipe.secondTable = { 3, 0.8f, 0.5f, 0.05f };
        const auto copy = DrumSounds::fromXml (*DrumSounds::toXml (custom));
        check (copy.has_value() && copy->recipe.bodyWave == DrumSounds::Recipe::Wave::table && copy->recipe.bodyTable.index == 6
                   && std::abs (copy->recipe.bodyTable.sweep + 0.4f) < 1.0e-6f && copy->recipe.secondTable.index == 3
                   && std::abs (copy->recipe.secondTable.sweepSeconds - 0.05f) < 1.0e-6f,
               "un suono con il wavetable si salva e si rilegge uguale (tabella, posizione, sweep)");
    }

    std::cout << "Sol Drum ENGINE: GENERATE, MUTATE e le manopole semplici\n";
    {
        juce::Random random (1234);
        juce::StringArray problems;

        auto peakAndLength = [] (const DrumSounds::Custom& sound)
        {
            DrumSettings settings;
            settings.sound = DrumKit::Sound::synth;
            settings.recipe = &sound.recipe;
            settings.decaySeconds = sound.decaySeconds;
            juce::AudioBuffer<float> shape;
            DrumVoice::renderShape (settings, sampleRate, 6.0, shape);
            auto finite = true;

            for (int i = 0; i < shape.getNumSamples(); ++i)
                finite = finite && std::isfinite (shape.getSample (0, i));

            return std::make_tuple (shape.getMagnitude (0, shape.getNumSamples()), shape.getNumSamples() / sampleRate, finite);
        };

        for (const auto& family : DrumDesign::families())
        {
            for (int i = 0; i < 25; ++i)
            {
                const auto sound = DrumDesign::generate (family, random);
                const auto [peak, seconds, finite] = peakAndLength (sound);

                if (! finite || peak < 0.6f || peak > 1.1f || seconds > 5.5 || sound.family != family || ! sound.name.endsWithIgnoreCase (family))
                    problems.add (family + " " + sound.name + " (" + juce::String (peak, 2) + ", " + juce::String (seconds, 2) + " s)");
            }
        }

        check (problems.isEmpty(), "GENERATE: 25 suoni per ognuna delle 7 famiglie, tutti forti uguali (circa 0,85), puliti, che finiscono"
                                       + (problems.isEmpty() ? juce::String() : ": " + problems.joinIntoString (", ")));

        auto kicksLow = true, hatsChoke = true;

        for (int i = 0; i < 25; ++i)
        {
            kicksLow = kicksLow && DrumDesign::generate ("Kick", random).recipe.body < 75.0f;
            hatsChoke = hatsChoke && DrumDesign::generate ("Hat", random).chokeGroup == 1;
        }

        check (kicksLow && hatsChoke, "una cassa resta una cassa (sotto i 75 Hz), i charleston si chiudono a vicenda");

        // MUTATE: con poco Amount poco, con tanto tanto; gli strati spenti restano spenti
        const auto start = DrumDesign::generate ("Kick", random);
        auto distance = [&start] (const DrumSounds::Custom& other)
        {
            return std::abs (std::log (other.recipe.body / start.recipe.body)) + std::abs (std::log (other.decaySeconds / start.decaySeconds))
                   + std::abs (std::log (other.recipe.dropSeconds / start.recipe.dropSeconds));
        };

        auto little = 0.0f, lot = 0.0f;
        auto offStaysOff = true;

        for (int i = 0; i < 40; ++i)
        {
            little += distance (DrumDesign::mutate (start, 0.05f, random));
            const auto changed = DrumDesign::mutate (start, 1.0f, random);
            lot += distance (changed);
            offStaysOff = offStaysOff && (start.recipe.secondLevel > 0.0f || changed.recipe.secondLevel <= 0.0f)
                          && (start.recipe.hands > 0 || changed.recipe.hands == 0);
        }

        check (lot > little * 6.0f && offStaysOff && DrumDesign::mutate (start, 0.5f, random).family == "Kick",
               "MUTATE: Amount 100 % sposta il suono molto più del 5 %, resta una cassa, non accende strati spenti");

        // Le macro: al centro il suono com'è; Pitch +12 raddoppia il tono; tornando al centro torna uguale
        DrumDesign::Macros none;
        const auto same = DrumDesign::withMacros (start, none);
        DrumDesign::Macros octave;
        octave.pitch = 12.0f;
        octave.tone = 1.0f;
        const auto higher = DrumDesign::withMacros (start, octave);
        check (std::abs (same.recipe.body - start.recipe.body) < 1.0e-6f && std::abs (same.recipe.noiseHz - start.recipe.noiseHz) < 1.0e-3f
                   && std::abs (higher.recipe.body / start.recipe.body - 2.0f) < 1.0e-3f && higher.recipe.noiseHz > start.recipe.noiseHz * 3.0f,
               "le manopole semplici: al centro niente cambia, Pitch +12 è un'ottava sopra, Tone schiarisce");
    }

    std::cout << "Sol Drum ENGINE: pettine, Width, Space e modulazioni\n";
    {
        // Un colpo di una ricetta, in stereo: sinistra e destra
        auto renderStereo = [] (const DrumSounds::Recipe& recipe, float decay, double bpm = 120.0)
        {
            DrumSettings settings;
            settings.sound = DrumKit::Sound::synth;
            settings.recipe = &recipe;
            settings.decaySeconds = decay;
            settings.bpm = bpm;
            DrumVoice voice;
            voice.start (settings, 0, sampleRate, 99);
            std::vector<float> left ((size_t) sampleRate * 2, 0.0f), right ((size_t) sampleRate * 2, 0.0f);

            for (size_t done = 0; done < left.size() && voice.isActive(); done += blockSize)
                voice.render (left.data() + done, right.data() + done, (int) std::min ((size_t) blockSize, left.size() - done));

            return std::make_pair (left, right);
        };

        // Width: rumore e metallo ai lati, il tono al centro; in mono (sinistra + destra) il suono è quello di prima
        DrumSounds::Recipe snare;
        snare.body = 180.0f;
        snare.bodySeconds = 0.08f;
        snare.noise = 0.8f;
        snare.filter = 'b';
        snare.noiseHz = 3000.0f;
        snare.post = 'l';
        snare.postHz = 6000.0f;
        snare.outDrive = 0.4f;
        auto wide = snare;
        wide.width = 0.9f;
        const auto [narrowLeft, narrowRight] = renderStereo (snare, 0.25f);
        const auto [wideLeft, wideRight] = renderStereo (wide, 0.25f);
        auto monoDifference = 0.0f, sideEnergy = 0.0f, narrowSide = 0.0f;

        for (size_t i = 0; i < wideLeft.size(); ++i)
        {
            monoDifference = std::max (monoDifference, std::abs ((wideLeft[i] + wideRight[i]) * 0.5f - narrowLeft[i]));
            sideEnergy += std::abs (wideLeft[i] - wideRight[i]);
            narrowSide += std::abs (narrowLeft[i] - narrowRight[i]);
        }

        auto toneOnly = snare;
        toneOnly.noise = 0.0f;
        toneOnly.width = 1.0f;
        const auto [toneLeft, toneRight] = renderStereo (toneOnly, 0.25f);
        check (monoDifference < 1.0e-4f && sideEnergy > 50.0f && narrowSide < 1.0e-9f && toneLeft == toneRight,
               "Width: il rumore si allarga (sinistra e destra diverse), il tono resta al centro, in mono il suono non cambia");

        // Il pettine: il rumore risuona all'altezza scelta (si ripete ogni 1/200 di secondo)
        DrumSounds::Recipe burst;
        burst.noise = 1.0f;
        burst.filter = 'h';
        burst.noiseHz = 100.0f;
        burst.noiseSeconds = 0.01f;
        auto combed = burst;
        combed.post = 'c';
        combed.combHz = 200.0f;
        combed.combFeedback = 0.9f;
        auto correlation = [] (const std::vector<float>& samples, size_t from, size_t lag)
        {
            double product = 0.0, energy = 0.0;

            for (auto i = from; i < from + 4800; ++i)
            {
                product += samples[i] * samples[i + lag];
                energy += samples[i] * samples[i];
            }

            return energy > 0.0 ? product / energy : 0.0;
        };

        const auto plain = renderStereo (burst, 0.3f).first;
        const auto ringing = renderStereo (combed, 0.3f).first;
        const auto lag = (size_t) (sampleRate / 200.0);
        check (correlation (ringing, 1200, lag) > 0.6 && lengthOf (ringing) > lengthOf (plain) + 2400,
               "COMB: il rumore risuona a 200 Hz e continua a suonare dopo il colpo");

        // Le modulazioni: un LFO quadro al tempo del brano (1/4) che spegne e accende il volume
        DrumSounds::Recipe tone;
        tone.body = 300.0f;
        tone.decay = 2.0f;
        auto pulsing = tone;
        auto& lfo = pulsing.mods[0];
        lfo.on = true;
        lfo.source = DrumSounds::Recipe::Mod::Source::lfo;
        lfo.shape = DrumSounds::Recipe::Mod::Shape::square;
        lfo.sync = true;
        lfo.division = 4; // 1/4
        lfo.amount = -1.0f;
        lfo.target = DrumSounds::Recipe::Mod::Target::level;
        const auto fast = renderStereo (pulsing, 2.0f, 120.0).first;
        const auto slow = renderStereo (pulsing, 2.0f, 60.0).first;
        const auto quarter = (size_t) (sampleRate * 0.5); // un quarto a 120
        check (peak (fast, 0, quarter / 2 - 100) < 1.0e-6f && peak (fast, quarter / 2 + 100, quarter) > 0.1f
                   && peak (slow, 0, quarter - 100) < 1.0e-6f && peak (slow, quarter + 100, quarter * 2) > 0.1f,
               "LFO con SYNC: a 120 BPM un 1/4 dura mezzo secondo, a 60 BPM uno (il volume si spegne e si accende al tempo)");

        // ENV sul tono: parte due ottave sopra e scende
        auto sweeping = tone;
        auto& env = sweeping.mods[1];
        env.on = true;
        env.source = DrumSounds::Recipe::Mod::Source::envelope;
        env.attack = 0.0f;
        env.decay = 0.3f;
        env.amount = 1.0f;
        env.target = DrumSounds::Recipe::Mod::Target::tone1Pitch;
        const auto swept = renderStereo (sweeping, 2.0f).first;
        const auto early = frequency (swept, 0, 960), late = frequency (swept, 48000, 52800);
        check (early > 700.0 && std::abs (late - 300.0) < 15.0, "ENV sul pitch di Tone 1: parte due ottave sopra e torna al suo tono");

        // Si salvano e si rileggono: pettine, Width, Space, le due modulazioni
        DrumSounds::Custom custom;
        custom.recipe = sweeping;
        custom.recipe.post = 'c';
        custom.recipe.combHz = 330.0f;
        custom.recipe.combFeedback = 0.8f;
        custom.recipe.width = 0.6f;
        custom.recipe.space = DrumSounds::Recipe::Space::plate;
        custom.recipe.spaceSize = 0.7f;
        custom.recipe.spaceMix = 0.4f;
        custom.recipe.mods[0] = lfo;
        const auto read = DrumSounds::fromXml (*DrumSounds::toXml (custom));
        const auto& r = read->recipe;
        check (read.has_value() && r.post == 'c' && near (r.combHz, 330.0f, 0.01f) && near (r.combFeedback, 0.8f, 1.0e-4f) && near (r.width, 0.6f, 1.0e-4f)
                   && r.space == DrumSounds::Recipe::Space::plate && near (r.spaceSize, 0.7f, 1.0e-4f) && near (r.spaceMix, 0.4f, 1.0e-4f)
                   && r.mods[0].on && r.mods[0].sync && r.mods[0].division == 4 && r.mods[0].shape == DrumSounds::Recipe::Mod::Shape::square
                   && r.mods[0].target == DrumSounds::Recipe::Mod::Target::level && near (r.mods[0].amount, -1.0f, 1.0e-4f)
                   && r.mods[1].source == DrumSounds::Recipe::Mod::Source::envelope && r.mods[1].target == DrumSounds::Recipe::Mod::Target::tone1Pitch
                   && near (r.mods[1].decay, 0.3f, 1.0e-4f),
               "un suono con pettine, Width, Space e modulazioni si salva e si rilegge uguale");

        // Space: il pad ha la sua coda (stanza, piastra) o la sua eco, in stereo, e poi si addormenta
        auto spaceTail = [&] (DrumSounds::Recipe::Space kind, float size)
        {
            SolDrumProcessor drum;
            drum.prepareToPlay (sampleRate, blockSize);
            DrumSounds::Custom sound;
            sound.decaySeconds = 0.05f;
            sound.recipe.body = 0.0f;
            sound.recipe.click = 1.0f;
            sound.recipe.clickSeconds = 0.002f;
            sound.recipe.space = kind;
            sound.recipe.spaceSize = size;
            sound.recipe.spaceMix = 1.0f;
            sound.recipe.balance = 0.8f;
            drum.setPadCustom (0, sound, true);

            juce::AudioBuffer<float> buffer (2, blockSize);
            std::vector<float> left, right;

            for (int done = 0; done < (int) sampleRate * 6; done += blockSize)
            {
                juce::MidiBuffer midi;

                if (done == 0)
                    midi.addEvent (juce::MidiMessage::noteOn (1, DrumKit::firstNote, 1.0f), 0);

                drum.processBlock (buffer, midi);
                left.insert (left.end(), buffer.getReadPointer (0), buffer.getReadPointer (0) + blockSize);
                right.insert (right.end(), buffer.getReadPointer (1), buffer.getReadPointer (1) + blockSize);
            }

            return std::make_pair (left, right);
        };

        const auto [roomLeft, roomRight] = spaceTail (DrumSounds::Recipe::Space::room, 0.5f);
        const auto [plateLeft, plateRight] = spaceTail (DrumSounds::Recipe::Space::plate, 0.5f);
        const auto [echoLeft, echoRight] = spaceTail (DrumSounds::Recipe::Space::echo, 0.5f);
        const auto afterHit = (size_t) (sampleRate * 0.1);
        const auto echoAt = (size_t) (DrumSpace::echoSeconds (0.5f) * sampleRate);
        check (peak (roomLeft, afterHit, afterHit * 3) > 0.005f && peak (roomRight, afterHit, afterHit * 3) > 0.005f && roomLeft != roomRight
                   && lengthOf (plateLeft) > lengthOf (roomLeft) && lengthOf (roomLeft) < (int) (sampleRate * 5.0),
               "Space: la stanza ha la sua coda in stereo, la piastra è più lunga, poi tutto tace");
        check (peak (echoLeft, echoAt - 50, echoAt + 200) > 0.2f && peak (echoRight, echoAt * 2 - 50, echoAt * 2 + 200) > 0.08f
                   && peak (echoLeft, echoAt + 400, echoAt * 2 - 100) < 0.05f,
               "Space Echo: l'eco torna a sinistra, poi rimbalza a destra");
    }

    std::cout << "Sol Drum ENGINE: Render to WAV e la libreria\n";
    {
        const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory)
                                .getChildFile ("SolDawTestRender" + juce::String (juce::Random::getSystemRandom().nextInt()));
        folder.createDirectory();

        auto readWav = [] (const juce::File& file, int& bits, double& rate)
        {
            juce::AudioFormatManager formats;
            formats.registerBasicFormats();
            std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
            juce::AudioBuffer<float> audio;

            if (reader != nullptr)
            {
                bits = (int) reader->bitsPerSample;
                rate = reader->sampleRate;
                audio.setSize ((int) reader->numChannels, (int) reader->lengthInSamples);
                reader->read (&audio, 0, (int) reader->lengthInSamples, 0, true, true);
            }

            return audio;
        };

        // Un rullante con la piastra: il file ha tutta la coda, in stereo, e il Level del pad non conta
        auto drum = std::make_unique<SolDrumProcessor>();
        drum->prepareToPlay (sampleRate, blockSize);
        DrumSounds::Custom snare = DrumSounds::customFrom (*DrumSounds::find ("909 Snare"));
        snare.name = "Test snare";
        snare.recipe.space = DrumSounds::Recipe::Space::plate;
        snare.recipe.spaceSize = 0.4f;
        snare.recipe.spaceMix = 0.5f;
        snare.recipe.width = 0.6f;
        drum->setPadCustom (2, snare, true);
        setParameter (*drum, DrumKit::parameterId (2, "level"), -12.0f);
        setParameter (*drum, DrumKit::parameterId (2, "mute"), 1.0f);

        const auto rendered = DrumRender::renderPad (*drum, 2, &snare, sampleRate);
        auto dry = snare;
        dry.recipe.space = DrumSounds::Recipe::Space::off;
        const auto dryRender = DrumRender::renderPad (*drum, 2, &dry, sampleRate);
        const auto tail = rendered.getNumSamples() - 1;
        auto stereo = false;

        for (int i = 0; i < rendered.getNumSamples() && ! stereo; ++i)
            stereo = std::abs (rendered.getSample (0, i) - rendered.getSample (1, i)) > 1.0e-4f;

        check (rendered.getNumSamples() > dryRender.getNumSamples() + (int) (sampleRate * 0.3) && stereo
                   && std::abs (rendered.getSample (0, tail)) < 1.0e-4f && rendered.getMagnitude (0, rendered.getNumSamples()) > 0.3f,
               "Render: il colpo con tutta la coda dello Space, in stereo, forte anche con il pad muto e a -12 dB, e finisce nel silenzio");

        const auto file = DrumRender::renderToFile (*drum, 2, &snare, folder);
        const auto second = DrumRender::renderToFile (*drum, 2, &snare, folder);
        int bits = 0;
        double rate = 0.0;
        const auto read = readWav (file, bits, rate);
        check (file.getFileName() == "Test snare.wav" && second.getFileName() == "Test snare 2.wav" && bits == 24 && std::abs (rate - sampleRate) < 0.5
                   && read.getNumChannels() == 2 && read.getNumSamples() == rendered.getNumSamples(),
               "Render to WAV: 24 bit, stereo, il nome del suono (il secondo \"Test snare 2\", niente sovrascritto)");

        // Rimesso su un pad come campione, con le manopole del pad di prima, suona come il suono dal vivo
        auto live = std::make_unique<SolDrumProcessor>();
        live->prepareToPlay (sampleRate, blockSize);
        live->setPadCustom (0, snare, true);
        auto frozen = std::make_unique<SolDrumProcessor>();
        frozen->prepareToPlay (sampleRate, blockSize);
        frozen->loadPadSample (0, file);
        const auto liveOut = play (*live, { { DrumKit::firstNote, 0 } }, (int) sampleRate * 3);
        const auto frozenOut = play (*frozen, { { DrumKit::firstNote, 0 } }, (int) sampleRate * 3);
        auto difference = 0.0f;

        for (size_t i = 0; i < liveOut.size(); ++i)
            difference = std::max (difference, std::abs (liveOut[i] - frozenOut[i]));

        check (difference < 0.01f, "Render to this pad: il campione suona come il suono di ENGINE dal vivo (differenza "
                                       + juce::String (difference, 4) + ")");

        juce::Random random (7);
        const auto variations = DrumRender::renderVariations (*drum, 2, snare, 4, folder, random);
        auto allDifferent = variations.size() == 4;
        auto contents = [] (const juce::File& f) { juce::MemoryBlock data; f.loadFileAsData (data); return data; };

        for (int a = 0; a < variations.size(); ++a)
            for (int b = a + 1; b < variations.size(); ++b)
                allDifferent = allDifferent && contents (variations[a]).getSize() > 0 && contents (variations[a]) != contents (variations[b]);

        check (allDifferent && variations[0].getFileName() == "Test snare 1.wav" && variations[3].getFileName() == "Test snare 4.wav",
               "Render 4 variations: quattro file, tutti un po' diversi");

        auto kitDrum = std::make_unique<SolDrumProcessor>();
        kitDrum->prepareToPlay (sampleRate, blockSize);
        const auto kit = DrumRender::renderKit (*kitDrum, folder);
        check (kit.size() == DrumKit::numPads && kit[0].getParentDirectory().getFileName() == "808 Classic" && kit[0].getFileName() == "01 Kick.wav"
                   && kit[15].getFileName() == "16 Claves.wav",
               "Render the whole kit: un WAV per pad nella cartella del kit (\"01 Kick.wav\"...)");

        // La libreria: stellina, nuovo nome, copia; i suoni trascinati si riconoscono
        juce::File mine = folder.getChildFile ("Neon kick.soldrumsound");
        DrumSounds::Custom kick;
        kick.name = "Neon kick";
        kick.family = "Kick";
        DrumSounds::toXml (kick)->writeTo (mine);
        DrumSounds::setFavourite (mine, true);
        const auto favourite = DrumSounds::isFavourite (mine);
        const auto renamed = DrumSounds::renameMySound (mine, "Big kick");
        const auto reread = DrumSounds::readMySound (mine);
        const auto copy = DrumSounds::duplicateMySound (mine);
        const auto copied = DrumSounds::readMySound (copy);
        check (favourite && renamed && mine.getFileName() == "Big kick.soldrumsound" && ! folder.getChildFile ("Neon kick.soldrumsound").exists()
                   && reread.has_value() && reread->name == "Big kick" && reread->shortName == "BIG" && DrumSounds::isFavourite (mine)
                   && copy.getFileName() == "Big kick copy.soldrumsound" && copied.has_value() && copied->name == "Big kick copy"
                   && ! DrumSounds::isFavourite (copy) && ! DrumSounds::deleteMySound (folder.getChildFile ("missing.soldrumsound")),
               "LIBRARY: la stellina resta nel file, Rename cambia nome e file, Duplicate fa \"Big kick copy\"");

        const auto fromMine = DrumSounds::fromDragDescription (DrumSounds::dragDescription (mine));
        const auto fromFactory = DrumSounds::fromDragDescription (DrumSounds::dragDescription (*DrumSounds::find ("707 Clap")));
        check (fromMine.has_value() && fromMine->name == "Big kick" && fromFactory.has_value() && fromFactory->name == "707 Clap"
                   && ! DrumSounds::fromDragDescription (LibraryPanel::Drag::describe (LibraryPanel::Drag::Kind::audio, file)).has_value(),
               "un suono trascinato dal cassetto LIBRARY (tuo o di Sol Drum) si riconosce; un campione no");

        folder.deleteRecursively();
    }
}
