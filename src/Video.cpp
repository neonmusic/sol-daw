#include "Video.h"
#include "FileDialogs.h"
#include "ProjectFile.h"

namespace Video
{
    namespace
    {
        constexpr int proxyHeight = 360;      // i fotogrammi della copia leggera
        constexpr float sceneThreshold = 0.3f; // quanto deve cambiare l'immagine per essere un taglio
        constexpr auto infoName = "info.xml";

        juce::String number (double value) { return juce::String (value, 6).trimCharactersAtEnd ("0").trimCharactersAtEnd ("."); }
    }

    double Picture::endSeconds() const
    {
        if (pieces.empty())
            return startSeconds + info.durationSeconds;

        auto end = startSeconds;

        for (const auto& piece : pieces)
            end = std::max (end, piece.end());

        return end;
    }

    std::vector<Piece> Picture::effectivePieces() const
    {
        if (! pieces.empty())
            return pieces;

        return { Piece { 0.0, info.durationSeconds, startSeconds, 0.0, 0.0 } };
    }

    void Picture::tidy()
    {
        const auto minimum = info.fps > 0.0 ? 1.0 / info.fps : 0.04; // almeno un fotogramma

        for (auto& piece : pieces)
        {
            piece.in = juce::jlimit (0.0, std::max (0.0, info.durationSeconds - minimum), piece.in);
            piece.out = juce::jlimit (piece.in + minimum, std::max (piece.in + minimum, info.durationSeconds), piece.out);
            piece.at = std::max (0.0, piece.at);
            piece.speed = juce::jlimit (Piece::minimumSpeed, Piece::maximumSpeed, piece.speed);
            piece.fadeIn = juce::jlimit (0.0, piece.length(), piece.fadeIn);
            piece.fadeOut = juce::jlimit (0.0, piece.length() - piece.fadeIn, piece.fadeOut);
        }

        std::stable_sort (pieces.begin(), pieces.end(), [] (const Piece& a, const Piece& b) { return a.at < b.at; });

        if (! pieces.empty())
            startSeconds = pieces.front().at;

        // Un pezzo solo, intero e senza dissolvenze: è di nuovo il video com'era
        if (pieces.size() == 1 && pieces.front().in < 1.0e-6 && pieces.front().out > info.durationSeconds - 1.0e-6
            && pieces.front().fadeIn < 1.0e-6 && pieces.front().fadeOut < 1.0e-6
            && pieces.front().isNormalSpeed() && pieces.front().guideAudio)
            pieces.clear();
    }

    double Picture::effectiveFadeIn (const std::vector<Piece>& all, size_t index) const
    {
        const auto& piece = all[index];
        auto overlap = 0.0;

        for (size_t k = 0; k < index; ++k)
            overlap = std::max (overlap, std::min (all[k].end(), piece.end()) - piece.at);

        return juce::jlimit (0.0, piece.length(), std::max (piece.fadeIn, overlap));
    }

    int Picture::layersAt (double songSeconds, std::array<Layer, 3>& layers) const
    {
        if (isEmpty() || info.fps <= 0.0)
            return 0;

        const auto all = effectivePieces();
        const auto last = std::max (0, info.frameCount() - 1);
        auto count = 0;

        // Dal basso: i pezzi che cominciano dopo stanno sopra
        for (size_t i = 0; i < all.size(); ++i)
        {
            const auto& piece = all[i];
            const auto t = songSeconds - piece.at;

            if (t < 0.0 || t >= piece.length())
                continue;

            auto opacity = 1.0;
            const auto fadeIn = effectiveFadeIn (all, i);

            if (fadeIn > 0.0 && t < fadeIn)
                opacity *= t / fadeIn;

            if (piece.fadeOut > 0.0 && piece.length() - t < piece.fadeOut)
                opacity *= (piece.length() - t) / piece.fadeOut;

            const auto layer = Layer { juce::jlimit (0, last, (int) std::floor (piece.sourceAt (t) * info.fps + 1.0e-6)), (float) opacity };

            if (count < (int) layers.size())
                layers[(size_t) count++] = layer;
            else
            {
                std::move (layers.begin() + 1, layers.end(), layers.begin()); // i più in basso si perdono
                layers.back() = layer;
            }
        }

        return count;
    }

    int Picture::frameAt (double songSeconds) const
    {
        std::array<Layer, 3> layers;
        const auto count = layersAt (songSeconds, layers);
        return count > 0 ? layers[(size_t) count - 1].frame : -1;
    }

