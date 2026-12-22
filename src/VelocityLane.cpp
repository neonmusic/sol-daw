#include "VelocityLane.h"
#include "SolColours.h"
#include "TimelineRuler.h"

VelocityLane::VelocityLane (OpenClip& clipToEdit, const TimelineView& viewToFollow)
    : clip (clipToEdit), view (viewToFollow)
{
}

juce::Rectangle<float> VelocityLane::usableArea() const
{
    return getLocalBounds().reduced (0, 6).toFloat();
}

int VelocityLane::yToVelocity (float y) const
{
    const auto usable = usableArea();
    const auto proportion = (usable.getBottom() - y) / usable.getHeight();
    return juce::jlimit (1, 127, juce::roundToInt (proportion * 127.0f));
}

int VelocityLane::noteIndexAt (float x) const
{
    const auto& notes = clip.getNotes();
    auto best = -1;
    auto bestDistance = 5.0f;

    for (int i = 0; i < (int) notes.size(); ++i)
    {
        const auto distance = std::abs (view.beatToX (notes[(size_t) i].start) - x);

        // A parità di distanza vince una nota selezionata
        if (distance < bestDistance || (best >= 0 && juce::exactlyEqual (distance, bestDistance)
                                        && notes[(size_t) i].selected && ! notes[(size_t) best].selected))
        {
            best = i;
            bestDistance = distance;
        }
    }

    return best;
}

void VelocityLane::paint (juce::Graphics& g)
{
    g.setColour (SolColours::window);
    g.fillAll();
    g.setColour (SolColours::outline);
    g.drawHorizontalLine (0, 0.0f, (float) getWidth());

    const auto usable = usableArea();

    for (const auto& note : clip.getNotes())
    {
        const auto x = view.beatToX (note.start);

        if (x < -4.0f || x > (float) getWidth() + 4.0f)
            continue;

        const auto top = usable.getBottom() - usable.getHeight() * (float) note.velocity / 127.0f;

        g.setColour (note.selected ? juce::Colours::white : SolColours::forVelocity (note.velocity));
        g.drawLine (x, usable.getBottom(), x, top, 2.0f);
        g.fillEllipse (x - 3.5f, top - 3.5f, 7.0f, 7.0f);
    }

    TimelineRuler::paintPlayhead (g, view, getPlayhead != nullptr ? getPlayhead() : -1.0, getLocalBounds());
}

void VelocityLane::mouseDown (const juce::MouseEvent& event)
{
    if (! isEnabled()) // durante la registrazione
        return;

    dragIndex = noteIndexAt (event.position.x);

    if (dragIndex < 0)
        return;

    dragOriginal = clip.getNotes();
    dragChanged = false;
    mouseDrag (event); // il valore cambia già al clic
}

void VelocityLane::mouseDrag (const juce::MouseEvent& event)
{
    if (dragIndex < 0 || dragIndex >= (int) dragOriginal.size())
        return;

    const auto& anchor = dragOriginal[(size_t) dragIndex];
    const auto newVelocity = yToVelocity (event.position.y);
    auto notes = dragOriginal;

    if (anchor.selected)
    {
        // Con più note selezionate cambiano tutte della stessa quantità
        const auto delta = newVelocity - anchor.velocity;

        for (auto& note : notes)
            if (note.selected)
                note.velocity = juce::jlimit (1, 127, note.velocity + delta);
    }
    else
    {
        notes[(size_t) dragIndex].velocity = newVelocity;
    }

    if (newVelocity == anchor.velocity && ! dragChanged)
        return;

    if (! dragChanged)
    {
        clip.beginEdit(); // tutto il trascinamento è un solo passo di Annulla
        dragChanged = true;
    }

    clip.setNotes (std::move (notes));

    if (onNotesChanged != nullptr)
        onNotesChanged();
}

void VelocityLane::mouseUp (const juce::MouseEvent&)
{
    dragIndex = -1;
    dragOriginal.clear();
}

void VelocityLane::mouseMove (const juce::MouseEvent& event)
{
    setMouseCursor (noteIndexAt (event.position.x) >= 0 ? juce::MouseCursor::UpDownResizeCursor
                                                        : juce::MouseCursor::NormalCursor);
}
