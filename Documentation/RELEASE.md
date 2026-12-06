# Releasing Ally Magic Mic for Windows

**Nothing in this file has been done yet.** The packaging files were written and cross-checked on Linux (`Installer/check_packaging.py`, run by ctest). They have never been run on Windows: not the MSVC build, not `build-release.ps1`, not Inno Setup, not the installer.

## 0. Decisions
**Decided (recorded here, still your responsibility to carry out):** JUCE commercial licence (buy it and confirm it covers this product, then remove that marker in the notices); version stays 0.2.0; the installer shows `Installer/EULA.txt` as its agreement page; first release unsigned.
**EULA.txt is a plain-English draft written by Claude, not legal advice.** Have a lawyer review it, and fill in the seller's legal name, contact email and governing law (two open markers).
**Still open and only you can close:** eSpeak NG build, version, licence file and source link; LAME DLL, version, licence file and source link; the two EULA fields; the JUCE licence confirmation. `build-release.ps1` refuses to build while any marker remains.

Original list, for reference:
1. **JUCE licence.** AGPLv3 means publishing the app's full source to every user; closed source needs a JUCE commercial licence. Write the choice into `Installer/THIRD-PARTY-NOTICES.txt`.
2. **eSpeak NG.** Pick the Windows build to bundle, put its licence file in the `espeak-ng` folder, and write the exact version and a source link into the notices. The app runs it as a separate program; have that confirmed for your distribution.
3. **Your own licence / terms of use** for the app. None is written here and none was invented.
4. **Version number.** It lives only in `CMakeLists.txt` (`project(AllyMagicMic VERSION ...)`); the script and the installer follow it.
5. **Code signing.** Without a certificate Windows SmartScreen warns people. The script signs when you pass `-SignThumbprint`.
6. **Distribution:** direct download (this installer) or Microsoft Store (needs an MSIX package; not written).

## 1. Tools on the Windows build machine
Visual Studio 2022 (Desktop development with C++), CMake 3.22+, Python 3 (`python` on the path), Inno Setup 6.3+, optionally `signtool` (Windows SDK).
Dependencies to download: a Windows build of eSpeak NG (folder with `espeak-ng.exe`, `espeak-ng-data` and any DLLs it needs) and the SQLite amalgamation (`sqlite3.c`, `sqlite3.h`).

## 2. Build
```powershell
.\Installer\build-release.ps1 -EspeakDir C:\deps\espeak-ng -SqliteDir C:\deps\sqlite-amalgamation
```
The script stops at the first failure: build with warnings as errors, the unit tests, the packaging checks in `--release` mode (fails while any open release marker remains), staging, a check that the staged eSpeak NG really lists voices, the installer, an optional signature, and a SHA-256 file.
Expect to fix small things the first time: MSVC may report warnings the Linux compiler did not (the build treats them as errors), and the static-runtime setting (`AMM_STATIC_MSVC_RUNTIME`) was never built.

## 3. Test on a clean machine (a fresh Windows 10/11 VM or a computer that has never had a developer tool on it)
- [ ] Installer runs, shows the notices, installs to Program Files, creates the Start-menu entry (and the desktop one when ticked)
- [ ] App starts with **no Visual C++ Redistributable installed**
- [ ] Text to Voice finds the speech engine (the page does not say "engine missing") and speaks
- [ ] Windows SmartScreen / antivirus behaviour (signed and unsigned)
- [ ] Microphone permission prompt appears and works (Windows privacy settings: microphone access for desktop apps)
- [ ] Live Microphone, Voice Changer recording and playback on real hardware (never done); listen to every preset and to a spoken sample; check latency; try a headset and a USB microphone; unplug a device while the app is running
- [ ] Settings: change the audio device, sample rate and buffer size; restart; the choice is restored; remove the saved device and start again
- [ ] Projects: create, save into a project, delete a project and a file (Windows recycle bin), restore; recordings folder on another drive
- [ ] Crash recovery: end the process in Task Manager while the Audio Editor has unsaved edits; restart; My Projects offers the session
- [ ] Upgrade: install the next version over this one; settings, voices and projects survive
- [ ] Uninstall: the app and the engine folder are removed; settings are removed only when you answer Yes; recordings and projects are never removed
- [ ] High-DPI display and 125 % / 150 % scaling; keyboard-only use; a screen reader

## 4. Publish
Upload the installer and its `.sha256` file together. Keep the exact source and the build instructions for the version you published (needed if you choose AGPLv3, and for the eSpeak NG source offer).

## What the automated checks cover (and do not)
`Installer/check_packaging.py` checks: version agreement between CMake and the installer; the installer's identity (GUID, 64-bit, Windows 10+); that the engine is installed in the folder the app searches; that the uninstaller points at the folder the app writes its data to and asks before deleting it (default No); that every installed file comes from the staging folder; that the build script stops on errors, runs the tests and warns when unsigned; that the notices cover JUCE, eSpeak NG and SQLite. A self-test breaks copies of the files nine ways and confirms each is caught.
They do **not** check that Inno Setup accepts the script, that PowerShell runs it, that eSpeak NG works when installed to Program Files, or anything about the installed app.
