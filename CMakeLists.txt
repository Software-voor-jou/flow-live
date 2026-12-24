cmake_minimum_required(VERSION 3.22)
project(FlowLive VERSION 0.1.0 LANGUAGES C CXX)

option(FLOW_BUILD_APP "Build the JUCE app and project storage" ON)
option(FLOW_SANITIZE "Build with address and undefined-behaviour sanitizers" OFF)
set(FLOW_JUCE_PATH "" CACHE PATH "Local JUCE checkout; empty downloads the pinned version")

if(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET 13.0 CACHE STRING "")
    enable_language(OBJC OBJCXX)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "" FORCE)
endif()

if(FLOW_SANITIZE)
    add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address,undefined)
endif()

add_library(flow_warnings INTERFACE)
target_compile_options(flow_warnings INTERFACE -Wall -Wextra -Wshadow -Wconversion)

find_package(Threads REQUIRED)
enable_testing()

# Domain and analysis. Must stay free of JUCE and any user interface.
add_library(flow_core STATIC
    core/src/BeatModel.cpp
    core/src/Click.cpp
    core/src/HarmonyAnalysis.cpp
    core/src/Interpretation.cpp
    core/src/LiveParts.cpp
    core/src/LiveTracker.cpp
    core/src/Marker.cpp
    core/src/Midi.cpp
    core/src/MidiFileExport.cpp
    core/src/MidiRecorder.cpp
    core/src/PadTrigger.cpp
    core/src/Part.cpp
    core/src/Playback.cpp
    core/src/Project.cpp
    core/src/StructureAnalysis.cpp
    core/src/TempoAnalysis.cpp
    core/src/TempoMap.cpp)
target_include_directories(flow_core PUBLIC core/include)
target_link_libraries(flow_core PRIVATE flow_warnings)

add_executable(flow_core_tests
    tests/main.cpp
    tests/ClickTests.cpp
    tests/HarmonyTests.cpp
    tests/LiveTests.cpp
    tests/MidiFileTests.cpp
    tests/PartTests.cpp
    tests/PlaybackTests.cpp
    tests/ProjectTests.cpp
    tests/RecorderTests.cpp
    tests/TempoTests.cpp)
target_link_libraries(flow_core_tests PRIVATE flow_core Threads::Threads)
add_test(NAME core COMMAND flow_core_tests)

if(FLOW_BUILD_APP)
    if(FLOW_JUCE_PATH)
        add_subdirectory("${FLOW_JUCE_PATH}" juce EXCLUDE_FROM_ALL)
    else()
        include(FetchContent)
        FetchContent_Declare(JUCE
            GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
            GIT_TAG ae9ad0d7bc5f7a96d11c69b23c1560132aadb99a) # 9.0.7
        FetchContent_MakeAvailable(JUCE)
    endif()

    set(flow_juce_definitions JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)

    juce_add_console_app(flow_storage_tests)
    target_sources(flow_storage_tests PRIVATE tests/main.cpp tests/storage/StorageTests.cpp storage/ProjectFile.cpp)
    juce_add_console_app(flow_make_example)
    target_sources(flow_make_example PRIVATE tests/storage/MakeExample.cpp storage/ProjectFile.cpp)

    foreach(tool flow_storage_tests flow_make_example)
        target_include_directories(${tool} PRIVATE storage)
        target_compile_definitions(${tool} PRIVATE ${flow_juce_definitions})
        target_link_libraries(${tool} PRIVATE flow_core juce::juce_core)
    endforeach()

    target_compile_definitions(flow_storage_tests PRIVATE FLOW_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME storage COMMAND flow_storage_tests)

    # The sound itself, without an audio device, plug-ins or settings.
    juce_add_console_app(flow_audio_tests)
    target_sources(flow_audio_tests PRIVATE tests/main.cpp tests/audio/SoundTests.cpp
        app/MidiGate.cpp app/Piano.cpp app/SoundRenderer.cpp storage/ProjectFile.cpp)
    target_include_directories(flow_audio_tests PRIVATE app storage)
    target_compile_definitions(flow_audio_tests PRIVATE ${flow_juce_definitions} FLOW_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(flow_audio_tests PRIVATE flow_core juce::juce_audio_devices juce::juce_audio_processors)
    if(APPLE)
        target_link_libraries(flow_audio_tests PRIVATE "-framework CoreAudioKit")
    endif()
    add_test(NAME audio COMMAND flow_audio_tests)

    juce_add_binary_data(flowlive_assets SOURCES
        assets/logo-mark.svg
        assets/nl.txt
        assets/icons/expand.svg
        assets/icons/file.svg
        assets/icons/file-export.svg
        assets/icons/floppy-disk.svg
        assets/icons/folder-open.svg
        assets/icons/globe.svg
        assets/icons/magnifying-glass-minus.svg
        assets/icons/magnifying-glass-plus.svg
        assets/icons/backward-step.svg
        assets/icons/play.svg
        assets/icons/repeat.svg
        assets/icons/rotate-left.svg
        assets/icons/rotate-right.svg
        assets/icons/stop.svg
        assets/icons/volume-high.svg)

    juce_add_gui_app(FlowLive
        PRODUCT_NAME "FlowLive"
        ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/assets/app-icon.png"
        COMPANY_NAME "Software voor jou"
        BUNDLE_ID "nl.softwarevoorjou.flowlive"
        DOCUMENT_EXTENSIONS flow)
    target_sources(FlowLive PRIVATE
        app/AudioEngine.cpp
        app/Language.cpp
        app/LayerPanel.cpp
        app/LiveReadout.cpp
        app/Main.cpp
        app/MainComponent.cpp
        app/MidiGate.cpp
        app/MidiInputController.cpp
        app/MidiMonitor.cpp
        app/PadSetup.cpp
        app/Piano.cpp
        app/Settings.cpp
        app/SoundPanel.cpp
        app/SoundRenderer.cpp
        app/Theme.cpp
        app/TimelineView.cpp
        storage/ProjectFile.cpp)
    if(APPLE)
        target_sources(FlowLive PRIVATE app/MacWindow.mm)
        target_link_libraries(FlowLive PRIVATE "-framework Cocoa" "-framework CoreAudioKit")
    endif()
    # Only our own files: JUCE modules are compiled into this target as well.
    set_source_files_properties(app/AudioEngine.cpp app/Language.cpp app/LayerPanel.cpp app/LiveReadout.cpp app/Main.cpp app/MainComponent.cpp app/MidiGate.cpp app/MidiInputController.cpp app/MidiMonitor.cpp app/PadSetup.cpp app/Piano.cpp app/Settings.cpp app/SoundPanel.cpp app/SoundRenderer.cpp app/Theme.cpp app/TimelineView.cpp storage/ProjectFile.cpp
        PROPERTIES COMPILE_OPTIONS "-Wall;-Wextra;-Wshadow")
    target_include_directories(FlowLive PRIVATE storage)
    target_compile_definitions(FlowLive PRIVATE ${flow_juce_definitions}
        JUCE_PLUGINHOST_AU=1
        JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:FlowLive,JUCE_PRODUCT_NAME>"
        JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:FlowLive,JUCE_VERSION>")
    target_link_libraries(FlowLive PRIVATE flow_core flowlive_assets
        juce::juce_audio_devices juce::juce_audio_processors juce::juce_data_structures juce::juce_gui_basics
        PUBLIC juce::juce_recommended_config_flags)
endif()
