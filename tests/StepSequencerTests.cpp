// Test di Sol Sequencer: i quadratini diventano note al battito giusto (anche con pattern di lunghezza strana, con lo
// swing e tagliando il tempo in pezzi qualunque); Chance decide sempre allo stesso modo con lo stesso seme; le righe
// spente e sole; cambiare scala porta la melodia nella scala nuova; riempire, girare, svuotare una riga; Annulla e
// Ripeti; il brano ricorda tutto (e un sequencer mai toccato non si scrive); la copia della traccia lo copia; nel
// motore suona lo strumento della traccia solo quando è acceso, e a Stop si spegne.

#include "../src/AudioEngine.h"
#include "../src/ProjectFile.h"
#include "../src/SolBridge.h"
#include "../src/StepSequencer.h"
#include "TestCheck.h"

namespace
{
    using namespace Steps;

    bool near (double a, double b) { return std::abs (a - b) < 1.0e-6; }

    State withHits (std::initializer_list<std::pair<int, int>> stepsAndPitches, int steps = 16)
    {
        State state;
        state.on = true;
        state.current().steps = steps;

        for (auto [step, pitch] : stepsAndPitches)
        {
            Hit hit;
            hit.step = step;
            hit.pitch = pitch;
            state.current().set (hit);
        }

        return state;
    }

    NoteList notesBetween (const State& state, double from, double to)
    {
        NoteList notes;
        collect (state, from, to, notes, 10000);
        return notes;
    }

    float loudestOf (AudioEngine& engine, int numSamples)
    {
        juce::AudioBuffer<float> buffer (2, 512);
        auto loudest = 0.0f;

        for (int done = 0; done < numSamples; done += 512)
        {
            buffer.clear();
            engine.getNextAudioBlock (juce::AudioSourceChannelInfo (&buffer, 0, 512));
            loudest = std::max (loudest, buffer.getMagnitude (0, 512));
        }

        return loudest;
    }

    int noteOnsIn (const juce::MidiBuffer& buffer)
    {
        auto count = 0;

        for (const auto metadata : buffer)
            if (metadata.getMessage().isNoteOn())
                ++count;

        return count;
    }
}

