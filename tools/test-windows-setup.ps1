<#
.SYNOPSIS
  Smoke test for "Sonora Setup for Windows" (plan release.windows_installer,
  section 7). Windows PowerShell 5.1 compatible, ASCII only.

.DESCRIPTION
  Cases: silent per-machine install, files / VST3 dir / Start menu shortcut /
  uninstall registry entry, WSL preview OFF by default and WSL untouched,
  upgrade in place (old then new: one entry, files replaced, settings kept),
  silent uninstall (files, shortcuts and entry gone; %APPDATA%\Sonora and
  sessions NEVER removed), per-user install variant.

  Safety: it installs and uninstalls for real, so it refuses to run unless
  CI is set ($env:CI or $env:GITHUB_ACTIONS), or -ForceLocal is passed.
  -SelfTest and the "sim:" installer never touch the machine: they drive a
  simulator of the Inno Setup exit codes and layout inside a temp directory.

.PARAMETER InstallerPath
  The setup exe, or "sim:<version>[:fault=<name>]" for the simulator.
.PARAMETER OldInstallerPath
  Previous setup for the upgrade case. Default: the same installer twice.
.PARAMETER ExpectedVersion
  DisplayVersion the uninstall entry must carry (skipped when empty).
.PARAMETER LogDir
  Where Inno /LOG files and test-windows-setup.log go (CI artefact).
.PARAMETER SelfTest
  Run the script's own logic against the simulator, including injected faults
  that the suite must detect. Exit 0 only if every expectation holds.

.NOTES
  Exit codes: 0 pass, 1 a check failed, 2 refused or bad usage, 3 setup missing.
  Inno exit codes mapped: 1 init failed, 2 cancelled, 5 cancelled in install,
  6 killed, 7 prepare failed, 8 restart needed.
#>
[CmdletBinding()]
param(
    [string]$InstallerPath = '',
    [string]$OldInstallerPath = '',
    [string]$ExpectedVersion = '',
    [string]$LogDir = '',
    [string]$DisplayNamePattern = 'Sonora*',
    [string]$SetupFlags = '/VERYSILENT /SUPPRESSMSGBOXES /NORESTART',
    [switch]$SelfTest,
    [switch]$ForceLocal
)

Set-StrictMode -Version 2.0
$ErrorActionPreference = 'Stop'

$script:Failures = New-Object System.Collections.ArrayList
$script:Passes = 0
$script:LogFile = $null

# ---- reporting ------------------------------------------------------------

function Write-Log([string]$text) {
    Write-Host $text
    if ($script:LogFile) { Add-Content -Path $script:LogFile -Value $text }
}

function Assert-That([bool]$cond, [string]$step, [string]$detail) {
    if ($cond) {
        $script:Passes++
        Write-Log ('PASS  ' + $step)
    } else {
        [void]$script:Failures.Add($step + ': ' + $detail)
        Write-Log ('FAIL  ' + $step + ' -- ' + $detail)
    }
}

function Get-InnoExitMessage([int]$code) {
    switch ($code) {
        0 { return 'ok' }
        1 { return 'setup failed to initialise' }
        2 { return 'cancelled before install (a prompt appeared in silent mode?)' }
        5 { return 'cancelled during install' }
        6 { return 'setup killed by the system' }
        7 { return 'preparing to install failed (admin rights? file in use?)' }
        8 { return 'a restart is required (should not happen with /NORESTART)' }
        default { return 'unknown exit code' }
    }
}

# ---- locations (real machine, or a temp root for the simulator) -----------

