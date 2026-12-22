#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "AudioEngine.h"
#include "Video.h"

// Il MONITOR: il video del brano che si muove con la musica. Segue Play, Stop e i salti (anche fermo: il punto da cui
// parte Play), sessanta volte al secondo, togliendo il ritardo della scheda audio così l'immagine va con quello che
// si sente. In alto MONITOR, il nome e i pulsanti (Fit/Fill, Guides per la zona sicura, Top per tenerla sopra le altre
// finestre); in mezzo lo schermo nero; in basso il timecode grande del video, il fotogramma e la battuta del brano.
// I fotogrammi sono quelli della copia leggera (alti 360), letti da un thread un po' in anticipo.
class VideoMonitor final : public juce::Component,
                           private juce::Timer
{
public:
    VideoMonitor (AudioEngine& engineToUse, std::function<double()> outputLatencySeconds);
    ~VideoMonitor() override;

    std::function<void (bool)> onTopChanged; // Top: la finestra resta sopra le altre
    void setOnTop (bool shouldBeOnTop);

    void paint (juce::Graphics& g) override;
    void resized() override;

    // Il punto del brano che si vede (in secondi) e il fotogramma: per i test
    double shownSeconds() const { return songSeconds; }
    int shownFrame() const { return frame; }
    void update(); // quello che fa il timer

private:
    void timerCallback() override { update(); }
    juce::Rectangle<float> imageArea() const;

    AudioEngine& engine;
    std::function<double()> latency;
    Video::Thumbnails frames { 360, 48 };
    juce::File shownFile, folder;

    double songSeconds = 0.0;
    int frame = -1;
    juce::Image image; // l'ultimo fotogramma arrivato (resta finché arriva il prossimo: niente lampi neri)
    int imageFrame = -1;
    std::array<Video::Layer, 3> layers; // il montaggio: gli strati di adesso (dissolvenze), dal basso
    int layerCount = 0;
    bool fill = false, guides = false;

    juce::TextButton fitButton { "Fit" }, guidesButton { "Guides" }, topButton { "Top" };
    juce::Rectangle<int> header, screen, footer;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VideoMonitor)
};

// La finestra del MONITOR: si ridimensiona, ricorda dov'era e com'era (nelle impostazioni), e all'inizio sta sopra
// le altre
class VideoMonitorWindow final : public juce::DocumentWindow
{
public:
    VideoMonitorWindow (AudioEngine& engine, std::function<double()> outputLatencySeconds, juce::PropertiesFile* settings,
                        juce::Component& placeNear);
    ~VideoMonitorWindow() override;

    std::function<void()> onCloseRequested;
    void closeButtonPressed() override;

    VideoMonitor& getMonitor() { return monitor; }

private:
    void save();

    VideoMonitor monitor;
    juce::PropertiesFile* settings;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VideoMonitorWindow)
};
