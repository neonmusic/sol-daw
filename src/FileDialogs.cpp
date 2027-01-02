#include "FileDialogs.h"

namespace FileDialogs
{
    std::unique_ptr<juce::FileChooser> make (const juce::String& title, const juce::File& start,
                                             const juce::String& patterns, juce::Component* near)
    {
        auto* window = near != nullptr ? near->getTopLevelComponent() : nullptr;

        if (window != nullptr && (window->getWidth() < 640 || window->getHeight() < 520))
            window = nullptr;

       #if SOL_VR
        if (onOpening != nullptr)
            juce::MessageManager::callAsync (onOpening);
       #endif

        return std::make_unique<juce::FileChooser> (title, start, patterns, false, false, window);
    }

    void placeInside (juce::Component& alert, juce::Component* near)
    {
        auto* window = near != nullptr ? near->getTopLevelComponent() : nullptr;

        if (window == nullptr)
            window = juce::TopLevelWindow::getActiveTopLevelWindow();

        if (window != nullptr && window != &alert
            && window->getWidth() >= alert.getWidth() + 24 && window->getHeight() >= alert.getHeight() + 24)
        {
            window->addAndMakeVisible (alert); // toglie la finestrella dal desktop prima che si veda
            alert.setCentrePosition (window->getLocalBounds().getCentre());
            return;
        }

        // Non ci sta (la finestra piccola di uno strumento): resta a parte, ma come le tendine dei menu, che il
        // sistema non sposta e non anima. Si mette sopra la finestra da cui arriva
        if (! alert.isOnDesktop() || alert.isVisible())
            return;

        const auto flags = alert.getPeer() != nullptr ? alert.getPeer()->getStyleFlags() : 0;
        alert.removeFromDesktop();
        alert.addToDesktop (flags | juce::ComponentPeer::windowIsTemporary);

        if (window != nullptr && window != &alert)
            alert.setCentrePosition (window->localPointToGlobal (window->getLocalBounds().getCentre()));
    }
}
