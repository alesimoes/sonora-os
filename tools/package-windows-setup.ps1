# Sonora Setup for Windows: stages the VST3 bundles (package-plugins.ps1
# -StageDir, static C runtime) and runs Inno Setup's ISCC on
# packaging\windows\sonora.iss. Produces dist\sonora-setup-<version>-windows-x64.exe
# and its .sha256 (ADR-0342). Windows PowerShell 5.1.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\package-windows-setup.ps1 [-OutDir dist] [-SkipPlugins]
#
# Needs Visual Studio 2022 Build Tools (package-plugins.ps1) and Inno Setup 6.3+
# (ISCC.exe on PATH, or SONORA_ISCC, or the default install folder).
# -SkipPlugins reuses an existing stage (build-windows-setup\stage\vst3).
# Signing: only when SONORA_SIGNTOOL_COMMAND is set (a CI secret; a command with
# $f for the file, e.g. signtool sign ... $f). It is never stored in the repo.
param(
    [string]$OutDir = '',
    [switch]$SkipPlugins
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root
if (-not $OutDir) { $OutDir = Join-Path $root 'dist' }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$OutDir = (Resolve-Path $OutDir).Path

# The same rule as tools/package.sh and package-plugins.ps1.
$version = $env:SONORA_VERSION
if (-not $version) {
    $d = (& git describe --tags --always 2>$null)
    if ($d -match '^v?[0-9]') {
        $version = $d -replace '^v', ''
    } else {
        $n = (& git rev-list --count HEAD 2>$null)
        $version = "0.0.0-$n-g$d"
    }
}
# The file version needs four numbers: X.Y.Z from the front of the text.
if ($version -match '^([0-9]+)\.([0-9]+)\.([0-9]+)') {
    $versionNum = "$($Matches[1]).$($Matches[2]).$($Matches[3]).0"
} else {
    throw "version '$version' does not start with X.Y.Z"
}

$stageDir = Join-Path $root 'build-windows-setup\stage'
if (-not $SkipPlugins) {
    $env:SONORA_VERSION = $version
    & powershell.exe -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot 'package-plugins.ps1') -OutDir $OutDir -StageDir $stageDir
    if ($LASTEXITCODE -ne 0) { throw "package-plugins.ps1 failed (exit $LASTEXITCODE)" }
}
$bundles = @(Get-ChildItem -Path (Join-Path $stageDir 'vst3') -Directory -Filter '*.vst3' -ErrorAction SilentlyContinue)
if ($bundles.Count -eq 0) { throw "no VST3 bundles staged in $stageDir\vst3" }

$iscc = $env:SONORA_ISCC
if (-not $iscc) {
    $cmd = Get-Command ISCC.exe -ErrorAction SilentlyContinue
    if ($cmd) { $iscc = $cmd.Source }
}
if (-not $iscc) {
    foreach ($dir in @(${env:ProgramFiles(x86)}, $env:ProgramFiles, $env:LOCALAPPDATA)) {
        if (-not $dir) { continue }
        $c = Join-Path $dir 'Inno Setup 6\ISCC.exe'
        if (Test-Path $c) { $iscc = $c; break }
    }
}
if (-not $iscc) { throw 'Inno Setup 6 (ISCC.exe) not found: install it (choco install innosetup) or set SONORA_ISCC.' }

$isccArgs = @(
    "/DAppVersion=$version", "/DVersionNum=$versionNum",
    "/DStageDir=$stageDir", "/DRepoDir=$root", "/DOutDir=$OutDir"
)
if ($env:SONORA_SIGNTOOL_COMMAND) {
    $isccArgs += '/DSignToolCmd=1'
    $isccArgs += "/Ssonorasign=$($env:SONORA_SIGNTOOL_COMMAND)"
    Write-Host 'signing: enabled (SONORA_SIGNTOOL_COMMAND is set)'
} else {
    Write-Host 'signing: off (no SONORA_SIGNTOOL_COMMAND); the setup is unsigned'
}
$isccArgs += (Join-Path $root 'packaging\windows\sonora.iss')
Write-Host "== ISCC $version ($($bundles.Count) VST3)"
& $iscc @isccArgs
if ($LASTEXITCODE -ne 0) { throw "ISCC failed (exit $LASTEXITCODE)" }

$exe = Join-Path $OutDir "sonora-setup-$version-windows-x64.exe"
if (-not (Test-Path $exe)) { throw "ISCC did not produce $exe" }
$hash = (Get-FileHash -Algorithm SHA256 -Path $exe).Hash.ToLowerInvariant()
$sum = "$exe.sha256"
# sha256sum format, ASCII, LF: `sha256sum -c` reads it on Linux too.
[IO.File]::WriteAllText($sum, "$hash  $(Split-Path -Leaf $exe)`n", [Text.Encoding]::ASCII)
Write-Host "setup:    $exe ($((Get-Item $exe).Length) bytes)"
Write-Host "checksum: $sum ($hash)"
