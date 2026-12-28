#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <unordered_map>
#include "effects/Sidechain.h"

// Un plugin degli altri (VST3 o LV2) dentro Sol DAW: sta nella catena dei plugin di una traccia (pagina Plugins)
// come un effetto qualunque, perché è un AudioProcessor. Dentro c'è il plugin vero; se sul computer non c'è
// (il brano viene da un altro PC) resta "mancante": il suono passa com'è e le sue regolazioni si tengono, così
// risalvando il brano non si perde niente. Lo stato salvato è il plugin (la sua descrizione) più le sue regolazioni.
class PluginHost final : public juce::AudioProcessor,
                         private juce::AudioProcessorListener
{
public:
    static constexpr auto type = "plugin"; // il tipo nella catena (EffectChain::Slot::type)

    PluginHost();
    ~PluginHost() override;

    // Carica il plugin (thread della finestra); false con il motivo in error, e resta mancante
    bool load (const juce::PluginDescription& description, juce::String& error);

    void unload(); // di nuovo vuoto (uno strumento plugin tolto dalla traccia)

    bool isMissing() const { return plugin == nullptr; }
    bool isEmpty() const { return plugin == nullptr && description.name.isEmpty(); } // mai caricato niente
    const juce::PluginDescription& getDescription() const { return description; }
    juce::AudioPluginInstance* getPlugin() const { return plugin.get(); }

    // --- Le manopole del plugin, per l'automazione (l'id è quello che dà il plugin: un numero per VST3, un nome per LV2) ---
    juce::AudioProcessorParameter* findParameter (const juce::String& id) const; // thread della finestra
    static juce::String idOf (juce::AudioProcessorParameter& parameter);
    bool setParameterValue (const juce::String& id, float value); // anche dal thread audio (le curve mentre suona)

    // --- L'ingresso audio di un synth plugin (AUDIO PLANET di BESSEL...): il suono di un altro canale entra nel suo
    // ingresso principale, preso in un punto come il sidechain del Compressor. Si salva nel brano con il plugin ---
    bool hasAudioInput() const; // il plugin ha un ingresso acceso (thread della finestra)
    void setInputSource (Sidechain::Kind kind, int index);
    void setInputTap (Sidechain::Tap tap);
    Sidechain::Request inputRequest() const; // thread audio: legge solo valori atomici

    // L'ultima manopola toccata con il mouse nel pannello del plugin ("Automate" la propone per prima); vuoto se nessuna
    juce::String lastTouchedParameter() const;

    // --- AudioProcessor ---
    const juce::String getName() const override;
    void prepareToPlay (double newSampleRate, int newBlockSize) override;
    void releaseResources() override;
    void reset() override;
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override;
    using juce::AudioProcessor::processBlock;
    double getTailLengthSeconds() const override;
    bool acceptsMidi() const override  { return true; }
    bool producesMidi() const override { return false; }
    bool hasEditor() const override    { return false; } // la finestra del plugin apre il pannello del plugin vero
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int, const juce::String&) override {}

    // Lo stato come XML (lo strumento della traccia nel brano) o in binario (la catena dei plugin)
    std::unique_ptr<juce::XmlElement> getStateXml();
    bool setStateXml (const juce::XmlElement& xml); // false se non è lo stato di un plugin

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

private:
    void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
    void audioProcessorParameterChangeGestureBegin (juce::AudioProcessor*, int index) override { lastTouched.store (index); }
    void audioProcessorChanged (juce::AudioProcessor*, const juce::AudioProcessorListener::ChangeDetails& details) override;
    void prepareInner (juce::AudioPluginInstance& inner);

    juce::PluginDescription description;
    std::unique_ptr<juce::AudioPluginInstance> plugin;
    juce::MemoryBlock savedState; // le regolazioni di un plugin mancante, tenute com'erano
    std::unordered_map<juce::String, int> parameterIndex; // id → posto fra i parametri (si rifà a ogni load)
    std::atomic<int> lastTouched { -1 };
    std::atomic<int> inputKind { (int) Sidechain::Kind::none }, inputIndex { -1 }, inputTap { (int) Sidechain::Tap::postEffects };

    juce::CriticalSection swapLock; // il thread audio non usa il plugin mentre lo si cambia
    juce::AudioBuffer<float> scratch; // per i plugin con più di 2 canali
    double currentRate = 44100.0;
    int currentBlock = 512;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginHost)
};
