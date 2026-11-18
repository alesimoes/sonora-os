# ADR-0289: Two or more audio interfaces - one clock master, resampled followers, one alignment target

- Status: Accepted (architect sign-off 2026-11-17, plan `drivers.multi_interface`)
- Date: 2026-11-17
- Amends: ADR-0007 §4.2 (the backend seam gains `DeviceSet`), ADR-0248 (one
  device at a time stays the single-device case)
- Composes with: ADR-0019 (round-trip measurement, now per interface),
  ADR-0060/0273 (hardware output paths), ADR-0125 (external clock source),
  ADR-0012/0022/0024 (plug-in delay compensation)
- Progress item: `drivers.multi_interface` (this ADR lands with slice S1, the
  contract; S2-S6 build on it)

## Summary

- Sonora records and plays through two or more interfaces at once (two
  18-input USB units, say), every track sample-aligned with every other,
  with or without plug-ins.
- **Route B**: the engine opens each interface as its own stream. One is the
  **clock master** (its period drives `process()`); every other is a
  **follower** whose backend thread only copies periods into and out of
  preallocated SPSC rings. The engine resamples each follower to the
  master's clock with a fixed-latency resampler whose ratio a PI servo trims
  from the ring fill. Two interfaces locked to the same word clock
  (ADR-0125) pin the ratio to exactly 1: the same path as a pure delay
  (route C as a special case).
- **One alignment target**: every path's latency is input + domain + plug-in
  chain + output + domain, all known in frames; playback, record offset and
  monitoring fold it the same way, so recording on two interfaces at once
  lands at the same timeline sample.
- **Contract (this PR)**: `contracts/backend/include/sonora/audio_device_set.h`
  (`DeviceSet`, `DeviceStream`, `DeviceInfo`, `DeviceId{unit_key}`), state
  layout 11 (`InterfaceState` x 8), protocol 101 (`devices.list`,
  `devices.set_master`, `devices.measure_latency`, `EventKind::DeviceSet`,
  capability `audio.device_set`), session format 32 (a track's
  `input_unit`), window format 26, and `FakeDeviceSet`, stepped without
  threads or clock.
- **Old behaviour kept**: `AudioBackend` is unchanged and remains the
  single-device case. An engine without `audio.device_set` records from one
  device as before; a version 31 session opens unchanged, every track on the
  master; a build of 31 or older refuses a version 32 file whole.

## Context

The engine records from one device. `select_device()` refuses two USB units
and asks for `--device`; units of one model appear as `X` and `X (2)` in
probe order. The owner asked on 2026-11-17 for two or more interfaces at
once, "especially the clock sync, because it matters even for tracks with
and without plugins". Two USB units each run from their own crystal: tens
of ppm apart, so a minute of recording drifts by thousands of samples unless
something resamples one of them. Nothing in the engine measures or
corrects drift today.

## Decision

### 1. Route B, with route C as its zero-drift case

| Route | Why not / why |
|---|---|
| A. PipeWire aggregate device | Rejected for recording: the follower's resampler delay moves with PipeWire's own servo and is not reported per sample, so delay compensation cannot guarantee sample alignment; a lost unit degrades silently into silence inside the combined node; behaviour changes with PipeWire versions. A user's own PipeWire config outside Sonora stays possible, unsupported. |
| B. Engine-level multi-device | **Chosen.** Each device its own stream; we own drift estimation and one resampler module, testable on a fake; follower latency is constant and known; device loss is per device and loud. Cost: `engine/clock_domain`, this contract, about one extra period of latency on followers. |
| C. Shared word clock only | Not every user has word clock, and two USB streams on one clock still need per-device rings and alignment. Kept as B's special case: ratio pinned to 1.0, bit-transparent delay. |

### 2. Clock domains

- **Master**: Interface 1 (the lowest unit key) by default; the operator may
  choose another (`devices.set_master`); a device on an ADR-0125 external
  source is preferred, since the house clock enters there.
