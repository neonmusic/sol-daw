#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "DrumVoice.h"
#include "DrumSpace.h"
#include "../NoteChannel.h"

// Sol Drum nel formato standard dei plugin (AudioProcessor), come Synth e Sampler: 16 pad sui tasti dal C-2,
// all'inizio con i 16 suoni della 808 creati dal codice. Ogni pad può prendere un altro suono di Sol Drum (DrumSounds:
// 606, 707, 909, Electro, Synthwave, Drum and bass) o un tuo campione (con Inizio, Fine, Al contrario, Semitoni e
// Cent), essere svuotato o tornare al suo suono. I kit già pronti cambiano tutti i pad in una volta.
// Ogni pad ha Livello, Pan, Tono, Fade in (l'attacco), Decadimento, una manopola di carattere, Taglio, Fade out (i
// campioni), Release, Muto, Solo e il gruppo di chiusura (un colpo zittisce gli altri pad del suo gruppo, come il
// charleston chiuso con l'aperto). Per tutta la batteria: Volume, Drive (saturazione) e Vel → livello.
// Con Release al massimo ("One shot", come all'inizio) i colpi suonano fino alla fine, come nella 808: il rilascio
// del tasto non li ferma; più corto, lasciato il tasto il colpo sfuma in quel tempo.
// Come il Sampler, il kit si ricorda il percorso dei campioni, non li copia.
// Un pad con un suono di ENGINE che usa lo Space ha il suo piccolo riverbero (o eco): i colpi ci mandano la loro parte.
class SolDrumProcessor final : public juce::AudioProcessor
{
public:
    static constexpr int maxVoices = 32;
    static constexpr auto stateType = "SolDrum1"; // il nome dello stato nel brano e nei preset
    static constexpr auto defaultKitName = "808 Classic";

    SolDrumProcessor();

    const juce::String getName() const override { return "Sol Drum"; }

