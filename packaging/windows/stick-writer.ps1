# Start-menu entry for the Sonora Stick Writer (Windows PowerShell 5.1).
# write-usb.ps1 erases a whole disk and needs an elevated shell, so this
# relaunches itself as administrator and lists the disks; it writes nothing.
$ErrorActionPreference = 'Stop'
$writer = Join-Path $PSScriptRoot 'tools\write-usb.ps1'
$admin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $admin) {
    $argText = '-NoProfile -ExecutionPolicy Bypass -NoExit -File "' + $PSCommandPath + '"'
    Start-Process -FilePath 'powershell.exe' -ArgumentList $argText -Verb RunAs
    exit 0
}
Write-Host 'Sonora Stick Writer'
Write-Host 'Disks that can be written (the system disk is never listed):'
& $writer -List
Write-Host ''
Write-Host 'To write a stick, use the disk number shown above (THIS ERASES IT):'
Write-Host ('  powershell -ExecutionPolicy Bypass -File "' + $writer + '" -DiskNumber N -Image C:\path\sonora-stick.img -DryRun')
Write-Host 'Drop -DryRun to write. Documentation: docs\windows-install.md'
