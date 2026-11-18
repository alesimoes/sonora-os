# Plan: drivers.multi_interface - Two or more audio interfaces, one clock, one alignment

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-11-17
Owner request 2026-11-17: two or more interfaces at once (e.g. two 18-in USB
units), "especially the clock sync, because it matters even for tracks with
and without plugins". Every track, every device, sample-aligned.

Reserved numbers: ADR-A (multi-device clock domains and alignment), protocol
version, session-format version - **to be reserved by the coordinator** at
dispatch. This plan never picks them; it calls them ADR-A, PROTO+1, FMT+1.

Facts this plan stands on (grep-verified 2026-11-17, not re-researched):
the engine records from one device; `select_device()` refuses two units and
names both unless `--device`; units show as `X` and `X (2)` in unstable order
(`brain/research/multichannel-usb-interfaces.md`); `alsa_card_unit()`
(`drivers/support/include/sonora/alsa_card.h:54`) gives a boot-stable key,
serial usefulness unverified; plugin PDC exists (`latency_frames`,
`compensation_frames`, `master_latency_frames` in
`contracts/api/include/sonora/api/state_block.h`; ADR-0012/0022/0024, hardware
outputs ADR-0060); round-trip measurement ADR-0019; external clock source
ADR-0125 (`drivers/clock`, item `drivers.sync.clock`); backend contract
`contracts/backend/include/sonora/audio_backend.h` (single device:
`choose_capture_device`, one `sample_rate()`, one `xruns()`); no drift
handling anywhere.

## 0. Decision (goes into ADR-A with the contract PR)

### 0.1 Architecture: three routes, one chosen

| Route | What it is | What it costs us later |
|---|---|---|
| A. PipeWire aggregation (combine-stream / module-loopback with adaptive resampling) | The OS builds one virtual device; the engine sees one device as today | Latency of the follower path is PipeWire's, adaptive and **not reported to us per sample**: the resampler's delay drifts with its servo, so PDC cannot guarantee sample alignment (the owner's acceptance criterion). Failure of one unit degrades silently inside PipeWire (the combined node keeps running with silence) - the worst failure mode for a take. Behaviour changes with PipeWire versions we do not control on unseen hardware. Cheap to start (config in `audio-stack/`), expensive forever. |
| B. Engine-level multi-device, engine owns one master clock, resamples followers | Each device is its own backend stream; one is the master (drives `process()`), each follower has an SPSC ring and an engine-owned fixed-latency resampler whose ratio a servo trims | We own drift estimation and a resampler (one module, testable with a fake). Latency per follower is known exactly (ring target + resampler group delay, constants), so PDC folds it. Device loss is detected per device and reported loudly. Cost: one new module (`engine/clock_domain`), a backend contract change, ~1 extra buffer of latency on followers. |
| C. Require shared hardware clock (word clock / ADAT) and treat devices as one | No drift; still two streams but phase-locked | Not every user has word clock; two USB units with word clock still have two USB streams with independent buffer timing, so the engine still needs per-device rings and latency alignment, only without resampling. |

**Decision: B is the primary route, with C as its zero-drift special case.**
When ADR-0125 reports the follower locked to the master's clock (word
clock/ADAT/S/PDIF), the servo is pinned to ratio 1.0 and the resampler runs
as a pure fixed delay (bit-transparent copy, no interpolation). Same code
path, same latency accounting, no second architecture. Route A is rejected
for recording; it stays allowed only as a user's own PipeWire config outside
Sonora, unsupported.

### 0.2 Clock-domain model

- **Master**: one device drives the period (`process()` runs on its
  callback). Default: Interface 1 (the lowest stable unit key); the user may
  pick another in settings. If an ADR-0125 external source is selected on a
  device, that device is preferred as master (the house clock enters there).
- **Followers**: their backend callback (separate RT thread) only copies
  frames into / out of a preallocated SPSC ring per direction. No processing,
  no allocation, no lock (CLAUDE.md RT rules).
- **Drift measurement**: on every master period the engine reads each
  follower ring's fill level (atomic) and the follower's frame counter with
  its timestamp; a PI servo filters fill error (target = half ring) and sets
  the resampler ratio (bounded to +-1000 ppm; USB class-compliant units are
  expected within +-100 ppm - **assumption**, see 0.6). Ratio updates are
  smoothed so the resampler's effective delay changes by < 1 sample per
  second, and the accumulated phase is integrated exactly so the record
  offset stays known to the sample.
- **Start**: devices open, all rings prefilled to target with silence, the
  servo runs a lock phase (estimate ratio from frame counters over a fixed
  number of master periods, counted in periods, not wall time). Record-arm
  is refused until every follower reports `locked` - fail loudly at start,
  never record unaligned.
