#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "SolSamplerVoice.h"
#include "Slices.h"

// Sol Sampler nel formato standard dei plugin (AudioProcessor), come il Sol Synth: suona un campione
// sulla tastiera. Modi Classico (finché tieni il tasto, con giro se vuoi), Un colpo (fino alla fine) e
// Fette (il campione diviso in pezzi, uno per tasto dal C-3); inizio, fine e giro si spostano sulla forma d'onda. Il brano si ricorda il percorso del file, non
// lo copia: se il file sparisce, il Sampler lo dice (isSampleMissing) e tace.
class SolSamplerProcessor final : public juce::AudioProcessor
{
public:
    static constexpr int numVoices = 16;
    static constexpr auto stateType = "SolSampler1"; // il nome dello stato nel brano e nei preset

    SolSamplerProcessor();

    const juce::String getName() const override { return "Sol Sampler"; }

    void prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock) override;
    void releaseResources() override {}
    void reset() override; // ferma tutte le voci subito
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override;
    using AudioProcessor::processBlock;

    double getTailLengthSeconds() const override { return 0.0; }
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
    // Lo stato come nel brano: i parametri e il percorso del campione
    std::unique_ptr<juce::XmlElement> getStateXml();
    bool setStateXml (const juce::XmlElement& state); // false se non è uno stato del Sol Sampler

    // Legge il campione e lo mette al posto di quello di prima (inizio, fine e giro tornano a tutto il file).
    // Se non si legge, resta il campione di prima e error dice perché.
    bool loadSample (const juce::File& file, juce::String* error = nullptr);

    std::shared_ptr<const AudioSample> getSample() const { return std::atomic_load (&published); }
    juce::File getSampleFile() const { return sampleFile; }
    bool isSampleMissing() const     { return sampleFile != juce::File() && getSample() == nullptr; }

    // Le fette (da 0 a 1 del campione). Si rifanno da sole caricando un campione; a mano si spostano.
    Slices::List getSlices() const { return *std::atomic_load (&publishedSlices); }
    void setSlices (Slices::List slices);
    void divideSlices(); // di nuovo, come dicono "Split" e "Sensitivity"

    // "Crea clip dalle fette" nel pannello: lo fa la finestra principale, che conosce le tracce
    static inline std::function<void (SolSamplerProcessor&)> onCreateSliceClip;

    // Parametri e campione come appena creato
    bool isAtDefaults() const;

    // Dove sono le voci che suonano, da 0 a 1 del campione (-1 = voce ferma)
    std::array<float, numVoices> getVoicePositions() const;

    juce::AudioProcessorValueTreeState parameters;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    void setSample (std::shared_ptr<const AudioSample> sample, const juce::File& file);
    void resetRegion();

    // Il synth che si ricorda gli effetti dei colpi del Tracker arrivati su ogni canale (NoteChannel)
    struct Engine final : public juce::Synthesiser
    {
        NoteChannel::States channelStates;

        void handleController (int midiChannel, int controllerNumber, int controllerValue) override
        {
            NoteChannel::read (channelStates, juce::MidiMessage::controllerEvent (midiChannel, controllerNumber, controllerValue));
            juce::Synthesiser::handleController (midiChannel, controllerNumber, controllerValue);
        }
    };

    Engine synth;
    juce::SmoothedValue<float> outputGain;
    juce::AudioFormatManager formats;

    // Il campione: la finestra lo pubblica, il thread audio lo prende all'inizio del blocco
    std::shared_ptr<const AudioSample> published;          // con std::atomic_load / atomic_store
    std::vector<std::shared_ptr<const AudioSample>> kept;  // liberati qui, mai dal thread audio
    juce::File sampleFile;

    // Le fette, pubblicate allo stesso modo
    std::shared_ptr<const Slices::List> publishedSlices;
    std::vector<std::shared_ptr<const Slices::List>> keptSlices;

    // Solo thread audio
    std::shared_ptr<const AudioSample> current;
    std::shared_ptr<const Slices::List> currentSlices;

    std::array<std::atomic<float>, numVoices> voicePositions;

    std::atomic<float>* modeParameter = nullptr;
    std::atomic<float>* loopParameter = nullptr;
    std::atomic<float>* reverseParameter = nullptr;
    std::atomic<float>* rootParameter = nullptr;
    std::atomic<float>* startParameter = nullptr;
    std::atomic<float>* endParameter = nullptr;
    std::atomic<float>* loopStartParameter = nullptr;
    std::atomic<float>* loopEndParameter = nullptr;
    std::atomic<float>* volumeParameter = nullptr;
    std::atomic<float>* semitonesParameter = nullptr;
    std::atomic<float>* centsParameter = nullptr;
    std::atomic<float>* attackParameter = nullptr;
    std::atomic<float>* decayParameter = nullptr;
    std::atomic<float>* sustainParameter = nullptr;
    std::atomic<float>* releaseParameter = nullptr;
    std::atomic<float>* cutoffParameter = nullptr;
    std::atomic<float>* resonanceParameter = nullptr;
    std::atomic<float>* velocityParameter = nullptr;
    std::atomic<float>* sliceByParameter = nullptr;
    std::atomic<float>* sensitivityParameter = nullptr;
    std::atomic<float>* sliceToEndParameter = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SolSamplerProcessor)
};
