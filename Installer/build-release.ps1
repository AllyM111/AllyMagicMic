
<#
.SYNOPSIS
  Builds, tests, stages and packages Ally Magic Mic for Windows 10/11 x64.

.DESCRIPTION
  Uses Visual Studio 2026, stages Piper/Sherpa-ONNX and eSpeak NG,
  tests offline speech, and creates an Inno Setup installer.
#>

param(
    [string]$EspeakDir = "",
    [string]$PiperDir = "",
    [string]$LameDir = "",
    [string]$SqliteDir = "",
    [string]$CMakePath = "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe",
    [string]$IsccPath = "$env:ProgramFiles\Inno Setup 7\ISCC.exe",
    [string]$SignThumbprint = "",
    [string]$TimestampUrl = "http://timestamp.digicert.com",
    [switch]$SkipTests
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

function Invoke-Native {
    param(
        [string]$What,
        [scriptblock]$Command
    )

    & $Command

    if ($LASTEXITCODE -ne 0) {
        throw "$What failed with exit code $LASTEXITCODE"
    }
}

$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$build = Join-Path $root 'build-release'
$stage = Join-Path $build 'stage'
$out = Join-Path $build 'installer'

$exeName = 'Ally Magic Mic.exe'
$piperExeName = 'sherpa-onnx-offline-tts.exe'
$generator = 'Visual Studio 18 2026'

Write-Host "`n========================================" -ForegroundColor Cyan
Write-Host " ALLY MAGIC MIC RELEASE BUILD" -ForegroundColor Cyan
Write-Host " Visual Studio 2026 / Windows x64" -ForegroundColor Cyan
Write-Host "========================================`n" -ForegroundColor Cyan

# 1. Read application version
$cmakeText = Get-Content (Join-Path $root 'CMakeLists.txt') -Raw

if ($cmakeText -notmatch 'project\(AllyMagicMic VERSION (\d+\.\d+\.\d+)') {
    throw 'Could not read the version from CMakeLists.txt.'
}

$version = $Matches[1]
Write-Host "Application version: $version" -ForegroundColor Green

# 2. Set dependency directories
if (-not $EspeakDir) {
    $EspeakDir = Join-Path $root 'ThirdParty\espeak-ng'
}

if (-not $PiperDir) {
    $PiperDir = Join-Path $root 'ThirdParty\piper'
}

$voicesDir = Join-Path $PiperDir 'voices'

# 3. Verify required tools
if (-not (Test-Path -LiteralPath $CMakePath)) {
    throw "CMake was not found: $CMakePath"
}

if (-not (Test-Path -LiteralPath $IsccPath)) {
    throw "Inno Setup 7 compiler was not found: $IsccPath"
}

# 4. Verify eSpeak NG
$espeakExe = Join-Path $EspeakDir 'espeak-ng.exe'
$espeakData = Join-Path $EspeakDir 'espeak-ng-data'

if (-not (Test-Path $espeakExe)) {
    throw "eSpeak executable missing: $espeakExe"
}

if (-not (Test-Path $espeakData)) {
    throw "eSpeak data directory missing: $espeakData"
}

# 5. Verify Piper / Sherpa-ONNX
$piperExe = Join-Path $PiperDir $piperExeName

if (-not (Test-Path $piperExe)) {
    throw "Piper runtime missing: $piperExe"
}

if (-not (Test-Path $voicesDir)) {
    throw "Piper voices directory missing: $voicesDir"
}

foreach ($dll in @(
    'onnxruntime.dll',
    'onnxruntime_providers_shared.dll'
)) {
    if (-not (Test-Path (Join-Path $PiperDir $dll))) {
        throw "Required Piper DLL missing: $dll"
    }
}

# Find voice model directories, including one or more nested levels.
$voiceCandidates = @(
    Get-ChildItem -Path $voicesDir -Directory -Recurse
)

$validVoices = @()

foreach ($folder in $voiceCandidates) {
    $model = Get-ChildItem -Path $folder.FullName -Filter '*.onnx' -File |
        Select-Object -First 1

    $tokens = Join-Path $folder.FullName 'tokens.txt'
    $data = Join-Path $folder.FullName 'espeak-ng-data'

    if ($model -and (Test-Path $tokens) -and (Test-Path $data)) {
        $validVoices += [PSCustomObject]@{
            Folder = $folder.FullName
            Model = $model.FullName
            Tokens = $tokens
            Data = $data
        }
    }
}

if ($validVoices.Count -eq 0) {
    throw 'No usable Piper voices found. Each voice needs an ONNX model, tokens.txt and espeak-ng-data.'
}

Write-Host "Usable Piper voice folders: $($validVoices.Count)" -ForegroundColor Green

foreach ($voice in $validVoices) {
    Write-Host "  $($voice.Model)"
}

# 6. Verify SQLite amalgamation
$sqliteTarget = Join-Path $root 'ThirdParty\sqlite3'

if (-not (Test-Path (Join-Path $sqliteTarget 'sqlite3.c'))) {
    if (-not $SqliteDir) {
        throw 'SQLite amalgamation missing. Supply -SqliteDir.'
    }

    if (-not (Test-Path (Join-Path $SqliteDir 'sqlite3.c')) -or
        -not (Test-Path (Join-Path $SqliteDir 'sqlite3.h'))) {
        throw 'SqliteDir must contain sqlite3.c and sqlite3.h.'
    }

    New-Item -ItemType Directory -Force $sqliteTarget | Out-Null

    Copy-Item (Join-Path $SqliteDir 'sqlite3.c') $sqliteTarget
    Copy-Item (Join-Path $SqliteDir 'sqlite3.h') $sqliteTarget
}

# 7. Check cached CMake generator
$cacheFile = Join-Path $build 'CMakeCache.txt'

if (Test-Path $cacheFile) {
    $cacheText = Get-Content $cacheFile -Raw

    if ($cacheText -notmatch 'CMAKE_GENERATOR:INTERNAL=Visual Studio 18 2026') {
        Write-Host 'Removing old build cache with a different generator...' -ForegroundColor Yellow
        Remove-Item $build -Recurse -Force
    }
}

# 8. Configure and build using Visual Studio 2026
Write-Host "`nConfiguring Visual Studio 2026..." -ForegroundColor Cyan

Invoke-Native 'CMake configure' {
    & $CMakePath -S $root -B $build `
        -G 'Visual Studio 18 2026' `
        -A x64 `
        -T host=x64 `
        -DAMM_WARNINGS_AS_ERRORS=ON
}

Write-Host "`nBuilding Release..." -ForegroundColor Cyan

Invoke-Native 'CMake build' {
    & $CMakePath --build $build --config Release --parallel 2 -- /p:CL_MPCount=2
}

# 9. Run tests
if (-not $SkipTests) {
    Write-Host "`nRunning unit tests..." -ForegroundColor Cyan

    Invoke-Native 'Unit tests' {
        ctest --test-dir $build -C Release --output-on-failure
    }

    $packagingCheck = Join-Path $PSScriptRoot 'check_packaging.py'

    if (Test-Path $packagingCheck) {
        Invoke-Native 'Packaging checks' {
            python $packagingCheck --root $root --release
        }
    }
    else {
        throw "Packaging check script missing: $packagingCheck"
    }
}

# 10. Verify application executable
$builtExe = Join-Path $build "AllyMagicMic_artefacts\Release\$exeName"

if (-not (Test-Path $builtExe)) {
    throw "Release executable not found: $builtExe"
}

# 11. Prepare staging directories
Write-Host "`nPreparing installer files..." -ForegroundColor Cyan

if (Test-Path $stage) {
    Remove-Item $stage -Recurse -Force
}

New-Item -ItemType Directory -Force `
    $stage, `
    (Join-Path $stage 'piper'), `
    (Join-Path $stage 'piper\voices'), `
    (Join-Path $stage 'espeak-ng'), `
    $out | Out-Null

# Main application
Copy-Item $builtExe $stage

# Piper executable
Copy-Item $piperExe (Join-Path $stage 'piper')

# Piper runtime DLLs
Get-ChildItem -Path $PiperDir -Filter '*.dll' -File |
    ForEach-Object {
        Copy-Item $_.FullName (Join-Path $stage 'piper') -Force
    }

# All Piper voices
Copy-Item (Join-Path $voicesDir '*') `
    (Join-Path $stage 'piper\voices') -Recurse -Force

# eSpeak NG runtime
Copy-Item (Join-Path $EspeakDir '*') `
    (Join-Path $stage 'espeak-ng') -Recurse -Force

# Legal files
$notices = Join-Path $PSScriptRoot 'THIRD-PARTY-NOTICES.txt'
$eula = Join-Path $PSScriptRoot 'EULA.txt'

if (-not (Test-Path $notices)) {
    throw "Third-party notices missing: $notices"
}

if (-not (Test-Path $eula)) {
    throw "EULA missing: $eula"
}

Copy-Item $notices $stage
Copy-Item $eula $stage

# Optional LAME MP3 encoder
if ($LameDir) {
    if (-not (Test-Path (Join-Path $LameDir 'libmp3lame.dll'))) {
        throw "libmp3lame.dll not found in $LameDir"
    }

    $lameLicense = Get-ChildItem $LameDir -File |
        Where-Object { $_.Name -match '^(COPYING|LICENSE)' } |
        Select-Object -First 1

    if (-not $lameLicense) {
        throw "No licence file (COPYING or LICENSE*) in ${LameDir}: the LGPL text must ship with the library."
    }

    New-Item -ItemType Directory -Force (Join-Path $stage 'lame') | Out-Null
    Copy-Item (Join-Path $LameDir '*') (Join-Path $stage 'lame') -Recurse -Force
}
else {
    Write-Warning 'No LAME directory supplied. MP3 export may be unavailable; WAV export remains.'
}

# 12. Validate staged dependencies
$requiredFiles = @(
    $exeName,
    "piper\$piperExeName",
    'piper\onnxruntime.dll',
    'piper\onnxruntime_providers_shared.dll',
    'piper\voices',
    'espeak-ng\espeak-ng.exe',
    'espeak-ng\espeak-ng-data',
    'THIRD-PARTY-NOTICES.txt',
    'EULA.txt'
)

foreach ($required in $requiredFiles) {
    if (-not (Test-Path (Join-Path $stage $required))) {
        throw "Staging incomplete. Missing: $required"
    }
}

# 13. Test staged eSpeak NG
Write-Host "`nTesting staged eSpeak NG..." -ForegroundColor Cyan

$speech = & (Join-Path $stage 'espeak-ng\espeak-ng.exe') --voices 2>&1

if ($LASTEXITCODE -ne 0 -or -not ($speech | Select-String 'Pty')) {
    throw 'Staged eSpeak NG failed its voices test.'
}

Write-Host 'eSpeak NG test passed.' -ForegroundColor Green

# 14. Test actual Piper synthesis
Write-Host "`nTesting offline Piper speech synthesis..." -ForegroundColor Cyan

$stagedPiper = Join-Path $stage "piper\$piperExeName"
$testVoice = $validVoices[0]

# Find the matching staged model by its filename.
$stagedModel = Get-ChildItem -Path (Join-Path $stage 'piper\voices') `
    -Filter (Split-Path $testVoice.Model -Leaf) -File -Recurse |
    Select-Object -First 1

if (-not $stagedModel) {
    throw 'Could not find the test voice model in the staged installer files.'
}

$voiceFolder = $stagedModel.Directory.FullName
$stagedTokens = Join-Path $voiceFolder 'tokens.txt'
$stagedData = Join-Path $voiceFolder 'espeak-ng-data'
$testWav = Join-Path $build 'piper-offline-test.wav'

if (Test-Path $testWav) {
    Remove-Item $testWav -Force
}

$piperOutput = & $stagedPiper `
    "--vits-model=$($stagedModel.FullName)" `
    "--vits-tokens=$stagedTokens" `
    "--vits-data-dir=$stagedData" `
    '--vits-length-scale=1.000' `
    '--num-threads=2' `
    "--output-filename=$testWav" `
    'Ally Magic Mic offline speech test.' 2>&1

if ($LASTEXITCODE -ne 0) {
    $piperOutput | ForEach-Object { Write-Host $_ }
    throw 'Piper offline synthesis failed.'
}

if (-not (Test-Path $testWav)) {
    throw 'Piper did not create its test WAV file.'
}

if ((Get-Item $testWav).Length -lt 64) {
    throw 'Piper test WAV file is unexpectedly small.'
}

Write-Host 'Piper offline synthesis test passed.' -ForegroundColor Green

# 15. Optional signing
function Sign-File {
    param([string]$Path)

    if (-not $SignThumbprint) {
        return
    }

    Invoke-Native "Signing $Path" {
        signtool sign /sha1 $SignThumbprint /fd SHA256 /tr $TimestampUrl /td SHA256 $Path
    }
}

Sign-File (Join-Path $stage $exeName)

# 16. Build installer
Write-Host "`nCreating Inno Setup installer..." -ForegroundColor Cyan

$issFile = Join-Path $PSScriptRoot 'AllyMagicMic.iss'

if (-not (Test-Path $issFile)) {
    throw "Inno Setup script missing: $issFile"
}

Invoke-Native 'Inno Setup compiler' {
    & $IsccPath `
        "/DAppVersion=$version" `
        "/DStageDir=$stage" `
        "/DOutputDir=$out" `
        $issFile
}

# 17. Verify installer and calculate SHA-256
$setup = Join-Path $out "AllyMagicMic-$version-Setup.exe"

if (-not (Test-Path $setup)) {
    throw "Installer was not produced: $setup"
}

Sign-File $setup

$hash = (Get-FileHash $setup -Algorithm SHA256).Hash

"$hash  $(Split-Path $setup -Leaf)" |
    Set-Content (Join-Path $out "AllyMagicMic-$version-Setup.sha256")

Write-Host "`n========================================" -ForegroundColor Green
Write-Host " BUILD AND PACKAGING COMPLETED" -ForegroundColor Green
Write-Host "========================================" -ForegroundColor Green
Write-Host "Installer: $setup"
Write-Host "SHA-256: $hash"

if (-not $SignThumbprint) {
    Write-Warning 'Installer is unsigned. Consider code signing before public distribution.'
}

Write-Host "`nNext: test installation, uninstall and offline speech on a clean Windows machine."
