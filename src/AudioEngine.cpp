#include "AudioEngine.h"
#include "Automation.h"
#include "AudioSample.h"
#include "ClipEditing.h"

namespace
{
    // Colori delle tracce nuove, a giro
    constexpr std::array<juce::uint32, 8> trackColours {
        0xff4fa3e0, 0xffe0844f, 0xff6fcf6f, 0xffd36fd3, 0xffe0c94f, 0xff4fd3c4, 0xffe05f6f, 0xff9a8cf0
    };
}

AudioEngine::AudioEngine()
{
    renderOrder.reserve (1024); // niente allocazioni nel thread audio
    EffectChain::playHead = &songPlayHead;

    // Pronti anche se una nota arriva prima dell'audio
    keyboardCollector.reset (currentSampleRate);
    previewCollector.reset (currentSampleRate);

    for (int g = 0; g < maxGroups; ++g)
        groups[(size_t) g].lanes = std::make_unique<MidiTrack> (groupLanesId (g));

    for (int r = 0; r < maxReturns; ++r)
        returns[(size_t) r].lanes = std::make_unique<MidiTrack> (returnLanesId (r));

    masterLanes = std::make_unique<MidiTrack> (masterLanesId);
    history.findTrack = [this] (int trackId) { return findLanes (trackId); };

    for (auto& slot : inputSlots)
        slot.store (-1);

    addTrack();
}

AudioEngine::~AudioEngine()
{
    if (EffectChain::playHead == &songPlayHead)
        EffectChain::playHead = nullptr;

    // Le registrazioni si chiudono prima del thread che le scrive
    for (auto& track : tracks)
        std::atomic_store (&track->take, std::shared_ptr<AudioTake>());

    activeTakes.clear();
    finishingTakes.clear();
    takeWriterThread.stopThread (2000);
}

void AudioEngine::prepareToPlay (int samplesPerBlockExpected, double sampleRate)
{
    currentSampleRate = sampleRate;
    currentBlockSize = samplesPerBlockExpected;
    metronome.prepare (sampleRate);
    samplePreview.prepare (sampleRate);
    reference.prepare (sampleRate, samplesPerBlockExpected);
    mixLoudness.prepare (sampleRate);
    masterLoudness.prepare (sampleRate);
    master.prepare (sampleRate);
    masterEffects.prepare (sampleRate, samplesPerBlockExpected);
    masterPlugins.prepare (sampleRate, samplesPerBlockExpected);
    masterBuffer.setSize (2, std::max (samplesPerBlockExpected, 4096));

    for (auto* bus : { &directBuffer, &lateBuffer, &clickBuffer })
        bus->setSize (2, std::max (samplesPerBlockExpected, 4096));

    inputBuffer.setSize (maxInputs, std::max (samplesPerBlockExpected, 4096));

    for (auto& group : groups)
    {
        group.channel.prepare (sampleRate);
        group.buffer.setSize (2, std::max (samplesPerBlockExpected, 4096));

        group.effects.prepare (sampleRate, samplesPerBlockExpected);
    }

    for (auto& returnTrack : returns)
    {
        returnTrack.channel.prepare (sampleRate);
        returnTrack.buffer.setSize (2, std::max (samplesPerBlockExpected, 4096));
        returnTrack.trackSends.setSize (2, std::max (samplesPerBlockExpected, 4096));

        returnTrack.effects.prepare (sampleRate, samplesPerBlockExpected);
    }

    keyboardCollector.reset (sampleRate);
    previewCollector.reset (sampleRate);
    keyboardMidi.ensureSize (4096); // niente allocazioni nel thread audio
    previewMidi.ensureSize (4096);

    for (auto& track : tracks)
        prepareTrack (*track);

    clearLatencyDelays();
}

void AudioEngine::clearLatencyDelays()
{
    for (auto& track : tracks)
        track->delay.clear();

    for (auto& group : groups)
        group.delay.clear();

    for (auto& returnTrack : returns)
    {
        returnTrack.sendsDelay.clear();
        returnTrack.delay.clear();
    }

    for (auto* delay : { &directDelay, &lateDelay, &clickDelay })
        delay->clear();
}

int AudioEngine::measureLatency()
{
    const auto list = std::atomic_load (&publishedTracks);
    const auto limit = LatencyDelay::capacity - 1;
    tracksLatency = groupsLatency = returnsLatency = 0;

    if (list != nullptr)
        for (auto& track : *list)
        {
            // Un synth plugin può arrivare in ritardo anche lui (lo dice il plugin): si aspetta come gli effetti
            const auto instrumentLatency = track->plays (InstrumentKind::plugin) ? std::max (0, track->pluginInstrument.getLatencySamples()) : 0;
            track->chainLatency = std::min (limit, instrumentLatency + track->plugins.latencySamples() + track->effects.latencySamples());
            tracksLatency = std::max (tracksLatency, track->chainLatency);
        }

    for (auto& group : groups)
    {
        group.chainLatency = group.used.load() ? std::min (limit, group.effects.latencySamples()) : 0;
        groupsLatency = std::max (groupsLatency, group.chainLatency);
    }

    for (int r = 0; r < numReturns.load(); ++r)
    {
        auto& returnTrack = returns[(size_t) r];
        returnTrack.chainLatency = std::min (limit, returnTrack.effects.latencySamples());
        returnsLatency = std::max (returnsLatency, returnTrack.chainLatency);
    }

    const auto total = std::min (limit, tracksLatency + groupsLatency + returnsLatency + masterEffects.latencySamples()
                                       + masterPlugins.latencySamples());
    captureLatency = std::max (0, total - tracksLatency);
    compensation.store (total);
    return total;
}

void AudioEngine::releaseResources()
{
    for (auto& track : tracks)
    {
        track->synth.releaseResources();
        track->sampler.releaseResources();
        track->drum.releaseResources();
        track->pad.releaseResources();
    }
}

void AudioEngine::prepareTrack (Track& track)
{
    track.pluginInstrument.setPlayHead (EffectChain::playHead); // il tempo del brano, per i synth plugin che lo usano

    for (auto* instrument : { (juce::AudioProcessor*) &track.synth, (juce::AudioProcessor*) &track.sampler, (juce::AudioProcessor*) &track.drum,
                              (juce::AudioProcessor*) &track.pad, (juce::AudioProcessor*) &track.pluginInstrument })
    {
        instrument->setRateAndBufferSizeDetails (currentSampleRate, currentBlockSize);
        instrument->prepareToPlay (currentSampleRate, currentBlockSize);
    }
    track.midiBuffer.ensureSize (4096);
    track.audioBuffer.setSize (2, std::max (currentBlockSize, 4096));
    track.channel.prepare (currentSampleRate);
    track.delay.clear();

    track.plugins.prepare (currentSampleRate, currentBlockSize);
    track.effects.prepare (currentSampleRate, currentBlockSize);
}

void AudioEngine::getNextAudioBlock (const juce::AudioSourceChannelInfo& bufferToFill)
{
    // Mentre suona di nascosto (Converti in audio, Esporta) la scheda riceve silenzio
    const juce::ScopedTryLock offline (offlineLock);

    if (! offline.isLocked())
    {
        bufferToFill.clearActiveBufferRegion();
        return;
    }

    keyboardMidi.clear();
    keyboardCollector.removeNextBlockOfMessages (keyboardMidi, bufferToFill.numSamples);
    renderBlock (bufferToFill, keyboardMidi, true);
}

void AudioEngine::setActiveInputs (const juce::BigInteger& active)
{
    int slot = 0;

    for (int input = 0; input < maxInputs; ++input)
        inputSlots[(size_t) input].store (active[input] ? slot++ : -1);
}

const float* AudioEngine::inputChannel (int input) const
{
    return juce::isPositiveAndBelow (input, maxInputs) ? inputBuffer.getReadPointer (input) : nullptr;
}

//==============================================================================
// Sidechain

std::vector<Sidechain::Choice> AudioEngine::sidechainChoices (const void* asking)
{
    const auto owns = [asking] (const EffectChain& chain)
    {
        return std::any_of (chain.getSlots().begin(), chain.getSlots().end(), [asking] (const auto& slot) { return slot->processor.get() == asking; });
    };

    std::vector<Sidechain::Choice> choices;

    for (const auto& track : tracks)
        if (! owns (track->effects) && &track->pluginInstrument != asking)
            choices.push_back ({ Sidechain::Kind::track, track->midi.getId(), track->midi.name });

    for (int g = 0; g < maxGroups; ++g)
        if (isGroup (g) && ! owns (groups[(size_t) g].effects))
            choices.push_back ({ Sidechain::Kind::group, g, "Group: " + groups[(size_t) g].name });

    for (int r = 0; r < numReturns.load(); ++r)
        if (! owns (returns[(size_t) r].effects))
            choices.push_back ({ Sidechain::Kind::returnTrack, r, "Return " + returnLetter (r)
                                                                   + (returns[(size_t) r].name.isNotEmpty() ? ": " + returns[(size_t) r].name : juce::String()) });

    return choices;
}

std::vector<Sidechain::Choice> AudioEngine::noteChoices (const void* asking)
{
    std::vector<Sidechain::Choice> choices;

    for (const auto& track : tracks)
    {
        if (track->isAudio)
            continue;

        const auto& slots = track->effects.getSlots();
        const auto owns = std::any_of (slots.begin(), slots.end(), [asking] (const auto& slot) { return slot->processor.get() == asking; });
        choices.push_back ({ Sidechain::Kind::track, owns ? Sidechain::thisTrackNotes : track->midi.getId(), owns ? juce::String ("This track") : track->midi.name });
    }

    return choices;
}

const juce::MidiBuffer* AudioEngine::NotesLookup::notesOf (int trackId) const
{
    if (tracks == nullptr)
        return nullptr;

    auto* track = findIn (*tracks, trackId);
    return track != nullptr && ! track->isAudio ? &track->midiBuffer : nullptr;
}

AudioEngine::SidechainTaps* AudioEngine::tapsFor (const TrackList& list, Sidechain::Kind kind, int index)
{
    switch (kind)
    {
        case Sidechain::Kind::track:
            if (auto* track = findIn (list, index))
                return &track->taps;
            break;

        case Sidechain::Kind::group:
            if (juce::isPositiveAndBelow (index, maxGroups) && groups[(size_t) index].used.load())
                return &groups[(size_t) index].taps;
            break;

        case Sidechain::Kind::returnTrack:
            if (juce::isPositiveAndBelow (index, numReturns.load()))
                return &returns[(size_t) index].taps;
            break;

        case Sidechain::Kind::none:
            break;
    }

    return nullptr;
}