function New-Context([bool]$sim, [string]$scope, [string]$root) {
    $c = @{ Sim = $sim; Scope = $scope; Reg = @{}; Version = ''; Fault = '' }
    if ($sim) {
        $c.Plugins = Join-Path $root ($scope + '\VST3\Sonora')
        $c.App = Join-Path $root ($scope + '\Sonora')
        $c.Start = Join-Path $root ($scope + '\StartMenu\Sonora')
        $c.Data = Join-Path $root 'appdata\Sonora'
    } elseif ($scope -eq 'machine') {
        $c.Plugins = Join-Path $env:CommonProgramFiles 'VST3\Sonora'
        $c.App = Join-Path $env:ProgramFiles 'Sonora'
        $c.Start = Join-Path $env:ProgramData 'Microsoft\Windows\Start Menu\Programs\Sonora'
        $c.Data = Join-Path $env:APPDATA 'Sonora'
        $c.RegRoot = 'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall'
    } else {
        $c.Plugins = Join-Path $env:LOCALAPPDATA 'Programs\Common\VST3\Sonora'
        $c.App = Join-Path $env:LOCALAPPDATA 'Programs\Sonora'
        $c.Start = Join-Path $env:APPDATA 'Microsoft\Windows\Start Menu\Programs\Sonora'
        $c.Data = Join-Path $env:APPDATA 'Sonora'
        $c.RegRoot = 'HKCU:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall'
    }
    return $c
}

function Get-TreeFiles([string]$dir) {
    if (-not (Test-Path -LiteralPath $dir)) { return @() }
    return @(Get-ChildItem -LiteralPath $dir -Recurse -Force |
        Where-Object { -not $_.PSIsContainer } | ForEach-Object { $_.FullName })
}

function Get-InstalledFiles($c) {
    return @((Get-TreeFiles $c.Plugins) + (Get-TreeFiles $c.App) + (Get-TreeFiles $c.Start))
}

function Get-UninstallEntries($c) {
    $found = @()
    if ($c.Sim) {
        foreach ($k in @($c.Reg.Keys)) { $found += ,$c.Reg[$k] }
        return @($found)
    }
    if (-not (Test-Path $c.RegRoot)) { return @() }
    foreach ($key in @(Get-ChildItem $c.RegRoot)) {
        $p = Get-ItemProperty -Path $key.PSPath
        if ($p.PSObject.Properties['DisplayName'] -and ($p.DisplayName -like $DisplayNamePattern)) {
            $ver = ''
            if ($p.PSObject.Properties['DisplayVersion']) { $ver = [string]$p.DisplayVersion }
            $un = ''
            if ($p.PSObject.Properties['UninstallString']) { $un = [string]$p.UninstallString }
            $found += ,@{ DisplayName = [string]$p.DisplayName; DisplayVersion = $ver; UninstallString = $un }
        }
    }
    return @($found)
}

# ---- simulator of Inno Setup (exit codes and file layout) -----------------

function Write-SimFile([string]$path, [string]$text) {
    $dir = Split-Path -Parent $path
    if (-not (Test-Path -LiteralPath $dir)) { New-Item -ItemType Directory -Path $dir -Force | Out-Null }
    Set-Content -Path $path -Value $text
}

function Invoke-SimInstall($c, [string]$setupArgs) {
    $f = $c.Fault
    if ($f -eq 'nonzero') { return 7 }
    $wsl = ($setupArgs -match 'wslpreview') -or ($f -eq 'wslon')
    Write-SimFile (Join-Path $c.Plugins 'SonoraTrim.vst3\Contents\x86_64-win\SonoraTrim.vst3') ('bin ' + $c.Version)
    Write-SimFile (Join-Path $c.App 'tools\write-usb.ps1') ('stick writer ' + $c.Version)
    Write-SimFile (Join-Path $c.App 'unins000.exe') 'uninstaller'
    if ($wsl) { Write-SimFile (Join-Path $c.App 'dev-wsl.ps1') 'wsl preview' }
    if ($f -ne 'noshortcut') { Write-SimFile (Join-Path $c.Start 'Sonora Stick Writer.lnk') 'lnk' }
    $c.Reg['Sonora_is1'] = @{ DisplayName = 'Sonora'; DisplayVersion = $c.Version
        UninstallString = (Join-Path $c.App 'unins000.exe') }
    if ($f -eq 'dupentry') { $c.Reg['Sonora_is1_dup' + $c.Version] = $c.Reg['Sonora_is1'] }
    return 0
}

