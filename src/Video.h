#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include <optional>
#include <vector>

// La traccia video (PICTURE): un film su cui comporre. Sol DAW non legge i video da sé e non porta FFmpeg dentro di sé:
// usa i programmi ffmpeg e ffprobe già installati sul computer, come programmi a parte (se mancano, una finestrella
// spiega come installarli). All'import FFmpeg prepara una copia leggera: i fotogrammi piccoli in JPEG (alti 360 punti),
// nella cartella "Video cache" dei documenti di Sol DAW, e i tagli di scena. Il video non si tocca mai.
// Il tempo del video è in secondi: il fotogramma 0 sta a startSeconds del brano; cambiando il BPM le immagini
// restano dove sono in secondi.
namespace Video
{
    // Quello che ffprobe dice del file
    struct Info
    {
        int width = 0, height = 0;
        double fps = 0.0;            // fotogrammi al secondo (23.976 = 24000/1001)
        double durationSeconds = 0.0;
        bool hasAudio = false;
        juce::String codec;

        int frameCount() const { return fps > 0.0 ? (int) std::floor (durationSeconds * fps + 0.5) : 0; }
    };

    // Il montaggio leggero: un pezzo del video (da "in" a "out", in secondi del file) messo a "at" secondi del brano,
    // con la sua dissolvenza all'inizio e alla fine (dal nero e verso il nero, o verso quello che c'è sotto). Se un
    // pezzo comincia sopra quello prima, nel tratto in comune c'è una dissolvenza incrociata
    // speed: la velocità del pezzo (0.5 = rallentato, lungo il doppio sul brano; 2 = veloce). guideAudio: l'audio guida
    // di questo pezzo si sente (stirato alla stessa velocità, con la stessa intonazione) o tace
    struct Piece
    {
        double in = 0.0, out = 0.0;
        double at = 0.0;
        double fadeIn = 0.0, fadeOut = 0.0;
        double speed = 1.0;
        bool guideAudio = true;

        static constexpr double minimumSpeed = 0.1, maximumSpeed = 4.0;

        double sourceLength() const { return out - in; }             // in secondi del file
        double length() const { return (out - in) / speed; }         // in secondi del brano
        double end() const { return at + length(); }
        double sourceAt (double t) const { return in + t * speed; }  // t secondi dopo l'inizio del pezzo: quel punto del file
        bool isNormalSpeed() const { return std::abs (speed - 1.0) < 1.0e-6; }
    };

    // Uno strato dell'immagine a un certo punto: quale fotogramma e quanto si vede (dal basso verso l'alto, sul nero)
    struct Layer
    {
        int frame = -1;
        float opacity = 0.0f;
    };

    // Il video del brano (uno solo)
    struct Picture
    {
        juce::File file;              // vuoto: nessun video
        double startSeconds = 0.0;    // dove comincia (il primo pezzo), in secondi del brano
        bool visible = true;          // la corsia aperta
        Info info;
        std::vector<double> cuts;     // i tagli di scena, in secondi del video
        bool timecodeRuler = false;   // il timecode sul righello, accanto alle battute (anche senza video)
        std::vector<Piece> pieces;    // il montaggio, in ordine di "at"; vuoto = il video intero da startSeconds
        int laneHeight = 84;          // l'altezza della corsia PICTURE (si tira dal bordo in basso)

        bool isEmpty() const { return file == juce::File(); }
        double endSeconds() const;    // dove finisce l'ultimo pezzo

        // I pezzi: quelli del montaggio, o il video intero come pezzo solo
        std::vector<Piece> effectivePieces() const;
        bool isEdited() const { return ! pieces.empty(); } // c'è un montaggio: l'esportazione ricomprime le immagini

        // Rimette in ordine dopo una modifica: pezzi validi, in ordine; un pezzo solo, intero e senza dissolvenze torna
        // "il video intero" (così l'esportazione copia le immagini com'erano); startSeconds = il primo pezzo
        void tidy();

        // Gli strati che si vedono a quel punto del brano (al più 3, dal basso); quanti
        int layersAt (double songSeconds, std::array<Layer, 3>& layers) const;

        // Il fotogramma più in alto che si vede a quel punto del brano (in secondi); -1 nessuno
        int frameAt (double songSeconds) const;

        // Quanto è la dissolvenza all'inizio del pezzo index: la sua, o (se comincia sopra quello prima) almeno il
        // tratto in comune
        double effectiveFadeIn (const std::vector<Piece>& all, size_t index) const;
    };

    // --- I programmi ---
    juce::File findProgram (const juce::String& name); // nel PATH (vuoto se non c'è)
    bool isAvailable();                                  // ffmpeg e ffprobe ci sono

    // ffprobe sul file; nullopt (con il motivo in error) se non è un video leggibile
    std::optional<Info> probe (const juce::File& file, juce::String* error = nullptr);

    // I pezzi letti dai programmi (per i test)
    double parseRate (const juce::String& rate);                      // "24000/1001" → 23.976
    std::optional<Info> parseProbe (const juce::String& json);
    std::vector<double> parseCuts (const juce::String& showinfoOutput); // "pts_time:12.5" di showinfo

    // --- La copia leggera ---
    juce::File cacheRoot();                          // ~/Musica/Sol DAW/Video cache
    juce::File cacheFolderFor (const juce::File& file); // una cartella per file (nome, grandezza, data)
    juce::File frameFile (const juce::File& cacheFolder, int frame); // f000001.jpg (da 0: f000001 è il fotogramma 0)
    bool isPrepared (const juce::File& cacheFolder);
    std::vector<double> readCuts (const juce::File& cacheFolder);

