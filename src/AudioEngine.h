#pragma once

#include <juce_audio_devices/juce_audio_devices.h>
#include "Analysis.h"
#include "effects/EffectChain.h"
#include "AudioTake.h"
#include "EditHistory.h"
#include "LatencyDelay.h"
#include "Metronome.h"
#include "Loudness.h"
#include "ReferencePlayer.h"
#include "SamplePreview.h"
#include "MidiSequencer.h"
#include "MidiTrack.h"
#include "MixerChannel.h"
#include "NoteRecorder.h"
#include "ProjectFile.h"
#include "Transport.h"
#include "drum/SolDrumProcessor.h"
#include "sampler/SolSamplerProcessor.h"
#include "synth/SolSynthProcessor.h"
#include "pad/SolPadProcessor.h"
#include "PluginHost.h"

// Il motore audio: tempo, metronomo, tracce (ognuna con i suoi clip, il suo Sol Synth e il suo
// canale del mixer), tracce di ritorno, Master e registrazione. Ogni traccia è un canale:
// strumento → catena di effetti → volume e pan → Master → uscita, con le mandate verso i ritorni
// (prima o dopo il fader). Ogni ritorno: effetti → volume e pan → Master. Il metronomo non passa dal Master.
// Solo: con tracce in solo le altre tacciono (mandate comprese); con un ritorno in solo si sentono
// solo i ritorni in solo, che continuano a ricevere le mandate. Non conosce la finestra: lo fa suonare la scheda audio, oppure i test.
// La tastiera MIDI suona e registra nella traccia armata.
class AudioEngine final : public juce::AudioSource
{
public:
    static constexpr double countInBeats = 2.0 * Transport::beatsPerBar; // conteggio di 2 battute

    // Lo strumento di una traccia
    enum class InstrumentKind { synth, sampler, drum, pad, plugin }; // plugin: un synth degli altri (VST3, LV2)

    // Una traccia del motore: le sue note, il suo strumento e il suo canale.
    // Ogni traccia ha dentro Sol Synth, Sol Sampler, Sol Drum e Sol Pad e ne suona uno: cambiare strumento è
    // sicuro anche mentre suona, e quello messo da parte tiene il suo suono (nel brano si salva solo quello attivo).
    // Una traccia audio suona i suoi clip audio al posto dello strumento; il canale è lo stesso.
    // Il suono di un canale tenuto da parte per il sidechain di un effetto, nei tre punti (prima degli effetti, dopo
    // gli effetti, dopo il fader). Solo quelli che servono a qualcuno, a ogni blocco. Solo thread audio
    struct SidechainTaps
    {
        std::array<juce::AudioBuffer<float>, 3> buffers { juce::AudioBuffer<float> (2, 4096), juce::AudioBuffer<float> (2, 4096),
                                                          juce::AudioBuffer<float> (2, 4096) };
        std::array<bool, 3> wanted {}, wasWanted {};

        void capture (Sidechain::Tap tap, const juce::AudioBuffer<float>& region, int numSamples)
        {
            auto& buffer = buffers[(size_t) tap];

            if (! wanted[(size_t) tap] || buffer.getNumSamples() < numSamples)
                return;

            for (int channel = 0; channel < 2; ++channel)
                buffer.copyFrom (channel, 0, region, channel, 0, numSamples);
        }

        bool anyWanted() const { return wanted[0] || wanted[1] || wanted[2]; }
    };

    struct Track
    {
        Track (int id, bool audio) : midi (id), isAudio (audio) {}

        MidiTrack midi;
        const bool isAudio;
        int bouncedFromId = -1; // traccia audio nata da "Converti in audio": la traccia MIDI di partenza (finestra)
        int height = 36;        // quanto è alta nella vista tracce (si tira dal bordo sotto del nome; finestra)
        std::atomic<int> group { -1 }; // il gruppo in cui suona (-1: nessuno, va dritta al Master)
        SolSynthProcessor synth;
        SolSamplerProcessor sampler;
        SolDrumProcessor drum;
        SolPadProcessor pad;
        PluginHost pluginInstrument; // un synth degli altri (Surge XT, OB-Xd...): vuoto finché non se ne sceglie uno
        MixerChannel channel;