    //==============================================================================

    juce::File findProgram (const juce::String& name)
    {
        const auto windows = (juce::SystemStats::getOperatingSystemType() & juce::SystemStats::Windows) != 0;
        const auto fileName = windows ? name + ".exe" : name;
        const auto path = juce::SystemStats::getEnvironmentVariable ("PATH", {});

        for (const auto& folder : juce::StringArray::fromTokens (path, windows ? ";" : ":", ""))
        {
            if (folder.isEmpty() || ! juce::File::isAbsolutePath (folder))
                continue;

            const auto candidate = juce::File (folder).getChildFile (fileName);

            if (candidate.existsAsFile())
                return candidate;
        }

        return {};
    }

    bool isAvailable()
    {
        return findProgram ("ffmpeg").existsAsFile() && findProgram ("ffprobe").existsAsFile();
    }

    double parseRate (const juce::String& rate)
    {
        if (rate.contains ("/"))
        {
            const auto denominator = rate.fromFirstOccurrenceOf ("/", false, false).getDoubleValue();
            return denominator > 0.0 ? rate.upToFirstOccurrenceOf ("/", false, false).getDoubleValue() / denominator : 0.0;
        }

        return rate.getDoubleValue();
    }

    std::optional<Info> parseProbe (const juce::String& json)
    {
        const auto parsed = juce::JSON::parse (json);
        const auto* streams = parsed.getProperty ("streams", {}).getArray();

        if (streams == nullptr)
            return std::nullopt;

        Info info;
        auto foundVideo = false;

        for (const auto& stream : *streams)
        {
            const auto type = stream.getProperty ("codec_type", {}).toString();

            if (type == "audio")
                info.hasAudio = true;

            // Il primo video vero (non la copertina di un mp3: attached_pic)
            if (type != "video" || foundVideo || (int) stream.getProperty ("disposition", {}).getProperty ("attached_pic", 0) == 1)
                continue;

            foundVideo = true;
            info.width = (int) stream.getProperty ("width", 0);
            info.height = (int) stream.getProperty ("height", 0);
            info.codec = stream.getProperty ("codec_name", {}).toString();

            // La media vera prima (r_frame_rate a volte è il doppio, nei video interlacciati)
            info.fps = parseRate (stream.getProperty ("avg_frame_rate", {}).toString());

            if (info.fps <= 0.0 || info.fps > 300.0)
                info.fps = parseRate (stream.getProperty ("r_frame_rate", {}).toString());

            info.durationSeconds = stream.getProperty ("duration", {}).toString().getDoubleValue();
        }

        if (! foundVideo || info.width <= 0 || info.height <= 0 || info.fps <= 0.0)
            return std::nullopt;

        if (const auto total = parsed.getProperty ("format", {}).getProperty ("duration", {}).toString().getDoubleValue(); total > 0.0)
            if (info.durationSeconds <= 0.0)
                info.durationSeconds = total;

        if (info.durationSeconds <= 0.0)
            return std::nullopt;

        return info;
    }

    std::optional<Info> probe (const juce::File& file, juce::String* error)
    {
        const auto fail = [error] (const juce::String& why) -> std::optional<Info>
        {
            if (error != nullptr)
                *error = why;

            return std::nullopt;
        };

        const auto program = findProgram ("ffprobe");

        if (! program.existsAsFile())
            return fail ("FFmpeg is not installed");

        juce::ChildProcess process;

        if (! process.start (juce::StringArray { program.getFullPathName(), "-v", "error", "-print_format", "json", "-show_streams",
                                                 "-show_format", file.getFullPathName() },
                             juce::ChildProcess::wantStdOut))
            return fail ("ffprobe didn't start");

        const auto output = process.readAllProcessOutput();
        process.waitForProcessToFinish (20000);

        if (auto info = parseProbe (output))
            return info;

        return fail ("\"" + file.getFileName() + "\" isn't a video that FFmpeg can read");
    }

    std::vector<double> parseCuts (const juce::String& showinfoOutput)
    {
        std::vector<double> cuts;

        for (const auto& line : juce::StringArray::fromLines (showinfoOutput))
        {
            const auto at = line.indexOf ("pts_time:");

            if (at < 0)
                continue;

            const auto time = line.substring (at + 9).trimStart().upToFirstOccurrenceOf (" ", false, false).getDoubleValue();

            if (time > 0.0 && (cuts.empty() || time > cuts.back() + 0.05))
                cuts.push_back (time);
        }

        return cuts;
    }

