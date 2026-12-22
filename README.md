# Sol DAW

A complete music studio for Linux. Free and open source, made by **Neon**.

- **Tracks and piano roll**: MIDI and audio tracks, groups, a song structure lane, tempo changes, 15 genre templates
- **Tracker** with an FX column for wild drum programming (retrigger, slides, cuts, reverse, rolls...)
- **Sol Sequencer**: a step sequencer on every track, with Generate (28 drum styles, 23 line styles)
- **Instruments**: Sol Synth (170 factory sounds), Sol Drum (7 drum machines, 79 sounds made in code), Sol Pad, Sol Sampler
- **23 effects**, all automatable, and a mixer with sends, returns, groups, sidechain and automation
- **VST3 and LV2 plugins**: synths as track instruments, effects on their own page, crash-safe scanning
- **Compose to video**: a video lane, a monitor, light editing, export with the picture (uses FFmpeg if installed)
- **An optional AI assistant** that reads your song: Claude, any OpenAI-format service, or a local model with Ollama
- **A manual** inside the program (F1)

Website: https://neonmusic.github.io/sol-daw/ · Downloads: the [Releases page](https://github.com/neonmusic/sol-daw/releases) of this repository.

## Install

Download `sol-daw_<version>_amd64.deb` from the Releases page, then:

```bash
sudo apt install ./sol-daw_0.0.1_amd64.deb
```

Tested on Ubuntu 24.04 and Linux Mint 22 (64-bit). Optional: `ffmpeg` for the video lane, `lame` for MP3 export.

**Windows**: a copy is available on request. It is not digitally signed, so Windows SmartScreen shows a warning the
first time (choose *More info → Run anyway*). **macOS**: not yet.

## Build from source

Sol DAW is written in C++ with [JUCE](https://juce.com) 9.0.6 and CMake.

```bash
# The tools and libraries (Ubuntu 24.04 / Linux Mint 22)
sudo apt install build-essential cmake git pkg-config libasound2-dev libjack-jackd2-dev libcurl4-openssl-dev \
    libfreetype-dev libfontconfig1-dev libx11-dev libxcomposite-dev libxcursor-dev libxext-dev libxinerama-dev \
    libxrandr-dev libxrender-dev libglu1-mesa-dev mesa-common-dev

# JUCE goes in third_party/JUCE
git clone --depth 1 --branch 9.0.6 https://github.com/juce-framework/JUCE.git third_party/JUCE

# Build the program and the tests
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j$(nproc)
./build/SolDawTests_artefacts/Release/SolDawTests
./build/SolDaw_artefacts/Release/Sol\ DAW
```

The Debian package is made with `packaging/linux/make-deb.sh public` (see the comments at the top of the script).

## Contributing

Found a bug? Open an issue, or fix it and send a pull request. The code comments are in Italian (the project grew
that way); the program, the manual and the messages are in English.

## Licence

Sol DAW is free software: you can redistribute it and/or modify it under the terms of the
[GNU Affero General Public License v3](LICENSE). It uses JUCE under the AGPLv3.

VST is a trademark of Steinberg Media Technologies GmbH.
