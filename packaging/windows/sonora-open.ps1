# Open command of the .sonora file type (registered by sonora.iss).
# This setup ships no Sonora application yet (ADR-0342): with a sonora-ui.exe
# beside this script the session is opened with it, otherwise the user is told
# where Sonora runs today, instead of Explorer failing silently.
param([Parameter(Position = 0)][string]$Session)
$ErrorActionPreference = 'Stop'
$ui = Join-Path $PSScriptRoot 'sonora-ui.exe'
if ((Test-Path $ui) -and $Session) {
    Start-Process -FilePath $ui -ArgumentList @('--open', $Session)
    exit 0
}
Add-Type -AssemblyName System.Windows.Forms
[void][System.Windows.Forms.MessageBox]::Show(
    'The Sonora application is not part of this Windows setup yet. Open this session on the Sonora image or on Linux.',
    'Sonora')