    //==============================================================================

    juce::File cacheRoot()
    {
        return ProjectFile::defaultFolder().getChildFile ("Video cache");
    }

    juce::File cacheFolderFor (const juce::File& file)
    {
        // Lo stesso file (percorso, grandezza, data) ritrova la stessa cartella: la copia si fa una volta sola
        const auto key = file.getFullPathName() + "|" + juce::String (file.getSize()) + "|" + juce::String (file.getLastModificationTime().toMilliseconds());
        const auto name = juce::File::createLegalFileName (file.getFileNameWithoutExtension()).substring (0, 40);
        return cacheRoot().getChildFile (name + "-" + juce::String::toHexString (key.hashCode64()));
    }

    juce::File frameFile (const juce::File& cacheFolder, int frame)
    {
        return cacheFolder.getChildFile ("f" + juce::String (frame + 1).paddedLeft ('0', 6) + ".jpg");
    }

    bool isPrepared (const juce::File& cacheFolder)
    {
        const auto xml = juce::parseXML (cacheFolder.getChildFile (infoName));
        return xml != nullptr && xml->getBoolAttribute ("done");
    }

    std::vector<double> readCuts (const juce::File& cacheFolder)
    {
        std::vector<double> cuts;

        if (const auto xml = juce::parseXML (cacheFolder.getChildFile (infoName)))
            for (const auto& token : juce::StringArray::fromTokens (xml->getStringAttribute ("cuts"), " ", ""))
                if (token.isNotEmpty())
                    cuts.push_back (token.getDoubleValue());

        return cuts;
    }

    //==============================================================================

    Preparation::Preparation (const juce::File& videoToPrepare, const Info& infoOfVideo, std::function<void (bool, const juce::String&)> whenDone)
        : juce::Thread ("Sol DAW video"), video (videoToPrepare), info (infoOfVideo), folder (cacheFolderFor (videoToPrepare)),
          onDone (std::move (whenDone))
    {
        startThread (juce::Thread::Priority::low);
    }

    Preparation::~Preparation()
    {
        signalThreadShouldExit();

        {
            const juce::ScopedLock scoped (processLock);

            if (running != nullptr)
                running->kill();
        }

        stopThread (20000);
    }

    bool Preparation::runProgram (const juce::StringArray& arguments, juce::String* output, double totalSeconds, float from, float to)
    {
        juce::ChildProcess process;

        if (! process.start (arguments, juce::ChildProcess::wantStdOut | juce::ChildProcess::wantStdErr))
            return false;

        {
            const juce::ScopedLock scoped (processLock);
            running = &process;
        }

        const juce::ScopeGuard forget { [this]
        {
            const juce::ScopedLock scoped (processLock);
            running = nullptr;
        } };

        juce::String collected, pending;
        char buffer[4096];

        while (! threadShouldExit())
        {
            const auto read = process.readProcessOutput (buffer, (int) sizeof (buffer));

            if (read <= 0)
            {
                if (! process.isRunning())
                    break;

                juce::Thread::sleep (20);
                continue;
            }

            pending += juce::String::fromUTF8 (buffer, read);

            // -progress scrive "out_time_us=..." ogni mezzo secondo: la barra della corsia
            while (pending.containsChar ('\n'))
            {
                const auto line = pending.upToFirstOccurrenceOf ("\n", false, false);
                pending = pending.fromFirstOccurrenceOf ("\n", false, false);

                if (line.startsWith ("out_time_us=") && totalSeconds > 0.0)
                    progress.store (from + (to - from) * juce::jlimit (0.0f, 1.0f, (float) (line.substring (12).getLargeIntValue() / 1.0e6 / totalSeconds)));

                if (output != nullptr)
                    collected << line << "\n";
            }
        }

        if (threadShouldExit())
        {
            process.kill();
            return false;
        }

        if (output != nullptr)
            *output = collected + pending;

        return process.getExitCode() == 0;
    }

