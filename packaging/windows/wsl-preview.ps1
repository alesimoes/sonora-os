# Start-menu entry for the optional "Sonora on WSL (preview)" component.
# dev-wsl.ps1 builds from a Sonora source checkout (it runs tools/dev-wsl.sh on
# its own parent folder), so the install only offers status and the way in.
$ErrorActionPreference = 'Stop'
Write-Host 'Sonora on WSL - PREVIEW'
Write-Host 'The audio interface over USB/IP does not stream yet.'
Write-Host 'The scripts are in: ' (Join-Path $PSScriptRoot 'tools')
Write-Host 'Run them from a Sonora source checkout: tools\dev-wsl.ps1 (see docs\windows-install.md).'
& (Join-Path $PSScriptRoot 'tools\dev-wsl.ps1') status