        InstrumentKind getInstrumentKind() const { return (InstrumentKind) instrumentKind.load(); }
        juce::AudioProcessor& instrument() { return instrumentFor (getInstrumentKind()); }
        juce::AudioProcessor& instrumentFor (InstrumentKind kind)
        {
            return kind == InstrumentKind::sampler ? (juce::AudioProcessor&) sampler
                 : kind == InstrumentKind::drum ? (juce::AudioProcessor&) drum
                 : kind == InstrumentKind::pad ? (juce::AudioProcessor&) pad
                 : kind == InstrumentKind::plugin ? (juce::AudioProcessor&) pluginInstrument : synth;
        }

        // Lo stato dello strumento attivo, come nel brano (il nome dello stato dice quale strumento è)
        std::unique_ptr<juce::XmlElement> instrumentState();

        // Lo strumento attivo è come appena creato (nessun suono da perdere sostituendolo)
        bool isInstrumentAtDefaults() const;

        std::atomic<int> instrumentKind { (int) InstrumentKind::synth };
        InstrumentKind playingKind = InstrumentKind::synth; // solo thread audio

        // Una traccia MIDI nuova non ha ancora uno strumento: resta muta finché non lo scegli (Franco: "deve apparire la
        // lista degli strumenti, non Sol Synth aperto"). setInstrument lo sceglie; i brani di prima ce l'hanno sempre
        std::atomic<bool> instrumentChosen { true };
        bool hasInstrument() const { return isAudio || instrumentChosen.load(); }
        bool plays (InstrumentKind kind) const { return ! isAudio && instrumentChosen.load() && getInstrumentKind() == kind; } // scelto ed è quello

        // Sol Sequencer: i quadratini che suonano lo strumento insieme ai clip
        StepSequencer steps;

        // I plugin degli altri (pagina Plugins), dopo lo strumento e prima degli effetti di Sol DAW
        EffectChain plugins;

        // La catena di effetti dopo lo strumento (e dopo i plugin)
        EffectChain effects;
        SidechainTaps taps; // il suo suono per il sidechain degli altri
        LatencyDelay delay; // la compensazione: aspetta le tracce con gli effetti più lenti (solo thread audio)
        int chainLatency = 0; // il ritardo dei suoi effetti in questo blocco (solo thread audio)

        // Solo thread audio
        MidiSequencer sequencer;
        juce::MidiBuffer midiBuffer;
        juce::AudioBuffer<float> audioBuffer;

        // Traccia audio: da quale ingresso della scheda registra (da 0; destro -1 = mono), armata, ascolto
        // dell'ingresso, il livello che entra (il thread audio lo scrive, la finestra lo disegna)
        std::atomic<int> inputLeft { 0 }, inputRight { 1 };
        std::atomic<bool> audioArmed { false }, monitoring { false };
        std::atomic<float> inputLevel { 0.0f };          // il più alto dei due lati (le intestazioni)
        std::array<std::atomic<float>, 2> inputLevels {}; // sinistra e destra (il Mixer; mono: uguali)
        std::atomic<float> inputPeak { 0.0f };            // il picco più alto da quando la finestra l'ha azzerato
        std::shared_ptr<AudioTake> take; // la registrazione in corso, con std::atomic_load / atomic_store
    };

    // Una traccia di ritorno (A, B, C, D): riceve le mandate delle tracce
    struct ReturnTrack
    {
        juce::String name; // vuoto = "Return"; solo thread della finestra
        MixerChannel channel;
        EffectChain effects;
        std::unique_ptr<MidiTrack> lanes; // le sue corsie di automazione (niente clip)
        juce::AudioBuffer<float> buffer { 2, 4096 };                // solo thread audio
        SidechainTaps taps;