const juce::AudioBuffer<float>* AudioEngine::SidechainLookup::find (const Sidechain::Request& request) const
{
    if (tracks == nullptr)
        return nullptr;

    auto* taps = engine.tapsFor (*tracks, request.kind, request.index);
    return taps != nullptr && taps->wanted[(size_t) request.tap] ? &taps->buffers[(size_t) request.tap] : nullptr;
}

// A ogni blocco: quali suoni tenere da parte (quelli chiesti dagli effetti accesi) e in che ordine suonano le tracce
void AudioEngine::prepareSidechains (const TrackList& list)
{
    sidechainLookup.tracks = &list;
    notesLookup.tracks = &list;

    const auto forEachTaps = [this, &list] (auto&& callback)
    {
        for (auto& track : list)
            callback (track->taps);

        for (auto& group : groups)
            callback (group.taps);

        for (auto& returnTrack : returns)
            callback (returnTrack.taps);
    };

    forEachTaps ([] (SidechainTaps& taps) { taps.wasWanted = taps.wanted; taps.wanted = {}; });

    const auto mark = [this, &list] (const Sidechain::Request& request)
    {
        if (auto* taps = tapsFor (list, request.kind, request.index))
            taps->wanted[(size_t) request.tap] = true;
    };

    for (auto& track : list)
    {
        track->effects.forEachRequest (mark);

        if (! track->isAudio && track->getInstrumentKind() == InstrumentKind::plugin)
            mark (track->pluginInstrument.inputRequest()); // un synth plugin che ascolta un canale
    }

    for (auto& group : groups)
        if (group.used.load())
            group.effects.forEachRequest (mark);

    for (int r = 0; r < numReturns.load(); ++r)
        returns[(size_t) r].effects.forEachRequest (mark);

    masterEffects.forEachRequest (mark); // un Compressor sul Master può ascoltare una traccia

    // Un suono chiesto da adesso parte dal silenzio (non da quello che era rimasto lì l'ultima volta)
    forEachTaps ([] (SidechainTaps& taps)
    {
        for (size_t tap = 0; tap < 3; ++tap)
            if (taps.wanted[tap] && ! taps.wasWanted[tap])
                taps.buffers[tap].clear();
    });

    renderOrder.clear();

    for (auto& track : list)
        if (track->taps.anyWanted())
            renderOrder.push_back (track.get());

    for (auto& track : list)
        if (! track->taps.anyWanted())
            renderOrder.push_back (track.get());
}

void AudioEngine::feedPluginInput (Track& track, juce::AudioBuffer<float>& region, int numSamples)
{
    const auto request = track.pluginInstrument.inputRequest();
    const auto* found = request.kind != Sidechain::Kind::none ? sidechainLookup.find (request) : nullptr;

    if (found == nullptr || found->getNumSamples() < numSamples)
        return; // niente da ascoltare: il buffer è vuoto (si svuota a ogni blocco)

    for (int channel = 0; channel < 2; ++channel)
        region.copyFrom (channel, 0, *found, std::min (channel, found->getNumChannels() - 1), 0, numSamples);
}

