// Test dei clip: quali note si sentono, clip nuovi, note registrate messe nei clip.

#include "../src/ClipEditing.h"
#include "TestCheck.h"

namespace
{
    bool near (double a, double b) { return std::abs (a - b) < 1.0e-9; }

    // Un clip col suo giro; loopLength 0 = il giro è lungo quanto il clip
    Clip makeClip (double start, double length, double offset, NoteList notes, double loopLength = 0.0)
    {
        Clip clip;
        clip.id = newClipId();
        clip.start = start;
        clip.length = length;
        clip.loopLength = loopLength > 0.0 ? loopLength : length;
        clip.offset = offset;
        clip.notes = std::move (notes);
        return clip;
    }

    int countPitch (const NoteList& notes, int pitch)
    {
        return (int) std::count_if (notes.begin(), notes.end(), [pitch] (const MidiNote& n) { return n.pitch == pitch; });
    }
}

void runClipTests()
{
    std::cout << "Clip: il giro che si ripete\n";
    {
        // Giro di una battuta (4 battiti) in un clip lungo 4 battute, dal battito 8
        const auto clip = makeClip (8.0, 16.0, 0.0, { { 60, 0.0, 1.0, 100 },    // primo battito del giro
                                                      { 62, 3.5, 2.0, 100 },    // finisce oltre il giro
                                                      { 64, 5.0, 1.0, 100 } },  // fuori dal giro: nascosta
                                    4.0);
        const auto notes = MidiTrack::notesOnTimeline ({ clip });

        check (countPitch (notes, 60) == 4 && countPitch (notes, 64) == 0,
               "un giro di 1 battuta in un clip di 4 battute suona 4 volte; le note fuori dal giro no");

        auto onBeats = true;

        for (const auto& note : notes)
            if (note.pitch == 60)
                onBeats = onBeats && std::abs (std::fmod (note.start - 8.0, 4.0)) < 1.0e-9;

        check (onBeats, "ogni ripetizione parte esattamente all'inizio del suo giro");

        const auto* longNote = notes.empty() ? nullptr : &notes[0];

        for (const auto& note : notes)
            if (note.pitch == 62)
                longNote = &note;

        check (longNote != nullptr && longNote->pitch == 62 && near (longNote->length, 0.5),
               "una nota piu' lunga del giro si ferma alla fine del giro");

        // Accorciato da sinistra di 1 battito: il giro parte dal suo secondo battito
        const auto trimmed = ClipEditing::withStart (clip, 9.0);
        check (near (trimmed.offset, 1.0) && near (trimmed.length, 15.0) && near (trimmed.toClipTime (12.0), 0.0),
               "accorciando da sinistra le note restano dove sono sulla timeline");
        check (countPitch (MidiTrack::notesOnTimeline ({ trimmed }), 60) == 3, "e la prima ripetizione tagliata non suona");

        check (near (clip.toClipTime (21.5), 1.5), "un punto della quarta ripetizione cade nel giro");
    }

    std::cout << "Clip: clip nuovi\n";
    {
        const ClipList clips { makeClip (8.0, 4.0, 0.0, {}) };

        const auto first = ClipEditing::makeEmptyClip (clips, 2.5, 4.0);
        check (first.has_value() && near (first->start, 0.0) && near (first->length, 4.0),
               "doppio clic a meta' battuta: il clip parte dall'inizio della battuta");

        const auto squeezed = ClipEditing::makeEmptyClip ({ makeClip (6.0, 4.0, 0.0, {}) }, 5.0, 4.0);
        check (squeezed.has_value() && near (squeezed->start, 4.0) && near (squeezed->length, 2.0),
               "un clip nuovo si accorcia se il clip dopo comincia prima");

        check (! ClipEditing::makeEmptyClip (clips, 9.0, 4.0).has_value(), "dentro un clip non se ne crea un altro");
    }

    std::cout << "Clip: sovrapposizioni, divisione, lunghezza del giro\n";
    {
        const ClipList clips { makeClip (0.0, 8.0, 0.0, {}), makeClip (8.0, 4.0, 0.0, {}), makeClip (16.0, 16.0, 0.0, {}) };
        const auto placed = ClipEditing::placeClip (clips, makeClip (6.0, 14.0, 0.0, {}));

        check (placed.size() == 3, "un clip messo sopra toglie quello coperto del tutto");
        check (near (placed[0].length, 6.0), "il clip prima si accorcia fino al nuovo");
        check (near (placed[1].start, 20.0) && near (placed[1].length, 12.0) && near (placed[1].offset, 4.0),
               "il clip dopo perde l'inizio, ma il suo contenuto resta al suo posto");

        const auto middle = ClipEditing::placeClip ({ makeClip (0.0, 16.0, 0.0, {}) }, makeClip (4.0, 4.0, 0.0, {}));
        check (middle.size() == 3 && middle[0].id != middle[1].id, "un clip messo nel mezzo di un altro lo divide in due");

        const auto [first, second] = ClipEditing::split (makeClip (0.0, 16.0, 0.0, { { 60, 1.0, 1.0, 100 } }, 4.0), 6.0, 99);
        check (near (first.length, 6.0) && near (second.start, 6.0) && near (second.length, 10.0)
                 && near (second.offset, 2.0) && second.id == 99,
               "dividendo un clip i due pezzi continuano lo stesso giro");

        const ClipList one { makeClip (0.0, 4.0, 0.0, {}), makeClip (8.0, 8.0, 0.0, {}) };
        const auto grown = ClipEditing::setLoopLength (one, one[0].id, 12.0);
        const auto* grownClip = ClipEditing::find (grown, one[0].id);
        const auto* pushed = ClipEditing::find (grown, one[1].id);
        check (grownClip != nullptr && near (grownClip->loopLength, 12.0) && near (grownClip->length, 12.0),
               "allungando il giro di un clip che lo suona una volta, si allunga anche il clip");
        check (pushed != nullptr && near (pushed->start, 12.0) && near (pushed->length, 4.0),
               "e il clip che copre viene accorciato");

        const ClipList repeated { makeClip (0.0, 16.0, 0.0, {}, 4.0) };
        const auto* longer = ClipEditing::find (ClipEditing::setLoopLength (repeated, repeated[0].id, 8.0), repeated[0].id);
        check (longer != nullptr && near (longer->length, 16.0) && near (longer->loopLength, 8.0),
               "un clip con il giro ripetuto resta lungo uguale");
    }

    std::cout << "Clip: note registrate\n";
    {
        const ClipList clips { makeClip (8.0, 8.0, 0.0, { { 50, 0.0, 1.0, 100 } }) };
        const auto looped = ClipEditing::addRecordedNotes ({ makeClip (0.0, 16.0, 0.0, {}, 4.0) }, { { 60, 13.0, 1.0, 90 } });
        check (looped.size() == 1 && looped[0].notes.size() == 1 && near (looped[0].notes[0].start, 1.0),
               "registrando sulla quarta ripetizione la nota entra nel giro");

        const auto result = ClipEditing::addRecordedNotes (clips, { { 60, 9.0, 1.0, 90 },     // dentro il clip
                                                                    { 62, 1.5, 1.0, 90 },     // prima del clip
                                                                    { 64, 5.0, 0.5, 90 },     // prima del clip
                                                                    { 67, 21.0, 1.0, 90 } }); // dopo il clip

        check (result.size() == 3, "le note fuori dai clip creano un clip per ogni spazio libero");

        const auto* existing = result.empty() ? nullptr : &result[0];
        check (existing != nullptr && existing->notes.size() == 2 && near (existing->notes[1].start, 1.0)
                 && existing->notes[1].selected && ! existing->notes[0].selected,
               "una nota dentro un clip va nel clip, nel tempo del clip, selezionata");

        const Clip* before = nullptr;
        const Clip* after = nullptr;

        for (const auto& clip : result)
        {
            if (near (clip.start, 0.0)) before = &clip;
            if (near (clip.start, 20.0)) after = &clip;
        }

        check (before != nullptr && near (before->length, 8.0) && before->notes.size() == 2,
               "il clip nuovo prima va da battuta intera a battuta intera, fino al clip dopo");
        check (after != nullptr && near (after->length, 4.0) && after->notes.size() == 1 && near (after->notes[0].start, 1.0),
               "il clip nuovo dopo e' lungo una battuta");
    }
    std::cout << "Clip: piu' tracce insieme (split, spostare, accorciare)\n";
    {
        // Tre clip in fila su una traccia: 0-16, 16-20 e 24-32
        const auto a = makeClip (0.0, 16.0, 0.0, {});
        const auto b = makeClip (16.0, 4.0, 0.0, {});
        const auto c = makeClip (24.0, 8.0, 0.0, {});
        const ClipList clips { a, b, c };

        const auto under = ClipEditing::overlapping (clips, 8.0, 8.0);
        check (under.size() == 1 && under[0] == a.id, "sotto il cursore a 8 c'e' solo il primo clip");
        check (ClipEditing::overlapping (clips, 16.0, 16.0).empty(), "un cursore sul bordo fra due clip non ne attraversa nessuno");

        const auto same = ClipEditing::overlapping (clips, 14.0, 26.0);
        check (same.size() == 3 && same[0] == a.id && same[1] == b.id && same[2] == c.id,
               "nello stesso tempo 14-26: tutti e tre, dal primo all'ultimo");
        check (ClipEditing::overlapping (clips, 16.0, 20.0).size() == 1, "i clip che toccano soltanto i bordi non contano");

        const auto rest = ClipEditing::startingFrom (clips, 16.0);
        check (rest.size() == 2 && rest[0] == b.id && rest[1] == c.id, "dal battito 16 alla fine: il secondo e il terzo");

        // Lo split: solo il clip che attraversa il punto, il pezzo a destra con un numero nuovo
        const auto split = ClipEditing::splitAt (clips, 8.0);
        const auto* left = ClipEditing::find (split, a.id);
        const Clip* right = nullptr;

        for (const auto& clip : split)
            if (near (clip.start, 8.0))
                right = &clip;

        check (split.size() == 4 && left != nullptr && near (left->length, 8.0) && right != nullptr && right->id != a.id
                 && near (right->length, 8.0),
               "lo split a 8 divide il primo clip in due pezzi da 8 (il destro con un numero nuovo)");
        check (ClipEditing::splitAt (clips, 8.0, { c.id }).size() == 3, "lo split di clip scelti lascia stare gli altri");

        // Spostare insieme: fa spazio di 4 battute (16 battiti) dal battito 16
        const auto moved = ClipEditing::moveClips (clips, rest, 16.0);
        const auto* movedB = ClipEditing::find (moved, b.id);
        const auto* movedC = ClipEditing::find (moved, c.id);
        check (moved.size() == 3 && movedB != nullptr && near (movedB->start, 32.0) && movedC != nullptr && near (movedC->start, 40.0)
                 && near (ClipEditing::find (moved, a.id)->start, 0.0),
               "spostati insieme di 16 battiti: lo spazio fra il primo e il resto, le distanze restano");

        // Con Ctrl: le copie, gli originali restano
        const auto copies = ClipEditing::moveClips (clips, { b.id, c.id }, 16.0, { 9001, 9002 });
        check (copies.size() == 5 && ClipEditing::find (copies, 9001) != nullptr && near (ClipEditing::find (copies, 9001)->start, 32.0)
                 && near (ClipEditing::find (copies, b.id)->start, 16.0),
               "con le copie gli originali restano dove sono");

        // Spostati a sinistra sopra un altro clip: lo coprono (il primo si accorcia)
        const auto back = ClipEditing::moveClips (clips, { b.id, c.id }, -4.0);
        check (near (ClipEditing::find (back, a.id)->length, 12.0) && near (ClipEditing::find (back, b.id)->start, 12.0),
               "spostati indietro coprono il clip prima, che si accorcia");

        // Accorciare insieme dalla fine e dall'inizio
        const auto shorter = ClipEditing::trimClips (clips, { a.id, c.id }, false, -2.0, 1.0 / 16.0);
        check (near (ClipEditing::find (shorter, a.id)->length, 14.0) && near (ClipEditing::find (shorter, c.id)->length, 6.0)
                 && near (ClipEditing::find (shorter, b.id)->length, 4.0),
               "accorciati dalla fine di 2 battiti tutti e due (l'altro no)");

        const auto later = ClipEditing::trimClips (clips, { a.id, c.id }, true, 2.0, 1.0 / 16.0);
        const auto* laterA = ClipEditing::find (later, a.id);
        check (near (laterA->start, 2.0) && near (laterA->length, 14.0) && near (laterA->offset, 2.0)
                 && near (ClipEditing::find (later, c.id)->start, 26.0),
               "accorciati dall'inizio: il contenuto resta dov'era");

        const auto tiny = ClipEditing::trimClips (clips, { b.id }, false, -100.0, 1.0 / 16.0);
        check (near (ClipEditing::find (tiny, b.id)->length, 1.0 / 16.0), "nessun clip diventa piu' corto di un sedicesimo");

        const auto early = ClipEditing::trimClips (clips, { a.id }, true, -5.0, 1.0 / 16.0);
        check (near (ClipEditing::find (early, a.id)->start, 0.0), "nessun clip comincia prima di 0");
    }
    std::cout << "Clip: Consolidate (i pezzetti diventano uno)\n";
    {
        auto a = makeClip (0.0, 4.0, 0.0, { { 60, 0.0, 1.0, 100 } }, 2.0); // il giro di 2 battiti suona due volte
        a.name = "Bass";
        a.colour = 0xff112233;
        const auto b = makeClip (4.0, 1.0, 0.0, { { 62, 0.0, 0.5, 90 } });
        const auto c = makeClip (6.0, 2.0, 0.0, { { 64, 0.5, 4.0, 100 } }); // più lunga del clip: si ferma alla fine
        const ClipList clips { c, a, b };

        check (ClipEditing::toConsolidate (clips, { a.id }).empty(), "un clip solo non si consolida");

        const auto ids = ClipEditing::toConsolidate (clips, { a.id, c.id });
        check (ids == std::vector<int> { a.id, b.id, c.id }, "scelti il primo e l'ultimo: viene anche quello in mezzo");

        const auto joined = ClipEditing::consolidatedNotes (clips, ids, 777);
        check (joined.id == 777 && near (joined.start, 0.0) && near (joined.length, 8.0) && near (joined.loopLength, 8.0)
                 && joined.name == "Bass" && joined.colour == 0xff112233,
               "un clip dal primo inizio all'ultima fine, con nome e colore del primo");

        const auto& notes = joined.notes;
        check (notes.size() == 4 && notes[0].pitch == 60 && near (notes[0].start, 0.0) && notes[1].pitch == 60 && near (notes[1].start, 2.0)
                 && notes[2].pitch == 62 && near (notes[2].start, 4.0) && notes[2].velocity == 90
                 && notes[3].pitch == 64 && near (notes[3].start, 6.5) && near (notes[3].length, 1.5),
               "le note come suonavano: il giro ripetuto diventa note vere, la lunga si ferma alla fine");

        check (MidiTrack::notesOnTimeline ({ joined }).size() == MidiTrack::notesOnTimeline (clips).size(),
               "il clip unico suona le stesse note dei pezzetti");

        const auto placed = ClipEditing::placeClip ({}, joined);
        check (placed.size() == 1, "sulla traccia resta un clip solo");

        check (ClipEditing::consolidatedName ("Vox") == "Vox (consolidated)"
                 && ClipEditing::consolidatedName ("Vox (consolidated)") == "Vox (consolidated)",
               "il nome: \"(consolidated)\" una volta sola");
    }

    std::cout << "Clip: Copia/Incolla e Duplica di piu' clip insieme\n";
    {
        // Traccia 1: A (0-4) e B (4-8); traccia 2: C (2-6) e D (8-12), che le copie copriranno in parte
        const auto a = makeClip (0.0, 4.0, 0.0, { { 60, 0.0, 1.0, 100 } });
        const auto b = makeClip (4.0, 4.0, 0.0, { { 62, 0.0, 1.0, 100 } });
        const auto c = makeClip (2.0, 4.0, 0.0, { { 64, 0.0, 1.0, 100 } });
        const auto d = makeClip (8.0, 4.0, 0.0, {});
        std::map<int, ClipList> tracks { { 1, { a, b } }, { 2, { c, d } } };
        const auto [from, to] = ClipEditing::spanOf ({ a, b, c });
        check (near (from, 0.0) && near (to, 8.0), "il gruppo A, B, C sta da 0 a 8");

        // Duplica: le copie subito dopo il gruppo, alla stessa distanza fra loro, ognuna sulla sua traccia
        auto next = 9000;
        const auto copies = ClipEditing::placeCopies (tracks, { { 1, a }, { 1, b }, { 2, c } }, to - from, [&next] { return next++; });
        const auto* copyA = ClipEditing::find (tracks[1], 9000);
        const auto* copyB = ClipEditing::find (tracks[1], 9001);
        const auto* copyC = ClipEditing::find (tracks[2], 9002);
        const auto* cutD = ClipEditing::find (tracks[2], d.id);
        check (copies.size() == 3 && copies[0] == std::pair { 1, 9000 } && copies[2] == std::pair { 2, 9002 }
                   && copyA != nullptr && near (copyA->start, 8.0) && copyB != nullptr && near (copyB->start, 12.0)
                   && copyC != nullptr && near (copyC->start, 10.0) && copyC->notes.front().pitch == 64
                   && ClipEditing::find (tracks[1], a.id) != nullptr && ClipEditing::find (tracks[2], c.id) != nullptr
                   && cutD != nullptr && near (cutD->length, 2.0),
               "Duplica di tre clip su due tracce: le copie dopo il gruppo (8, 12 e 10), gli originali restano, D accorciato dalla copia");

        // Incolla dalla battuta 5 (beat 16): il primo clip lì, gli altri alla stessa distanza; mai prima di 0
        std::map<int, ClipList> empty;
        const auto pasted = ClipEditing::placeCopies (empty, { { 1, b }, { 2, c } }, 16.0 - 2.0, [&next] { return next++; });
        const auto early = ClipEditing::placeCopies (empty, { { 3, a } }, -5.0, [&next] { return next++; });
        check (pasted.size() == 2 && near (ClipEditing::find (empty[2], pasted[1].second)->start, 16.0)
                   && near (ClipEditing::find (empty[1], pasted[0].second)->start, 18.0)
                   && near (ClipEditing::find (empty[3], early[0].second)->start, 0.0),
               "Incolla di due clip: il primo alla battuta scelta, l'altro alla stessa distanza; nessuno prima dell'inizio");
    }
}