        // La compensazione (solo thread audio): le mandate delle tracce arrivano qui e aspettano i gruppi, poi
        // dopo gli effetti il ritorno aspetta quelli più lenti
        juce::AudioBuffer<float> trackSends { 2, 4096 };
        LatencyDelay sendsDelay, delay;
        int chainLatency = 0;
    };

    static constexpr int maxReturns = MixerChannel::maxSends;

    // Una traccia gruppo: le sue tracce suonano nel suo canale, e lui va al Master. Nella vista tracce sta sopra
    // le sue tracce (che sono sempre una dopo l'altra) e si apre e si chiude
    struct GroupTrack
    {
        std::atomic<bool> used { false };
        juce::String name;         // solo thread della finestra
        juce::uint32 colour = 0xff639922;
        bool open = true;          // nella vista tracce si vedono le sue tracce
        MixerChannel channel;
        EffectChain effects;
        std::unique_ptr<MidiTrack> lanes; // le sue corsie di automazione (niente clip)
        juce::AudioBuffer<float> buffer { 2, 4096 };                // solo thread audio
        SidechainTaps taps;
        LatencyDelay delay;   // la compensazione: aspetta i gruppi con gli effetti più lenti (solo thread audio)
        int chainLatency = 0;
    };

    static constexpr int maxGroups = 16;

    AudioEngine();
    ~AudioEngine() override;

    // --- Thread audio (o i test) ---
    void prepareToPlay (int samplesPerBlockExpected, double sampleRate) override;
    void releaseResources() override;
    void getNextAudioBlock (const juce::AudioSourceChannelInfo& bufferToFill) override;

    // Come getNextAudioBlock, ma con il MIDI della tastiera già al campione giusto. withInputs: nel buffer, prima
    // del suono, ci sono gli ingressi della scheda (quelli accesi, uno dopo l'altro: vedi setActiveInputs)
    void renderBlock (const juce::AudioSourceChannelInfo& bufferToFill, const juce::MidiBuffer& keyboardMidi, bool withInputs = false);

    // Gli ingressi accesi della scheda (bit n = ingresso n+1): nel buffer arrivano uno dopo l'altro
    void setActiveInputs (const juce::BigInteger& active);
    static constexpr int maxInputs = 8;

    // --- Qualunque thread: messaggi della tastiera MIDI, con il loro istante ---
    void addMidiMessage (const juce::MidiMessage& message);

    // --- Thread della finestra ---
    // Anteprima dal piano roll, con il synth della traccia indicata: non viene registrata
    void previewNote (int trackId, int pitch, bool isNoteOn);

    // Tracce. Ce n'è sempre almeno una. "Scelta" è quella che stai guardando;
    // "armata" (al massimo una, anche nessuna) è quella che la tastiera suona e Rec registra.
    int getNumTracks() const { return (int) tracks.size(); }
    Track& getTrack (int index) { return *tracks[(size_t) index]; }
    const Track& getTrack (int index) const { return *tracks[(size_t) index]; }
    Track* findTrack (int trackId);
    std::shared_ptr<Track> shareTrack (int trackId); // la finestra di un synth plugin tiene viva la sua traccia
    const Track* findTrack (int trackId) const { return findIn (tracks, trackId); }
    int indexOfTrack (int trackId) const;
    Track& addTrack (bool audio = false, int position = -1); // in fondo (o al posto position), con nome e colore nuovi
    // Una copia subito sotto: clip, automazione, strumento, effetti, canale del mixer e gruppo ("Kick" → "Kick copy").
    // nullptr se la traccia non c'è
    Track* duplicateTrack (int trackId);
    void removeTrack (int trackId);   // la traccia scelta passa a quella vicina
    void selectTrack (int trackId);
    int getSelectedTrackId() const { return selectedTrackId.load(); }
    Track& getSelectedTrack();
    void armTrack (int trackId); // -1 = nessuna (solo tracce MIDI: la tastiera ne suona una)

