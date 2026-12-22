// Test dell'automazione del tempo (la corsia TEMPO): i conti fra battiti e secondi con i salti e le rampe (e ritorno);
// i punti si rimettono in ordine; la casella BPM sposta tutta la linea; il trasporto accelera dove deve; le note
// seguono il tempo, una voce no (suona in secondi dal suo inizio); il video resta fermo in secondi (la guida, la
// lunghezza dell'esportazione); il brano ricorda tutto; Sol legge i cambi.

#include "../src/AudioClips.h"
#include "../src/PictureLane.h"
#include "../src/ProjectFile.h"
#include "../src/SolBridge.h"
#include "../src/TempoMap.h"
#include "../src/VideoExport.h"
#include "TestCheck.h"

namespace
{
    constexpr double rate = 48000.0;
    constexpr int blockSize = 512;

    bool near (double a, double b, double tolerance = 1.0e-6) { return std::abs (a - b) <= tolerance; }

    std::vector<float> render (AudioEngine& engine, int numSamples)
    {
        juce::AudioBuffer<float> buffer (2, blockSize);
        std::vector<float> output;

        for (int done = 0; done < numSamples; done += blockSize)
        {
            engine.getNextAudioBlock (juce::AudioSourceChannelInfo (buffer));
            output.insert (output.end(), buffer.getReadPointer (0), buffer.getReadPointer (0) + blockSize);
        }

        output.resize ((size_t) numSamples);
        return output;
    }

    // Una rampa che sale da 0 a 1 in due secondi: il valore dice il punto del file
    std::shared_ptr<const AudioSample> ramp()
    {
        auto sample = std::make_shared<AudioSample>();
        sample->file = juce::File ("/prova/voce.wav");
        sample->sampleRate = rate;
        sample->audio.setSize (2, (int) (2.0 * rate));

        for (int i = 0; i < sample->audio.getNumSamples(); ++i)
            for (int channel = 0; channel < 2; ++channel)
                sample->audio.setSample (channel, i, (float) i / (float) sample->audio.getNumSamples());

        sample->peaks.assign (AudioSample::numPeaks, { 0.0f, 1.0f });
        return sample;
    }

    // 120 per 4 battiti (2 s), poi 240 di colpo
    TempoMap jumpMap() { return TempoMap ({ { 0.0, 120.0, false }, { 4.0, 240.0, false } }); }
}

