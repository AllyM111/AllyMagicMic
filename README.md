# Ally Magic Mic

Offline voice production studio for Windows: script-to-speech, voice changer, live microphone processing,
audio editor and a cinematic "Warrior Narrator" preset. C++17 · JUCE 8 · CMake · SQLite. No cloud, no generative AI.

**Current state: Milestone 2 of 8 complete, plus Phase 3 (Voice Effects & Sound Design) the Live Microphone studio, Text to Voice, the Audio Editor, the Voice Library, My Projects and Settings**: app shell and dashboard (M1) plus the **Voice Changer** (record or import, six presets with
intensity, A/B listening, WAV save and export) and a nine-effect chain (pitch/formant, EQ, noise reduction, gate, compressor,
distortion, chorus, delay, reverb) with per-effect bypass, solo, reset, reorder, auto preview and sixteen presets.
The **Live Microphone** page applies the effects chain to your microphone in real time (meters, scope, headphone monitoring with a feedback guard, mute, recording processed and unprocessed takes).
The **Text to Voice** page speaks a script with the offline eSpeak NG engine (voice, speed, pitch, volume, pauses, per-paragraph voices) and saves WAV. eSpeak NG is robotic and must be installed or bundled next to the app.
The **Audio Editor** opens a recording, lets you select, cut, trim, fade, change volume, normalise, reverse, run a voice effect on a selection, undo everything, and save a new file (the original is never changed).
The **Voice Library** holds the 16 built-in voices and the ones you save: search, favourites, a short preview, one click to use a voice in the Voice Changer or the Live Microphone, backup and restore.
**My Projects** keeps related recordings in a folder per project; the open project is where every studio saves, and an unsaved Audio Editor session is offered back after an unexpected exit.
**Settings** holds the audio device (driver, microphone, speakers, sample rate, buffer size), the recordings and projects folders, the start-up page, how often the Audio Editor writes recovery copies, a live audio-load meter and voice backup. There is no theme or language setting yet.
Windows packaging files (`Installer/`, `Documentation/RELEASE.md`) are written but have never been run on Windows.
Pages for later milestones say "not available yet" instead of pretending to work. See `Documentation/STATUS.md`, which also lists what
has **not** been verified (notably: nobody has listened to the output, and there is no Windows build yet).

## Build (Windows 10/11, x64)

Requirements: Visual Studio 2022 (Desktop development with C++), CMake 3.22+, Git.

```powershell
git clone <your repo> AllyMagicMic ; cd AllyMagicMic
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
.\build\AllyMagicMic_artefacts\Release\"Ally Magic Mic.exe"
```

First configure downloads JUCE 8.0.8 (or place a copy in `ThirdParty/JUCE` for offline builds).

SQLite on Windows: download the official amalgamation from sqlite.org and put `sqlite3.c` and `sqlite3.h` in `ThirdParty/sqlite3/` (this path is written but has not been built; Linux uses the system SQLite).

## Build (Linux, for development / CI)

```bash
sudo apt install build-essential cmake ninja-build libasound2-dev libfreetype-dev libfontconfig1-dev \
  libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libgl1-mesa-dev xvfb libsqlite3-dev
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure     # uses xvfb-run automatically when there is no display
```

Test snapshots of every page are written to `build/snapshots/`.

## Layout

```
CMakeLists.txt          AmmCore (static lib) + app + test runner
Source/App/             Navigation model, MainComponent, MainWindow
Source/UI/              Theme, look-and-feel, icons, sidebar, top bar, dashboard, Voice Changer page, waveform, meter
Source/Storage/         SQLite wrapper and schema migrations
Source/Library/         EffectsJson, PresetStore (your voices, favourites, backup)
Source/Projects/        ProjectStore (projects and their folders), RecoveryStore (editor crash recovery)
Source/Audio/           AudioDeviceService (device status, hot-plug), ClipIO (WAV import/export)
Source/Effects/         EffectsSettings, EffectProcessors, PitchFormantShifter, VoicePreset, VoiceProcessor (offline chain)
Source/Recording/       Recorder (lock-free capture to 24-bit WAV)
Source/Playback/        ClipPlayer
Source/Settings/        AppSettings (persistent, write-through)
Source/Main.cpp         Application entry point
Tests/                  juce::UnitTest suites (navigation, settings, devices, UI render)
Installer/ Assets/ Resources/ Documentation/
```

MP3 export loads LAME at run time from a separate library (see `Documentation/LICENSING.md`).

Recordings and saved results go to `Documents/Ally Magic Mic/Recordings` by default.

## Read this before selling it

JUCE is AGPLv3 or commercial; eSpeak NG is GPLv3; LAME is LGPL. A closed-source commercial release needs a
JUCE commercial licence and a decision on the speech engine. Details: `Documentation/LICENSING.md`.