    // Armare con il pallino: le tracce MIDI una alla volta (la tastiera), le tracce audio anche insieme.
    // alsoThis false: arma solo questa (o la disarma, se era l'unica); true (Ctrl+clic): accende o spegne solo questa.
    void clickArm (int trackId, bool alsoThis);
    bool isArmed (int trackId) const;
    bool anyArmed() const;

    // Volume, pan e mandate di una traccia uguali a quelli di un'altra (muto e solo no): Converti in audio
    void copyMixerSettings (int fromTrackId, int toTrackId);

    // Cambia lo strumento di una traccia (le note di quello di prima si fermano)
    void setInstrument (int trackId, InstrumentKind kind);

    // L'anteprima di una proposta di Sol (Ascolta): una traccia provvisoria che suona con il brano ma non ne
    // fa parte (non si vede, non si salva, nessun canale del mixer). sound: lo stato dello strumento, o vuoto.
    void setSolPreview (InstrumentKind kind, const juce::XmlElement* sound, Clip clip);
    void clearSolPreview();
    bool hasSolPreview() const { return solPreview != nullptr; }
    int getArmedTrackId() const { return armedTrackId.load(); }

    // Tracce di ritorno: all'inizio A e B, fino a 4. Si toglie solo l'ultima.
    int getNumReturns() const { return numReturns.load(); }

    // I canali che possono comandare un sidechain (finestra): tutte le tracce, i gruppi e i ritorni, tranne il
    // canale dell'effetto che chiede
    std::vector<Sidechain::Choice> sidechainChoices (const void* asking);
    std::vector<Sidechain::Choice> noteChoices (const void* asking); // le tracce MIDI, per gli effetti che suonano
    ReturnTrack& getReturn (int index) { return returns[(size_t) index]; }

    // --- Gruppi (thread della finestra) ---
    GroupTrack& getGroup (int group) { return groups[(size_t) group]; }
    bool isGroup (int group) const   { return juce::isPositiveAndBelow (group, maxGroups) && groups[(size_t) group].used.load(); }
    std::vector<int> getGroupMembers (int group) const; // le tracce del gruppo, nell'ordine della vista

    // Un gruppo nuovo con queste tracce (messe una dopo l'altra, dove sta la prima); -1 se ce ne sono già 16
    int createGroup (const std::vector<int>& trackIds, const juce::String& name);
    // Mette la traccia nel gruppo (in fondo al gruppo) o la toglie (group -1: subito dopo il gruppo)
    void setTrackGroup (int trackId, int group);
    void dissolveGroup (int group); // le tracce tornano normali

    // Sposta la traccia al posto position (contato prima di toglierla). Il gruppo segue le vicine: in mezzo a due
    // tracce dello stesso gruppo ci entra, fuori dal suo gruppo ne esce
    void moveTrack (int trackId, int position);
    bool addReturn(); // a 0 dB, con le mandate di tutte le tracce chiuse; false se sono già 4
    void removeLastReturn();
    static juce::String returnLetter (int index) { return juce::String::charToString ((juce::juce_wchar) ('A' + index)); }

    // Chiamata prima di togliere una traccia: chi mostra il pannello del suo synth lo chiude
    std::function<void (Track&)> onTrackRemoving;

    EditHistory history; // Annulla/Ripeti di clip e note, per tutto il brano

    // Ritardo tra il momento in cui un suono viene calcolato e quello in cui lo senti:
    // viene tolto dalle note registrate, perché tu suoni a tempo con quello che senti.
    void setRecordingLatency (int samples) { recordingLatency.store (samples); }

    // Da fermo parte (con o senza conteggio); mentre suona, registra subito.
    // Si registra nella traccia armata: le note vanno nei clip che ci sono, altrimenti in clip nuovi.
    // Restituisce false (e non parte) se nessuna traccia è armata.
    // Le tracce audio armate registrano ognuna in un file nuovo dentro folder.
    bool startRecording (bool withCountIn, const juce::File& audioFolder = {});
    void stopRecording(); // il trasporto continua: per fermare tutto c'è transport.stop()
    bool isRecording() const { return recording.load(); }