- **Followers**: their `DeviceStream::transfer()` only copies; no
  processing, allocation, lock or log.
- **Drift**: every master period the engine reads each follower's ring fill
  and frame counter (`DeviceSet::frames()`); a PI servo holds the fill at
  half the ring and sets the ratio, bounded to +-1000 ppm, smoothed so the
  effective delay moves by under one sample per second, phase integrated
  exactly so the record offset stays known to the sample.
- **Start**: rings prefilled with silence; a lock phase counted in master
  periods, never wall time. **Arming is refused until every follower is
  locked** (`InterfaceLock::Locked` or `Pinned`).
- **Follower xrun**: counted per interface; the ring is re-centred and the
  exact frame count of the jump goes into the take's marker list, as
  `clock_discontinuities()` does. Recording goes on.
- **Unplug**: a follower gone writes silence from that frame on its tracks,
  closes their files cleanly and keeps the take, while the master runs on;
  the operator sees "Interface 2 lost at <timecode>" as a held notice. The
  master gone stops the transport as DeviceGone does today, every take
  flushed and kept.
- **ADR-0125**: ClockGuard per device; an unlocked external source refuses
  record as today; two interfaces locked to the same source pin the ratio.
- **One rate**: every interface runs the session's rate; `open()` refuses a
  set that cannot (no per-device rate conversion).

### 3. One alignment target

`path_latency = input(dev_in) + domain(dev_in) + plugins(chain, sends, buses)
+ output(dev_out) + domain(dev_out)`, in frames at the master's rate.

- `input`/`output`: ADR-0019's loopback per interface, kept in the machine's
  `interfaces.json` by unit key; the driver's report as a flagged fallback.
- `domain`: 0 on the master; ring target + resampler group delay (constants)
  on a follower.
- Playback pads every track to the longest plug-in path, then every output
  interface to the longest output path. A take on interface B is placed at
  `t - (input(B) + domain(B) + longest output path)`, as one on A is.
- Monitoring through plug-ins carries the same compensation; low-latency
  monitoring is documented unaligned. Hardware output paths fold
  `output(dev)` the same way.
- Plug-in edge cases (S3): a latency change is computed off the audio
  thread and applied at a period boundary with a short crossfade, logged in
  the take's markers while recording; 0-then-a-value is the same path; a
  bypassed insert keeps its latency, so bypass never moves timing; summing
  points align to their latest input; parallel branches pad to the longest;
  a late side-chain key delays the main and adds to the track's latency.

### 3.1 As built (S3)

- `engine/core` `align_devices()` (control thread) turns per-device input,
  output and domain latencies into an input pad and an output pad per
  device: every input is delayed to the slowest input path, every output to
  the slowest output path. One round trip then holds for every device:
  `record_latency = input_path + output_path`, which is the L the control
  thread hands `Session::set_input_latency()` (ADR-0019), so a take on any
  interface is placed the same way. `target_frames` adds the plug-in
  graph's `compensation_frames`.
