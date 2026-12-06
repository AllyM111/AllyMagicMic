<#
.SYNOPSIS
  Downloads Piper voices from the official sherpa-onnx "tts-models" release, unpacks them into ThirdParty\piper\voices
  and copies them next to the built app, so they show up in the Voice dropdown.

.EXAMPLE
  .\Installer\fetch-piper-voices.ps1
  .\Installer\fetch-piper-voices.ps1 -Voices en_US-ryan-medium,en_GB-alan-medium
#>
param(
    [string[]]$Voices = @(
        'en_US-ryan-low', 'en_US-ryan-medium', 'en_US-joe-medium', 'en_US-john-medium',
        'en_US-danny-low', 'en_US-norman-medium', 'en_US-bryce-medium', 'en_US-kusal-medium',
        'en_GB-alan-medium', 'en_GB-northern_english_male-medium',
        'en_US-lessac-medium', 'en_US-kathleen-low'
    )
)
$ErrorActionPreference = 'Stop'
$root   = Split-Path $PSScriptRoot -Parent
$dest   = Join-Path $root 'ThirdParty\piper\voices'
$built  = Join-Path $root 'build\AllyMagicMic_artefacts\Release\piper\voices'
$base   = 'https://github.com/k2-fsa/sherpa-onnx/releases/download/tts-models'
New-Item -ItemType Directory -Force $dest | Out-Null

# The built-in Windows "tar" cannot open .bz2 files, so use 7-Zip.
$sevenZip = @("$env:ProgramFiles\7-Zip\7z.exe", "${env:ProgramFiles(x86)}\7-Zip\7z.exe") | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $sevenZip) { throw 'Install 7-Zip first (https://www.7-zip.org), then run this again.' }

$work = Join-Path ([IO.Path]::GetTempPath()) ('amm-voices-' + [guid]::NewGuid())
New-Item -ItemType Directory -Force $work | Out-Null
$added = @(); $missing = @()
try {
    foreach ($v in $Voices) {
        $folder = "vits-piper-$v"
        if (Test-Path (Join-Path $dest "$folder\tokens.txt")) { Write-Host "already installed: $v"; continue }
        $file = Join-Path $work "$folder.tar.bz2"
        try { Invoke-WebRequest -Uri "$base/$folder.tar.bz2" -OutFile $file -UseBasicParsing -ErrorAction Stop }
        catch { Write-Host "NOT FOUND on the release page: $v"; $missing += $v; continue }
        & $sevenZip x -y "-o$work" $file | Out-Null            # .tar.bz2 -> .tar
        & $sevenZip x -y "-o$dest" (Join-Path $work "$folder.tar") | Out-Null   # .tar -> voice folder
        if (Test-Path (Join-Path $dest "$folder\tokens.txt")) { Write-Host "ADDED: $v"; $added += $v }
        else { Write-Host "FAILED to unpack: $v"; $missing += $v }
    }
} finally { Remove-Item $work -Recurse -Force -ErrorAction SilentlyContinue }

if (Test-Path (Split-Path $built -Parent)) {
    New-Item -ItemType Directory -Force $built | Out-Null
    Copy-Item (Join-Path $dest '*') $built -Recurse -Force
    Write-Host "Copied the voices next to the built app."
}
Write-Host ""; Write-Host "Added: $($added -join ', ')"; if ($missing) { Write-Host "Not added: $($missing -join ', ')" }
Write-Host "Close Ally Magic Mic and open it again to see the new voices."