    // Da chiamare spesso (30 volte al secondo): porta le note suonate nella traccia.
    // Restituisce true se la traccia è cambiata.
    bool updateRecording();

    // La compensazione del ritardo degli effetti: alcuni effetti fanno uscire il suono un po' dopo (il Limiter, il
    // Lookahead del Gate, il Through zero del Flanger). Il motore fa aspettare gli altri canali, così tutto resta a
    // tempo: prima le tracce aspettano la più lenta, poi i gruppi il più lento (e le mandate delle tracce i gruppi),
    // poi i ritorni il più lento (e tutto il resto i ritorni). Questo è quanto il suono esce dopo, in tutto (con il
    // Master): il metronomo lo aspetta, la registrazione lo toglie, l'esportazione lo salta
    int getLatencySamples() const { return compensation.load(); }
    int measureLatency(); // la calcola adesso (con il lucchetto della sessione, o dal thread audio)

    // Quanto arriva in ritardo quello che entra dalla scheda rispetto a quello che senti (ingresso + uscita)
    void setInputLatency (int samples) { inputLatency.store (samples); }

    // L'accordatore: ascolta l'ingresso di una traccia audio (anche se non è armata). -1: spento.
    // silent: mentre accordi l'ascolto dell'ingresso tace
    void setTuner (int trackId, bool silent) { tunerSilent.store (silent); tunerTrackId.store (trackId); }
    int getTunerTrackId() const              { return tunerTrackId.load(); }
    // Gli ultimi numSamples campioni che sono entrati (mono), il più vecchio per primo; meno se non ce ne sono ancora
    std::vector<float> readTuner (int numSamples) const;

    // Le registrazioni audio finite (il file chiuso): da mettere come clip sulle loro tracce. Da chiamare spesso.
    struct RecordedAudio
    {
        int trackId;
        juce::File file;
        AudioTake::Result clip;
    };

    std::vector<RecordedAudio> collectRecordedAudio();
    std::shared_ptr<const AudioTake> getTake (int trackId) const; // la registrazione in corso sulla traccia (o vuota)

    // --- Suonare di nascosto (Converti in audio, Esporta audio), da un thread qualsiasi ---
    // Finché una sessione è aperta la scheda audio riceve silenzio e il motore suona solo per lei: alla frequenza
    // chiesta, più veloce del tempo reale, dal battito fromBeat, senza loop né metronomo né riferimento.
    // Chiudendola tutto torna com'era (frequenza della scheda, loop, metronomo), con il trasporto fermo.
    // Nel frattempo la finestra non deve cambiare il brano.
    class OfflineSession
    {
    public:
        OfflineSession (AudioEngine& engine, double sampleRate, double fromBeat);
        ~OfflineSession();

        static constexpr int blockSize = 512;

        // Oltre al mix: il suono di queste tracce, prima del volume (preFader) o dopo volume e pan
        void capture (std::vector<int> trackIds, bool preFader);

        // Il prossimo pezzo (al massimo blockSize campioni): il mix dopo il Master in mix (2 canali), e le
        // tracce scelte con capture in captured()
        void render (juce::AudioBuffer<float>& mix, int numSamples);
        const std::vector<juce::AudioBuffer<float>>& captured() const { return capturedAudio; }
        double getPositionInBeats() const { return engine.transport.getPositionInBeats(); }

    private:
        AudioEngine& engine;
        const juce::ScopedLock lock;
        double savedRate;
        int savedBlockSize;
        bool savedLoop, savedMetronome, savedListening;
        double savedLoopLength;
        std::vector<int> capturedIds;
        std::vector<juce::AudioBuffer<float>> capturedAudio;
        std::vector<LatencyDelay> captureDelays;
        bool preFader = true;
        int skipLeft = 0; // la compensazione: i primi campioni sono silenzio di ritardo, si buttano
        juce::AudioBuffer<float> skipped { 2, blockSize };
    };