void AudioEngine::renderBlock (const juce::AudioSourceChannelInfo& bufferToFill, const juce::MidiBuffer& keyboard, bool withInputs)
{
    // Gli ingressi della scheda sono nel buffer prima del suono: si mettono da parte prima di svuotarlo
    inputsThisBlock = withInputs && inputBuffer.getNumSamples() >= bufferToFill.numSamples;

    if (inputsThisBlock)
    {
        for (int input = 0; input < maxInputs; ++input)
        {
            const auto slot = inputSlots[(size_t) input].load();

            if (slot >= 0 && slot < bufferToFill.buffer->getNumChannels())
                inputBuffer.copyFrom (input, 0, *bufferToFill.buffer, slot, bufferToFill.startSample, bufferToFill.numSamples);
            else
                inputBuffer.clear (input, 0, bufferToFill.numSamples);
        }
    }

    bufferToFill.clearActiveBufferRegion();

    auto& buffer = *bufferToFill.buffer;
    const auto start = bufferToFill.startSample;
    const auto numSamples = bufferToFill.numSamples;
    const auto trackList = std::atomic_load (&publishedTracks);

    // L'automazione: mentre suona, ogni curva muove il suo parametro al punto in cui siamo (una volta per blocco)
    const auto automationBeat = transport.getPositionInBeats();
    const auto applyAutomation = transport.isPlaying() && automationBeat >= 0.0;

    for (auto& track : *trackList)
    {
        track->midiBuffer.clear();

        if (! transport.isPlaying())
            track->sequencer.allNotesOff (track->midiBuffer, 0);

        if (applyAutomation)
            Automation::applyAll (*track, *track->midi.getAutomationSnapshot(), automationBeat);
    }

    // Sol Sequencer suona anche su altre tracce (Also plays): il MIDI di una traccia dal suo numero. Solo dopo che
    // tutti i MIDI sono stati svuotati
    const StepSequencer::FindBuffer findBuffer = [&trackList] (int trackId) -> juce::MidiBuffer*
    {
        for (auto& each : *trackList)
            if (each->midi.getId() == trackId && ! each->isAudio)
                return &each->midiBuffer;

        return nullptr;
    };

    if (! transport.isPlaying())
        for (auto& track : *trackList)
            if (! track->isAudio)
                track->steps.allNotesOff (track->midiBuffer, 0, findBuffer);

    // Anche i gruppi, i ritorni e il Master: le loro manopole si muovono prima che suonino
    if (applyAutomation)
    {
        for (int g = 0; g < maxGroups; ++g)
            if (groups[(size_t) g].used.load())
                Automation::applyAll (Automation::ofGroup (*this, g), *groups[(size_t) g].lanes->getAutomationSnapshot(), automationBeat);

        for (int r = 0; r < numReturns.load(); ++r)
            Automation::applyAll (Automation::ofReturn (*this, r), *returns[(size_t) r].lanes->getAutomationSnapshot(), automationBeat);

        Automation::applyAll (Automation::ofMaster (*this), *masterLanes->getAutomationSnapshot(), automationBeat);
    }

    for (auto& track : *trackList)
    {
        // Il buffer si svuota qui: i clip audio ci scrivono segmento per segmento
        if (track->audioBuffer.getNumSamples() < numSamples) // non dovrebbe succedere: blocco più grande del previsto
            track->audioBuffer.setSize (2, numSamples, false, false, true);

        track->audioBuffer.clear (0, numSamples);
    }

    const auto preview = std::atomic_load (&publishedPreview);

    if (preview != nullptr)
    {
        preview->midiBuffer.clear();

        if (! transport.isPlaying())
            preview->sequencer.allNotesOff (preview->midiBuffer, 0);
    }

    // Tastiera MIDI alla traccia armata, anteprima del piano roll alla traccia del clip aperto
    previewMidi.clear();
    previewCollector.removeNextBlockOfMessages (previewMidi, numSamples);
    routeInput (*trackList, keyboardRoute, armedTrackId.load(), keyboard, numSamples);
    routeInput (*trackList, previewRoute, previewTrackId.load(), previewMidi, numSamples);

    // Prima recording, poi recordStartPending: startRecording li scrive al contrario
    const auto recordingNow = recording.load();

    if (recordStartPending.exchange (false))
        firstRecordedSegment = true;

    // Note delle tracce, registrazione e click del metronomo, segmento per segmento
    struct Click { int offset; bool isDownbeat; bool isCountIn; };
    std::array<Click, 32> clicks;
    int numClicks = 0;
    std::array<ReferencePlayer::Segment, 8> referenceSegments;
    int numReferenceSegments = 0;

    const auto tempo = transport.getTempoMap();

    transport.advance (numSamples, currentSampleRate,
                       [&] (int offset, int length, double startBeat, double endBeat, double beatsPerSample)
    {
        for (auto& track : *trackList)
        {
            if (track->isAudio)
            {
                renderAudioClips (*track, offset, length, startBeat, beatsPerSample, *tempo);

                if (recordingNow)
                    recordAudio (*track, offset, length, startBeat, beatsPerSample);

                continue;
            }

            const auto notes = track->midi.getSnapshot();
            track->sequencer.render (*notes, offset, length, startBeat, endBeat, beatsPerSample, track->midiBuffer);
            track->steps.render (offset, length, startBeat, endBeat, beatsPerSample, track->midiBuffer, findBuffer);
        }

        if (preview != nullptr)
            preview->sequencer.render (*preview->midi.getSnapshot(), offset, length, startBeat, endBeat, beatsPerSample, preview->midiBuffer);

        if (recordingNow)
            recordSegment (keyboard, offset, length, startBeat, endBeat, beatsPerSample);

        if (numReferenceSegments < (int) referenceSegments.size())
            referenceSegments[(size_t) numReferenceSegments++] = { offset, length, startBeat, beatsPerSample, tempo->secondsAt (startBeat) };

        for (auto beat = std::ceil (startBeat); beat < endBeat && numClicks < (int) clicks.size(); beat += 1.0)
        {
            const auto clickOffset = offset + juce::jlimit (0, length - 1, (int) ((beat - startBeat) / beatsPerSample));
            clicks[(size_t) numClicks++] = { clickOffset, (long long) beat % Transport::beatsPerBar == 0, beat < 0.0 };
        }
    });

    // Ogni canale: lo strumento suona nel suo buffer, poi effetti, mandate, volume e pan; tutto si somma nel Master.
    if (masterBuffer.getNumSamples() < numSamples) // non dovrebbe succedere: blocco più grande del previsto
        masterBuffer.setSize (2, numSamples, false, false, true);

    juce::AudioBuffer<float> masterRegion (masterBuffer.getArrayOfWritePointers(), 2, 0, numSamples);
    masterRegion.clear();

    // La compensazione: le tracce fuori dai gruppi si sommano in direct, che aspetta i gruppi; tutti e due in late,
    // che aspetta i ritorni
    for (auto* bus : { &directBuffer, &lateBuffer, &clickBuffer })
        if (bus->getNumSamples() < numSamples) // non dovrebbe succedere: blocco più grande del previsto
            bus->setSize (2, numSamples, false, false, true);

    juce::AudioBuffer<float> directRegion (directBuffer.getArrayOfWritePointers(), 2, 0, numSamples);
    juce::AudioBuffer<float> lateRegion (lateBuffer.getArrayOfWritePointers(), 2, 0, numSamples);
    directRegion.clear();
    lateRegion.clear();

    const auto activeReturns = numReturns.load();
    std::array<juce::AudioBuffer<float>*, maxReturns> returnBuffers {}, trackSendBuffers {};
    auto anyReturnSolo = false;

    for (int r = 0; r < activeReturns; ++r)
    {
        for (auto* returnBuffer : { &returns[(size_t) r].buffer, &returns[(size_t) r].trackSends })
        {
            if (returnBuffer->getNumSamples() < numSamples)
                returnBuffer->setSize (2, numSamples, false, false, true);

            returnBuffer->clear (0, numSamples);
        }

        returnBuffers[(size_t) r] = &returns[(size_t) r].buffer;
        trackSendBuffers[(size_t) r] = &returns[(size_t) r].trackSends;
        anyReturnSolo = anyReturnSolo || returns[(size_t) r].channel.isSoloed();
    }

    // I gruppi: il loro buffer si svuota; in solo c'è chi è in solo, o un gruppo in solo, o una traccia in solo
    // dentro un gruppo (allora il gruppo deve farla passare)
    std::array<bool, maxGroups> groupActive {}, memberSoloed {};
    auto anySolo = false;

    for (int g = 0; g < maxGroups; ++g)
    {
        groupActive[(size_t) g] = groups[(size_t) g].used.load();

        if (! groupActive[(size_t) g])
            continue;

        auto& groupBuffer = groups[(size_t) g].buffer;

        if (groupBuffer.getNumSamples() < numSamples)
            groupBuffer.setSize (2, numSamples, false, false, true);

        groupBuffer.clear (0, numSamples);
        anySolo = anySolo || groups[(size_t) g].channel.isSoloed();
    }

    for (const auto& track : *trackList)
    {
        if (! track->channel.isSoloed())
            continue;

        anySolo = true;
        const auto g = track->group.load();

        if (juce::isPositiveAndBelow (g, maxGroups))
            memberSoloed[(size_t) g] = true;
    }

    const auto groupOf = [&groupActive] (const Track& track)
    {
        const auto g = track.group.load();
        return juce::isPositiveAndBelow (g, maxGroups) && groupActive[(size_t) g] ? g : -1;
    };

    // Chi chiede un sidechain: le tracce sorgente suonano per prime
    prepareSidechains (*trackList);
    measureLatency();

    for (auto* track : renderOrder)
    {
        juce::AudioBuffer<float> region (track->audioBuffer.getArrayOfWritePointers(), 2, 0, numSamples);

        if (track->isAudio)
            addInput (*track, numSamples);

        if (! track->isAudio)
        {
            // Strumento appena cambiato: quello di prima si zittisce subito
            if (const auto kind = track->getInstrumentKind(); kind != track->playingKind)
            {
                track->instrumentFor (track->playingKind).reset();
                track->playingKind = kind;
            }

            // Un synth plugin con l'ingresso: il canale che ascolta entra prima, poi lui suona nello stesso buffer
            if (track->playingKind == InstrumentKind::plugin)
                feedPluginInput (*track, region, numSamples);

            if (track->instrumentChosen.load())
                track->instrumentFor (track->playingKind).processBlock (region, track->midiBuffer);
            else
                region.clear(); // nessuno strumento ancora: la traccia tace
        }

        track->taps.capture (Sidechain::Tap::preEffects, region, numSamples);
        track->plugins.process (region, noMidi);
        track->effects.process (region, noMidi, &sidechainLookup, &notesLookup, track->isAudio ? nullptr : &track->midiBuffer);
        track->taps.capture (Sidechain::Tap::postEffects, region, numSamples);
        track->delay.process (region, numSamples, tracksLatency - track->chainLatency);

        captureTrack (*track, region, numSamples, true);

        const auto group = groupOf (*track);
        const auto groupSoloed = group >= 0 && groups[(size_t) group].channel.isSoloed();
        const auto silenced = track->channel.isMuted() || (anySolo && ! track->channel.isSoloed() && ! groupSoloed);
        track->channel.addSends (region, numSamples, silenced, true, trackSendBuffers.data(), activeReturns);
        track->channel.process (region, numSamples, silenced);
        track->taps.capture (Sidechain::Tap::postFader, region, numSamples);
        captureTrack (*track, region, numSamples, false);
        track->channel.addSends (region, numSamples, silenced, false, trackSendBuffers.data(), activeReturns);

        // Una traccia di un gruppo suona nel gruppo; le altre verso il Master (aspettando i gruppi)
        if (group >= 0)
        {
            for (int channel = 0; channel < 2; ++channel)
                groups[(size_t) group].buffer.addFrom (channel, 0, region, channel, 0, numSamples);
        }
        else if (! anyReturnSolo)
        {
            for (int channel = 0; channel < 2; ++channel)
                directRegion.addFrom (channel, 0, region, channel, 0, numSamples);
        }
    }

    // I gruppi: effetti, mandate, volume e pan, come una traccia; poi nel Master
    for (int g = 0; g < maxGroups; ++g)
    {
        if (! groupActive[(size_t) g])
            continue;

        auto& group = groups[(size_t) g];
        juce::AudioBuffer<float> region (group.buffer.getArrayOfWritePointers(), 2, 0, numSamples);

        group.taps.capture (Sidechain::Tap::preEffects, region, numSamples);
        group.effects.process (region, noMidi, &sidechainLookup, &notesLookup);
        group.taps.capture (Sidechain::Tap::postEffects, region, numSamples);
        group.delay.process (region, numSamples, groupsLatency - group.chainLatency);

        const auto silenced = group.channel.isMuted() || (anySolo && ! group.channel.isSoloed() && ! memberSoloed[(size_t) g]);
        group.channel.addSends (region, numSamples, silenced, true, returnBuffers.data(), activeReturns);
        group.channel.process (region, numSamples, silenced);
        group.taps.capture (Sidechain::Tap::postFader, region, numSamples);
        group.channel.addSends (region, numSamples, silenced, false, returnBuffers.data(), activeReturns);

        if (! anyReturnSolo)
            for (int channel = 0; channel < 2; ++channel)
                lateRegion.addFrom (channel, 0, region, channel, 0, numSamples);
    }

    // La proposta di Sol da ascoltare: dritta nel Master, senza mixer
    if (preview != nullptr)
    {
        if (preview->audioBuffer.getNumSamples() < numSamples)
            preview->audioBuffer.setSize (2, numSamples, false, false, true);

        juce::AudioBuffer<float> region (preview->audioBuffer.getArrayOfWritePointers(), 2, 0, numSamples);
        region.clear();
        preview->instrumentFor (preview->getInstrumentKind()).processBlock (region, preview->midiBuffer);
        preview->delay.process (region, numSamples, tracksLatency);

        for (int channel = 0; channel < 2; ++channel)
            directRegion.addFrom (channel, 0, region, channel, 0, numSamples);
    }

    directDelay.process (directRegion, numSamples, groupsLatency);

    for (int channel = 0; channel < 2; ++channel)
        lateRegion.addFrom (channel, 0, directRegion, channel, 0, numSamples);

    lateDelay.process (lateRegion, numSamples, returnsLatency);

    for (int channel = 0; channel < 2; ++channel)
        masterRegion.addFrom (channel, 0, lateRegion, channel, 0, numSamples);

    for (int r = 0; r < activeReturns; ++r)
    {
        auto& returnTrack = returns[(size_t) r];
        juce::AudioBuffer<float> region (returnTrack.buffer.getArrayOfWritePointers(), 2, 0, numSamples);

        // Le mandate delle tracce aspettano quelle dei gruppi
        juce::AudioBuffer<float> fromTracks (returnTrack.trackSends.getArrayOfWritePointers(), 2, 0, numSamples);
        returnTrack.sendsDelay.process (fromTracks, numSamples, groupsLatency);

        for (int channel = 0; channel < 2; ++channel)
            region.addFrom (channel, 0, fromTracks, channel, 0, numSamples);

        returnTrack.taps.capture (Sidechain::Tap::preEffects, region, numSamples);
        returnTrack.effects.process (region, noMidi, &sidechainLookup, &notesLookup);
        returnTrack.taps.capture (Sidechain::Tap::postEffects, region, numSamples);
        returnTrack.delay.process (region, numSamples, returnsLatency - returnTrack.chainLatency);

        const auto silenced = returnTrack.channel.isMuted() || (anyReturnSolo && ! returnTrack.channel.isSoloed());
        returnTrack.channel.process (region, numSamples, silenced);
        returnTrack.taps.capture (Sidechain::Tap::postFader, region, numSamples);

        for (int channel = 0; channel < 2; ++channel)
            masterRegion.addFrom (channel, 0, region, channel, 0, numSamples);
    }

    masterEffects.process (masterRegion, noMidi, &sidechainLookup, &notesLookup);
    masterPlugins.process (masterRegion, noMidi);
    master.process (masterRegion, numSamples, false);

    // Il tuo pezzo si misura solo mentre suona; poi, con B, il riferimento prende il suo posto
    if (transport.isPlaying())
    {
        mixLoudness.process (masterRegion, numSamples);
        masterLoudness.process (masterRegion, numSamples);
        mixCapture.write (masterRegion, numSamples);
    }

    reference.render (masterRegion, numSamples, referenceSegments.data(), numReferenceSegments,
                      currentSampleRate, transport.isPlaying());

    for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
        buffer.addFrom (channel, start, masterRegion, std::min (channel, 1), 0, numSamples);

    samplePreview.render (buffer, start, numSamples);

    // Il click parte esattamente sul campione in cui inizia il battito, e aspetta il ritardo degli effetti (così
    // resta a tempo con quello che senti)
    juce::AudioBuffer<float> clickRegion (clickBuffer.getArrayOfWritePointers(), 2, 0, numSamples);
    clickRegion.clear();
    int rendered = 0;

    for (int i = 0; i < numClicks; ++i)
    {
        const auto& click = clicks[(size_t) i];
        metronome.render (clickRegion, rendered, click.offset - rendered);
        rendered = click.offset;
        metronome.trigger (click.isDownbeat, click.isCountIn);
    }

    metronome.render (clickRegion, rendered, numSamples - rendered);
    clickDelay.process (clickRegion, numSamples, compensation.load());

    for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
        buffer.addFrom (channel, start, clickRegion, std::min (channel, 1), 0, numSamples);
}