    void Preparation::run()
    {
        const auto finish = [this] (bool ok, const juce::String& error)
        {
            if (threadShouldExit())
                return;

            juce::MessageManager::callAsync ([done = onDone, ok, error] { if (done != nullptr) done (ok, error); });
        };

        const auto ffmpeg = findProgram ("ffmpeg");

        if (! ffmpeg.existsAsFile())
            return finish (false, "FFmpeg is not installed");

        // Da capo: via i fotogrammi di un tentativo interrotto
        if (folder.isDirectory())
            folder.deleteRecursively();

        if (! folder.createDirectory().wasOk())
            return finish (false, "I can't write to " + folder.getParentDirectory().getFullPathName());

        const auto rate = number (info.fps);

        // 1. I fotogrammi piccoli, uno per fotogramma del film, a ritmo costante
        const juce::StringArray frames { ffmpeg.getFullPathName(), "-nostdin", "-hide_banner", "-loglevel", "error", "-y", "-i", video.getFullPathName(),
                                         "-an", "-sn", "-dn", "-vf", "scale=-2:" + juce::String (proxyHeight), "-fps_mode", "cfr", "-r", rate,
                                         "-q:v", "5", "-progress", "pipe:1", folder.getChildFile ("f%06d.jpg").getFullPathName() };

        if (! runProgram (frames, nullptr, info.durationSeconds, 0.0f, 0.85f))
            return finish (false, threadShouldExit() ? juce::String() : "FFmpeg couldn't read the frames of \"" + video.getFileName() + "\"");

        // 2. I tagli di scena, cercati sui fotogrammi piccoli (molto più veloce che sul film)
        findingCuts.store (true);
        juce::String output;
        const juce::StringArray scenes { ffmpeg.getFullPathName(), "-nostdin", "-hide_banner", "-framerate", rate, "-i",
                                         folder.getChildFile ("f%06d.jpg").getFullPathName(),
                                         "-vf", "select='gt(scene," + juce::String (sceneThreshold, 2) + ")',showinfo", "-progress", "pipe:1",
                                         "-f", "null", "-" };
        runProgram (scenes, &output, info.durationSeconds, 0.85f, 1.0f);

        if (threadShouldExit())
            return;

        const auto cuts = parseCuts (output);
        juce::StringArray cutTexts;

        for (auto cut : cuts)
            cutTexts.add (juce::String (cut, 3));

        juce::XmlElement xml ("VideoCache");
        xml.setAttribute ("done", true);
        xml.setAttribute ("source", video.getFullPathName());
        xml.setAttribute ("fps", info.fps);
        xml.setAttribute ("cuts", cutTexts.joinIntoString (" "));
        xml.writeTo (folder.getChildFile (infoName));

        progress.store (1.0f);
        finish (true, {});
    }

    //==============================================================================

    Thumbnails::Thumbnails (int heightToUse, int capacityToUse)
        : juce::Thread ("Sol DAW frames"), height (heightToUse), capacity (std::max (4, capacityToUse))
    {
        startThread (juce::Thread::Priority::low);
    }

    Thumbnails::~Thumbnails()
    {
        *alive = false;
        signalThreadShouldExit();
        wake.signal();
        stopThread (5000);
    }

    void Thumbnails::setFolder (const juce::File& cacheFolder)
    {
        const juce::ScopedLock scoped (lock);
        folder = cacheFolder;
        images.clear();
        order.clear();
        wanted.clear();
    }

    void Thumbnails::setHeight (int newHeight)
    {
        const juce::ScopedLock scoped (lock);

        if (newHeight == height || newHeight < 8)
            return;

        height = newHeight;
        images.clear();
        order.clear();
        wanted.clear();
    }

    juce::Image Thumbnails::get (int frame)
    {
        const juce::ScopedLock scoped (lock);

        if (const auto found = images.find (frame); found != images.end())
            return found->second;

        if (std::find (wanted.begin(), wanted.end(), frame) == wanted.end())
        {
            wanted.push_back (frame);

            if (wanted.size() > 96) // la corsia è stata spostata: le richieste vecchie non servono più
                wanted.erase (wanted.begin());

            wake.signal();
        }

        return {};
    }

