# Sol DAW – Architettura

Fotografia del progetto al **22/11/2026**, aggiornata dopo la divisione di `MainComponent`.
Scritta in parole semplici: serve a ripartire velocemente dopo una pausa.

## Cos'è

Sol DAW è una DAW personale (non destinata alla vendita), scritta in C++ con **JUCE 9.0.6**
e compilata con **CMake** su Linux Mint 22.3. L'obiettivo è comporre dalla timeline con il MIDI,
con synth e sampler fatti da noi e, più avanti, plugin esterni (VST3/LV2).

## Cartelle

```
~/sol-daw/
├── README.md              una riga di presentazione
├── CMakeLists.txt         istruzioni di compilazione (app + test)
├── .gitignore             esclude build/ e third_party/ da Git
├── docs/                  documentazione (questo file)
├── manual/en/             il manuale dentro l'app (in inglese): index.txt e un file per capitolo
├── src/                   codice dell'app
│   └── synth/             Sol Synth 1
├── tests/                 test automatici
├── third_party/JUCE/      JUCE 9.0.6 (scaricato, fuori da Git)
└── build/                 file compilati (fuori da Git)
```

## A cosa serve ogni file

| File | A cosa serve |
|---|---|
| `src/Main.cpp` | Avvia l'app con l'aspetto `SolLookAndFeel`, apre la finestra, chiede se salvare prima di chiudere. |
| `src/MainComponent.*` | Finestra principale: barra dei menu (File, Modifica, Vista, Impostazioni, Aiuto; Alt+lettera; Modifica va al piano roll o alla vista tracce con `EditCommand`), pulsanti in alto (con il Loop e la posizione), Libreria, vista tracce, pannello Dettaglio, vista attiva (bordo rosso), tasti, impostazioni audio/MIDI (menu File, Ctrl+,), finestre dei synth. Collega la scheda audio e la tastiera MIDI al motore. |
| `src/EditCommands.h` | I comandi del menu Modifica (Annulla, Taglia, Copia, Incolla, Duplica, Elimina, Seleziona tutto, Dividi, Quantizza): piano roll e vista tracce dicono quali possono fare (`canPerform`) e li eseguono (`perform`). |
| `src/RecentProjects.*` | File → Apri recenti: gli ultimi 10 brani aperti o salvati, il più recente per primo, senza doppioni; nelle impostazioni come testo (chiave `recentProjects`). |
| `src/HelpWindows.*`, `src/Shortcuts.h` | Il menu Aiuto: la finestra Scorciatoie da tastiera (con ricerca) e Informazioni. `Shortcuts.h` è l'elenco di tutte le scorciatoie: una nuova va scritta anche lì. |
| `src/Manual.*`, `manual/en/*.txt` | Il manuale (in inglese): `index.txt` dice gruppi e capitoli, ogni capitolo scritto è `id.txt` (title, where, see; `##` sottotitoli, `-` elenchi, `>` riquadri "Try it:"; `[Esc]` tasto, `*parola*` grassetto, `{nome\|id}` collegamento). CMake li mette dentro l'app (`SolManual`, `ManualData`): un capitolo nuovo entra da solo. `Manual::chapterFor` dice il capitolo di F1 per ogni parte della DAW; `plainText` e `search` servono alla ricerca e, più avanti, a Sol. |
| `src/ManualWindow.*` | La finestra del manuale (Aiuto → Manuale, F1): in alto il capitolo in un riquadro rosso che scorre (tasti disegnati, collegamenti, "Vedi anche" in fondo), sotto Indietro, la ricerca (accende i capitoli trovati e le parole nella pagina) e l'indice a gruppi; i capitoli da scrivere sono grigi. F1 funziona anche nelle Impostazioni e nelle finestre degli strumenti. |
| `src/Loudness.*` | Quanto è forte un suono per l'orecchio, in LUFS (ITU BS.1770): filtro K, pezzi da 100 ms, blocchi da 400 ms, silenzio e pezzi molto piani scartati. `stepsOf` per un suono intero, `Meter` sul thread audio (pezzi alla finestra con una coda senza blocchi), `integrated` per la misura. |
| `src/ReferencePlayer.*` | La traccia di riferimento nel motore (`AudioEngine::reference`): segue la linea di riproduzione dal punto scelto (`startSeconds` = battuta 1, anche nel Loop), con B prende il posto del tuo pezzo dopo il Master (passaggio di 20 ms), da fermo tace; non passa dal mixer. Il guadagno lo dà la finestra. Nel brano: `<Reference file="..." start="52.0"/>` (solo il percorso). |
| `src/ReferenceView.*` | La pagina Riferimento del pannello Dettaglio (trascina dalla Libreria, Scegli/Cambia, Togli, forma d'onda con il punto della battuta 1 e la linea che suona) e il lavoro di fondo: legge il file in sottofondo, misura il riferimento (thread a parte) e il tuo pezzo (`AudioEngine::mixLoudness`, ultimi 30 s), pareggia il volume. `ReferenceSwitch`: il pulsante A/B in alto (Ctrl+R). |
| `src/Analysis.*` | Le misure di un suono (FFT da 2048, `juce_dsp`): `FrameAnalyser` (per finestra: energia in cinque fasce Sub/Bassi/Medi/Presenza/Aria, centro e lati, picco; con i dettagli anche la "salita" per il tempo e il cromagramma), `summarise` (fasce in dB, larghezza dello stereo, picco), `tempoOf` (somiglianza della salita con se stessa, 60–200 BPM, preferenza attorno a 120), `keyOfChroma`/`keyOfNotes` (profili di Krumhansl), `measureReference` (tutto il riferimento; tempo e tonalità dai primi 3 minuti), `Capture` (il tuo pezzo dal thread audio alla finestra, senza blocchi). Le parole: `keyName`, `widthName`, `dynamicsName` (picco meno LUFS). |
| `src/SolBridge.*` | Il ponte verso Sol: `describe` racconta il brano in italiano (convenzioni, tempo, loop, artista, tonalità delle note, riferimento e misure, ogni traccia con strumento, mixer, pad, clip e tutte le note "inizio durata nota velocity", il clip aperto); `noteName`/`pitchOf` (C4 = 60); `parseProposal` legge e aggiusta le proposte di note (JSON di `proposalSchema`), `clipOf` ne fa un clip. È quello che "Cosa vede Sol" mostra. |
| `src/SolWindow.*` | La finestra di Sol (F2): artista di riferimento (`AudioEngine::solArtist`, nel brano `<Sol artist="..."/>`), Cosa vede Sol, la chat (dalla consegna 2), posto e misura nelle impostazioni (`solWindow`). F1 apre il capitolo, F2 la chiude. |
| `src/SolChat.*` | La conversazione con Sol senza rete: la storia (messaggi dell'API, risposte tenute com'erano con il pensiero e la firma, solo aggiunte in fondo), la descrizione del brano solo quando cambia, `requestBody` (Opus 5.5, `stream`, pensiero adattivo, effort medium, `fallbacks: "default"`, carattere e manuale in `system` con `cache_control`), `StreamParser` (SSE: testo man mano, blocchi, spesa), `explainError`. |
| `src/SolClient.*` | La domanda a Anthropic su un thread a parte (HTTPS con `juce::URL`, `anthropic-version: 2026-10-21`), testo man mano e risposta sul thread della finestra, Ferma. La rete passa da un `Transport`: i test ne usano uno finto, niente spesa. |
| `sol/character.txt` | Il carattere di Sol dentro la DAW, in inglese (dal ritratto scritto da Franco per Sol Domus, adattato al lavoro in Sol DAW: risponde nella lingua in cui le scrivi, il blocco `<brano>`, niente audio, il manuale, niente markdown). Sta dentro l'app con il manuale (`SolManual`). |
| `src/OfflineRender.*` | Suonare di nascosto e scrivere file: `render` (WAV 16/24/32 virgola mobile, FLAC 16/24, OGG 256 kbps, MP3 320 kbps con il programma `lame`; il mix dopo il Master o le tracce prima/dopo il volume; la coda finché c'è silenzio per mezzo secondo, al massimo 10 s; Annulla cancella i file a metà), `songEnd`/`songStart`. Il motore suona con `AudioEngine::OfflineSession`: tiene `offlineLock` (la scheda intanto riceve silenzio con un `ScopedTryLock`), si prepara alla frequenza chiesta, mixer già ai suoi valori (`MixerChannel::jumpToTargets`), strumenti azzerati; alla fine rimette frequenza, loop, metronomo, riferimento. |
| `src/RenderPanel.*` | La finestra di Esporta audio (Ctrl+Shift+E; scelte ricordate nelle impostazioni) e la barra di Converti in audio: un componente modale dentro la finestra, il motore su un thread a parte. |
| `src/FileDialogs.*` | Le finestre per aprire e salvare: quelle di JUCE (non quelle del sistema, che su Linux comparivano in alto a sinistra e poi saltavano), dentro la finestra da cui si aprono se c'è spazio, con le scritte in italiano (`useItalian`, con `LocalisedStrings`, all'avvio). `placeInside` mette dentro la finestra, al centro, anche le finestrelle con le domande: tutte quelle fatte con le `MessageBoxOptions` ci passano da sole (`SolLookAndFeel::createAlertWindowForOptions`), quelle fatte a mano (rinomina, salva preset) la chiamano prima di `enterModalState`. |
| `src/AudioClips.*` | I clip audio: `makeClip` (tutto il file, il giro è il file in battiti al tempo del brano), `loadSounds` (all'apertura, lo stesso file una volta; i mancanti restano muti), `collect` (al salvataggio copia i file nella cartella `Audio` accanto al brano; stesso nome e misura = già copiato). Nel brano il file è relativo alla cartella del brano (`ProjectFile::toXml/fromXml` con `folder`). |
| `src/AudioToMidi.*` | "Converti in MIDI": `guess` (Batteria, Melodia o Armonia da rumore, periodicità e polifonia; tempo con `Analysis::tempoOf`), `drums` (colpi con `Onsets`, riconosciuti dall'energia in tre bande: cassa, rullante, charleston chiuso/aperto, tom; i tempi letti con il tempo del file), `melody` (una voce: altezza con YIN, note dove l'altezza resta ferma, divise anche dai colpi), `harmony` (accordi maggiori e minori per battito, rivolti vicini), `clipOf` (dall'inizio della battuta, nel Tracker o nel piano roll). La domanda "Cosa faccio con...?" la fa `MainComponent::askWhatToDoWithAudio`. |
| `src/SettingsWindow.*` | La finestra Impostazioni (Ctrl+,), pagine Audio (uscita/ingresso, frequenza, buffer con il ritardo, ingressi, uscite del Master, suono di prova, carico, interruzioni), MIDI (tastiere con interruttore e lucina), Sol (chiave Anthropic, Prendi/Prova la chiave, modello, spesa), Generale. |
| `src/AppSettings.*` | La parte testabile delle Impostazioni: Generale (cartella dei brani, salvataggio automatico, ultimo brano all'avvio), ritardo del buffer, scheda di ripiego (`keepSavedDevice`: se la UMC manca si salva la scelta di Franco, non il ripiego), la chiave in `~/.config/SolDaw/anthropic.key` con permessi 600, il modello `claude-opus-5-5`. |
| `src/WaveformDrawing.*` | Il disegno della forma d'onda (con lo zoom e la barretta sotto), comune a Sol Sampler e Sol Drum. |
| `src/DetailPanel.*` | Pannello Dettaglio in basso: linguette Note (piano roll), Tracker, Strumento (synth della traccia scelta, agganciato). Si chiude con [▾] o Ctrl+Alt+L; Shift+Tab cambia pagina. Ogni clip si ricorda se aprirlo in Note o Tracker (`Clip::showInTracker`, nel file `view="tracker"`). |
| `src/TrackerView.*` | Il clip aperto come tracker: righe a passi di 1/8, 1/16, 1/32, colonne di note con Nota, Vel, Ritardo (centesimi di passo) e OFF. Esc = scrittura (bordo rosso): tastiera del computer come pianoforte, A = OFF, Canc svuota, numeri per Vel e Ritardo; scrive anche la tastiera MIDI (accordi in colonne vicine). Segue la riga che suona. |
| `src/TrackerGrid.*` | La parte testabile del tracker: dalle note alle righe e colonne, e le modifiche alle caselle. Una nota dura fino alla successiva della sua colonna; la colonna scelta resta nella nota (`MidiNote::trackerColumn`, nel file `column`). |
| `src/Divider.*` | Barra trascinabile, orizzontale (tra vista tracce e pannello Dettaglio) o verticale (tra Libreria e tracce); la misura si ricorda nelle impostazioni. |
| `src/LibraryPanel.*` | La Libreria a sinistra: ricerca (Ctrl+F, in sottofondo) e sezioni Strumenti, Brani (doppio clic apre), Cartelle (scelte con + Cartella, ad albero) e Plugin (VST3/LV2 trovati, per ora solo elencati). Ctrl+Alt+B la nasconde; le cartelle scelte stanno nelle impostazioni (`libraryFolders`). In fondo il riquadro del preascolto (`PreviewBox`). |
| `src/MixerChannel.*` | Un canale del mixer: volume (-inf…+6 dB), pan a bilanciamento, muto, solo, mandate ai ritorni A–D (prima o dopo il fader), livello per i meter. Valori atomici dalla finestra, cambi senza scatti nel thread audio. |
| `src/MixerView.*` | La pagina Mixer del pannello Dettaglio (Ctrl+Alt+M): un `ChannelStrip` per traccia (mandate in due colonne), i ritorni ("+ Ritorno", tasto destro: rinomina, togli l'ultimo) e il Master fisso a destra. |
| `src/LevelMeter.h` | Il disegno dei meter a tacche (scala in dB), usato dal Mixer e dalle intestazioni delle tracce. |
| `src/SynthPresets.*` | Preset del Sol Synth: file `.solpreset` in `~/Musica/Sol DAW/Preset/Sol Synth` (lo stato del synth, come nel brano). Si salvano con "Salva preset" nel pannello del synth. |
| `src/MidiImport.*` | File MIDI trascinati dalla Libreria su una traccia: le note di tutte le tracce del file in un clip di battute intere. |
| `src/AudioTake.*` | Una registrazione audio in corso: il thread audio scrive con `juce::AudioFormatWriter::ThreadedWriter` (WAV 24 bit, 8 s di riserva, su `AudioEngine::takeWriterThread`), tiene i picchi ogni 512 campioni per la forma d'onda dal vivo e le "passate" (il battito torna indietro = il loop è ripartito). `result` dà il clip: l'ultima passata lunga almeno un battito, spostata del ritardo (ingresso + uscita della scheda). |
| `src/AudioSample.*` | Un campione audio letto tutto in memoria (stereo, massimo 10 minuti) con la forma d'onda già pronta; `AudioSample::Loader` lo legge su un thread a parte. Formati: wav, aiff, flac, ogg, mp3 (lettori già dentro JUCE). |
| `src/SamplePreview.*` | Il lettore del preascolto nel motore: suona un campione una volta, ricampionato alla frequenza della scheda, dopo il Master (il mixer non lo cambia). Lo stop sfuma in 5 ms. |
| `src/PreviewBox.*` | Il riquadro del preascolto in fondo alla Libreria: nome, durata, forma d'onda con la posizione, Play/Stop, "Ascolto automatico" (impostazione `libraryAutoPreview`); clic sulla forma d'onda = suona da lì. |
| `src/sampler/SolSampler*` | Il Sol Sampler (`AudioProcessor` come il Synth, 16 voci): modi Classico e Un colpo, Giro, Al contrario, Nota base, Inizio/Fine/Giro sulla forma d'onda, volume, semitoni, cent, inviluppo ADSR, filtro passa-basso risonante (a variabili di stato), Vel → vol. Il brano ricorda il percorso del campione (non lo copia): se manca, la traccia tace e all'apertura arriva un avviso. |
| `src/Onsets.*` | Il trova-colpi: energia in tre bande ogni 5 ms, un colpo è una salita forte (soglia dalla Sensibilità). Lo usano le Fette e "Converti in MIDI" (Batteria e Melodia). |
| `src/sampler/Slices.*` | Le Fette del Sampler (da 0 a 1 del campione, prima a 0, al massimo 64, dal C-3): parti uguali, dai colpi, testo dello stato, e il clip che le suona in ordine al tempo del brano. |
| `src/drum/*` | Sol Drum: `DrumKit` (i 16 pad, note dal C-2 al D#3, nomi, suoni 808 e valori iniziali), `DrumVoice` (un colpo 808 creato dal codice: cassa, rullante, clap, rimshot, tom, charleston, piatto, campana, claves; filtro a variabili di stato; `renderShape` per disegnarlo), `SolDrumProcessor` (32 voci, note al campione giusto, gruppi di chiusura, muto/solo per pad, drive, kit; campioni sui pad pubblicati al thread audio in `PadSources`, svuota / torna all'808, nomi corti per il Tracker), `SolDrumEditor` (testa rosso scuro, pad 4×4 con M/S che lampeggiano e campioni trascinabili, tasto destro sul pad, forma d'onda del campione con Inizio/Fine e zoom o forma del suono 808, manopole del pad scelto). `src/WaveformDrawing.*`: disegno della forma d'onda comune a Sampler e Sol Drum. |
| `src/LibraryFiles.*` | La parte testabile della Libreria: quali file si vedono, i brani, la ricerca nelle sottocartelle, i plugin nelle cartelle di Linux. Solo lettura. |
| `src/SynthWindow.*` | Finestra a parte con il pannello del synth di una traccia (si apre dal pulsante con l'onda). |
| `src/ArrangementView.*` | Vista delle tracce: nomi a sinistra (con il pallino per armare e il pulsante del synth), clip sulla timeline. Scegliere tracce; aprire, creare, spostare, copiare (Ctrl), allungare, duplicare, dividere, eliminare, rinominare e colorare i clip; aggiungere, rinominare, eliminare tracce. |
| `src/OpenClip.*` | Quale clip è aperto nel piano roll; il piano roll legge e modifica le note da qui. |
| `src/AudioEngine.*` | Il motore audio: tempo, metronomo, tracce (ognuna con clip, sequencer e il suo Sol Synth), registrazione. Non conosce la finestra, quindi si può far suonare anche nei test. |
| `src/NoteRecorder.*` | Trasforma i tasti premuti e rilasciati durante la registrazione in note: conteggio, loop, pedale del sustain. |
| `src/ProjectManager.*` | I brani: nuovo, apri, salva, salvataggio automatico, recupero dopo un crash, titolo della finestra. |
| `src/Transport.h` | L'orologio: Play/Stop, BPM, loop, conteggio (parte da un battito negativo). Conta il tempo in battiti, campione per campione, nel thread audio. |
| `src/Metronome.*` | Genera il click del metronomo (più acuto sul primo battito). |
| `src/MidiTrack.*` | La nota, il clip e la traccia (nome, colore, clip). Passa al thread audio una copia immutabile delle note già messe sulla timeline. |
| `src/EditHistory.*` | Annulla/Ripeti di clip e note per tutto il brano, in ordine (100 passi). |
| `src/ClipEditing.*` | Operazioni sui clip: clip nuovo al doppio clic, note registrate nei clip giusti, clip messo sopra altri (che si accorciano), bordo sinistro, divisione, lunghezza del giro. |
| `src/MidiSequencer.*` | Trasforma le note della traccia in messaggi MIDI al campione esatto; spegne le note a Stop e a fine loop. |
| `src/NoteEditing.*` | Operazioni sulle note selezionate: copia, incolla, duplica, trasponi, sposta, quantizza, cancella. Separate dalla grafica per poterle testare. |
| `src/PianoRoll.*` | Editor delle note: griglia con le note, mouse, tasti, tendina del tasto destro, barra (griglia, loop, zoom). Tiene insieme i pezzi qui sotto. |
| `src/TimelineView.*` | Zoom, scorrimento e griglia della linea del tempo (solo numeri, testabile). In comune tra righello, note e velocity; servirà anche alle tracce. |
| `src/TimelineRuler.*` | Righello delle battute: numeri, zona del loop, triangolo arancione di Incolla, linea della posizione. |
| `src/PianoKeyboard.*` | Tastierina verticale del piano roll (suona cliccando) e le righe delle note (`PitchRows`). |
| `src/VelocityLane.*` | Striscia della velocity sotto il piano roll, con il trascinamento. |
| `src/SolColours.h` | Tutti i colori di Sol DAW (nero, antracite, accento rosso) e la sfumatura leggera dall'alto in basso. Per cambiare l'aspetto si cambia qui. |
| `src/SolLookAndFeel.*` | L'aspetto di pulsanti, caselle, manopole, menu e barre di scorrimento: angoli dritti, rosso e nero. Impostato in `Main.cpp` per tutte le finestre. |
| `src/ProjectFile.*` | Scrive e legge i file `.soldaw`. |
| `src/synth/SolSynthVoice.*` | Una voce del synth: oscillatore (con anti-aliasing PolyBLEP) e inviluppo ADSR. |
| `src/synth/SolSynthProcessor.*` | Sol Synth 1 (8 voci) come `AudioProcessor`, lo stesso formato dei plugin. |
| `src/synth/SynthFx.*` | Gli effetti di Sol Synth dopo le voci: Age di TAPE, Chorus, Delay a tempo / ping-pong, Space (Room, Plate, Hall). |
| `src/synth/SynthArp.*` | L'arpeggiatore di Sol Synth (prima delle voci): modi, Rate, Octaves, Gate, Swing, HOLD, e DRILL (Chance, Ratchet, Leap, Accent). |
| `src/synth/SynthRender.*` | Render di Sol Synth: le note in un WAV (24 bit) con la coda, anche le variazioni; in Samples/Sol Synth. |
| `src/synth/SynthLibrary.*` | Il cassetto LIBRARY: i tuoi suoni (preset) e quelli di fabbrica, preferiti, rinomina, duplica, cestino. |
| `src/synth/SolSynthEditor.*` | Pannello del synth: forma d'onda e manopole. |
| `tests/*` | Test automatici: tempo (Transport, MidiSequencer), file di progetto, modifica delle note, clip, motore audio con più tracce (suono vero, senza scheda audio), registrazione con una tastiera simulata, linea del tempo. |

## Come sono collegati i pezzi

**MIDI (la tastiera)**
Tastiera (Alesis V25) → Linux → `MainComponent::handleIncomingMidiMessage` → `AudioEngine::addMidiMessage` → `MidiMessageCollector`
(una "cassetta delle lettere") → il motore audio la svuota a ogni blocco, alla posizione giusta.
Le note di prova del piano roll hanno una cassetta a parte: suonano, ma non vengono registrate.

**Audio (il motore, `AudioEngine::renderBlock`)**, a ogni blocco (la scheda audio lo chiede a `MainComponent`, che lo passa al motore):
1. ritira i messaggi MIDI dalla cassetta e li dà alla **traccia armata** (nessuna = la tastiera non suona);
   le note di prova del piano roll vanno alla traccia del clip aperto. Se nel frattempo la traccia cambia,
   quella di prima riceve il rilascio dei tasti tenuti;
2. `Transport::advance` divide il blocco in segmenti di tempo continuo (più di uno quando il loop riparte);
3. per ogni segmento e ogni traccia il suo `MidiSequencer` legge la copia delle note e aggiunge i messaggi MIDI;
4. il `SolSynthProcessor` di ogni traccia suona nel suo buffer, e i buffer si sommano;
5. `Metronome` aggiunge i click, al campione esatto del battito;
6. il risultato va alla scheda audio.

**Tracce e clip**
- Ogni traccia ha dei **clip**: blocchi di note con inizio e lunghezza. Il contenuto di un clip è un **giro**
  (`loopLength`, le note sono nel tempo del giro) che si ripete per tutta la lunghezza del clip: allungando
  un clip di 4 battute fino a 16 il giro suona 4 volte. `offset` dice da che punto del giro parte il clip
  (accorciandolo da sinistra). Le note fuori dal giro restano nel clip, nascoste.
- I clip di una traccia non si sovrappongono: un clip messo sopra altri li accorcia, li divide o li toglie.
- Nella vista tracce i clip si muovono liberi (Shift: ai sedicesimi). Nel piano roll la fine della zona colorata del righello
  (il giro) si trascina a battiti interi.
- I tasti Canc, Ctrl+D, Ctrl+C... valgono nella vista attiva (bordo blu): tracce = clip, piano roll = note.
- L'elenco delle tracce arriva al thread audio come copia immutabile; una traccia tolta (con il suo synth)
  viene liberata nel thread della finestra.
- Annulla vale per tutto il brano (`EditHistory`): ogni passo ricorda i clip delle tracce toccate
  (due, se un clip passa da una traccia all'altra).

**Registrazione (● Rec o tasto R)** — nella traccia armata; senza tracce armate Rec non parte e avvisa.
1. Da fermo il trasporto parte da −8 battiti: il metronomo conta 2 battute, anche se è spento.
   Mentre suona già, la registrazione parte subito.
2. Nel thread audio `AudioEngine::recordSegment` dà a ogni tasto, rilascio o pedale il suo battito
   "continuo" (non riparte da 0 a ogni giro del loop) e toglie il ritardo della scheda audio
   (un blocco più il ritardo d'uscita). Gli eventi vanno in una coda che non blocca mai il suono.
3. La finestra, 30 volte al secondo, chiama `AudioEngine::updateRecording`: `NoteRecorder` trasforma gli
   eventi in note e `ClipEditing::addRecordedNotes` le mette nella traccia scelta: dentro il clip che c'è
   in quel punto, oppure in un clip nuovo a battute intere. Piano roll e vista tracce sono bloccati.
4. Il primo tasto apre un solo passo di annullamento per tutta la registrazione.

**Interfaccia**
- `ArrangementView` sceglie la traccia e il clip aperto (`OpenClip`).
- `PianoRoll` modifica le note del clip aperto usando `NoteEditing`; le posizioni sono nel tempo del clip. Righello, tastierina e velocity sono
  componenti separati: leggono la stessa `TimelineView` (e `PitchRows`), così zoom e scorrimento restano allineati.
- `SolSynthEditor` cambia i parametri del `SolSynthProcessor` di una traccia (tramite `AudioProcessorValueTreeState`).
  Sta in una `SynthWindow` oppure nella pagina Strumento del pannello Dettaglio (mai in tutti e due insieme);
  Sol DAW fa da "programma ospite": chiudendo il pannello avvisa il synth
  (`editorBeingDeleted`), altrimenti il synth non ne crea un altro.
- I pulsanti in alto comandano `Transport` e `Metronome` dentro il motore.
- `ProjectManager` legge e sostituisce lo stato del motore (`captureProject` / `applyProject`), poi avvisa la finestra
  (`onProjectLoaded` aggiorna i pulsanti, `onTitleChanged` il titolo).

**Regole sui thread**
- Il thread audio non alloca memoria e non aspetta la finestra.
- Le note arrivano al thread audio come copia immutabile (`MidiTrack::getSnapshot`); le copie vecchie
  vengono liberate dal thread della finestra.
- BPM, loop e stato Play/Stop passano come valori atomici.

## Salvataggio

| Cosa | Dove | Formato |
|---|---|---|
| Brani | `~/Musica/Sol DAW/` | `.soldaw`: XML leggibile con numero di versione (oggi 4; i file delle versioni precedenti si aprono ancora) |
| Versione precedente | accanto al brano, `nome.soldaw.bak` | creata a ogni salvataggio |
| Salvataggio automatico | `~/Musica/Sol DAW/.autosave.soldaw` | ogni minuto, solo con modifiche non salvate; cancellato alla chiusura normale; al riavvio dopo un crash Sol DAW chiede se recuperarlo |
| Impostazioni del computer | `~/.config/SolDaw/SolDaw.settings` | scheda audio, ingressi MIDI attivi, ultimo brano aperto, casella Conteggio, altezza della vista tracce, pannello Dettaglio aperto e pagina |

Nel brano vengono salvati: BPM, loop (attivo e battute), metronomo, traccia scelta, traccia armata e, per ogni traccia,
nome, colore, clip (nome, inizio, lunghezza, offset, note) e parametri del suo Sol Synth. Non vengono salvati: selezione, cronologia di Annulla, zoom e
posizione della vista.

I file vengono scritti prima in un file temporaneo e poi sostituiti: un'interruzione a metà non
rovina il file esistente. I valori letti da un file vengono riportati nei limiti (BPM 20–300,
note 0–127 e così via); un file di una versione futura viene rifiutato.

Struttura del file:

```xml
<SolDawProject version="2" selectedTrack="0" armedTrack="0">
  <Transport bpm="120" loop="1" loopBeats="16" metronome="1"/>
  <Track name="Basso" colour="ff4fa3e0">
    <Clip name="" start="0" length="16" loopLength="4" offset="0">
      <Note pitch="36" start="0" length="0.25" velocity="100"/>
    </Clip>
    <Instrument type="SolSynth1"> ...parametri del synth... </Instrument>
  </Track>
</SolDawProject>
```

Un file della versione 1 (note direttamente nella traccia, un solo synth) diventa una traccia con un clip
che va dall'inizio alla fine della battuta dell'ultima nota.

## Comandi utili

```bash
# Compilare (app e test)
cmake --build ~/sol-daw/build -j"$(nproc)"

# Avviare l'app
~/sol-daw/build/SolDaw_artefacts/Release/"Sol DAW"

# Eseguire i test
~/sol-daw/build/SolDawTests_artefacts/Release/SolDawTests
```

## Stato e roadmap

Fatto:
1. Impostazioni audio/MIDI
2. Trasporto, BPM, metronomo
3. Sol Synth 1
4. a) Piano roll · b) Salvataggio e salvataggio automatico · modifica note (selezione, copia/incolla, annulla, velocity)
   · c) Registrazione dalla tastiera MIDI (conteggio di 2 battute, a strati nel loop, pedale)

   · 5a) Tracce e clip (motore, file, vista tracce, giro del clip, modifica dei clip), traccia armata,
   synth in finestra, aspetto nero e rosso, misure compatte, divisorio, pannello Dettaglio (Note, Strumento)

   · 3b) Tracker del clip (pagina del pannello Dettaglio): righe a passi, colonne con Nota, Vel, Ritardo e OFF,
   scrittura da tastiera del computer e MIDI, ogni clip si ricorda se aprirsi in Note o Tracker

   · Libreria 1a: colonna a sinistra regolabile e nascondibile, ricerca, Strumenti, Brani, Cartelle, Plugin (elenco)
   · Libreria 1b: preset del Sol Synth (salva, carica, trascina sulle tracce), file MIDI trascinati sulle tracce come clip
   · Mixer, consegna 1: canali (volume, pan, muto, solo, meter), Master, pagina Mixer, M/S nelle intestazioni, file versione 3
   · Mixer, consegna 2: tracce di ritorno A–D (`AudioEngine::ReturnTrack`), mandate prima o dopo il fader, canali larghi 84
   · Sampler, consegna 1 (Libreria fase 2): preascolto dei campioni nella Libreria
   · Sampler, consegna 2: Sol Sampler. Ogni traccia ha dentro Synth e Sampler e ne suona uno
     (`Track::instrumentKind`; tasto destro sul pulsante dello strumento per cambiarlo). Campioni, strumenti e
     preset vanno sulla traccia con doppio clic/Invio nella Libreria o trascinandoli; sostituire uno strumento
     già usato chiede conferma. File versione 4 (`<Instrument type="SolSampler1">`); preset in `Preset/Sol Sampler`
   · Sampler, consegna 3: modo Fette (una fetta per tasto dal C-3; l'OFF la ferma, "Fino alla fine" la fa suonare tutta), Dividi dai colpi
     con Sensibilità o in 4/8/16/32, linee spostabili (doppio clic aggiunge/toglie), "Crea clip dalle fette"
     (dopo l'ultimo clip della traccia, si apre nel Tracker). Le fette stanno nello stato (`slices="0 0.25 ..."`)
     Zoom della forma d'onda: − + Tutto, Ctrl+rotellina sul mouse, barretta sotto per scorrere; da vicino si
     disegnano i campioni veri (fino a 64 campioni in tutta la larghezza)
   · Tracker: M e S su ogni colonna (per clip: `Clip::mutedColumns` / `soloColumns`, nel file `mutedColumns="1"`);
     `MidiTrack::notesOnTimeline` salta le note delle colonne zitte; premendo M o S le note si fissano nella colonna
   · Sol Drum, consegna 1: 16 pad (dal C-2, posti General MIDI), 12 suoni 808 creati dal codice, M/S per pad,
     chiusura, Drive, kit in `Preset/Sol Drum`; il Tono funziona come un campione rallentato
   · Sol Drum, consegna 2: un campione su qualsiasi pad (trascinato dalla Libreria o "Carica campione..."),
     Svuota pad, Torna al suono 808; Inizio/Fine, zoom, Semitoni/Cent, Attacco, Al contrario; Decadimento "Tutto" =
     il campione suona intero. Nel kit: `pad3_sample="percorso"`, `pad0_empty="1"`. Nel Tracker, sulle tracce Sol Drum,
     il nome corto del pad (CAS, RUL... o le prime 3 lettere del file) al posto della nota
   · Menu, consegna 1: barra dei menu sopra il trasporto (File con Apri recenti, Importa file MIDI Ctrl+I, Esci Ctrl+Q;
     Modifica; Vista; Impostazioni → Audio e MIDI; Aiuto con Scorciatoie e Informazioni), Alt+F/M/V/I/A;
     Taglia/Copia/Incolla dei clip (si incolla sulla traccia scelta, all'inizio della battuta della linea di riproduzione)
   · Menu, consegna 2: la finestra Impostazioni (Audio, MIDI, Sol, Generale). Sol DAW usa HTTPS (`NEEDS_CURL`,
     `JUCE_USE_CURL=1` solo per l'app; libcurl era già installata). "Prova la chiave" provata da Franco: funziona.
     Da provare quando Franco ha la UMC404HD a casa: scelta della scheda, ingressi, Master su 3-4, ripiego.
   · Menu, consegna 3a: il manuale (immagine approvata il 26/11: spiegazione in alto nel riquadro, capitoli sotto),
     F1 sul capitolo di dove sei, ricerca, Indietro; capitoli Primi passi, Tracker, Sol Drum
   · Menu, consegna 3b: gli altri otto capitoli (Brani e salvataggio, Tracce e clip, Piano roll, Sol Synth,
     Sol Sampler, Mixer, Libreria, Impostazioni). Il manuale è completo per quello che Sol DAW fa oggi

   · Traccia di riferimento, consegna 1 (idea di Franco del 26/11, immagine approvata): pagina Riferimento,
     A/B in alto e Ctrl+R, punto della battuta 1, volume pareggiato in LUFS, "Usa come riferimento" nella Libreria,
     avviso se il file manca, capitolo del manuale
   · Traccia di riferimento, consegna 2: le misure, riferimento contro il tuo pezzo (tempo con "usa", tonalità
     stimata e la tua dalle note, stereo, dinamica, cinque fasce con la differenza in dB)
   · Sol, consegna 1 (il ponte): descrizione del brano per Sol, lettura delle proposte, finestra Sol (F2) con
     l'artista di riferimento e "Cosa vede Sol", capitolo del manuale
   · Sol, consegna 2 (la conversazione): chat con Claude Opus 5.5 nella finestra di Sol (testo man mano, Ferma,
     Ricomincia, copia), carattere di Sol, manuale dato a Sol, conversazione e spesa salvate nel brano
     (`<Sol artist spent><Conversation>`), spesa del mese che si azzera da sola (`solSpendMonthId`)
   · Sol, consegna 3 (le proposte): lo strumento `proponi_note` (input che arriva man mano, controllato da
     `parseProposal`; una proposta storta si fa correggere una volta da sola), riquadro della proposta con
     Ascolta (traccia provvisoria `AudioEngine::setSolPreview`, non salvata), Accetta (traccia nuova "Sol – …"
     con il suono di `SolBridge::soundFor`; le note sono un clip annullabile), Rifai, Rifiuta. Le decisioni
     vanno a Sol come `tool_result` (Accettata, Rifiutata, Da rifare, Lasciata, Non valida) con la domanda dopo
   · Converti in MIDI, consegna 1 (idea di Franco del 27/11, immagine approvata): un audio lasciato su una traccia
     (o aperto dalla Libreria) chiede "Cosa faccio con...?": Sol Sampler, oppure Converti in MIDI → Batteria
     (consigliata se sembra una batteria). `tempoOf` ora sente anche il battito al doppio (i charleston in levare
     non raddoppiano più il tempo). Provata da Franco su un loop synthwave: charleston e rullanti si fondevano;
     ora conta il "corpo" sotto i 1000 Hz con un confine trovato in ogni file, cassa+rullante insieme si
     riconosce, e le casse si rimettono sui battiti (`Result::shiftBeats`)
   · Converti in MIDI, consegna 2: la Melodia su Sol Synth, aperta nel piano roll. `AudioToMidi::melody`:
     altezza ogni 12 ms con YIN (a circa 22050 campioni al secondo, somme con la FFT: un brano di 3 minuti in
     2 secondi), da E1 a F#6; nota nuova quando l'altezza cambia (tre finestre), quando il suono tace o quando
     riparte con un colpo vero (energia almeno doppia: dentro una nota di basso `Onsets` sentirebbe colpi finti)
   · Converti in MIDI, consegna 3: l'Armonia (immagine approvata il 27/11). `AudioToMidi::harmony`: le note per
     nome in ogni battito (FFT 8192, 80–2500 Hz), l'accordo maggiore o minore più somigliante (sopra 0,6), un
     battito diverso tra due uguali si corregge, tre note nel rivolto più vicino al precedente. Il consiglio ora
     sceglie tra tre: Batteria se è rumore e quasi mai ha un'altezza (`Guess::periodic` < 0,65: un basso
     brillante sembrava rumore), Armonia se nei punti forti ci sono più note insieme (`Guess::polyphony`: YIN non
     trova un periodo, o ne trova uno senza la nota e la sua ottava), se no Melodia
   · Tracce audio, consegna 1 (immagine approvata il 28/11): "+ Audio" (Ctrl+Shift+T), `Track::isAudio`. Il clip
     audio è un `Clip` con `audioFile` e `audio` (il suono letto): spostare, accorciare (offset nel file), giro,
     dividere, duplicare e Annulla funzionano come per le note; si aggancia ai battiti. `MidiTrack` pubblica anche
     le `AudioRegion` per il thread audio; `AudioEngine::renderAudioClips` suona il file alla sua velocità (con
     l'interpolazione cubica di `AudioSample::valueAt`, 3 ms di dissolvenza ai bordi) dentro il canale della
     traccia. Un audio lasciato su una traccia audio diventa un clip senza domande; altrove la domanda ha
     "Mettilo su una traccia audio nuova". Il brano passa alla versione 5 (`kind="audio"`, `audio="Audio/x.wav"`)
   · Le finestre per aprire e salvare e le domande dentro Sol DAW (`FileDialogs`), vedi Punti da sistemare 8
   · Tracce audio, consegna 2 (immagine approvata il 28/11): Converti in audio (tasto destro sulla traccia MIDI:
     la traccia da sola prima del volume, WAV 32 bit nella cartella Audio, traccia audio subito sotto con colore,
     volume, pan e mandate uguali, `Track::bouncedFromId`, nel brano `bouncedFrom`; la traccia MIDI resta muta e
     spenta), Torna MIDI, File → Esporta audio (tutto con la coda o il loop esatto; un file o una traccia per
     file; WAV/FLAC/OGG; frequenza)
   · L'MP3 nell'esportazione: lo scrive il programma `lame` (installato da Franco il 28/11) con
     `juce::LAMEEncoderAudioFormat`, 320 kbps, al massimo 48 kHz; se `lame` manca la voce è spenta. Su Windows
     l'installer dovrà portarsi `lame.exe` (oggi `OfflineRender::lameProgram` lo cerca solo in /usr/bin e /usr/local/bin)
   · Esporta audio: la casella Nome (il nome del file; se c'è già, il secondo Esporta lo sostituisce)
   · Impostazioni → Audio: su Linux PipeWire tiene già le schede; aperta direttamente, la UMC404HD si apriva con 0
     ingressi. Se l'ingresso scelto non ha ingressi, Sol DAW passa da "PipeWire Sound Server" e lo scrive sotto
   · Tracce audio, consegna 3a (registrare): ogni traccia audio ha il suo ingresso (`Track::inputLeft/inputRight`,
     nel brano `input="1+2"` o `"3"`), il pallino (clic: solo questa; Ctrl+clic: anche questa — `clickArm`; la
     tastiera MIDI resta su una traccia sola, `armedTrackId`), l'ascolto dell'ingresso (`monitoring`, nel canale
     prima degli effetti) e il livello che entra nel meter dell'intestazione. `renderBlock (..., withInputs)` mette
     da parte gli ingressi (nel buffer della scheda, uno dopo l'altro: `setActiveInputs`) prima di svuotarlo. Rec
     apre un `AudioTake` per traccia; dopo Stop `collectRecordedAudio` aspetta che il thread audio lo lasci e la
     finestra mette il clip (annullabile). Ritardo = latenza d'ingresso + d'uscita dichiarate dalla scheda: da
     verificare con la UMC404HD (forse servirà una misura)
   · Mixer: ogni canale di traccia ha l'ingresso e il pallino (come nell'intestazione). Una traccia audio armata
     mostra nel meter quello che entra (`Track::inputLevels`, sinistra e destra), il riquadro verde da -15 a -10 dB
     (dove Franco registra) e il picco tenuto (`Track::inputPeak`, clic: azzera; si azzera anche quando la armi).
     Ogni canale (anche ritorni e Master) ha il picco in uscita sopra il volume (`MixerChannel::getPeak/resetPeak`):
     Franco leggeva "0.0 dB" del fader come livello. Armata, meter e picco sono il più forte fra ingresso e uscita
   · Trasforma in MIDI (tasto destro su una traccia audio): `MainComponent::trackToMidi` ascolta in sottofondo i
     clip della traccia con Converti in MIDI (Batteria senza spostare i colpi: `drums (..., alignToBeats = false)`;
     il tempo del file è quello del clip, `AudioToMidi::bpmOf`) e mette su una traccia MIDI nuova sotto un clip di
     note sopra ogni clip audio (`AudioToMidi::clipOver`: da offset, ripetute a ogni giro del file)
   · Tracce audio, consegna 3b: le take. `AudioTake::result` dà anche tutti i giri che coprono il clip
     (`Clip::takes`: punto nel file all'inizio del clip e lunghezza; `Clip::take` quello che suona; nel brano
     `takes="o:l o:l"` e `take`). `Clip::chooseTake` cambia giro tenendo l'accorciatura da sinistra. Frecce ‹ › nella
     fascia del nome del clip (verde chiaro) e l'elenco nel tasto destro, tutto annullabile (`changeOpenClip`)
   · Tracce audio, consegna 4 (editing): ogni traccia ha la sua altezza (`Track::height`, 36-240, si tira dal bordo
     sotto del nome; nel brano `height`); la forma d'onda sulla traccia è ingrandita in altezza (`AudioSample::loudest`,
     al massimo ×8) e più precisa (`peaks`: una colonna ogni 128 campioni). La pagina Audio (`AudioClipEditor`, la prima
     del pannello in basso su una traccia audio): tratto libero (Shift: a sedicesimi; chiesto da Franco), Dividi/Taglia/Copia/Incolla/Duplica/Elimina (senza tratto: tutto il clip)
     (`ClipEditing::pieceOf/removeRange`, gli appunti sono quelli della vista tracce), Al contrario (un file nuovo
     nella cartella Audio, `reversedAudio`), Normalizza (`normalizedGainDb`, il volume del clip), dissolvenze e volume
     del clip (`Clip::fadeIn/fadeOut/gainDb`, suonati da `AudioRegion::gainAt`, a curva seno; nel brano `gain`,
     `fadeIn`, `fadeOut`). Dividendo, dove si taglia la dissolvenza è zero e le take si perdono
   · Pagina Audio: la fascia del nome di un clip è la maniglia per spostarlo, libero (`ClipEditing::moveAudioClip`).
     Sulle tracce audio ora due clip si possono sovrapporre: nella parte in comune il primo ha `fadeOut` e il secondo
     `fadeIn` lunghi quanto la sovrapposizione (a seno: insieme tengono la potenza), disegnata in verde con le curve
     Nella vista tracce i clip audio si spostano e si accorciano liberi anche loro (Shift: a sedicesimi; `snapClip`)
   · Tracce audio, consegna 5 (time-stretching, `TimeStretch`): ogni clip audio ha il tempo del file (`Clip::fileBpm`:
     offset, giro e take sono battiti a quel tempo), `followTempo` e il modo (`stretchMode`: automatico, ritmo, melodico).
     Melodico = WSOLA (pezzettini di 50 ms, ±12 ms per combaciare; nei test intonazione entro 0,1 cent e volume uguale);
     Ritmo = un pezzo per colpo (Onsets): i primi 40 ms copiati com'erano, il resto WSOLA da 25 ms. Automatico =
     `AudioToMidi::guess`. La versione per il tempo del brano si calcola in sottofondo (`TimeStretch::Worker`, chiamato
     dal timer; 3 minuti in meno di un secondo) e `TimeStretch::played` la dà a suono, disegno, Normalizza e Al contrario;
     finché non c'è suona il file com'è. Prima di Esporta e Converti in audio `finishNow`. I loop dalla Libreria prendono
     il tempo stimato aggiustato ai battiti interi (`AudioClips::loopTempo`); i brani di prima ricavano `fileBpm` dal giro
   · Tracce gruppo: `AudioEngine::GroupTrack` (16 posti, come i ritorni: nome, colore, aperto, `MixerChannel`, effetti),
     `Track::group`. Le tracce di un gruppo sono sempre una dopo l'altra (`createGroup` / `setTrackGroup` le spostano);
     nel thread audio suonano nel buffer del gruppo, che fa mandate, volume e pan e va al Master. Solo: un gruppo in
     solo fa passare le sue tracce, una traccia in solo fa passare il suo gruppo. Vista tracce: una riga sopra le sue
     tracce (`groupStartingAt`, `groupTop`); chiuso, le sue tracce sono alte zero e la corsia mostra i loro clip in
     piccolo. Mixer: il canale del gruppo (`ChannelStrip::Kind::group`) dopo la sua ultima traccia. Nel brano
     `<Groups>` e `group` sulle tracce. Non è annullabile, come aggiungere un ritorno
   · Automazione: `AutomationLane` in `MidiTrack` (parametro, punti in battiti con valore 0-1 e `smooth`, `visible`,
     `writing`), pubblicata al thread audio come le note; Annulla la salva con i clip (`EditHistory::TrackClips::automation`).
     `Automation` (parametri di una traccia: volume, pan, mandate, manopole dello strumento "synth:id"...; lettura,
     scrittura, testo, passo per alzare). Il thread audio, mentre suona, applica ogni curva una volta per blocco (non
     quelle in scrittura). Vista tracce: corsie sotto la traccia, linea del colore della traccia (Franco ha chiesto il
     violetto della sua traccia), punti liberi, ↕ per spostare tutta la curva, tutto anche dal tasto destro;
     "Scrivi muovendo la manopola" registra dal timer della vista (un passo d'Annulla per giro di scrittura).
     Mixer: pallino verde sui controlli con una curva. Nel brano `<Automation parameter><Point beat value smooth/>`
   · Effetti, consegna 1: `EffectChain` (src/effects: lista della finestra pubblicata al thread audio come le note,
     effetti con un numero fisso per l'automazione "fx<numero>:parametro", accesi/spenti, pronti prima di entrare) su
     tracce, gruppi e ritorni; `SolEffect` (AudioProcessor stereo con APVTS) e `Effects` (tipi e nomi). Lo stile scelto
     da Franco da un'immagine: `FxLook` (fondo scuro, rosso, angoli tagliati, manopole con l'arco che brilla). Primo
     effetto: Utility (volume, pan, larghezza M/S, mono, fase, bassi al centro con Linkwitz-Riley sul lato e "tutto
     passa" sul centro, immagine dello stereo). Pagina Effetti (`EffectsView`) nel pannello in basso; nel Mixer i nomi
     corti sotto il nome del canale. Nel brano `<Effect type id on state>` (lo stato in base64)
   · L'accordatore (`TunerWindow`): `AudioEngine::setTuner` fa scrivere l'ingresso della traccia (mono) in un giro di
     memoria che la finestra legge 20 volte al secondo (`readTuner`, gli ultimi 0,25 s); l'altezza con lo YIN della
     melodia (`AudioToMidi::pitchNow`, entro 2 cent nei test da 41 a 880 Hz). La 430-450 Hz e "Silenzio mentre
     accordi" nelle impostazioni (`tunerReference`, `tunerSilent`)
   · Correzioni dell'1/12: il loop ha un inizio (`Transport::setLoopStart`, torna lì a fine giro; il registratore di
     note piega il tempo dentro `[inizio, fine)`; nel brano `loopStart`; "Esporta il loop" da inizio a fine) e i suoi
     bordi si trascinano sul righello (alla battuta, Shift al battito); "Nuova traccia MIDI / audio" nel tasto destro;
     i clip MIDI si muovono liberi come l'audio (Shift ai sedicesimi); un file MIDI con un altro tempo chiede se
     portare il brano a quel tempo (`MidiImport::readTempo`). Tocco synthwave: violetto (`SolColours::violet`) per
     la linea di ascolto con alone, il triangolino del punto di partenza, la traccia e il clip scelti, i meter
   · Effetti, consegna 2: il Compressor (`CompressorProcessor`, `CompressorEditor`): curva con knee morbido, Peak/RMS,
     Auto release (un rilascio lento che cresce con la compressione lunga, al massimo 6 dB oltre la curva), Color
     (tangente spostata = armoniche pari, più forte quando comprime), Mix parallelo, Auto gain (metà della riduzione a
     0 dB). Il pannello: meter IN/OUT con le freccette di Threshold e Output da trascinare, il cerchio violetto della
     riduzione, la storia di 4 s, la curva. Il sidechain (`effects/Sidechain.h`): l'effetto dice cosa vuole
     (`Sidechain::User::request`: canale e punto Pre FX / Post FX / Post fader), il motore a ogni blocco tiene da parte
     quei suoni (`SidechainTaps` di tracce, gruppi e ritorni), fa suonare prima le tracce sorgente e li passa alla
     catena nei canali 2 e 3 del buffer (come i plugin); una sorgente che suona dopo (un gruppo per una traccia) arriva
     con un blocco di ritardo. Nel cassetto a destra: sorgente (`Sidechain::listChoices`, la riempie `EffectsView`),
     punto, Listen, Gain, Mix, EQ (4 filtri, coefficienti senza memoria nuova nel thread audio) con la curva sopra lo
     spettro della sorgente. Nel brano la sorgente è la proprietà `sidechainSource` dello stato dell'effetto
   · Effetti, consegna 3 (2/12, dall'idea di Franco: due EQ con due modi di lavorare): i filtri in comune
     (`effects/EqFilters`: biquad in double, tagli a 12/24/48 dB con i Q di Butterworth), lo spettro (`SpectrumTap`
     nel thread audio, `EqLook::SpectrumView` nel pannello: FFT 4096, +4.5 dB per ottava, scia che svanisce) e il
     meter IN/OUT con la freccetta (ora `FxLook::Meter`, lo usa anche il Compressor). **EQ** (`EqProcessor`,
     `EqEditor`): 8 bande (tipo, Freq, Gain, Q, pendenza, dove: Stereo/L/R/Mid/Side), pulito; si aggiorna a pezzi di
     16 campioni con valori che scorrono e ogni banda si accende sfumando; Listen (`setListenBand`, non si salva) fa
     sentire la fascia di una banda. Nel pannello i pallini si trascinano, rotellina = Q, doppio clic sul vuoto = banda
     nuova, tasto destro = menu; banda scelta, scala e analizzatore sono proprietà dello stato (`selected`, `scale`,
     `analyzer`). **Channel EQ** (`ChannelEqProcessor`, `ChannelEqEditor`): Low cut 80 Hz (24 dB), Low shelf 100 Hz,
     Mid 120 Hz-7.5 kHz, High shelf 7 kHz, Output; curve adattive (`shelfQ`, `midQ`: il Q sale con il guadagno, gli
     shelf spinti fanno la "spalla" analogica)
   · Effetti, consegna 4 (2/12, il Reverb, prima parte; idea di Franco: aspetto come bx_aura, sostanza ispirata a
     Valhalla): `ReverbProcessor` è una rete di 8 linee (FDN) con il mescolamento di Hadamard, letture cubiche che si
     muovono (MOD, un LFO per linea), un allpass dentro ogni linea, gli shelf a un polo per i tempi di bassi e acuti
     (Low ×, High × con le loro frequenze: il guadagno di ogni linea viene dalla sua lunghezza e dal Decay). Davanti:
     Low cut/High cut, Pre-delay (Sync: la nota e il tempo del brano dal `AudioPlayHead`; il motore ne mette uno,
     `AudioEngine::SongPlayHead`, in `EffectChain::playHead`), prime riflessioni (prese fisse per modo), diffusione;
     in Bloom sei allpass lunghi. 7 modi (`ModeShape`: misure, diffusione, riflessioni, movimento, livello pareggiato
     a misura), Color (Now/80s/70s: passa-basso nel giro, più movimento, in 80s la grana a 12 bit), Shimmer (l'ottava
     sopra con due letture che corrono, nel giro), Freeze (niente perdite, niente suono nuovo). Cambiando modo la coda
     sfuma in 20 ms e si rifà tutto. Mix: fino a metà il suono originale resta pieno; su un ritorno il Mix parte al
     100 % (`EffectsView::showAddMenu`). Punti di partenza in `startingPoints()` (su un ritorno non toccano il Mix).
     Il pannello: lo schermo del modo nel violetto con il bagliore che segue la coda (`getTailLevel`), le particelle,
     le frecce; le caselle trascinabili `FxLook::ValueBox`. Costo: circa il 2 % di un core
   · Reverb, il cassetto (2/12): Drive (`ReverbProcessor::saturate`: Tape tanh, Tube tanh spostata, Fuzz ginocchio
     duro; dentro fino a +19 dB, fuori diviso per spinta^0.75; Pre sul suono che entra, Post sulla coda; poi un
     blocco della continua sotto i 4 Hz), Duck (inviluppo del suono che entra: da -45 a -15 dB la coda scende fino ad
     Amount, torna con Release), Gate (aperto sopra la soglia e per Hold, poi si chiude in 40 ms), la storia di 4 s
     (`getHistory`: coda, coda senza Duck e Gate, suono che entra) disegnata nel cassetto. Il cassetto si apre a destra
     come quello del Compressor (`drawerOpen` nello stato). Sui ritorni più effetti: "+ effect" fisso in alto a destra
     della pagina Effects (quello in fondo finiva fuori pagina dopo il Reverb), "Add an effect after this" nel menu di
     ogni effetto, tasto destro sul vuoto
   · Effetti, consegna 5 (3/12): il Delay (`DelayProcessor`, `DelayEditor`). Due linee (`effects/DelayLine.h`, ora in
     comune con il Reverb, con `AllpassLine`) lette in cubico; il tempo in ms o a nota (12 note: 1/16-1/2 dritte,
     puntate, terzine; dal `AudioPlayHead`), le testine scivolano quando cambia (Clean in 0.05 s, gli altri in 0.35 s).
     Nel giro: Low cut e High cut, il consumo (Wear: passa-basso da 18 kHz a 2 kHz), in Cloud quattro allpass, poi
     `tanh(spinta·x)/spinta` (un suono piccolo resta uguale: il Feedback è quello che dice; oltre il 100 % non
     esplode). Wow: onda lenta + deriva a caso, in Tape anche il tremolio a 6.5 Hz, in Analog un chorus e l'High cut
     fermo a 3.5 kHz. Mono, Stereo, Ping-pong (la sinistra riceve il suono e quello che torna da destra). Duck come nel
     Reverb, Freeze (niente perdite, niente suono nuovo). Su un ritorno il Mix parte al 100 %. Il pannello: le bobine
     che girano col tempo, il nastro con la testina, le ripetizioni sopra (L) e sotto (R)
   · Effetti, consegna 6 (3/12): il Limiter (`LimiterProcessor`, `LimiterEditor`; grafico ispirato all'immagine di
     K-Peak che ha mandato Franco). Gain → Saturate (clipper `tanh` verso il tetto, a 4x con `dsp::Oversampling` FIR,
     sempre nel percorso: latenza costante) → misura delle punte (True peak: il suono rifatto a 4x, ritardo misurato
     con un colpo in `prepareToPlay`) → per ogni lato il guadagno che serve, il minimo su lookahead+1 campioni
     (`SlidingMinimum`, coda monotona), la media su lookahead campioni (rampa che arriva in tempo: non supera mai),
     poi Release in dB (Auto: da 25 a 600 ms secondo quanto ha schiacciato in media su 1.5 s) e un ritardo del
     guadagno fino al lookahead più lungo (6 ms): `setLatencySamples` = saturazione + misura + 6 ms, uguale per ogni
     Attack. Link: ogni lato sente anche l'altro (× Link). In fondo una sicurezza (mai oltre il tetto). La loudness
     con `Loudness::Meter` (ora: media degli ultimi 30 pezzi da 100 ms; tutto: `Loudness::integrated`)
   · Il Master ha la sua catena di effetti (`AudioEngine::masterEffects`, prima del fader del Master; nel brano dentro
     `<Master>`; nel Mixer "+ effects" sotto il nome, `EffectsView::Kind::master`; i suoi effetti possono usare il
     sidechain). Il motore non compensa ancora i ritardi degli effetti (`getLatencySamples`): il Limiter va sul Master
   · Effetti, consegna 7 (3/12): la Saturation (`SaturationProcessor`, `SaturationEditor`; l'oblò dall'immagine di
     HEAT che ha mandato Franco). Low cut con un crossover Linkwitz-Riley (i bassi passano puliti), Color (inclinazione
     prima, metà al contrario dopo), Transistor alza i medi prima e li rimette dopo; la curva a 4x (`dsp::Oversampling`
     FIR, latenza dichiarata, il pulito per Mix e i bassi in ritardo uguale): Tube asimmetrica (sotto si piega prima e
     più in basso) con il punto di lavoro che segue l'inviluppo nella scala del suono spinto (le pari restano anche
     spingendo: simulato prima in Python), Tape `v/(1+|v|^1.3)^(1/1.3)` con gli attacchi ammorbiditi (inviluppo veloce
     sopra quello lento), Transistor ginocchio 4, Hard ginocchio 24; dopo: via la continua, Tape perde gli acuti e ha
     il rigonfiamento a 80 Hz, Tone, High cut; Auto gain dal rapporto delle medie dei quadrati (0.3 s).
     `harmonics()` calcola le armoniche della curva di adesso per il pannello
   · Effetti, consegna 8 (3/12): l'Auto Filter (`AutoFilterProcessor`, `AutoFilterEditor`; idee dall'immagine di
     Franco, "immediato a mano, ma con modulazioni ritmiche elaborate"). Filtro Cytomic SVF (trapezoidale, stabile
     anche se il taglio cambia a ogni campione) in 1-4 pezzi da 12 dB; Q di Butterworth, la risonanza alza solo
     l'ultimo pezzo e abbassa un po' il resto (`passGain`, come un analogico: al massimo non esplode); Band pass e
     Notch con la stessa Q su ogni pezzo. Warm: tanh all'ingresso di ogni pezzo e sullo stato della risonanza.
     Il taglio in ottave: Cutoff + LFO (±4 ottave, Spread sfasa la destra, Smooth) + Envelope (da -48 a 0 dB, 5
     ottave; anche dal sidechain, canali 2-3, `Sidechain::User`, la sorgente nello stato "envelopeSource") + Rhythm
     (16 parametri step1..16, Glide, Swing; passo alto = il Cutoff); poi Movement range e 1.5 ms contro gli scalini.
     Il tempo dal `PlayHead`: col brano che suona e Restart on play, LFO e Rhythm seguono la ppq; altrimenti un tempo
     proprio. Nessun ritardo (Mix allineato). Auto gain lento (1.5 s, da -12 a +9 dB: non annulla il ritmo).
     Per il pannello: `magnitudeDb` (la curva analogica, uguale a quella che si sente entro 0.2 dB), il taglio di
     adesso, il passo di adesso, 120 punti al secondo del taglio (la striscia MOVEMENT) e lo spettro (`SpectrumTap`)
   · Effetti, consegna 9 (4/12): il Chorus (`ChorusProcessor`, `ChorusEditor`; dalla descrizione di Franco: "spessore
     anche con impostazioni moderate, caldo analogico ma motore stereo moderno, in mono senza sorprese di fase").
     Fino a 8 voci su una linea per lato (cubica); ogni voce ha ritardo e velocità un po' diversi (spread fissi per
     carattere: Classic, Ensemble con il movimento veloce leggero, Deep con il movimento a caso che scivola, Vibrato
     con tutte le voci sul tempo della prima). Il pan di ogni voce tiene costante la somma (sinistra (1-p)/2, destra
     (1+p)/2): la somma in mono non dipende da Width e Motion (test: uguale campione per campione). Feedback da una
     voce sola (sempre stabile, tanh), Warmth (passa-basso e tanh prima della linea), Tone (shelf a 2.5 kHz), Low cut
     con un crossover LR 24 dB (i bassi restano asciutti anche con Mix 100). Mix come il Reverb (pulito e voci pieni
     a 50 %). Mono check non si salva. La correlazione (0.3 s) per la barra MONO
   · Effetti, consegna 10 (4/12): Phaser e Flanger, due effetti con lo stesso motore (Franco: "un motore comune di
     modulazione, due algoritmi DSP indipendenti, due interfacce dedicate"; la grafica dalle sue immagini: il numero
     grande e la forma dell'LFO disegnata). `SweepEffect` (la base): LFO (Sine, Triangle, Random che scivola; Sync con
     la battuta quando suona; Stereo = sfasamento della destra; Phase), Envelope sui quadrati (Attack/Release, da -48 a
     0 dB), Endless con tre copie sfasate di un terzo e pesi sin²/1.5 (la somma è costante), che entra ed esce in
     50 ms; Low cut (LR 24 dB, i bassi asciutti allineati al pulito), Warmth, Mix normalizzato (dg + wg), via la
     continua, Auto gain lento, correlazione, Mono check. Ogni effetto dà `valueFor` (controllo -> Hz o ms) e
     `processCore` (4 copie per lato: 0 LFO, 1-3 Endless). `PhaserProcessor`: 12 allpass del primo ordine, l'uscita
     dopo 2 x Notches (si passa dall'una all'altra in 30 ms), feedback con tanh e un campione di ritardo; la curva
     dello schermo è la stessa formula digitale. `FlangerProcessor`: una linea per copia (cubica), feedback tanh con
     Damp (passa-basso 20 kHz -> 1.5 kHz); Through zero: il pulito ritardato di 6 ms (dichiarati con
     `setLatencySamples`, solo quando è acceso), il ritardo della copia va da prima a dopo (attraversa lo zero).
     Il livello medio si tiene con sqrt (1 - fb²). `SweepEditor` è lo stesso pannello per tutti e due (`look()`)
   · Effetti, consegna 11 (4/12): Autopan e Tremolo, due effetti con lo stesso motore (Franco: "l'Autopan deve muovere
     il suono, il Tremolo farlo respirare"; immediati). `MotionEffect` (la base): quattro forme con Symmetry (la metà
     del giro si sposta), Sync con 16 note (terzine e puntati) e la battuta quando suona, Phase, Low keep (LR 24 dB:
     sotto resta com'è), Mix, Output, Mono check, correlazione, lo storico di quello che fa a 120 punti al secondo.
     `AutopanProcessor`: LFO o Pattern di 16 passi (step1..16, un passo = una nota), Smooth (da 1 ms a metà giro),
     il centro panato a potenza costante (sqrt2 cos/sin), i lati scalati da Width e stretti verso i bordi.
     `TremoloProcessor`: Vintage in dB (al massimo -24), Optical con la discesa lenta (20 ms + 0.12 giri), Hard
     (forma ripida, 1.5 ms), Chop (acceso per 0.5 + 0.45 Symmetry del giro, 0.7 ms); Stereo sfasa la destra.
     `MotionEditor` è lo stesso pannello per tutti e due (lo schermo mostra quattro giri, o tutto il Pattern)
   · Effetti, consegna 12 (5/12): il Gate (Franco: "non deve tagliare il suono quando non dovrebbe"). `GateProcessor`:
     il key (il suono stesso o un altro canale con `Sidechain::User`, stato "keySource") passa per Low cut e High cut
     (24 dB per ottava), poi il massimo degli ultimi 15 ms (una coda di candidati che scendono: le onde del basso non lo fanno
     ricadere) che cala in 3 ms. Gate e Duck: si apre sopra Threshold, si chiude sotto Threshold - Hysteresis dopo
     Hold; il guadagno viaggia in Attack o Release, salendo dritto in ampiezza (l'attacco resta pieno), scendendo
     dritto in dB (una coda vera); Soft = smoothstep. Expand: (ratio - 1) x la distanza sotto la soglia, ginocchio di
     6 dB con Soft, fino a Range, con Hold. Lookahead: il suono (non il key) in ritardo, dichiarato con
     `setLatencySamples`. Rhythm: 16 passi a tempo, il gate si apre solo su quelli accesi. `GateEditor`: lo schermo
     in dB con le due soglie da trascinare, la barra dello stato, i passi, la curva
   · Compensazione del ritardo degli effetti (5/12, la proposta dopo il Gate): `EffectChain::latencySamples` somma
     `getLatencySamples` degli effetti accesi; `AudioEngine::measureLatency`, a ogni blocco, trova il ritardo più
     lungo delle tracce (A), dei gruppi (B) e dei ritorni (C). Ogni traccia, dopo i suoi effetti, aspetta A meno il
     suo (`LatencyDelay`, 16384 campioni, scrive sempre); ogni gruppo B meno il suo; le tracce fuori dai gruppi
     (e l'anteprima di Sol) si sommano in `directBuffer`, che aspetta B; con i gruppi in `lateBuffer`, che aspetta
     C; le mandate delle tracce vanno in `trackSends` del ritorno e aspettano B (quelle dei gruppi no); ogni ritorno,
     dopo gli effetti, aspetta C meno il suo. Così ogni somma è allineata. Il totale (A + B + C + il Master) è
     `getLatencySamples`: il metronomo (ora reso in `clickBuffer`) lo aspetta, la registrazione lo toglie (note e
     audio), `OfflineSession` butta i primi campioni e il suono preso per "Converti in audio" aspetta il resto del
     mix (total - A). Il sidechain non è compensato (la sorgente dopo gli effetti arriva col suo ritardo)
   · Effetti, consegna 13 (5/12): il Drum Bus (Franco: "uno strumento di coesione e carattere, non un compressore
     con un nome diverso"). `DrumBusProcessor`: Punch, Body e Glue ascoltano tutti il suono che entra e i loro
     guadagni si moltiplicano (non si pestano i piedi). Punch e Body sentono il picco tenuto 12 ms (un suono fermo dà
     un livello fermo); Punch = veloce sopra lento nell'attacco (il lento lascia andare dopo), Body = lento sopra
     veloce nella coda (tutti e due saltano subito sull'attacco), al massimo ±12 dB, ammorbiditi 0.3 ms. Glue =
     `CompressorProcessor::reductionFor` con `glueFor` (soglia fino a -30 dB, ratio dalla metà al pieno, ginocchio
     più largo), Key HPF (24 dB/ott) su quello che ascolta, Auto release come il Compressor. Drive = le curve di
     `SaturationProcessor::shape` (Clean Tape, Punch Transistor, Vintage Tube) a 4 volte i campioni (latenza
     dichiarata, il dry del Mix allineato). Poi Vintage (alti a 15 kHz), Boom (campana su Boom tune), Air (shelf a
     9 kHz), Width (M/S, il lato sotto 120 Hz non si allarga), Auto gain (RMS su 1.5 s, fermo nel silenzio).
     `DrumBusEditor`: lo schermo in ampiezza (entra grigio, esce viola, la riduzione magenta, una tacca per colpo),
     IN/GR/OUT, PUNCH/BODY/DRIVE di adesso, GLUE con l'anello che pulsa a ogni colpo, il cassetto Advanced
   · Effetti, consegna 14 (5/12): il Lo-fi (Redux + Vinyl + Erosion in un solo effetto, Franco: "non una collezione
     di effetti separati"). `LofiProcessor`: i tre motori su un campione stereo alla volta, nell'ordine di "order"
     (6 permutazioni), ognuno acceso a parte e col suo Mix. Redux: orologio dei campioni tenuti (Jitter allunga a caso
     il prossimo), bit arrotondati (passo 2^(1-bit)); Crush porta bit e campioni da 24 bit / frequenza piena ai
     valori scelti (in scala logaritmica); Aliasing sfuma fra il tenuto crudo e il tenuto filtrato (Butterworth 8°
     ordine prima, 4° dopo, a 0.45 x i campioni). Vinyl: Wow (0.55 Hz, fino a 0.8 %) e Flutter (6.3 e 9.1 Hz, fino a
     0.2 %) come ritardo che ondeggia (Hermite, da 1 campione), Wear (tanh e passa-basso fino a 3 kHz), Age (passa-
     alto, medi su, alti giù, il lato x 0.3); dopo il Mix i rumori: fruscio (comune e diverso per lato con Stereo),
     crepitii (fino a 80/s, corti, derivata del rumore) e polvere (fino a 3/s, scura). Erosion: rumore White, Pink
     (Kellet), Digital (gradini a caso), Metallic (pettine a Freq) nel passa-banda Freq/Width (coefficienti ogni 32
     campioni, Mod li muove con un movimento a caso), normalizzato in volume, a grani con Texture a metà; Texture
     sfuma fra il rumore nel volume (Fine) e nel tempo (Rough, ritardo fino a 0.8 ms); Noise lo somma seguendo il
     suono. Dopo: Tone, Low cut e High cut (24 dB/ott), Mix, Auto gain (fermo nel silenzio), Output. Nessuna
     latenza. `LofiEditor`: lo schermo è la catena (tre schede con la luce, il disegno vivo e il riassunto; clic =
     sotto le sue manopole; le frecce cambiano l'ordine), il display dei punti di partenza (stato "startingPoint")
   · Effetti, consegna 15 (5/12): Pitch (Pitch Shift + Freq Shift + Ring Mod). `PitchShifter` (riusabile): Poly =
     phase vocoder a regioni (Laroche-Dolson): picchi sul centro L+R (basta essere più alti dei due vicini), regioni
     fino a metà strada, ogni regione si sposta di un numero intero di bin verso frequenza vera x ratio e ruota la
     fase (continua dalla fase sintetizzata della regione di prima, + hop x frequenza nuova; sugli attacchi, spettro
     nuovo E volume che sale x1.4, riparte dalla fase vera); la stessa rotazione per i due lati (immagine stereo).
     Formanti: l'inviluppo è la linea che unisce i picchi in dB, ammorbidita su 150 Hz (un seno o un accordo non hanno
     formanti: resta piatta); fattore inviluppo(j / formantRatio) / inviluppo(k). Quality: 1024/4, 2048/4, 2048/8,
     4096/8; ritardo = la finestra. Nota e formanti fermi: overlap-add puro (identico). Mono = PSOLA: YIN su una
     media ogni ~11 kHz, rifinito a campioni pieni con la parabola (60-1000 Hz); segni ogni periodo sul picco vicino
     (senza nota ogni 5 ms sul punto più forte); grani di Hann di due periodi, stretti di formantRatio, ogni periodo /
     ratio; ritardo 3.5 periodi massimi + 64. `Hilbert`: le due catene di Niemitalo (il ritardo di un campione sulla
     prima: 49 dB fra le bande). `PitchProcessor`: Freq Shift = I cos + Q sin, Feedback da 10 ms con tanh nel giro;
     Ring Mod = x (1 - depth + depth m), Balance sfuma verso una banda sola (analitico di x e di m), polyBLEP, Sync
     dalla posizione del brano, LFO sulla frequenza, Key da `Sidechain::User`. Routing Serial / Parallel (i rami
     aspettano il Pitch, poi la media) / Custom (6 ordini). Protezione: sopra -1 dB arrotonda fino a 0 dB.
     `PitchEditor`: le schede dei moduli, lo spettro prima e dopo (FFT 2048 nel pannello), PROTECT
   · Le note per gli effetti (5/12, per il Vocoder e il Resonator): `Sidechain::NotesUser` (notesTrack: un id di traccia,
     thisTrackNotes o noNotes) e `Sidechain::NotesSource`; lo slot della catena lo trova con dynamic_cast e
     `EffectChain::process` gli passa una copia (noteScratch) delle note della traccia chiesta (`AudioEngine::
     NotesLookup`: le midiBuffer delle tracce MIDI, già piene prima che suoni qualunque traccia) o di quelle della
     sua traccia (ownNotes). `AudioEngine::noteChoices` e `Sidechain::listNoteChoices` per la tendina "Notes from"
   · Effetti, consegna 16 (5/12): il Vocoder. `VocoderSynth`: 8 voci (Mono: una, con lo stack delle note e il
     Glide), 2 oscillatori polyBLEP x Unison 1-5 aperto in stereo, SVF passa-basso, ADSR, Drone (una nota quando non
     ce ne sono). `VocoderProcessor`: modulator = la traccia o Key; carrier = synth, la traccia o Key (se chiedono la
     stessa cosa vince il synth). Bande 8-32 log fra 100 Hz e 8 kHz, due biquad (Vintage uno), larghezza da Response
     e algoritmo; inviluppo raddrizzato x pi/2 con Attack/Release; il carrier diviso il suo inviluppo^whiten (per
     algoritmo); Sens = espansore sotto la soglia; Stereo = bande alternate L/R. Robotic/Robot: inviluppi tenuti
     25 volte al secondo, a gradini di 4 dB; Choir: guadagni lenti a caso per banda e il synth a 5 voci; Creative:
     bande al contrario e in ritardo (6 ms per banda); Spectral: STFT 1024/256, inviluppo della voce (log medio su
     140 Hz, Attack/Release per finestra) diviso quello del carrier (400 Hz), latenza 1024. Unvoiced: alto (4.5 kHz)
     contro corpo (700 Hz) -> il carrier verso il rumore; HF Thru: la voce sopra 6 kHz; Character (Bright, Nasal,
     Breath), Freeze, Pitch (trasporta il synth), Chorus e Reverb JUCE leggeri, Width, Mix (il pulito aspetta lo
     Spectral). `VocoderEditor`: lo schema a blocchi con i fili (puntini che scorrono), un clic sul blocco = sotto le
     sue manopole (il synth in due pagine)
   · Effetti, consegna 17 (5/12): il Resonator (Franco: "questi falli tu"). Tre modi. Strings: 5 corde
     Karplus-Strong (linea di N campioni + allpass di Thiran per la frazione + filtro (1-S) + S z^-1 da Bright,
     S tolto dal ritardo), g = 10^(-3 / (Decay f)), un tanh morbido nel giro; volume: 1 / sqrt(media sulle armoniche
     di 1 / (1 - g² |L|²) x 5). Pluck: inviluppo veloce / lento → solo gli attacchi eccitano. Body: fino a 24 modi
     (rapporti di Beam, Marimba 1:4:10, String, Membrane = zeri di Bessel, Plate (m² + 1.9 n²), Pipe dispari, Tube),
     ognuno un giro complesso z' = r e^(jw) z + g x; Material accorcia i modi alti, Hit = |sin(pi k h)|, Inharm
     = rapporto^(1 + 0.35 x); volume esatto per il rumore bianco: somma su tutte le coppie di ½ Re (1 / (1 - p q̄)
     + 1 / (1 - p q)). Spectral: FFT 2048 ogni 256 campioni (nessuna latenza dichiarata: è una coda che sboccia),
     ogni nota permessa (24-120) raccoglie l'energia con una campana larga Focus (almeno 0.75 punti di spettro), le
     bande contese si dividono; un oscillatore (rotazione complessa) per nota con l'ampiezza tenuta per Decay, Blur
     (attacco lento + vicine), Shimmer (ottava sopra), Freeze; recupero fino a +6 dB se le note coprono poco
     spettro. Note da una traccia (NotesUser come il Vocoder): le corde prendono le note tenute (una = Root), il
     corpo l'ultima, lo spettro le loro classi. Uscita: protezione sopra -1 dB, Width M/S, Mix, Output
   · Effetti, consegna 18 (5/12): l'Amp (amplificatore e cassa, progettati da me: "pensa a tutto tu"). A 4 volte i
     campioni (Oversampling FIR equiripple come Saturation e Drum Bus, latenza intera dichiarata, il pulito del Mix
     aspetta): taglio d'ingresso e bright del modello, 2 o 3 valvole (tanh spostata con la pendenza a zero rimessa a
     1, la storta alternata fra le valvole, fra una e l'altra un passa-basso a un polo e il blocco della continua),
     il volume rimesso a posto con il conto statico a 0.1 (Gain cambia la sporcizia, non il volume); Bass, Middle
     (con lo scoop del modello), Treble; il finale tanh spinto da Power con il sag (inviluppo 5/150 ms che abbassa
     la spinta) e Presence. Sette modelli in una tabella (`Voice`). La cassa senza IR: una fila di biquad per
     altoparlante (risonanza in basso, punte e buchi del cono, passa-basso a 24 dB), il microfono (Dynamic, Ribbon,
     Condenser), Position (shelf 2.5 kHz), Distance (shelf 200 Hz + tre riflessioni corte); il volume della cassa
     normalizzato fra 300 Hz e 2 kHz. `AmpEditor`: TUBES (la curva da -6 a +6 dB con il punto e la scia, IN, SAG,
     OUT) e CABINET con il microfono da trascinare
   · Il menu "+ effect" per famiglia (5/12, Franco): `Effects::Kind::category` e `Effects::categories()` (EQ &
     Filter, Dynamics, Distortion & Amp, Modulation, Reverb & Delay, Pitch & Voice, Utility); `EffectsView::addMenu`
     fa un sottomenu per famiglia (una famiglia di un effetto solo sta nel menu). "Duplicate track" (tasto destro sul
     nome, anche per più tracce scelte): `AudioEngine::duplicateTrack` copia clip (numeri nuovi), automazione,
     strumento (`applyInstrument`, lo stesso dell'apertura del brano), canale, effetti con gli stessi numeri (così
     l'automazione li ritrova), gruppo e altezza; la copia va subito sotto e si chiama "... copy"
   · Revisione del Reverb (5/12, Franco: "un po' metallico"). Misurato: nella coda di Room, Chamber e Plate le punte
     fini dello spettro restavano ferme (correlazione fra due finestre di 0.68 s, 1-6 kHz: 0.12-0.14; picchi 20 dB
     sopra la media). Causa principale: il movimento delle linee troppo piccolo rispetto alla distanza fra le
     risonanze. Ora: 16 linee (Hadamard 16) lunghe un numero primo di campioni, sparse a passi proporzionali fra la
     più corta e la più lunga del modo; due LFO per linea (passo sparso con il rapporto aureo + uno 0.37 volte più
     lento), la stessa profondità per tutte; modulationMs dei modi circa 2.5 volte (Room 1.0, Chamber 1.1, Plate 0.9,
     Hall e Shimmer 1.2, Bloom 1.0): la coda stona di 2-3 cent. Dopo: 0.01-0.06, picchi 14-17 dB; un test lo controlla
   · La struttura del brano (5/12, Franco: "prima di metterla si deve selezionare lo stile"). `SongStructure`: gli
     stili (Song, Electronic, Hip-hop, Free) con le loro parti e i loro modelli (13, Synthwave sia cantata sia strumentale), i ruoli e i colori (punta,
     racconto, salita, contrasto, cornice), `Structure` (parti a battute intere, in ordine, mai sovrapposte: add,
     move, setStart, setEnd, duplicate, remove; displayName numera quelle che tornano), describe per Sol. Sta in
     `AudioEngine::structure` (solo finestra), in `ProjectData` e nel file (<Structure visible style><Part start bars
     kind name colour/>, si scrive solo se usata; le parti sovrapposte si sistemano leggendo). `StructureLane`: la
     corsia sotto il righello (24 px, a sinistra STRUCTURE e lo stile), blocchi con gli angoli tagliati, trascinare
     centro e bordi (battute intere), doppio clic = loop, i menu; si apre dal tasto destro sul righello. SolBridge la
     mette nel testo del brano ("SONG STRUCTURE")
   · L'automazione di gruppi, ritorni e Master (6/12). `Automation::Target` (canale, catena di effetti, lo
     strumento solo per le tracce, il pan, quante mandate): parametersOf/read/apply/text/applyAll lavorano su un Target;
     le funzioni per traccia sono involucri. Le corsie di gruppi, ritorni e Master stanno in un `MidiTrack` senza clip
     (`GroupTrack::lanes`, `ReturnTrack::lanes`, `AudioEngine::masterLanes`) con un numero negativo (-100-g, -200-r,
     -300): `findLanes` li ritrova, anche per l'Annulla. Il thread audio le applica a inizio blocco come quelle delle
     tracce. Nel file: <Automation> dentro <Group>, <Return>, <Master>. `ArrangementView`: "proprietari" delle corsie
     (traccia = il suo numero, gruppo 1000+g, ritorno 2000+r, Master 3000) con lanesOf/targetOf/ownerOfLanes; i gruppi
     hanno le corsie sotto la loro riga, ritorni e Master una fascia in fondo (riga col nome + corsie) che c'è solo se
     hanno una corsia visibile. Mixer: tasto destro su Master, ritorno o gruppo → Automation; i pallini verdi anche lì
   · Sol Drum (6/12, Franco): Instrument nel menu della traccia (onChooseInstrument → withInstrument). Ogni pad ha
     "fadeOut" (campioni: la sfumatura prima della Fine, almeno i 2 ms di prima) e "release" (al massimo "One shot",
     il comportamento di prima; più corto: la nota spenta fa partire la stessa discesa del choke, lunga Release, anche
     sugli 808). "attack" si chiama Fade in. Nella forma d'onda le maniglie rosse di Fade in e Fade out (sotto
     l'etichetta Start): la distanza dalla loro estremità, nel verso in cui suona, diventa secondi (con il Tono)
   · Vista tracce (6/12): `TimelineView::minimumZoom` (la vista tracce fino a 0.5 pixel per battito), trascinare sul
     righello = zoom (su e giù, attorno al punto preso) e scorrimento (`TimelineRuler::onDragView`), "Show the whole
     song". Struttura: `Section::notes`, un clic sul blocco (dopo il tempo del doppio clic, che resta il loop) apre un
     CallOutBox con il foglietto degli appunti; ✎ sulle parti con appunti; nel file l'attributo notes; Sol li legge.
     Pagina Strumento: in cima la riga Sol Synth / Sol Sampler / Sol Drum (onChooseInstrument → withInstrument); il
     pannello si rifà anche quando cambia lo strumento della stessa traccia (dockedKind)
   · Sol Sequencer, fase 1 (6/12, Franco: "a me i sequencer piacciono con i quadratini"). `Steps` (StepSequencer.h):
     State con 8 Pattern (1-64 step, Hit = step, nota, velocity, gate in parti dello step, chance), Rate (1/4-1/32,
     terzine), swing (step dispari in ritardo, non sulle terzine), tonica e scala (11; `changeScale` porta le note
     nella scala nuova per grado), righe spente/sole, seme. `collect` dà le note che partono in un tratto di battiti:
     il pattern gira dalla battuta 1 (step assoluto n, n % step); Chance con un hash di seme, n e nota, quindi lo
     stesso brano suona sempre uguale (anche l'esportazione). `StepSequencer` in ogni Track: lo stato (finestra,
     Annulla/Ripeti suo, 100 passi) pubblicato con atomic_store come le note; nel thread audio un MidiSequencer suo
     fa note-on/off (stesso codice dei clip), dopo i clip, nello stesso midiBuffer. Brano: `<Sequencer>` dentro
     `<Track>` (solo se toccato), duplicateTrack lo copia, Sol lo legge. `SequencerView` = pagina Sequencer del
     pannello Dettaglio: vista Drum (i 16 pad, colori dal nome) o Notes (le note della scala + quelle accese fuori
     scala, in grigio), modi Note/Velocity/Gate/Chance, pagine da 16 con Follow, colonna che suona in viola, menu col
     tasto destro su quadratino, riga e lettera del pattern. Prossime fasi: ratchet, nudge, accordi/mono, catena dei
     pattern; Generate, Variation, Evolution; Print to timeline e note ad altre tracce; MIDI Out
   · Sol Sequencer, fase 2 (7/12). Hit: repeats (1-8, lo step in colpi uguali, gate su ogni pezzo) e nudge (±0.5
     step); nel file due numeri in più per quadratino (i brani della fase 1 si aprono uguali). Voice: Poly, Mono (il
     più alto dello step; scrivendo, la nota nuova toglie le altre della colonna), Chord (`chordTones`: scale di 7 note
     a terze della scala, le altre terza minore/maggiore dalla scala; Triad, Seventh, Fifth, Octave). Chain (fino a
     16): `locate` porta lo step assoluto n al pattern della catena e al suo step (ogni pattern suona tutti i suoi
     step); `positionAt` per la pagina. `collect` guarda 2 step prima e 1 dopo (nudge, swing, repeat). Pagina: modi
     Repeat e Nudge (Nudge si trascina di lato), contorni delle note dell'accordo, Chain nella testa (lettera viola =
     quello che suona; Follow porta la griglia al pattern che suona), Voice in basso. In ogni modo un clic secco
     accende o spegne, trascinare cambia il valore (Franco: spegnere con il menu "alquanto scomodo")
   · Sol Sequencer, fase 3 (7/12). Evolution (State::evolution): ogni everyBars battute una generazione, dopo
     "generations" torna all'originale. `evolve` le calcola tutte nel thread della finestra a ogni setState (il
     thread audio legge Snapshot = stato + generazioni); ogni generazione parte dalla precedente: changes =
     amount × metà dei quadratini, poi `revertOne` finché la distanza dall'originale supera (1 - identity) × quadratini.
     Cambiamenti (`mutateOnce`, mai sui pinned): un gradino della scala (non con Sol Drum: `setDrumKit` da
     setInstrument/applyInstrument), velocity ±15-35, ritmo (±1 step, un colpo leggero, uno tolto), repeat. Seme +
     generazione + pattern = sempre uguale. Hit::pinned (":pin" nel file). `generateDrums` (7 stili, i pad dal nome
     con un posto di riserva) e `generateLine` (5 linee nella scala, accordi i-VI-III-VII a battute), `vary` (Light,
     Strong, Fill: rullata sulla riga del rullante = quella con più colpi sul 2 e 4). Pagina: fascia viola, la griglia
     mostra la generazione che suona (contorni magenta), chiodo bianco/viola, Clear e Reset; le fasce in basso vanno
     a capo quando la pagina è stretta (Libreria aperta), senza titolo e poi con i modi in un menu. Misurato il tempo
     (Franco: "leggero fuori tempo"): esatto al campione; era il Techno con Chance sui sedicesimi, ora fissi
   · Sol Sequencer, fase 4 (7/12, Franco: la stampa "deve essere opzionale"). Print…: una finestrella (AlertWindow con
     PrintChoices) chiede il tratto: il loop, un giro completo (`cycleBeats`: mcm in ventiquattresimi di battito fra
     la catena e il ciclo di Evolution, a battute intere, al massimo 256) o da battuta per battute; `printClip` usa
     collect con le generazioni (quello che si sente; le righe spente no) e mette la clip dove suonano le note.
     MainComponent la mette con EditHistory (Ctrl+Z) e placeClip, o su una copia della traccia (duplicateTrack senza
     clip, automazione e sequencer); "spegni dopo" con l'Annulla del sequencer. Also plays: State::alsoPlays (numeri
     delle tracce; nel file la posizione, convertita in captureProject/applyProject), fino a 8; nel thread audio un
     MidiSequencer per traccia di destinazione (FindBuffer = dal numero il midiBuffer), e cambiando destinazione le
     note della vecchia si spengono; gli allNotesOff del sequencer dopo che tutti i midiBuffer sono stati svuotati
   · Compressor, il pumping (7/12, Franco: "schiaccia il basso ma lo fa risalire quasi subito, il release serve a ben
     poco"). Misurato con una cassa nel sidechain: il rilascio a un polo in dB scattava su subito e poi si trascinava, i
     Release lunghi non tornavano mai su, l'Auto release teneva giù 1.5-3 dB fra i colpi. Ora il rilascio passa da due
     stadi uguali (Release/5 l'uno, il secondo segue subito in giù): resta giù, poi risale morbido, al 96% in Release
     (la "bolla"); l'Auto release tiene al più min(6, 3 × la curva) oltre la curva, quindi niente quando il suono smette.
     Preset degli effetti: `EffectPresets` (di fabbrica nel codice dell'effetto, i miei in Preset/Effects/<nome>, solo
     i PARAM: la sorgente del sidechain resta; il nome nello stato, "presetName"); il Compressor ne ha 9 e il pulsante
     nella barra del Sidechain. `SynthPresets::saveWithDialog` dice il nome salvato (onSaved)
   · La traccia video, fase 1 (8/12, Franco: "grafica più figa, questa è troppo giocattolosa"; FFmpeg "la strada
     pulita"). `Video` (Video.h): FFmpeg NON è dentro Sol DAW e non si collega alle sue librerie: si cercano i
     programmi ffmpeg/ffprobe nel PATH e si lanciano a parte (licenze: vedi la memoria distribution-licensing); se
     mancano, `showMissingWindow` (il comando apt/brew da copiare, ffmpeg.org, Check again). `probe` legge il JSON di
     ffprobe (avg_frame_rate, il primo video che non è una copertina). `Preparation` (thread): 1) la copia leggera,
     un JPEG alto 360 per fotogramma, a ritmo costante (-fps_mode cfr -r fps), con la barra da -progress; 2) i tagli
     di scena (select gt(scene,0.3) + showinfo) sui JPEG; info.xml done="1". Cartella: ~/Musica/Sol DAW/Video
     cache/<nome>-<hash di percorso, grandezza, data>, così riaprendo è già pronta. Il fotogramma 0 sta a
     startSeconds del brano (in secondi: cambiando il BPM le immagini restano). `Thumbnails`: i JPEG caricati e
     rimpiccioliti da un thread, al più 400 in memoria. `PictureLane` sotto la struttura: header PICTURE, la
     pellicola a slot della forma del video, i CUT in ambra, trascinare = spostare l'inizio (Shift al battito).
     Nel brano `<Picture file start visible width height fps duration audio codec cuts>`; Sol lo legge
   · La traccia video, fase 2 (8/12): `VideoMonitor` in `VideoMonitorWindow` (DocumentWindow, ridimensionabile,
     posto e Top nelle impostazioni). Timer a 60 Hz: il punto del brano dal Transport (anche fermo: il cue), meno il
     ritardo d'uscita della scheda (getOutputLatencyInSamples + blocco) mentre suona; `Picture::frameAt`; i
     fotogrammi dalla copia leggera con un Thumbnails alto 360 da 48 immagini, chiedendo anche i 6 dopo (al contrario:
     prima quello di adesso). L'ultimo arrivato resta finché c'è il nuovo. Fit/Fill, Guides (90% e 80%), timecode
     con alone, F, BAR. Si apre dal doppio clic sulla pellicola, dai menu della corsia e del righello, da View
   · La traccia video, fase 3 (8/12): l'audio del video come guida: `Video::extractAudio` (WAV 48 kHz stereo 16 bit,
     audio.wav nella copia leggera, scritto prima come audio-part.wav), letto come AudioSample in un thread; la vista
     tracce fa una traccia audio "Picture audio" con la clip `Video::guideClipName`, followTempo false. La corsia la
     ritrova per nome (non per file: salvando il brano il WAV può essere copiato nella cartella Audio) e la riallinea
     (`alignGuide`: inizio, lunghezza, fileBpm, offset 0) quando cambiano il BPM o l'inizio del video, dal suo timer.
     Timecode sul righello: `TimelineRuler::timecodeAt`, ogni tante battute (almeno 120 punti), i numeri coperti si
     saltano; il video (con il meno prima dell'inizio) o i minuti del brano; `Picture::timecodeRuler` nel brano anche
     senza video
   · La traccia video, fasi 4 e 5 (8/12). Esportazione (`VideoExport`): il motore suona di nascosto il brano
     dall'inizio (note tenute e code) alla fine del video in un WAV 48 kHz 24 bit, poi FFmpeg: senza montaggio
     `muxArguments` (-c:v copy, -ss sul mix, AAC 320 / Opus per webm / PCM 24 bit, +faststart, -t durata), con il
     montaggio `editArguments` (nero sotto, ogni pezzo trim + fade in trasparenza + setpts al suo posto, overlay
     uno sopra l'altro; libx264 crf 17, o mpeg4). Si esporta quello che si sente: la guida c'è se accesa (Franco:
     "si sente solo l'audio della musica"; la casella per toglierla all'inizio non è spuntata). Montaggio leggero:
     `Picture::pieces` (in, out, at, fadeIn, fadeOut; vuoto = il video intero), `tidy` (un pezzo intero e pulito
     torna "il video intero", così l'esportazione copia), `layersAt` (al più 3 strati con opacità: fade dal/al nero
     e dissolvenza incrociata = un pezzo che comincia sopra quello prima, `effectiveFadeIn`). Corsia: pellicola
     continua (Franco: niente righe fra i fotogrammi), altezza da tirare dal bordo in basso (`laneHeight` nel
     brano, i fotogrammi si ricaricano alla misura nuova), pezzi con bordi da accorciare, quadratini dei fade, X
     viola, barretta degli attrezzi (forbice, fade, dissolvenza, cestino, Annulla, Ripeti, MONITOR; sul pezzo
     scelto o sotto la linea di ascolto), Annulla/Ripeti propri. La guida diventa una clip per pezzo (offset,
     dissolvenze uguali). Il MONITOR disegna gli strati
   · Tre comodità (8/12, Franco, usandola davvero). Accanto a Play `SkipButton` |◀ e ▶| (anche Home/End e il menu
     del righello): `ArrangementView::goToStart` (cue a 0) e `goToEnd` (fine dell'ultimo clip o del video,
     `songEndBeat`), la vista scorre fin lì. Più tracce insieme: `clipGroup` (traccia, clip) accanto al clip aperto;
     un clic su un clip di una traccia scelta prende i clip che suonano nello stesso tempo sulle altre tracce scelte
     (`ClipEditing::overlapping`), il rettangolo trascinato sul vuoto (`selectArea`; Franco: "è più facile usare il
     mouse") prende i clip che tocca e ne fa scegliere le tracce, Ctrl+clic aggiunge o toglie, "Select from here to the end" (`startingFrom`).
     Trascinando un clip del gruppo `dragGroup` sposta tutti dello stesso tanto (`moveClips`, con Ctrl le copie) o
     sposta lo stesso bordo (`trimClips`); Ctrl+E divide al cursore tutte le tracce scelte (`splitAt`); Canc toglie
     il gruppo; un solo passo di Annulla. Effetti: copia e incolla (`EffectsView::copied`, tipo + acceso + stato di
     `getStateInformation`), un effetto o tutta la catena; "Paste" in cima a "+ effect", "Paste the settings here"
     su un effetto dello stesso tipo (stesso numero: l'automazione resta)
   · La velocità dei pezzi del video (8/12, Franco: "velocità per pezzo", non una curva). `Video::Piece::speed`
     (0.1-4) e `guideAudio`: `length()` è sul brano ((out - in) / speed), `sourceAt` porta dal brano al file
     (`layersAt`, fotogrammi della corsia, tagli di scena, split al fotogramma del file, bordi, dissolvenze).
     Corsia: etichetta "50%", menu Speed (e il contachilometri nella barretta), Alt + bordo destro stira. La guida
     del pezzo: fileBpm = bpm / speed e followTempo (il time-stretch la allunga, stessa intonazione), o niente clip.
     FFmpeg: setpts=(PTS-STARTPTS)/speed + fps, o minterpolate con "Smooth slow motion" nell'esportazione
   · L'automazione del tempo, fase 1 (8/12, Franco: "non deve interferire assolutamente col tempo della traccia
     video"). `TempoMap`: punti (battito, BPM, ramp), il primo al battito 0; salto o rampa (BPM dritti per battito,
     secondi = 60/k·ln). `Transport` tiene la mappa (atomic_load, le vecchie in retiredTempo), `getBpm()` è il tempo
     di adesso, `setBpm` senza cambi mette il tempo, con i cambi sposta tutta la linea; `advance` fa i battiti del
     blocco dai secondi (velocità media nel blocco). Clip audio: partono al loro battito e suonano in secondi da lì,
     offset e giro al tempo dove cominciano (`renderAudioClips`, forma d'onda, linee del giro, `AudioTake::result`,
     `makeClip (..., TempoMap)` lungo quanto il file); i loop che seguono il tempo si stirano al tempo del loro inizio
     (`TimeStretch::ratioFor`). Video: tutte le conversioni con secondsAt/beatAt (corsia, guida, MONITOR,
     esportazione, timecode, Sol). Riferimento: secondi del segmento. Corsia `TempoLane` (in fondo, sotto le tracce: Franco, "sopra confonde col video"): clic,
     trascina punto o linea, doppio clic toglie il punto, menu, Annulla suo; i punti nuovi sono rampe (Franco: "è a scala"), il salto
     nel menu; l'altezza si tira dal bordo in alto (tempoLaneHeight); casella BPM con AUTO e il tasto destro. Nel brano:
     <TempoChange> dentro <Transport>. Fase 3 (da fare): una battuta su un taglio del video
   · L'automazione del tempo, fase 2 (13/12). Un clip audio che segue il tempo sopra un cambio
     (`TempoMap::changesBetween`) è rifatto tutto lungo la curva in sottofondo (`TimeStretch::alongCurve`: un giro del
     loop alla volta; melodic = WSOLA con `inputAt` che segue la curva, rhythm = ogni colpo `placeHits` sul suo battito),
     una versione per clip e per curva (chiave `curveKeyOf`, `Store::curves`, `wantedCurves` per saltare i posti già
     lasciati trascinando). `audioRegionOf` la legge dall'inizio senza giri (offset 0, loopLength 0); finché non c'è,
     suona come prima ("fitting to tempo..."). File MIDI: `MidiImport::tempoChangesOf` (le scalette fitte tornano
     rampe), "Take the file's tempo changes" (`placedTempo`); `MidiExport` (File → Export MIDI, clip → Export clip as
     MIDI): 960 tick, traccia del tempo con le rampe a scalini di 1/8 di battito lunghi quanto il loro tratto
   · I template dei generi (13/12, File → New from template). `SongTemplates`: 15 ricette (Synthwave, Outrun,
     Darksynth, Techno, Acid techno, Industrial, Minimal, House, Deep house, UK garage, Drum and bass, Trance, Electro,
     Lo-fi hip-hop, IDM): tempo, swing, scala, modello della STRUCTURE, ritorni A Reverb e B Delay, Limiter "Safety" sul
     Master, e per ogni traccia un kit pronto di Sol Drum o un suono di fabbrica di Sol Synth, uno stile di Generate,
     volume (-4 dB di margine), mandate, effetti sui loro punti di partenza, lead muto, Evolution. `make` costruisce un
     ProjectData; `ProjectManager::newFromTemplate` lo apre come brano non salvato. Solo suoni interni (distribuibile).
     Le raccolte di preset (`SynthPresets::collections`): sottocartelle di Preset/<strumento> come sottomenu in Load kit
     e gruppi nella Libreria (i 127 kit dei campioni scaricati da Franco, solo suoi)
   · Sol Drum, i kit (9/12, Franco: "una base bisogna darla in dotazione", per i template di genere). `DrumSounds`:
     79 suoni in 7 macchine (808, 606, 707, 909, Electro, Synthwave, Drum and bass), tutti dal codice. I 12 della
     808 di sempre restano in DrumVoice (classic); gli altri sono `Recipe` (tono che scende, secondo tono, rumore
     filtrato h/b/l, metallo delle sei quadre più alte, schiocco, mani, gate), Sound::synth in DrumVoice
     (`nextFromRecipe`); la quarta manopola muove un ingrediente (Recipe::Knob). 7 kit già pronti, tutti con la
     disposizione GM dei pad (i pattern del Sequencer suonano giusti); i 4 pad vuoti della 808 ora hanno conga e
     maracas. Ogni pad ha il suo `builtIn` (PadSources, "pad3_sound" nello stato se non è quello della 808):
     `setPadSound` (menu Sound del pad, per macchina), `loadReadyKit` (tutto come nuovo, Decay e chiusura del suono),
     "Back to its sound". Load kit: kit pronti, i tuoi, "Load a kit file...". Consegna 2: Start/End/Fade out anche
     sui suoni fatti dal codice, frazioni del colpo intero (`naturalLength`: il più lungo degli inviluppi fino a -66 dB,
     o il gate): `applyTrim` salta avanti fino all'Inizio (al massimo 2 s) e spegne alla Fine sfumando; PadView li
     disegna sulla forma del colpo intero (senza zoom)
   · Sol Drum ENGINE, consegna 1 (9/12, Franco: "un pulsante che ogni tanto luccica... sbam! Motore di sintesi").
     La ricetta (`DrumSounds::Recipe`) cresce: forme d'onda di Tone 1 e 2, Tone 2 con il suo tempo, FM (Tone 2 muove
     la fase di Tone 1) e ring, colore del rumore (un polo: scuro passa-basso fino a 150 Hz, brillante passa-alto fino a
     10 kHz) e Digital (tenuto 8 campioni), Click intonato, filtro di tutto il suono con inviluppo (ricalcolato ogni 16
     campioni), Drive e Crush finali; `decay` di riferimento: il Decay del pad allunga anche i tempi propri. I 79 suoni
     restano identici (misurati prima e dopo). `DrumSounds::Custom` (ricetta + nome) sta sul pad (PadSources::custom,
     vince su builtIn; nello stato come <SolDrumSound pad=..>), in libreria (.soldrumsound in Preset/Sol Drum/Sounds,
     menu Sound → Mine). `customFrom`: ogni suono è un punto di partenza (le 12 della 808 con una ricetta simile).
     `DrumEngineView` (finestra DrumEngineWindow, sempre sopra, ridimensionabile): display con alone viola e scie,
     4 strati con la lucina, catena Hands/Filter/Drive/Out; dal vivo sul pad solo dal primo cambio; Undo all
     (stato del kit all'apertura), Save sound. ENGINE nel pannello: `EngineButton` con il riflesso ogni 7 s
   · Sol Drum ENGINE, il wavetable (10/12, Franco: "vuoi mettere se lo trasformiamo anche in un drum synth"; la
     versione da batteria, senza editor). `DrumWavetables`: 8 tabelle create dal codice (Analog, Pulse, Vocal, Metal,
     Bell, Digital, Glass, Grit), 16 forme ciascuna, fatte armonica per armonica (fino a 256) con 9 versioni a
     sempre meno armoniche: si legge quella che sta sotto 0.45 × frequenza di campionamento (niente aliasing);
     preparate una volta in SolDrumProcessor (il thread audio le legge soltanto). Recipe::Wave::table con
     Recipe::Table (indice, position, sweep, sweepSeconds) per Tone 1 e 2: la posizione va da position a
     position + sweep con un inviluppo. ENGINE: il pulsante WT, la pila delle onde nel modulo (un clic: il menu
     delle tabelle disegnate, PopupMenu::CustomComponent), Position/Sweep/Sweep time in una riga loro (Def::newRow),
     un riquadro con l'onda sul display. I 79 suoni restano identici (misurati)
   · Sol Drum ENGINE, vista Semplice, GENERATE e MUTATE (10/12; "Surprise me" bocciato da Franco). `DrumDesign`:
     generate (famiglia: Kick, Snare, Clap, Hat, Tom, Perc, FX, ognuna con i suoi confini, nome "aggettivo +
     famiglia"), mutate (Amount: numeri spostati a campana, frequenze e tempi in ottave; più Amount, più spesso
     cambia un'onda, una tabella, il filtro; gli strati spenti restano spenti), normaliseLevel (Level per un picco di
     0.85), withMacros (Pitch in semitoni, Punch, Tone, Snap, Drive da -1 a 1, applicate a `base`: al centro com'era).
     Finestra: barra SIMPLE/ADVANCED, famiglie (un clic genera), GENERATE (GlowButton viola) e MUTATE (bordo rosso),
     Amount; gli ultimi 8 suoni come pulsantini sul display; vista Semplice con 6 manopole grandi (Decay = quello del
     pad). Un suono nuovo va sul pad con setPadCustom asNew (il suo Decay e la chiusura)
   · Sol Drum ENGINE, pettine, Width, Space e modulazioni (10/12, sera). Recipe: post 'c' (combHz, combFeedback:
     linea di 8192 campioni con un po' di scuro nel ritorno; la voce finisce quando anche il pettine tace), width
     (rumore+metallo = "lati": tre passa-tutto di Schroeder 0,7/2,1/4,3 ms, poi lo stesso filtro, il pettine e il
     rapporto del Drive del centro; L = centro + lati, R = centro − lati, in mono identico), space (off/room/plate/
     echo, spaceSize 0–1, spaceMix) e mods[2] (LFO SIN/TRI/SQR/S&H, Rate o SYNC con `syncDivisions`, riparte a ogni
     colpo; ENV Attack/Decay; Amount ±1; 11 bersagli: pitch ±2 ottave, filtri ±4 ottave, FM, posizione WT, colore,
     livello, width, crush; i filtri si ricalcolano ogni 16 campioni). Senza niente di nuovo il calcolo è quello di
     prima: i 79 suoni e i 7 kit misurati identici. `DrumSpace` (nuovo): rete di 8 linee con Hadamard, quattro
     passa-tutto all'ingresso, code che si muovono appena (niente metallo), smorzamento; Echo ping-pong (40–500 ms,
     ritorno 0,45, scurito). Uno per pad, creato in `publish` solo dove un suono lo usa e tenuto (anche con la coda
     che suona); la voce manda la sua parte nel buffer del pad (dry 1 − Mix/2, wet Mix), lo Space si sveglia con
     l'ingresso e si addormenta (pulito) a coda finita. Il tempo del brano dal playhead va in DrumSettings::bpm.
     Buffer della voce sul heap (32 voci per Sol Drum). Finestra: COMB nel FILTER (Pitch/Feedback al posto di
     Cutoff/Reso), modulo SPACE con la lucina, Width in OUT, fila viola `ModModule` (LFO/ENV, forme, SYNC, curva
     disegnata, menu del bersaglio), curve tratteggiate sul display, Width come 7ª manopola Semplice (va anche su
     `base`). Larghezza dei moduli della catena: manopole e pulsantini leggibili, poi in proporzione; finestra
     minima 900×650, all'inizio 920×690. GENERATE: rumori spesso larghi, ogni tanto uno Space, gli FX a volte con
     un LFO; ripesca se il suono viene troppo debole. MUTATE sposta anche width, Space, pettine e modulazioni
   · Sol Drum ENGINE, Render to WAV e LIBRARY (10/12, sera; l'ultima consegna di ENGINE). `DrumRender` (nuovo):
     il colpo suona in una copia del Sol Drum (stato XML) senza Level, Pan, Cutoff del pad né Volume e Drive, nessun
     muto o solo, nota a forza piena, fino a 1 s di silenzio sotto -100 dB (l'eco ha pause), poi taglio con 3 ms di
     sfumatura; WAV 24 bit stereo alla frequenza di Sol DAW in Musica/Sol DAW/Samples/Sol Drum, nomi liberi ("X 2").
     Render to this pad = file + loadPadSample (suona identico al vivo: test), 4 variazioni (la prima com'è, le
     altre mutate 0,05), il kit intero (cartella col nome del kit, "01 Kick.wav"). ENGINE: GlowButton RENDER ▾ col
     menu, `RenderedChip` sul display (trascina Drag audio, anche fuori dall'app con
     shouldDropFilesWhenDraggedExternally; un clic apre la cartella), `LibraryDrawer` a sinistra sopra tutto
     (MINE/FACTORY, famiglie, ★, ricerca, ListBox con 44 picchi del colpo a 8 kHz, clic = useSound con la cronologia,
     trascina "soldrumsound\n<file | factory:id>", tasto destro: Rename/Duplicate/Render/Show/Delete nel cestino).
     DrumSounds: readMySound, isFavourite/setFavourite (attributo favourite nel file), renameMySound,
     duplicateMySound ("copy"), deleteMySound (moveToTrash), drag description. SolDrumEditor accetta i suoni trascinati
     (loadDroppedOnPad). La Libreria mostra da sola "Sol Drum renders" in Folders e ci cerca dentro
   · Sol Synth ENGINE, consegna 1 (10/12, notte; Franco: "Sol Synth poverina... mettiamoci un bel engine").
     Parametri nuovi accanto ai 6 di Sol Synth 1 (stessi id e valori; waveform ha in più "Wavetable"): OSC 1 (tabella,
     posizione, ottava, livello, unison 1-7, detune), OSC 2 (livello, onda, tabella, posizione, semitoni, cent, sync,
     ring), fm, pulseWidth, sub (+ottava), noise (+colore), filtro (Off/LP 24/LP 12/HP/BP, cutoff, resonance, env,
     key, inviluppo ADSR), drive, voiceMode (Poly/Mono/Legato), glide, velocity, width. `SynthSettings` letto a ogni
     blocco; `isClassic()` = il suono di prima → il calcolo di prima riga per riga (misurati identici con 8 voci: ora
     16, quindi oltre 8 note non se ne taglia più nessuna). Gli ADSR prendono i tempi all'inizio del blocco come prima
     (anche in rilascio). Voce piena: altezza/glide/filtro ogni 16 campioni, unison con fasi di partenza diverse e
     pan a potenza costante, OSC 2 prima (FM), sync sulla ripartenza della prima copia, sub quadro, filtro SVF (24 dB
     = due stadi), drive tanh. `Engine` (juce::Synthesiser) fa Mono/Legato: tasti tenuti, glideTo, setGlideFrom.
     setStateXml: prima tutti i parametri ai valori iniziali, poi lo stato (un brano/preset vecchio non eredita il
     filtro); usato da brani, preset, Sol. MidiKeyboardState nel processore (tastiera sullo schermo; mostra anche le
     note della traccia) e un anello di 4096 uscite per il display. `SynthEngine.*`: SynthLook (Scope dal vivo
     agganciato allo zero con scie e onda a riposo, ParamKnob, EngineButton col riflesso, Keyboard), SynthEngineView
     (OSC 1, OSC 2, SUB/NOISE, FILTER con la curva, AMP ENV e FILTER ENV disegnati, VOICE, OUT; pulsantini su due
     righe se stretti) e SynthEngineWindow (880×640 minimo). Pannello: onde di OSC 1, display, Cutoff/Reso (accendono
     il filtro), Attack, Release, Fat (unison+detune), Drive, tastiera, Save preset, ENGINE
   · Sol Synth ENGINE, consegna 2 (11/12; Franco ha chiesto anche preset e GENERATE/MUTATE subito). Modulazioni
     nella voce: SynthSettings::lfos[2] (forma, sync in quarti con `DrumSounds::syncDivisions`, retrig, rate, delay
     con dissolvenza, amount, bersaglio) e modEnv; 14 bersagli (pitch ±12 st, OSC 2 pitch, cutoff ±5 ottave, reso,
     posizioni WT, PW, FM, livello OSC 2, noise, detune, volume e pan che scivolano campione per campione, drive), calcolati
     ogni 16 campioni insieme al resto (i valori per campione in `Moved`). Senza RETRIG: con SYNC e il brano che suona
     la fase = ppq / quarti (il processore passa bpm, ppq, playing dal playhead); se no continua dalla fase libera che il
     processore fa girare a ogni blocco. isClassic richiede tutte le modulazioni spente. Parametri lfo1*/lfo2*/modEnv*.
     ENGINE a due pagine (SOUND, MOD): MOD con tre moduli viola (curva `ModCurve`, menu `TargetButton` nel titolo,
     un pulsantino tocca = accende). `SynthDesign` (nuovo): 35 suoni di fabbrica (8 categorie, stili Synthwave /
     Minimal / Electro) come patch (id → valore, il resto ai valori iniziali), apply (nome e categoria nelle proprietà
     presetName/presetCategory dello stato: si salvano), generate per categoria (confini per categoria, nome
     "aggettivo + categoria"), mutate (gaussiana, ottave per tempi e frequenze, cambi interi con più Amount).
     Pannello: ◀ nome ▶ (menu: categorie con lo stile, Mine dai preset salvati, "Back to a plain Sol Synth"), le 8
     categorie (un clic = GENERATE), GENERATE / MUTATE / Amount, gli ultimi 8 suoni sul display, Motion (LFO 1 sul
     cutoff a tempo, una battuta; lo prepara se è spento) fra Fat e Drive. 800×330
   · Sol Synth ENGINE, consegna 3 (11/12 sera; Franco: "anche nel synth una sezione sperimentale dove si fa roba
     strana", pensando a pezzi alla Aphex Twin). Pagine nuove FX e LAB. LAB nella voce (SynthSettings): TUNING
     (`tunedPitch`: Equal, Just in cent, Quarter e 19-Tone a passi da Root = 60 + root, Slendro / Pelog alla nota
     più vicina della scala, Broken con un hash per tasto × Spread; Drift pescato a ogni nota), TAPE (Wow e Flutter
     sull'altezza di tutte le voci insieme, con tapeTime che il processore fa girare), FOLD (seno ripiegatore prima del
     filtro, Shape = spostamento, filtrino della continua, entra piano), CRUSH (dopo il Drive: bit e campione tenuto),
     CHAOS (a ogni nota: altezza, cutoff, posizione WT e PW, pan; Glitch salta di 12, -12, 7, 19, -5). Il dado delle
     note parte da un numero che `Engine::noteOn` passa a tutte le voci (setNoteSeed): note diverse, voci diverse, e
     lo stesso brano rifà le stesse scelte. Bersagli in più: Fold, Crush, Wow (17). isClassic richiede LAB spento.
     `SynthFx` dopo le voci, prima del Volume: Age (saturazione, due poli, fruscio che segue il suono, cali), Chorus
     (I, II, I+II, WIDE: due linee modulate al contrario), Delay (divisioni proprie con le puntate, ms liberi, Tone nel
     ritorno, ping-pong, il tempo che scivola), Space (FDN a 8 linee come DrumSpace ma stereo, predelay, Hall).
     Spento non tocca il suono; getTailLengthSeconds dagli effetti accesi. Il processore usa la frequenza di
     prepareToPlay per tapeTime e gli LFO liberi. Categoria Lab (11 suoni, nomi strani, GENERATE con almeno due cose
     del laboratorio), effetti aggiunti ai suoni di fabbrica e a GENERATE per categoria, MUTATE sposta LAB e FX
     accesi. 46 suoni di fabbrica
   · Sol Synth ENGINE, consegna 4 (11/12 sera). `SynthArp` fra le note in arrivo (anche la tastiera sullo schermo)
     e le voci: spento passa tutto; acceso tiene i tasti giù (e i tenuti di HOLD), spegne quelli che il synth suonava,
     sceglie gli step sulla griglia (con il brano: ppq; fermo: il tempo parte dal primo tasto), le note in attesa per
     quarto (on / off, Gate, Ratchet), con un salto del brano spegne tutto. Il blocco si divide ai tasti premuti, così
     ogni step usa i tasti di quel momento. DRILL: Chance, Ratchet 2-4, Leap ±12, Accent; gli ultimi 16 step per la
     corsia della pagina ARP; l'ultimo accordo per il Render. `SynthRender`: copia del synth (setStateXml), note
     tenute 2 s, poi fino a 1 s sotto -100 dB (max 30 s); variazioni con MUTATE 0,04 e setNoteSerial diverso.
     `SynthLibrary` + `LibraryDrawer` in ENGINE (come quello di Sol Drum: FACTORY / MINE, categorie, ★, ricerca; le
     stelline dei tuoi nel file del preset, quelle di fabbrica in ".factory favourites"); un suono di fabbrica si
     trascina sulle tracce come `LibraryPanel::Drag::Kind::synthSound` (nome nel campo name, MainComponent lo applica).
     ENGINE è un DragAndDropContainer; il chip dei render in alto a sinistra sul display. Libreria: "Sol Synth renders"
   · Sol Synth, niente "tac" e inviluppi analogici (12/12, Franco: click nei bassi square, tri, sub). Le cause: ogni
     nota faceva ripartire le onde da zero (il triangolo dal suo picco, quadra e sub a pieno), e una nota su una voce
     che suonava ancora (Mono, voce rubata: JUCE chiama stopNote(false) e poi startNote) azzerava onde, filtro e
     inviluppo del filtro. Ora: `Envelope` della voce (attack verso 1,3 che arriva a 1 nel tempo; decay e release
     esponenziali, 95 % della strada nel tempo, fine a -60 dB; noteOn riprende da dove è); da zero le onde partono dove
     passano per lo zero (tri 0,75, saw 0,5) con 2 ms di dissolvenza a coseno; una nota sulla voce che suona riprende
     onde, filtro, inviluppi e la forza scivola (levelNow); stopNote(false) mentre suona sfuma in 3 ms. Il sub ha il
     PolyBLEP. Parametro nascosto "engine" (non automatizzabile): 1 per i synth nuovi; setStateXml lo mette a 0 per gli
     stati che non lo hanno, e solo allora (SynthSettings::legacy) il suono di Sol Synth 1 si calcola come allora
   · Effetti: Drill (12/12, Franco: "l'effetto drill/stutter per la batteria, nello stile di Aphex Twin"), nella
     famiglia nuova Rhythm & Glitch. `DrillProcessor`: un anello di 16 s per canale contato con un orologio assoluto
     (written); a ogni passo della griglia (dal ppq del brano, da fermi un orologio suo) `plan()` ricava lo schema
     della battuta da un hash (seed, battuta o 0 con "Same every bar", passo, sale): Chance (la parte trapanata: per passo
     c / (L - (L - 1) c)), la durata (Length, con
     Variety dimezzata o doppia), il trucco (Reverse / Tape / Scatter in proporzione, il resto Repeat), il pezzo, la
     rampa e il pitch. Repeat: il primo pezzo passa com'è, poi si rilegge dall'inizio del trapano; nextSliceBeats
     accorcia (Ramp > 0) o allunga i pezzi (mai oltre quello già passato), Pitch = semitoni x ripetizione (al più ±24,
     letto più in fretta col pezzo che ricomincia: dissolvenza anche lì), Decay = (1 - 0.6 Decay)^k. Reverse rilegge
     all'indietro da prima dell'inizio. Tape: la testina avanza di (1 - p)^1.6, si spegne nell'ultimo quarto.
     Scatter: ogni passo prende un pezzo da 1-8 passi prima. Dissolvenze 2 ms sui pezzi, 3 ms ai bordi. DRILL NOW =
     Chance 1. Il pannello (`DrillEditor`) disegna con lo stesso plan() le due battute della coppia in corso.
     PRINT (Franco: "un print sulla traccia, perché così suonerebbe solo per una live"): DrillProcessor::describePrint
     e onPrint li mette MainComponent (la traccia che ha quel Drill fra i suoi effetti); `printTrack` è il vecchio
     Converti in audio allargato: anche tracce audio, tutta la traccia con la coda o solo il loop esatto, nome
     " (drill print)", " (drill print 2)"...: traccia a sé sotto, senza bouncedFromId, e quella di partenza resta
     accesa (Franco: "l'audio rimanga e l'origine continui a funzionare"; suonano tutti e due, scelta sua).
   · Sol Voice (12/12, Franco: "frasi che scrivo e lei le dice con la voce"; "solo per me, nell'installer non lo
     metteremo"). Si compila solo con l'opzione CMake SOL_PERSONAL_VOICE (accesa; -DSOL_PERSONAL_VOICE=OFF per
     l'installer: niente file, niente voci di menu). `src/voice/SolVoice`: le voci (Piper: i .onnx con il loro .json in
     ~/.config/SolDaw/voices e in ~/SOL_UNIT_01/core; espeak-ng: 3 lingue × 9 varianti), gli argomenti dei programmi
     (espeak in SSML: pause con <break>, MONOTONE con <prosody range>), `speak` (ChildProcess, file di passaggio in
     ~/.config/SolDaw/voice-work cancellati alla fine), `finish` (Pitch ricampionando a 48 kHz: il programma fa la voce
     più lunga di quanto serve, così la velocità resta; via il silenzio, -1 dB, dissolvenze), i COLOR (effetti di Sol
     DAW con un punto di partenza: Lo-fi, Vocoder, Reverb, Pitch) e `withColour` per il preascolto. Piper è quello di
     SOL_UNIT_01, usato com'è (mai scrivere lì). `SolVoiceWindow`: finestra sempre sopra; PUT ON TRACK → MainComponent::
     putVoiceClip (clip audio che non segue il tempo, nome = la frase; traccia audio nuova "Sol Voice" se serve; gli
     effetti del COLOR una volta per traccia; la frase dopo va in coda a questa). Dal menu della traccia, dal tasto destro
     in un punto vuoto della corsia (lì) e da File; i file in Samples/Sol Voice, che la Libreria mostra
   · Sol Voice SING (12/12, Franco: OpenUtau, "solo uso personale"; inglese e giapponese prima dell'italiano):
     OpenUtau 0.1.576 + la voce DiffSinger CHiAKi in ~/.config/SolDaw/openutau (OpenUtau.sh tiene dati e cache lì con
     XDG_DATA_HOME / XDG_CACHE_HOME). OpenUtau non canta senza la sua finestra: `SolSing` scrive il .ustx (una
     battuta vuota prima, una nota alla volta, le parole sulle note con "+" per le sillabe in più, vibrato e curve
     genc/brec/tenc/shfc), lo mette primo nei recenti (prefs.json, letto anche col BOM) e lancia OpenUtau; `SolSingPanel`
     aspetta "<song>_Voice.wav" nella cartella Export (più nuovo del SING, grandezza ferma) e MainComponent lo mette
     sulla traccia "Sol Sing" con offset = la battuta vuota. Le melodie: le clip MIDI (notesOnTimeline, monofoniche).
   · Tutto in inglese (Franco, 1/12: "tutto in inglese e basta"): le scritte sono scritte in inglese direttamente nel
     codice (niente tabelle di traduzione), il manuale è in `manual/en` con nomi inglesi, Sol (`sol/character.txt`)
     risponde nella lingua in cui gli scrivi. Restano italiani i commenti, i test e gli identificatori salvati nei
     brani (tipo dello stato "Effetto", il segno `<brano>`, lo strumento `proponi_note`); le proposte e le
     decisioni di Sol si leggono anche con le parole italiane delle conversazioni salvate prima

Da fare, in quest'ordine (aggiornato il 28/11/2026, dopo il confronto con la lista di Gemini che Franco ha
chiesto per avere un parere esterno: aggiunte automazione, espressione MIDI, metrica e cambi di tempo, freeze, take,
sidechain, catene e template, sezioni; la "Session view" alla Ableton resta fuori, al suo posto le sezioni).
Prima di tutto, piccola: ~~**le finestre per salvare e aprire al centro**~~ — fatto (vedi Punti da sistemare, 8).
1. ~~**Sampler** (6), con preascolto e trascinamento dei campioni dalla libreria (libreria, fase 2)~~ — fatto.
2. ~~**Sol Drum**~~ — fatta (consegne 1 e 2, 24–25/11). Com'era stata approvata il 24/11 con l'immagine: 16 pad piccoli (4×4, il primo in basso a sinistra), ognuno con
   M e S; 12 suoni 808 creati dal codice e 4 pad vuoti; su qualsiasi pad si trascina un campione (le casse e i
   rullanti che Franco campiona dai suoi synth). A destra il pad scelto: forma d'onda con Inizio/Fine e zoom,
   manopole piccole (livello, pan, semitoni/cent o tono e carattere per l'808, inviluppo, filtro, vel), Al contrario,
   gruppo di chiusura. Sotto: Volume, Drive, Vel → livello. Testa rosso scuro: gli strumenti "speciali" più rossi.
   Note: 16 tasti di fila dal C-2, suoni 808 al posto General MIDI. Nel Tracker, sulle tracce Sol Drum, il nome
   corto del pad al posto della nota. Due consegne: 1) pad 808, M/S, pannello, kit, Tono come un campione (fatta);
   2) campioni sui pad, forma d'onda, nomi nel Tracker (fatta).
3. ~~**Menu e Impostazioni**~~ — fatti (approvati il 25/11 con l'immagine; consegne 1, i menu, e 2, la finestra
   Impostazioni, e 3, il manuale con tutti i capitoli: fatte).
   **Regola**: ogni consegna nuova aggiorna anche il suo capitolo del manuale (come `Shortcuts.h`). In alto una barra File · Modifica · Impostazioni · Aiuto.
   - File: Nuovo, Apri, Apri recenti, Salva, Salva con nome, Importa MIDI, Esci (più avanti Esporta audio).
   - Modifica: Annulla, Ripeti, Taglia, Copia, Incolla, Duplica, Elimina, Seleziona tutto, Dividi il clip, Quantizza;
     lavora su quello che è scelto (note nel piano roll o nel Tracker, clip nella vista tracce), stesse scorciatoie.
   - Impostazioni: una finestra con le pagine a sinistra. Audio fatta da noi (sistema ALSA/JACK, scheda — Franco ha
     una Behringer UMC404HD —, frequenza, buffer con la latenza in ms, ingressi 1–4 per le tracce audio, uscite,
     suono di prova, carico del processore); MIDI (tastiere, la V25); Plugin (cartelle VST3/LV2, cerca: si riempie
     nella fase dei plugin); Sol (chiave Anthropic, "Prendi una chiave" che apre console.anthropic.com, modello,
     spesa); Generale (cartella dei brani, salvataggio automatico, schermata d'avvio, più avanti la lingua).
   - Aiuto: Manuale di Sol DAW dentro il programma, a capitoli (F1 apre il capitolo di dove sei), Scorciatoie da
     tastiera, Informazioni. Il manuale si scrive un pezzo alla volta, a ogni consegna.
3b. **Traccia di riferimento** (idea di Franco del 26/11; messa prima di Sol perché il "ponte" verso Sol la
   descriva da subito). Consegne 1 (ascolto A/B) e 2 (misure) fatte. Le misure andranno a Sol con il "ponte". Sol non sente l'audio (Claude
   legge testo e immagini): riceve i numeri misurati da Sol DAW e il nome dell'artista che gli dice Franco;
   ad Anthropic non va mai l'audio. Il confronto degli spettri (tuo mix sopra quello del riferimento) va con
   l'analisi delle frequenze, dopo gli effetti.
4. ~~**Sol, il "maestro"**~~ — fatto (consegne 1, 2 e 3, 26-27/11) (discusso il 25/11, approvato): il cervello è Claude (modello **Opus 5.5**) chiamato da
   Sol DAW via internet con la chiave Anthropic di Franco (sua, a ricarica; la chiave resta nelle impostazioni sul
   PC, mai nel codice né in Git). Niente Sol Domus né Ollama: su un altro PC basta Sol DAW. Nome e carattere restano
   di Sol (si può riusare il ritratto scritto da Franco). Costi stimati: un consiglio ~3 cent, un loop ~7 cent,
   un abbozzo intero ~20 cent. Al servizio va la descrizione del brano (note, tracce, nomi), non l'audio.
   Tre modi: **Dritte** (consigli a parole, non tocca niente), **Abbozzo** (da un loop la struttura del brano e le
   parti nuove), **Loop** (un clip su richiesta). Sol propone, Franco ascolta e sceglie Accetta o Rifiuta; non
   modifica mai le tracce di Franco (scrive tracce nuove, poi dentro un gruppo "Sol: abbozzo"); tutto si annulla
   con Ctrl+Z. Immagine approvata il 26/11 con le correzioni di Franco: **Sol ha una finestra tutta sua** (F2,
   Vista → Sol), grande, con la chat in alto come una normale chat, la casella per scrivere e sotto, nella stessa
   finestra, il riquadro della proposta con i pulsanti **centrati** Ascolta · Accetta · **Rifai** · Rifiuta
   (Franco preferisce "Rifai" a "Un'altra"). In alto l'artista di riferimento (salvato nel brano) e "Cosa vede Sol".
   Consegne (riordinate il 26/11 perché Franco possa provare ogni volta qualcosa di vero):
   1) il ponte — fatta: `SolBridge` descrive il brano e legge le proposte; finestra Sol con artista e Cosa vede Sol;
   2) la conversazione con Claude — fatta (testo man mano, spesa, chat salvata nel brano, manuale dato a Sol);
   3) le proposte di note — fatta (strumento `proponi_note`, Ascolta, Accetta, Rifai, Rifiuta).
   Dopo: un abbozzo intero (più tracce insieme) e i gruppi "Sol: abbozzo" quando ci saranno le tracce gruppo.
   HTTPS: `JUCE_USE_CURL` è già acceso. La voce, se servirà, più avanti.
5. **Converti in MIDI** (idea di Franco del 27/11, immagine approvata: "Melodia" al posto di "Note"). Un file audio
   lasciato su una traccia MIDI chiede cosa farne: Sol Sampler, oppure Converti in MIDI con Batteria, Melodia (una
   nota alla volta) o Armonia (accordi, approssimata), con la scelta consigliata da Sol DAW. Consegne: 1) la domanda
   e la Batteria — fatta; 2) Melodia (altezza di ogni nota, tra un colpo e l'altro) — fatta; 3) Armonia — fatta.
6. **Tracce audio**, anticipate il 27/11 (Franco registra i synth esterni e fa molto editing audio; gli effetti
   e i plugin servono di più quando ci sono anche le tracce audio, e non ne dipendono).
   Consegne (approvate il 28/11): 1) le tracce audio che suonano — fatta; 2) **bounce ed esportazione** — fatta,
   MP3 compreso (idea di
   Franco del 28/11): tasto destro su una traccia MIDI → "Converti in audio" (traccia audio nuova con il suono,
   effetti compresi; quella MIDI resta, zittita, e **"Torna MIDI"** rimette tutto com'era: è il *freeze*) e
   File → Esporta audio (tutto o un tratto; WAV 16/24/32 bit,
   FLAC, OGG già in JUCE; MP3 con il programma `lame`, da installare solo con il sì di Franco), con lo stesso
   motore che suona il brano "di nascosto" più veloce del tempo reale; 3) la registrazione — 3a fatta (ingressi, Ctrl+clic,
   ascolto, livello, clip dal vivo), 3b fatta (accordatore con YIN e **take**: registrando in loop ogni passata resta e si
   sceglie la migliore); 4) l'editing — fatto (tracce alte, pagina Audio con tratti, dissolvenze, volume del clip);
   5) il time-stretching — fatto (consegna 5).
   **Più tracce armate insieme** (Ctrl + clic sul pallino; chiesto da Franco il 26/11): serve con i synth esterni,
   per armare insieme la traccia MIDI che li suona e la traccia audio che li registra (e un accordatore).
   Si fa all'inizio delle tracce audio, perché è lì che serve davvero.
   **Tracce audio (wave)** (8): clip audio sulla timeline, registrazione dalla scheda audio (gli ingressi della
   UMC404HD), poi tagli e dissolvenze.
   Il canale del mixer è lo stesso delle tracce MIDI: cambia solo la sorgente.
   Franco lavora molto con l'**editing audio**: spezzettare i suoni, modificarli, **time-stretching**.
   Quindi i clip audio saranno *non distruttivi*, come quelli MIDI: il file resta intatto e il clip dice da dove
   a dove si sente (inizio, lunghezza, offset, giro), più i punti di "warp" per lo stretching.
   Lo stretching di qualità richiede una libreria esterna (per esempio Rubber Band o SoundTouch): da scegliere e
   installare solo con la conferma di Franco, quando ci arriviamo.
   Più avanti un **sampler come quello di Ableton** (sezioni, inviluppi, filtri, suoni divisi sulla tastiera).
7. ~~**Tracce gruppo**~~ — fatte (30/11; "Raggruppa..." dal tasto destro, senza tasti da ricordare, come ha chiesto Franco) (idea di Franco, 24/11): più tracce chiuse dentro una traccia gruppo con un nome
   (per esempio "Drum" con le tracce cassa, rullante e charleston; "Synth" con i synth). Il gruppo si apre e si chiude
   sulla timeline per fare spazio; nel mixer ha il suo canale: le tracce del gruppo suonano nel gruppo e il gruppo
   va al Master (volume, muto, solo, mandate ed effetti per tutto il gruppo insieme). Nel file di progetto le tracce
   ricordano a quale gruppo appartengono.
8. **Effetti nostri**: equalizzatore, compressore, riverbero, delay, utility (volume, pan, fase, mono)…
   Fatti come `AudioProcessor`, lo stesso formato dei plugin: nella catena sono intercambiabili con quelli esterni.
   JUCE ha già i mattoni (modulo `juce_dsp`), senza scaricare altro. Vanno anche sui gruppi.
   Con il **sidechain** (il compressore che "respira" con la cassa), le **catene di effetti salvate come preset**
   e i **brani di partenza** (template).
   - Subito dopo: **analisi delle frequenze** (idea di Franco, 25/11: tende a occupare le frequenze in modo
     disordinato con i synth). Un analizzatore con gli spettri delle tracce sovrapposti a colori e le zone di
     scontro in rosso (ogni traccia si fa suonare da sola, di nascosto, e si misura). Poi le **dritte di Sol sul
     mix**: Sol legge le misure, le note e l'arrangiamento e propone cosa fare (EQ sul pad, cambiare ottava,
     filtro più chiuso...) come proposta da ascoltare e Accettare/Rifiutare. Il gusto resta di Franco. Viene dopo
     gli effetti perché le proposte usano il nostro equalizzatore.
9. ~~**Automazione**~~ — fatta (30/11, prima degli effetti come ha proposto Franco: gli effetti avranno subito tutto pronto) (nuova, 28/11): volume, pan, filtri ed effetti che cambiano nel tempo, in corsie sotto la
   traccia; si disegnano a mano o si registrano muovendo una manopola (latch); si alza o abbassa tutta una curva
   mantenendone la forma (trim). Prima dei plugin: si automatizza quello che c'è, i plugin si attaccano poi allo
   stesso sistema (`AudioProcessorParameter`). Più avanti LFO e modulatori.
10. **Plugin esterni** VST3/LV2 (7): scansione, finestre, catena di effetti; compaiono nella libreria (fase 3)
   e nella pagina Plugin delle Impostazioni. Con la **compensazione del ritardo** dei plugin (PDC).
11. **Espressione MIDI** (nuova, 28/11): pitch bend, rotella della modulazione e controlli (CC) registrati dalla
   tastiera e disegnati nel piano roll (le stesse corsie dell'automazione): servono con i synth esterni. Con
   l'**umanizza** e le **scale** (il piano roll segna le note della tonalità).
12. **Metrica e cambi di tempo** (nuova, 28/11): oggi solo 4/4 (`Transport::beatsPerBar`) e un BPM fisso. Servono
   3/4, 6/8... e un brano che rallenta o accelera; righello, metronomo, clip e quantizzazione li devono seguire.
13. **Sezioni del brano** (al posto della Session view): un nome a un tratto (Strofa, Ritornello) e il tratto si
   sposta o si copia tutto insieme, su tutte le tracce.
14. **Installer per Windows** (sotto).
- **Tra una consegna e l'altra**, cose piccole: quanto lavora il computer (CPU) e la lucina rossa quando il Master
  distorce; **File → Salva una versione** ("Brano v2", "Brano v3") per provare strade diverse.
- **Installer per Windows** (Franco, 28/11: vuole regalare Sol DAW a suo cugino e usarla anche sul suo PC con
  Windows). Alla fine, quando la DAW è pronta. JUCE è già per Windows; da fare: costruirla per Windows, le
  cartelle (Musica, impostazioni), la scheda audio (WASAPI; ASIO solo se serve, per la licenza), un installer
  (per esempio Inno Setup) con icona e voce nel menu Start. Insieme:
  - **Il tuo nome** in Impostazioni → Generale: Sol chiama chi la usa con il suo nome (oggi "Francesco" è
    scritto in `sol/character.txt` e in `SolBridge::describe`).
  - La **chiave di Anthropic** è personale: ognuno mette la sua (e paga i suoi messaggi a Sol). Da spiegare nel
    manuale e alla prima apertura.
- **Schermata d'avvio** (idea di Franco, 24/11, ci tiene): all'avvio un'animazione con il logo di Sol DAW che
  appare, con un piccolo jingle o una frase, poi compare il programma. Il logo da disegnare insieme (fatto dal
  codice, oppure un'immagine di Franco); il jingle suonato dai nostri strumenti (Sol Synth, Sol Drum) invece che
  da un file. Pochi secondi; un clic o un tasto la salta; si può spegnere nelle impostazioni. È piccola: si può
  fare quando Franco vuole, anche tra un passo e l'altro.
- Più avanti: LFO e modulatori sui parametri (più clip selezionati insieme: fatto l'8/12).

**Regola per non dover rimettere mano**: dal mixer in poi il motore ragiona per *canali*. Ogni canale ha una
sorgente (oggi MIDI + synth, domani audio o niente per i ritorni), una catena di `AudioProcessor` e una
striscia del mixer. Il file di progetto passerà alla versione 3 con il mixer; i brani vecchi si aprono ancora.

## Punti da sistemare

1. **Copia di sicurezza fuori dal PC** del codice e dei brani: Git oggi non ha un "remote".
2. ~~Dividere `MainComponent`~~ — fatto: ora sono `MainComponent` (finestra), `AudioEngine` (motore) e
   `ProjectManager` (brani). Il motore conosce ancora una sola traccia e un solo synth: cambierà al passo 5.
3. ~~`PianoRoll.cpp` troppo grande~~ — fatto: da 1.150 a ~840 righe; righello, tastierina e velocity
   sono pezzi separati e riusabili.
4. Piccole ripetizioni: il codice delle voci dei menu (2 punti), il canale MIDI 1 (2 punti).
   Il colore delle note e il colore del loop ora sono in un punto solo (`SolColours.h`).
   La scritta "Senza titolo" ora è in un punto solo.
5. Il controllo delle modifiche non salvate ricostruisce il progetto due volte al secondo: va bene
   oggi, da rivedere con brani molto grandi.
6. Aprendo Sol DAW quando è già aperto, la seconda copia si chiude senza portare in primo piano la prima.
7. **Traccia di riferimento da rivedere con brani veri** (Franco, 26/11): funziona, ma l'ha provata solo con un
   loop di batteria. Quando comincerà a comporre sul serio si ricontrollano il pareggio del volume, le stime di
   tempo e tonalità e le soglie delle parole (stereo, dinamica) sui suoi brani e sui suoi riferimenti.
8. ~~**Le finestre per salvare e aprire compaiono prima in alto a sinistra**~~ — fatto il 28/11 (`FileDialogs`). Si spostavano (Franco, 28/11:
   "sta diventando veramente fastidiosa"). Sono le finestre del sistema (`juce::FileChooser` nativo, su Linux
   zenity) e gli effetti delle finestre di Cinnamon. Da fare presto, tra una consegna e l'altra: usare la finestra
   di JUCE, centrata su Sol DAW e con i suoi colori, al posto di quella del sistema. Anche le domande ("Sostituire
   il file?", "Eliminare la traccia?", il nome del preset...) ora stanno dentro la finestra. Da controllare con
   Franco: se saltano anche le finestre vere (Sol Synth aperto a parte, Sol, Manuale, Impostazioni).