// Suonando di nascosto: il suono di una traccia scelta, prima o dopo il volume
void AudioEngine::captureTrack (const Track& track, const juce::AudioBuffer<float>& region, int numSamples, bool preFader)
{
    if (offlineCapture.trackIds == nullptr || offlineCapture.preFader != preFader)
        return;

    for (size_t i = 0; i < offlineCapture.trackIds->size(); ++i)
        if ((*offlineCapture.trackIds)[i] == track.midi.getId())
        {
            auto& audio = (*offlineCapture.audio)[i];

            for (int channel = 0; channel < 2; ++channel)
                audio.copyFrom (channel, 0, region, channel, 0, numSamples);

            // Aspetta il resto del mix (gruppi, ritorni, Master), così esce insieme a lui
            if (offlineCapture.delays != nullptr && i < offlineCapture.delays->size())
                (*offlineCapture.delays)[i].process (audio, numSamples, captureLatency);
        }
}

AudioEngine::OfflineSession::OfflineSession (AudioEngine& engineToUse, double sampleRate, double fromBeat)
    : engine (engineToUse), lock (engine.offlineLock),
      savedRate (engine.currentSampleRate), savedBlockSize (engine.currentBlockSize),
      savedLoop (engine.transport.isLooping()), savedMetronome (engine.metronome.isEnabled()),
      savedListening (engine.reference.isListening()), savedLoopLength (engine.transport.getLoopLengthBeats())
{
    engine.transport.stop();
    engine.transport.setLoop (false, savedLoopLength);
    engine.metronome.setEnabled (false);
    engine.reference.setListening (false);
    engine.samplePreview.stop();
    engine.prepareToPlay (blockSize, sampleRate);

    // Il mixer parte già ai suoi valori (prepareToPlay li rimette a 0 dB) e gli strumenti ripartono puliti,
    // senza code di note suonate prima
    auto anySolo = std::any_of (engine.tracks.begin(), engine.tracks.end(), [] (const auto& t) { return t->channel.isSoloed(); });
    auto anyReturnSolo = false;

    for (auto& group : engine.groups)
        anySolo = anySolo || (group.used.load() && group.channel.isSoloed());

    for (int g = 0; g < maxGroups; ++g)
    {
        auto& group = engine.groups[(size_t) g];
        const auto members = engine.getGroupMembers (g);
        const auto memberSolo = std::any_of (members.begin(), members.end(), [this] (int id) { return engine.findTrack (id)->channel.isSoloed(); });
        group.channel.jumpToTargets (group.channel.isMuted() || (anySolo && ! group.channel.isSoloed() && ! memberSolo));

        group.effects.reset();
    }

    for (int r = 0; r < engine.numReturns.load(); ++r)
        anyReturnSolo = anyReturnSolo || engine.returns[(size_t) r].channel.isSoloed();

    for (int r = 0; r < engine.numReturns.load(); ++r)
    {
        auto& channel = engine.returns[(size_t) r].channel;
        channel.jumpToTargets (channel.isMuted() || (anyReturnSolo && ! channel.isSoloed()));
    }

    engine.master.jumpToTargets (false);

    for (auto& returnTrack : engine.returns)
        returnTrack.effects.reset();

    engine.masterEffects.reset();
    engine.masterPlugins.reset();

    for (auto& track : engine.tracks)
    {
        const auto g = track->group.load();
        const auto groupSoloed = engine.isGroup (g) && engine.groups[(size_t) g].channel.isSoloed();
        track->channel.jumpToTargets (track->channel.isMuted() || (anySolo && ! track->channel.isSoloed() && ! groupSoloed));

        for (auto* instrument : { (juce::AudioProcessor*) &track->synth, (juce::AudioProcessor*) &track->sampler, (juce::AudioProcessor*) &track->drum,
                                  (juce::AudioProcessor*) &track->pluginInstrument })
            instrument->reset();

        track->plugins.reset();
        track->effects.reset();
    }

    // La compensazione: il suono esce in ritardo di tanto, quei primi campioni si buttano
    skipLeft = engine.measureLatency();
    engine.transport.play (fromBeat);
}

AudioEngine::OfflineSession::~OfflineSession()
{
    engine.offlineCapture = {};
    engine.transport.stop();
    engine.transport.setLoop (savedLoop, savedLoopLength);
    engine.metronome.setEnabled (savedMetronome);
    engine.reference.setListening (savedListening);
    engine.prepareToPlay (savedBlockSize, savedRate);

    for (auto& track : engine.tracks)
        for (auto* instrument : { (juce::AudioProcessor*) &track->synth, (juce::AudioProcessor*) &track->sampler, (juce::AudioProcessor*) &track->drum })
            instrument->reset();
}

void AudioEngine::OfflineSession::capture (std::vector<int> trackIds, bool shouldBePreFader)
{
    capturedIds = std::move (trackIds);
    preFader = shouldBePreFader;
    capturedAudio.assign (capturedIds.size(), juce::AudioBuffer<float> (2, blockSize));
    captureDelays.clear();
    captureDelays.resize (capturedIds.size());
    engine.offlineCapture = { &capturedIds, &capturedAudio, &captureDelays, preFader };
}

void AudioEngine::OfflineSession::render (juce::AudioBuffer<float>& mix, int numSamples)
{
    numSamples = juce::jlimit (0, blockSize, std::min (numSamples, mix.getNumSamples()));

    while (skipLeft > 0)
    {
        const auto length = std::min (blockSize, skipLeft);
        juce::AudioSourceChannelInfo info (&skipped, 0, length);
        engine.renderBlock (info, engine.noMidi);
        skipLeft -= length;
    }

    for (auto& buffer : capturedAudio)
        buffer.clear();

    juce::AudioSourceChannelInfo info (&mix, 0, numSamples);
    engine.renderBlock (info, engine.noMidi);
}

// I clip audio della traccia nel tratto di un segmento: per ogni campione, il punto del file che suona in quel momento
// (alla velocità del file: nessuno stiramento). Il clip parte al suo battito e poi va in secondi: anche se il tempo del
// brano cambia sotto di lui, una voce resta com'è. offset e giro sono in battiti al tempo dell'inizio del clip.
// Ai bordi del clip 3 millesimi di dissolvenza, così un taglio a metà di un suono non fa clic.
void AudioEngine::renderAudioClips (Track& track, int offset, int length, double startBeat, double beatsPerSample, const TempoMap& tempo)
{
    const auto regions = track.midi.getAudioSnapshot();
    const auto endBeat = startBeat + length * beatsPerSample;
    const auto secondsPerBeat = 1.0 / (beatsPerSample * currentSampleRate);
    const auto fadeBeats = 0.003 / secondsPerBeat;
    const auto segmentSeconds = tempo.secondsAt (startBeat);

    for (const auto& region : *regions)
    {
        if (region.end <= startBeat || region.start >= endBeat || region.audio == nullptr)
            continue;

        const auto& audio = region.audio->audio;
        const auto fileLength = audio.getNumSamples();
        const auto first = std::max (0, (int) std::ceil ((region.start - startBeat) / beatsPerSample));
        const auto last = std::min (length, (int) std::ceil ((region.end - startBeat) / beatsPerSample));
        const auto clipSecondsPerBeat = 60.0 / tempo.bpmAt (region.start);
        const auto intoClip = segmentSeconds - tempo.secondsAt (region.start) + region.offset * clipSecondsPerBeat;
        const auto loopSeconds = region.loopLength * clipSecondsPerBeat;

        for (int i = first; i < last; ++i)
        {
            const auto beat = startBeat + i * beatsPerSample;
            const auto position = wrapIntoLoop (intoClip + i / currentSampleRate, loopSeconds) * region.audio->sampleRate;
            const auto edge = std::min (beat - region.start, region.end - beat);
            const auto gain = (edge < fadeBeats ? (float) std::max (0.0, edge / fadeBeats) : 1.0f) * region.gainAt (beat);

            for (int channel = 0; channel < 2; ++channel)
                track.audioBuffer.addSample (channel, offset + i,
                                             gain * AudioSample::valueAt (audio.getReadPointer (std::min (channel, audio.getNumChannels() - 1)), fileLength, position));
        }
    }
}

// Quello che entra dagli ingressi della traccia, nel file della registrazione (dopo il conteggio)
void AudioEngine::recordAudio (Track& track, int offset, int length, double startBeat, double beatsPerSample)
{
    if (! inputsThisBlock)
        return;

    const auto take = std::atomic_load (&track.take);

    if (take == nullptr)
        return;

    const auto skip = startBeat < 0.0 ? std::min (length, (int) std::ceil (-startBeat / beatsPerSample)) : 0;

    if (skip >= length)
        return;

    const auto* left = inputChannel (track.inputLeft.load());
    const auto* right = inputChannel (track.inputRight.load());

    if (left == nullptr)
        return;

    const float* channels[2] = { left + offset + skip, (right != nullptr ? right : left) + offset + skip };
    take->write (channels, length - skip, startBeat + skip * beatsPerSample, beatsPerSample);
}

std::vector<float> AudioEngine::readTuner (int numSamples) const
{
    const auto written = tunerWritten.load (std::memory_order_acquire);
    const auto count = (int) std::min ({ (juce::int64) numSamples, written, (juce::int64) tunerSize });
    std::vector<float> samples ((size_t) count);

    for (int i = 0; i < count; ++i)
        samples[(size_t) i] = tunerRing[(size_t) ((written - count + i) & (tunerSize - 1))];

    return samples;
}