- The result rides in `PlaybackPlan::devices` (ADR-0009 swap); the
  session's `DevicePad`, sized at construction (`PlaybackConfig::
  device_pad_*`), delays its inputs before anything reads them and its
  outputs after everything wrote them, so monitoring, recording, playback,
  the latency probe and ADR-0060 paths all carry it. A changed pad lands at
  the next block, crossfaded over 64 frames.
- Padding inputs (rather than per-device record offsets) costs the faster
  interface's input monitoring the difference in input latency; it keeps
  monitoring aligned across interfaces, which is the rule above.
- The plug-in graph's cases stay `compensate()`'s: summing points and
  parallel branches take their latest input, a late side-chain key delays
  the signal (ADR-0058, `test_key_edges`), a bypassed insert keeps its
  reported latency because the host reports it whatever the bypass.

### 4. Identity, wire and state

- A unit is named by its **boot-stable unit key** (`alsa_card_unit()`:
  serial, `\x01`, bus path), never by card index or server node name. The
  interface shows "Interface 1..N" by sorted key and numbers I/O globally
  ("Input 1..N", Interface 1's first). No brand or port names.
- `backend::unit_key_problem()`: 1-256 bytes, no tab, newline, CR or NUL
  (the key is a wire text field); other control bytes, such as the `\x01`,
  are kept as they are.
- **State layout 11**: `kMaxInterfaces` (8) `InterfaceState` slots after the
  aux buses, always present, so the block's size never depends on what is
  plugged in. Each word stands alone outside the seqlock (display index,
  lock, master, ratio in ppb, ring fill, xruns, domain/in/out latency,
  measured). A slot with display index 0 is unused.
- **Protocol 101**: `devices.list`, `devices.set_master <unit key>`,
  `devices.measure_latency <unit key>` (ADR-0019's job on one interface),
  `EventKind::DeviceSet` = 15 (a refusal line, then one line per
  interface), capability `audio.device_set`. An older peer is refused at
  Hello, and an older decoder refuses kind 15.
- **Session format 32**: an audio track's `input_unit`, written only when
  it is not the master's. `input` channel indices are that interface's own.
  The interface's global number is derived at run time, not stored.
  Window format 26 and the operation codec's `TrackMix` carry it the same
  way (absent = master; `""` refused).
- **Reopen with an interface missing** (S4): a dialog with Skip (the track
  opens with input none, keeps its `input_unit`, and is rebound when the
  unit returns) or Stop, the same pattern as missing media.

### 4.1 As built (S4)

- `engine/control` `InterfaceMap` (`device_binding.h`) numbers the units
  present by key ("Interface N") and lays their channels end to end: the
  session's flat input and output lists are "Input/Output 1..N",
  Interface 1's first, whichever unit is the master. A track's
  `{input_unit, input}` resolves to that flat number in
  `PlaybackController` (`set_interfaces()`, used by `apply_mix()` and every
  plan); an absent unit gives `kUnboundInput`, so the track neither captures
  nor monitors, keeps its `input_unit`, and binds again under the next map
  that holds the unit. `bind_tracks()` and `missing_interface_notice()` are
  the engine half of the Skip/Stop dialog (S6 shows them);
  `unbound_arm_refusal()` refuses arming such a track.
- `DeviceSetHost` (`device_set_host.h`) is the master's ProcessCallback: the
  clock domain first, then one flat block to `Session::process()`. A
  follower the set reports Gone reads silence from that period, the take
  runs on and is kept, and `poll()` reports the interface and frame once.
  The master gone (`fatal()`): `poll()` reports it and
  `stop_after_master_loss()` stops the transport, closing every take, as
  ADR-0007's DeviceGone does for one device. `arm_refusal()` (via
  `gate_record()` / `gate_arm()`) refuses a take or an arm until every
  follower is Locked or Pinned, naming the interface. `align()` feeds
  `align_devices()` the measured or reported latencies and the domain's,
  sets the session's input latency to the shared round trip and hands
  `PlaybackController::set_devices()` the device pads.
- Output binding stays per interface span (no per-track output unit): a
  track's output is a bus or the Main, and hardware outputs are numbered
  globally from the map. No session, window or protocol format changed.
- Not yet: follower outputs (the session writes them to scratch until S5's
  output path), the real DeviceSet and `engine/app` wiring (S5), the dialog,
  banner and pickers (S6).

### 5. The contract (`audio_device_set.h`)

- `DeviceSet::enumerate()` (numbered by `number_devices()`),
  `open(config, master ProcessCallback, follower DeviceStreams)`,
  `activate()`, `deactivate()`; `device_count()`, `sample_rate()`,
  `buffer_frames()`; per device, any thread, lock- and allocation-free:
  `frames()` (the device's own frame clock), `xruns()`, `state()`
  (`Closed`, `Running`, `Gone`); `fatal()` only for the master or the set.
- Servo lock is the engine's notion, not the backend's: it is published as
  `InterfaceLock` in the state block, not as a `DeviceState`.
- `device_set_config_problem()` is shared, so every backend and the fake
  refuse alike: more than 8, a key twice, a key not present, a rate other
  than the session's, a malformed key.
- `AudioBackend` is not changed. S4 wraps a one-device set around it, so an
  engine that knows only `AudioBackend` and one that drives a `DeviceSet` of
  one device behave the same.

### 6. The fake

`FakeDeviceSet` (`contracts/backend/testing`): N devices with drift in ppb
(follower clock = `floor(master_frames * (1e9 + ppb) / 1e9)`, exact for any
length), a lateness pattern per follower (never early), true in/out
latency, scripted clicks, scripted unplug at a device frame, injected
xruns. `step()` is one master period then every follower period its clock
has completed; it allocates nothing (tested by counting `operator new`),
locks nothing and needs no thread or clock, so every test is deterministic.

### 7. Real-time rules

Follower callbacks, rings, resampler, servo update and delay lines run on
audio threads: every buffer sized at session or device open (ring = 4
periods per direction per interface, resampler state fixed, delay lines at
the session cap); no allocation, lock, log or throw; data crosses threads
through atomics and SPSC rings; ratio and latency reach the interface
through the state block. A short ring write is an overrun, counted, never
waited on. Opening, closing, lock decisions and latency recomputation are
the control thread's.

## Consequences

- One new module, `engine/clock_domain` (S2), with its dependency edge
  `engine/clock_domain -> contracts/backend, common/base`.
- Followers carry about one period more latency than the master; it is
  folded into compensation, never left as an offset.
- Track **outputs** stay on bus and hardware-path numbers in this format;
  binding an output path to a unit is S4's, and if it needs a file key it
  comes with its own format version.
- `FakeEngine` does not implement `devices.*` yet; it answers them as
  unimplemented commands until S6.

## Unverified (each with the measurement that settles it)

| Assumption | Measurement |
|---|---|
| Two class-compliant USB units drift within +-100 ppm, stably | 1 h run, frame counters against CLOCK_MONOTONIC (owner hardware) |
| USB period jitter fits a 4-period ring at 128 frames, 48 kHz | Same run: callback interval and ring fill histogram |
| `alsa_card_unit()` stays stable across reboots and port swaps for two identical units | 5 reboots, port swaps, key and sysfs serial recorded |
| PipeWire lets each unit be its own driver node | Researcher: node driver assignment, `node.group`, `node.lock-rate`; confirm on the image |
| ADR-0019 loopback per unit is within 1 sample | Loopback cable per unit, 10 runs |
| 32-tap resampler, 18 ch x 2 directions at 48 kHz, under 3 % of one core | Benchmark on the fake (CI) |

## Amendment (2026-11-18): real-time marks and the unassigned/lost lists

Asked after the S2 real-time audit and the S4 report; no new ADR number.

- **Real-time marks.** `DeviceSet::frames()`, `xruns()` and `state()` are
  `SONORA_RT` (`[[clang::nonblocking]]`): the master's `process()` path
  (`ClockDomain::process()`, `DeviceSetHost::process()`) calls them. The
  contract still promises lock-free atomics, no lock, no allocation; every
  implementation (`FakeDeviceSet`, the clock domain's scripted test set, S5's
  real backend) carries the mark, so clang's `-Wfunction-effects` checks
  them. `SincResampler::consumed()` and its inline siblings are marked too
  (RTSan flagged `consumed()` on main).
- **Wire, protocol 102.** S4 could carry the missing-interface and loss
  notices only as text in `DeviceSetReport::refused`. The report now has two
  bounded lists: `unassigned` (`{display_index or 0 when the unit is
  absent, unit_key, track ids}`, at most `kMaxInterfaces` units of
  `kMaxUnassignedTracks` = 1024 ids) for S6's Skip/Stop dialog and the
  per-track marks, and `lost` (`{display_index, master, frame}`, at most
  `kMaxInterfaces`) for the held "Interface N lost at <time>" banner, the
  time formatted by the interface from the frame. On the text they follow
  the interface lines after an empty line, tagged `unassigned` / `lost`;
  with both empty the text is 101's byte for byte.
- **Not on the audio thread.** The lists are built on the control thread
  from `bind_tracks()` and `DeviceSetHost::poll()`, which already copy out
  of preallocated atomics; nothing new runs in `process()`.
- **Old behaviour.** A 101 engine never writes the lists; the interface then
  shows the text notice in `refused` as before. Peers of different protocol
  versions are refused at Hello as for every bump. Runtime only: no state
  layout, session or window format change.

## Amendment (2026-11-18): the real backend, as built (S5)

- **Route for the real set: ALSA directly, until R1 says otherwise.**
  `drivers/alsa` `AlsaDeviceSet` opens every USB interface as its own mmap
  duplex on its own SCHED_FIFO thread (`src/alsa_set_stream.cpp`), so each
  runs on its own hardware clock. A JACK/PipeWire client per unit would run
  on the graph's one driver, which resamples the other units with a delay
  we are not told (route A by the back door); whether PipeWire can give each
  unit its own driver is the open row of "Unverified", measured on the
  owner's hardware. Like `AlsaBackend` (ADR-0053) it needs the cards free.
- Units are keyed by `alsa_card_unit()` with its separator written `@`
  (`printable_unit_key()`): the wire writes a control byte as a space and
  could not name the unit back. Two cards with one key are both left out
  (neither could be named); a card with no key is left out; at most eight,
  by key. `open()` refuses, naming the interface, a card that grants another
  rate or another period than the master; a deactivated set opens again
  (that is how `devices.set_master` moves the master).
- **Follower outputs** (`engine/clock_domain` `FollowerOutput`): the master
  pushes the session's outputs for a follower into an SPSC ring; the
  follower's thread renders them through the same 32-tap resampler at the
  inverse of the input servo's ratio, so one clock estimate steers both
  directions. Same prefill as the input, so `domain_frames` covers both. No
  servo of its own: a trim on this ring's fill was tried and walked the
  delay by frames, because the callback phase makes that fill a poor
  measure; a fill two periods off where it settled is recentred, counted.
  Pinned (ADR-0125): ratio exactly 1, a bit-exact copy (tested).
- **The ADR-0125 pin**: `DeviceSetHost::apply_clocks()` takes each
  interface's `DeviceClock` (external, source, locked) and pins a follower
  exactly when it and the master report the same external source, both
  locked (`shares_clock()`, `device_clock_pin.h`). Nothing feeds it on a
  real machine yet: there is no libasound `ClockMixer` behind
  `AlsaClockControl`, so until one lands every follower is resampled, which
  is correct on a shared clock too, only not bit-transparent.
- **Engine wiring**: `engine/app` `--backend multi` (`MultiInterface`)
  builds the set and a `DeviceSetHost`; `MultiDeviceBackend` is the one
  `AudioBackend` the engine drives, reporting every interface as ports of
  one device, "Interfaces", numbered globally, so the single-device paths
  (`select_device()`, output names) see one device. The arm gate wraps the
  engine's `may_record`. `DeviceSetControl` (server control thread) answers
  `devices.list`, `devices.set_master` (refused while a take records),
  keeps the DeviceSet event standing, fills `unassigned` from
  `bind_tracks()` and `lost` from `poll()`, and posts each loss as a held
  notice. `devices.measure_latency` is refused with its reason: per-unit
  loopback and `interfaces.json` are not built yet. The default backends
  (jack, alsa, fake) are byte-for-byte as they were.