    void Thumbnails::run()
    {
        while (! threadShouldExit())
        {
            int frame = -1;
            juce::File source;

            {
                const juce::ScopedLock scoped (lock);

                if (! wanted.empty())
                {
                    frame = wanted.back();
                    wanted.pop_back();
                    source = frameFile (folder, frame);
                }
            }

            if (frame < 0)
            {
                wake.wait (500);
                continue;
            }

            auto image = juce::ImageFileFormat::loadFrom (source);

            if (! image.isValid())
                continue; // non c'è ancora (la copia si sta preparando): si chiederà di nuovo

            int wantedHeight;

            {
                const juce::ScopedLock scoped (lock);
                wantedHeight = height;
            }

            if (image.getHeight() > wantedHeight)
                image = image.rescaled (std::max (1, image.getWidth() * wantedHeight / image.getHeight()), wantedHeight, juce::Graphics::mediumResamplingQuality);

            {
                const juce::ScopedLock scoped (lock);

                if (source.getParentDirectory() != folder || wantedHeight != height)
                    continue; // nel frattempo è cambiato video, o l'altezza

                images[frame] = image;
                order.push_back (frame);

                while ((int) order.size() > capacity)
                {
                    images.erase (order.front());
                    order.erase (order.begin());
                }
            }

            juce::MessageManager::callAsync ([this, flag = alive]
            {
                if (*flag && onLoaded != nullptr)
                    onLoaded();
            });
        }
    }

    //==============================================================================

    void showMissingWindow (juce::Component* near, std::function<void()> onFound)
    {
        const auto os = juce::SystemStats::getOperatingSystemType();
        const auto onLinux = (os & juce::SystemStats::Linux) != 0;
        const auto onMac = (os & juce::SystemStats::MacOSX) != 0;
        const auto command = onLinux ? juce::String ("sudo apt install ffmpeg") : onMac ? juce::String ("brew install ffmpeg") : juce::String();

        auto message = juce::String ("Sol DAW uses FFmpeg, a free program, to read and write video. It isn't on this computer yet.\n\n");

        if (command.isNotEmpty())
            message << (onLinux ? "On Linux Mint / Ubuntu, in a terminal:\n\n" : "On a Mac with Homebrew, in a terminal:\n\n") << "    " << command
                    << "\n\nThen press Check again: there is no need to restart Sol DAW.";
        else
            message << "Download it from ffmpeg.org, then press Check again.";

        auto options = juce::MessageBoxOptions()
                           .withIconType (juce::MessageBoxIconType::NoIcon)
                           .withTitle ("FFmpeg is needed for video")
                           .withMessage (message)
                           .withAssociatedComponent (near);

        if (command.isNotEmpty())
            options = options.withButton ("Copy the command", 1);

        options = options.withButton ("Open ffmpeg.org", 2).withButton ("Check again", 3).withButton ("Close", 0);

        juce::AlertWindow::showAsync (options, [safeNear = juce::Component::SafePointer<juce::Component> (near), command, onFound] (int result)
        {
            if (result == 1)
                juce::SystemClipboard::copyTextToClipboard (command);
            else if (result == 2)
                juce::URL ("https://ffmpeg.org/download.html").launchInDefaultBrowser();

            if (result == 0)
                return;

            if (result == 3 && isAvailable())
            {
                if (onFound != nullptr)
                    onFound();

                return;
            }

            // Copiato, aperto il sito o non ancora installato: la finestrella resta lì per Check again
            showMissingWindow (safeNear.getComponent(), onFound);
        });
    }

    //==============================================================================

    juce::String exportExtension (const juce::File& video, bool uncompressedAudio, bool edited)
    {
        const auto extension = video.getFileExtension().toLowerCase();

        if (edited)
            return uncompressedAudio ? ".mov" : ".mp4"; // le immagini sono nuove (H.264): il contenitore di tutti

        if (uncompressedAudio)
            return extension == ".mkv" ? ".mkv" : ".mov";

        for (auto kept : { ".mp4", ".mov", ".m4v", ".mkv", ".webm" })
            if (extension == kept)
                return extension;

        return ".mkv"; // il contenitore che accetta quasi tutto
    }

    juce::StringArray muxArguments (const juce::File& ffmpeg, const juce::File& video, const juce::File& mix, const juce::File& output,
                                    bool uncompressedAudio, double seconds, double mixOffset)
    {
        juce::StringArray arguments { ffmpeg.getFullPathName(), "-nostdin", "-hide_banner", "-loglevel", "error", "-y",
                                      "-i", video.getFullPathName(), "-ss", juce::String (std::max (0.0, mixOffset), 6), "-i", mix.getFullPathName(),
                                      "-map", "0:v:0", "-map", "1:a:0", "-c:v", "copy" };

        const auto extension = output.getFileExtension().toLowerCase();

        if (uncompressedAudio)
            arguments.addArray ({ "-c:a", "pcm_s24le" });
        else if (extension == ".webm")
            arguments.addArray ({ "-c:a", "libopus", "-b:a", "256k" });
        else
            arguments.addArray ({ "-c:a", "aac", "-b:a", "320k" });

        if (extension == ".mp4" || extension == ".mov" || extension == ".m4v")
            arguments.addArray ({ "-movflags", "+faststart" }); // si comincia a vedere prima che sia tutto scaricato

        arguments.addArray ({ "-t", juce::String (seconds, 3), "-progress", "pipe:1", output.getFullPathName() });
        return arguments;
    }