    ProjectData captureProject();
    void applyProject (ProjectData project); // ferma il trasporto e sostituisce tutto

    Transport transport;

    // Il tempo del brano come lo chiedono gli effetti e i plugin (AudioPlayHead)
    class SongPlayHead final : public juce::AudioPlayHead
    {
    public:
        explicit SongPlayHead (const Transport& transportToRead) : songTransport (transportToRead) {}

        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo info;
            info.setBpm (songTransport.getBpm());
            info.setIsPlaying (songTransport.isPlaying());
            info.setPpqPosition (songTransport.getPositionInBeats());
            info.setTimeSignature (juce::AudioPlayHead::TimeSignature { Transport::beatsPerBar, 4 });
            return info;
        }

    private:
        const Transport& songTransport;
    };

    SongPlayHead songPlayHead { transport };
    Metronome metronome;
    MixerChannel master; // volume e meter del Master (pan, muto e solo non si usano)
    EffectChain masterEffects; // gli effetti del Master (il Limiter in fondo), prima del suo fader
    EffectChain masterPlugins; // i plugin degli altri sul Master, dopo i suoi effetti (Aether, se c'è, per ultimo)
    std::unique_ptr<MidiTrack> masterLanes; // le corsie di automazione del Master

    // Le corsie di automazione di gruppi, ritorni e Master stanno in un MidiTrack senza clip, con un numero negativo
    // (così l'Annulla le ritrova come quelle delle tracce)
    static int groupLanesId (int group) { return -100 - group; }
    static int returnLanesId (int index) { return -200 - index; }
    static constexpr int masterLanesId = -300;
    MidiTrack* findLanes (int id); // anche quelle di una traccia; nullptr se non c'è
    SamplePreview samplePreview; // il preascolto della Libreria, dopo il Master
    ReferencePlayer reference;   // la traccia di riferimento: con B si sente al posto del tuo pezzo
    Loudness::Meter mixLoudness; // quanto è forte il tuo pezzo mentre suona (per pareggiare il riferimento)
    Loudness::Meter masterLoudness; // lo stesso, per il riquadro di Aether sul Master (gli ultimi 3 secondi)
    Analysis::Capture mixCapture; // il tuo pezzo mentre suona, alla finestra per le misure (fasce, stereo)
    double getSampleRate() const { return currentSampleRate; }
    juce::String solArtist;      // per Sol: l'artista di riferimento scritto da Franco (solo finestra)
    juce::String solConversation; // la conversazione con Sol (JSON dei messaggi), solo finestra
    double solSpentDollars = 0.0; // quanto è costato Sol per questo brano
    SongStructure::Structure structure; // la corsia della struttura: Intro, Verse, Drop... (solo finestra)
    Video::Picture picture;             // il video su cui si compone (la corsia PICTURE; solo finestra)
    bool tempoLaneVisible = false;      // la corsia TEMPO aperta (i punti sono in transport)
    int tempoLaneHeight = 56;           // e quanto è alta (si tira dal bordo in alto)
    int songNumber = 0;          // cresce a ogni brano aperto: chi tiene una copia (la finestra di Sol) la rilegge

