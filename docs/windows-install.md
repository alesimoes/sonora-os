# Sonora Setup for Windows

> **Status: unverified.** The installer has never been compiled or run. The
> smoke test (`tools/test-windows-setup.ps1`) runs in the nightly Windows job
> once the `windows-setup` job lands, and no release yet carries the `.exe`.
> What follows describes what the files say, not what a run has shown.
> Delete this note once CI proves it.

Sonora Setup is one Windows program, `sonora-setup-<version>-windows-x64.exe`.
It installs the Sonora plugins for other Windows hosts, the Stick Writer that
puts the Sonora image on a USB stick, and an optional WSL preview.

It does **not** install the Sonora recording engine or its interface. Windows
has no audio backend for them yet. To record with Sonora, use the USB stick
(it boots Linux and records there) or run the plugins inside a Windows host.

## What it installs

| Component | Default | What it gives you |
|---|---|---|
| Plugins (VST3) | always installed | One `sonora-<name>.vst3` and one `sonora-<name>-mono.vst3` bundle per processor, for any host that loads VST3 plugins. |
| Sonora Stick Writer | on | `tools\write-usb.ps1`, with a Start menu entry. It writes a Sonora image to a USB stick. |
| Sonora on WSL (preview) | off | The WSL scripts from the source tree. See below: this is thin. |

**Stick Writer.** The Start menu entry relaunches itself as administrator
(Windows asks first) and lists the disks that can be written. The system disk
is never listed. The entry itself writes nothing. To write a stick, use the
command it prints, with your own image file, after a dry run. Writing erases
the whole stick. The image is not downloaded by the tool: build it on Linux
with `tools/make-stick-image.sh` (it produces `iso/sonora-stick.img`), copy it
to Windows, and pass it with `-Image`.

**WSL preview (off by default).** It is labelled "audio interface over USB/IP
does not stream yet". The installed copy is not a source checkout, so it cannot
build anything. Its Start menu entry prints the preview notice and runs the
status step of `tools\dev-wsl.ps1`. To run Sonora on WSL, use a source
checkout and the steps in the README ("On Windows 11, through WSL2").

## What is not on Windows yet

- **The native engine and the Qt interface.** There is no ASIO or WASAPI audio
  backend, and no Windows entry layer for the engine. This waits on a Windows
  decision record (ADR-0008, section 6) and on a written record of the ASIO SDK
  licence. It arrives later as a separate component.
- **LV2 plugins.** Windows gets VST3 only.
- **AAX plugins.** Not planned (owner decision, 2026-11-10).
- **`.sonora` file associations.** No Windows program opens them yet.
- **Auto-update.** Download the newer setup yourself.
- **ARM64.** The setup is x64 only.

## Install

1. Download `sonora-setup-<version>-windows-x64.exe` and its
   `sonora-setup-<version>-windows-x64.exe.sha256` from the release page.
2. Check the checksum (next section).
3. Double-click the `.exe`. A per-machine install asks for administrator
   rights.
4. Read the licence page and the third-party notices page, then accept.
5. Choose the components. Plugins are always installed. Tick Stick Writer
   (on by default) and, only if you want it, the WSL preview.
6. Choose the scope (next section), then Install.

Start menu, under **Sonora**: Sonora Stick Writer, Sonora on WSL (preview) if
installed, Sonora licences, Uninstall Sonora.

### Per machine or per user

The default is per machine. The wizard can also install for your account only.

| | Per machine (default) | Per user |
|---|---|---|
| Needs | administrator rights | nothing extra |
| Choose it with | `/ALLUSERS` (silent) | `/CURRENTUSER` (silent) |
| Program files | `C:\Program Files\Sonora` | `%LOCALAPPDATA%\Programs\Sonora` |
| VST3 plugins | `C:\Program Files\Common Files\VST3\Sonora` | `%LOCALAPPDATA%\Programs\Common\VST3\Sonora` |
| Start menu | `%ProgramData%\Microsoft\Windows\Start Menu\Programs\Sonora` | `%APPDATA%\Microsoft\Windows\Start Menu\Programs\Sonora` |

