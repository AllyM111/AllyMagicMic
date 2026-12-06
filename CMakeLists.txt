cmake_minimum_required(VERSION 3.22)
project(AllyMagicMic VERSION 0.2.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(AMM_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)

# Windows: link the C++ runtime statically so the installer does not depend on the Visual C++ Redistributable being present.
# (Not built or run yet: there is no MSVC here.)
option(AMM_STATIC_MSVC_RUNTIME "Use the static MSVC runtime (/MT)" ON)
if(MSVC AND AMM_STATIC_MSVC_RUNTIME)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

# JUCE 8.0.8. Uses ThirdParty/JUCE if present (offline builds), otherwise downloads the pinned tag.
# See Documentation/LICENSING.md before distributing: JUCE is AGPLv3 or commercial.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/ThirdParty/JUCE/CMakeLists.txt")
    add_subdirectory(ThirdParty/JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.8
        GIT_SHALLOW ON)
    FetchContent_MakeAvailable(JUCE)
endif()

# SQLite: the amalgamation in ThirdParty/sqlite3 (sqlite3.c + sqlite3.h, public domain, from sqlite.org) when present,
# which is how the Windows build should get it; otherwise the system library (Linux development).
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/ThirdParty/sqlite3/sqlite3.c")
    add_library(amm_sqlite3 STATIC ThirdParty/sqlite3/sqlite3.c)
    target_include_directories(amm_sqlite3 PUBLIC ThirdParty/sqlite3)
    target_compile_definitions(amm_sqlite3 PRIVATE SQLITE_THREADSAFE=1 SQLITE_OMIT_LOAD_EXTENSION=1)
else()
    find_package(SQLite3 REQUIRED)
    add_library(amm_sqlite3 INTERFACE)
    target_link_libraries(amm_sqlite3 INTERFACE SQLite::SQLite3)
endif()

# ----------------------------------------------------------------------------
# AmmCore: everything except main(). Shared by the app and the test runner.
# ----------------------------------------------------------------------------
add_library(AmmCore STATIC
    Source/App/Navigation.cpp
    Source/App/MainComponent.cpp
    Source/App/MainWindow.cpp
    Source/Settings/AppSettings.cpp
    Source/Audio/AudioDeviceService.cpp
    Source/Audio/ClipIO.cpp
    Source/Audio/Mp3Encoder.cpp
    Source/Effects/PitchFormantShifter.cpp
    Source/Effects/EffectsSettings.cpp
    Source/Effects/EffectProcessors.cpp
    Source/Effects/VoicePreset.cpp
    Source/Effects/VoiceProcessor.cpp
    Source/Recording/Recorder.cpp
    Source/Playback/ClipPlayer.cpp
    Source/Live/LiveEngine.cpp
    Source/UI/AmmLookAndFeel.cpp
    Source/UI/Icons.cpp
    Source/UI/SidebarComponent.cpp
    Source/UI/TopBarComponent.cpp
    Source/UI/DashboardPage.cpp
    Source/UI/StudioPage.cpp
    Source/UI/WaveformView.cpp
    Source/UI/LevelMeter.cpp
    Source/UI/EffectPanel.cpp
    Source/Editor/EditableClip.cpp
    Source/Storage/Database.cpp
    Source/Storage/Schema.cpp
    Source/Library/EffectsJson.cpp
    Source/Library/PresetStore.cpp
    Source/Projects/ProjectStore.cpp
    Source/Projects/Recovery.cpp
    Source/Speech/SpeechEngine.cpp
    Source/Speech/PiperEngine.cpp
    Source/Speech/Script.cpp
    Source/Speech/SpeechRenderer.cpp
    Source/UI/ScopeView.cpp
    Source/UI/AudioEditorPage.cpp
    Source/UI/VoiceLibraryPage.cpp
    Source/UI/ProjectsPage.cpp
    Source/UI/SettingsPage.cpp
    Source/UI/EditorWaveform.cpp
    Source/UI/TextToVoicePage.cpp
    Source/UI/LiveMicrophonePage.cpp
    Source/UI/VoiceChangerPage.cpp)

target_include_directories(AmmCore PUBLIC Source)

target_link_libraries(AmmCore
    PUBLIC
        juce::juce_core
        juce::juce_events
        juce::juce_graphics
        juce::juce_gui_basics
        juce::juce_audio_basics
        juce::juce_audio_devices
        juce::juce_audio_formats
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_data_structures
        amm_sqlite3
    PRIVATE
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

target_compile_definitions(AmmCore PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_STRICT_REFCOUNTEDPOINTER=1
    JUCE_APPLICATION_NAME_STRING="Ally Magic Mic"
    JUCE_APPLICATION_VERSION_STRING="${PROJECT_VERSION}")

# MSVC: use the standards-conforming lambda processor. Without it, `this` inside a lambda init-capture
# such as [safe = SafePointer<Page> (this)] resolves to the enclosing lambda, not the page (C2440/C2119 cascade).
if(MSVC)
    target_compile_options(AmmCore PUBLIC /Zc:lambda)
endif()

if(AMM_WARNINGS_AS_ERRORS)
    if(MSVC)
        target_compile_options(AmmCore PRIVATE /WX)
    else()
        target_compile_options(AmmCore PRIVATE -Werror)
    endif()
endif()

# ----------------------------------------------------------------------------
# The application
# ----------------------------------------------------------------------------
juce_add_gui_app(AllyMagicMic
    PRODUCT_NAME "Ally Magic Mic"
    COMPANY_NAME "AllyCyberDev"
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/Assets/icon.png"
    ICON_SMALL "${CMAKE_CURRENT_SOURCE_DIR}/Assets/icon.png"
    VERSION ${PROJECT_VERSION})

target_sources(AllyMagicMic PRIVATE Source/Main.cpp)
target_link_libraries(AllyMagicMic
    PRIVATE AmmCore
    PRIVATE juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

# ----------------------------------------------------------------------------
# Tests (JUCE UnitTest framework, run by ctest)
# ----------------------------------------------------------------------------
enable_testing()
juce_add_console_app(AllyMagicMicTests PRODUCT_NAME "Ally Magic Mic Tests")
target_sources(AllyMagicMicTests PRIVATE
    Tests/TestMain.cpp
    Tests/NavigationTests.cpp
    Tests/SettingsTests.cpp
    Tests/StressTests.cpp
    Tests/HardeningTests.cpp
    Tests/AudioDeviceTests.cpp
    Tests/DspTests.cpp
    Tests/EffectsTests.cpp
    Tests/EffectChainTests.cpp
    Tests/LiveEngineTests.cpp
    Tests/SpeechTests.cpp
    Tests/PiperTests.cpp
    Tests/EditableClipTests.cpp
    Tests/StorageTests.cpp
    Tests/AudioEditorPageTests.cpp
    Tests/LibraryProjectsPageTests.cpp
    Tests/SettingsTests.cpp
    Tests/StressTests.cpp
    Tests/HardeningTests.cpp
    Tests/TextToVoicePageTests.cpp
    Tests/ClipIoTests.cpp
    Tests/Mp3Tests.cpp
    Tests/RecorderPlayerTests.cpp
    Tests/VoiceChangerPageTests.cpp
    Tests/LiveMicrophonePageTests.cpp
    Tests/UiSmokeTests.cpp)
target_compile_definitions(AllyMagicMicTests PRIVATE JUCE_MODAL_LOOPS_PERMITTED=1)
target_link_libraries(AllyMagicMicTests
    PRIVATE AmmCore
    PRIVATE juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

# ----------------------------------------------------------------------------
# eSpeak NG for development builds: if ThirdParty/espeak-ng holds the engine (run Installer/fetch-espeak.ps1), copy it next
# to the built app and the tests so "espeak-ng/espeak-ng.exe" sits beside the executable, exactly as in the installer.
# ----------------------------------------------------------------------------
# The application no longer uses eSpeak NG, so it is not copied next to the app or the tests (tests that need it skip themselves).

set(AMM_PIPER_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/ThirdParty/piper")
if(EXISTS "${AMM_PIPER_SOURCE}/sherpa-onnx-offline-tts.exe" AND IS_DIRECTORY "${AMM_PIPER_SOURCE}/voices")
    # Only the application needs the voices (the tests build their own tiny fake voice folders), which also saves disk space.
    # Piper is packaged directly by Installer/AllyMagicMic.iss.
else()
    message(WARNING "Piper is not in ThirdParty/piper: Text to Voice will report that no voice could be loaded. See ThirdParty/piper/README.txt.")
endif()

set(AMM_TEST_SNAPSHOT_DIR "${CMAKE_BINARY_DIR}/snapshots")
if(UNIX AND NOT APPLE)
    find_program(AMM_XVFB xvfb-run)
endif()
if(AMM_XVFB AND NOT DEFINED ENV{DISPLAY})
    add_test(NAME AllyMagicMicTests
        COMMAND ${AMM_XVFB} -a $<TARGET_FILE:AllyMagicMicTests>)
else()
    add_test(NAME AllyMagicMicTests COMMAND AllyMagicMicTests)
endif()
set_tests_properties(AllyMagicMicTests PROPERTIES
    ENVIRONMENT "AMM_SNAPSHOT_DIR=${AMM_TEST_SNAPSHOT_DIR}")

# Packaging checks (Installer/): consistency of the installer script, notices and build script with the code.
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
    add_test(NAME PackagingChecks
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/Installer/check_packaging.py --root ${CMAKE_SOURCE_DIR})
    add_test(NAME PackagingChecksSelfTest
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/Installer/check_packaging.py --root ${CMAKE_SOURCE_DIR} --self-test)
endif()