    bool hasEncoder (const juce::String& name)
    {
        static std::map<juce::String, bool> known;
        static juce::CriticalSection lock;
        const juce::ScopedLock scoped (lock);

        if (const auto found = known.find (name); found != known.end())
            return found->second;

        juce::ChildProcess process;
        auto has = false;

        if (const auto ffmpeg = findProgram ("ffmpeg"); ffmpeg.existsAsFile()
            && process.start (juce::StringArray { ffmpeg.getFullPathName(), "-hide_banner", "-encoders" }, juce::ChildProcess::wantStdOut))
        {
            for (const auto& line : juce::StringArray::fromLines (process.readAllProcessOutput()))
                has = has || juce::StringArray::fromTokens (line, " ", "").contains (name);
        }

        known[name] = has;
        return has;
    }

    juce::StringArray editArguments (const juce::File& ffmpeg, const Picture& picture, const juce::File& mix, const juce::File& output,
                                     bool uncompressedAudio, bool withX264, bool smoothSlowMotion)
    {
        const auto pieces = picture.effectivePieces();
        const auto start = picture.startSeconds;
        const auto total = picture.endSeconds() - start;
        const auto number = [] (double value) { return juce::String (value, 6); };
        const auto fps = number (picture.info.fps);

        // Il nero sotto tutto, lungo quanto il montaggio; poi ogni pezzo (tagliato, con le sue dissolvenze in
        // trasparenza) messo sopra al suo punto. Un pezzo che comincia sopra quello prima entra in dissolvenza: è la
        // dissolvenza incrociata
        juce::String graph;
        const auto count = (int) pieces.size();

        if (count > 1)
        {
            graph << "[0:v]split=" << count;

            for (int i = 0; i < count; ++i)
                graph << "[s" << i << "]";

            graph << ";";
        }

        graph << "color=c=black:s=" << picture.info.width << "x" << picture.info.height << ":r=" << fps << ":d=" << number (total)
              << ",format=yuva420p[base];";

        for (int i = 0; i < count; ++i)
        {
            const auto& piece = pieces[(size_t) i];
            const auto fadeIn = picture.effectiveFadeIn (pieces, (size_t) i);

            graph << (count > 1 ? "[s" + juce::String (i) + "]" : juce::String ("[0:v]"))
                  << "trim=start=" << number (piece.in) << ":end=" << number (piece.out);

            // La velocità: i tempi del pezzo divisi per la velocità; rallentato e "smooth", i fotogrammi in mezzo inventati
            if (piece.isNormalSpeed())
                graph << ",setpts=PTS-STARTPTS,fps=" << fps;
            else if (smoothSlowMotion && piece.speed < 1.0)
                graph << ",setpts=(PTS-STARTPTS)/" << number (piece.speed) << ",minterpolate=fps=" << fps << ":mi_mode=mci:mc_mode=aobmc:vsbmc=1";
            else
                graph << ",setpts=(PTS-STARTPTS)/" << number (piece.speed) << ",fps=" << fps;

            graph << ",format=yuva420p";

            if (fadeIn > 0.0)
                graph << ",fade=t=in:st=0:d=" << number (fadeIn) << ":alpha=1";

            if (piece.fadeOut > 0.0)
                graph << ",fade=t=out:st=" << number (piece.length() - piece.fadeOut) << ":d=" << number (piece.fadeOut) << ":alpha=1";

            graph << ",setpts=PTS+" << number (piece.at - start) << "/TB[p" << i << "];";
        }

        auto below = juce::String ("[base]");

        for (int i = 0; i < count; ++i)
        {
            graph << below << "[p" << i << "]overlay=eof_action=pass:format=auto[o" << i << "];";
            below = "[o" + juce::String (i) + "]";
        }

        graph << below << "format=yuv420p[v]";

        juce::StringArray arguments { ffmpeg.getFullPathName(), "-nostdin", "-hide_banner", "-loglevel", "error", "-y",
                                      "-i", picture.file.getFullPathName(), "-ss", number (std::max (0.0, start)), "-i", mix.getFullPathName(),
                                      "-filter_complex", graph, "-map", "[v]", "-map", "1:a:0" };

        if (withX264)
            arguments.addArray ({ "-c:v", "libx264", "-preset", "medium", "-crf", "17", "-pix_fmt", "yuv420p" });
        else
            arguments.addArray ({ "-c:v", "mpeg4", "-q:v", "2" });

        arguments.addArray (uncompressedAudio ? juce::StringArray { "-c:a", "pcm_s24le" } : juce::StringArray { "-c:a", "aac", "-b:a", "320k" });

        if (! uncompressedAudio)
            arguments.addArray ({ "-movflags", "+faststart" });

        arguments.addArray ({ "-t", juce::String (total, 3), "-progress", "pipe:1", output.getFullPathName() });
        return arguments;
    }