Whether a host scans the per-user VST3 folder is host-dependent and not yet
checked. If a host does not find the plugins that way, use per machine.

### Silent install

For scripted installs and the smoke test. Run from an elevated prompt for a
per-machine install.

    sonora-setup-<version>-windows-x64.exe /VERYSILENT /SUPPRESSMSGBOXES /NORESTART /ALLUSERS /LOG="C:\Temp\sonora-install.log"

| Switch | Effect |
|---|---|
| `/VERYSILENT` | No windows at all. |
| `/SUPPRESSMSGBOXES` | No message boxes; the default answer is taken. |
| `/NORESTART` | Never restarts Windows. |
| `/ALLUSERS` | Per-machine install (needs administrator rights). |
| `/CURRENTUSER` | Per-user install, no administrator rights needed. |
| `/LOG="path"` | Writes the installer's log to that file. |

Exit code 0 means it installed. Any other code: open the log file, which
says what failed, and keep it for a report.

From PowerShell, wait for the install to finish:

    Start-Process -FilePath .\sonora-setup-<version>-windows-x64.exe -ArgumentList '/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /ALLUSERS /LOG="C:\Temp\sonora-install.log"' -Wait -PassThru

## Check the checksum

The release page lists a `.sha256` file beside the `.exe`. Its content is the
SHA-256 hash and the file name. In Windows PowerShell, in the download folder:

    $exe = '.\sonora-setup-<version>-windows-x64.exe'
    $want = (Get-Content "$exe.sha256").Split(' ')[0]
    $got = (Get-FileHash -Algorithm SHA256 $exe).Hash.ToLower()
    if ($got -eq $want) { 'checksum OK' } else { 'MISMATCH: do not run it' }

Or with the built-in `certutil` (compare its hash, line 2, with the first word
of the `.sha256` file):

    certutil -hashfile .\sonora-setup-<version>-windows-x64.exe SHA256

A mismatch means the download is damaged or changed. Delete it, download it
again, and report it if it still mismatches.

## SmartScreen warning

