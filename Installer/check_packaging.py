#!/usr/bin/env python3
"""Consistency checks for the Windows packaging files. Runs anywhere (no Windows, no Inno Setup needed).

It cannot prove the installer works; it proves the pieces agree with each other and with the code, so that a mistake such as a
version that differs between CMake and the installer, or an installer that puts the speech engine where the app does not look,
is caught before anyone builds on Windows.

  check_packaging.py --root <repo>             normal checks (TODO-RELEASE markers are reported, not failures)
  check_packaging.py --root <repo> --release   also fails while any TODO-RELEASE marker remains
  check_packaging.py --root <repo> --self-test deliberately breaks copies of the files and checks that every break is caught
"""
import argparse
import re
import shutil
import sys
import tempfile
from pathlib import Path

GUID = re.compile(r"^\{\{[0-9A-F]{8}-[0-9A-F]{4}-[0-9A-F]{4}-[0-9A-F]{4}-[0-9A-F]{12}\}$")


def read(path: Path) -> str:
    return path.read_text(encoding="utf-8", errors="replace")


def check(root: Path, release: bool = False):
    """Returns (errors, notes)."""
    errors, notes = [], []

    def need(cond, msg):
        if not cond:
            errors.append(msg)

    inst = root / "Installer"
    files = {n: inst / n for n in ("AllyMagicMic.iss", "build-release.ps1", "THIRD-PARTY-NOTICES.txt", "EULA.txt", "README.md")}
    for name, p in files.items():
        need(p.is_file(), f"Installer/{name} is missing")
    if errors:
        return errors, notes

    iss, ps1, notices = read(files["AllyMagicMic.iss"]), read(files["build-release.ps1"]), read(files["THIRD-PARTY-NOTICES.txt"])
    cmake = read(root / "CMakeLists.txt")
    speech = read(root / "Source" / "Speech" / "SpeechEngine.cpp")
    settings = read(root / "Source" / "Settings" / "AppSettings.cpp")
    licensing = read(root / "Documentation" / "LICENSING.md")

    # ---- version: CMake is the single source of truth
    m = re.search(r"project\(AllyMagicMic VERSION (\d+\.\d+\.\d+)", cmake)
    need(m, "CMakeLists.txt: cannot read the project version")
    cmake_version = m.group(1) if m else None
    d = re.search(r'#define AppVersion "(\d+\.\d+\.\d+)"', iss)
    need(d, "AllyMagicMic.iss: no default AppVersion")
    if d and cmake_version:
        need(d.group(1) == cmake_version, f"Version mismatch: CMake {cmake_version} but the installer default is {d.group(1)}")
    need("project\\(AllyMagicMic VERSION" in ps1, "build-release.ps1 must read the version from CMakeLists.txt")

    # ---- installer identity
    a = re.search(r"^AppId=(\{\{[^}\n]+\})", iss, re.M)
    need(a and GUID.match(a.group(1)), "AllyMagicMic.iss: AppId is not a valid GUID")
    need(re.search(r'^#define AppExe "Ally Magic Mic\.exe"', iss, re.M), 'AllyMagicMic.iss: AppExe must be "Ally Magic Mic.exe"')
    need('PRODUCT_NAME "Ally Magic Mic"' in cmake, "CMakeLists.txt: the app's product name no longer matches the installer's AppExe")
    need("ArchitecturesInstallIn64BitMode=x64" in iss and "MinVersion=10.0" in iss, "AllyMagicMic.iss: must install as 64-bit on Windows 10 or newer")
    need("StageDir" in iss and "#error" in iss, "AllyMagicMic.iss: must stop when StageDir is not given")

    # ---- the speech engine must be installed where the app looks for it
    folder = re.search(r'dirs\.add \(appDir\.getChildFile \("([^"]+)"\)\);\s*// packaged layout', speech)
    need(folder, "SpeechEngine.cpp: cannot find where the app looks for the engine")
    if folder:
        f = folder.group(1)
        need(f'DestDir: "{{app}}\\{f}"' in iss, f'AllyMagicMic.iss: the speech engine must be installed in "{{app}}\\{f}", the folder the app searches')
        need(f"'{f}\\espeak-ng.exe'" in ps1 and f"'{f}\\espeak-ng-data'" in ps1, "build-release.ps1: must check the staged engine and its data")
        need(f"{f}\\*" in iss, "AllyMagicMic.iss: must copy the whole engine folder")
    need('"espeak-ng.exe"' in speech, "SpeechEngine.cpp: the Windows engine file name changed")

    # ---- data the installer's uninstaller offers to delete is where the app writes it
    comp = re.search(r'getChildFile \("([^"]+)"\)\s*\.getChildFile \("([^"]+)"\);', settings)
    need(comp, "AppSettings.cpp: cannot read the data folder")
    if comp:
        need(f"{{userappdata}}\\{comp.group(1)}\\{comp.group(2)}" in iss, "AllyMagicMic.iss: the uninstaller points at a different data folder than the app uses")
    need("Documents" in iss and "NOT deleted" in iss, "AllyMagicMic.iss: the uninstaller must say recordings in Documents are kept")
    need("DelTree" in iss and "mbConfirmation" in iss and "MB_DEFBUTTON2" in iss, "AllyMagicMic.iss: deleting user data must be asked, defaulting to No")

    # ---- every file the installer takes comes from the staging folder, and the script stages each of them
    sources = re.findall(r'^Source: "([^"]+)"', iss, re.M)
    need(len(sources) >= 3, "AllyMagicMic.iss: expected the app, the engine folder and the notices")
    for s in sources:
        need(s.startswith("{#StageDir}\\"), f"AllyMagicMic.iss: {s} does not come from the staging folder")
    need("THIRD-PARTY-NOTICES.txt" in ps1, "build-release.ps1 does not stage the notices")
    need("InfoBeforeFile" in iss, "AllyMagicMic.iss: the notices should be shown before installing")

    # ---- script safety
    need("$ErrorActionPreference = 'Stop'" in ps1 and "LASTEXITCODE" in ps1, "build-release.ps1: must stop on errors and check native exit codes")
    need("-not $SkipTests" in ps1 and "ctest" in ps1, "build-release.ps1: tests must run before packaging")
    need("--release" in ps1, "build-release.ps1: must run this checker in --release mode")
    need("NOT signed" in ps1, "build-release.ps1: must warn when the installer is unsigned")

    # ---- build configuration
    need("CMAKE_MSVC_RUNTIME_LIBRARY" in cmake and "AMM_STATIC_MSVC_RUNTIME" in cmake, "CMakeLists.txt: the static runtime setting is missing")
    need("ThirdParty/sqlite3/sqlite3.c" in cmake, "CMakeLists.txt: the SQLite amalgamation path changed")
    need("ThirdParty\\sqlite3" in ps1, "build-release.ps1: SQLite path does not match CMakeLists.txt")

    # ---- notices cover every component in the licensing table
    for comp_name in ("JUCE", "eSpeak NG", "SQLite"):
        need(comp_name in licensing, f"LICENSING.md no longer mentions {comp_name}")
        need(comp_name in notices, f"THIRD-PARTY-NOTICES.txt does not mention {comp_name}")
    need("GPL" in notices and "separate program" in notices, "THIRD-PARTY-NOTICES.txt: the eSpeak NG licence and how it is used must be stated")
    # ---- licence agreement page
    need("LicenseFile={#StageDir}\\EULA.txt" in iss, "AllyMagicMic.iss: the installer must show EULA.txt as its licence page")
    need("EULA.txt" in ps1, "build-release.ps1: EULA.txt is not staged or checked")
    need("%APPDATA%\\AllyCyberDev\\AllyMagicMic" in read(files["EULA.txt"]), "EULA.txt: the privacy section must name the folder the app really writes to")

    # ---- MP3 (LAME): shipped as a separate DLL, in the folder the app looks in
    need("LAME" in licensing and "LAME" in notices, "LICENSING.md and THIRD-PARTY-NOTICES.txt must both cover LAME")
    need(re.search(r"^LAME \(", notices, re.M) is not None, "THIRD-PARTY-NOTICES.txt: the LAME section (a heading starting with \"LAME (\") is missing")
    need("LGPL" in notices and "replace" in notices, "THIRD-PARTY-NOTICES.txt: the LAME licence and the right to replace the DLL must be stated")
    need('DestDir: "{app}\\lame"' in iss, "AllyMagicMic.iss: the lame folder is not installed")
    need("skipifsourcedoesntexist" in iss, "AllyMagicMic.iss: the lame folder must be optional (a release can be built without MP3)")
    need("-LameDir" in ps1 or "$LameDir" in ps1, "build-release.ps1: no -LameDir option")
    mp3src = read(root / "Source" / "Audio" / "Mp3Encoder.cpp")
    need('getChildFile ("lame")' in mp3src and "libmp3lame.dll" in mp3src, "Mp3Encoder.cpp: the app no longer looks in lame/libmp3lame.dll, which is where the installer puts it")
    need("dlopen" in mp3src or "DynamicLibrary" in mp3src, "Mp3Encoder.cpp: LAME must be loaded at run time, not linked")
    need("lame" not in cmake.lower(), "CMakeLists.txt must not link LAME: it is loaded at run time from a separate DLL")

    # ---- release blockers are reported
    todos = [(n, i + 1, line.strip()) for n, p in files.items() for i, line in enumerate(read(p).splitlines()) if "TODO-RELEASE" in line]
    for n, line_no, text in todos:
        notes.append(f"release blocker {n}:{line_no}: {text[:110]}")
        if release:
            errors.append(f"TODO-RELEASE still open in {n}:{line_no}")
    return errors, notes


