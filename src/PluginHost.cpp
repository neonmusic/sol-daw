#include "PluginHost.h"
#include "PluginLibrary.h"

PluginHost::PluginHost()
    : juce::AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo())
                                             .withOutput ("Output", juce::AudioChannelSet::stereo()))
{
}

PluginHost::~PluginHost()
{
    if (plugin != nullptr)
        plugin->removeListener (this);
}

bool PluginHost::load (const juce::PluginDescription& wanted, juce::String& error)
{
    description = wanted;
    juce::SharedResourcePointer<PluginLibrary> library;
    auto inner = library->formats().createPluginInstance (wanted, currentRate, currentBlock, error);

    if (inner == nullptr)
    {
        if (error.isEmpty())
            error = "Not found on this computer";

        return false;
    }

    prepareInner (*inner);
    inner->addListener (this);

    std::unordered_map<juce::String, int> index;

    for (auto* parameter : inner->getParameters())
        index[idOf (*parameter)] = parameter->getParameterIndex();

    std::unique_ptr<juce::AudioPluginInstance> old;

    {
        const juce::ScopedLock sl (swapLock);
        old = std::move (plugin);
        plugin = std::move (inner);
        parameterIndex = std::move (index);
        scratch.setSize (std::max ({ 2, plugin->getTotalNumInputChannels(), plugin->getTotalNumOutputChannels() }), currentBlock);
    }

    lastTouched.store (-1);

    if (old != nullptr)
        old->removeListener (this);

    savedState.reset();
    setLatencySamples (plugin->getLatencySamples());
    return true;
}

// Ingresso e uscita stereo, niente sidechain: la catena dà due canali
void PluginHost::prepareInner (juce::AudioPluginInstance& inner)
{
    inner.disableNonMainBuses();
    auto layout = inner.getBusesLayout();

    if (! layout.inputBuses.isEmpty())
        layout.inputBuses.getReference (0) = juce::AudioChannelSet::stereo();

    if (! layout.outputBuses.isEmpty())
        layout.outputBuses.getReference (0) = juce::AudioChannelSet::stereo();

    inner.setBusesLayout (layout); // se il plugin non vuole, resta come piace a lui (scratch fa da ponte)
    inner.setPlayHead (getPlayHead());
    inner.setRateAndBufferSizeDetails (currentRate, currentBlock);
    inner.prepareToPlay (currentRate, currentBlock);
}

bool PluginHost::hasAudioInput() const
{
    if (plugin == nullptr || plugin->getBusCount (true) == 0)
        return false;

    const auto* bus = plugin->getBus (true, 0);
    return bus != nullptr && bus->isEnabled() && bus->getNumberOfChannels() > 0;
}

void PluginHost::setInputSource (Sidechain::Kind kind, int index)
{
    inputIndex.store (index);
    inputKind.store ((int) kind);
}

void PluginHost::setInputTap (Sidechain::Tap tap)
{
    inputTap.store ((int) tap);
}

Sidechain::Request PluginHost::inputRequest() const
{
    return { (Sidechain::Kind) inputKind.load(), inputIndex.load(), (Sidechain::Tap) inputTap.load() };
}

juce::String PluginHost::idOf (juce::AudioProcessorParameter& parameter)
{
    if (auto* hosted = dynamic_cast<juce::HostedAudioProcessorParameter*> (&parameter))
        return hosted->getParameterID();

    if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*> (&parameter))
        return withId->getParameterID();

    return juce::String (parameter.getParameterIndex());
}

juce::AudioProcessorParameter* PluginHost::findParameter (const juce::String& id) const
{
    if (plugin == nullptr)
        return nullptr;

    const auto found = parameterIndex.find (id);
    const auto& parameters = plugin->getParameters();
    return found != parameterIndex.end() && juce::isPositiveAndBelow (found->second, parameters.size()) ? parameters[found->second] : nullptr;
}

bool PluginHost::setParameterValue (const juce::String& id, float value)
{
    const juce::ScopedTryLock sl (swapLock); // lo si sta cambiando proprio adesso: questo giro si salta

    if (! sl.isLocked())
        return false;

    auto* parameter = findParameter (id);

    if (parameter == nullptr)
        return false;

    if (std::abs (parameter->getValue() - value) > 1.0e-5f)
        parameter->setValueNotifyingHost (value);

    return true;
}

juce::String PluginHost::lastTouchedParameter() const
{
    const auto index = lastTouched.load();

    if (plugin == nullptr || ! juce::isPositiveAndBelow (index, plugin->getParameters().size()))
        return {};

    return idOf (*plugin->getParameters()[index]);
}

const juce::String PluginHost::getName() const
{
    return description.name.isNotEmpty() ? description.name : juce::String ("Plugin");
}

void PluginHost::prepareToPlay (double newSampleRate, int newBlockSize)
{
    const juce::ScopedLock sl (swapLock);
    currentRate = newSampleRate;
    currentBlock = newBlockSize;

    if (plugin != nullptr)
    {
        plugin->setPlayHead (getPlayHead()); // il tempo del brano (EffectChain::playHead)
        plugin->setRateAndBufferSizeDetails (newSampleRate, newBlockSize);
        plugin->prepareToPlay (newSampleRate, newBlockSize);
        scratch.setSize (std::max ({ 2, plugin->getTotalNumInputChannels(), plugin->getTotalNumOutputChannels() }), newBlockSize);
        setLatencySamples (plugin->getLatencySamples());
    }
}

