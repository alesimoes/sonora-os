# Running Sonora on Windows today (WSL2 + WSLg), and the UMC1820 over USB/IP

Date: 2026-11-10. Machine: Windows 11, WSL 2.6.1 (kernel 6.6.87.2), Debian 13 trixie,
usbipd-win 5.3.0. Status: UI and engine run; the sound card does NOT stream.

## Why not native Windows
- `SONORA_PLATFORM=windows` is reserved and fails at configure (ADR-0008 §6):
  `drivers/asio` and the Windows entry layer do not exist. `engine/app` uses
  `mlockall` and `SIGHUP`. Only the "portable" modules build under MSVC
  (`tools/build-portable.ps1`); that is DSP/JSON/audiofile, not the app.
- The only native-Windows path to the UMC1820 is ASIO (ADR-0008): not built yet.

## What works: WSL build and run
Packages added to Debian: build-essential ccache mold ninja-build cmake pkg-config
qt6-declarative-dev(+tools) libqt6opengl6-dev qml6-module-qtquick{,-window,-layouts,-controls}
qt6-wayland fonts-inter pipewire-jack libgl1-mesa-dri **libasound2-dev** alsa-utils.
- Without `libasound2-dev`, CMake prints "libasound headers not found:
  sonora_backend_alsa links a stub" and `--backend alsa` sees no device.
  Re-run cmake after installing it.
- Copy the tree into the WSL ext4 (`/mnt/c` is slow), without .git/build*/.claude:
  `tar --exclude=.git --exclude='build*' --exclude=.claude -cf - . | tar -xf - -C ~/sonora/src`
  then `cmake -S src -B build -G Ninja -DCMAKE_BUILD_TYPE=Release` and
  `ninja -C build sonora-ui sonora-engine`. The copy is a snapshot; re-copy after edits.
- Binaries land in `build/` (not `build/ui/qt`): `sonora-ui`, `sonora-engine`, `sonora-tui`.
- `sonora-ui --demo` is the built-in fake engine (no engine process). Without
  `--demo` it connects to `$XDG_RUNTIME_DIR/sonora/engine.sock`; with no engine it
  silently falls back to the fake and prints "No engine is running".
- The engine refuses to start unless `ulimit -l unlimited` (RLIMIT_MEMLOCK).
  Start as root, `ulimit -l unlimited; ulimit -r 99`, then drop to the user with
  `setpriv --reuid=1000 --regid=1000 --init-groups` (runuser/su reset the limit).
- A process started from a short-lived `wsl.exe` call dies with that session.
  Engine and UI must be started by one long-lived `wsl` call (run in background
  from the caller). Under Git Bash set `MSYS_NO_PATHCONV=1` and keep scripts in
  files, or `/home/...` gets rewritten.
- `--backend fake` gives an 18-in UMC1820 lookalike with test tones: UI + engine
  work end to end. The UI draws on llvmpipe (CPU): slow, ADR-0006 unsupported.
- Known UI warning: `ChannelStrip.qml:49 Unable to assign [undefined] to double`.

## UMC1820 over USB/IP: attaches, does not stream
- Steps that work: admin PowerShell `usbipd bind --busid 1-1` (`--force` if Windows
  holds it; power-cycle the card if "Device busy"), then non-admin
  `usbipd attach --wsl Debian --busid 1-1`, then `modprobe snd-usb-audio`.
  `/proc/asound/cards` shows `UMC1820`; the kernel has snd-usb-audio and usbip as modules.
- Card exposes 10 capture / 12 playback channels (S32_LE / S24_3LE, 44.1-96 kHz).
  The engine reports "10 capture channels detected on UMC1820".
- Streaming fails: `arecord -D hw:UMC1820 -c 10 -r 48000` returns
  "Input/output error" at once (also 44.1 kHz, also playback); dmesg shows
  `vhci_hcd: urb->status -104`. Isochronous USB audio does not survive USB/IP
  over WSL2 NAT. The engine then exits right after "listening".
- While attached, Windows loses the card. Give it back: `usbipd detach --busid 1-1`
  or replug.

## Untried
- `networkingMode=mirrored` in `%UserProfile%\.wslconfig` + `wsl --shutdown`.
- 2-channel capture to rule out bandwidth.
- Real answer: ASIO on Windows (ADR-0008), or the installed Linux/ISO on hardware.

## Plugins and Pro Tools (owner decision, 2026-11-10)
- `tools/package-plugins.ps1` makes Windows VST3 bundles. Pro Tools loads AAX only.
- **No AAX.** The owner decided not to build AAX (proprietary Avid SDK, PACE signing).
  Do not plan or backlog it. VST3 can be tried in other Windows DAWs (e.g. Reaper).