- **Xrun on a follower** (ring under/overflow or backend xrun): counted per
  device; the ring is re-centred by inserting/dropping frames and the exact
  frame count of the discontinuity is recorded in the take's marker list
  (same mechanism as `clock_discontinuities()`), so the take is never
  silently shifted. Recording continues; the UI shows the device's red flag.
- **Device unplugged mid-take** (ADR-0007 DeviceGone behaviour): a
  follower gone -> its tracks write silence from that frame, take files
  are closed cleanly at that point and the take is kept; transport keeps
  running on the master; loud banner "Interface 2 lost at <timecode>". The
  master gone -> transport stops as today (DeviceGone), every take is
  flushed and kept. Never block, never lose the other devices' audio.
- **ADR-0125 composition**: ClockGuard is checked per device. A device
  set to an external source and unlocked refuses record as today. Two devices
  both locked to the same external source -> servo pinned (route C). A
  device on external clock but not the master -> still a follower,
  resampled, unless locked to the same source as the master.

### 0.3 Latency alignment (one target)

Every signal path gets one total latency in frames at the master rate:

`path_latency = input_latency(dev_in) + domain_latency(dev_in) + plugin_latency(chain incl. sends/buses) + output_latency(dev_out) + domain_latency(dev_out)`

- `input_latency/output_latency(dev)`: from ADR-0019 loopback, measured
  **per device**, stored in machine config keyed by the boot-stable unit key
  (`alsa_card_unit()`), with the reported (ALSA/PipeWire) latency as a
  flagged fallback until measured.
- `domain_latency(dev)`: 0 for the master; ring target + resampler group
  delay (constants) for followers.
- **Playback PDC** (owner's rule): every track's plugin latency is padded to
  the max over all tracks (3/7/15 ms -> +12/+8/+0 ms); then each output
  device is padded so all outputs leave aligned: output devices get
  `max(out_latency + domain) - own`.
- **Record offset compensation**: a take recorded on device B is written at
  timeline position `t - (input_latency(B) + domain_latency(B) + max_output_path)`
  the same way device A's is, so recording A and B together lands
  sample-aligned, and overdubs line up with what was heard.
- **Monitoring**: input monitoring through plugins carries the same
  compensation as playback (it is a track path); low-latency monitor mode
  (if on) is documented as unaligned by design.
- **Hardware output paths (ADR-0060)** fold `output_latency(dev)` the same way.

Plugin PDC edge cases (rt-engineer, tested with the fake):
- latency changes at runtime: new compensation is computed off the RT thread,
  published as a new state block; delay lines are preallocated to the max
  (session cap) and the change is applied at a period boundary with a short
  crossfade; while recording, the change is applied and logged in the take
  marker list (never shift recorded audio silently).
- plugin reports 0 then a value: same path as runtime change.
- bypass: a bypassed insert keeps its reported latency (delay stays) so
  bypass never shifts timing; documented in ADR-A.
- sends / aux / bus summing: each summing point aligns its inputs to the max
  arriving latency; the bus's own latency adds downstream (graph longest-path
  computed off-thread).
- parallel paths (ADR plugins.graph.parallel): branches padded to the
  longest branch before summing.
- sidechain keys: the key is delayed to match the processed signal's arrival
  at that insert; if the key arrives later than the signal (cannot be
  compensated without delaying the main), the main is delayed and the extra
  added to that track's latency.

### 0.4 Device identity and channel map

- UI names: "Interface 1", "Interface 2" ... by sorted boot-stable unit key;
  I/O numbered globally "Input 1..N", "Output 1..N" (Interface 1's channels
  first). No brand, no raw port names in UI strings.
- Session stores, per track input/output: `{unit_key, channel}` plus the
  global number for display. Machine config stores `unit_key -> Interface N`
  and its latencies.
- Reopen with a device missing: dialog with **Skip** (tracks on the missing
  interface open with input/output "none", kept in the session and
  re-bound automatically when that unit key is back) or **Stop** (do not
  open), same pattern as missing media.

### 0.5 Real-time rules on everything above

Follower callbacks, rings, resampler, servo update and delay lines run on RT
threads: all buffers sized at session/device open (ring = 4 periods per
direction per device, resampler state fixed, delay lines at the session cap),
no alloc, no lock, no log, no throw; cross-thread data through atomics and
SPSC rings; ratio and latency updates published as state blocks. A short
ring write is an overrun: counted, never blocking. Device open/close, lock
phase decisions and latency recomputation happen on the control thread.

### 0.6 Unverified (assumptions with the measurement that settles each)

