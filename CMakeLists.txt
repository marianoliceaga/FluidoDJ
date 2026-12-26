cmake_minimum_required(VERSION 3.22)

# FluidoDJ ships for Windows only. It also builds on Linux, only to run the tests in
# cloud sessions (see README).

# Releases pass the version of their tag (-DFLUIDODJ_VERSION=1.2.3).
set(FLUIDODJ_VERSION "1.0.0" CACHE STRING "Application version (major.minor.patch)")

project(FluidoDJ VERSION ${FLUIDODJ_VERSION} LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

# --- JUCE --------------------------------------------------------------------
# Use a local JUCE checkout with -DFLUIDODJ_JUCE_DIR=path, otherwise download it.
set(FLUIDODJ_JUCE_DIR "" CACHE PATH "Path to a local JUCE checkout (optional)")

if(FLUIDODJ_JUCE_DIR)
    add_subdirectory("${FLUIDODJ_JUCE_DIR}" "${CMAKE_BINARY_DIR}/JUCE")
else()
    include(FetchContent)
    FetchContent_Declare(
        JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        8.0.17-security
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

# --- Steinberg ASIO SDK (Windows only) ------------------------------------------
include(FetchContent)
if(WIN32)
    FetchContent_Declare(
        asiosdk
        URL      https://download.steinberg.net/sdk_downloads/ASIO-SDK_2.3.4_2025-10-15.zip
        URL_HASH SHA256=d5ebf0c20dd2c5f43771fd0c1418f4b361bf52434ee670097cfa6b3a335e2eca
        SOURCE_SUBDIR do-not-add-subdirectory)
    FetchContent_MakeAvailable(asiosdk)
endif()

# --- ONNX Runtime (MIT): the CLAP genre model (Windows) --------------------------
# The app looks for the CLAP encoder, clap_audio.onnx, next to the executable (made by
# tools/genre/clap_export.py and clap_fp16.py; never committed). -DFLUIDODJ_CLAP_MODEL=path
# copies one there after each build. Without it the app uses the first genre model.
if(WIN32)
    option(FLUIDODJ_CLAP "Genre detection with CLAP, through ONNX Runtime" ON)
else()
    option(FLUIDODJ_CLAP "Genre detection with CLAP, through ONNX Runtime (Windows, and x64 Linux for tests)" OFF)
endif()
set(FLUIDODJ_CLAP_MODEL "" CACHE FILEPATH "clap_audio.onnx to copy next to the executables (optional)")

if(FLUIDODJ_CLAP)
    # The official NuGet package: headers, import library and DLL.
    FetchContent_Declare(
        onnxruntime
        URL      https://api.nuget.org/v3-flatcontainer/microsoft.ml.onnxruntime/1.32.0/microsoft.ml.onnxruntime.1.32.0.nupkg
        URL_HASH SHA256=a9150bc2992cbbb6722070da9910e1ffa989a8bfc67bdd5bb8e745ca755641db
        DOWNLOAD_NAME onnxruntime-1.32.0.zip
        SOURCE_SUBDIR do-not-add-subdirectory)
    FetchContent_MakeAvailable(onnxruntime)

    add_library(onnxruntime SHARED IMPORTED)
    set_target_properties(onnxruntime PROPERTIES
        INTERFACE_INCLUDE_DIRECTORIES "${onnxruntime_SOURCE_DIR}/build/native/include")
    if(WIN32)
        set_target_properties(onnxruntime PROPERTIES
            IMPORTED_LOCATION "${onnxruntime_SOURCE_DIR}/runtimes/win-x64/native/onnxruntime.dll"
            IMPORTED_IMPLIB   "${onnxruntime_SOURCE_DIR}/runtimes/win-x64/native/onnxruntime.lib")
    else()
        # Linked by its soname, which the package does not ship as a file.
        set(ORT_SO "${CMAKE_CURRENT_BINARY_DIR}/onnxruntime/libonnxruntime.so.1")
        configure_file("${onnxruntime_SOURCE_DIR}/runtimes/linux-x64/native/libonnxruntime.so" "${ORT_SO}" COPYONLY)
        set_target_properties(onnxruntime PROPERTIES IMPORTED_LOCATION "${ORT_SO}")
    endif()
endif()

# --- Spleeter (MIT, Deezer): where a track has vocals --------------------------------
# Two files next to the executable, spleeter_vocals.onnx and spleeter_accompaniment.onnx (from
# tools/vocals/fetch_models.py; never committed). -DFLUIDODJ_VOCAL_MODELS=folder copies them there
# after each build. It needs ONNX Runtime (FLUIDODJ_CLAP); without it, or without the files,
# the app does not look for vocals.
set(FLUIDODJ_VOCAL_MODELS "" CACHE PATH "Folder with the two Spleeter models to copy next to the executables (optional)")

# ONNX Runtime when the build has it. The DLL is delay-loaded: the app starts (and does
# without the models) when it is missing.
function(fluidodj_add_onnx target)
    target_sources(${target} PRIVATE src/analysis/OnnxModels.cpp)
    if(FLUIDODJ_CLAP)
        target_compile_definitions(${target} PRIVATE FLUIDODJ_CLAP=1)
        target_link_libraries(${target} PRIVATE onnxruntime)
        if(WIN32)
            target_link_libraries(${target} PRIVATE delayimp)
            target_link_options(${target} PRIVATE /DELAYLOAD:onnxruntime.dll)
        endif()
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:onnxruntime> $<TARGET_FILE_DIR:${target}>
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "${onnxruntime_SOURCE_DIR}/ThirdPartyNotices.txt"
                    "$<TARGET_FILE_DIR:${target}>/onnxruntime-ThirdPartyNotices.txt")
        if(FLUIDODJ_CLAP_MODEL)
            add_custom_command(TARGET ${target} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different "${FLUIDODJ_CLAP_MODEL}" "$<TARGET_FILE_DIR:${target}>/clap_audio.onnx")
        endif()
        if(FLUIDODJ_VOCAL_MODELS)
            add_custom_command(TARGET ${target} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different "${FLUIDODJ_VOCAL_MODELS}/spleeter_vocals.onnx"
                        "${FLUIDODJ_VOCAL_MODELS}/spleeter_accompaniment.onnx" "$<TARGET_FILE_DIR:${target}>")
        endif()
    else()
        target_compile_definitions(${target} PRIVATE FLUIDODJ_CLAP=0)
    endif()
endfunction()

# The CLAP genre code.
function(fluidodj_add_clap target)
    target_sources(${target} PRIVATE src/genre/ClapGenre.cpp src/genre/ClapModelData.cpp
                                     src/genre/ClapText.cpp src/genre/ClapTextData.cpp
                                     src/genre/GenreMemory.cpp)
    fluidodj_add_onnx(${target})
endfunction()

# --- TagLib (LGPL): audio file tags -------------------------------------------
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(BUILD_TESTING     OFF CACHE BOOL "" FORCE)
set(BUILD_EXAMPLES    OFF CACHE BOOL "" FORCE)
set(BUILD_BINDINGS    OFF CACHE BOOL "" FORCE)
set(WITH_ZLIB         OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
    taglib
    GIT_REPOSITORY https://github.com/taglib/taglib.git
    GIT_TAG        v2.3.2
    GIT_SHALLOW    TRUE
    GIT_SUBMODULES_RECURSE TRUE)
FetchContent_MakeAvailable(taglib)

# TagLib only exports include paths for installed builds; add the source tree ones.
set(TAGLIB_DIR "${taglib_SOURCE_DIR}/taglib")
target_include_directories(tag INTERFACE
    "$<BUILD_INTERFACE:${taglib_BINARY_DIR}>"
    "$<BUILD_INTERFACE:${TAGLIB_DIR}>"
    "$<BUILD_INTERFACE:${TAGLIB_DIR}/toolkit>"
    "$<BUILD_INTERFACE:${TAGLIB_DIR}/mpeg>"
    "$<BUILD_INTERFACE:${TAGLIB_DIR}/mpeg/id3v2>"
    "$<BUILD_INTERFACE:${TAGLIB_DIR}/mpeg/id3v2/frames>"
    "$<BUILD_INTERFACE:${TAGLIB_DIR}/mpeg/id3v1>"
    "$<BUILD_INTERFACE:${TAGLIB_DIR}/riff>"
    "$<BUILD_INTERFACE:${TAGLIB_DIR}/riff/wav>"
    "$<BUILD_INTERFACE:${TAGLIB_DIR}/riff/aiff>"
    "$<BUILD_INTERFACE:${TAGLIB_DIR}/flac>"
    "$<BUILD_INTERFACE:${TAGLIB_DIR}/ogg>")

# --- Signalsmith Stretch (MIT): time-stretch and pitch-shift (Key Lock, Key Shift) ----
# Header-only, with Signalsmith Linear (MIT) for its FFT: declared here first
# (the version Stretch 1.4.0 asks for) to skip the submodules neither needs.
FetchContent_Declare(
    signalsmith-linear
    GIT_REPOSITORY https://github.com/Signalsmith-Audio/linear.git
    GIT_TAG        0.6.4
    GIT_SHALLOW    TRUE
    GIT_SUBMODULES "")
FetchContent_Declare(
    signalsmith-stretch
    GIT_REPOSITORY https://github.com/Signalsmith-Audio/signalsmith-stretch.git
    GIT_TAG        1.4.0
    GIT_SHALLOW    TRUE
    GIT_SUBMODULES "")  # the only submodule is for its command-line tool
FetchContent_MakeAvailable(signalsmith-stretch)

# --- SQLite (public domain): library database ---------------------------------
FetchContent_Declare(
    sqlite
    URL      https://www.sqlite.org/2026/sqlite-amalgamation-3540100.zip
    URL_HASH SHA256=0a9c8e34352dad46006aa82836d5383bff9dc6bc9ce5a60553c05aa30e6ad1f9)
FetchContent_MakeAvailable(sqlite)

add_library(sqlite3 STATIC "${sqlite_SOURCE_DIR}/sqlite3.c")
target_include_directories(sqlite3 PUBLIC "${sqlite_SOURCE_DIR}")
target_compile_definitions(sqlite3 PRIVATE SQLITE_THREADSAFE=1 SQLITE_OMIT_LOAD_EXTENSION=1)

# --- LAME (LGPL): MP3 recording ---------------------------------------------------
# Built as a separate shared library so users can replace it, as the LGPL requires for a
# closed-source program: libmp3lame.dll next to the exe. (libmp3lame.so on Linux, where
# FluidoDJ is built only to run the tests.)
FetchContent_Declare(
    lame
    URL      https://downloads.sourceforge.net/project/lame/lame/3.100/lame-3.100.tar.gz
    URL_HASH SHA256=ddfe36cab873794038ae2c1210557ad34857a4b6bdc515785d1da9e175b1da1e
    SOURCE_SUBDIR do-not-add-subdirectory)
FetchContent_MakeAvailable(lame)

# --- HID controllers (Windows): hidapi, BSD licence option --------------------------
if(WIN32)
    FetchContent_Declare(
        hidapi
        GIT_REPOSITORY https://github.com/libusb/hidapi.git
        GIT_TAG        hidapi-0.16.0
        GIT_SHALLOW    TRUE)
    set(FLUIDODJ_SAVED_SHARED ${BUILD_SHARED_LIBS})
    set(BUILD_SHARED_LIBS OFF)
    set(HIDAPI_WITH_TESTS OFF CACHE BOOL "" FORCE)
    set(HIDAPI_BUILD_HIDTEST OFF CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(hidapi)
    set(BUILD_SHARED_LIBS ${FLUIDODJ_SAVED_SHARED})
endif()

file(GLOB lame_sources "${lame_SOURCE_DIR}/libmp3lame/*.c" "${lame_SOURCE_DIR}/libmp3lame/vector/*.c")
if(WIN32)
    configure_file("${lame_SOURCE_DIR}/configMS.h" "${CMAKE_BINARY_DIR}/lame-config/config.h" COPYONLY)
    # LAME's export list without the MP3 decoder (mpglib), which is not built.
    file(STRINGS "${lame_SOURCE_DIR}/include/lame.def" lame_exports)
    list(FILTER lame_exports EXCLUDE REGEX "hip_|lame_decode")
    list(JOIN lame_exports "\n" lame_exports)
    file(WRITE "${CMAKE_BINARY_DIR}/lame-config/mp3lame.def" "${lame_exports}\n")
    add_library(mp3lame SHARED ${lame_sources} "${CMAKE_BINARY_DIR}/lame-config/mp3lame.def")
    set_target_properties(mp3lame PROPERTIES OUTPUT_NAME libmp3lame) # LAME's usual DLL name
else()
    # LAME's own config.h comes from autoconf; this one has what GCC and Clang need.
    configure_file("${CMAKE_CURRENT_SOURCE_DIR}/cmake/lame-config-unix.h" "${CMAKE_BINARY_DIR}/lame-config/config.h" COPYONLY)
    add_library(mp3lame SHARED ${lame_sources})
    set_target_properties(mp3lame PROPERTIES OUTPUT_NAME mp3lame C_VISIBILITY_PRESET default)
    find_library(MATH_LIBRARY m)
    if(MATH_LIBRARY)
        target_link_libraries(mp3lame PRIVATE ${MATH_LIBRARY})
    endif()
endif()
target_include_directories(mp3lame
    PUBLIC  "${lame_SOURCE_DIR}/include"
    PRIVATE "${lame_SOURCE_DIR}/libmp3lame" "${lame_SOURCE_DIR}/libmp3lame/vector" "${CMAKE_BINARY_DIR}/lame-config")
target_compile_definitions(mp3lame PRIVATE HAVE_CONFIG_H _CRT_SECURE_NO_WARNINGS)
if(MSVC)
    target_compile_options(mp3lame PRIVATE /W0)
else()
    target_compile_options(mp3lame PRIVATE -w)
endif()

# --- Online genre lookup ----------------------------------------------------------
# Discogs credentials (https://www.discogs.com/settings/developers). Never commit them:
# the release workflow passes them from GitHub secrets. Empty = online lookup off.
set(FLUIDODJ_DISCOGS_KEY "" CACHE STRING "Discogs consumer key for the online genre lookup")
set(FLUIDODJ_DISCOGS_SECRET "" CACHE STRING "Discogs consumer secret for the online genre lookup")
mark_as_advanced(FLUIDODJ_DISCOGS_KEY FLUIDODJ_DISCOGS_SECRET)
set_source_files_properties(src/genre/Discogs.cpp PROPERTIES COMPILE_DEFINITIONS
    "FLUIDODJ_DISCOGS_KEY=\"${FLUIDODJ_DISCOGS_KEY}\";FLUIDODJ_DISCOGS_SECRET=\"${FLUIDODJ_DISCOGS_SECRET}\"")

# --- Licence (website sales) -------------------------------------------------------
# Polar organization id and checkout link for FluidoDJ (https://polar.sh). Not secret,
# but kept out of the code so the release workflow sets them. Empty organization = the
# direct build has only the trial (no key activation).
set(FLUIDODJ_POLAR_ORG "" CACHE STRING "Polar organization id for licence keys")
set(FLUIDODJ_BUY_URL "https://ideapixel.com.ar/#fluidodj" CACHE STRING "Where the direct build sends buyers")
set(FLUIDODJ_STORE_ID "9MWMQDD4XTHV" CACHE STRING "Microsoft Store id of FluidoDJ")
set_source_files_properties(src/app/Licence.cpp PROPERTIES COMPILE_DEFINITIONS
    "FLUIDODJ_POLAR_ORG=\"${FLUIDODJ_POLAR_ORG}\";FLUIDODJ_BUY_URL=\"${FLUIDODJ_BUY_URL}\";FLUIDODJ_STORE_ID=\"${FLUIDODJ_STORE_ID}\"")

# --- Application ---------------------------------------------------------------
juce_add_gui_app(FluidoDJ
    PRODUCT_NAME "FluidoDJ"
    COMPANY_NAME "FluidoDJ"
    VERSION      ${PROJECT_VERSION}
    BUNDLE_ID    "org.fluidodj.app"
    NEEDS_CURL   TRUE   # Linux only: JUCE's own HTTP client there has no HTTPS
    ICON_BIG     "${CMAKE_CURRENT_SOURCE_DIR}/resources/icon/FluidoDJ.png"
    ICON_SMALL   "${CMAKE_CURRENT_SOURCE_DIR}/resources/icon/FluidoDJSmall.png")  # simpler drawing for 16-48 px

target_sources(FluidoDJ PRIVATE
    src/app/Main.cpp
    src/app/Settings.cpp
    src/app/Licence.cpp
    src/analysis/AnalysisQueue.cpp
    src/analysis/PhraseAnalyzer.cpp
    src/analysis/TrackAnalyzer.cpp
    src/analysis/VocalDetector.cpp
    src/audio/AlbumWallChannel.cpp
    src/audio/AudioEngine.cpp
    src/audio/TrackRepair.cpp
    src/audio/ChannelStrip.cpp
    src/audio/Deck.cpp
    src/audio/PlaybackGate.cpp
    src/audio/DeckFx.cpp
    src/audio/Recorder.cpp
    src/audio/Sampler.cpp
    src/autodj/AlbumWallController.cpp
    src/autodj/AlbumWallForm.cpp
    src/autodj/AutoDjSession.cpp
    src/autodj/Dynamics.cpp
    src/autodj/Handoff.cpp
    src/autodj/MixAnalysis.cpp
    src/autodj/MixPlayer.cpp
    src/autodj/Music.cpp
    src/autodj/Planner.cpp
    src/autodj/Transitions.cpp
    src/control/Actions.cpp
    src/control/KeyboardController.cpp
    src/control/KeyMap.cpp
    src/control/ControllerPresets.cpp
    src/control/HidReport.cpp
    src/control/MidiController.cpp
    src/control/HidBridge.cpp
    src/control/MidiMapping.cpp
    src/genre/Discogs.cpp
    src/genre/GenreFeatures.cpp
    src/genre/GenreModel.cpp
    src/genre/GenreModelData.cpp
    src/genre/StyleCatalog.cpp
    src/genre/StyleCatalogData.cpp
    src/i18n/Localisation.cpp
    src/library/CollectionImporter.cpp
    src/library/CollectionExporter.cpp
    src/library/Database.cpp
    src/library/History.cpp
    src/library/Library.cpp
    src/library/Playlists.cpp
    src/library/PlaylistIO.cpp
    src/library/MusicalKey.cpp
    src/library/TempoMap.cpp
    src/library/TrackMarks.cpp
    src/library/PlayTracker.cpp
    src/library/TagReader.cpp
    src/streaming/ArchiveProvider.cpp
    src/streaming/AudiusProvider.cpp
    src/streaming/StreamingService.cpp
    src/streaming/BeatportProvider.cpp
    src/streaming/OAuth.cpp
    src/streaming/OfflineLocker.cpp
    src/streaming/SecretStore.cpp
    src/ui/AboutWindow.cpp
    src/ui/MarkdownText.cpp
    src/ui/LicenceWindow.cpp
    src/ui/AudioSetupPanel.cpp
    src/ui/BatiLookAndFeel.cpp
    src/ui/Controls.cpp
    src/ui/ControllersPanel.cpp
    src/ui/DeckPanel.cpp
    src/ui/KeyboardPanel.cpp
    src/ui/LibraryPanel.cpp
    src/ui/MainComponent.cpp
    src/ui/MidiLearnOverlay.cpp
    src/ui/MixerPanel.cpp
    src/ui/AlbumWallPanel.cpp
    src/ui/PreferencesWindow.cpp
    src/ui/WaveformViews.cpp)

target_include_directories(FluidoDJ PRIVATE src)

# Translation files and the built-in MIDI controller mappings are embedded in the executable.
file(GLOB FLUIDODJ_CONTROLLER_FILES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/resources/controllers/*.controller.xml")
juce_add_binary_data(FluidoDJData
    HEADER_NAME BinaryData.h
    NAMESPACE   BinaryData
    SOURCES     resources/translations/es.txt
                resources/icon/FluidoDJLogo.png
                ${FLUIDODJ_CONTROLLER_FILES}
                EULA.md
                THIRD-PARTY-NOTICES.md
                docs/manual/FluidoDJ-Manual-en.pdf
                docs/manual/FluidoDJ-Manual-es.pdf)

if(WIN32)
    target_link_libraries(FluidoDJ PRIVATE hidapi::hidapi)
    target_compile_definitions(FluidoDJ PRIVATE FLUIDODJ_HID=1)
    target_include_directories(FluidoDJ PRIVATE "${asiosdk_SOURCE_DIR}/common")
    target_compile_definitions(FluidoDJ PRIVATE JUCE_ASIO=1 JUCE_WASAPI=1 JUCE_DIRECTSOUND=0)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    # JACK is loaded at run time only if it is installed (PipeWire provides it too).
    target_compile_definitions(FluidoDJ PRIVATE JUCE_ALSA=1 JUCE_JACK=1)
endif()

# libcurl on Linux (see NEEDS_CURL); the system's HTTP client everywhere else.
set(FLUIDODJ_USE_CURL "$<IF:$<PLATFORM_ID:Linux>,1,0>")

target_compile_definitions(FluidoDJ PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=${FLUIDODJ_USE_CURL}
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_USE_FLAC=1
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:FluidoDJ,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:FluidoDJ,JUCE_VERSION>")

if(MSVC)
    target_compile_options(FluidoDJ PRIVATE /utf-8)
    # Windows.Services.Store (C++/WinRT) for the Store licence.
    target_link_libraries(FluidoDJ PRIVATE windowsapp crypt32)
endif()

# --- Beatport Streaming (needs the partner agreement) ----------------------------
# Off until Beatport gives FluidoDJ partner credentials: the published app has no Beatport
# entry. See docs/BEATPORT.md.
option(FLUIDODJ_BEATPORT "Beatport Streaming source (needs Beatport partner credentials)" OFF)
set(FLUIDODJ_BEATPORT_CLIENT_ID "" CACHE STRING "Beatport API client id (from the partner agreement)")
if(FLUIDODJ_BEATPORT AND NOT FLUIDODJ_BEATPORT_CLIENT_ID)
    message(FATAL_ERROR "FLUIDODJ_BEATPORT needs -DFLUIDODJ_BEATPORT_CLIENT_ID=<id>")
endif()
target_compile_definitions(FluidoDJ PRIVATE
    FLUIDODJ_BEATPORT=$<BOOL:${FLUIDODJ_BEATPORT}>
    FLUIDODJ_BEATPORT_CLIENT_ID="${FLUIDODJ_BEATPORT_CLIENT_ID}")

# --- Tests -----------------------------------------------------------------------
juce_add_console_app(FluidoDJTests PRODUCT_NAME "FluidoDJTests" NEEDS_CURL TRUE)

target_sources(FluidoDJTests PRIVATE
    tests/AudioTests.cpp
    tests/LicenceTests.cpp
    tests/MarkdownTextTests.cpp
    tests/KeyMapTests.cpp
    tests/LibraryTests.cpp
    tests/PlaylistTests.cpp
    tests/AnalysisTests.cpp
    tests/SyncTests.cpp
    tests/TempoMapTests.cpp
    tests/TrackMarksTests.cpp
    tests/EngineSyncTests.cpp
    tests/CueLoopTests.cpp
    tests/FxTests.cpp
    tests/FxRoutingTests.cpp
    tests/ImportMidiTests.cpp
    tests/ControllerTests.cpp
    tests/StreamingTests.cpp
    tests/BeatportTests.cpp
    tests/GenreTests.cpp
    tests/AlbumWallChannelTests.cpp
    tests/AlbumWallFormTests.cpp
    tests/HandoffTests.cpp
    tests/AutoDjTests.cpp
    tests/MixAnalysisTests.cpp
    tests/MixPlayerTests.cpp
    tests/LoadGuardTests.cpp
    tests/TrackRepairTests.cpp
    tests/bench/SyntheticMusic.cpp
    src/autodj/AlbumWallController.cpp
    src/autodj/AlbumWallForm.cpp
    src/autodj/AutoDjSession.cpp
    src/autodj/Dynamics.cpp
    src/autodj/Handoff.cpp
    src/autodj/MixAnalysis.cpp
    src/autodj/MixPlayer.cpp
    src/autodj/Music.cpp
    src/autodj/Planner.cpp
    src/autodj/Transitions.cpp
    src/analysis/AnalysisQueue.cpp
    src/genre/Discogs.cpp
    src/genre/GenreFeatures.cpp
    src/genre/GenreModel.cpp
    src/genre/GenreModelData.cpp
    src/genre/StyleCatalog.cpp
    src/genre/StyleCatalogData.cpp
    src/streaming/ArchiveProvider.cpp
    src/streaming/AudiusProvider.cpp
    src/streaming/StreamingService.cpp
    src/streaming/BeatportProvider.cpp
    src/streaming/OAuth.cpp
    src/streaming/OfflineLocker.cpp
    src/streaming/SecretStore.cpp
    src/control/ControllerPresets.cpp
    src/control/HidReport.cpp
    src/control/MidiMapping.cpp
    src/app/Settings.cpp
    src/app/Licence.cpp
    src/audio/AlbumWallChannel.cpp
    src/audio/AudioEngine.cpp
    src/audio/TrackRepair.cpp
    src/i18n/Localisation.cpp
    src/analysis/PhraseAnalyzer.cpp
    src/analysis/TrackAnalyzer.cpp
    src/analysis/VocalDetector.cpp
    src/audio/ChannelStrip.cpp
    src/audio/Deck.cpp
    src/audio/PlaybackGate.cpp
    src/audio/DeckFx.cpp
    src/audio/Recorder.cpp
    src/audio/Sampler.cpp
    src/control/Actions.cpp
    src/control/KeyMap.cpp
    src/library/CollectionImporter.cpp
    src/library/CollectionExporter.cpp
    src/library/Database.cpp
    src/library/History.cpp
    src/library/Library.cpp
    src/library/Playlists.cpp
    src/library/PlaylistIO.cpp
    src/library/MusicalKey.cpp
    src/library/TempoMap.cpp
    src/library/TrackMarks.cpp
    src/library/TagReader.cpp
    src/ui/BatiLookAndFeel.cpp
    src/ui/KeyboardPanel.cpp
    src/ui/MarkdownText.cpp)

target_include_directories(FluidoDJTests PRIVATE src tests/bench)
target_compile_definitions(FluidoDJTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=${FLUIDODJ_USE_CURL} JUCE_UNIT_TESTS=1 JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_USE_FLAC=1
    JUCE_USE_MP3AUDIOFORMAT=1)

if(MSVC)
    target_compile_options(FluidoDJTests PRIVATE /utf-8)
    target_link_libraries(FluidoDJTests PRIVATE windowsapp crypt32)
endif()

target_link_libraries(FluidoDJTests
    PRIVATE
        FluidoDJData
        juce::juce_audio_devices
        juce::juce_audio_basics
        juce::juce_dsp
        juce::juce_audio_formats
        juce::juce_events
        juce::juce_gui_basics
        juce::juce_cryptography
        tag
        sqlite3
        signalsmith-stretch
        mp3lame
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

target_link_libraries(FluidoDJ
    PRIVATE
        juce::juce_cryptography
        FluidoDJData
        tag
        sqlite3
        signalsmith-stretch
        mp3lame
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# --- Analysis bench (accuracy of BPM and key detection; see tests/bench) ----------
juce_add_console_app(FluidoDJAnalysisBench PRODUCT_NAME "FluidoDJAnalysisBench")

target_sources(FluidoDJAnalysisBench PRIVATE
    tests/bench/AnalysisBench.cpp
    tests/bench/SyntheticMusic.cpp
    src/analysis/PhraseAnalyzer.cpp
    src/analysis/TrackAnalyzer.cpp
    src/analysis/VocalDetector.cpp
    src/audio/TrackRepair.cpp
    src/genre/StyleCatalog.cpp
    src/genre/StyleCatalogData.cpp
    src/library/MusicalKey.cpp
    src/library/TempoMap.cpp
    src/library/TrackMarks.cpp)

target_include_directories(FluidoDJAnalysisBench PRIVATE src tests/bench)
target_compile_definitions(FluidoDJAnalysisBench PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_USE_FLAC=1)

if(MSVC)
    target_compile_options(FluidoDJAnalysisBench PRIVATE /utf-8)
endif()

target_link_libraries(FluidoDJAnalysisBench
    PRIVATE
        juce::juce_audio_formats
        juce::juce_dsp
        juce::juce_graphics
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

# --- Genre model tool (features for training, label mapping; see docs/GENRE.md) ----
juce_add_console_app(FluidoDJGenreTool PRODUCT_NAME "FluidoDJGenreTool")

target_sources(FluidoDJGenreTool PRIVATE
    tools/genre/GenreTool.cpp
    tests/bench/SyntheticMusic.cpp
    src/analysis/TrackAnalyzer.cpp
    src/audio/TrackRepair.cpp
    src/genre/GenreFeatures.cpp
    src/genre/GenreModel.cpp
    src/genre/GenreModelData.cpp
    src/genre/StyleCatalog.cpp
    src/genre/StyleCatalogData.cpp
    src/library/Database.cpp
    src/library/MusicalKey.cpp
    src/library/TempoMap.cpp)

target_include_directories(FluidoDJGenreTool PRIVATE src tests/bench)
target_compile_definitions(FluidoDJGenreTool PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_USE_FLAC=1
    JUCE_USE_MP3AUDIOFORMAT=1)

if(MSVC)
    target_compile_options(FluidoDJGenreTool PRIVATE /utf-8)
endif()

target_link_libraries(FluidoDJGenreTool
    PRIVATE
        sqlite3
        juce::juce_audio_formats
        juce::juce_dsp
        juce::juce_graphics
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

fluidodj_add_clap(FluidoDJ)
fluidodj_add_clap(FluidoDJTests)
fluidodj_add_clap(FluidoDJGenreTool)
fluidodj_add_onnx(FluidoDJAnalysisBench)

# The LAME library goes next to each executable, and the executables look for it there.
foreach(exe FluidoDJ FluidoDJTests)
    add_custom_command(TARGET ${exe} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:mp3lame> $<TARGET_FILE_DIR:${exe}>)
endforeach()

if(UNIX)
    set_target_properties(FluidoDJ FluidoDJTests PROPERTIES
        BUILD_WITH_INSTALL_RPATH ON
        INSTALL_RPATH "$ORIGIN")
endif()