function Invoke-SimUninstall($c) {
    $f = $c.Fault
    foreach ($d in @($c.Plugins, $c.App, $c.Start)) {
        if (Test-Path -LiteralPath $d) {
            if ($f -eq 'leftover' -and $d -eq $c.Plugins) { continue }
            Remove-Item -LiteralPath $d -Recurse -Force
        }
    }
    if ($f -eq 'wipeappdata' -and (Test-Path -LiteralPath $c.Data)) {
        Remove-Item -LiteralPath $c.Data -Recurse -Force
    }
    $c.Reg.Clear()
    return 0
}

# ---- running setup / uninstaller ------------------------------------------

function Invoke-Setup($c, [string]$exe, [string]$extra, [string]$logName) {
    $log = Join-Path $LogDir ($logName + '.log')
    if ($exe.StartsWith('sim:')) {
        $parts = $exe.Substring(4).Split(':')
        $c.Version = $parts[0]
        $c.Fault = ''
        if ($parts.Count -gt 1) { $c.Fault = $parts[1].Replace('fault=', '') }
        return (Invoke-SimInstall $c ($extra + ' ' + $SetupFlags))
    }
    $argLine = $SetupFlags + ' /LOG="' + $log + '" ' + $extra
    $p = Start-Process -FilePath $exe -ArgumentList $argLine -Wait -PassThru
    return [int]$p.ExitCode
}

function Invoke-Uninstall($c, [string]$logName) {
    $log = Join-Path $LogDir ($logName + '.log')
    if ($c.Sim) { return (Invoke-SimUninstall $c) }
    $entries = @(Get-UninstallEntries $c)
    if ($entries.Count -eq 0) { return -1 }
    $un = $entries[0].UninstallString.Trim('"')
    $p = Start-Process -FilePath $un -ArgumentList ($SetupFlags + ' /LOG="' + $log + '"') -Wait -PassThru
    return [int]$p.ExitCode
}

function Assert-ExitOk([int]$code, [string]$step, [string]$logName) {
    Assert-That ($code -eq 0) $step ('exit ' + $code + ': ' + (Get-InnoExitMessage $code) +
        '; log ' + (Join-Path $LogDir ($logName + '.log')))
}

# ---- WSL ------------------------------------------------------------------

function Get-WslDistros {
    $w = Get-Command wsl.exe -ErrorAction SilentlyContinue
    if (-not $w) { return 'no-wsl' }
    try {
        # wsl.exe prints UTF-16; strip the NULs so the text compares.
        $out = (& wsl.exe -l -q 2>&1 | Out-String) -replace "`0", ''
        return $out.Trim()
    } catch { return 'wsl-error' }
}

# ---- checks ---------------------------------------------------------------

function Test-InstalledState($c, [string]$tag) {
    $vst = @(Get-TreeFiles $c.Plugins | Where-Object { $_ -like '*.vst3' })
    Assert-That ($vst.Count -ge 1) ($tag + ': VST3 files in ' + $c.Plugins) 'no *.vst3 file found'
    $lnk = @(Get-TreeFiles $c.Start | Where-Object { $_ -like '*.lnk' })
    Assert-That ($lnk.Count -ge 1) ($tag + ': Start menu shortcut in ' + $c.Start) 'no .lnk found'
    Assert-That (Test-Path -LiteralPath (Join-Path $c.App 'tools\write-usb.ps1')) ($tag + ': Stick Writer script') ('missing in ' + $c.App + '\tools')
    $e = @(Get-UninstallEntries $c)
    Assert-That ($e.Count -eq 1) ($tag + ': exactly one uninstall entry') ('found ' + $e.Count)
    if ($e.Count -ge 1 -and $ExpectedVersion -ne '') {
        Assert-That ($e[0].DisplayVersion -eq $ExpectedVersion) ($tag + ': DisplayVersion') ('got ' + $e[0].DisplayVersion + ', want ' + $ExpectedVersion)
    }
    $wslFiles = @(Get-TreeFiles $c.App | Where-Object { $_ -match 'dev-wsl|umc-wsl' })
    Assert-That ($wslFiles.Count -eq 0) ($tag + ': WSL preview is off by default') ('installed: ' + ($wslFiles -join ', '))
}