| Assumption | Measurement (who) |
|---|---|
| Two USB class-compliant units drift within +-100 ppm and stably (servo bound 1000 ppm is ample) | Run both units 1 h, log frame counters vs CLOCK_MONOTONIC; drift ppm and its variance (researcher script, owner runs on hardware) |
| USB period jitter fits in a 4-period ring at 128 frames/48 kHz | Same run: histogram of follower callback interval and ring fill min/max (owner hardware) |
| `alsa_card_unit()` key stays stable across reboots and port swaps for two identical units; serial exposed or not | Reboot 5 times, swap ports; record key per unit and `/sys/.../serial` (owner hardware, researcher writes the steps) |
| PipeWire can expose each unit as a separate node opened by the engine with its own driver (not forced into one graph driver that already resamples) | Researcher: read PipeWire docs/source for node driver assignment and `node.group`/`node.lock-rate`; confirm on the image with two devices (owner hardware) |
| ADR-0019 loopback precision per device is within 1 sample | Loopback cable on each unit, 10 runs, spread (owner hardware) |
| Resampler (windowed-sinc, fixed taps) CPU fits: 18 ch x 2 directions at 48 kHz under 3 % of one core | Benchmark on the fake (rt-engineer, CI-runnable) |

## 1. Goal and user experience  (architect)
User plugs two (or more) interfaces. Settings lists Interface 1, Interface 2,
the clock master and each one's lock state; inputs are Input 1..36. Arming is
refused with a reason until every interface is locked. Recording from both
lands sample-aligned with each other and with playback, with or without
plugins. Losing a follower mid-take keeps the take and says so.
Out of scope: Windows/WASAPI multi-device, MIDI, surround, network audio,
PipeWire-aggregate route.
Acceptance: QA scenarios in section 8 pass on the fake; owner hardware steps
in section 12.

## 2. Design  (visual-designer)
Settings "Interfaces" panel: list (name, channels, clock master radio, lock
LED, drift ppm, xruns, measured latency + "Measure" button), I/O pickers
showing global numbers grouped by interface; missing-interface dialog
(Skip/Stop). Deliverables: spec in `docs/design/interfaces-panel.md`,
screenshots generated by the daemon (`shots.py`), not committed.
Acceptance: spec reviewed by ui-engineer; no brand strings.

## 3. Contracts and integrations  (architect + owner engineer) - FIRST PR
Deliverables / paths:
- `contracts/backend/include/sonora/audio_device_set.h` (new; do not grow
  `audio_backend.h`): `DeviceId{unit_key}`, `DeviceInfo{id, display_index,
  in_channels, out_channels, sample_rate, reported_in/out_latency}`,
  `DeviceSet` interface (enumerate, open(master, followers), per-device
  `xruns()`, `frames()`, `state()` {running, locked, gone}), follower
  `DeviceStream` SPSC endpoints. `AudioBackend` stays as the single-device
  case (one-device DeviceSet adapter) so nothing existing breaks.
- `contracts/api/include/sonora/api/state_block.h`: per-device block
  (lock state, ratio ppm, ring fill, xruns, domain latency, in/out latency) -
  appended, fixed max devices (8) sized at creation.
- Wire: PROTO+1 messages `devices.list`, `devices.set_master`,
  `devices.measure_latency` (reuses ADR-0019 job); session FMT+1: track I/O
  as `{unit_key, channel}`; machine config `interfaces.json` with latencies.
- `contracts/backend/testing/fake_device_set.h`: N devices, per-device drift
  ppm, jitter pattern, in/out latency, scripted unplug at frame F; driven by
  a step function (no threads, no wall clock).
- ADR-A (this section 0) and contract test `contracts/backend/tests/test_fake_device_set.cpp`.
Reserved numbers: ADR, protocol, format - by the coordinator.
Acceptance: `ctest -L contracts` green; fake reproduces drift exactly (frame
count after N steps = N*(1+ppm) to the frame).

## 4. DAW core  (rt-engineer)
- S2 `engine/clock_domain/`: SPSC ring per follower direction, fixed-tap
  resampler with variable ratio, PI servo, lock phase, xrun re-centring with
  discontinuity markers. Pure, injected `DeviceSet`.
- S3 `engine/` alignment: latency graph (longest path off-thread, sends,
  buses, parallel, sidechain), per-device input/output terms, record offset
  compensation, runtime latency change at period boundary.
- S4 `engine/` session/device binding: open DeviceSet, master selection,
  DeviceGone per device, missing device on reopen (state for the dialog),
  `select_device()` no longer refuses two units.
- S5 `drivers/` backend: real DeviceSet over PipeWire/ALSA (one stream per
  unit, keyed by `alsa_card_unit()`), ADR-0125 lock fed into the servo pin.
Acceptance: RT rules hold (RTSan clean on the new targets).

## 5. Plugins, DSP, host  (dsp-engineer)
Resampler kernel review (S2 owns it) and host latency reporting edge cases
(0-then-value, bypass keeps latency). No new processor. CPU: resampler
benchmark in 0.6.