def self_test(root: Path) -> int:
    """Each mutation must make the checker fail; an untouched copy must pass."""
    mutations = [
        ("CMakeLists.txt", "VERSION 0.2.0", "VERSION 0.3.0", "version mismatch"),
        ("Installer/AllyMagicMic.iss", 'DestDir: "{app}\\espeak-ng"', 'DestDir: "{app}\\speech"', "engine folder"),
        ("Installer/AllyMagicMic.iss", "{userappdata}\\AllyCyberDev\\AllyMagicMic", "{userappdata}\\Other\\AllyMagicMic", "data folder"),
        ("Installer/AllyMagicMic.iss", "MB_DEFBUTTON2", "MB_DEFBUTTON1", "delete data default"),
        ("Installer/AllyMagicMic.iss", "{CCCB7789-A45E-4C32-B515-8A759A8E228F}", "{not-a-guid}", "app id"),
        ("Installer/build-release.ps1", "-not $SkipTests", "$true", "tests skipped"),
        ("Installer/build-release.ps1", "$ErrorActionPreference = 'Stop'", "", "no stop on error"),
        ("Installer/THIRD-PARTY-NOTICES.txt", "SQLite", "Database", "missing component"),
        ("Source/Speech/SpeechEngine.cpp", 'appDir.getChildFile ("espeak-ng")', 'appDir.getChildFile ("speech")', "app looks elsewhere"),
        ("Installer/AllyMagicMic.iss", 'DestDir: "{app}\\lame"', 'DestDir: "{app}\\mp3"', "lame folder"),
        ("Installer/AllyMagicMic.iss", "skipifsourcedoesntexist", "", "lame mandatory"),
        ("Installer/THIRD-PARTY-NOTICES.txt", "LAME (MP3", "Encoder (MP3", "lame notice"),
        ("Installer/AllyMagicMic.iss", "LicenseFile=", "LicenseNone=", "no agreement page"),
        ("Installer/EULA.txt", "%APPDATA%\\AllyCyberDev\\AllyMagicMic", "somewhere", "eula wrong folder"),
        ("Source/Audio/Mp3Encoder.cpp", 'getChildFile ("lame")', 'getChildFile ("mp3")', "app looks elsewhere for lame"),
    ]
    failures = 0
    with tempfile.TemporaryDirectory() as tmp:
        base = Path(tmp) / "base"
        for rel in ("CMakeLists.txt", "Installer", "Source/Speech/SpeechEngine.cpp", "Source/Settings/AppSettings.cpp",
                    "Source/App/MainComponent.cpp", "Source/Audio/Mp3Encoder.cpp", "Documentation/LICENSING.md"):
            src, dst = root / rel, base / rel
            dst.parent.mkdir(parents=True, exist_ok=True)
            if src.is_dir():
                shutil.copytree(src, dst)
            else:
                shutil.copy(src, dst)
        errors, _ = check(base)
        if errors:
            print("untouched copy should pass but fails:", errors)
            failures += 1
        for rel, old, new, label in mutations:
            work = Path(tmp) / label.replace(" ", "_")
            shutil.copytree(base, work)
            p = work / rel
            text = read(p)
            if old not in text:
                print(f"self-test setup problem: '{old}' not found in {rel} ({label})")
                failures += 1
                continue
            p.write_text(text.replace(old, new, 1), encoding="utf-8")
            errors, _ = check(work)
            if not errors:
                print(f"NOT CAUGHT: {label}")
                failures += 1
            else:
                print(f"caught: {label}")
        # --release must fail while markers remain, and pass the markers-only case otherwise
        errors, notes = check(base, release=True)
        if notes and not errors:
            print("NOT CAUGHT: release mode ignores TODO-RELEASE")
            failures += 1
        elif notes:
            print("caught: release mode blocks on TODO-RELEASE")
    print("self-test:", "FAILED" if failures else "ok")
    return 1 if failures else 0


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", required=True)
    ap.add_argument("--release", action="store_true")
    ap.add_argument("--self-test", action="store_true")
    args = ap.parse_args()
    root = Path(args.root)
    if args.self_test:
        return self_test(root)
    errors, notes = check(root, args.release)
    for n in notes:
        print("note:", n)
    for e in errors:
        print("ERROR:", e)
    print("packaging checks:", "FAILED" if errors else "ok", f"({len(notes)} release blocker(s) open)")
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
