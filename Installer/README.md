# Windows packaging

| File | What it is |
|---|---|
| `AllyMagicMic.iss` | Inno Setup 6.3+ script: installs the app and the speech engine folder, shortcuts, uninstaller (asks before deleting your settings; never deletes recordings or projects) |
| `build-release.ps1` | One command: build, test, stage, check, package, optionally sign, SHA-256 |
| `THIRD-PARTY-NOTICES.txt` | Shown in the installer and installed next to the app. Has open release markers (licence choice, eSpeak NG version and source link) that must be filled in before publishing |
| `check_packaging.py` | Runs on any computer (also under ctest): checks that these files agree with the code and with each other |

**Status:** written and cross-checked on Linux only. Nothing here has been run on Windows: not the MSVC build, not the script, not the installer.
See `Documentation/RELEASE.md` for the steps and the checklist.

## eSpeak NG for development and release builds

Run `Installer\fetch-espeak.ps1 -MsiPath <espeak-ng.msi> -ExpectedSha256 <hash>` once. It verifies the package hash, unpacks it
without administrator rights, and fills `ThirdParty\espeak-ng` (engine, `espeak-ng-data`, DLLs). CMake then copies that folder to
`espeak-ng\` beside `Ally Magic Mic.exe` and the test executable, and `build-release.ps1` uses it by default (override with `-EspeakDir`).