## 6. UI  (ui-engineer)
S6: Interfaces panel, I/O pickers with global numbers, lock/arm refusal
reason, lost-interface banner, missing-interface Skip/Stop dialog, per-track
PDC display (the open progress follow-up) - bound to section 3 wire.

## 7. Tests  (tester)
Labels: contracts, engine, drivers, ui. All on the fake, deterministic, no
wall-clock:
- owner's PDC rule: tracks with 3/7/15 ms plugins -> impulses land at the
  same sample in the bounce (exact equality).
- same with track inputs on Interface 2 at +80 ppm and different in/out
  latencies: recorded impulses from both devices land at the same timeline
  sample (+-0); after 10 min simulated drift still +-0 phase error (sub-sample
  bounded by 0.5).
- servo converges from 0 to +-200 ppm within K periods; ratio bounded.
- follower xrun -> marker with exact frame count; master unaffected.
- unplug follower mid-take -> take kept, silence from frame F, banner state.
- runtime latency change, 0-then-value, bypass, send/bus, parallel, sidechain.
- ADR-0125 both locked -> ratio exactly 1.0, output bit-identical delay.
- reopen with missing device -> Skip binds none, rebinds on return.
`tools/local-ci.sh --dry-run` pasted by the tester in the PR.

## 8. QA  (tester)
On the fake (2 and 3 devices): record a click on both, bounce, compare;
change master; unplug; reopen missing; latency change while recording.

## 9. Quality checks
RTSan + TSan on `engine/clock_domain` and the follower callback path;
rt-safety-auditor (opus) on S2, S3, S5; resampler benchmark; files < 500
lines (latency graph and servo in separate files); docs:
`brain/research/multichannel-usb-interfaces.md` updated, user doc page.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`; CLAUDE.md RT rules; ADR-0007 module DAG
(`engine/clock_domain -> contracts/backend, common/base`).

## 11. Dependencies and order
Delivery grouped by context (two PRs in the drivers/engine context, plus
the research slice which does not block):
1. PR 1 (contract): S1. Merged first.
2. PR 2 (feature, one PR, integrator merges S2-S6 sub-branches): engine +
   driver + UI together, since a half (engine without UI) is not end to end.
3. R1 researcher in parallel with S1; its hardware steps go to the owner.

| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| S1 contract + fake + ADR-A | rt-engineer | M | high | opus | contract/multi-interface | origin/main | contracts/backend, contracts/api, brain/decisions |
| S2 clock domain (ring, resampler, servo) | rt-engineer | L | high | opus | feat/mi-clock | S1 | engine/clock_domain |
| S3 latency alignment / PDC fold | rt-engineer | L | high | opus | feat/mi-pdc | S1 | engine/ (latency graph, record offset) |
| S4 session/device binding, DeviceGone | rt-engineer | M | high | opus | feat/mi-session | S1 | engine/ session, common/model I/O |
| S5 real DeviceSet backend + ADR-0125 pin | rt-engineer | M | high | opus | feat/mi-backend | S1 | drivers/, audio-stack/ |
| S6 UI panel, pickers, dialogs, PDC display | ui-engineer | M | med | sonnet | feat/mi-ui | S1 | ui/ |
| S7 tests (section 7) | tester | M | med | sonnet | feat/mi-tests | S1 | tests per module |
| R1 measurement steps (0.6) | researcher | S | low | haiku | research/mi-measure | origin/main | brain/research |
Integrator: integrator (opus, RT path).
Single PR title: "drivers.multi_interface: two or more interfaces, one clock, sample-aligned PDC (ADR-A)" - partial for hardware validation, title says so if 0.6 is unmeasured.

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Which device is master | Interface 1 (lowest unit key); external-clocked device preferred; user override |
| Max devices | 8 (state block fixed size) |
| Ring size | 4 periods per direction; revisit after jitter measurement |
| Resampler quality | 32-tap windowed sinc, bypassed (copy) when locked to a shared clock |
| Arm while a follower is not locked | refused with reason |
| Bypassed plugin latency | kept (no timing jump) |
| Low-latency monitor mode alignment | documented unaligned; off by default |
| Different sample rates per device | refused at open: all devices must run the master rate |
| Serial not exposed | key by `alsa_card_unit()` (USB path); swapping ports re-asks via Skip dialog |
| PipeWire forces a single driver (0.6 row 4 false) | open units via ALSA directly through the backend (ADR-0125 already uses ALSA mixer); decided after R1 |

Waits on the owner (hardware, after PR 2 on the fake): two real units:
1 h drift/jitter log, reboot/port-swap identity test, per-unit loopback
latency, a recorded click on both units compared in the bounce.

## 13. Done =
- [ ] contract PR merged
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
- [ ] owner hardware steps reported (or PR title says partial)
