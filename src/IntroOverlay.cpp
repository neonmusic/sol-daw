#include "IntroOverlay.h"
#include "SolColours.h"
#include "SolLogo.h"

namespace
{
    double now() { return juce::Time::getMillisecondCounterHiRes() / 1000.0; }

    // Da 0 a 1 tra from e from + duration, con partenza e arrivo morbidi
    float ease (double t, double from, double duration)
    {
        const auto x = (float) juce::jlimit (0.0, 1.0, (t - from) / duration);
        return x < 0.5f ? 2.0f * x * x : 1.0f - std::pow (-2.0f * x + 2.0f, 2.0f) * 0.5f;
    }

    juce::Rectangle<float> between (juce::Rectangle<float> a, juce::Rectangle<float> b, float k)
    {
        return { a.getX() + (b.getX() - a.getX()) * k, a.getY() + (b.getY() - a.getY()) * k,
                 a.getWidth() + (b.getWidth() - a.getWidth()) * k, a.getHeight() + (b.getHeight() - a.getHeight()) * k };
    }
}

IntroOverlay::IntroOverlay (SamplePreview& previewToUse, bool sound_, bool withVoice, std::function<juce::Rectangle<float>()> target,
                            std::function<void()> finished_)
    : preview (previewToUse), withSound (sound_), logoTarget (std::move (target)), onFinished (std::move (finished_))
{
    // Tante barre quante ne ha il logo piccolo: quando arriva al suo posto è identico
    bars = SolLogo::barsFor (SolLogo::markArea (logoTarget()).getWidth());
    sound = IntroSound::make (withVoice, bars);
    shown.assign ((size_t) bars, 0.0f);
    peaks.assign ((size_t) bars, 0.0f);
    setWantsKeyboardFocus (true);
    startTimerHz (60);
}

IntroOverlay::~IntroOverlay()
{
    stopTimer();
}

double IntroOverlay::seconds() const
{
    return startedAt < 0.0 ? 0.0 : now() - startedAt;
}

void IntroOverlay::finish()
{
    if (finished)
        return;

    finished = true;
    stopTimer();

    if (soundStarted && seconds() < IntroOverlay::length)
        preview.stop(); // saltata: anche il suono si ferma (piano, senza scatti)

    setVisible (false);
    juce::MessageManager::callAsync ([safeThis = juce::Component::SafePointer<IntroOverlay> (this)]
    {
        if (safeThis != nullptr && safeThis->onFinished != nullptr)
            safeThis->onFinished();
    });
}

void IntroOverlay::timerCallback()
{
    // La calma parte quando la finestra c'è davvero; dopo, il suono. L'orologio dell'alba parte con il suono (o dopo
    // mezzo secondo, se la scheda audio non suona), così le barre ballano proprio sulla musica
    if (shownAt < 0.0 && isShowing())
    {
        shownAt = now();
        grabKeyboardFocus();
    }

    if (! soundStarted && shownAt >= 0.0 && now() - shownAt >= calm)
    {
        soundStarted = true;
        soundAskedAt = now();

        if (withSound)
            preview.play (AudioSample::fromBuffer ({}, sound.audio, sound.sampleRate));
    }

    if (startedAt < 0.0 && soundStarted && (! withSound || preview.getPosition() > 0.0 || now() - soundAskedAt > 0.5))
        startedAt = now();

    const auto t = seconds();
    const auto frame = (size_t) (t * IntroSound::framesPerSecond);

    for (size_t i = 0; i < shown.size(); ++i)
    {
        const auto level = frame < sound.levels.size() ? sound.levels[frame][i] : 0.0f;
        shown[i] += (level - shown[i]) * (level > shown[i] ? 0.6f : 0.15f);
        peaks[i] = std::max (shown[i], peaks[i] - 0.012f);
    }

    if (t >= length)
        finish();
    else
        repaint();
}

void IntroOverlay::paint (juce::Graphics& g)
{
    const auto t = seconds();
    const auto settle = ease (t, 0.85, 0.5), words = ease (t, 1.1, 0.4);
    const auto tagline = ease (t, 1.3, 0.35) * (1.0f - ease (t, 2.55, 0.3));
    const auto fly = ease (t, 2.7, 0.6), background = 1.0f - ease (t, 2.8, 0.5);

    g.fillAll (SolColours::window.withAlpha (background));

    const auto bounds = getLocalBounds().toFloat();
    const auto bigHeight = juce::jlimit (40.0f, 90.0f, bounds.getHeight() * 0.11f);
    const auto big = juce::Rectangle<float> ((float) SolLogo::widthFor ((int) bigHeight), bigHeight)
                         .withCentre (bounds.getCentre().translated (0.0f, -bigHeight * 0.4f));
    const auto logo = between (big, logoTarget(), fly);
    const auto mark = SolLogo::markArea (logo);

    // Il bagliore violetto dietro il sole: sale piano durante la calma, si spegne mentre il logo vola via
    const auto dawn = shownAt < 0.0 ? 0.0f : ease (now() - shownAt, 0.0, calm);

    if (const auto glow = 0.22f * dawn * (1.0f - fly); glow > 0.0f)
    {
        const auto centre = mark.getCentre().withY (mark.getBottom());
        const auto radius = mark.getWidth() * 1.4f;
        g.setGradientFill (juce::ColourGradient (SolColours::violet.withAlpha (glow), centre, SolColours::violet.withAlpha (0.0f),
                                                 centre.translated (radius, 0.0f), true));
        g.fillEllipse (juce::Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre (centre));
    }

    if (startedAt < 0.0)
        return; // ancora la calma: solo il bagliore

    // Prima ballano (sempre un po' più alte al centro, come il sole), poi diventano il sole fermo
    const auto count = bars;
    SolLogo::paintBars (g, mark, bars,
                        [this, settle, count] (int i)
                        {
                            const auto shape = SolLogo::shapeOf (i, count);
                            return shown[(size_t) i] * (0.45f + 0.55f * shape) * (1.0f - settle) + shape * settle;
                        },
                        [this, count] (int i) { return peaks[(size_t) i] * (0.45f + 0.55f * SolLogo::shapeOf (i, count)); },
                        1.0f - settle);

    SolLogo::paintWords (g, logo, words);

    if (tagline > 0.0f)
    {
        g.setFont (juce::Font (juce::FontOptions (bigHeight * 0.3f, juce::Font::italic)));
        g.setColour (SolColours::violet.withMultipliedAlpha (tagline));
        g.drawText ("This is your sound", big.withY (big.getBottom() + bigHeight * 0.3f).withHeight (bigHeight * 0.45f).expanded (100.0f, 0.0f),
                    juce::Justification::centred, false);
    }
}
