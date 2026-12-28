# SonoraOS

**Site: [sonoraos.web.app](https://sonoraos.web.app)**

A Debian-based Linux distribution that boots straight into a multitrack
recording engine. No desktop, no login, no launching an application: power on
and the machine is a recorder. Runs from a USB stick.

![SonoraOS edit window with the transport panel open](docs/images/sonora-ui-transport-modes.png)

Progress: see [`planning/PROGRESS.md`](planning/PROGRESS.md), regenerated on
`main` by CI after each merge from `planning/progress.json`.

The engine is written from scratch in C++17 (ADR-0001).

> **Status: early, a preview.** The engine, the Qt and terminal interfaces and
> the 39 native plug-ins are written, built and covered by automated tests on
> CI, and a Linux preview package (`.deb`, Ubuntu 26.04 or newer) is on the
> [Download page](https://sonoraos.web.app/download.html). What has not been
> done: booting the image on physical machines, a recording on a real audio
> interface, and listening checks of the processors. Treat every claim about
> behaviour as unverified until those are ticked in
> [`planning/FINAL-ACCEPTANCE.md`](planning/FINAL-ACCEPTANCE.md); the state is
> in [`planning/STATUS.md`](planning/STATUS.md). The public site lists every
> claim with its source in its own `SITE-CLAIMS.md`.

## On Pro Tools and Logic Pro

The goal is to feel familiar to engineers who work in those tools. That means
cloning the **workflow** — key bindings, edit modes, comping, mixer topology —
and interoperating through **published formats** (BWF, AAF, MIDI) plus
reverse-engineering work others have already published under a free licence,
such as `libptformat` for reading `.ptx`.

It does not mean decompiling anyone else, and we do not. The boundary is
written down in
[ADR-0004](brain/decisions/ADR-0004-no-proprietary-reverse-engineering.md) and
it binds contributors and agents alike. In particular: `.logicx` has no
published specification, so we do not claim Logic project import.

## What works today

Each line links to its page in [`docs/user/`](docs/user/README.md), which says
what the feature does, how to use it and what it does not do.

**Recording and session.** The engine captures multitrack audio to Broadcast
Wave with the timecode origin in a `bext` chunk. A lock-free ring buffer per
track, an audio callback that never allocates, locks or blocks, and disk I/O on
its own thread with overruns counted, not hidden. The engine is a headless
process; the Qt UI, the terminal interface `sonora-tui` and the script client
`sonora-ctl` connect to its control socket, so an interface that crashes
mid-take leaves the take recording. Quiet
[autosave and Revert to saved](docs/user/autosave-and-restore.md) (five copies),
[missing files](docs/user/missing-files.md) that play silence with Locate or
Skip, [audio import](docs/user/import-audio.md) (WAV, BWF, MP3), a
[click](docs/user/click.md) with its own strip,
[Bounce Mix](docs/user/bounce.md) (-9 LUFS by default), and removal of unused
audio to a session trash (ADR-0358).

**Edit and mix.** Edit modes, the Smart Tool, playlists and comping, three
swappable [key maps](keymaps/README.md) that refuse to load on an unknown
command, [Trim and Grabber sub-modes](docs/user/tool-sub-modes.md),
[clip moves between tracks](docs/user/clip-moves.md),
[track high-pass and low-pass filters](docs/user/track-filters.md), a mixer
with buses, VCAs, sends and inserts, and automation whose Volume lane is a dB
offset on the fader, also on aux returns, the Master, sends and mutes
([Automation Dip](docs/user/automation-and-range-edits.md) across a range, one
undo step). Plug-in delay compensation is still in progress.

**Assistants and analysis.**
[Mix Assistant](docs/user/mix-assistant.md) (native steps, optional Claude
layer, one undo step), [Tone Match](docs/user/tone-match.md) and the
[tone library](docs/user/tone-library.md), Guitar Rebuild (ADR-0379, a proposed
chain of ordinary inserts and aux layers), [AS Guitar Layer](docs/user/guitar-layer.md),
[Sync Tracks](docs/user/sync-tracks.md), the vocal pitch editor (ADR-0360), and
the [live agent channel](docs/user/connect-claude-code.md) (ADR-0380): your own
Claude Code works the open session through Sonora's tools, off unless launched
with a token. [AS Loudness](docs/user/loudness-monitor.md) (written, not yet
built on a real machine) and [Listen on Phone](docs/user/listen-on-phone.md).

**Plug-ins** (`plugins/native/`, VST3 and LV2, their editors drawn from
scratch with our own names): dynamics (AS-2A, AS-1176, AS-436 vari-mu, AS Compressor,
AS Bus Compressor, AS Punch, AS Vocal Rider, AS Drum Trigger, gate, de-esser, limiter, multiband, AS Clip, transient), EQ (AS EQ,
AS Tube EQ, AS Stepped EQ, AS Console EQ, AS Channel, AS Air, Tonal Trim, AS Resonance, AS Root, AS Filter), colour (AS Tape, tube, AS Neural Tube, saturator, AS Exciter,
transformer, amp and cab), time and modulation (AS Echo, reverb, chorus,
phaser, tremolo, AS Micro Pitch, AS Rotary, AS Spring), stereo and utility (imager, AS Bass Mono, AS Stereo Lock,
utility, vocal balance, AS De-Hum, AS Sub), mastering (mastering console,
Finisher, Finisher Track), and pitch and tone (tuner, Tone Match,
drum Tone Match). Tonal Trim, the drum Tone Match, AS Air, AS Channel, AS Console EQ, AS Drum Trigger, AS Exciter, AS Filter,
AS Micro Pitch, AS Punch, AS Rotary, AS Spring, AS Stepped EQ and AS Vocal Rider are not in the current
Linux package. Per-plug-in help with every control is in
[`docs/plugins/help/`](docs/plugins/help).

## Run it on a desktop (Linux or WSL)

Short version of build, run, update and package: [`.help`](.help).

Build natively (`cmake -S . -B build && cmake --build build -j`; the Qt UI
needs Qt 6.7 or later), then:

    tools/run-sonora.sh                   # engine + Qt UI, two processes
    tools/run-sonora.sh --backend fake    # no audio server: 18 synthetic inputs
    tools/run-sonora.sh --ui tui          # the terminal interface instead
    tools/run-sonora.sh -- --demo         # options after -- go to the UI

With PipeWire running the engine records through it (JACK API, via
`pw-jack`); without, `--backend fake` stands in for a UMC1820. Closing the UI
stops the engine, and the take is closed cleanly. `sonora-ui` started on its
own uses the engine on the default socket if one is listening and its
built-in fake engine otherwise, and says which on screen.

To install it on an existing Debian or Ubuntu desktop instead (a `.deb` or
`install.sh`, then one log-out and log-in), see
[`docs/install-desktop.md`](docs/install-desktop.md).

### On Windows 11, through WSL2

`tools/dev-wsl.ps1` installs a Debian WSL distro if there is none (no admin
rights or reboot needed where WSL2 already runs, as it does for Docker
Desktop), then runs `tools/dev-wsl.sh` inside it. That script installs the
packages, builds into the distro's own disk, starts PipeWire with two
pulse-tunnels to WSLg's PulseAudio server (the Windows speakers and
microphone), and opens the engine and the Qt UI through WSLg. From
PowerShell, in the checkout:

    powershell -ExecutionPolicy Bypass -File tools\dev-wsl.ps1
    # first time only: it stops after installing Debian; run `wsl -d Debian`
    # once to create your Linux user, exit, and run the line above again

The other steps take the same form (`tools\dev-wsl.ps1 STEP`): `run` (engine
and UI from the existing build), `stop`, `status`, `selftest [--tone]` (its
output is also saved, UTF-8, under `%LOCALAPPDATA%\Sonora`), `shortcut` (a
Sonora icon on the Desktop that runs `tools\sonora-wsl.cmd`), and
`user [name]`. Without a normal user every step runs as root, which works.
`user` makes the existing uid 1000, or a new `sonora`, the distro's default
user with passwordless sudo; run it again and it changes nothing. It then
restarts only the Debian distro (`wsl --terminate Debian`) so `wsl.conf` is
read, and refuses while Sonora is running. The new user's home is empty, so
the next run builds from scratch.

Or from inside the distro, in the checkout (`/mnt/c/source/sound`):

    tools/dev-wsl.sh                  # deps, build, engine + Qt UI
    tools/dev-wsl.sh selftest         # record 4 s from the mic, play it back,
                                      # print the levels of the take and of
                                      # what was sent to the speakers
    tools/dev-wsl.sh selftest --tone  # the same with a test tone, no mic
    tools/dev-wsl.sh --log FILE STEP  # any step, its output also in FILE

Two tracks record the Windows default input. Armed tracks do not monitor
their input, since a laptop's own mic and speakers feed back; disarm a track
to hear it play, or set `SONORA_MONITOR=1` with headphones on. If the take is
silent, allow desktop apps to use the microphone in Windows Settings >
Privacy & security > Microphone. This is a development path: the engine runs
with `--no-memlock`, without RT priority, and its sound goes through RDP
audio, so xruns and latency here say nothing about the appliance. The script
never shuts WSL down and leaves Docker Desktop's distros alone.

## On Windows

Sonora Setup for Windows installs the VST3 plugins, the Stick Writer (it puts
the Sonora image on a USB stick) and an optional WSL preview. It does not
install the recording engine or its interface: Windows has no audio backend for
them yet. Install, checksum, SmartScreen, upgrade and uninstall are in
[`docs/windows-install.md`](docs/windows-install.md).

## Build

Both builds need Linux; on Windows or macOS they run in a container.

    tools/build-engine.sh        # cmake + ctest
    tools/build-iso.sh           # produces iso/sonora.iso
    sudo tools/write-usb.sh /dev/sdX   # ERASES the target device

## Repository layout

| Path | Contents |
|---|---|
| `engine/` | The recording engine (`core`, `control`, `app`, `plugin_client`). C++17, CMake. |
| `common/`, `contracts/` | Shared libraries, and the interfaces between modules (ADR-0007). |
| `drivers/` | Audio backends: JACK/PipeWire and the fake used in tests. |
| `ui/` | The control-API client, key maps, terminal and Qt interfaces. |
| `plugins/` | The native plugin suite and the out-of-process plugin host. |
| `iso/` | `live-build` configuration for the bootable image. |
| `audio-stack/` | PipeWire, RT limits and kernel tuning. |
| `keymaps/` | Swappable command maps. |
| `brain/` | Decisions, format specs, research, postmortems. |
| `planning/` | Roadmap, backlog, current status. |
| `.claude/` | Agent definitions and skills that drive the build. |
| `tools/` | Build and USB scripts. |

## Reading order for a newcomer

1. [`CLAUDE.md`](CLAUDE.md) — the rules, particularly for the real-time path.
2. [`brain/INDEX.md`](brain/INDEX.md) — why things are the way they are.
3. [`planning/ROADMAP.md`](planning/ROADMAP.md) — where this is going.
4. [`.claude/OPERATIONS.md`](.claude/OPERATIONS.md) — how the work gets done.

## Licence

GPL-3.0-or-later. See [`LICENSE`](LICENSE).
