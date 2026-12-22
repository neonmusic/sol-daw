#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

// Il contenitore che rende libera la dimensione di una finestra di strumento: il pannello viene disegnato alla sua
// misura di base e ingrandito di quanto serve (senza scatti, qualunque dimensione abbia la finestra). Se la finestra
// non ha la stessa forma, il pannello riceve lo spazio in più e lo usa col suo resized().
class ZoomHost final : public juce::Component
{
public:
    // Il pannello resta di chi lo possiede; la misura di base è quella che ha adesso.
    explicit ZoomHost (juce::Component& panel) : content (panel), baseWidth (panel.getWidth()), baseHeight (panel.getHeight())
    {
        addAndMakeVisible (content);
        setSize (baseWidth, baseHeight);
    }

    ~ZoomHost() override { content.setTransform (juce::AffineTransform()); }

    static juce::Component& sized (juce::Component& panel, int width, int height)
    {
        panel.setSize (width, height);
        return panel;
    }

    int getBaseWidth() const  { return baseWidth; }
    int getBaseHeight() const { return baseHeight; }

    void resized() override
    {
        const auto scale = std::max (0.3f, std::min ((float) getWidth()  / (float) baseWidth,
                                                     (float) getHeight() / (float) baseHeight));

        content.setTransform (juce::AffineTransform::scale (scale));
        content.setBounds (0, 0, juce::roundToInt ((float) getWidth() / scale) + 1, juce::roundToInt ((float) getHeight() / scale) + 1);
    }

private:
    juce::Component& content;
    int baseWidth, baseHeight;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ZoomHost)
};