    // Prepara la copia leggera e cerca i tagli, in un thread a parte; si può fermare. Alla fine (nel thread dei
    // messaggi) chiama onDone con l'esito
    class Preparation final : private juce::Thread
    {
    public:
        Preparation (const juce::File& video, const Info& info, std::function<void (bool ok, const juce::String& error)> onDone);
        ~Preparation() override; // ferma FFmpeg se sta ancora lavorando

        float getProgress() const { return progress.load(); } // da 0 a 1
        bool isFindingCuts() const { return findingCuts.load(); }

    private:
        void run() override;
        // output: quello che ha scritto (nullptr: non serve); la barra va da "from" a "to" mentre lavora
        bool runProgram (const juce::StringArray& arguments, juce::String* output, double totalSeconds, float from, float to);

        const juce::File video;
        const Info info;
        const juce::File folder;
        std::function<void (bool, const juce::String&)> onDone;
        std::atomic<float> progress { 0.0f };
        std::atomic<bool> findingCuts { false };
        juce::CriticalSection processLock;
        juce::ChildProcess* running = nullptr; // per fermarlo da fuori (la lettura può aspettare a lungo)
    };

    // I fotogrammi piccoli per la corsia: caricati da un thread a parte e tenuti in memoria (al massimo qualche
    // centinaio). get dà quello che c'è già (un'immagine vuota se non ancora), e lo chiede se manca; onLoaded viene
    // chiamata nel thread dei messaggi quando ne arriva uno nuovo
    class Thumbnails final : private juce::Thread
    {
    public:
        explicit Thumbnails (int heightToUse, int capacityToUse = 400); // capacity: quanti ne tiene in memoria
        ~Thumbnails() override;

        void setFolder (const juce::File& cacheFolder); // un altro video: si svuota
        void setHeight (int newHeight);                  // fotogrammi più grandi o più piccoli: si svuota
        juce::Image get (int frame);

        std::function<void()> onLoaded;

    private:
        void run() override;

        int height;
        const int capacity;
        juce::CriticalSection lock;
        juce::File folder;
        std::map<int, juce::Image> images;
        std::vector<int> order;   // per buttare i più vecchi
        std::vector<int> wanted;  // da caricare, l'ultimo chiesto per primo
        juce::WaitableEvent wake;
        std::shared_ptr<bool> alive = std::make_shared<bool> (true); // per le chiamate arrivate dopo la fine
    };

    // La finestrella "FFmpeg is needed": il comando da copiare (o il sito), "Check again". onFound se ora c'è
    void showMissingWindow (juce::Component* near, std::function<void()> onFound);

    // L'audio del video come traccia guida: estratto da FFmpeg in un WAV (nella copia leggera), messo in una traccia
    // audio con una clip che si chiama così (la corsia la tiene allineata al video, anche cambiando il BPM)
    inline const juce::String guideClipName { "Picture audio (guide)" };
    juce::File guideAudioFile (const juce::File& video); // audio.wav nella cartella della copia leggera
    bool extractAudio (const juce::File& video, const juce::File& wav, juce::String* error = nullptr); // aspetta la fine

    // --- L'esportazione: il video originale (non ricompresso) con il mix al posto del suo audio ---
    // L'estensione del file esportato: la stessa del video se il contenitore lo permette (mp4, mov, m4v, mkv, webm),
    // se no mkv; con l'audio non compresso (PCM) mov o mkv
    juce::String exportExtension (const juce::File& video, bool uncompressedAudio, bool edited = false); // montaggio: mp4 (o mov)

    // Gli argomenti di FFmpeg: il video copiato com'è, il mix come audio (AAC 320 kbps, Opus per webm, o PCM 24 bit),
    // lungo quanto il video. mixOffset: da che secondo del mix si comincia (il mix parte dall'inizio del brano)
    juce::StringArray muxArguments (const juce::File& ffmpeg, const juce::File& video, const juce::File& mix, const juce::File& output,
                                    bool uncompressedAudio, double seconds, double mixOffset = 0.0);

    // Con il montaggio le immagini si ricompongono (pezzi, neri, dissolvenze) e si ricomprimono: H.264 di alta qualità
    // (o MPEG-4 se FFmpeg non ha x264). Il tratto va dall'inizio del primo pezzo alla fine dell'ultimo
    // I pezzi con una velocità diversa si allungano o si accorciano (setpts); smoothSlowMotion: nei pezzi rallentati
    // FFmpeg inventa i fotogrammi in mezzo (minterpolate, molto più lento) invece di ripeterli
    juce::StringArray editArguments (const juce::File& ffmpeg, const Picture& picture, const juce::File& mix, const juce::File& output,
                                     bool uncompressedAudio, bool withX264, bool smoothSlowMotion = false);
    bool hasEncoder (const juce::String& name); // FFmpeg sa scrivere con quel codificatore (si chiede una volta)

    // Lancia FFmpeg e aspetta, con la barra (da -progress) e la possibilità di fermarlo; errors: quello che ha detto
    bool runFFmpeg (const juce::StringArray& arguments, double totalSeconds, const std::function<void (float)>& onProgress,
                    const std::function<bool()>& shouldStop, juce::String* errors = nullptr);

    // Come si salva nel brano (<Picture ...>) e si rilegge; folder: la cartella del brano (percorso relativo)
    std::unique_ptr<juce::XmlElement> toXml (const Picture& picture, const juce::File& folder);
    Picture fromXml (const juce::XmlElement& xml, const juce::File& folder);

    // Per i nomi: 1:02:03:12 → "01:02:03:12" (ore, minuti, secondi, fotogrammi)
    juce::String timecode (double seconds, double fps);
}
