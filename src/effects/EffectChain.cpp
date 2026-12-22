#include "EffectChain.h"
#include "Effects.h"

namespace
{
    int newEffectId (int wanted)
    {
        static int next = 1;
        next = std::max (next, wanted + 1);
        return wanted > 0 ? wanted : next++;
    }
}

EffectChain::Slot* EffectChain::find (int id) const
{
    for (const auto& slot : slots)
        if (slot->id == id)
            return slot.get();

    return nullptr;
}

EffectChain::Slot* EffectChain::add (const juce::String& type, int position, int id)
{
    auto processor = Effects::create (type);

    if (processor == nullptr)
        return nullptr;

    processor->setPlayConfigDetails (2, 2, currentSampleRate, currentBlockSize);
    processor->setPlayHead (playHead);
    processor->prepareToPlay (currentSampleRate, currentBlockSize);

    auto slot = std::make_shared<Slot>();
    slot->id = newEffectId (id);
    slot->type = type;
    slot->processor = std::move (processor);
    slot->sidechain = dynamic_cast<Sidechain::User*> (slot->processor.get());
    slot->notes = dynamic_cast<Sidechain::NotesUser*> (slot->processor.get());

    const auto at = juce::isPositiveAndBelow (position, (int) slots.size()) ? (size_t) position : slots.size();
    slots.insert (slots.begin() + (std::ptrdiff_t) at, slot);
    publish();
    return slot.get();
}

void EffectChain::remove (int id)
{
    slots.erase (std::remove_if (slots.begin(), slots.end(), [id] (const auto& slot) { return slot->id == id; }), slots.end());
    publish();
}

void EffectChain::move (int id, int position)
{
    const auto found = std::find_if (slots.begin(), slots.end(), [id] (const auto& slot) { return slot->id == id; });

    if (found == slots.end())
        return;

    auto slot = *found;
    slots.erase (found);
    slots.insert (slots.begin() + (std::ptrdiff_t) juce::jlimit (0, (int) slots.size(), position), std::move (slot));
    publish();
}

void EffectChain::clear()
{
    slots.clear();
    publish();
}

void EffectChain::prepare (double sampleRate, int blockSize)
{
    currentSampleRate = sampleRate;
    currentBlockSize = blockSize;
    noteScratch.ensureSize (4096);

    for (auto& slot : slots)
    {
        slot->processor->setPlayConfigDetails (2, 2, sampleRate, blockSize);
        slot->processor->setPlayHead (playHead);
        slot->processor->prepareToPlay (sampleRate, blockSize);
    }
}

void EffectChain::reset()
{
    for (auto& slot : slots)
        slot->processor->reset();
}

void EffectChain::process (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& noMidi, const Sidechain::Source* source,
                           const Sidechain::NotesSource* notes, const juce::MidiBuffer* ownNotes) const
{
    const auto list = std::atomic_load (&published);

    for (const auto& slot : *list)
    {
        if (! slot->on.load())
            continue;

        // Con le note: quelle della traccia chiesta (o della sua), in una copia
        auto* midi = &noMidi;

        if (slot->notes != nullptr)
        {
            const auto wanted = slot->notes->notesTrack();
            const auto* found = wanted == Sidechain::thisTrackNotes ? ownNotes
                              : wanted >= 0 && notes != nullptr   ? notes->notesOf (wanted) : nullptr;
            noteScratch.clear();

            if (found != nullptr)
                noteScratch.addEvents (*found, 0, -1, 0);

            midi = &noteScratch;
        }

        // Con il sidechain: il suono della sorgente nei canali 2 e 3 (l'effetto li legge e basta)
        if (slot->sidechain != nullptr && source != nullptr && buffer.getNumChannels() >= 2)
        {
            const auto request = slot->sidechain->request();
            const auto* found = request.kind != Sidechain::Kind::none ? source->find (request) : nullptr;

            if (found != nullptr && found->getNumChannels() >= 2 && found->getNumSamples() >= buffer.getNumSamples())
            {
                std::array<float*, 4> channels { buffer.getWritePointer (0), buffer.getWritePointer (1),
                                                 const_cast<float*> (found->getReadPointer (0)), const_cast<float*> (found->getReadPointer (1)) };
                juce::AudioBuffer<float> withSidechain (channels.data(), 4, buffer.getNumSamples());
                slot->processor->processBlock (withSidechain, *midi);
                continue;
            }
        }

        slot->processor->processBlock (buffer, *midi);
    }
}

void EffectChain::publish()
{
    retired.push_back (std::atomic_load (&published));
    std::atomic_store (&published, std::make_shared<const SlotList> (slots));

    // Una lista tenuta solo da qui non è più usata dal thread audio: gli effetti tolti si liberano adesso
    retired.erase (std::remove_if (retired.begin(), retired.end(), [] (const auto& list) { return list.use_count() == 1; }), retired.end());
}
