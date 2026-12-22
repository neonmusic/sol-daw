// Test della traccia video: quello che si legge da ffprobe e da FFmpeg (fotogrammi al secondo, informazioni,
// tagli di scena), il fotogramma che si vede a ogni punto del brano, il timecode, il brano che ricorda il video (anche
// con il percorso relativo); e, se FFmpeg c'è, la preparazione vera di un videino rosso e blu: i fotogrammi e il
// taglio a metà.

#include "../src/AudioEngine.h"
#include "../src/ProjectFile.h"
#include "../src/SolBridge.h"
#include "../src/Video.h"
#include "../src/VideoMonitor.h"
#include "../src/PictureLane.h"
#include "../src/VideoExport.h"
#include "TestCheck.h"

namespace
{
    bool near (double a, double b, double tolerance = 1.0e-6) { return std::abs (a - b) < tolerance; }
}

void runVideoTests()
{
    std::cout << "\nTraccia video\n";

    check (near (Video::parseRate ("24000/1001"), 23.976, 0.001) && near (Video::parseRate ("25/1"), 25.0) && near (Video::parseRate ("30"), 30.0)
               && juce::exactlyEqual (Video::parseRate ("0/0"), 0.0),
           "i fotogrammi al secondo: 24000/1001 = 23.976, 25/1, 30, 0/0");

    {
        const juce::String json = R"({ "streams": [
            { "codec_type": "video", "codec_name": "mjpeg", "width": 600, "height": 600, "avg_frame_rate": "0/0", "r_frame_rate": "90000/1",
              "disposition": { "attached_pic": 1 } },
            { "codec_type": "video", "codec_name": "h264", "width": 1920, "height": 1080, "avg_frame_rate": "24000/1001",
              "r_frame_rate": "48000/1001", "duration": "12.512500", "disposition": { "attached_pic": 0 } },
            { "codec_type": "audio", "codec_name": "aac" } ],
          "format": { "duration": "12.600000" } })";

        const auto info = Video::parseProbe (json);
        check (info.has_value() && info->width == 1920 && info->height == 1080 && info->codec == "h264", "ffprobe: il video vero, non la copertina");
        check (info.has_value() && near (info->fps, 23.976, 0.001) && near (info->durationSeconds, 12.5125) && info->hasAudio,
               "la media dei fotogrammi (non il doppio degli interlacciati), la durata, l'audio");
        check (info.has_value() && info->frameCount() == 300, "300 fotogrammi");

        check (! Video::parseProbe (R"({ "streams": [ { "codec_type": "audio" } ], "format": { "duration": "3" } })").has_value(),
               "un file solo audio non è un video");
        check (! Video::parseProbe ("not json").has_value(), "una risposta storta non è un video");
    }

    {
        const juce::String output = "[Parsed_showinfo_1 @ 0x5] n:   0 pts:     25 pts_time:1       duration: 1\n"
                                    "[Parsed_showinfo_1 @ 0x5] n:   1 pts:     26 pts_time:1.04    duration: 1\n"
                                    "frame=   50 fps=0.0 q=-0.0 size=N/A\n"
                                    "[Parsed_showinfo_1 @ 0x5] n:   2 pts:    100 pts_time:4.5     duration: 1\n";
        const auto cuts = Video::parseCuts (output);
        check (cuts.size() == 2 && near (cuts[0], 1.0) && near (cuts[1], 4.5), "i tagli di scena da showinfo (due quasi insieme contano una volta)");
    }

    {
        Video::Picture picture;
        picture.file = juce::File ("/tmp/film.mov");
        picture.startSeconds = 2.0;
        picture.info.fps = 25.0;
        picture.info.durationSeconds = 10.0;

        check (picture.frameAt (1.9) == -1 && picture.frameAt (2.0) == 0 && picture.frameAt (3.0) == 25 && picture.frameAt (11.99) == 249
                   && picture.frameAt (12.0) == -1,
               "il fotogramma che si vede: niente prima e dopo il video, 25 per secondo");
        check (Video::timecode (3723.5, 25.0) == "01:02:03:12" && Video::timecode (0.0, 23.976) == "00:00:00:00",
               "il timecode: ore, minuti, secondi, fotogrammi");
    }

    {
        // Il brano ricorda il video; dentro la cartella del brano con il percorso relativo
        const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("SolDawTests-picture");
        Video::Picture picture;
        picture.file = folder.getChildFile ("Video").getChildFile ("night drive.mov");
        picture.startSeconds = 4.25;
        picture.visible = false;
        picture.info = { 1920, 1080, 29.97, 61.5, true, "prores" };
        picture.cuts = { 2.5, 10.125 };

        const auto xml = Video::toXml (picture, folder);
        check (xml->getStringAttribute ("file") == "Video/night drive.mov", "nel brano il percorso è relativo alla sua cartella");

        const auto back = Video::fromXml (*xml, folder);
        check (back.file == picture.file && near (back.startSeconds, 4.25) && ! back.visible && back.info.width == 1920 && near (back.info.fps, 29.97)
                   && back.info.hasAudio && back.info.codec == "prores" && back.cuts.size() == 2 && near (back.cuts[1], 10.125),
               "il video si rilegge com'era");

        AudioEngine engine;
        engine.picture = picture;
        auto project = ProjectFile::fromXml (*ProjectFile::toXml (engine.captureProject(), folder), folder);
        AudioEngine loaded;

        if (project.has_value())
            loaded.applyProject (std::move (*project));

        check (loaded.picture.file == picture.file && near (loaded.picture.startSeconds, 4.25), "attraverso il motore e il file del brano");

        // Sol sa dove sono i tagli, in battute (120 BPM: 2 secondi a battuta)
        loaded.transport.setBpm (120.0);
        const auto described = SolBridge::describe (loaded, {});
        check (described.contains ("PICTURE") && described.contains ("night drive.mov") && described.contains ("00:00:02:14 = bar 4.3"),
               "Sol legge il video e i tagli di scena in battute");

        AudioEngine empty;
        check (ProjectFile::toXml (empty.captureProject())->getChildByName ("Picture") == nullptr, "un brano senza video non lo scrive");
    }

    {
        // Il MONITOR: il fotogramma del punto del brano; mentre suona toglie il ritardo della scheda
        juce::ScopedJuceInitialiser_GUI gui;
        AudioEngine engine;
        engine.prepareToPlay (512, 48000.0);
        engine.metronome.setEnabled (false);
        engine.transport.setBpm (120.0); // mezzo secondo a battito
        engine.picture.file = juce::File ("/tmp/film.mov");
        engine.picture.startSeconds = 2.0;
        engine.picture.info.fps = 25.0;
        engine.picture.info.durationSeconds = 10.0;

        VideoMonitor monitor (engine, [] { return 0.1; });
        engine.transport.setCue (8.0); // 4 secondi
        juce::AudioBuffer<float> buffer (2, 512);
        engine.getNextAudioBlock (juce::AudioSourceChannelInfo (&buffer, 0, 512));
        monitor.update();
        check (monitor.shownFrame() == 50, "fermo: il fotogramma del punto da cui parte Play (2 secondi dentro il video = 50)");

        engine.transport.play (8.0);

        for (int i = 0; i < 10; ++i)
            engine.getNextAudioBlock (juce::AudioSourceChannelInfo (&buffer, 0, 512));

        monitor.update();
        const auto expected = (int) std::floor ((8.0 * 0.5 + 10 * 512 / 48000.0 - 0.1 - 2.0) * 25.0);
        check (std::abs (monitor.shownFrame() - expected) <= 1, "mentre suona, meno il ritardo della scheda (" + juce::String (monitor.shownFrame()) + ")");

        engine.transport.stop();
        engine.transport.setCue (0.0);
        engine.getNextAudioBlock (juce::AudioSourceChannelInfo (&buffer, 0, 512));
        monitor.update();
        check (monitor.shownFrame() == -1, "prima che cominci il video: nessun fotogramma");
    }

    {
        // Il timecode sul righello si ricorda anche senza video
        Video::Picture none;
        none.timecodeRuler = true;
        const auto back = Video::fromXml (*Video::toXml (none, {}), {});
        check (back.timecodeRuler && back.isEmpty(), "il timecode sul righello si ricorda anche in un brano senza video");

        // La traccia guida segue il video: dove comincia e il BPM
        juce::ScopedJuceInitialiser_GUI gui;
        AudioEngine engine;
        engine.transport.setBpm (120.0);
        engine.picture.file = juce::File ("/tmp/film.mov");
        engine.picture.startSeconds = 2.0;
        engine.picture.info.fps = 25.0;
        engine.picture.info.durationSeconds = 10.0;

        auto& guide = engine.addTrack (true);
        Clip clip;
        clip.id = newClipId();
        clip.name = Video::guideClipName;
        clip.audioFile = juce::File ("/tmp/film-audio.wav");
        clip.start = 0.0;
        clip.length = clip.loopLength = 3.0;
        guide.midi.setClips ({ clip });

        TimelineView view;
        PictureLane lane (engine, view, 150);
        check (lane.alignGuide(), "la clip guida si trova");
        check (std::abs (guide.midi.getClips()[0].start - 4.0) < 1.0e-9 && std::abs (guide.midi.getClips()[0].length - 20.0) < 1.0e-9
                   && ! guide.midi.getClips()[0].followTempo,
               "la guida comincia con il video (2 s = battito 4) e dura quanto lui (10 s = 20 battiti), com'è");

        engine.transport.setBpm (60.0);
        engine.picture.startSeconds = 3.0;
        lane.alignGuide();
        check (std::abs (guide.midi.getClips()[0].start - 3.0) < 1.0e-9 && std::abs (guide.midi.getClips()[0].length - 10.0) < 1.0e-9,
               "cambiando BPM e inizio del video, la guida lo segue");
    }

    {
        // L'esportazione: il contenitore giusto e FFmpeg che copia il video
        check (Video::exportExtension (juce::File ("/v/film.MP4"), false) == ".mp4" && Video::exportExtension (juce::File ("/v/film.mov"), false) == ".mov"
                   && Video::exportExtension (juce::File ("/v/film.wmv"), false) == ".mkv" && Video::exportExtension (juce::File ("/v/film.webm"), false) == ".webm",
               "il file esportato: lo stesso contenitore, o mkv se non va");
        check (Video::exportExtension (juce::File ("/v/film.mp4"), true) == ".mov" && Video::exportExtension (juce::File ("/v/film.mkv"), true) == ".mkv",
               "con l'audio non compresso: mov o mkv");

        const auto arguments = Video::muxArguments (juce::File ("/usr/bin/ffmpeg"), juce::File ("/v/film.mp4"), juce::File ("/t/mix.wav"),
                                                    juce::File ("/e/out.mp4"), false, 12.5);
        const auto joined = arguments.joinIntoString (" ");
        check (joined.contains ("-map 0:v:0 -map 1:a:0 -c:v copy") && joined.contains ("-c:a aac -b:a 320k") && joined.contains ("-t 12.500")
                   && joined.contains ("+faststart"),
               "FFmpeg: il video copiato com'è, il mix in AAC 320, lungo quanto il video");
        check (Video::muxArguments ({}, {}, {}, juce::File ("/e/out.mov"), true, 1.0).joinIntoString (" ").contains ("-c:a pcm_s24le")
                   && Video::muxArguments ({}, {}, {}, juce::File ("/e/out.webm"), false, 1.0).joinIntoString (" ").contains ("libopus"),
               "PCM 24 bit; Opus per webm");

        // La traccia guida resta fuori dal mix, e poi torna com'era
        AudioEngine engine;
        auto& guide = engine.addTrack (true);
        Clip clip;
        clip.id = newClipId();
        clip.name = Video::guideClipName;
        clip.audioFile = juce::File ("/tmp/guide.wav");
        guide.midi.setClips ({ clip });
        const auto muted = VideoExport::muteGuides (engine);
        check (muted.size() == 1 && guide.channel.isMuted(), "durante l'esportazione la guida è muta");
        VideoExport::unmute (engine, muted);
        check (! guide.channel.isMuted(), "dopo torna com'era");
    }

    {
        // Il montaggio: i pezzi, le dissolvenze, il ritorno al video intero
        Video::Picture picture;
        picture.file = juce::File ("/tmp/film.mov");
        picture.info.fps = 25.0;
        picture.info.durationSeconds = 10.0;
        picture.startSeconds = 2.0;

        check (picture.effectivePieces().size() == 1 && near (picture.endSeconds(), 12.0) && ! picture.isEdited(), "senza montaggio: il video intero è un pezzo solo");

        // Due pezzi: 0-4 s del video a 2 s del brano, poi 6-10 s (saltando 4-6) subito dopo, a 6 s
        picture.pieces = { { 6.0, 10.0, 6.0, 0.0, 1.0 }, { 0.0, 4.0, 2.0, 0.5, 0.0 } };
        picture.tidy();
        check (picture.isEdited() && near (picture.pieces[0].at, 2.0) && near (picture.startSeconds, 2.0) && near (picture.endSeconds(), 10.0),
               "i pezzi in ordine; dove comincia e dove finisce");
        check (picture.frameAt (2.0) == 0 && picture.frameAt (6.0) == 150 && picture.frameAt (9.5) == 237, "il fotogramma giusto in ogni pezzo");

        std::array<Video::Layer, 3> layers;
        check (picture.layersAt (2.25, layers) == 1 && std::abs (layers[0].opacity - 0.5f) < 0.01f, "il fade dal nero: a metà, mezzo visibile");
        check (picture.layersAt (9.75, layers) == 1 && std::abs (layers[0].opacity - 0.25f) < 0.01f, "il fade verso il nero alla fine");

        // La dissolvenza incrociata: il primo pezzo si allunga sotto l'inizio del secondo
        picture.pieces[0].out = 5.0; // ora finisce a 7 s del brano, il secondo comincia a 6
        picture.tidy();
        check (near (picture.effectiveFadeIn (picture.pieces, 1), 1.0), "un pezzo sopra quello prima: la dissolvenza dura il tratto in comune");
        check (picture.layersAt (6.5, layers) == 2 && layers[0].frame == 112 && std::abs (layers[1].opacity - 0.5f) < 0.01f,
               "a metà della dissolvenza: sotto il primo, sopra il secondo a metà");

        // Un pezzo solo, intero e pulito: di nuovo il video com'era (l'esportazione copia le immagini)
        picture.pieces = { { 0.0, 10.0, 3.0, 0.0, 0.0 } };
        picture.tidy();
        check (! picture.isEdited() && near (picture.startSeconds, 3.0), "un pezzo solo intero torna il video com'era (spostato)");

        picture.pieces = { { 0.0, 4.0, 1.0, 0.0, 0.0 }, { 4.0, 10.0, 6.0, 0.0, 0.0 } };
        picture.tidy();
        const auto back = Video::fromXml (*Video::toXml (picture, {}), {});
        check (back.pieces.size() == 2 && near (back.pieces[1].at, 6.0) && near (back.pieces[1].in, 4.0), "il brano ricorda il montaggio");

        picture.laneHeight = 150;
        check (Video::fromXml (*Video::toXml (picture, {}), {}).laneHeight == 150, "e l'altezza della corsia");
        check (Video::exportExtension (juce::File ("/v/film.mkv"), false, true) == ".mp4", "con il montaggio si esporta un mp4 (H.264)");

        const auto graph = Video::editArguments (juce::File ("/usr/bin/ffmpeg"), picture, juce::File ("/t/mix.wav"), juce::File ("/e/out.mp4"), false, true)
                               .joinIntoString (" ");
        check (graph.contains ("split=2") && graph.contains ("trim=start=4.000000:end=10.000000") && graph.contains ("setpts=PTS+5.000000/TB")
                   && graph.contains ("libx264") && graph.contains ("-t 11.000"),
               "FFmpeg ricompone i pezzi: tagliati, al loro posto, H.264, lungo quanto il montaggio");

        // Nella corsia: tagliare, annullare, e la traccia guida che segue i pezzi
        juce::ScopedJuceInitialiser_GUI gui;
        AudioEngine engine;
        engine.transport.setBpm (120.0);
        engine.picture.file = picture.file;
        engine.picture.info = picture.info;
        engine.picture.startSeconds = 0.0;

        auto& guide = engine.addTrack (true);
        Clip clip;
        clip.id = newClipId();
        clip.name = Video::guideClipName;
        clip.audioFile = juce::File ("/tmp/guide.wav");
        guide.midi.setClips ({ clip });

        TimelineView view;
        PictureLane lane (engine, view, 150);
        check (lane.splitAt (4.01) && engine.picture.pieces.size() == 2 && near (engine.picture.pieces[1].in, 4.0) && near (engine.picture.pieces[1].at, 4.0),
               "Split: due pezzi, il taglio al fotogramma");

        lane.alignGuide();
        const auto clips = guide.midi.getClips();
        check (clips.size() == 2 && near (clips[1].offset, 8.0) && near (clips[1].start, 8.0) && near (clips[0].length, 8.0),
               "la traccia guida si taglia anche lei: una clip per pezzo, dallo stesso punto del suo audio");

        lane.undo();
        check (! engine.picture.isEdited(), "Annulla: di nuovo il video intero");
        lane.redo();
        check (engine.picture.pieces.size() == 2, "Ripeti: di nuovo due pezzi");

        // La velocità: il secondo pezzo (4-10 s del video) al 50%, lungo il doppio; la guida si stira con lui
        engine.picture.pieces[1].speed = 0.5;
        engine.picture.tidy();
        lane.alignGuide();
        const auto slow = guide.midi.getClips();
        check (near (engine.picture.endSeconds(), 16.0) && slow.size() == 2 && slow[1].followTempo && near (slow[1].fileBpm, 240.0)
                 && near (slow[1].length, 24.0) && near (slow[1].offset, 16.0) && ! slow[0].followTempo,
               "al 50%: il pezzo dura 12 s; la sua clip guida segue il tempo a 240 BPM (si stira al doppio), dallo stesso punto");

        engine.picture.pieces[1].guideAudio = false;
        lane.alignGuide();
        check (guide.midi.getClips().size() == 1, "la guida di un pezzo zittito non c'è");
    }

    {
        // La velocità dei pezzi: i fotogrammi, il taglio, il salvataggio, FFmpeg
        Video::Picture picture;
        picture.file = juce::File ("/tmp/film.mov");
        picture.info.fps = 25.0;
        picture.info.durationSeconds = 10.0;

        // Tutto il video al 50% dalla battuta 1: dura 20 s, a 4 s del brano si vede il secondo 2 del video
        picture.pieces = { { 0.0, 10.0, 0.0, 0.0, 0.0, 0.5 } };
        picture.tidy();
        check (picture.isEdited() && near (picture.endSeconds(), 20.0), "un video intero rallentato resta un montaggio, lungo il doppio");
        check (picture.frameAt (4.0) == 50 && picture.frameAt (19.99) == 249, "al 50% il fotogramma giusto (a 4 s del brano il secondo 2)");

        picture.pieces = { { 0.0, 10.0, 0.0, 0.0, 0.0, 2.0 } };
        picture.tidy();
        check (near (picture.endSeconds(), 5.0) && picture.frameAt (2.0) == 100, "al 200% dura la metà");

        picture.pieces = { { 0.0, 10.0, 0.0, 0.0, 0.0, 9.0 } };
        picture.tidy();
        check (near (picture.pieces[0].speed, Video::Piece::maximumSpeed), "la velocità resta fra 10% e 400%");

        // Il taglio di un pezzo rallentato: al fotogramma del file, il secondo pezzo con la stessa velocità
        juce::ScopedJuceInitialiser_GUI gui;
        AudioEngine engine;
        engine.transport.setBpm (120.0);
        engine.picture = picture;
        engine.picture.pieces = { { 0.0, 10.0, 0.0, 0.0, 0.0, 0.5 } };
        TimelineView view;
        PictureLane lane (engine, view, 150);
        check (lane.splitAt (6.0) && engine.picture.pieces.size() == 2 && near (engine.picture.pieces[1].in, 3.0) && near (engine.picture.pieces[1].at, 6.0)
                 && near (engine.picture.pieces[1].speed, 0.5) && near (engine.picture.endSeconds(), 20.0),
               "Split di un pezzo al 50%: a 6 s del brano il secondo 3 del video, il resto non si muove");

        picture.pieces = { { 1.0, 3.0, 2.0, 0.0, 0.0, 0.5, false } };
        picture.tidy();
        const auto back = Video::fromXml (*Video::toXml (picture, {}), {});
        check (back.pieces.size() == 1 && near (back.pieces[0].speed, 0.5) && ! back.pieces[0].guideAudio, "il brano ricorda la velocità e la guida zittita");

        const auto normal = Video::editArguments (juce::File ("/usr/bin/ffmpeg"), picture, juce::File ("/t/mix.wav"), juce::File ("/e/out.mp4"), false, true)
                                .joinIntoString (" ");
        const auto smooth = Video::editArguments (juce::File ("/usr/bin/ffmpeg"), picture, juce::File ("/t/mix.wav"), juce::File ("/e/out.mp4"), false, true, true)
                                .joinIntoString (" ");
        check (normal.contains ("setpts=(PTS-STARTPTS)/0.500000,fps=") && ! normal.contains ("minterpolate") && normal.contains ("-t 4.000"),
               "FFmpeg: il pezzo al 50% si allunga (setpts), 4 s");
        check (smooth.contains ("minterpolate=fps=25.000000"), "Smooth slow motion: i fotogrammi in mezzo inventati");
    }

    // Con FFmpeg vero: un videino di 2 secondi, rosso e poi blu, a 25 fotogrammi
    if (! Video::isAvailable())
    {
        std::cout << "  (FFmpeg non c'è: la prova vera si salta)\n";
        return;
    }

    const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("SolDawTests-video");
    folder.deleteRecursively();
    folder.createDirectory();
    const auto film = folder.getChildFile ("red then blue.mp4");

    juce::ChildProcess make;
    make.start (juce::StringArray { Video::findProgram ("ffmpeg").getFullPathName(), "-nostdin", "-loglevel", "error", "-y",
                                    "-f", "lavfi", "-i", "color=red:s=160x90:r=25:d=1", "-f", "lavfi", "-i", "color=blue:s=160x90:r=25:d=1",
                                    "-f", "lavfi", "-i", "sine=frequency=440:duration=2",
                                    "-filter_complex", "[0:v][1:v]concat=n=2:v=1:a=0[v]", "-map", "[v]", "-map", "2:a",
                                    "-c:v", "libx264", "-pix_fmt", "yuv420p", "-c:a", "aac", film.getFullPathName() });
    make.waitForProcessToFinish (30000);

    juce::String error;
    const auto info = Video::probe (film, &error);
    check (info.has_value() && info->width == 160 && near (info->fps, 25.0) && near (info->durationSeconds, 2.0, 0.1) && info->hasAudio,
           "ffprobe vero: 160×90, 25 fotogrammi, 2 secondi, con l'audio" + (error.isNotEmpty() ? " (" + error + ")" : juce::String()));
    check (! Video::probe (folder.getChildFile ("missing.mp4")).has_value(), "un file che non c'è non è un video");

    if (info.has_value())
    {
        const auto cache = Video::cacheFolderFor (film);
        auto finished = false;

        {
            Video::Preparation preparation (film, *info, [&finished] (bool, const juce::String&) { finished = true; });

            for (int wait = 0; wait < 300 && ! Video::isPrepared (cache); ++wait)
                juce::Thread::sleep (100);

            check (preparation.getProgress() > 0.99f, "la barra arriva in fondo");
        }

        check (Video::isPrepared (cache), "la copia leggera è pronta");
        check (Video::frameFile (cache, 0).existsAsFile() && Video::frameFile (cache, 49).existsAsFile() && ! Video::frameFile (cache, 50).existsAsFile(),
               "un JPEG per ogni fotogramma: 50");

        const auto image = juce::ImageFileFormat::loadFrom (Video::frameFile (cache, 10));
        const auto later = juce::ImageFileFormat::loadFrom (Video::frameFile (cache, 40));
        check (image.isValid() && image.getHeight() == 360 && image.getPixelAt (5, 5).getRed() > 200 && later.getPixelAt (5, 5).getBlue() > 200,
               "alti 360 punti; prima rosso, poi blu");

        const auto cuts = Video::readCuts (cache);
        check (cuts.size() == 1 && near (cuts[0], 1.0, 0.05), "il taglio di scena a 1 secondo (" + juce::String ((int) cuts.size()) + " trovati)");

        // L'audio del video per la traccia guida: un WAV stereo a 48 kHz lungo quanto il video
        const auto wav = Video::guideAudioFile (film);
        juce::String audioError;
        check (Video::extractAudio (film, wav, &audioError), "FFmpeg estrae l'audio del video" + (audioError.isNotEmpty() ? " (" + audioError + ")" : juce::String()));

        juce::AudioFormatManager formats;
        formats.registerBasicFormats();

        if (std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (wav)); reader != nullptr)
            check (reader->numChannels == 2 && std::abs (reader->sampleRate - 48000.0) < 1.0
                       && std::abs ((double) reader->lengthInSamples / reader->sampleRate - 2.0) < 0.1,
                   "il WAV della guida: stereo, 48 kHz, 2 secondi");
        else
            check (false, "il WAV della guida si legge");

        // L'esportazione vera: il brano (una nota di Sol Synth) sul videino, che comincia alla battuta 2
        {
            AudioEngine engine;
            engine.prepareToPlay (512, 48000.0);
            engine.metronome.setEnabled (false);
            engine.transport.setBpm (120.0);
            engine.picture.file = film;
            engine.picture.info = *info;
            engine.picture.startSeconds = 2.0;
            Clip note;
            note.id = newClipId();
            note.start = 0.0;
            note.length = note.loopLength = 16.0;
            note.notes.push_back ({ 60, 0.0, 16.0, 100 });
            engine.getTrack (0).midi.setClips ({ note });

            const auto originalSize = film.getSize();
            VideoExport::Settings settings;
            settings.output = folder.getChildFile ("exported.mp4");
            VideoExport::Progress progress;
            const auto result = VideoExport::run (engine, settings, progress);
            check (result.wasOk() && settings.output.existsAsFile(), "il video esportato c'è" + (result.failed() ? " (" + result.getErrorMessage() + ")" : juce::String()));
            check (film.getSize() == originalSize, "il video originale non si tocca");
            check (progress.done.load() > 0.99f, "la barra arriva in fondo");

            const auto exported = Video::probe (settings.output);
            check (exported.has_value() && exported->codec == "h264" && exported->width == 160 && exported->hasAudio && std::abs (exported->durationSeconds - 2.0) < 0.1,
                   "il video è lo stesso (h264, 160 punti, 2 secondi) e ha l'audio");

            juce::ChildProcess streams;
            streams.start (juce::StringArray { Video::findProgram ("ffprobe").getFullPathName(), "-v", "error", "-show_streams", settings.output.getFullPathName() });
            const auto described = streams.readAllProcessOutput();
            check (described.contains ("codec_name=aac") && described.contains ("sample_rate=48000"), "l'audio è AAC a 48 kHz");

            juce::ChildProcess loudness;
            loudness.start (juce::StringArray { Video::findProgram ("ffmpeg").getFullPathName(), "-nostdin", "-hide_banner", "-i", settings.output.getFullPathName(),
                                                "-af", "volumedetect", "-f", "null", "-" });
            const auto volume = loudness.readAllProcessOutput().fromFirstOccurrenceOf ("max_volume:", false, false).trim().getDoubleValue();
            check (volume > -40.0, "dentro c'è il mix (picco " + juce::String (volume, 1) + " dB), non il seno del video");

            // A tempo: una nota che comincia mezzo secondo dopo l'inizio del video (battito 5) si sente a 0,5 s nel video
            note.notes = { { 60, 5.0, 1.0, 100 } };
            engine.getTrack (0).midi.setClips ({ note });
            settings.output = folder.getChildFile ("in-time.mp4");
            VideoExport::Progress timed;
            VideoExport::run (engine, settings, timed);

            juce::ChildProcess silence;
            silence.start (juce::StringArray { Video::findProgram ("ffmpeg").getFullPathName(), "-nostdin", "-hide_banner", "-i", settings.output.getFullPathName(),
                                               "-af", "silencedetect=n=-50dB:d=0.05", "-f", "null", "-" });
            const auto silenceEnd = silence.readAllProcessOutput().fromFirstOccurrenceOf ("silence_end:", false, false).trim().getDoubleValue();
            check (std::abs (silenceEnd - 0.5) < 0.03, "la nota si sente a 0,5 s nel video (" + juce::String (silenceEnd, 3) + " s): l'audio è a tempo con le immagini");

            // Il montaggio esportato: il rosso (0-1 s del video) alla battuta 2, poi mezzo secondo di nero, poi il blu
            engine.picture.pieces = { { 0.0, 1.0, 2.0, 0.0, 0.0 }, { 1.0, 2.0, 3.5, 0.0, 0.0 } };
            engine.picture.tidy();
            settings.output = folder.getChildFile ("edited.mp4");
            VideoExport::Progress editing;
            const auto edited = VideoExport::run (engine, settings, editing);
            check (edited.wasOk(), "il montaggio si esporta" + (edited.failed() ? " (" + edited.getErrorMessage() + ")" : juce::String()));

            const auto editedInfo = Video::probe (settings.output);
            check (editedInfo.has_value() && std::abs (editedInfo->durationSeconds - 2.5) < 0.1 && editedInfo->hasAudio,
                   "lungo quanto il montaggio (2,5 s), con l'audio");

            const auto colourAt = [&] (double seconds)
            {
                const auto still = folder.getChildFile ("still.png");
                juce::ChildProcess grab;
                grab.start (juce::StringArray { Video::findProgram ("ffmpeg").getFullPathName(), "-nostdin", "-loglevel", "error", "-y", "-ss", juce::String (seconds, 3),
                                                "-i", settings.output.getFullPathName(), "-frames:v", "1", still.getFullPathName() });
                grab.waitForProcessToFinish (20000);
                return juce::ImageFileFormat::loadFrom (still).getPixelAt (80, 45);
            };

            const auto red = colourAt (0.5), gap = colourAt (1.25), blue = colourAt (2.0);
            check (red.getRed() > 200 && red.getBlue() < 60, "nel montaggio: prima il rosso");
            check (gap.getBrightness() < 0.1f, "poi il nero fra i due pezzi");
            check (blue.getBlue() > 200 && blue.getRed() < 60, "poi il blu");

            // La dissolvenza incrociata esportata: il blu entra sopra il rosso per mezzo secondo
            engine.picture.pieces = { { 0.0, 1.0, 2.0, 0.0, 0.0 }, { 1.0, 2.0, 2.5, 0.0, 0.0 } };
            engine.picture.tidy();
            settings.output = folder.getChildFile ("dissolve.mp4");
            VideoExport::Progress dissolving;
            check (VideoExport::run (engine, settings, dissolving).wasOk(), "la dissolvenza si esporta");
            const auto middle = colourAt (0.75);
            check (middle.getRed() > 70 && middle.getBlue() > 70, "a metà della dissolvenza: rosso e blu insieme ("
                                                                    + juce::String (middle.getRed()) + ", " + juce::String (middle.getBlue()) + ")");
            // Un pezzo rallentato esportato: il rosso (1 s del video) al 50% dura 2 s, poi il blu
            engine.picture.pieces = { { 0.0, 1.0, 2.0, 0.0, 0.0, 0.5 }, { 1.0, 2.0, 4.0, 0.0, 0.0 } };
            engine.picture.tidy();
            settings.output = folder.getChildFile ("slow.mp4");
            VideoExport::Progress slowing;
            check (VideoExport::run (engine, settings, slowing).wasOk(), "un pezzo rallentato si esporta");
            const auto slowInfo = Video::probe (settings.output);
            const auto stillRed = colourAt (1.6), nowBlue = colourAt (2.5);
            check (slowInfo.has_value() && std::abs (slowInfo->durationSeconds - 3.0) < 0.1 && stillRed.getRed() > 200 && nowBlue.getBlue() > 200,
                   "al 50% il rosso dura 2 s (a 1,6 s ancora rosso, a 2,5 s blu), il video 3 s");
            engine.picture.pieces.clear();

            // Si esporta quello che si sente: senza musica, con la guida accesa, nel video c'è l'audio originale
            {
                AudioEngine quiet;
                quiet.prepareToPlay (512, 48000.0);
                quiet.metronome.setEnabled (false);
                quiet.picture.file = film;
                quiet.picture.info = *info;
                const auto wavGuide = Video::guideAudioFile (film);
                juce::AudioFormatManager guideFormats;
                AudioSample::registerFormats (guideFormats);
                auto guideClip = AudioClips::makeClip (AudioSample::load (wavGuide, guideFormats), 0.0, quiet.transport.getBpm());
                guideClip.name = Video::guideClipName;
                guideClip.followTempo = false;
                quiet.addTrack (true).midi.setClips ({ guideClip });

                VideoExport::Settings original;
                original.output = folder.getChildFile ("with-guide.mp4");
                VideoExport::Progress guided;
                VideoExport::run (quiet, original, guided);

                juce::ChildProcess level;
                level.start (juce::StringArray { Video::findProgram ("ffmpeg").getFullPathName(), "-nostdin", "-hide_banner", "-i", original.output.getFullPathName(),
                                                 "-af", "volumedetect", "-f", "null", "-" });
                const auto peak = level.readAllProcessOutput().fromFirstOccurrenceOf ("max_volume:", false, false).trim().getDoubleValue();
                check (peak > -30.0, "con la guida accesa, nel video c'è l'audio originale (picco " + juce::String (peak, 1) + " dB)");
            }

            const auto cancelled = folder.getChildFile ("cancelled.mp4");
            settings.output = cancelled;
            VideoExport::Progress stop;
            stop.cancelled.store (true);
            check (VideoExport::run (engine, settings, stop).failed() && ! cancelled.existsAsFile(), "annullata: niente file a metà");
        }

        // Fermarla a metà non lascia niente di appeso
        {
            Video::Preparation stopped (film, *info, nullptr);
            juce::Thread::sleep (30);
        }

        check (true, "fermata a metà, si chiude senza aspettare");
        cache.deleteRecursively();
    }

    folder.deleteRecursively();
}
