# Licensing: decisions needed before commercial distribution

This is engineering guidance, not legal advice. Have the final choices reviewed before release.

| Component | Licence | What it means for a commercial, closed-source Windows app |
|---|---|---|
| **JUCE 8** | AGPLv3 *or* paid commercial licence | Under AGPLv3 you must publish your full source to every user. For closed source you need a JUCE commercial licence (check current tiers and revenue limits on juce.com). Free tiers may require the JUCE splash screen. **Decide this first.** |
| **eSpeak NG** (used since M5) | GPLv3 | Bundling it means GPLv3 obligations for that component (ship licence text, offer its source). **The app runs it as a separate executable and does not link it**, which is the design choice that keeps it separable; have a lawyer confirm this for your distribution. Voice quality is robotic and should be described that way. |
| **Windows SAPI / OneCore voices** (alternative) | Part of Windows | No licence burden, better voices on Windows 10/11, but availability depends on what the user has installed. **Not implemented yet** (cannot be tested on Linux); the `SpeechEngine` interface is ready for it. |
| **LAME** (MP3 export, implemented) | LGPL | **Not linked.** The app loads `libmp3lame.dll` at run time from the `lame` folder next to the program (`Source/Audio/Mp3Encoder.cpp`), so the user can swap it. Ship its LGPL text in that folder and name the version and source link in the notices. LAME publishes source only: you build the Windows DLL or take it from a source you trust (`build-release.ps1 -LameDir`). Without the DLL the app still works; MP3 is switched off and says why. Have a lawyer confirm this for your distribution. |
| **SQLite** (used since the Voice Library / Projects milestone) | Public domain | No obligation. On Linux the build uses the system library. For Windows put the official `sqlite3.c` / `sqlite3.h` amalgamation in `ThirdParty/sqlite3/` and CMake compiles it into the app (this path has not been built or tested). |
| ALSA etc. | Linux dev only | Not shipped on Windows. |

The installer shows `Installer/THIRD-PARTY-NOTICES.txt`, which still has open markers for the JUCE licence choice and the eSpeak NG version and source link. `Documentation/RELEASE.md` lists the decisions.

Fonts: the app uses the system font; none are bundled. Icons are drawn in code (original).
