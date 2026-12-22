#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "SolSynthVoice.h"
#include "SynthFx.h"
#include "SynthArp.h"

// Sol Synth nel formato standard dei plugin (AudioProcessor): per Sol DAW è intercambiabile con i synth esterni, e
// tutti i suoi parametri sono automatizzabili. Due oscillatori (onde classiche o le tabelle di ENGINE, Unison, SYNC,
// FM, RING), sub e rumore, il filtro con il suo inviluppo, Drive, l'inviluppo del volume, 16 voci (Poly) o una sola
// (Mono, Legato) con il glide, due LFO e un inviluppo in più che muovono quello che vuoi (anche a tempo del brano).
// LAB per le cose strane (le scale storte, il nastro, l'onda piegata, i bit, il caso), gli effetti dopo (Chorus, Delay,
// Space) e l'arpeggiatore prima delle voci (con DRILL). I parametri di Sol Synth 1 (waveform, attack, decay, sustain, release, volume) restano gli stessi: i brani di
// prima suonano identici.
class SolSynthProcessor final : public juce::AudioProcessor
{
public:
    static constexpr int numVoices = 16;
    static constexpr int scopeSize = 4096;

    SolSynthProcessor();

    const juce::String getName() const override { return "Sol Synth 1"; }

    void prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock) override;
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override;
    using AudioProcessor::processBlock;

    double getTailLengthSeconds() const override { return fxSettings().tailSeconds(); }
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

    // Uno stato salvato (brano, preset): quello che non c'è torna come appena creato (un preset di prima non si
    // porta dietro il filtro di adesso). false se non è uno stato di Sol Synth
    bool setStateXml (const juce::XmlElement& state);

    // Come suona adesso, dai parametri (anche per disegnarlo)
    SynthSettings currentSettings() const;
    SynthFxSettings fxSettings() const;
    ArpSettings arpSettings() const;

    // L'arpeggiatore (per la pagina ARP: gli ultimi step) e l'ultimo accordo suonato (per il Render)
    const SynthArp& getArp() const { return arp; }

    // Il numero da cui le note pescano Drift e CHAOS (il Render lo cambia per avere variazioni diverse)
    void setNoteSerial (juce::uint32 serial) { synth.setNoteSerial (serial); }

    // I nomi delle scale di TUNING ("Equal", "Just"...) e delle note per Root
    static const juce::StringArray& scaleNames();

    // I nomi dei bersagli delle modulazioni ("Pitch", "Cutoff"...), nell'ordine di SynthSettings::Target
    static const juce::StringArray& targetNames();

    // Le ultime uscite (mono), per il display: copia gli ultimi count campioni; true se qualcosa suona
    bool copyScope (float* destination, int count) const;

    juce::AudioProcessorValueTreeState parameters;
    juce::MidiKeyboardState keyboard; // la tastiera sullo schermo (pannello e ENGINE): le sue note entrano qui

private:
    // Il synth: in Poly come sempre; in Mono e Legato una voce sola, che ricorda i tasti tenuti
    class Engine final : public juce::Synthesiser
    {
    public:
        explicit Engine (std::atomic<float>*& modeParameter) : mode (modeParameter) {}
        void noteOn (int midiChannel, int midiNoteNumber, float velocity) override;
        void noteOff (int midiChannel, int midiNoteNumber, float velocity, bool allowTailOff) override;
        void setNoteSerial (juce::uint32 serial) { noteSerial = serial; }

    private:
        int currentMode() const { return mode != nullptr ? juce::roundToInt (mode->load()) : 0; }
        std::atomic<float>*& mode;
        juce::Array<int> held;
        float lastVelocity = 1.0f;
        juce::uint32 noteSerial = 0;
    };

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    float value (const char* id) const;

    std::atomic<float>* voiceModeParameter = nullptr;
    Engine synth { voiceModeParameter };
    juce::SmoothedValue<float> outputGain;
    std::atomic<float>* volumeParameter = nullptr;

    std::array<double, 2> freePhases {}; // gli LFO che girano liberi (senza RETRIG)
    double tempoBpm = 120.0, tempoPpq = 0.0, tapeTime = 0.0, preparedRate = 44100.0;
    SynthFx fx;
    SynthArp arp;
    juce::MidiBuffer arpOutput;
    bool tempoPlaying = false;

    std::array<float, scopeSize> scope {};
    std::atomic<int> scopeWrite { 0 };
    std::atomic<juce::uint32> lastSoundTime { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SolSynthProcessor)
};