private:
    using TrackList = std::vector<std::shared_ptr<Track>>;

    // Un tasto, un rilascio o il pedale, nel tempo continuo della registrazione
    struct RecordedEvent
    {
        enum class Kind { noteOn, noteOff, sustain };
        Kind kind;
        int pitch;
        int value; // velocity, oppure pedale giù (1) / su (0)
        double beat;
    };

    std::shared_ptr<Track> makeTrack (const juce::String& name, juce::uint32 colour, bool audio);
    void renderAudioClips (Track& track, int offset, int length, double startBeat, double beatsPerSample, const TempoMap& tempo);
    void recordAudio (Track& track, int offset, int length, double startBeat, double beatsPerSample);
    void addInput (Track& track, int numSamples);
    const float* inputChannel (int input) const;
    static ChannelData channelData (const MixerChannel& channel);
    static std::vector<EffectData> effectData (const EffectChain& chain);
    static void applyEffects (EffectChain& chain, const std::vector<EffectData>& effects);
    static void applyChannel (MixerChannel& channel, const ChannelData& data);
    static void applyInstrument (Track& track, const juce::XmlElement* state); // lo stato dice quale strumento
    static AutomationList stillLanes (const MidiTrack& holder);
    void prepareTrack (Track& track);
    void publishTracks();
    void removeAllTracks();

    // Dove va un ingresso MIDI (tastiera o anteprima) e quali tasti sono tenuti giù,
    // per rilasciarli se nel frattempo l'ingresso passa a un'altra traccia. Solo thread audio.
    struct InputRoute
    {
        int trackId = -1;
        std::array<bool, 128> held {};
        bool pedal = false;
    };

    static Track* findIn (const TrackList& list, int trackId);
    static void routeInput (const TrackList& list, InputRoute& route, int targetId,
                            const juce::MidiBuffer& midi, int numSamples);
    void recordSegment (const juce::MidiBuffer& keyboardMidi, int offset, int length,
                        double startBeat, double endBeat, double beatsPerSample);
    void applyRecordedEvents();
    void writeTake (NoteList take);

    // Suonare di nascosto: la sessione tiene il lucchetto, la scheda audio intanto riceve silenzio
    juce::CriticalSection offlineLock;

    struct OfflineCapture
    {
        const std::vector<int>* trackIds = nullptr;
        std::vector<juce::AudioBuffer<float>>* audio = nullptr;
        std::vector<LatencyDelay>* delays = nullptr; // il suono preso aspetta il resto del mix (compensazione)
        bool preFader = true;
    };

    OfflineCapture offlineCapture; // solo il thread della sessione
    void captureTrack (const Track& track, const juce::AudioBuffer<float>& region, int numSamples, bool preFader);

    double currentSampleRate = 44100.0;
    int currentBlockSize = 512;
    juce::AudioBuffer<float> masterBuffer { 2, 4096 }; // la somma dei canali, solo thread audio

    // La compensazione (solo thread audio): le tracce fuori dai gruppi aspettano i gruppi (direct), tutto aspetta i
    // ritorni (late), il metronomo aspetta tutto (clicks). In questo blocco: dove arrivano tracce, gruppi, ritorni
    juce::AudioBuffer<float> directBuffer { 2, 4096 }, lateBuffer { 2, 4096 }, clickBuffer { 2, 4096 };
    LatencyDelay directDelay, lateDelay, clickDelay;
    int tracksLatency = 0, groupsLatency = 0, returnsLatency = 0, captureLatency = 0;
    std::atomic<int> compensation { 0 };
    void clearLatencyDelays();
    std::array<ReturnTrack, maxReturns> returns;
    std::array<GroupTrack, maxGroups> groups;
    void moveTrackTo (int trackId, int position); // la sposta nella lista delle tracce
    std::atomic<int> numReturns { 2 };
    juce::MidiBuffer noMidi;                          // per gli effetti, che non ricevono note

    // Il sidechain: chi lo chiede, i canali sorgente suonano per primi (così il suono è di questo blocco; una
    // sorgente che suona dopo, come un gruppo per una traccia, arriva con un blocco di ritardo). Solo thread audio
    class SidechainLookup final : public Sidechain::Source
    {
    public:
        explicit SidechainLookup (AudioEngine& engineToUse) : engine (engineToUse) {}
        const juce::AudioBuffer<float>* find (const Sidechain::Request& request) const override;
        const TrackList* tracks = nullptr; // le tracce di questo blocco

    private:
        AudioEngine& engine;
    };

    SidechainLookup sidechainLookup { *this };

    // Le note delle tracce MIDI per gli effetti che suonano (il Vocoder, il Resonator): quelle di questo blocco, già pronte prima
    // che suoni qualunque traccia. Solo thread audio
    class NotesLookup final : public Sidechain::NotesSource
    {
    public:
        const juce::MidiBuffer* notesOf (int trackId) const override;
        const TrackList* tracks = nullptr; // le tracce di questo blocco
    };

    NotesLookup notesLookup;
    std::vector<Track*> renderOrder; // l'ordine in cui suonano le tracce in questo blocco
    SidechainTaps* tapsFor (const TrackList& list, Sidechain::Kind kind, int index);
    void prepareSidechains (const TrackList& list);
    void feedPluginInput (Track& track, juce::AudioBuffer<float>& region, int numSamples); // l'ingresso di un synth plugin

    // Le tracce: la finestra cambia "tracks" e pubblica una copia per il thread audio
    TrackList tracks;
    std::shared_ptr<const TrackList> publishedTracks;
    std::vector<std::shared_ptr<const TrackList>> retiredTracks; // liberate qui, mai dal thread audio
    std::shared_ptr<Track> solPreview;                            // la finestra; il thread audio legge publishedPreview
    std::shared_ptr<Track> publishedPreview;                      // con std::atomic_load / atomic_store
    std::vector<std::shared_ptr<Track>> retiredPreviews;
    std::atomic<int> selectedTrackId { 0 };
    std::atomic<int> armedTrackId { -1 };
    std::atomic<int> previewTrackId { -1 };
    int nextTrackId = 1;

    // Le note arrivano dal thread MIDI con il loro istante; i collector le
    // consegnano al thread audio alla posizione giusta dentro ogni blocco.
    // Tastiera e anteprima sono separate: solo la tastiera viene registrata.
    juce::MidiMessageCollector keyboardCollector, previewCollector;
    juce::MidiBuffer keyboardMidi, previewMidi;

    InputRoute keyboardRoute, previewRoute; // solo thread audio

    // Registrazione: il thread audio scrive gli eventi qui, la finestra li legge
    std::atomic<bool> recording { false };
    std::atomic<bool> recordStartPending { false };
    std::atomic<int> recordingLatency { 0 };
    std::atomic<double> recordPosition { 0.0 };
    juce::AbstractFifo recordFifo { 2048 };
    std::array<RecordedEvent, 2048> recordBuffer;

    // Solo thread audio
    bool firstRecordedSegment = true;
    double lastRecordedEnd = 0.0;
    double unwrapOffset = 0.0; // battiti aggiunti a ogni giro del loop

    // Gli ingressi della scheda: per ogni ingresso, il canale del buffer dove arriva (-1 = spento)
    std::array<std::atomic<int>, maxInputs> inputSlots;
    juce::AudioBuffer<float> inputBuffer { maxInputs, 4096 }; // solo thread audio: gli ingressi di questo blocco

    static constexpr int tunerSize = 1 << 15;
    std::atomic<int> tunerTrackId { -1 };
    std::atomic<bool> tunerSilent { false };
    std::unique_ptr<float[]> tunerRing { new float[tunerSize] {} };
    std::atomic<juce::int64> tunerWritten { 0 };
    bool inputsThisBlock = false;                             // solo thread audio
    std::atomic<int> inputLatency { 0 };

    // Registrazioni audio: chi scrive i file su disco, e quelle chiuse che aspettano la fine dell'ultimo blocco
    juce::TimeSliceThread takeWriterThread { "Sol DAW: registrazione audio" };
    std::vector<std::pair<int, std::shared_ptr<AudioTake>>> activeTakes, finishingTakes; // solo finestra

    // Solo thread della finestra
    NoteRecorder recorder;
    int recordTrackId = -1;
    ClipList clipsBeforeTake; // i clip della traccia prima della registrazione
    bool takeOpened = false;  // il primo tasto apre un passo di annullamento

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AudioEngine)
};