void PluginHost::releaseResources()
{
    const juce::ScopedLock sl (swapLock);

    if (plugin != nullptr)
        plugin->releaseResources();
}

void PluginHost::reset()
{
    const juce::ScopedLock sl (swapLock);

    if (plugin != nullptr)
        plugin->reset();
}

void PluginHost::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    const juce::ScopedTryLock sl (swapLock);

    // Mancante, o lo si sta cambiando proprio adesso: il suono passa com'è
    if (! sl.isLocked() || plugin == nullptr)
        return;

    const auto numSamples = buffer.getNumSamples();
    const auto needed = std::max (plugin->getTotalNumInputChannels(), plugin->getTotalNumOutputChannels());

    if (needed <= buffer.getNumChannels())
    {
        plugin->processBlock (buffer, midi);
        return;
    }

    // Il plugin vuole più canali di due: si lavora su una copia larga quanto lui
    if (scratch.getNumChannels() < needed || scratch.getNumSamples() < numSamples)
        return; // non preparato per questo blocco (non succede: prepareToPlay lo misura)

    juce::AudioBuffer<float> wide (scratch.getArrayOfWritePointers(), needed, numSamples);
    wide.clear();

    for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
        wide.copyFrom (channel, 0, buffer, channel, 0, numSamples);

    plugin->processBlock (wide, midi);

    for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
        buffer.copyFrom (channel, 0, wide, channel, 0, numSamples);
}

double PluginHost::getTailLengthSeconds() const
{
    return plugin != nullptr ? plugin->getTailLengthSeconds() : 0.0;
}

int PluginHost::getNumPrograms()
{
    return plugin != nullptr ? std::max (1, plugin->getNumPrograms()) : 1;
}

int PluginHost::getCurrentProgram()
{
    return plugin != nullptr ? plugin->getCurrentProgram() : 0;
}

void PluginHost::setCurrentProgram (int index)
{
    if (plugin != nullptr)
        plugin->setCurrentProgram (index);
}

const juce::String PluginHost::getProgramName (int index)
{
    return plugin != nullptr ? plugin->getProgramName (index) : juce::String();
}

void PluginHost::audioProcessorChanged (juce::AudioProcessor* processor, const juce::AudioProcessorListener::ChangeDetails& details)
{
    if (details.latencyChanged && processor != nullptr)
        setLatencySamples (processor->getLatencySamples());
}

//==============================================================================
// Nel brano: <PluginHost inputSource="track:5" inputTap="1"><PLUGIN .../> (la descrizione) <State>base64</State></PluginHost>
// (inputSource solo se ascolta un canale)

std::unique_ptr<juce::XmlElement> PluginHost::getStateXml()
{
    auto xml = std::make_unique<juce::XmlElement> ("PluginHost");

    if (const auto request = inputRequest(); request.kind != Sidechain::Kind::none)
    {
        xml->setAttribute ("inputSource", Sidechain::toText (request.kind, request.index));
        xml->setAttribute ("inputTap", (int) request.tap);
    }

    xml->addChildElement (description.createXml().release());

    juce::MemoryBlock state;

    if (plugin != nullptr)
        plugin->getStateInformation (state);
    else
        state = savedState;

    xml->createNewChildElement ("State")->addTextElement (state.toBase64Encoding());
    return xml;
}

bool PluginHost::setStateXml (const juce::XmlElement& xml)
{
    if (! xml.hasTagName ("PluginHost"))
        return false;

    juce::PluginDescription saved;

    if (auto* savedPlugin = xml.getChildByName ("PLUGIN"))
        saved.loadFromXml (*savedPlugin);

    juce::MemoryBlock state;

    if (auto* stateElement = xml.getChildByName ("State"))
        state.fromBase64Encoding (stateElement->getAllSubText());

    // Lo stesso plugin già caricato: solo le regolazioni. Un altro (o nessuno): si carica
    const auto same = plugin != nullptr && description.isDuplicateOf (saved);
    juce::String error;

    if (same || load (saved, error))
    {
        if (state.getSize() > 0)
            plugin->setStateInformation (state.getData(), (int) state.getSize());
    }
    else
    {
        unload();
        description = saved;
        savedState = state;
    }

    // Il canale che entra nel suo ingresso (dopo: unload lo azzera)
    const auto [kind, index] = Sidechain::fromText (xml.getStringAttribute ("inputSource"));
    setInputSource (kind, index);
    setInputTap ((Sidechain::Tap) juce::jlimit (0, 2, xml.getIntAttribute ("inputTap", (int) Sidechain::Tap::postEffects)));
    return true;
}

void PluginHost::unload()
{
    std::unique_ptr<juce::AudioPluginInstance> old;

    {
        const juce::ScopedLock sl (swapLock);
        old = std::move (plugin);
        parameterIndex.clear();
    }

    if (old != nullptr)
        old->removeListener (this);

    lastTouched.store (-1);
    setInputSource (Sidechain::Kind::none, -1);
    description = {};
    savedState.reset();
    setLatencySamples (0);
}

void PluginHost::getStateInformation (juce::MemoryBlock& destData)
{
    copyXmlToBinary (*getStateXml(), destData);
}

void PluginHost::setStateInformation (const void* data, int sizeInBytes)
{
    if (const auto xml = getXmlFromBinary (data, sizeInBytes))
        setStateXml (*xml);
}