    bool runFFmpeg (const juce::StringArray& arguments, double totalSeconds, const std::function<void (float)>& onProgress,
                    const std::function<bool()>& shouldStop, juce::String* errors)
    {
        juce::ChildProcess process;

        if (! process.start (arguments, juce::ChildProcess::wantStdOut | juce::ChildProcess::wantStdErr))
        {
            if (errors != nullptr)
                *errors = "FFmpeg didn't start";

            return false;
        }

        juce::String pending, others;
        char buffer[4096];

        for (;;)
        {
            if (shouldStop != nullptr && shouldStop())
            {
                process.kill();
                return false;
            }

            const auto read = process.readProcessOutput (buffer, (int) sizeof (buffer));

            if (read <= 0)
            {
                if (! process.isRunning())
                    break;

                juce::Thread::sleep (20);
                continue;
            }

            pending += juce::String::fromUTF8 (buffer, read);

            while (pending.containsChar ('\n'))
            {
                const auto line = pending.upToFirstOccurrenceOf ("\n", false, false);
                pending = pending.fromFirstOccurrenceOf ("\n", false, false);

                if (line.startsWith ("out_time_us=") && totalSeconds > 0.0 && onProgress != nullptr)
                    onProgress (juce::jlimit (0.0f, 1.0f, (float) (line.substring (12).getLargeIntValue() / 1.0e6 / totalSeconds)));
                else if (! line.containsChar ('=') && line.trim().isNotEmpty())
                    others << line.trim() << "\n"; // le righe di -progress hanno tutte un "="; le altre sono gli errori
            }
        }

        if (errors != nullptr)
            *errors = others.trim();

        return process.getExitCode() == 0;
    }

    juce::File guideAudioFile (const juce::File& video)
    {
        return cacheFolderFor (video).getChildFile ("audio.wav");
    }

    bool extractAudio (const juce::File& video, const juce::File& wav, juce::String* error)
    {
        const auto fail = [error] (const juce::String& why)
        {
            if (error != nullptr)
                *error = why;

            return false;
        };

        const auto ffmpeg = findProgram ("ffmpeg");

        if (! ffmpeg.existsAsFile())
            return fail ("FFmpeg is not installed");

        if (! wav.getParentDirectory().createDirectory().wasOk())
            return fail ("I can't write to " + wav.getParentDirectory().getFullPathName());

        // In un file a parte, poi al suo posto: un'estrazione interrotta non lascia un WAV a metà
        const auto partial = wav.getSiblingFile ("audio-part.wav");
        juce::ChildProcess process;

        if (! process.start (juce::StringArray { ffmpeg.getFullPathName(), "-nostdin", "-hide_banner", "-loglevel", "error", "-y", "-i",
                                                 video.getFullPathName(), "-vn", "-sn", "-dn", "-ac", "2", "-ar", "48000", "-c:a", "pcm_s16le",
                                                 partial.getFullPathName() },
                             juce::ChildProcess::wantStdErr))
            return fail ("FFmpeg didn't start");

        const auto messages = process.readAllProcessOutput();
        process.waitForProcessToFinish (600000);

        if (process.getExitCode() != 0 || partial.getSize() < 100)
        {
            partial.deleteFile();
            return fail ("FFmpeg couldn't read the audio of \"" + video.getFileName() + "\"" + (messages.isNotEmpty() ? ": " + messages.trim() : juce::String()));
        }

        return partial.moveFileTo (wav) || fail ("I can't write " + wav.getFullPathName());
    }