    void prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock) override;
    void releaseResources() override {}
    void reset() override; // ferma tutti i colpi subito
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override;
    using AudioProcessor::processBlock;

    double getTailLengthSeconds() const override { return 5.0; } // anche la coda dello Space più lungo
    bool acceptsMidi() const override            { return true; }
    bool producesMidi() const override           { return false; }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    int getNumPrograms() override                               { return 1; }
    int getCurrentProgram() override                            { return 0; }
    void setCurrentProgram (int) override                       {}
    const juce::String getProgramName (int) override            { return {}; }
    void changeProgramName (int, const juce::String&) override  {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // --- Thread della finestra ---
    std::unique_ptr<juce::XmlElement> getStateXml();
    bool setStateXml (const juce::XmlElement& state); // false se non è uno stato di Sol Drum
    bool isAtDefaults() const;

    juce::String getKitName() const;
    void setKitName (const juce::String& name);

    // I campioni sui pad. loadPadSample: se il file non si legge resta tutto com'era (error dice perché).
    bool loadPadSample (int pad, const juce::File& file, juce::String* error = nullptr);
    void clearPad (int pad);   // "Clear pad": niente suono, nemmeno l'808
    void restorePad (int pad); // "Back to ...": il suono fatto da Sol Drum e le manopole di quando era nuovo

    // I suoni fatti da Sol Drum: quello di un pad (anche se ora suona un campione o è vuoto), sceglierne un altro
    // (via il campione, manopole come nuove, il gruppo di chiusura del suono), un kit già pronto (tutti i pad)
    const DrumSounds::Sound& getPadBuiltIn (int pad) const;
    void setPadSound (int pad, const DrumSounds::Sound& sound);
    void loadReadyKit (const DrumSounds::Kit& kit);

    // I suoni fatti con ENGINE: quello del pad (nullptr se non ne ha uno), metterne uno. asNew: le manopole del pad
    // ripartono da lui (un suono dalla tua libreria); false mentre lo cambi in ENGINE (restano come sono)
    std::shared_ptr<const DrumSounds::Custom> getPadCustom (int pad) const;
    void setPadCustom (int pad, DrumSounds::Custom sound, bool asNew);

    // Il nome della quarta manopola del pad e da dove viene il suono ("909 sound", "ENGINE sound")
    juce::String getPadCharacterName (int pad) const;
    juce::String getPadOrigin (int pad) const;

    DrumKit::Sound getPadSound (int pad) const; // sample, uno degli 808, oppure none (vuoto o campione che manca)
    std::shared_ptr<const AudioSample> getPadSample (int pad) const;
    juce::File getPadSampleFile (int pad) const;
    bool isPadSampleMissing (int pad) const;
    bool hasOwnSound (int pad) const;           // campione o svuotato: "Back to the 808 sound" ha senso
    juce::StringArray getMissingSamples() const; // "3 kick.wav: /percorso/kick.wav" per ogni campione che manca

    // Il nome del pad nel pannello (il nome del file per i campioni) e quello corto di 3 lettere per il Tracker
    juce::String getPadName (int pad) const;
    juce::String getPadShortName (int pad) const;

    // Un clic sul pad nel pannello: suona al prossimo blocco audio
    void audition (int pad);

    // Quanti colpi ha suonato il pad (cresce a ogni colpo): il pannello lo fa lampeggiare
    int getHitCount (int pad) const { return hitCounts[(size_t) juce::jlimit (0, DrumKit::numPads - 1, pad)].load(); }

    // Come suona il pad adesso, con questa forza (per i colpi e per disegnarne la forma)
    DrumSettings settingsFor (int pad, float velocity) const;

    // Il pad non deve suonare: è muto, oppure un altro è in solo e lui no
    bool isPadSilent (int pad) const;

    juce::AudioProcessorValueTreeState parameters;

private:
    // Che cosa suona ogni pad oltre ai parametri: la finestra ne pubblica una copia nuova a ogni cambio
    struct PadSources
    {
        std::array<std::shared_ptr<const AudioSample>, DrumKit::numPads> samples; // nullptr: 808, vuoto o mancante
        std::array<juce::File, DrumKit::numPads> files;                           // il campione scelto (anche se manca)
        std::array<bool, DrumKit::numPads> emptied {};                            // svuotato: niente suono
        std::array<const DrumSounds::Sound*, DrumKit::numPads> builtIn = defaultSounds(); // il suono fatto da Sol Drum
        std::array<std::shared_ptr<const DrumSounds::Custom>, DrumKit::numPads> custom;   // fatto con ENGINE (vince su builtIn)
        std::array<std::shared_ptr<DrumSpace>, DrumKit::numPads> spaces; // lo Space del pad (solo se un suono lo usa); lo usa il thread audio

        static std::array<const DrumSounds::Sound*, DrumKit::numPads> defaultSounds();
    };

    struct PadParameters
    {
        std::atomic<float>* level = nullptr;
        std::atomic<float>* pan = nullptr;
        std::atomic<float>* tune = nullptr;
        std::atomic<float>* decay = nullptr;
        std::atomic<float>* character = nullptr;
        std::atomic<float>* cutoff = nullptr;
        std::atomic<float>* mute = nullptr;
        std::atomic<float>* solo = nullptr;
        std::atomic<float>* choke = nullptr;
        std::atomic<float>* cents = nullptr;
        std::atomic<float>* attack = nullptr;
        std::atomic<float>* reverse = nullptr;
        std::atomic<float>* start = nullptr;
        std::atomic<float>* end = nullptr;
        std::atomic<float>* fadeOut = nullptr;
        std::atomic<float>* release = nullptr;
    };

    static DrumKit::Sound soundOf (int pad, const PadSources& sources);
    DrumSettings settingsFor (int pad, float velocity, const PadSources& sources) const;
    std::shared_ptr<const PadSources> getSources() const { return std::atomic_load (&publishedSources); }
    void publish (PadSources sources);
    void resetPadParameters (int pad, bool forSample);
    void setPadParameter (int pad, const char* name, float value);

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    void trigger (int pad, float velocity, int channel = 1); // channel 2-16: un colpo con i suoi effetti (NoteChannel)
    void renderVoices (juce::AudioBuffer<float>& buffer, int start, int numSamples);

    std::array<PadParameters, DrumKit::numPads> pads;
    std::atomic<float>* volumeParameter = nullptr;
    std::atomic<float>* driveParameter = nullptr;
    std::atomic<float>* velocityParameter = nullptr;

    std::array<std::atomic<bool>, DrumKit::numPads> pendingAuditions {};
    std::array<std::atomic<int>, DrumKit::numPads> hitCounts {};

    juce::AudioFormatManager formats;
    std::shared_ptr<const PadSources> publishedSources;            // con std::atomic_load / atomic_store
    std::vector<std::shared_ptr<const PadSources>> keptSources;    // liberati qui, mai dal thread audio
    std::vector<std::shared_ptr<const AudioSample>> keptSamples;   // anche quelli che una voce suona ancora

    // Solo thread audio
    std::shared_ptr<const PadSources> currentSources;
    std::array<DrumVoice, maxVoices> voices;
    std::array<float, maxVoices> voiceVelocity {}; // la forza con cui è partito ogni colpo (per V nel Tracker)

    // Gli effetti dei colpi del Tracker: cosa è arrivato su ogni canale, il canale di ogni voce e la sua rotella
    // di partenza. Il reverse dei suoni fatti dal codice: il colpo calcolato prima in uno di pochi buffer (a giro)
    static constexpr int reverseSlots = 8;
    static constexpr double reverseSeconds = 2.0;
    NoteChannel::States channelStates;
    std::array<int, maxVoices> voiceChannel {};
    std::array<float, maxVoices> voiceBendStart {};
    DrumVoice reverseRenderer;
    std::array<std::vector<float>, reverseSlots> reverseBuffers;
    std::array<int, reverseSlots> reverseSlotVoice {};
    std::vector<float> reverseScratch;
    int nextReverseSlot = 0;
    size_t nextVoice = 0;
    juce::uint32 nextSeed = 1;
    double currentSampleRate = 44100.0;
    std::atomic<double> preparedRate { 44100.0 };   // per preparare gli Space nuovi sul thread della finestra
    juce::AudioBuffer<float> spaceSends;          // due canali per pad: quello che i colpi mandano allo Space
    double currentBpm = 120.0;
    juce::SmoothedValue<float> outputGain;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SolDrumProcessor)
};