The setup is **not code-signed yet** (owner decision; ADR-0342). Windows
therefore shows a blue "Windows protected your PC" dialog that names an
"Unknown publisher" and offers no install button at first. The wording
depends on the Windows version (unverified on the owner's laptop).

Once the checksum matches, the owner proceeds this way: click **More info**,
then **Run anyway**. Do this only after the checksum check. If the checksum
does not match, do not run the file.

## Upgrade in place

Run the newer setup. It finds the old install by its fixed identity and
replaces the program files and plugins in the same folders. There is one
entry in Settings > Apps, not two. Your sessions and settings are not touched.
Close any host that has a Sonora plugin loaded before you upgrade, or Windows
may keep the old plugin file in use.

## Uninstall

Settings > Apps > Installed apps > Sonora > Uninstall. Or use the Start menu
entry **Uninstall Sonora**. Silently, run the uninstaller in the install folder
(Inno Setup's default name, `unins000.exe`):

    "C:\Program Files\Sonora\unins000.exe" /VERYSILENT /SUPPRESSMSGBOXES /NORESTART

The uninstaller removes the files the setup installed: the Sonora VST3 bundles,
the program files, the Start menu entries and the Apps entry. Files you add
yourself next to them are not in its list and stay.

It **never** removes:

- `%APPDATA%\Sonora` (settings),
- your sessions, wherever you keep them,
- the WSL distro, if you ever ran the WSL scripts (check with `wsl -l -v`).

## Where files go

| Item | Per machine | Per user |
|---|---|---|
| Plugins (VST3) | `C:\Program Files\Common Files\VST3\Sonora\` | `%LOCALAPPDATA%\Programs\Common\VST3\Sonora\` |
| Stick Writer and tools | `C:\Program Files\Sonora\` | `%LOCALAPPDATA%\Programs\Sonora\` |
| Start menu | `%ProgramData%\Microsoft\Windows\Start Menu\Programs\Sonora\` | `%APPDATA%\Microsoft\Windows\Start Menu\Programs\Sonora\` |
| Settings and sessions | not installed by the setup; never removed | same |

The install folder holds `LICENSE.txt`, `THIRD-PARTY-NOTICES.txt`,
`sonora.ico`, `stick-writer.ps1` and `tools\write-usb.ps1`; with the WSL
preview also `wsl-preview.ps1` and `tools\dev-wsl.ps1`, `dev-wsl.sh`,
`umc-wsl.ps1`.

## Licences

- Sonora is free software under the GNU General Public License, version 3.
  The full text is `LICENSE`, shown on the licence page and copied to the
  install folder as `LICENSE.txt`.
- `THIRD-PARTY-NOTICES.txt` (also the Start menu entry "Sonora licences")
  lists what else is in the setup: the DPF plugin framework (ISC licence, in
  every plugin), the Microsoft C runtime linked statically, and the Inno Setup
  stub. No VST3 SDK file is shipped, no Qt, and no sample, impulse response,
  preset or model weights of any kind.
- The source for each version is the git tag `vX.Y.Z` of the project.
- Unverified: the exact runtime-licence wording and the Inno Setup licence text
  are to be checked before a release; the notices file says so.

## Troubleshooting

| What you see | What to do |
|---|---|
| SmartScreen blocks the file | Check the checksum first, then More info > Run anyway (above). |
| Install says it needs administrator rights | Run it as administrator, or choose the per-user scope. |
| A host does not list a Sonora plugin | Make sure the files exist in the VST3 folder (table above), then rescan in the host. A per-user folder may not be scanned by every host; try per machine. |
| Stick Writer lists no disks | Insert the stick first. Accept the administrator prompt; if you decline it, nothing opens. The system disk is never listed. |
| Stick Writer refuses to write | It wrote nothing. Read its message. Run `-DryRun` first; the writer refuses any disk it cannot confirm. |
| The setup fails part way | Find the `/LOG` file (or run the install again with `/LOG="C:\Temp\sonora-install.log"`) and keep it for a report. |
| The WSL preview does nothing useful | Expected: it only prints the notice and status. Use a source checkout for WSL. |

## For the owner: final acceptance on the Windows laptop

These run once, by hand, on the owner's Windows laptop. They are the human
check for the release (the plan's section 8). Record each result as a line in
`planning/FINAL-ACCEPTANCE.md`.

1. Download the release `.exe` and its `.sha256`. Run the checksum check.
   Note the result.
2. Run the setup. Pass SmartScreen (More info > Run anyway). Install per
   machine with Plugins and Stick Writer ticked and the WSL preview unticked.
   In Settings > Apps, note the version.
3. Open a free Windows VST3 host, rescan, and confirm a `sonora-*.vst3` is
   listed. Load one and note the host name and version.
4. Start menu > Sonora > Sonora Stick Writer. An elevated window opens and
   lists the disks; the system disk is not among them. Do not write, unless
   you use your own image after a `-DryRun`. The physical write is its own
   line (`system.usb.windows`).
5. Install the next release over this one. Settings > Apps shows one Sonora
   entry, the new version, and the plugin still loads in the host.
6. Put a test file in `%APPDATA%\Sonora` and keep a test session folder. Uninstall
   from Settings > Apps. Check that the program folder and the VST3 folder are
   gone, and that the test file and the session folder are still there.

## For developers: building the setup

On Windows, in the checkout, with Visual Studio 2022 Build Tools and Inno
Setup 6.3 or newer (`ISCC.exe`):

    powershell -NoProfile -ExecutionPolicy Bypass -File tools\package-windows-setup.ps1

It writes `dist\sonora-setup-<version>-windows-x64.exe` and its `.sha256`. It is
unsigned unless `SONORA_SIGNTOOL_COMMAND` is set (a CI secret, never in the
repository). The definition is `packaging/windows/sonora.iss`; the decision is
ADR-0342.
