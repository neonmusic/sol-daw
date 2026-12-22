#pragma once

#include "MidiTrack.h"

// I comandi della colonna FX del Tracker (fase 1, 14/12): una lettera e due cifre, come nei tracker classici.
// Funzionano con tutti gli strumenti perché diventano note (o la forza che cambia durante la nota):
//   R04  ripeti: 4 colpi dentro la riga (i rulli)
//   V20  volume: durante la nota il volume va piano piano fino a 20 (da 00 a 99; sale o scende)
//   C50  taglia: la nota si ferma a metà della riga
//   %50  probabilità: suona metà delle volte (ogni giro del clip pesca di nuovo)
//   A37  arpeggio: la nota salta veloce fra sé stessa, +3 e +7 semitoni
// La fase 2 (14/12, "la batteria fuori di testa": Franco usava i tracker per le batterie) lavora sul colpo solo, con Sol
// Drum e Sol Sampler (l'altezza anche con Sol Synth); viaggia nella nota come NoteHit (vedi NoteChannel):
//   B00  reverse: questo colpo al contrario          O50  offset: il suono parte da metà
//   U12  sale di 12 semitoni mentre suona            D12  scende di 12 (la cassa che "cade")
//   Y08  rullo che sale: 8 colpi, ognuno un semitono più su
//   P00  pan tutto a sinistra (P50 al centro, P99 a destra)
//   F20  filtro: il colpo più scuro (F99 com'è)      X40  crush: sporco, a pochi bit
//   Q06  gate: il colpo si accende e si spegne 6 volte nella riga (stutter)
// Per l'altezza anche dei synth: G50 glide (parte dalla nota prima della colonna, ci arriva a metà nota), W46 vibrato
// (velocità 4, profondità 6: entra piano e va a tempo con il brano).
// E poi T (il tempo del brano da quella riga): quello non sta nelle note, è un punto della corsia TEMPO.
namespace TrackerFx
{
    // I gruppi, nell'ordine del menu e della lista FX: Notes, Drums and samples, Pitch, Song (T)
    struct Group
    {
        juce::String title;
        juce::String commands;
    };

    const std::vector<Group>& groups();
    const juce::String& noteCommands(); // tutti tranne T: "RVC%A" "BOYPFXQ" "UDGW"

    bool isNoteCommand (juce::juce_wchar letter);
    juce::juce_wchar normalise (juce::juce_wchar typed); // 'r' → 'R'; 0 se non è un comando (T compreso)
    int defaultValue (juce::juce_wchar command);         // R04, V20, C50, %50, A37

    juce::String text (juce::juce_wchar command, int value); // "R04"; T con tre cifre: "T090"
    juce::String nameOf (juce::juce_wchar command);           // "Repeat (retrigger)"
    juce::String shortHelp (juce::juce_wchar command);        // "4 hits inside the row" (per la lista FX, con l'esempio)
    juce::String describe (juce::juce_wchar command, int value, const juce::String& what); // la riga sotto la griglia

    // La nota com'è sulla timeline (start e length già messi), con il suo comando: una o più note in out.
    // limit: fin dove può arrivare (la fine della riga, mai oltre il giro o il clip). seed: per %, diverso a ogni giro
    void play (const MidiNote& note, double limit, juce::uint32 seed, NoteList& out);
}