// Traccia audio armata o in ascolto: il livello che entra; in ascolto l'ingresso suona nel canale, prima degli effetti
void AudioEngine::addInput (Track& track, int numSamples)
{
    const auto tuning = tunerTrackId.load() == track.midi.getId();
    const auto monitor = track.monitoring.load() && ! (tuning && tunerSilent.load());
    const auto* left = inputChannel (track.inputLeft.load());
    const auto* right = inputChannel (track.inputRight.load());

    if (! inputsThisBlock || left == nullptr || ! (monitor || tuning || track.audioArmed.load()))
    {
        track.inputLevel.store (0.0f);
        track.inputLevels[0].store (0.0f);
        track.inputLevels[1].store (0.0f);
        return;
    }

    if (right == nullptr)
        right = left;

    const auto peak = std::max (juce::FloatVectorOperations::findMaximum (left, numSamples), -juce::FloatVectorOperations::findMinimum (left, numSamples));
    const auto peakRight = std::max (juce::FloatVectorOperations::findMaximum (right, numSamples), -juce::FloatVectorOperations::findMinimum (right, numSamples));
    const auto fall = (float) std::exp (-numSamples / (0.3 * currentSampleRate)); // scende in qualche decimo di secondo
    track.inputLevels[0].store (std::max (peak, track.inputLevels[0].load() * fall));
    track.inputLevels[1].store (std::max (peakRight, track.inputLevels[1].load() * fall));
    track.inputLevel.store (std::max (track.inputLevels[0].load(), track.inputLevels[1].load()));

    if (std::max (peak, peakRight) > track.inputPeak.load())
        track.inputPeak.store (std::max (peak, peakRight));

    // L'accordatore: il suono in mono, in un giro di memoria che la finestra legge
    if (tuning)
    {
        auto written = tunerWritten.load (std::memory_order_relaxed);

        for (int i = 0; i < numSamples; ++i)
            tunerRing[(size_t) ((written + i) & (tunerSize - 1))] = 0.5f * (left[i] + right[i]);

        tunerWritten.store (written + numSamples, std::memory_order_release);
    }

    if (monitor)
    {
        track.audioBuffer.addFrom (0, 0, left, numSamples);
        track.audioBuffer.addFrom (1, 0, right, numSamples);
    }
}

std::unique_ptr<juce::XmlElement> AudioEngine::Track::instrumentState()
{
    switch (getInstrumentKind())
    {
        case InstrumentKind::sampler: return sampler.getStateXml();
        case InstrumentKind::drum:    return drum.getStateXml();
        case InstrumentKind::pad:     return pad.getStateXml();
        case InstrumentKind::plugin:  return pluginInstrument.getStateXml();
        case InstrumentKind::synth:   break;
    }

    return synth.parameters.copyState().createXml();
}

bool AudioEngine::Track::isInstrumentAtDefaults() const
{
    if (getInstrumentKind() == InstrumentKind::sampler)
        return sampler.isAtDefaults();

    if (getInstrumentKind() == InstrumentKind::drum)
        return drum.isAtDefaults();

    if (getInstrumentKind() == InstrumentKind::pad)
        return pad.isAtDefaults();

    if (getInstrumentKind() == InstrumentKind::plugin)
        return pluginInstrument.isEmpty();

    for (auto* parameter : synth.getParameters())
        if (std::abs (parameter->getValue() - parameter->getDefaultValue()) > 1.0e-4f)
            return false;

    return true;
}

void AudioEngine::setInstrument (int trackId, InstrumentKind kind)
{
    if (auto* track = findTrack (trackId))
    {
        track->instrumentKind.store ((int) kind);
        track->instrumentChosen.store (true);
        track->steps.setDrumKit (kind == InstrumentKind::drum);
    }
}

std::shared_ptr<AudioEngine::Track> AudioEngine::shareTrack (int trackId)
{
    for (auto& track : tracks)
        if (track->midi.getId() == trackId)
            return track;

    return nullptr;
}

AudioEngine::Track* AudioEngine::findIn (const TrackList& list, int trackId)
{
    for (auto& track : list)
        if (track->midi.getId() == trackId)
            return track.get();

    return nullptr;
}

// Thread audio: un ingresso MIDI va alla traccia indicata. Se nel frattempo la traccia è
// cambiata, quella di prima riceve il rilascio dei tasti e del pedale: niente resta appeso.
void AudioEngine::routeInput (const TrackList& list, InputRoute& route, int targetId,
                              const juce::MidiBuffer& midi, int numSamples)
{
    if (targetId != route.trackId)
    {
        if (auto* previous = findIn (list, route.trackId))
        {
            for (int pitch = 0; pitch < 128; ++pitch)
                if (route.held[(size_t) pitch])
                    previous->midiBuffer.addEvent (juce::MidiMessage::noteOff (1, pitch), 0);

            if (route.pedal)
                previous->midiBuffer.addEvent (juce::MidiMessage::controllerEvent (1, 64, 0), 0);
        }

        route.held = {};
        route.pedal = false;
        route.trackId = targetId;
    }

    auto* target = findIn (list, targetId);

    if (target == nullptr) // nessuna traccia armata: la tastiera non suona
        return;

    // Tutto sul canale 1: i canali 2-16 sono dei colpi con gli effetti del Tracker (vedi NoteChannel), e una
    // tastiera su un altro canale non deve piegare le note di ±48 semitoni
    for (const auto metadata : midi)
    {
        if (metadata.samplePosition >= numSamples)
            continue;

        auto message = metadata.getMessage();

        if (message.getChannel() > 1)
            message.setChannel (1);

        target->midiBuffer.addEvent (message, metadata.samplePosition);
    }

    for (const auto metadata : midi)
    {
        const auto message = metadata.getMessage();

        if (message.isNoteOn())
            route.held[(size_t) message.getNoteNumber()] = true;
        else if (message.isNoteOff())
            route.held[(size_t) message.getNoteNumber()] = false;
        else if (message.isSustainPedalOn() || message.isSustainPedalOff())
            route.pedal = message.isSustainPedalOn();
    }
}

// Thread audio: trasforma i messaggi della tastiera di un segmento in eventi con il loro battito
void AudioEngine::recordSegment (const juce::MidiBuffer& keyboard, int offset, int length,
                                 double startBeat, double endBeat, double beatsPerSample)
{
    if (firstRecordedSegment)
    {
        firstRecordedSegment = false;
        unwrapOffset = 0.0;
    }
    else if (! juce::exactlyEqual (startBeat, lastRecordedEnd))
    {
        unwrapOffset += lastRecordedEnd - startBeat; // il loop è ripartito: il tempo continuo no
    }

    lastRecordedEnd = endBeat;

    const auto latencyBeats = (recordingLatency.load() + compensation.load()) * beatsPerSample; // anche il ritardo degli effetti
    const auto segmentStart = startBeat + unwrapOffset - latencyBeats;

    for (const auto metadata : keyboard)
    {
        if (metadata.samplePosition < offset || metadata.samplePosition >= offset + length)
            continue;

        const auto message = metadata.getMessage();
        const auto beat = segmentStart + (metadata.samplePosition - offset) * beatsPerSample;
        RecordedEvent event;

        if (message.isNoteOn())
            event = { RecordedEvent::Kind::noteOn, message.getNoteNumber(), message.getVelocity(), beat };
        else if (message.isNoteOff())
            event = { RecordedEvent::Kind::noteOff, message.getNoteNumber(), 0, beat };
        else if (message.isSustainPedalOn() || message.isSustainPedalOff())
            event = { RecordedEvent::Kind::sustain, 0, message.isSustainPedalOn() ? 1 : 0, beat };
        else
            continue;

        const auto scope = recordFifo.write (1);

        if (scope.blockSize1 > 0)
            recordBuffer[(size_t) scope.startIndex1] = event;
    }

    recordPosition.store (endBeat + unwrapOffset - latencyBeats);
}

void AudioEngine::addMidiMessage (const juce::MidiMessage& message)
{
    keyboardCollector.addMessageToQueue (message); // note, pitch bend, pedale: tutto al synth
}

void AudioEngine::previewNote (int trackId, int pitch, bool isNoteOn)
{
    if (isNoteOn)
        previewTrackId.store (trackId); // lo spegnimento va dove è andata l'accensione

    auto message = isNoteOn ? juce::MidiMessage::noteOn (1, pitch, (juce::uint8) 100)
                            : juce::MidiMessage::noteOff (1, pitch);
    message.setTimeStamp (juce::Time::getMillisecondCounterHiRes() * 0.001);
    previewCollector.addMessageToQueue (message);
}

//==============================================================================
// Tracce (thread della finestra)

void AudioEngine::setSolPreview (InstrumentKind kind, const juce::XmlElement* sound, Clip clip)
{
    auto track = std::make_shared<Track> (-1, false); // nessuna traccia del brano ha un numero negativo
    track->midi.name = "Sol's preview";

    if (sound != nullptr)
    {
        if (kind == InstrumentKind::sampler)
            track->sampler.setStateXml (*sound);
        else if (kind == InstrumentKind::drum)
            track->drum.setStateXml (*sound);
        else if (kind == InstrumentKind::pad)
            track->pad.setStateXml (*sound);
        else
            track->synth.setStateXml (*sound);
    }

    track->instrumentKind.store ((int) kind);
    track->playingKind = kind;
    track->midi.setClips ({ std::move (clip) });
    prepareTrack (*track); // pronta prima che il thread audio la veda

    solPreview = track;
    retiredPreviews.push_back (std::atomic_load (&publishedPreview));
    std::atomic_store (&publishedPreview, track);
    retiredPreviews.erase (std::remove_if (retiredPreviews.begin(), retiredPreviews.end(),
                                           [] (const auto& old) { return old == nullptr || old.use_count() == 1; }),
                           retiredPreviews.end());
}

void AudioEngine::clearSolPreview()
{
    retiredPreviews.push_back (std::atomic_load (&publishedPreview));
    std::atomic_store (&publishedPreview, std::shared_ptr<Track>());
    solPreview.reset();
    retiredPreviews.erase (std::remove_if (retiredPreviews.begin(), retiredPreviews.end(),
                                           [] (const auto& old) { return old == nullptr || old.use_count() == 1; }),
                           retiredPreviews.end());
}

std::shared_ptr<AudioEngine::Track> AudioEngine::makeTrack (const juce::String& name, juce::uint32 colour, bool audio)
{
    const auto id = nextTrackId++;
    auto track = std::make_shared<Track> (id, audio);
    const auto audioTracks = std::count_if (tracks.begin(), tracks.end(), [] (const auto& t) { return t->isAudio; });
    track->midi.name = name.isNotEmpty() ? name
                     : audio ? "Audio " + juce::String (audioTracks + 1)
                             : "Track " + juce::String (tracks.size() + 1);
    track->midi.colour = colour != 0 ? colour : trackColours[(size_t) (id - 1) % trackColours.size()];
    prepareTrack (*track); // pronta prima che il thread audio la veda
    return track;
}

MidiTrack* AudioEngine::findLanes (int id)
{
    if (auto* track = findTrack (id))
        return &track->midi;

    for (auto& group : groups)
        if (group.lanes->getId() == id)
            return group.lanes.get();

    for (auto& returnTrack : returns)
        if (returnTrack.lanes->getId() == id)
            return returnTrack.lanes.get();

    return id == masterLanesId ? masterLanes.get() : nullptr;
}

AudioEngine::Track* AudioEngine::findTrack (int trackId)
{
    return findIn (tracks, trackId);
}

