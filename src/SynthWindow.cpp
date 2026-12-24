#include "SynthWindow.h"
#include "Manual.h"
#include "ManualWindow.h"
#include "drum/SolDrumProcessor.h"
#include "sampler/SolSamplerProcessor.h"

namespace
{
    float lastScale = 0.0f; // quanto era grande l'ultimo pannello (finché Sol DAW è aperto): il prossimo si apre uguale
}

SynthWindow::SynthWindow (const juce::String& trackName, juce::AudioProcessor& synth, juce::Component& placeNear)
    : juce::DocumentWindow (synth.getName() + " - " + trackName,
                            juce::LookAndFeel::getDefaultLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId),
                            juce::DocumentWindow::closeButton)
{
    setUsingNativeTitleBar (true);
    setAlwaysOnTop (true);

    editor.reset (synth.createEditorAndMakeActive());

    if (editor != nullptr)
    {
        // La finestra ha qualunque misura: il pannello si ingrandisce di quanto serve, senza scatti
        zoom = std::make_unique<ZoomHost> (*editor);
        setResizable (true, false);
        setResizeLimits (editor->getWidth() * 3 / 4, editor->getHeight() * 3 / 4, 4000, 3000);
        const auto size = zoom->sizeAt (lastScale > 0.0f ? lastScale : zoom->startScale (placeNear, 0.55f, 0.5f));
        zoom->setSize (size.getWidth(), size.getHeight());
        setContentNonOwned (zoom.get(), true);
        centreAroundComponent (&placeNear, getWidth(), getHeight());
    }

    setVisible (true);
}

// Siamo noi il "programma ospite" del synth: chiudendo il pannello dobbiamo avvisarlo,
// altrimenti il synth crede di averlo ancora aperto e non ne crea uno nuovo.
SynthWindow::~SynthWindow()
{
    if (zoom != nullptr)
        lastScale = (float) zoom->getWidth() / (float) zoom->getBaseWidth();

    clearContentComponent();
    zoom.reset();

    if (editor != nullptr)
    {
        editor->processor.editorBeingDeleted (editor.get());
        editor.reset();
    }
}

void SynthWindow::closeButtonPressed()
{
    if (onCloseRequested != nullptr)
        onCloseRequested();
}

bool SynthWindow::keyPressed (const juce::KeyPress& key)
{
    if (key != juce::KeyPress (juce::KeyPress::F1Key) || editor == nullptr)
        return false;

    auto* processor = &editor->processor;
    const auto place = dynamic_cast<SolDrumProcessor*> (processor) != nullptr      ? Manual::Place::drum
                     : dynamic_cast<SolSamplerProcessor*> (processor) != nullptr   ? Manual::Place::sampler
                                                                                   : Manual::Place::synth;
    ManualWindow::show (*this, Manual::chapterFor (place));
    return true;
}
