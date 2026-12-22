// Test dei template: ogni genere fa un brano con le sue tracce, i suoni, i pattern, gli effetti e la struttura;
// il brano si salva e si riapre uguale, e premendo Play suona subito.

#include "../src/AudioEngine.h"
#include "../src/SongTemplates.h"
#include "TestCheck.h"

void runSongTemplatesTests()
{
    std::cout << "Template dei generi\n";

    const auto& genres = SongTemplates::genres();
    check (genres.size() == 15, "15 generi (" + juce::String ((int) genres.size()) + ")");

    for (int i = 0; i < (int) genres.size(); ++i)
    {
        const auto& genre = genres[(size_t) i];
        const auto project = SongTemplates::make (i, 7u);

        auto everyTrackPlays = project.tracks.size() >= 4 && project.tracks.size() <= 5;

        for (const auto& track : project.tracks)
            everyTrackPlays = everyTrackPlays && track.steps.on && ! track.steps.patterns[0].hits.empty() && track.instrumentState != nullptr;

        auto effectsReady = project.returns.size() == 2 && project.returns[0].effects.size() == 1 && project.returns[1].effects.size() == 1;

        for (const auto& track : project.tracks)
            for (const auto& effect : track.effects)
                effectsReady = effectsReady && effect.type.isNotEmpty() && effect.state.isNotEmpty();

        // Salvato e riaperto, poi nel motore: premendo Play suona
        auto read = ProjectFile::fromXml (*ProjectFile::toXml (project));
        AudioEngine engine;
        engine.prepareToPlay (512, 48000.0);

        if (read.has_value())
            engine.applyProject (std::move (*read));

        engine.transport.play();
        juce::AudioBuffer<float> block (2, 512);
        auto loudest = 0.0f;

        for (int done = 0; done < 48000 * 3; done += 512)
        {
            block.clear();
            engine.getNextAudioBlock (juce::AudioSourceChannelInfo (block));
            loudest = std::max (loudest, block.getMagnitude (0, 512));
        }

        const auto drumsAreDrums = engine.getNumTracks() > 0 && engine.getTrack (0).getInstrumentKind() == AudioEngine::InstrumentKind::drum;

        check (everyTrackPlays && effectsReady && read.has_value() && engine.getNumTracks() == (int) project.tracks.size() && drumsAreDrums
                   && std::abs (engine.transport.getBpm() - genre.bpm) < 1.0e-6 && ! project.structure.sections.empty()
                   && loudest > 0.05f && loudest <= 1.0f,
               genre.name + ": " + juce::String ((int) project.tracks.size()) + " tracce, " + juce::String ((int) genre.bpm) + " BPM, "
                   + juce::String ((int) project.structure.sections.size()) + " parti, suona (picco " + juce::String (loudest, 2) + ")");
    }

    const auto first = SongTemplates::make (3, 1u), second = SongTemplates::make (3, 2u);
    check (first.tracks[0].steps.patterns[0].hits.size() != second.tracks[0].steps.patterns[0].hits.size()
               || first.tracks[1].steps.patterns[0].hits.size() != second.tracks[1].steps.patterns[0].hits.size()
               || first.tracks[2].steps.patterns[0].hits.size() != second.tracks[2].steps.patterns[0].hits.size(),
           "ogni volta pattern diversi");
    check (SongTemplates::make (99, 1u).tracks.empty(), "un genere che non c'è: un brano vuoto");
}