    std::unique_ptr<juce::XmlElement> toXml (const Picture& picture, const juce::File& folder)
    {
        auto xml = std::make_unique<juce::XmlElement> ("Picture");

        if (picture.timecodeRuler)
            xml->setAttribute ("timecodeRuler", true);

        if (picture.isEmpty())
            return xml;

        xml->setAttribute ("file", folder != juce::File() && picture.file.isAChildOf (folder)
                                       ? picture.file.getRelativePathFrom (folder).replaceCharacter ('\\', '/')
                                       : picture.file.getFullPathName());
        xml->setAttribute ("start", picture.startSeconds);
        xml->setAttribute ("visible", picture.visible);
        xml->setAttribute ("width", picture.info.width);
        xml->setAttribute ("height", picture.info.height);
        xml->setAttribute ("fps", picture.info.fps);
        xml->setAttribute ("duration", picture.info.durationSeconds);
        xml->setAttribute ("audio", picture.info.hasAudio);
        xml->setAttribute ("codec", picture.info.codec);

        juce::StringArray cuts;

        for (auto cut : picture.cuts)
            cuts.add (juce::String (cut, 3));

        xml->setAttribute ("cuts", cuts.joinIntoString (" "));

        if (picture.laneHeight != Picture().laneHeight)
            xml->setAttribute ("laneHeight", picture.laneHeight);

        // Il montaggio
        for (const auto& piece : picture.pieces)
        {
            auto* element = xml->createNewChildElement ("Piece");
            element->setAttribute ("in", piece.in);
            element->setAttribute ("out", piece.out);
            element->setAttribute ("at", piece.at);

            if (piece.fadeIn > 0.0)
                element->setAttribute ("fadeIn", piece.fadeIn);

            if (piece.fadeOut > 0.0)
                element->setAttribute ("fadeOut", piece.fadeOut);

            if (! piece.isNormalSpeed())
                element->setAttribute ("speed", piece.speed);

            if (! piece.guideAudio)
                element->setAttribute ("guideAudio", false);
        }

        return xml;
    }

    Picture fromXml (const juce::XmlElement& xml, const juce::File& folder)
    {
        Picture picture;
        picture.timecodeRuler = xml.getBoolAttribute ("timecodeRuler", false);
        const auto path = xml.getStringAttribute ("file");

        if (path.isEmpty())
            return picture;

        if (juce::File::isAbsolutePath (path))
            picture.file = juce::File (path);
        else if (folder != juce::File())
            picture.file = folder.getChildFile (path);
        else
            return picture;

        picture.startSeconds = xml.getDoubleAttribute ("start", 0.0);
        picture.laneHeight = juce::jlimit (48, 320, xml.getIntAttribute ("laneHeight", Picture().laneHeight));
        picture.visible = xml.getBoolAttribute ("visible", true);
        picture.info.width = xml.getIntAttribute ("width");
        picture.info.height = xml.getIntAttribute ("height");
        picture.info.fps = xml.getDoubleAttribute ("fps");
        picture.info.durationSeconds = xml.getDoubleAttribute ("duration");
        picture.info.hasAudio = xml.getBoolAttribute ("audio");
        picture.info.codec = xml.getStringAttribute ("codec");

        for (const auto& token : juce::StringArray::fromTokens (xml.getStringAttribute ("cuts"), " ", ""))
            if (token.isNotEmpty())
                picture.cuts.push_back (token.getDoubleValue());

        for (auto* element : xml.getChildWithTagNameIterator ("Piece"))
            picture.pieces.push_back ({ element->getDoubleAttribute ("in"), element->getDoubleAttribute ("out"), element->getDoubleAttribute ("at"),
                                        element->getDoubleAttribute ("fadeIn"), element->getDoubleAttribute ("fadeOut"),
                                        juce::jlimit (Piece::minimumSpeed, Piece::maximumSpeed, element->getDoubleAttribute ("speed", 1.0)),
                                        element->getBoolAttribute ("guideAudio", true) });

        picture.tidy();
        return picture;
    }

    juce::String timecode (double seconds, double fps)
    {
        const auto perSecond = std::max (1, juce::roundToInt (fps));
        auto frames = (juce::int64) std::floor (std::max (0.0, seconds) * fps + 1.0e-6);
        const auto f = (int) (frames % perSecond);
        auto whole = frames / perSecond;
        const auto s = (int) (whole % 60);
        whole /= 60;
        const auto m = (int) (whole % 60);
        const auto h = (int) (whole / 60);
        const auto two = [] (int value) { return juce::String (value).paddedLeft ('0', 2); };
        return two (h) + ":" + two (m) + ":" + two (s) + ":" + two (f);
    }
}