int AudioEngine::indexOfTrack (int trackId) const
{
    for (size_t i = 0; i < tracks.size(); ++i)
        if (tracks[i]->midi.getId() == trackId)
            return (int) i;

    return -1;
}

AudioEngine::Track& AudioEngine::addTrack (bool audio, int position)
{
    const auto at = juce::isPositiveAndBelow (position, (int) tracks.size()) ? (size_t) position : tracks.size();
    tracks.insert (tracks.begin() + (std::ptrdiff_t) at, makeTrack ({}, 0, audio));
    publishTracks();

    if (tracks.size() == 1) // la prima traccia di un brano nuovo: scelta e armata
    {
        selectTrack (tracks.front()->midi.getId());
        armTrack (tracks.front()->midi.getId());
    }

    return *tracks[at];
}

std::vector<int> AudioEngine::getGroupMembers (int group) const
{
    std::vector<int> members;

    for (const auto& track : tracks)
        if (track->group.load() == group)
            members.push_back (track->midi.getId());

    return members;
}

void AudioEngine::moveTrackTo (int trackId, int position)
{
    const auto index = indexOfTrack (trackId);

    if (index < 0)
        return;

    auto track = tracks[(size_t) index];
    tracks.erase (tracks.begin() + index);
    position = juce::jlimit (0, (int) tracks.size(), position > index ? position - 1 : position);
    tracks.insert (tracks.begin() + position, std::move (track));
}

int AudioEngine::createGroup (const std::vector<int>& trackIds, const juce::String& name)
{
    std::vector<int> members;

    for (const auto& track : tracks) // nell'ordine della vista
        if (std::find (trackIds.begin(), trackIds.end(), track->midi.getId()) != trackIds.end())
            members.push_back (track->midi.getId());

    if (members.empty())
        return -1;

    auto slot = -1;

    for (int g = 0; g < maxGroups && slot < 0; ++g)
        if (! groups[(size_t) g].used.load())
            slot = g;

    if (slot < 0)
        return -1;

    // Le tracce vanno una dopo l'altra, dove sta la prima (lasciando il gruppo in cui erano)
    auto position = indexOfTrack (members.front());

    for (const auto id : members)
    {
        moveTrackTo (id, position);
        position = indexOfTrack (id) + 1;
    }

    auto& group = groups[(size_t) slot];
    group.name = name;
    group.colour = 0xff639922;
    group.open = true;
    applyChannel (group.channel, {});
    group.effects.clear();
    group.lanes->setAutomation ({});

    for (const auto id : members)
        findTrack (id)->group.store (slot);

    group.used.store (true);
    publishTracks();

    // Un gruppo rimasto vuoto (le sue tracce sono passate qui) se ne va
    for (int g = 0; g < maxGroups; ++g)
        if (g != slot && groups[(size_t) g].used.load() && getGroupMembers (g).empty())
            groups[(size_t) g].used.store (false);

    return slot;
}

void AudioEngine::setTrackGroup (int trackId, int group)
{
    auto* track = findTrack (trackId);

    if (track == nullptr || (group >= 0 && ! isGroup (group)))
        return;

    const auto previous = track->group.load();

    if (previous == group)
        return;

    // In fondo al gruppo nuovo; uscendo, subito dopo il gruppo di prima
    const auto anchor = group >= 0 ? group : previous;
    const auto members = getGroupMembers (anchor);
    std::vector<int> others;

    for (const auto id : members)
        if (id != trackId)
            others.push_back (id);

    track->group.store (-1);

    if (! others.empty())
        moveTrackTo (trackId, indexOfTrack (others.back()) + 1);

    track->group.store (group);
    publishTracks();

    if (isGroup (previous) && getGroupMembers (previous).empty())
        groups[(size_t) previous].used.store (false);
}

void AudioEngine::moveTrack (int trackId, int position)
{
    auto* track = findTrack (trackId);

    if (track == nullptr)
        return;

    const auto previous = track->group.load();
    moveTrackTo (trackId, position);

    const auto index = indexOfTrack (trackId);
    const auto above = index > 0 ? tracks[(size_t) index - 1]->group.load() : -1;
    const auto below = index + 1 < (int) tracks.size() ? tracks[(size_t) index + 1]->group.load() : -1;

    if (above == below)
        track->group.store (above);
    else if (previous != above && previous != below)
        track->group.store (-1);

    publishTracks();

    if (isGroup (previous) && getGroupMembers (previous).empty())
        groups[(size_t) previous].used.store (false);
}

void AudioEngine::dissolveGroup (int group)
{
    if (! isGroup (group))
        return;

    for (auto& track : tracks)
        if (track->group.load() == group)
            track->group.store (-1);

    groups[(size_t) group].used.store (false);
    publishTracks();
}

void AudioEngine::removeTrack (int trackId)
{
    const auto index = indexOfTrack (trackId);

    if (index < 0 || tracks.size() <= 1)
        return;

    if (recording.load() && trackId == recordTrackId)
        stopRecording();

    if (onTrackRemoving != nullptr)
        onTrackRemoving (*tracks[(size_t) index]);

    const auto group = tracks[(size_t) index]->group.load();
    tracks.erase (tracks.begin() + index);
    history.forgetTrack (trackId);
    publishTracks();

    if (isGroup (group) && getGroupMembers (group).empty())
        groups[(size_t) group].used.store (false); // l'ultima traccia di un gruppo: il gruppo se ne va

    if (getSelectedTrackId() == trackId)
        selectTrack (tracks[(size_t) std::min (index, (int) tracks.size() - 1)]->midi.getId());

    if (getArmedTrackId() == trackId)
        armTrack (-1);
}

void AudioEngine::selectTrack (int trackId)
{
    if (findTrack (trackId) != nullptr)
        selectedTrackId.store (trackId);
}

// Le tracce audio non si armano ancora: arriva con la registrazione dell'audio
void AudioEngine::armTrack (int trackId)
{
    const auto* track = findTrack (trackId);
    armedTrackId.store (track != nullptr && ! track->isAudio ? trackId : -1);
}

void AudioEngine::clickArm (int trackId, bool alsoThis)
{
    auto* track = findTrack (trackId);

    if (track == nullptr)
        return;

    if (alsoThis)
    {
        if (track->isAudio)
            track->audioArmed.store (! track->audioArmed.load());
        else
            armedTrackId.store (armedTrackId.load() == trackId ? -1 : trackId);

        return;
    }

    const auto numArmed = std::count_if (tracks.begin(), tracks.end(), [this] (const auto& t) { return isArmed (t->midi.getId()); });
    const auto onlyThis = isArmed (trackId) && numArmed == 1;

    armedTrackId.store (-1);

    for (auto& t : tracks)
        t->audioArmed.store (false);

    if (! onlyThis)
    {
        if (track->isAudio)
            track->audioArmed.store (true);
        else
            armedTrackId.store (trackId);
    }
}

bool AudioEngine::isArmed (int trackId) const
{
    const auto* track = findTrack (trackId);
    return track != nullptr && (track->isAudio ? track->audioArmed.load() : armedTrackId.load() == trackId);
}

bool AudioEngine::anyArmed() const
{
    return std::any_of (tracks.begin(), tracks.end(), [this] (const auto& t) { return isArmed (t->midi.getId()); });
}

AudioEngine::Track& AudioEngine::getSelectedTrack()
{
    if (auto* track = findTrack (getSelectedTrackId()))
        return *track;

    return *tracks.front();
}

void AudioEngine::publishTracks()
{
    retiredTracks.push_back (std::atomic_load (&publishedTracks));
    std::atomic_store (&publishedTracks, std::make_shared<const TrackList> (tracks));

    // Una lista tenuta solo da qui non è più usata dal thread audio: le tracce tolte
    // (con il loro synth) vengono liberate adesso, nel thread della finestra
    retiredTracks.erase (std::remove_if (retiredTracks.begin(), retiredTracks.end(),
                                         [] (const auto& list) { return list == nullptr || list.use_count() == 1; }),
                         retiredTracks.end());
}

void AudioEngine::removeAllTracks()
{
    for (auto& track : tracks)
        if (onTrackRemoving != nullptr)
            onTrackRemoving (*track);

    tracks.clear();
    history.clear();

    for (auto& group : groups)
        group.used.store (false);
}

//==============================================================================
// Registrazione (thread della finestra)

bool AudioEngine::startRecording (bool withCountIn, const juce::File& audioFolder)
{
    if (recording.load())
        return true;

    auto* track = findTrack (getArmedTrackId());
    std::vector<Track*> audioTracks;

    for (auto& t : tracks)
        if (t->isAudio && t->audioArmed.load())
            audioTracks.push_back (t.get());

    if (track == nullptr && audioTracks.empty())
        return false;

    {
        const auto leftovers = recordFifo.read (recordFifo.getNumReady()); // eventi rimasti dalla volta prima
    }

    // Ogni traccia audio armata: un file nuovo, con il nome della traccia
    if (! audioTracks.empty())
    {
        takeWriterThread.startThread();
        const auto folder = audioFolder != juce::File() ? audioFolder : ProjectFile::songsFolder().getChildFile ("Audio");

        for (auto* audioTrack : audioTracks)
        {
            const auto name = juce::File::createLegalFileName (audioTrack->midi.name.isNotEmpty() ? audioTrack->midi.name : juce::String ("Audio"));
            auto take = std::make_shared<AudioTake> (folder.getNonexistentChildFile (name + " rec", ".wav", false),
                                                     audioTrack->inputRight.load() >= 0 ? 2 : 1, currentSampleRate,
                                                     inputLatency.load() + compensation.load(), takeWriterThread);

            if (take->isOpen())
            {
                activeTakes.emplace_back (audioTrack->midi.getId(), take);
                std::atomic_store (&audioTrack->take, take);
            }
        }
    }

    recordTrackId = track != nullptr ? track->midi.getId() : -1;
    clipsBeforeTake = track != nullptr ? track->midi.getClips() : ClipList();

    for (auto& clip : clipsBeforeTake)
        for (auto& note : clip.notes)
            note.selected = false;

    const auto alreadyPlaying = transport.isPlaying();
    // Senza conteggio si parte dal punto scelto sul righello; con il conteggio, dall'inizio del brano
    const auto fromBeat = withCountIn ? -countInBeats : transport.getCue();
    recordPosition.store (alreadyPlaying ? transport.getPositionInBeats() : fromBeat);

    // Il loop gira solo se si parte prima della sua fine (dopo, il brano va dritto)
    const auto loops = transport.isLooping() && recordPosition.load() < transport.getLoopEnd();
    recorder.start ({}, transport.getLoopStart(), loops ? transport.getLoopEnd() : 0.0);
    takeOpened = false;

    recordStartPending.store (true);
    recording.store (true);

    if (! alreadyPlaying)
        transport.play (fromBeat);

    return true;
}