void runTempoTests()
{
    std::cout << "\nAutomazione del tempo\n";

    {
        const TempoMap steady (120.0);
        check (steady.isConstant() && near (steady.secondsAt (8.0), 4.0) && near (steady.beatAt (4.0), 8.0) && near (steady.secondsAt (-2.0), -1.0),
               "senza cambi: a 120 otto battiti sono 4 secondi (e il conteggio prima è al tempo dell'inizio)");

        const auto jump = jumpMap();
        check (near (jump.bpmAt (3.99), 120.0) && near (jump.bpmAt (4.0), 240.0) && near (jump.bpmAt (100.0), 240.0),
               "un salto: prima 120, dal punto in poi 240");
        check (near (jump.secondsAt (4.0), 2.0) && near (jump.secondsAt (8.0), 3.0) && near (jump.beatAt (3.0), 8.0) && near (jump.beatAt (1.0), 2.0),
               "un salto: 4 battiti a 120 (2 s) e 4 a 240 (1 s); da secondi a battiti torna uguale");

        const TempoMap slowing ({ { 0.0, 100.0, false }, { 4.0, 200.0, true } });
        const auto expected = 60.0 / 25.0 * std::log (2.0); // i BPM salgono di 25 per battito
        check (near (slowing.bpmAt (2.0), 150.0) && near (slowing.secondsAt (4.0), expected) && near (slowing.bpmAt (9.0), 200.0),
               "una rampa: a metà strada 150, i secondi sono quelli della salita dritta (" + juce::String (slowing.secondsAt (4.0), 4) + ")");

        auto roundTrip = true;

        for (const auto beat : { 0.5, 1.0, 2.7, 3.99, 4.0, 5.5, 13.0 })
            roundTrip = roundTrip && near (slowing.beatAt (slowing.secondsAt (beat)), beat, 1.0e-9) && near (jump.beatAt (jump.secondsAt (beat)), beat, 1.0e-9);

        check (roundTrip, "da battito a secondi e ritorno, anche dentro la rampa e dopo");

        const TempoMap messy ({ { 8.0, 90.0, true }, { 2.0, 400.0, false }, { 8.0, 95.0, false }, { 0.5, 130.0, true } });
        const auto& points = messy.getPoints();
        check (points.size() == 3 && near (points[0].beat, 0.0) && ! points[0].ramp && near (points[0].bpm, 130.0)
                   && near (points[1].bpm, TempoMap::maximumBpm) && near (points[2].beat, 8.0) && near (points[2].bpm, 95.0),
               "i punti si mettono in ordine, il primo va all'inizio, i BPM restano fra 20 e 300, sullo stesso battito vince l'ultimo");

        const auto faster = jump.shifted (10.0);
        check (near (faster.getPoints()[0].bpm, 130.0) && near (faster.getPoints()[1].bpm, 250.0), "spostare tutta la linea di 10 BPM");
    }

    {
        Transport transport;
        transport.setTempoMap (jumpMap());
        transport.play();

        for (int done = 0; done < (int) (3.0 * rate); done += blockSize)
            transport.advance (blockSize, rate, [] (int, int, double, double, double) {});

        check (near (transport.getPositionInBeats(), 8.0, 0.05) && near (transport.getBpm(), 240.0),
               "il trasporto: dopo 3 secondi è al battito 8 (2 s a 120, 1 s a 240) e dice 240 BPM ("
                   + juce::String (transport.getPositionInBeats(), 3) + ")");

        transport.setBpm (250.0);
        check (near (transport.getTempoMap()->getPoints()[0].bpm, 130.0) && near (transport.getTempoMap()->getPoints()[1].bpm, 250.0),
               "la casella BPM con i cambi di tempo sposta tutta la linea");

        transport.setTempoMap (TempoMap (100.0));
        transport.setBpm (90.0);
        check (transport.getTempoMap()->isConstant() && near (transport.getBpm(), 90.0), "senza cambi la casella BPM mette il tempo e basta");
    }

    {
        // Una voce messa al battito 2, con un salto di tempo nel mezzo, resta in secondi
        AudioEngine engine;
        engine.prepareToPlay (blockSize, rate);
        engine.metronome.setEnabled (false);
        engine.transport.setTempoMap (jumpMap());
        auto& track = engine.addTrack (true);
        const auto clip = AudioClips::makeClip (ramp(), 2.0, *engine.transport.getTempoMap());
        check (near (clip.length, 2.0 + 4.0, 1.0e-9),
               "una voce di 2 s dal battito 2: 1 s a 120 (2 battiti) e 1 s a 240 (4 battiti), lunga 6 battiti");

        track.midi.setClips ({ clip });
        engine.transport.play();
        const auto output = render (engine, (int) (3.5 * rate));
        const auto at = [&output] (double seconds) { return output[(size_t) (seconds * rate)]; };
        check (near (at (1.5), 0.25, 0.01) && near (at (2.5), 0.75, 0.01) && near (at (2.9), 0.95, 0.01),
               "la voce suona alla sua velocità anche dopo il salto (" + juce::String (at (2.5), 3) + " a 2,5 s)");
    }

    {
        // Il video resta in secondi: la guida e la lunghezza dell'esportazione vengono dai secondi
        juce::ScopedJuceInitialiser_GUI gui;
        AudioEngine engine;
        engine.transport.setTempoMap (jumpMap());
        engine.picture.file = juce::File ("/tmp/film.mov");
        engine.picture.startSeconds = 1.0;
        engine.picture.info.fps = 25.0;
        engine.picture.info.durationSeconds = 2.0;

        const auto range = VideoExport::beatsOf (engine);
        check (near (range.getStart(), 2.0) && near (range.getEnd(), 8.0),
               "il video da 1 s a 3 s va dal battito 2 all'8 (1 s a 120, poi 1 s a 240)");

        auto& guide = engine.addTrack (true);
        Clip clip;
        clip.id = newClipId();
        clip.name = Video::guideClipName;
        clip.audioFile = juce::File ("/tmp/film-audio.wav");
        clip.length = clip.loopLength = 3.0;
        guide.midi.setClips ({ clip });

        TimelineView view;
        PictureLane lane (engine, view, 150);
        lane.alignGuide();
        const auto placed = guide.midi.getClips()[0];
        check (near (placed.start, 2.0) && near (placed.length, 6.0) && ! placed.followTempo,
               "la guida va con il video: dal battito 2 all'8, com'è");

        engine.transport.setTempoMap (TempoMap ({ { 0.0, 60.0, false }, { 1.0, 120.0, true } }));
        lane.alignGuide();
        const auto moved = guide.midi.getClips()[0];
        check (near (engine.transport.secondsAt (moved.start), 1.0, 1.0e-9) && near (engine.transport.secondsAt (moved.end()), 3.0, 1.0e-9),
               "cambiando il tempo la guida resta a 1 s - 3 s del brano");
    }

    {
        AudioEngine engine;
        engine.transport.setTempoMap (TempoMap ({ { 0.0, 100.0, false }, { 32.0, 128.0, false }, { 48.0, 90.0, true } }));
        engine.tempoLaneVisible = true;
        engine.tempoLaneHeight = 120;
        const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("SolDawTempo");
        const auto xml = ProjectFile::toXml (engine.captureProject(), folder);
        auto read = ProjectFile::fromXml (*xml, folder);
        check (read.has_value() && read->tempoLaneVisible && read->tempoLaneHeight == 120 && near (read->bpm, 100.0) && read->tempoChanges.size() == 2
                   && near (read->tempoChanges[1].beat, 48.0) && read->tempoChanges[1].ramp && ! read->tempoChanges[0].ramp,
               "il brano ricorda la corsia TEMPO (aperta, alta 120) e i suoi punti");

        AudioEngine other;
        other.applyProject (std::move (*read));
        check (*other.transport.getTempoMap() == *engine.transport.getTempoMap() && other.tempoLaneVisible, "riaprendo il brano il tempo è lo stesso");

        const auto text = SolBridge::describe (engine, {});
        check (text.contains ("100 BPM at the start") && text.contains ("bar 9 jumps to 128 BPM") && text.contains ("bar 13 ramps"),
               "Sol legge i cambi di tempo");
    }
}