function Test-Removed($c, [string[]]$before, [string]$tag) {
    $left = @($before | Where-Object { Test-Path -LiteralPath $_ })
    Assert-That ($left.Count -eq 0) ($tag + ': every installed file removed') ('left: ' + ($left -join ', '))
    $lnk = @(Get-TreeFiles $c.Start)
    Assert-That ($lnk.Count -eq 0) ($tag + ': shortcuts removed') ('left: ' + ($lnk -join ', '))
    Assert-That (@(Get-UninstallEntries $c).Count -eq 0) ($tag + ': uninstall entry absent') 'entry still present'
}

function New-Canaries($c) {
    Write-SimFile (Join-Path $c.Data 'keep.txt') 'settings canary'
    Write-SimFile (Join-Path $c.Data 'Sessions\demo\session.json') 'session canary'
}

function Test-Canaries($c, [string]$tag) {
    Assert-That (Test-Path -LiteralPath (Join-Path $c.Data 'keep.txt')) ($tag + ': settings canary survives') ('missing ' + $c.Data)
    Assert-That (Test-Path -LiteralPath (Join-Path $c.Data 'Sessions\demo\session.json')) ($tag + ': session canary survives') 'session data removed'
}

# ---- scenarios ------------------------------------------------------------

function Invoke-Scenario([string]$scope, [string]$root, [string]$exe, [string]$old) {
    $c = New-Context ($exe.StartsWith('sim:')) $scope $root
    $flag = '/ALLUSERS'
    if ($scope -eq 'user') { $flag = '/CURRENTUSER' }
    $tag = $scope
    Write-Log ('--- scenario: ' + $scope + ' ---')
    $wslBefore = Get-WslDistros
    New-Canaries $c

    $first = $exe
    if ($old -ne '') { $first = $old }
    $code = Invoke-Setup $c $first $flag ($tag + '-install')
    Assert-ExitOk $code ($tag + ': silent install') ($tag + '-install')
    if ($code -ne 0) { return }
    Test-InstalledState $c ($tag + ' install')

    $probe = Join-Path $c.Plugins 'replace-probe.txt'
    Write-SimFile $probe 'old'
    $code = Invoke-Setup $c $exe $flag ($tag + '-upgrade')
    Assert-ExitOk $code ($tag + ': silent upgrade in place') ($tag + '-upgrade')
    Test-InstalledState $c ($tag + ' upgrade')
    Test-Canaries $c ($tag + ' upgrade')

    $before = @(Get-InstalledFiles $c)
    $code = Invoke-Uninstall $c ($tag + '-uninstall')
    Assert-ExitOk $code ($tag + ': silent uninstall') ($tag + '-uninstall')
    Test-Removed $c $before ($tag + ' uninstall')
    Test-Canaries $c ($tag + ' uninstall')
    Assert-That ((Get-WslDistros) -eq $wslBefore) ($tag + ': WSL distro list unchanged') 'wsl -l changed during the run'
}

function Invoke-Suite([string]$exe, [string]$old, [string]$root) {
    foreach ($scope in @('machine', 'user')) { Invoke-Scenario $scope $root $exe $old }
}

# ---- self-test ------------------------------------------------------------