void AudioEngine::stopRecording()
{
    if (! recording.load())
        return;

    recording.store (false);

    // Le registrazioni audio si chiudono quando il thread audio ha finito l'ultimo blocco: collectRecordedAudio
    for (auto& [trackId, take] : activeTakes)
    {
        if (auto* track = findTrack (trackId))
            std::atomic_store (&track->take, std::shared_ptr<AudioTake>());

        finishingTakes.emplace_back (trackId, std::move (take));
    }

    activeTakes.clear();
    applyRecordedEvents();

    if (recorder.hasNotes())
        writeTake (recorder.finish (recordPosition.load()));

    takeOpened = false;
}

bool AudioEngine::updateRecording()
{
    if (! recording.load())
        return false;

    applyRecordedEvents();

    if (! recorder.hasNotes())
        return false;

    writeTake (recorder.currentNotes (recordPosition.load()));
    return true;
}

std::vector<AudioEngine::RecordedAudio> AudioEngine::collectRecordedAudio()
{
    std::vector<RecordedAudio> done;

    for (auto it = finishingTakes.begin(); it != finishingTakes.end();)
    {
        if (it->second.use_count() > 1) // il thread audio la sta ancora usando
        {
            ++it;
            continue;
        }

        const auto trackId = it->first;
        const auto file = it->second->file;
        const auto clip = it->second->result (*transport.getTempoMap());
        it = finishingTakes.erase (it); // chiude il file

        if (clip.has_value())
            done.push_back ({ trackId, file, *clip });
        else
            file.deleteFile(); // troppo corta: niente
    }

    return done;
}

std::shared_ptr<const AudioTake> AudioEngine::getTake (int trackId) const
{
    for (const auto& [id, take] : activeTakes)
        if (id == trackId)
            return take;

    return {};
}

// Le note registrate finora, al posto giusto nei clip della traccia
void AudioEngine::writeTake (NoteList take)
{
    auto* track = findTrack (recordTrackId);

    if (track == nullptr)
        return;

    if (! takeOpened)
    {
        history.beginEdit (track->midi); // un solo Annulla toglie tutta la registrazione
        takeOpened = true;
    }

    track->midi.setClips (ClipEditing::addRecordedNotes (clipsBeforeTake, take));
}

void AudioEngine::applyRecordedEvents()
{
    const auto scope = recordFifo.read (recordFifo.getNumReady());

    scope.forEach ([this] (int index)
    {
        const auto& event = recordBuffer[(size_t) index];

        switch (event.kind)
        {
            case RecordedEvent::Kind::noteOn:  recorder.noteOn (event.pitch, event.value, event.beat); break;
            case RecordedEvent::Kind::noteOff: recorder.noteOff (event.pitch, event.beat); break;
            case RecordedEvent::Kind::sustain: recorder.sustainPedal (event.value != 0, event.beat); break;
        }
    });
}

//==============================================================================
// Progetto

bool AudioEngine::addReturn()
{
    const auto index = numReturns.load();

    if (index >= maxReturns)
        return false;

    // Il ritorno nuovo parte pulito, e nessuna traccia gli manda ancora niente
    auto& returnTrack = returns[(size_t) index];
    returnTrack.name = {};
    applyChannel (returnTrack.channel, {});
    returnTrack.lanes->setAutomation ({});

    for (auto& track : tracks)
    {
        track->channel.setSendDb (index, MixerChannel::minimumDb);
        track->channel.setSendPreFader (index, false);
    }

    numReturns.store (index + 1);
    return true;
}

void AudioEngine::removeLastReturn()
{
    if (numReturns.load() > 0)
        numReturns.store (numReturns.load() - 1);
}

void AudioEngine::copyMixerSettings (int fromTrackId, int toTrackId)
{
    auto* from = findTrack (fromTrackId);
    auto* to = findTrack (toTrackId);

    if (from == nullptr || to == nullptr)
        return;

    auto data = channelData (from->channel);
    data.muted = data.soloed = false;
    applyChannel (to->channel, data);
}

namespace
{
    // Gli effetti che ascoltano un'altra traccia la scrivono nel loro stato: "track:5" (sidechain, Envelope, Key, l'ingresso
    // di un synth plugin) o il numero (le note del Vocoder e del Resonator). map: dal numero di prima a quello nuovo (-1: non c'è più)
    bool remapTrackRefs (juce::XmlElement& xml, const std::function<int (int)>& map)
    {
        auto changed = false;

        for (auto* name : { "sidechainSource", "envelopeSource", "keySource", "inputSource" })
        {
            if (const auto text = xml.getStringAttribute (name); text.startsWith ("track:"))
            {
                const auto mapped = map (text.fromFirstOccurrenceOf (":", false, false).getIntValue());
                xml.setAttribute (name, mapped >= 0 ? Sidechain::toText (Sidechain::Kind::track, mapped) : juce::String());
                changed = true;
            }
        }

        if (const auto notes = xml.getIntAttribute ("notesTrack", Sidechain::noNotes); notes >= 0)
        {
            const auto mapped = map (notes);
            xml.setAttribute ("notesTrack", mapped >= 0 ? mapped : Sidechain::noNotes);
            changed = true;
        }

        return changed;
    }

    juce::String remapTrackRefs (const juce::String& base64, const std::function<int (int)>& map)
    {
        juce::MemoryBlock data;

        if (! data.fromBase64Encoding (base64))
            return base64;

        auto xml = juce::AudioProcessor::getXmlFromBinary (data.getData(), (int) data.getSize());

        if (xml == nullptr || ! remapTrackRefs (*xml, map))
            return base64;

        juce::MemoryBlock result;
        juce::AudioProcessor::copyXmlToBinary (*xml, result);
        return result.toBase64Encoding();
    }

    void remapTrackRefs (std::vector<EffectData>& effects, const std::function<int (int)>& map)
    {
        for (auto& effect : effects)
            effect.state = remapTrackRefs (effect.state, map);
    }

    // Tutti gli effetti del brano: tracce, gruppi, ritorni, Master
    void remapTrackRefs (ProjectData& project, const std::function<int (int)>& map)
    {
        for (auto& track : project.tracks)
        {
            remapTrackRefs (track.effects, map);

            if (track.instrumentState != nullptr && track.instrumentState->hasTagName ("PluginHost"))
                remapTrackRefs (*track.instrumentState, map); // il canale che entra in un synth plugin
        }

        for (auto& group : project.groups)
            remapTrackRefs (group.effects, map);

        for (auto& returnData : project.returns)
            remapTrackRefs (returnData.effects, map);

        remapTrackRefs (project.masterEffects, map);
    }
}

std::vector<EffectData> AudioEngine::effectData (const EffectChain& chain)
{
    std::vector<EffectData> effects;

    for (const auto& slot : chain.getSlots())
    {
        juce::MemoryBlock state;
        slot->processor->getStateInformation (state);
        effects.push_back ({ slot->type, slot->id, slot->on.load(), state.toBase64Encoding() });
    }

    return effects;
}

void AudioEngine::applyEffects (EffectChain& chain, const std::vector<EffectData>& effects)
{
    chain.clear();

    for (const auto& data : effects)
    {
        if (auto* slot = chain.add (data.type, -1, data.id))
        {
            slot->on.store (data.on);
            juce::MemoryBlock state;

            if (state.fromBase64Encoding (data.state))
                slot->processor->setStateInformation (state.getData(), (int) state.getSize());
        }
    }
}

ChannelData AudioEngine::channelData (const MixerChannel& channel)
{
    ChannelData data { channel.getVolumeDb(), channel.getPan(), channel.isMuted(), channel.isSoloed(), {} };

    for (int i = 0; i < MixerChannel::maxSends; ++i)
        data.sends[(size_t) i] = { channel.getSendDb (i), channel.isSendPreFader (i) };

    return data;
}

void AudioEngine::applyChannel (MixerChannel& channel, const ChannelData& data)
{
    channel.setVolumeDb (data.volumeDb);
    channel.setPan (data.pan);
    channel.setMuted (data.muted);
    channel.setSoloed (data.soloed);

    for (int i = 0; i < MixerChannel::maxSends; ++i)
    {
        channel.setSendDb (i, data.sends[(size_t) i].levelDb);
        channel.setSendPreFader (i, data.sends[(size_t) i].preFader);
    }
}

void AudioEngine::applyInstrument (Track& track, const juce::XmlElement* state)
{
    // Il nome dello stato dice quale strumento è
    if (state != nullptr && track.sampler.setStateXml (*state))
    {
        track.instrumentKind.store ((int) InstrumentKind::sampler);
    }
    else if (state != nullptr && track.drum.setStateXml (*state))
    {
        track.instrumentKind.store ((int) InstrumentKind::drum);
    }
    else if (state != nullptr && track.pad.setStateXml (*state))
    {
        track.instrumentKind.store ((int) InstrumentKind::pad);
    }
    else if (state != nullptr && track.pluginInstrument.setStateXml (*state))
    {
        track.instrumentKind.store ((int) InstrumentKind::plugin); // anche se su questo computer manca: resta, muto
    }
    else if (state != nullptr)
    {
        track.synth.setStateXml (*state);
    }

    track.steps.setDrumKit (track.getInstrumentKind() == InstrumentKind::drum);
}

AudioEngine::Track* AudioEngine::duplicateTrack (int trackId)
{
    const auto index = indexOfTrack (trackId);

    if (index < 0)
        return nullptr;

    auto& source = *tracks[(size_t) index];
    auto copy = makeTrack (source.midi.name + " copy", source.midi.colour, source.isAudio);

    // I clip con numeri nuovi (il suono dei clip audio è lo stesso, non si copia); l'automazione ferma
    auto clips = source.midi.getClips();

    for (auto& clip : clips)
        clip.id = newClipId();

    auto automation = source.midi.getAutomation();

    for (auto& lane : automation)
        lane.writing = false;

    copy->midi.setClips (std::move (clips));
    copy->midi.setAutomation (std::move (automation));
    copy->steps.setState (source.steps.getState());
    const auto instrument = source.instrumentState();
    applyInstrument (*copy, instrument.get());
    copy->instrumentChosen.store (source.instrumentChosen.load());

    // Gli effetti con gli stessi numeri: le corsie di automazione copiate li ritrovano
    applyChannel (copy->channel, channelData (source.channel));
    applyEffects (copy->plugins, effectData (source.plugins));
    applyEffects (copy->effects, effectData (source.effects));
    copy->height = source.height;
    copy->group.store (source.group.load());
    copy->inputLeft.store (source.inputLeft.load());
    copy->inputRight.store (source.inputRight.load());

    tracks.insert (tracks.begin() + index + 1, std::move (copy));
    publishTracks();
    return tracks[(size_t) index + 1].get();
}