void runStepSequencerTests()
{
    std::cout << "\nSol Sequencer\n";

    {
        Pattern pattern;
        pattern.set ({ 4, 60, 100, 0.5f, 1.0f });
        pattern.set ({ 0, 64, 100, 0.5f, 1.0f });
        pattern.set ({ 4, 48, 100, 0.5f, 1.0f });
        pattern.set ({ 4, 60, 80, 0.5f, 1.0f }); // lo stesso quadratino: si sostituisce

        check (pattern.hits.size() == 3, "un quadratino si accende una volta sola");
        check (pattern.hits[0].step == 0 && pattern.hits[1].pitch == 48 && pattern.hits[2].pitch == 60,
               "i quadratini restano in ordine di step e di nota");
        check (pattern.find (4, 60) != nullptr && pattern.find (4, 60)->velocity == 80, "si ritrova il quadratino con il valore nuovo");

        pattern.remove (4, 60);
        check (pattern.find (4, 60) == nullptr && pattern.hits.size() == 2, "spento, sparisce");
    }

    {
        const auto state = withHits ({ { 0, 36 }, { 4, 36 }, { 8, 36 }, { 12, 36 } });
        const auto notes = notesBetween (state, 0.0, 4.0);

        check (notes.size() == 4, "quattro in cassa: quattro note in una battuta");
        check (notes.size() == 4 && near (notes[0].start, 0.0) && near (notes[1].start, 1.0) && near (notes[3].start, 3.0),
               "ogni 4 step da 1/16: una nota per battito");
        check (! notes.empty() && near (notes[0].length, 0.75 * 0.25), "la nota dura il Gate (75% dello step)");
        check (notesBetween (state, 4.0, 8.0).size() == 4, "il pattern ricomincia alla battuta dopo");

        auto off = state;
        off.on = false;
        check (notesBetween (off, 0.0, 8.0).empty(), "spento, non suona");
        check (notesBetween (state, -8.0, 0.0).empty(), "nel conteggio prima dell'inizio non suona");
    }

    {
        // Un pattern di 3 step da 1/16 gira contro la battuta
        const auto notes = notesBetween (withHits ({ { 0, 60 } }, 3), 0.0, 4.0);
        check (notes.size() == 6 && near (notes[1].start, 0.75) && near (notes[2].start, 1.5), "pattern di 3 step: una nota ogni 3 sedicesimi");

        auto eighths = withHits ({ { 1, 60 } });
        eighths.rate = Rate::eighth;
        check (near (notesBetween (eighths, 0.0, 8.0)[0].start, 0.5), "Rate 1/8: il secondo step è sul mezzo battito");
    }

    {
        auto state = withHits ({ { 0, 60 }, { 1, 62 }, { 2, 64 }, { 3, 65 } });
        state.swing = 0.75f;
        const auto notes = notesBetween (state, 0.0, 1.0);

        check (notes.size() == 4 && near (notes[0].start, 0.0) && near (notes[1].start, 0.375) && near (notes[2].start, 0.5),
               "Swing: gli step pari arrivano in ritardo, gli altri restano al loro posto");

        // Il tempo tagliato in pezzi qualunque dà le stesse note
        NoteList pieces;

        for (double from = 0.0; from < 8.0; from += 0.37)
            collect (state, from, std::min (8.0, from + 0.37), pieces, 10000);

        check (pieces.size() == notesBetween (state, 0.0, 8.0).size(), "tagliando il tempo a pezzi non si perde e non si raddoppia nessuna nota");

        auto triplet = state;
        triplet.rate = Rate::sixteenthTriplet;
        check (near (notesBetween (triplet, 0.0, 1.0)[1].start, 1.0 / 6.0), "con le terzine lo swing non sposta niente");
    }

    {
        auto state = withHits ({ { 0, 60 } }, 1);
        state.current().hits[0].chance = 0.5f;
        state.seed = 1234;

        const auto first = notesBetween (state, 0.0, 400.0);
        const auto again = notesBetween (state, 0.0, 400.0);
        const auto ratio = (double) first.size() / 1600.0;

        check (ratio > 0.4 && ratio < 0.6, "Chance 50%: suona circa una volta su due (" + juce::String (ratio * 100.0, 1) + "%)");
        check (first.size() == again.size() && near (first[10].start, again[10].start), "con lo stesso seme suona sempre allo stesso modo");

        state.seed = 99;
        const auto other = notesBetween (state, 0.0, 400.0);
        auto same = first.size() == other.size();

        for (size_t i = 0; same && i < first.size(); ++i)
            same = near (first[i].start, other[i].start);

        check (! same, "un altro seme, un'altra scelta");
    }

    {
        auto state = withHits ({ { 0, 36 }, { 0, 38 }, { 0, 42 } });
        state.muted = { 38 };
        check (notesBetween (state, 0.0, 0.25).size() == 2, "una riga spenta non suona");

        state.soloed = { 42 };
        const auto notes = notesBetween (state, 0.0, 0.25);
        check (notes.size() == 1 && notes[0].pitch == 42, "con una riga sola suona solo quella");
        check (state.isAudible (42) && ! state.isAudible (36), "isAudible lo dice");
    }

    {
        auto state = withHits ({ { 5, 60 } });
        check (stepAt (state, 0.0) == 0 && stepAt (state, 1.3) == 5 && stepAt (state, 4.0) == 0 && stepAt (state, -1.0) == -1,
               "lo step che suona a ogni battito");
    }

    {
        // La minore → La maggiore: il Do (terzo grado) diventa Do#
        auto state = withHits ({ { 0, 48 }, { 1, 57 } });
        changeScale (state, 9, 1);
        check (state.current().find (0, 49) != nullptr && state.current().find (1, 57) != nullptr,
               "da La minore a La maggiore: Do diventa Do#, il La resta");

        // La minore → Do minore: lo stesso grado, la tonica più vicina
        auto minor = withHits ({ { 0, 48 }, { 1, 57 } });
        changeScale (minor, 0, minorScale);
        check (minor.current().find (0, 51) != nullptr && minor.current().find (1, 60) != nullptr,
               "da La minore a Do minore: la melodia sale di una terza minore");
        check (minor.root == 0 && minor.scale == minorScale, "la scala nuova è ricordata");

        const auto rows = scaleRows (9, 8, 57, 69);
        check (rows.size() == 6 && rows.front() == 69 && rows.back() == 57, "le righe: le note della scala, dalla più alta");
        check (noteName (57) == "A3" && rootName (9) == "A", "i nomi delle note");
    }

    {
        Pattern pattern;
        Hit like;
        like.velocity = 90;
        fillRow (pattern, 36, 4, like);
        check (pattern.hits.size() == 4 && pattern.find (12, 36) != nullptr && pattern.find (12, 36)->velocity == 90,
               "Fill row ogni 4: quattro quadratini come quello di esempio");

        shiftRow (pattern, 36, 1);
        check (pattern.find (1, 36) != nullptr && pattern.find (13, 36) != nullptr && pattern.find (0, 36) == nullptr, "la riga gira di uno");

        shiftRow (pattern, 36, -2);
        check (pattern.find (15, 36) != nullptr && pattern.find (11, 36) != nullptr, "e torna indietro, rientrando dall'altro lato");

        clearRow (pattern, 36);
        check (pattern.hits.empty(), "Clear row la svuota");
    }

    {
        StepSequencer sequencer;
        sequencer.edit ([] (State& s) { s.current().set ({ 0, 60, 100, 0.5f, 1.0f }); });
        sequencer.edit ([] (State& s) { s.current().set ({ 1, 62, 100, 0.5f, 1.0f }); });

        sequencer.undo();
        check (sequencer.getState().current().hits.size() == 1, "Annulla toglie l'ultimo quadratino");
        sequencer.redo();
        check (sequencer.getState().current().hits.size() == 2, "Ripeti lo rimette");

        sequencer.beginEdit();
        auto dragged = sequencer.getState();
        dragged.current().hits[0].velocity = 30;
        sequencer.setState (dragged);
        dragged.current().hits[0].velocity = 20;
        sequencer.setState (dragged);
        sequencer.undo();
        check (sequencer.getState().current().hits[0].velocity == 100, "un trascinamento si annulla tutto insieme");
    }

    {
        StepSequencer sequencer;
        auto state = withHits ({ { 0, 60 }, { 4, 62 } });
        sequencer.setState (state);

        juce::MidiBuffer buffer;
        const auto beatsPerSample = 2.0 / 48000.0; // 120 BPM
        sequencer.render (0, 24000, 0.0, 1.0, beatsPerSample, buffer);
        check (noteOnsIn (buffer) == 1, "nel thread audio: la nota del primo battito");

        buffer.clear();
        sequencer.render (0, 24000, 1.0, 2.0, beatsPerSample, buffer);
        auto onSample = -1;

        for (const auto metadata : buffer)
            if (metadata.getMessage().isNoteOn())
                onSample = metadata.samplePosition;

        check (onSample == 0, "la nota dello step 4 al campione giusto");

        buffer.clear();
        sequencer.render (0, 100, 1.0, 1.0 + 100 * beatsPerSample, beatsPerSample, buffer);
        sequencer.allNotesOff (buffer, 0);
        check (! buffer.isEmpty(), "a Stop le note accese si spengono");
    }

    {
        // Il brano lo ricorda
        auto state = withHits ({ { 0, 36 }, { 7, 42 } }, 12);
        state.current().hits[1].velocity = 64;
        state.current().hits[1].gate = 0.3f;
        state.current().hits[1].chance = 0.25f;
        state.pattern = 0;
        state.patterns[3].steps = 32;
        state.patterns[3].set ({ 31, 50, 127, 1.0f, 1.0f });
        state.rate = Rate::eighthTriplet;
        state.swing = 0.6f;
        state.root = 2;
        state.scale = 10;
        state.muted = { 36 };
        state.soloed = { 42, 50 };
        state.seed = 4000000000u;

        const auto back = fromXml (*toXml (state));
        check (back.on && back.current().steps == 12 && back.current().hits.size() == 2, "Pattern A, i suoi 12 step e i suoi quadratini");
        check (back.current().find (7, 42) != nullptr && back.current().find (7, 42)->velocity == 64
                   && std::abs (back.current().find (7, 42)->gate - 0.3f) < 0.001f && std::abs (back.current().find (7, 42)->chance - 0.25f) < 0.001f,
               "velocity, Gate e Chance del quadratino");
        check (back.patterns[3].steps == 32 && back.patterns[3].find (31, 50) != nullptr, "anche il pattern D");
        check (back.rate == Rate::eighthTriplet && std::abs (back.swing - 0.6f) < 0.001f && back.root == 2 && back.scale == 10,
               "Rate, Swing, tonica e scala");
        check (back.muted == std::vector<int> { 36 } && back.soloed == std::vector<int> { 42, 50 } && back.seed == 4000000000u,
               "le righe spente e sole, il seme");

        // Nel file del brano, attraverso il motore
        AudioEngine engine;
        engine.getTrack (0).steps.setState (state);
        auto& second = engine.addTrack();
        juce::ignoreUnused (second);

        const auto xml = ProjectFile::toXml (engine.captureProject());
        check (xml->getChildByName ("Track")->getChildByName ("Sequencer") != nullptr, "il brano scrive il sequencer della traccia");

        auto* secondTrack = xml->getChildElement (2);
        check (secondTrack != nullptr && secondTrack->getChildByName ("Sequencer") == nullptr, "un sequencer mai toccato non si scrive");

        AudioEngine loaded;
        auto project = ProjectFile::fromXml (*xml);
        check (project.has_value(), "il brano si rilegge");

        if (project.has_value())
        {
            loaded.applyProject (std::move (*project));
            check (loaded.getTrack (0).steps.getState().current().find (7, 42) != nullptr && loaded.getTrack (0).steps.getState().on,
                   "riaprendo il brano il sequencer è come prima");
        }

        const auto described = SolBridge::describe (engine, {});
        check (described.contains ("Sol Sequencer") && described.contains ("12 steps of 1/8 triplet") && described.contains ("8:F#2:64:25%"),
               "Sol legge il sequencer: pattern, step, Rate e i quadratini accesi");

        auto* copy = engine.duplicateTrack (engine.getTrack (0).midi.getId());
        check (copy != nullptr && copy->steps.getState().current().hits.size() == 2 && copy->steps.getState().seed == state.seed,
               "Duplicate copia anche il sequencer");
    }

    {
        // Nel motore: suona lo strumento della traccia solo quando è acceso
        AudioEngine engine;
        engine.prepareToPlay (512, 48000.0);
        engine.metronome.setEnabled (false);

        auto state = withHits ({ { 0, 60 }, { 4, 60 }, { 8, 60 }, { 12, 60 } });
        state.on = false;
        engine.getTrack (0).steps.setState (state);
        engine.transport.play();
        check (loudestOf (engine, 48000) < 1.0e-4f, "il sequencer spento non suona");

        state.on = true;
        engine.getTrack (0).steps.setState (state);
        engine.transport.play();
        check (loudestOf (engine, 48000) > 0.01f, "acceso, Sol Synth suona i quadratini");

        engine.transport.stop();
        loudestOf (engine, 48000);
        check (loudestOf (engine, 4800) < 1.0e-4f, "a Stop si spegne");
    }

    std::cout << "\nSol Sequencer: Repeat, Nudge, Voice, Chain\n";

    {
        auto state = withHits ({ { 4, 60 } });
        state.current().hits[0].repeats = 3;
        state.current().hits[0].gate = 0.5f;
        const auto notes = notesBetween (state, 0.0, 4.0);

        check (notes.size() == 3 && near (notes[0].start, 1.0) && near (notes[1].start, 1.0 + 0.25 / 3.0) && near (notes[2].start, 1.0 + 0.5 / 3.0),
               "Repeat 3: lo step diviso in tre colpi uguali");
        check (! notes.empty() && near (notes[0].length, 0.5 * 0.25 / 3.0), "ogni colpo dura il Gate del suo pezzo");

        state.current().hits[0].repeats = 1;
        state.current().hits[0].nudge = -0.2f;
        check (near (notesBetween (state, 0.0, 4.0)[0].start, 1.0 - 0.05), "Nudge -20%: la nota arriva un po' prima");

        state.current().hits[0].nudge = 0.5f;
        check (near (notesBetween (state, 0.0, 4.0)[0].start, 1.125), "Nudge +50%: mezzo step dopo");

        auto edge = withHits ({ { 0, 60 } });
        edge.current().hits[0].nudge = -0.3f;
        const auto atEdge = notesBetween (edge, 0.0, 4.0);
        check (atEdge.size() == 1 && near (atEdge[0].start, 4.0 - 0.075), "prima dell'inizio del brano niente; la battuta dopo arriva in anticipo");

        // Tutto insieme, con lo swing, tagliando il tempo a pezzi: le stesse note
        auto busy = withHits ({ { 0, 60 }, { 3, 62 }, { 7, 64 }, { 15, 65 } });
        busy.swing = 0.65f;
        busy.current().hits[1].repeats = 4;
        busy.current().hits[2].nudge = 0.45f;
        busy.current().hits[3].nudge = 0.5f;
        busy.current().hits[3].repeats = 2;
        NoteList pieces;

        for (double from = 0.0; from < 16.0; from += 0.11)
            collect (busy, from, std::min (16.0, from + 0.11), pieces, 10000);

        auto whole = notesBetween (busy, 0.0, 16.0);
        const auto byTime = [] (const MidiNote& a, const MidiNote& b) { return a.start < b.start || (juce::exactlyEqual (a.start, b.start) && a.pitch < b.pitch); };
        std::sort (whole.begin(), whole.end(), byTime);
        std::sort (pieces.begin(), pieces.end(), byTime);
        auto same = pieces.size() == whole.size() && pieces.size() >= 30;

        for (size_t i = 0; same && i < whole.size(); ++i)
            same = near (pieces[i].start, whole[i].start) && pieces[i].pitch == whole[i].pitch;

        check (same,
               "Repeat, Nudge e swing a pezzi: nessuna nota persa o doppia");
    }

    {
        auto state = withHits ({ { 0, 57 }, { 0, 60 }, { 0, 64 } });
        state.voice = Voice::mono;
        const auto notes = notesBetween (state, 0.0, 0.25);
        check (notes.size() == 1 && notes[0].pitch == 64, "Mono: uno per step, il più alto");

        state.muted = { 64 };
        check (notesBetween (state, 0.0, 0.25)[0].pitch == 60, "Mono: se il più alto è spento, quello sotto");
    }

    {
        // La minore: accordo sul La 3 = La Do Mi; con la settima anche il Sol; sul Re = Re Fa La
        auto state = withHits ({ { 0, 57 }, { 1, 62 } });
        state.voice = Voice::chord;
        std::array<int, 4> tones {};

        check (chordTones (state, 57, tones) == 3 && tones[0] == 57 && tones[1] == 60 && tones[2] == 64, "Triad sul La: La Do Mi");
        check (chordTones (state, 62, tones) == 3 && tones[1] == 65 && tones[2] == 69, "Triad sul Re: Re Fa La (sale d'ottava)");

        state.chord = Chord::seventh;
        check (chordTones (state, 57, tones) == 4 && tones[3] == 67, "Seventh sul La: anche il Sol");

        state.chord = Chord::fifth;
        check (chordTones (state, 57, tones) == 2 && tones[1] == 64, "Fifth: la quinta (power chord)");

        state.chord = Chord::octave;
        check (chordTones (state, 57, tones) == 2 && tones[1] == 69, "Octave: l'ottava sopra");

        state.chord = Chord::triad;
        state.scale = 8; // La minore pentatonica
        check (chordTones (state, 57, tones) == 3 && tones[1] == 60 && tones[2] == 64, "pentatonica: terza minore e quinta");

        state.scale = minorScale;
        check (notesBetween (state, 0.0, 0.5).size() == 6, "Chord: ogni quadratino suona il suo accordo");
    }

    {
        // La catena A A B: A di 4 step, B di 8
        State state;
        state.on = true;
        state.patterns[0].steps = 4;
        state.patterns[0].set ({ 0, 36, 100, 1.0f, 1.0f });
        state.patterns[1].steps = 8;
        state.patterns[1].set ({ 0, 38, 100, 1.0f, 1.0f });
        state.patterns[1].set ({ 4, 38, 100, 1.0f, 1.0f });
        state.chain = { 0, 0, 1 };

        const auto notes = notesBetween (state, 0.0, 4.0); // 16 step: A (4), A (4), B (8)
        check (notes.size() == 4 && notes[0].pitch == 36 && near (notes[1].start, 1.0) && notes[2].pitch == 38 && near (notes[2].start, 2.0)
                   && near (notes[3].start, 3.0),
               "Chain A A B: due volte A, poi B intero");
        check (notesBetween (state, 4.0, 5.0).size() == 1 && notesBetween (state, 4.0, 5.0)[0].pitch == 36, "e poi ricomincia da A");

        const auto at = positionAt (state, 2.6);
        check (at.pattern == 1 && at.step == 2, "a che punto è la catena: B, step 3");
        check (positionAt (state, 0.3).pattern == 0 && positionAt (state, -1.0).pattern == -1, "all'inizio A; prima dell'inizio niente");

        state.chain.clear();
        state.pattern = 1;
        check (positionAt (state, 2.6).pattern == 1 && positionAt (state, 2.6).step == 2, "senza catena suona quello scelto");
    }

    {
        auto state = withHits ({ { 2, 60 } });
        state.current().hits[0].repeats = 4;
        state.current().hits[0].nudge = -0.25f;
        state.voice = Voice::chord;
        state.chord = Chord::seventh;
        state.chain = { 0, 3, 3, 1 };

        const auto back = fromXml (*toXml (state));
        check (back.current().hits[0].repeats == 4 && std::abs (back.current().hits[0].nudge + 0.25f) < 0.001f, "il brano ricorda Repeat e Nudge");
        check (back.voice == Voice::chord && back.chord == Chord::seventh && back.chain == std::vector<int> { 0, 3, 3, 1 },
               "e Voice, Chord e la catena");

        // Un brano della fase 1: cinque numeri per quadratino
        juce::XmlElement old ("Sequencer");
        old.setAttribute ("on", true);
        old.createNewChildElement ("Pattern")->setAttribute ("hits", "0:36:100:0.75:1");
        old.getChildByName ("Pattern")->setAttribute ("index", 0);
        const auto first = fromXml (old);
        check (first.current().hits.size() == 1 && first.current().hits[0].repeats == 1 && juce::exactlyEqual (first.current().hits[0].nudge, 0.0f)
                   && first.voice == Voice::poly && first.chain.empty(),
               "un brano di prima si apre: Repeat 1, Nudge 0, Poly, nessuna catena");
    }

    std::cout << "\nSol Sequencer: Evolution, Pin, Generate, Variation\n";

    {
        // Un pattern di batteria con la cassa inchiodata
        auto state = withHits ({ { 0, 36 }, { 4, 36 }, { 8, 36 }, { 12, 36 }, { 2, 42 }, { 6, 42 }, { 10, 42 }, { 14, 42 }, { 4, 39 }, { 12, 39 } });

        for (auto& hit : state.current().hits)
            hit.pinned = hit.pitch == 36;

        state.evolution.on = true;
        state.evolution.rhythm = true;
        state.evolution.amount = 0.5f;
        state.evolution.identity = 0.6f;
        state.seed = 77;

        const auto evolved = evolve (state, true);
        check (evolved.generations.size() == 8, "8 generazioni");
        check (distance (evolved.generations[0][0], state.current()) == 0, "la generazione 0 è l'originale");

        auto changed = 0;
        auto pinsKept = true, inBudget = true, pitchesKept = true;

        for (size_t g = 1; g < evolved.generations.size(); ++g)
        {
            const auto& pattern = evolved.generations[g][0];
            changed += distance (pattern, state.current()) > 0 ? 1 : 0;
            inBudget = inBudget && distance (pattern, state.current()) <= 4;

            for (int step : { 0, 4, 8, 12 })
            {
                const auto* kick = pattern.find (step, 36);
                pinsKept = pinsKept && kick != nullptr && kick->velocity == 100 && kick->repeats == 1;
            }

            for (const auto& hit : pattern.hits)
                pitchesKept = pitchesKept && (hit.pitch == 36 || hit.pitch == 39 || hit.pitch == 42);
        }

        check (changed >= 5, "le generazioni cambiano (" + juce::String (changed) + " su 7)");
        check (pinsKept, "i quadratini con il chiodo non cambiano mai");
        check (inBudget, "Identity: mai troppo lontano dall'originale (al massimo 4 differenze su 10)");
        check (pitchesKept, "nella batteria le note non cambiano (sarebbero altri pad)");

        const auto again = evolve (state, true);
        auto same = true;

        for (size_t g = 0; g < evolved.generations.size(); ++g)
            same = same && distance (evolved.generations[g][0], again.generations[g][0]) == 0;

        check (same, "lo stesso brano evolve sempre allo stesso modo");

        auto faithful = state;
        faithful.evolution.identity = 1.0f;
        const auto close = evolve (faithful, true);
        auto closeEnough = true;

        for (size_t g = 1; g < close.generations.size(); ++g)
            closeEnough = closeEnough && distance (close.generations[g][0], state.current()) <= 1;

        check (closeEnough, "Identity al massimo: al più una differenza");

        // Quando suona: ogni 4 battute la generazione dopo, e dopo 8 torna a casa
        check (generationAt (state, 0.0) == 0 && generationAt (state, 15.9) == 0 && generationAt (state, 16.0) == 1 && generationAt (state, 4 * 4 * 8) == 0,
               "ogni 4 battute una generazione; dopo 8 torna all'originale");

        NoteList heard;
        collect (state, 16.0, 20.0, heard, 1000, &evolved);
        NoteList expected;
        auto generationOne = state;
        generationOne.current() = evolved.generations[1][0];
        generationOne.evolution.on = false;
        collect (generationOne, 16.0, 20.0, expected, 1000);
        check (heard.size() == expected.size(), "alla battuta 5 suona la generazione 1");

        auto off = state;
        off.evolution.on = false;
        check (evolve (off, true).generations.empty(), "Evolution spenta: niente generazioni");
    }

    {
        // Nelle note: un gradino della scala, sempre nella scala
        auto state = withHits ({ { 0, 57 }, { 2, 60 }, { 4, 64 }, { 6, 62 }, { 8, 57 }, { 10, 60 }, { 12, 67 }, { 14, 64 } });
        state.evolution.on = true;
        state.evolution.velocity = false;
        state.evolution.repeats = false;
        state.evolution.amount = 0.6f;
        state.evolution.identity = 0.4f;

        const auto evolved = evolve (state, false);
        auto moved = false, inScale = true;
        const auto rows = scaleRows (state.root, state.scale, 0, 127);

        for (size_t g = 1; g < evolved.generations.size(); ++g)
            for (const auto& hit : evolved.generations[g][0].hits)
            {
                inScale = inScale && std::find (rows.begin(), rows.end(), hit.pitch) != rows.end();
                moved = moved || state.current().find (hit.step, hit.pitch) == nullptr;
            }

        check (moved, "Evolution Notes: le note si spostano");
        check (inScale, "sempre nella scala");
    }

    {
        // Generate: i pad si riconoscono dal nome
        std::array<juce::String, 16> pads;
        const std::array<const char*, 16> names { "Kick", "Rimshot", "Snare", "Clap", "Empty", "Low tom", "Closed HH", "Empty", "Empty", "Mid tom",
                                                  "Open HH", "Empty", "Empty", "High tom", "Crash", "Ride" };

        for (size_t i = 0; i < pads.size(); ++i)
            pads[i] = names[i];

        const auto techno = generateDrums (DrumStyle::techno, pads, 36, 16, 1);
        check (techno.find (0, 36) && techno.find (4, 36) && techno.find (8, 36) && techno.find (12, 36), "Techno: cassa dritta");
        check (techno.find (4, 39) && techno.find (12, 39) && techno.find (2, 46) && techno.find (0, 42) && techno.find (6, 42) == nullptr, "Techno: clap sul 2 e 4, charleston aperto in levare");

        const auto synthwave = generateDrums (DrumStyle::synthwave, pads, 36, 16, 1);
        check (synthwave.find (4, 38) && synthwave.find (12, 38) && synthwave.find (4, 38)->velocity >= 120, "Synthwave: il rullante grosso sul 2 e 4");

        const auto trap = generateDrums (DrumStyle::trap, pads, 36, 16, 3);
        check (trap.find (8, 39) != nullptr && trap.find (4, 39) == nullptr, "Trap: il clap a metà battuta (half-time)");

        auto twoBars = generateDrums (DrumStyle::house, pads, 36, 32, 5);
        check (twoBars.steps == 32 && twoBars.find (16, 36) && twoBars.find (28, 36), "32 step: due battute");

        // Le linee: sempre nella scala, il basso synthwave a ottavi
        State state;
        const auto rows = scaleRows (state.root, state.scale, 0, 127);
        auto allInScale = true;

        for (int line = 0; line < numLines; ++line)
            for (const auto& hit : generateLine ((Line) line, state, 16, 9).hits)
                allInScale = allInScale && std::find (rows.begin(), rows.end(), hit.pitch) != rows.end();

        check (allInScale, "Generate nelle note: tutte nella scala");

        const auto bass = generateLine (Line::synthwaveBass, state, 64, 1);
        check (bass.hits.size() == 32 && bass.find (0, 33) && bass.find (2, 45) && bass.find (16, 41), "Synthwave bass: ottavi a ottave, La Fa Do Sol");

        const auto arp = generateLine (Line::tranceArp, state, 16, 1);
        check (arp.hits.size() == 16 && arp.find (0, 57) && arp.find (1, 60) && arp.find (2, 64), "Trance arpeggio: sedicesimi sull'accordo");

        const auto acid = generateLine (Line::acid, state, 16, 4);
        auto low = true;

        for (const auto& hit : acid.hits)
            low = low && hit.pitch < 60;

        check (! acid.hits.empty() && low, "Acid bassline: in basso");

        // Le 10 versioni: ognuna diversa dal Classic, mai vuota, le note sempre nella scala; dal menu sempre uguali
        auto drumVersionsOk = true, lineVersionsOk = true, versionsInScale = true;
        juce::String sameLines;

        for (int style = 0; style < numDrumStyles; ++style)
        {
            const auto classic = generateDrums ((DrumStyle) style, 0, pads, 36, 32, presetSeed (style, 0));

            for (int f = 1; f < numFlavours; ++f)
            {
                const auto version = generateDrums ((DrumStyle) style, f, pads, 36, 32, presetSeed (style, f));
                const auto again = generateDrums ((DrumStyle) style, f, pads, 36, 32, presetSeed (style, f));
                drumVersionsOk = drumVersionsOk && ! version.hits.empty() && distance (version, again) == 0
                                 && (f == 4 || distance (version, generateDrums ((DrumStyle) style, pads, 36, 32, presetSeed (style, f))) > 0);
            }

            drumVersionsOk = drumVersionsOk && ! classic.hits.empty();
        }

        for (int line = 0; line < numLines; ++line)
        {
            for (int f = 1; f < numFlavours; ++f)
            {
                const auto base = generateLine ((Line) line, state, 32, presetSeed (100 + line, f));
                const auto version = generateLine ((Line) line, f, state, 32, presetSeed (100 + line, f));
                const auto changed = distance (version, base) > 0
                                     || ! std::equal (version.hits.begin(), version.hits.end(), base.hits.begin(), base.hits.end(),
                                                      [] (const Hit& a, const Hit& b) { return a.gate == b.gate && a.pitch == b.pitch; });
                const auto ok = ! version.hits.empty() && (changed || f == 2 || f == 6 || f == 7 || f == 8);
                lineVersionsOk = lineVersionsOk && ok;

                if (! ok)
                    sameLines << lineName ((Line) line) << " " << lineFlavourName (f) << "; ";

                for (const auto& hit : version.hits)
                    versionsInScale = versionsInScale && std::find (rows.begin(), rows.end(), hit.pitch) != rows.end();
            }
        }

        check (drumVersionsOk, "Generate: le 10 versioni di ogni stile di batteria, diverse e sempre uguali dal menu");
        check (lineVersionsOk, "Generate: le 10 versioni di ogni linea, mai vuote " + sameLines);
        check (versionsInScale, "Generate: le versioni delle linee restano nella scala");

        const auto halfTime = generateDrums (DrumStyle::techno, 3, pads, 36, 16, 1);
        check (halfTime.find (8, 38) && halfTime.find (4, 39) == nullptr && halfTime.find (12, 39) == nullptr, "Half-time: il rullante sul 3");

        // Tanti stili: ognuno in una famiglia sola, e ognuno fa un pattern (sempre uguale con lo stesso seed)
        std::vector<int> styleSeen ((size_t) numDrumStyles, 0), lineSeen ((size_t) numLines, 0);

        for (int family = 0; family < numFamilies; ++family)
        {
            for (const auto style : drumStylesIn (family)) ++styleSeen[(size_t) style];
            for (const auto line : linesIn (family)) ++lineSeen[(size_t) line];
        }

        check (std::all_of (styleSeen.begin(), styleSeen.end(), [] (int n) { return n == 1; })
                   && std::all_of (lineSeen.begin(), lineSeen.end(), [] (int n) { return n == 1; }) && numDrumStyles == 28 && numLines == 23,
               "Generate: 28 stili di batteria e 23 linee, ognuno in una delle 6 famiglie");

        auto everyStyleWorks = true;

        for (int style = 0; style < numDrumStyles; ++style)
            for (const auto length : { 16, 32 })
                for (const juce::uint32 seed : { 1u, 2u, 77u })
                {
                    const auto made = generateDrums ((DrumStyle) style, pads, 36, length, seed);
                    const auto again = generateDrums ((DrumStyle) style, pads, 36, length, seed);
                    auto inside = made.hits.size() >= 4 && distance (made, again) == 0;

                    for (const auto& hit : made.hits)
                        inside = inside && hit.step >= 0 && hit.step < length && hit.pitch >= 36 && hit.pitch < 52 && hit.velocity >= 1
                                 && hit.velocity <= 127 && hit.repeats >= 1 && hit.repeats <= 8 && std::abs (hit.nudge) <= 0.5f;

                    if (! inside)
                        std::cout << "    " << styleName ((DrumStyle) style) << " non va (" << length << " step, seed " << (int) seed << ")\n";

                    everyStyleWorks = everyStyleWorks && inside;
                }

        check (everyStyleWorks, "ogni stile fa un pattern giusto, dentro gli step e i pad, uguale con lo stesso seed");

        auto everyLineWorks = true;

        for (int line = 0; line < numLines; ++line)
            for (const juce::uint32 seed : { 1u, 2u, 77u })
            {
                const auto made = generateLine ((Line) line, state, 32, seed);
                auto inside = made.hits.size() >= 2;

                for (const auto& hit : made.hits)
                    inside = inside && hit.step < 32 && std::find (rows.begin(), rows.end(), hit.pitch) != rows.end() && hit.gate > 0.0f && hit.gate <= 1.0f;

                if (! inside)
                    std::cout << "    " << lineName ((Line) line) << " non va (seed " << (int) seed << ")\n";

                everyLineWorks = everyLineWorks && inside;
            }

        check (everyLineWorks, "ogni linea fa note nella scala, dentro gli step");

        const auto outrun = generateDrums (DrumStyle::outrun, pads, 36, 16, 1);
        check (outrun.find (0, 36) && outrun.find (12, 36) && outrun.find (4, 38)->velocity == 127 && outrun.find (1, 42) != nullptr,
               "Outrun: cassa dritta, rullante grosso, charleston a sedicesimi");

        const auto psy = generateDrums (DrumStyle::psytrance, pads, 36, 16, 1);
        check (psy.find (0, 36) && psy.find (0, 42) == nullptr && psy.find (2, 46) && psy.find (1, 42), "Psytrance: niente charleston sulla cassa, aperti in levare");

        const auto garage = generateDrums (DrumStyle::ukGarage, pads, 36, 16, 1);
        check (garage.find (1, 42) && garage.find (1, 42)->nudge > 0.1f && garage.find (4, 36) == nullptr, "UK garage: charleston in levare in ritardo, cassa spezzata");

        const auto dnb = generateDrums (DrumStyle::liquidDnb, pads, 36, 16, 1);
        check (dnb.find (0, 36) && dnb.find (10, 36) && dnb.find (4, 38) && dnb.find (12, 38), "Liquid drum and bass: cassa 1 e 3 e mezzo, rullante sul 2 e 4");

        const auto countAt = [] (const Pattern& p, int step) { return std::count_if (p.hits.begin(), p.hits.end(), [step] (const Hit& h) { return h.step == step; }); };
        const auto chords = generateLine (Line::synthwaveChords, state, 16, 1);
        check (countAt (chords, 0) == 3 && countAt (chords, 2) == 3 && countAt (chords, 1) == 0, "Synthwave chords: accordi di 3 note a ottavi");

        const auto deep = generateLine (Line::deepHouseChords, state, 16, 1);
        auto richest = 0;
        for (int st = 0; st < 16; ++st) richest = std::max (richest, (int) countAt (deep, st));
        check (richest >= 4, "Deep house chords: accordi di settima o di nona");

        const auto rolling = generateLine (Line::rollingBass, state, 16, 1);
        check (rolling.find (0, 33) == nullptr && countAt (rolling, 1) == 1 && countAt (rolling, 4) == 0, "Rolling bass: i sedicesimi fra una cassa e l'altra");
    }

    {
        // Variation
        auto state = withHits ({ { 0, 36 }, { 4, 36 }, { 8, 36 }, { 12, 36 }, { 4, 38 }, { 12, 38 }, { 2, 42 }, { 6, 42 }, { 10, 42 }, { 14, 42 } });
        state.current().hits[0].pinned = true;

        const auto light = vary (state.current(), Variation::light, state, true, 5);
        const auto strong = vary (state.current(), Variation::strong, state, true, 5);
        check (distance (light, state.current()) >= 1 && distance (light, state.current()) <= 3, "Light: poche differenze");
        check (distance (strong, state.current()) > distance (light, state.current()), "Strong: di più");
        check (strong.find (0, 36) != nullptr, "il chiodo resta anche qui");

        const auto fill = vary (state.current(), Variation::fill, state, true, 5);
        auto onlyEnd = true;

        for (const auto& hit : fill.hits)
            if (hit.step < 12)
                onlyEnd = onlyEnd && state.current().find (hit.step, hit.pitch) != nullptr;

        check (onlyEnd && fill.find (15, 38) != nullptr && fill.find (15, 38)->repeats == 4, "Fill: la rullata negli ultimi 4 step, che cresce");
    }

    {
        auto state = withHits ({ { 0, 36 } });
        state.current().hits[0].pinned = true;
        state.evolution.on = true;
        state.evolution.everyBars = 8;
        state.evolution.rhythm = true;
        state.evolution.notes = false;
        state.evolution.amount = 0.4f;
        state.evolution.identity = 0.9f;
        state.evolution.generations = 16;

        const auto back = fromXml (*toXml (state));
        check (back.current().hits[0].pinned, "il brano ricorda il chiodo");
        check (back.evolution == state.evolution, "e tutto Evolution");

        // Il sequencer della traccia: con Sol Drum le note non evolvono
        StepSequencer sequencer;
        sequencer.setState (state);
        check (sequencer.getEvolved().generations.size() == 16, "il sequencer calcola le generazioni");

        AudioEngine engine;
        engine.setInstrument (engine.getTrack (0).midi.getId(), AudioEngine::InstrumentKind::drum);
        check (engine.getTrack (0).steps.isDrumKit(), "la traccia con Sol Drum lo dice al sequencer");
    }

    {
        // Il tempo preciso: sedicesimi a 120 BPM, 48 kHz, blocchi di 512 campioni: ogni nota esattamente ogni 6000 campioni
        StepSequencer sequencer;
        auto state = withHits ({});

        for (int step = 0; step < 16; ++step)
            state.current().set ({ step, 42, 100, 1.0f, 1.0f });

        state.current().set ({ 0, 36, 100, 1.0f, 1.0f });
        sequencer.setState (state);

        const auto beatsPerSample = 2.0 / 48000.0;
        std::vector<juce::int64> hats;

        for (juce::int64 done = 0; done < 48000 * 8; done += 512)
        {
            juce::MidiBuffer buffer;
            sequencer.render (0, 512, (double) done * beatsPerSample, (double) (done + 512) * beatsPerSample, beatsPerSample, buffer);

            for (const auto metadata : buffer)
                if (metadata.getMessage().isNoteOn() && metadata.getMessage().getNoteNumber() == 42)
                    hats.push_back (done + metadata.samplePosition);
        }

        auto worst = (juce::int64) 0;

        for (size_t i = 0; i < hats.size(); ++i)
            worst = std::max (worst, std::abs (hats[i] - (juce::int64) i * 6000));

        check (hats.size() >= 60 && worst <= 1, "il tempo: " + juce::String ((int) hats.size()) + " charleston, scarto massimo " + juce::String (worst) + " campioni");
    }

    std::cout << "\nSol Sequencer: Print e Also plays\n";

    {
        auto state = withHits ({ { 0, 36 } });
        check (near (cycleBeats (state), 4.0), "un giro: 16 sedicesimi = una battuta");

        state.current().steps = 3;
        check (near (cycleBeats (state), 12.0), "3 step: il giro completo a battute intere è di 3 battute");

        state.current().steps = 16;
        state.evolution.on = true;
        check (near (cycleBeats (state), 4.0 * 4 * 8), "con Evolution: tutte le 8 generazioni (32 battute)");

        state.evolution.on = false;
        state.patterns[1].steps = 32;
        state.chain = { 0, 0, 1 };
        check (near (cycleBeats (state), 16.0), "la catena A A B (16+16+32 step): 4 battute");

        state.chain.clear();
        state.current().steps = 7;
        state.rate = Rate::thirtySecond;
        check (cycleBeats (state) <= 1024.0 && near (std::fmod (cycleBeats (state), 4.0), 0.0), "sempre a battute intere, mai più di 256");
    }

    {
        auto state = withHits ({ { 0, 36 }, { 4, 38 }, { 15, 42 } });
        state.on = false; // si stampa anche da spento
        state.current().hits[2].gate = 1.0f;
        state.muted = { 38 };

        const auto clip = printClip (state, {}, 4.0, 8.0);
        check (near (clip.start, 4.0) && near (clip.length, 8.0) && near (clip.loopLength, 8.0), "la clip va dove suonerebbe, lunga quanto scelto");
        check (clip.notes.size() == 4 && near (clip.notes[0].start, 0.0) && clip.notes[0].pitch == 36, "le note dentro la clip, dal suo inizio");

        auto mutedOut = true;

        for (const auto& note : clip.notes)
            mutedOut = mutedOut && note.pitch != 38;

        check (mutedOut, "le righe spente non si stampano");

        auto inside = true;

        for (const auto& note : clip.notes)
            inside = inside && note.end() <= clip.length + 1.0e-9;

        check (inside, "nessuna nota esce dalla clip");

        auto evolving = withHits ({ { 0, 60 }, { 2, 62 }, { 4, 64 }, { 6, 65 }, { 8, 67 }, { 10, 69 }, { 12, 71 }, { 14, 72 } });
        evolving.evolution.on = true;
        evolving.evolution.everyBars = 1;
        evolving.evolution.amount = 0.6f;
        evolving.evolution.identity = 0.3f;
        evolving.evolution.velocity = false;
        evolving.evolution.repeats = false;
        const auto evolved = evolve (evolving, false);
        const auto printed = printClip (evolving, evolved, 0.0, 32.0);

        NoteList heard;
        collect (evolving, 0.0, 32.0, heard, 100000, &evolved);
        auto same = printed.notes.size() == heard.size();

        for (size_t i = 0; same && i < heard.size(); ++i)
            same = heard[i].pitch == printed.notes[i].pitch && near (heard[i].start, printed.notes[i].start);

        check (same && printed.notes.size() >= 60, "la stampa è esattamente quello che si sente, Evolution compresa");
    }

    {
        // Also plays: le note del sequencer della traccia 1 suonano anche sulla traccia 2
        StepSequencer sequencer;
        auto state = withHits ({ { 0, 60 }, { 8, 64 } });
        state.alsoPlays = { 7 };
        sequencer.setState (state);

        juce::MidiBuffer own, other, third;
        const StepSequencer::FindBuffer find = [&] (int id) -> juce::MidiBuffer* { return id == 7 ? &other : id == 9 ? &third : nullptr; };
        const auto beatsPerSample = 2.0 / 48000.0;
        sequencer.render (0, 2400, 0.0, 0.1, beatsPerSample, own, find);
        check (noteOnsIn (own) == 1 && noteOnsIn (other) == 1, "la nota suona sulla sua traccia e sull'altra");

        // Cambiando traccia mentre una nota suona, quella di prima si spegne
        state.alsoPlays = { 9 };
        sequencer.setState (state);
        other.clear();
        sequencer.render (0, 10, 0.1, 0.1 + 10 * beatsPerSample, beatsPerSample, own, find);
        auto offs = 0;

        for (const auto metadata : other)
            offs += metadata.getMessage().isNoteOff() ? 1 : 0;

        check (offs == 1, "cambiando traccia, la nota della traccia di prima si spegne (niente note appese)");

        other.clear();
        third.clear();
        sequencer.render (0, 2400, 2.0, 2.1, beatsPerSample, own, find);
        check (noteOnsIn (third) == 1 && noteOnsIn (other) == 0, "ora suona sull'altra");

        third.clear();
        sequencer.allNotesOff (own, 0, find);
        check (! third.isEmpty(), "a Stop si spengono anche lì");
    }

    {
        // Nel motore: la traccia 2 non ha niente, ma suona le note della traccia 1
        AudioEngine engine;
        engine.prepareToPlay (512, 48000.0);
        engine.metronome.setEnabled (false);
        auto& first = engine.getTrack (0);
        auto& second = engine.addTrack();
        auto state = withHits ({ { 0, 60 }, { 4, 60 }, { 8, 60 }, { 12, 60 } });
        state.alsoPlays = { second.midi.getId() };
        first.steps.setState (state);
        first.channel.setMuted (true); // si sente solo la seconda
        engine.transport.play();
        check (loudestOf (engine, 48000) > 0.01f, "Also plays: la seconda traccia suona le note della prima");

        // Il brano lo ricorda con la posizione della traccia
        const auto xml = ProjectFile::toXml (engine.captureProject());
        auto project = ProjectFile::fromXml (*xml);
        AudioEngine loaded;
        loaded.applyProject (std::move (*project));
        check (loaded.getTrack (0).steps.getState().alsoPlays == std::vector<int> { loaded.getTrack (1).midi.getId() },
               "riaprendo il brano, Also plays ritrova la traccia giusta");
    }
}
