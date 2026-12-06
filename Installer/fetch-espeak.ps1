<#
.SYNOPSIS
  Puts a verified Windows build of eSpeak NG into ThirdParty\espeak-ng (engine, espeak-ng-data and runtime DLLs).

.DESCRIPTION
  Uses the official installer package published on https://github.com/espeak-ng/espeak-ng/releases (GPL-3.0).
  The package is NOT trusted until its SHA-256 matches the value you pass in -ExpectedSha256. Take that value from a
  source you trust (for example, compute it yourself on a copy you downloaded and checked on the release page). If the
  hash does not match, nothing is extracted. The MSI is unpacked as an "administrative image" (msiexec /a), which needs
  no administrator rights and does not install anything on this PC.

.EXAMPLE
  .\Installer\fetch-espeak.ps1 -MsiPath C:\Downloads\espeak-ng.msi -ExpectedSha256 <64 hex characters>
  .\Installer\fetch-espeak.ps1 -Url <release asset url> -ExpectedSha256 <64 hex characters>
#>
param(
    [Parameter(Mandatory = $true)][ValidatePattern('^[0-9a-fA-F]{64}$')][string]$ExpectedSha256,
    [string]$MsiPath,
    [string]$Url
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$target = Join-Path $root 'ThirdParty\espeak-ng'
$work = Join-Path ([IO.Path]::GetTempPath()) ('amm-espeak-' + [guid]::NewGuid())
New-Item -ItemType Directory -Force $work | Out-Null
try {
    if (-not $MsiPath) {
        if (-not $Url) { throw 'Give -MsiPath (a file you downloaded) or -Url (the espeak-ng .msi asset on the official GitHub release page).' }
        if ($Url -notmatch '^https://github\.com/espeak-ng/espeak-ng/releases/') { throw 'Only https://github.com/espeak-ng/espeak-ng/releases/ downloads are accepted.' }
        $MsiPath = Join-Path $work 'espeak-ng.msi'
        Invoke-WebRequest -Uri $Url -OutFile $MsiPath -UseBasicParsing
    }
    $actual = (Get-FileHash -Algorithm SHA256 -Path $MsiPath).Hash
    if ($actual -ine $ExpectedSha256) { throw "SHA-256 mismatch. Expected $ExpectedSha256 but the file is $actual. Nothing was extracted." }
    Write-Host "SHA-256 verified: $actual"

    $image = Join-Path $work 'image'
    $p = Start-Process msiexec.exe -ArgumentList @('/a', "`"$MsiPath`"", '/qn', "TARGETDIR=`"$image`"") -Wait -PassThru
    if ($p.ExitCode -ne 0) { throw "msiexec could not unpack the package (exit code $($p.ExitCode))." }

    $exe = Get-ChildItem $image -Recurse -Filter 'espeak-ng.exe' | Select-Object -First 1
    if (-not $exe) { throw 'espeak-ng.exe was not found in the package.' }
    $src = $exe.Directory.FullName
    if (-not (Test-Path (Join-Path $src 'espeak-ng-data'))) { throw 'espeak-ng-data was not found next to espeak-ng.exe in the package.' }

    if (Test-Path $target) { Remove-Item $target -Recurse -Force }
    New-Item -ItemType Directory -Force $target | Out-Null
    Copy-Item (Join-Path $src '*') $target -Recurse

    # Prove it works from the final location (a path with spaces is fine), without admin rights.
    $voices = & (Join-Path $target 'espeak-ng.exe') "--path=$target" --voices 2>&1
    if ($LASTEXITCODE -ne 0 -or -not ($voices | Select-String 'Pty')) { throw 'The unpacked eSpeak NG did not list voices: a DLL or the data folder is missing.' }
    $wav = Join-Path $work 'check.wav'
    & (Join-Path $target 'espeak-ng.exe') "--path=$target" -w $wav 'Ally Magic Mic speech check' 2>&1 | Out-Null
    if (-not (Test-Path $wav) -or (Get-Item $wav).Length -lt 1000) { throw 'The unpacked eSpeak NG did not produce audio.' }
    Write-Host "eSpeak NG is ready in $target"
    Get-ChildItem $target | Select-Object -ExpandProperty Name
} finally {
    Remove-Item $work -Recurse -Force -ErrorAction SilentlyContinue
}