// Le corsie come si salvano: nessuna in scrittura
AutomationList AudioEngine::stillLanes (const MidiTrack& holder)
{
    auto lanes = holder.getAutomation();

    for (auto& lane : lanes)
        lane.writing = false;

    return lanes;
}

ProjectData AudioEngine::captureProject()
{
    ProjectData project;
    const auto tempo = transport.getTempoMap();
    project.bpm = tempo->getPoints().front().bpm;
    project.tempoChanges.assign (tempo->getPoints().begin() + 1, tempo->getPoints().end());
    project.tempoLaneVisible = tempoLaneVisible;
    project.tempoLaneHeight = tempoLaneHeight;
    project.loopEnabled = transport.isLooping();
    project.loopLengthBeats = transport.getLoopLengthBeats();
    project.loopStartBeats = transport.getLoopStart();
    project.metronomeEnabled = metronome.isEnabled();
    project.selectedTrack = std::max (0, indexOfTrack (getSelectedTrackId()));
    project.armedTrack = indexOfTrack (getArmedTrackId());

    for (auto& track : tracks)
    {
        TrackData data;
        data.name = track->midi.name;
        data.colour = track->midi.colour;
        data.audio = track->isAudio;
        data.bouncedFrom = indexOfTrack (track->bouncedFromId);
        data.height = track->height;
        data.group = isGroup (track->group.load()) ? track->group.load() : -1; // poi diventa il numero nel brano
        data.inputLeft = track->inputLeft.load();
        data.inputRight = track->inputRight.load();
        data.clips = track->midi.getClips();
        data.automation = track->midi.getAutomation();

        for (auto& lane : data.automation)
            lane.writing = false;
        data.instrumentState = track->instrumentState();
        data.instrumentChosen = track->hasInstrument();
        data.steps = track->steps.getState();

        // Also plays: nel brano la posizione delle tracce, non i loro numeri (che cambiano a ogni apertura)
        std::vector<int> targets;

        for (auto id : data.steps.alsoPlays)
            if (const auto index = indexOfTrack (id); index >= 0)
                targets.push_back (index);

        data.steps.alsoPlays = std::move (targets);
        data.channel = channelData (track->channel);
        data.plugins = effectData (track->plugins);
        data.effects = effectData (track->effects);
        project.tracks.push_back (std::move (data));
    }

    // I gruppi usati, in ordine; le tracce dicono il numero del loro gruppo nel brano
    std::map<int, int> groupIndex;

    for (int g = 0; g < maxGroups; ++g)
    {
        if (! isGroup (g))
            continue;

        groupIndex[g] = (int) project.groups.size();
        project.groups.push_back ({ groups[(size_t) g].name, groups[(size_t) g].colour, groups[(size_t) g].open, channelData (groups[(size_t) g].channel),
                                    effectData (groups[(size_t) g].effects), stillLanes (*groups[(size_t) g].lanes) });
    }

    for (auto& data : project.tracks)
        data.group = data.group >= 0 ? groupIndex[data.group] : -1;

    project.returns.clear();

    for (int r = 0; r < numReturns.load(); ++r)
        project.returns.push_back ({ returns[(size_t) r].name, channelData (returns[(size_t) r].channel), effectData (returns[(size_t) r].effects),
                                     stillLanes (*returns[(size_t) r].lanes) });

    project.masterVolumeDb = master.getVolumeDb();
    project.masterEffects = effectData (masterEffects);
    project.masterPlugins = effectData (masterPlugins);
    project.masterAutomation = stillLanes (*masterLanes);
    project.referenceFile = reference.getFile();
    project.referenceStartSeconds = reference.getStartSeconds();
    project.solArtist = solArtist;
    project.solConversation = solConversation;
    project.solSpentDollars = solSpentDollars;
    project.structure = structure;
    project.picture = picture;

    // Le tracce che gli effetti ascoltano: nel brano la loro posizione, non i loro numeri (che cambiano a ogni apertura)
    remapTrackRefs (project, [this] (int id) { return indexOfTrack (id); });
    project.effectTracksByPosition = true;

    return project;
}

void AudioEngine::applyProject (ProjectData project)
{
    stopRecording();
    transport.stop();
    auto tempoPoints = project.tempoChanges;
    tempoPoints.insert (tempoPoints.begin(), { 0.0, project.bpm, false });
    transport.setTempoMap (TempoMap (std::move (tempoPoints)));
    tempoLaneVisible = project.tempoLaneVisible;
    tempoLaneHeight = project.tempoLaneHeight;
    transport.setLoopStart (project.loopStartBeats);
    transport.setLoop (project.loopEnabled, project.loopLengthBeats);
    metronome.setEnabled (false); // aprendo un brano il metronomo è spento: si accende a mano (Franco: "dà fastidio")

    removeAllTracks();

    // Prima tutte le tracce, poi i loro effetti: quelli che ascoltano un'altra traccia (sidechain...) trovano il suo
    // numero nuovo dalla posizione. Nei brani di prima del 14/12 c'era il numero di allora: le tracce nascevano
    // numerate da 1 in ordine, quindi il numero meno uno è quasi sempre la posizione
    std::vector<int> newIds;

    for (size_t i = 0; i < project.tracks.size(); ++i)
        newIds.push_back (nextTrackId + (int) i);

    const auto byPosition = project.effectTracksByPosition;
    remapTrackRefs (project, [&newIds, byPosition] (int saved)
    {
        const auto position = byPosition ? saved : saved - 1;
        return juce::isPositiveAndBelow (position, (int) newIds.size()) ? newIds[(size_t) position] : -1;
    });

    for (auto& data : project.tracks)
    {
        auto track = makeTrack (data.name, data.colour, data.audio);

        for (auto& clip : data.clips)
            clip.id = newClipId();

        track->midi.setClips (std::move (data.clips));
        track->midi.setAutomation (std::move (data.automation));

        applyInstrument (*track, data.instrumentState.get());
        track->instrumentChosen.store (data.instrumentChosen);
        track->steps.setState (data.steps);
        applyChannel (track->channel, data.channel);
        applyEffects (track->plugins, data.plugins);
        applyEffects (track->effects, data.effects);
        tracks.push_back (std::move (track));
    }

    // Also plays: dalle posizioni del brano ai numeri delle tracce, ora che ci sono tutte
    for (auto& track : tracks)
    {
        if (track->steps.getState().alsoPlays.empty())
            continue;

        auto state = track->steps.getState();
        std::vector<int> targets;

        for (auto index : state.alsoPlays)
            if (juce::isPositiveAndBelow (index, (int) tracks.size()) && ! tracks[(size_t) index]->isAudio && tracks[(size_t) index] != track)
                targets.push_back (tracks[(size_t) index]->midi.getId());

        state.alsoPlays = std::move (targets);
        track->steps.setState (std::move (state));
    }

    for (int g = 0; g < maxGroups; ++g)
    {
        auto& group = groups[(size_t) g];
        group.used.store (false);

        if (g >= (int) project.groups.size())
            continue;

        group.name = project.groups[(size_t) g].name;
        group.colour = project.groups[(size_t) g].colour != 0 ? project.groups[(size_t) g].colour : 0xff639922;
        group.open = project.groups[(size_t) g].open;
        applyChannel (group.channel, project.groups[(size_t) g].channel);
        applyEffects (group.effects, project.groups[(size_t) g].effects);
        group.lanes->setAutomation (project.groups[(size_t) g].automation);
        group.used.store (true);
    }

    const auto returnCount = std::min ((int) project.returns.size(), maxReturns);

    for (int r = 0; r < returnCount; ++r)
    {
        returns[(size_t) r].name = project.returns[(size_t) r].name;
        applyChannel (returns[(size_t) r].channel, project.returns[(size_t) r].channel);
        applyEffects (returns[(size_t) r].effects, project.returns[(size_t) r].effects);
        returns[(size_t) r].lanes->setAutomation (project.returns[(size_t) r].automation);
    }

    for (int r = returnCount; r < maxReturns; ++r)
        returns[(size_t) r].lanes->setAutomation ({});

    numReturns.store (returnCount);
    master.setVolumeDb (project.masterVolumeDb);
    applyEffects (masterEffects, project.masterEffects);
    applyEffects (masterPlugins, project.masterPlugins);
    masterLanes->setAutomation (project.masterAutomation);

    // Il riferimento lo legge la finestra (in sottofondo): qui solo quale file e da dove
    if (project.referenceFile != reference.getFile())
        reference.setSample (nullptr);

    reference.setFile (project.referenceFile);
    reference.setStartSeconds (project.referenceStartSeconds);
    reference.setListening (false);
    solArtist = project.solArtist;
    solConversation = project.solConversation;
    solSpentDollars = project.solSpentDollars;
    structure = project.structure;
    picture = project.picture;
    ++songNumber;

    for (size_t i = 0; i < project.tracks.size() && i < tracks.size(); ++i)
    {
        if (juce::isPositiveAndBelow (project.tracks[i].bouncedFrom, (int) tracks.size()))
            tracks[i]->bouncedFromId = tracks[(size_t) project.tracks[i].bouncedFrom]->midi.getId();

        tracks[i]->height = project.tracks[i].height;

        if (juce::isPositiveAndBelow (project.tracks[i].group, std::min ((int) project.groups.size(), maxGroups)))
            tracks[i]->group.store (project.tracks[i].group);
        tracks[i]->inputLeft.store (project.tracks[i].inputLeft);
        tracks[i]->inputRight.store (project.tracks[i].inputRight);
    }

    if (tracks.empty())
        tracks.push_back (makeTrack ({}, 0, false));

    publishTracks();
    selectTrack (tracks[(size_t) juce::jlimit (0, (int) tracks.size() - 1, project.selectedTrack)]->midi.getId());
    armTrack (juce::isPositiveAndBelow (project.armedTrack, (int) tracks.size())
                  ? tracks[(size_t) project.armedTrack]->midi.getId() : -1);
}
