cmake_minimum_required(VERSION 3.22)

project(SOL_DAW VERSION 0.0.2)

add_subdirectory(third_party/JUCE)

# Il manuale: i capitoli in manual/en diventano parte dell'app (un capitolo nuovo entra da solo alla compilazione)
# Anche il carattere di Sol (sol/*.txt) sta dentro l'app, insieme al manuale che Sol legge
file(GLOB SOL_MANUAL_FILES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/manual/en/*.txt ${CMAKE_CURRENT_SOURCE_DIR}/sol/*.txt)
juce_add_binary_data(SolManual
    HEADER_NAME ManualData.h
    NAMESPACE ManualData
    SOURCES ${SOL_MANUAL_FILES})

# Il suono dell'introduzione (l'alba "First Light" fatta con Sol Synth): nostro, va anche nell'installer
juce_add_binary_data(SolIntro
    HEADER_NAME IntroData.h
    NAMESPACE IntroData
    SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/assets/intro/sunrise.wav)

juce_add_gui_app(SolDaw
    PRODUCT_NAME "Sol DAW"
    ICON_BIG ${CMAKE_CURRENT_SOURCE_DIR}/assets/icon/sol-daw-512.png
    ICON_SMALL ${CMAKE_CURRENT_SOURCE_DIR}/assets/icon/sol-daw-32.png
    NEEDS_WEB_BROWSER FALSE
    NEEDS_CURL TRUE) # internet sicuro (HTTPS) per Sol: libcurl è già sul PC

target_sources(SolDaw
    PRIVATE
        src/Main.cpp
        src/Analysis.cpp
        src/AudioToMidi.cpp
        src/AudioClips.cpp
        src/FileDialogs.cpp
        src/OfflineRender.cpp
        src/RenderPanel.cpp
        src/VideoExport.cpp
        src/AppSettings.cpp
        src/ArrangementView.cpp
        src/StructureLane.cpp
        src/TempoLane.cpp
        src/PictureLane.cpp
        src/VideoMonitor.cpp
        src/AudioSample.cpp
        src/AudioTake.cpp
        src/TimeStretch.cpp
        src/Automation.cpp
        src/ControllerPages.cpp
        src/effects/SolEffect.cpp
        src/effects/EffectChain.cpp
        src/effects/Effects.cpp
        src/effects/FxLook.cpp
        src/effects/UtilityProcessor.cpp
        src/effects/CompressorEditor.cpp
        src/effects/CompressorProcessor.cpp
        src/effects/UtilityEditor.cpp
        src/effects/EqFilters.cpp
        src/effects/EqLook.cpp
        src/effects/EqProcessor.cpp
        src/effects/EqEditor.cpp
        src/effects/ChannelEqProcessor.cpp
        src/effects/ChannelEqEditor.cpp
        src/effects/ReverbProcessor.cpp
        src/effects/ReverbEditor.cpp
        src/effects/DelayProcessor.cpp
        src/effects/DelayEditor.cpp
        src/effects/LimiterProcessor.cpp
        src/effects/LimiterEditor.cpp
        src/effects/SaturationProcessor.cpp
        src/effects/SaturationEditor.cpp
        src/effects/AutoFilterProcessor.cpp
        src/effects/AutoFilterEditor.cpp
        src/effects/ChorusProcessor.cpp
        src/effects/ChorusEditor.cpp
        src/effects/SweepEffect.cpp
        src/effects/SweepEditor.cpp
        src/effects/PhaserProcessor.cpp
        src/effects/FlangerProcessor.cpp
        src/effects/MotionEffect.cpp
        src/effects/MotionEditor.cpp
        src/effects/AutopanProcessor.cpp
        src/effects/TremoloProcessor.cpp
        src/effects/GateProcessor.cpp
        src/effects/GateEditor.cpp
        src/effects/DrumBusProcessor.cpp
        src/effects/DrumBusEditor.cpp
        src/effects/LofiProcessor.cpp
        src/effects/LofiEditor.cpp
        src/effects/DrillProcessor.cpp
        src/effects/DrillEditor.cpp
        src/effects/PitchShifter.cpp
        src/effects/EffectPresets.cpp
        src/effects/PitchProcessor.cpp
        src/effects/PitchEditor.cpp
        src/effects/VocoderSynth.cpp
        src/effects/VocoderProcessor.cpp
        src/effects/VocoderEditor.cpp
        src/effects/ResonatorProcessor.cpp
        src/effects/MorphProcessor.cpp
        src/effects/MorphEditor.cpp
        src/effects/ResonatorEditor.cpp
        src/effects/AmpProcessor.cpp
        src/effects/AmpEditor.cpp
        src/AudioEngine.cpp
        src/ClipEditing.cpp
        src/DetailPanel.cpp
        src/Divider.cpp
        src/EditHistory.cpp
        src/LibraryFiles.cpp
        src/LibraryPanel.cpp
        src/Loudness.cpp
        src/HelpWindows.cpp
        src/MainComponent.cpp
        src/IntroSound.cpp
        src/IntroOverlay.cpp
        src/Manual.cpp
        src/ManualWindow.cpp
        src/Metronome.cpp
        src/MidiImport.cpp
        src/MidiExport.cpp
        src/MidiSequencer.cpp
        src/MidiTrack.cpp
        src/MixerChannel.cpp
        src/MixerView.cpp
        src/TunerWindow.cpp
        src/AudioClipEditor.cpp
        src/EffectsView.cpp
        src/NoteEditing.cpp
        src/NoteRecorder.cpp
        src/Onsets.cpp
        src/OpenClip.cpp
        src/PianoKeyboard.cpp
        src/PianoRoll.cpp
        src/PreviewBox.cpp
        src/ProjectFile.cpp
        src/SongStructure.cpp
        src/SongTemplates.cpp
        src/TempoMap.cpp
        src/CutLanding.cpp
        src/InstalledLibrary.cpp
        src/PluginLibrary.cpp
        src/PluginHost.cpp
        src/PluginWindow.cpp
        src/PluginsView.cpp
        src/AetherLink.cpp
        src/Video.cpp
        src/SequencerView.cpp
        src/StepSequencer.cpp
        src/RecentProjects.cpp
        src/ReferencePlayer.cpp
        src/ReferenceView.cpp
        src/ProjectManager.cpp
        src/SamplePreview.cpp
        src/SettingsWindow.cpp
        src/SolBridge.cpp
        src/SolChat.cpp
        src/SolClient.cpp
        src/SolLookAndFeel.cpp
        src/SolWindow.cpp
        src/SynthPresets.cpp
        src/SynthWindow.cpp
        src/TimelineRuler.cpp
        src/TimelineView.cpp
        src/TrackerGrid.cpp
        src/TrackerFx.cpp
        src/NoteChannel.cpp
        src/TrackerView.cpp
        src/VelocityLane.cpp
        src/drum/DrumVoice.cpp
        src/drum/DrumSounds.cpp
        src/drum/DrumEngine.cpp
        src/drum/DrumWavetables.cpp
        src/drum/DrumSpace.cpp
        src/drum/DrumRender.cpp
        src/drum/DrumDesign.cpp
        src/drum/SolDrumEditor.cpp
        src/drum/SolDrumProcessor.cpp
        src/WaveformDrawing.cpp
        src/sampler/SolSamplerEditor.cpp
        src/sampler/SolSamplerProcessor.cpp
        src/sampler/SolSamplerVoice.cpp
        src/sampler/Slices.cpp
        src/synth/SolSynthEditor.cpp
        src/synth/SolSynthProcessor.cpp
        src/synth/SolSynthVoice.cpp
        src/synth/SynthEngine.cpp
        src/synth/SynthFx.cpp
        src/synth/SynthArp.cpp
        src/synth/SynthRender.cpp
        src/synth/SynthLibrary.cpp
        src/synth/SynthDesign.cpp
        src/pad/PadWavetables.cpp
        src/pad/PadDesign.cpp
        src/pad/PadFx.cpp
        src/pad/SolPadVoice.cpp
        src/pad/SolPadProcessor.cpp
        src/pad/PadLook.cpp
        src/pad/PadEditView.cpp
        src/pad/SolPadEditor.cpp)

target_compile_definitions(SolDaw
    PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=1
        JUCE_USE_LAME_AUDIO_FORMAT=1
        JUCE_PLUGINHOST_VST3=1 # i plugin degli altri: VST3 e LV2 (Linux), il kit VST3 dentro JUCE è MIT
        JUCE_PLUGINHOST_LV2=1
        JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:SolDaw,JUCE_PRODUCT_NAME>"
        JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:SolDaw,JUCE_VERSION>")

target_link_libraries(SolDaw
    PRIVATE
        SolManual
        SolIntro
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# Test senza finestra: tempo, file di progetto, modifica delle note, clip, motore audio, registrazione, linea del tempo, tracker, libreria, preset, file MIDI, mixer, campioni, Sol Sampler, fette, colonne del tracker, Sol Drum, menu, impostazioni, manuale, riferimento, misure, ponte verso Sol, conversazione con Sol, converti in MIDI
juce_add_console_app(SolDawTests
    PRODUCT_NAME "SolDawTests")

target_sources(SolDawTests
    PRIVATE
        tests/TestMain.cpp
        tests/SequencerTests.cpp
        tests/ProjectFileTests.cpp
        tests/NoteEditingTests.cpp
        tests/ClipTests.cpp
        tests/AudioEngineTests.cpp
        tests/RecordingTests.cpp
        tests/TimelineViewTests.cpp
        tests/TrackerTests.cpp
        tests/LibraryTests.cpp
        tests/PresetMidiTests.cpp
        tests/MixerTests.cpp
        tests/SampleTests.cpp
        tests/SamplerTests.cpp
        tests/SlicesTests.cpp
        tests/TrackerColumnTests.cpp
        tests/DrumTests.cpp
        tests/MenuTests.cpp
        tests/SettingsTests.cpp
        tests/IntroTests.cpp
        tests/TrackerFxTests.cpp
        tests/CutLandingTests.cpp
        tests/InstalledLibraryTests.cpp
        tests/PluginLibraryTests.cpp
        src/IntroSound.cpp
        tests/ManualTests.cpp
        tests/ReferenceTests.cpp
        tests/AnalysisTests.cpp
        tests/SolBridgeTests.cpp
        tests/SolChatTests.cpp
        tests/AudioToMidiTests.cpp
        tests/AudioTrackTests.cpp
        tests/AudioRecordTests.cpp
        tests/TimeStretchTests.cpp
        tests/GroupTests.cpp
        tests/AutomationTests.cpp
        tests/EffectsTests.cpp
        tests/CompressorTests.cpp
        tests/EqTests.cpp
        tests/ReverbTests.cpp
        tests/DelayTests.cpp
        tests/LimiterTests.cpp
        tests/SaturationTests.cpp
        tests/AutoFilterTests.cpp
        tests/ChorusTests.cpp
        tests/PhaserFlangerTests.cpp
        tests/AutopanTremoloTests.cpp
        tests/GateTests.cpp
        tests/DrumBusTests.cpp
        tests/LofiTests.cpp
        tests/DrillTests.cpp
        tests/SongTemplatesTests.cpp
        tests/PitchTests.cpp
        tests/VocoderTests.cpp
        tests/ResonatorTests.cpp
        tests/AmpTests.cpp
        tests/SongStructureTests.cpp
        tests/StepSequencerTests.cpp
        tests/VideoTests.cpp
        tests/TempoTests.cpp
        tests/SynthTests.cpp
        tests/PadTests.cpp
        tests/MorphTests.cpp
        tests/LatencyTests.cpp
        tests/OfflineRenderTests.cpp
        tests/AetherLinkTests.cpp
        src/Analysis.cpp
        src/AudioToMidi.cpp
        src/AudioClips.cpp
        src/FileDialogs.cpp
        src/OfflineRender.cpp
        src/VideoExport.cpp
        src/AppSettings.cpp
        src/AudioEngine.cpp
        src/AudioSample.cpp
        src/AudioTake.cpp
        src/TimeStretch.cpp
        src/Automation.cpp
        src/ControllerPages.cpp
        src/effects/SolEffect.cpp
        src/effects/EffectChain.cpp
        src/effects/Effects.cpp
        src/effects/FxLook.cpp
        src/effects/UtilityProcessor.cpp
        src/effects/CompressorEditor.cpp
        src/effects/CompressorProcessor.cpp
        src/effects/UtilityEditor.cpp
        src/effects/EqFilters.cpp
        src/effects/EqLook.cpp
        src/effects/EqProcessor.cpp
        src/effects/EqEditor.cpp
        src/effects/ChannelEqProcessor.cpp
        src/effects/ChannelEqEditor.cpp
        src/effects/ReverbProcessor.cpp
        src/effects/ReverbEditor.cpp
        src/effects/DelayProcessor.cpp
        src/effects/DelayEditor.cpp
        src/effects/LimiterProcessor.cpp
        src/effects/LimiterEditor.cpp
        src/effects/SaturationProcessor.cpp
        src/effects/SaturationEditor.cpp
        src/effects/AutoFilterProcessor.cpp
        src/effects/AutoFilterEditor.cpp
        src/effects/ChorusProcessor.cpp
        src/effects/ChorusEditor.cpp
        src/effects/SweepEffect.cpp
        src/effects/SweepEditor.cpp
        src/effects/PhaserProcessor.cpp
        src/effects/FlangerProcessor.cpp
        src/effects/MotionEffect.cpp
        src/effects/MotionEditor.cpp
        src/effects/AutopanProcessor.cpp
        src/effects/TremoloProcessor.cpp
        src/effects/GateProcessor.cpp
        src/effects/GateEditor.cpp
        src/effects/DrumBusProcessor.cpp
        src/effects/DrumBusEditor.cpp
        src/effects/LofiProcessor.cpp
        src/effects/LofiEditor.cpp
        src/effects/DrillProcessor.cpp
        src/effects/DrillEditor.cpp
        src/effects/PitchShifter.cpp
        src/effects/EffectPresets.cpp
        src/effects/PitchProcessor.cpp
        src/effects/PitchEditor.cpp
        src/effects/VocoderSynth.cpp
        src/effects/VocoderProcessor.cpp
        src/effects/VocoderEditor.cpp
        src/effects/ResonatorProcessor.cpp
        src/effects/MorphProcessor.cpp
        src/effects/MorphEditor.cpp
        src/effects/ResonatorEditor.cpp
        src/effects/AmpProcessor.cpp
        src/effects/AmpEditor.cpp
        src/ClipEditing.cpp
        src/EditHistory.cpp
        src/LibraryFiles.cpp
        src/LibraryPanel.cpp
        src/Loudness.cpp
        src/Manual.cpp
        src/Metronome.cpp
        src/MidiImport.cpp
        src/MidiExport.cpp
        src/MidiSequencer.cpp
        src/MidiTrack.cpp
        src/MixerChannel.cpp
        src/NoteEditing.cpp
        src/NoteRecorder.cpp
        src/Onsets.cpp
        src/OpenClip.cpp
        src/PreviewBox.cpp
        src/ProjectFile.cpp
        src/SongStructure.cpp
        src/SongTemplates.cpp
        src/TempoMap.cpp
        src/CutLanding.cpp
        src/InstalledLibrary.cpp
        src/PluginLibrary.cpp
        src/PluginHost.cpp
        src/PluginWindow.cpp
        src/AetherLink.cpp
        src/Video.cpp
        src/PictureLane.cpp
        src/VideoMonitor.cpp
        src/TimelineRuler.cpp
        src/SequencerView.cpp
        src/StepSequencer.cpp
        src/RecentProjects.cpp
        src/ReferencePlayer.cpp
        src/SamplePreview.cpp
        src/SolBridge.cpp
        src/SolChat.cpp
        src/SolClient.cpp
        src/SynthPresets.cpp
        src/TimelineView.cpp
        src/TrackerGrid.cpp
        src/TrackerFx.cpp
        src/NoteChannel.cpp
        src/drum/DrumVoice.cpp
        src/drum/DrumSounds.cpp
        src/drum/DrumEngine.cpp
        src/drum/DrumWavetables.cpp
        src/drum/DrumSpace.cpp
        src/drum/DrumRender.cpp
        src/drum/DrumDesign.cpp
        src/drum/SolDrumEditor.cpp
        src/drum/SolDrumProcessor.cpp
        src/WaveformDrawing.cpp
        src/sampler/SolSamplerEditor.cpp
        src/sampler/SolSamplerProcessor.cpp
        src/sampler/SolSamplerVoice.cpp
        src/sampler/Slices.cpp
        src/synth/SolSynthEditor.cpp
        src/synth/SolSynthProcessor.cpp
        src/synth/SolSynthVoice.cpp
        src/synth/SynthEngine.cpp
        src/synth/SynthFx.cpp
        src/synth/SynthArp.cpp
        src/synth/SynthRender.cpp
        src/synth/SynthLibrary.cpp
        src/synth/SynthDesign.cpp
        src/pad/PadWavetables.cpp
        src/pad/PadDesign.cpp
        src/pad/PadFx.cpp
        src/pad/SolPadVoice.cpp
        src/pad/SolPadProcessor.cpp
        src/pad/PadLook.cpp
        src/pad/PadEditView.cpp
        src/pad/SolPadEditor.cpp)

target_compile_definitions(SolDawTests
    PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_USE_LAME_AUDIO_FORMAT=1
        JUCE_PLUGINHOST_VST3=1
        JUCE_PLUGINHOST_LV2=1)

target_link_libraries(SolDawTests
    PRIVATE
        SolManual
        SolIntro
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

# L'icona di Sol DAW in PNG per gli installer (si costruisce solo se chiesta: cmake --build build --target SolIcon)
juce_add_console_app(SolIcon PRODUCT_NAME "SolIcon")
target_sources(SolIcon PRIVATE tools/SolIcon.cpp)
target_compile_definitions(SolIcon PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(SolIcon PRIVATE juce::juce_gui_basics PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
set_target_properties(SolIcon PROPERTIES EXCLUDE_FROM_ALL TRUE)

# Sol Voice (scrivi una frase e Sol la dice, con Piper ed espeak-ng già sul computer): solo per Franco. Spento per
# chi compila il codice pubblico (e nel pacchetto pubblico): nel programma non resta niente. Franco lo accende nella
# sua cartella build con -DSOL_PERSONAL_VOICE=ON (resta ricordato lì)
option(SOL_PERSONAL_VOICE "Sol Voice, the personal text-to-speech tool (not for the public build)" OFF)

if (SOL_PERSONAL_VOICE)
    target_sources(SolDaw PRIVATE src/voice/SolVoice.cpp src/voice/SolVoiceWindow.cpp src/voice/SolSing.cpp src/voice/SolSingPanel.cpp)
    target_sources(SolDawTests PRIVATE src/voice/SolVoice.cpp src/voice/SolSing.cpp tests/VoiceTests.cpp)
    target_compile_definitions(SolDaw PRIVATE SOL_PERSONAL_VOICE=1)
    target_compile_definitions(SolDawTests PRIVATE SOL_PERSONAL_VOICE=1)

    # La voce dell'introduzione ("Sol DAW! This is your sound!") è di Sol Voice (Piper): anche lei solo per Franco,
    # e non sta nel codice pubblico
    if (EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/assets/intro/voice.wav)
        juce_add_binary_data(SolIntroVoice
            HEADER_NAME IntroVoiceData.h
            NAMESPACE IntroVoiceData
            SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/assets/intro/voice.wav)
        target_link_libraries(SolDaw PRIVATE SolIntroVoice)
        target_link_libraries(SolDawTests PRIVATE SolIntroVoice)
        target_compile_definitions(SolDaw PRIVATE SOL_INTRO_VOICE=1)
        target_compile_definitions(SolDawTests PRIVATE SOL_INTRO_VOICE=1)
    endif()
endif()
