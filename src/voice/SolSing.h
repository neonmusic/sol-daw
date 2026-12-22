#pragma once

#include <juce_core/juce_core.h>

// SING di Sol Voice (solo per Franco, come Sol Voice): una melodia (le note di una clip MIDI) e il testo diventano un
// progetto di OpenUtau (.ustx) cantato da una voce DiffSinger (CHiAKi). OpenUtau non canta senza la sua finestra:
// Sol scrive il progetto, lo mette primo fra i recenti di OpenUtau e lo apre; tu premi Export → Wav e Sol riprende il
// WAV dalla cartella Export e lo mette sulla traccia. OpenUtau sta in ~/.config/SolDaw/openutau (dati e cache dentro).
namespace SolSing
{
    // Una lingua: il fonemizzatore di OpenUtau e come si divide il testo
    struct Language
    {
        juce::String name, phonemizer;
        bool perCharacter = false; // giapponese, cinese, coreano: un segno per nota; le altre: parole (con "+")
    };

    const juce::Array<Language>& languages(); // English, Japanese, Chinese, Korean, poi le altre (Italian in fondo)
    constexpr int mainLanguages = 4;           // le prime quattro sono i chip; le altre nel menu More

    // Una nota della melodia, in battiti dall'inizio della melodia
    struct Note
    {
        double beat = 0.0, length = 1.0;
        int pitch = 60;
    };

    struct Melody
    {
        juce::String name;        // "Lead › Hook"
        int trackId = -1;
        double startBeat = 0.0;   // dove comincia nel brano
        double bpm = 120.0;       // il tempo lì
        std::vector<Note> notes;  // una alla volta (la più alta se suonano insieme), senza sovrapposizioni
    };

    // Le note di una clip (già sulla linea del tempo, in battiti del brano) messe in fila: una alla volta
    std::vector<Note> monophonic (std::vector<Note> notes);

    // Il testo in pezzi: parole (lettere e apostrofi) o, per perCharacter, un segno per nota (in giapponese le
    // piccole ゃゅょ... stanno con quella prima, ー allunga: è un "+")
    juce::StringArray split (const juce::String& text, const Language& language);

    // Quante sillabe ha una parola (contando i gruppi di vocali; in inglese la "e" finale muta non conta)
    int syllables (const juce::String& word);

    // Le parole sulle note: una parola per nota; le note in più vanno prima alle parole con più sillabe ("+"), poi
    // all'ultima (si allunga). left: le parole rimaste senza nota
    struct Fit
    {
        juce::StringArray lyrics; // uno per nota
        int left = 0;
    };

    Fit fit (const juce::StringArray& pieces, const Language& language, int numNotes);

    // Come canta
    struct Voice
    {
        float vibrato = 0.4f;  // 0..1
        float tone = 0.0f;     // semitoni (-7..7): la voce più scura o più chiara, le note restano quelle
        float gender = 0.0f;   // -100..100
        float breath = 0.2f;   // 0..1
        float tension = 0.0f;  // -100..100
    };

    constexpr double leadBeats = 4.0; // una battuta vuota prima: le consonanti iniziali hanno il loro spazio

    // Il progetto di OpenUtau: la battuta vuota, poi le note con le loro parole. La traccia si chiama "Voice"
    juce::String ustx (const juce::String& name, const Melody& melody, const juce::StringArray& lyrics, const Language& language,
                       const juce::String& singerId, const Voice& voice);

    // --- OpenUtau ---
    juce::File openUtauFolder();     // ~/.config/SolDaw/openutau
    juce::File launcher();           // OpenUtau.sh
    juce::File singersFolder();
    juce::File songsFolder();        // ~/Musica/Sol DAW/Sol Voice/Songs
    juce::File exportedWav (const juce::File& song); // dove "Export → Wav" scrive la traccia "Voice"

    struct Singer
    {
        juce::String id, name; // id: la cartella (come lo scrive OpenUtau)
    };

    juce::Array<Singer> singers (const juce::File& folder); // le voci DiffSinger installate

    // Il progetto primo fra i recenti di OpenUtau (prefs.json); false se non si può scrivere
    bool addToRecent (const juce::File& prefs, const juce::File& song);
    juce::File prefsFile();

    bool isOpenUtauRunning();
    bool openOpenUtau(); // false se OpenUtau non c'è
}