function Invoke-SelfTest {
    $tmp = Join-Path ([System.IO.Path]::GetTempPath()) ('sonora-setup-selftest-' + [guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Path $tmp -Force | Out-Null
    $bad = 0
    $cases = @(
        @{ Name = 'clean'; Exe = 'sim:0.0.2'; Old = 'sim:0.0.1'; WantFail = $false },
        @{ Name = 'nonzero'; Exe = 'sim:0.0.2:fault=nonzero'; Old = ''; WantFail = $true },
        @{ Name = 'noshortcut'; Exe = 'sim:0.0.2:fault=noshortcut'; Old = ''; WantFail = $true },
        @{ Name = 'wslon'; Exe = 'sim:0.0.2:fault=wslon'; Old = ''; WantFail = $true },
        @{ Name = 'leftover'; Exe = 'sim:0.0.2:fault=leftover'; Old = ''; WantFail = $true },
        @{ Name = 'wipeappdata'; Exe = 'sim:0.0.2:fault=wipeappdata'; Old = ''; WantFail = $true },
        @{ Name = 'dupentry'; Exe = 'sim:0.0.2:fault=dupentry'; Old = ''; WantFail = $true }
    )
    foreach ($k in $cases) {
        $script:Failures = New-Object System.Collections.ArrayList
        $script:Passes = 0
        Write-Log ('=== self-test case: ' + $k.Name + ' ===')
        Invoke-Suite $k.Exe $k.Old (Join-Path $tmp $k.Name)
        $failed = ($script:Failures.Count -gt 0)
        if ($failed -ne $k.WantFail) {
            $bad++
            Write-Log ('SELFTEST-FAIL ' + $k.Name + ': suite failed=' + $failed + ' but expected ' + $k.WantFail)
        }
    }
    Remove-Item -LiteralPath $tmp -Recurse -Force
    if ($bad -eq 0) { Write-Log 'self-test OK: clean run passes, every injected fault is detected'; return 0 }
    return 1
}

# ---- main -----------------------------------------------------------------

if ($LogDir -eq '') { $LogDir = Join-Path ([System.IO.Path]::GetTempPath()) 'sonora-setup-test-logs' }
if (-not (Test-Path -LiteralPath $LogDir)) { New-Item -ItemType Directory -Path $LogDir -Force | Out-Null }
$script:LogFile = Join-Path $LogDir 'test-windows-setup.log'
Set-Content -Path $script:LogFile -Value ('test-windows-setup ' + $PSVersionTable.PSVersion)

if ($SelfTest) { exit (Invoke-SelfTest) }

$isSim = $InstallerPath.StartsWith('sim:')
$inCi = [bool]($env:CI -or $env:GITHUB_ACTIONS)
if (-not $isSim -and -not $inCi -and -not $ForceLocal) {
    Write-Log 'REFUSED: this installs and uninstalls Sonora for real. Run it in CI, or pass -ForceLocal on a disposable machine.'
    exit 2
}
if ($InstallerPath -eq '') {
    Write-Log 'usage: test-windows-setup.ps1 -InstallerPath <setup.exe | sim:VERSION> [-OldInstallerPath ...] | -SelfTest'
    exit 2
}
if (-not $isSim -and -not (Test-Path -LiteralPath $InstallerPath)) {
    Write-Log ('setup not found: ' + $InstallerPath)
    exit 3
}
if ($OldInstallerPath -ne '' -and -not $OldInstallerPath.StartsWith('sim:') -and -not (Test-Path -LiteralPath $OldInstallerPath)) {
    Write-Log ('old setup not found: ' + $OldInstallerPath)
    exit 3
}

$simRoot = Join-Path ([System.IO.Path]::GetTempPath()) ('sonora-setup-sim-' + [guid]::NewGuid().ToString('N'))
Invoke-Suite $InstallerPath $OldInstallerPath $simRoot
if (Test-Path -LiteralPath $simRoot) { Remove-Item -LiteralPath $simRoot -Recurse -Force }

Write-Log ('passed ' + $script:Passes + ', failed ' + $script:Failures.Count + '; logs in ' + $LogDir)
if ($script:Failures.Count -gt 0) {
    foreach ($m in $script:Failures) { Write-Log ('  - ' + $m) }
    exit 1
}
exit 0
