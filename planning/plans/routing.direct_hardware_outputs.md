# Plan: routing.direct_hardware_outputs - A track's output can be any hardware output, mono or stereo

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-11-15
Owner request (2026-11-15, UMC1820: 12 outputs, 20 with ADAT): "Track 1 might need to go out on channel 8, on channel 16, on channel 20."
Amends ADR-0060 (hardware output paths) and ADR-0024 section 5. Reserved: ADR-0273, protocol 91, session format 30.

## 1. Goal and user experience  (architect)
1. On any track's Out chooser (the header Out button from PR #876, the Mix strip, the New Tracks dialog) the user sees, after the Master and the aux buses, a "Hardware" group: every output the connected device actually has, by the name and number the device gives it (a mono entry per output; a stereo entry per even pair, named from its two outputs), and nothing beyond them. Channels 8, 16 and 20 were only the owner's example; a UMC1820 shows its 12 outputs, or 20 with ADAT, as the device reports them. Picking one routes the track there in one undo step.
2. Behind the scenes the pick creates, or reuses, an implicit output path (a hidden aux bus, section 3). The user never makes a bus first. Named paths made in Setup > I/O Setup also appear in the group, by name.
3. Several tracks may pick the same output; they sum. Paths may overlap (mono Out 1 and stereo Out 1-2, a path on the Master's pair): the engine adds them. No pair is exclusive any more.
4. A stereo path may start on any channel (Out 2-3 is allowed). The chooser lists the even pairs; an odd pair is made in I/O Setup (New Path, "first" field) and then listed by name.
5. The channel count and names come from the device (Hello `output_count` and `output_names`). The chooser never lists a channel the device lacks, greyed or otherwise. A track saved with a route the current device lacks (a path past `output_count`, or a stereo path with one side past it) keeps the route in the session, shows it on the strip and in the header Out button as "Out 16 (missing)" with a clear notice ("this output is not on the connected device; the track plays nowhere"), and is not offered as a choice; the user picks a listed output or the Master to fix it. It plays nowhere (a stereo path straddling the end plays its left side only). Opening the session on a bigger device clears the mark and plays again. Never refused at load.
6. A mono path takes the bus return (stereo) as (L+R) x 0.7071, which is unity for a centred mono track (pan law -3 dB per side). A stereo track to a mono path therefore sums; a mono track to a stereo path pans as always.
7. Out of scope: Master pair chooser (own BACKLOG line), per-path trim and meters ("Aux and Master meters" line), input routing, ADAT/S-MUX channel switching.
Acceptance: on a device with 20 outputs Track 1 routed to any listed output puts the signal on exactly that channel (8, 16 and 20 as examples); undo returns it; the list has exactly the device's outputs with the device's names; a session saved on 20 outputs and reopened on a 12-output device lists 12, shows Out 16 on the track as "missing" with the notice, and plays it nowhere.

## 2. Design  (visual-designer)
N/A - no new screen. The Out chooser gains a "Hardware" group in the existing menu (no unavailable entries; a "missing" label on the strip); the ui-engineer follows `.claude/context/ui.md` and the existing aux-chooser look.

## 3. Contracts and integrations  (architect + owner engineer)
Design choice (least contract churn): keep the bus-as-path model of ADR-0060 and leave the track's `Id output` unchanged. A hardware output is a path bus; "pick Out 8" creates an implicit one on demand.
- `model.h` `Bus`: add `std::uint8_t hardware_width = 2;` (1 mono, 2 stereo; meaningful only when `hardware != kNoHardwareOut`) and `bool implicit = false;` (made by RouteToHardware, hidden from the Mix window's aux strips and from I/O Setup's list, removed when empty). `operator==` extended. `hardware` may now be odd; valid when `hardware + hardware_width <= kMaxOutputChannels` (64).
- `operations.h`: `SetBusPath` gains `std::uint8_t width = 2` (the default keeps every call site compiling; an explicit SetBusPath clears `implicit`, so naming a path in I/O Setup promotes it). The overlap refusals (another path, the Master's pair) are removed; refusals for out-of-range channel, width not 1 or 2, and a path's own SetOutput stay.
- New operation in a NEW header `routing_ops.h` (one more entry in the `Operation` variant, no more): `RouteToHardware { Id strip; std::uint16_t first; std::uint8_t width; }`. `first == kNoHardwareOut` routes the strip to the Master. Otherwise it finds a path bus with the same (first, width), explicit ones first, else creates an implicit one named "Out 8" / "Out 15-16", then does SetOutput(strip, bus); then removes any implicit path left with no strip, no inbound send, default fader and pan, and no automation or inserts. One undo step. Refused when the strip is not a track with audio or an aux bus, when a new bus would pass `kMaxBuses` (loud, never silent), or when the strip is itself a path.
- The same cleanup runs after SetOutput, RemoveTrack and RemoveBus (same undo step).
- Why not AddBus + SetBusPath + SetOutput from the UI: three undo steps and a visible half-state. If the model already has a grouped-undo transaction, RouteToHardware may be built on it (implementation detail, not a contract change).
- Session format 30 (`session_file.h`, `kFormatVersion` 29 -> 30): a bus may carry `"hardware_width": 1` (omitted when 2) and `"implicit": true`, only when it is a path. A file of version 29 or lower opens as today; one that holds either key is refused. Odd `hardware` is accepted from 30 only.
- Protocol 91 (`messages.h` comment block and constant; the `kProtocolVersion` assertion in the wire tests moves): the operation codec carries `width` on SetBusPath and the new RouteToHardware; the undo window's aux bus carries `hardware_width` and `implicit` (window format: next free number at merge). A peer of 90 or lower is refused at Hello.
- Device names (owner, 2026-11-15): Hello carries `output_names`, `std::vector<std::string>` of size `output_count`, taken from the opened backend's port names (empty string where the backend gives none; the UI then shows "Out N", 1-based). It is a contract addition in the same protocol 91 (also on the engine-settings/audio-device report when the device changes, ADR-0248: the engine re-announces `output_count` and `output_names` on a device change so the chooser follows). `output_count` is unchanged. FakeEngine reports 10 names by default, and a test can set 12 or 20.
- ADR-0273 "Direct hardware outputs (session format 30, protocol 91)": Context, Decision, Rationale, Consequences, Alternatives rejected; one line in `brain/INDEX.md`; "Amended by ADR-0273" in ADR-0060's header. Alternatives rejected:
  (a) a `hardware` field on Track and on Bus beside `output`: every strip kind, the plan (a strip-to-device edge), PDC, solo, loops and the chooser would each get a second case; ADR-0060 rejected it for the same reason.
  (b) separate OutputPath objects with their own ids: new ids, operations and chooser entries for what a bus with a destination already is.
  (c) encoding a channel in `output` as a reserved id range: hides width and validity in an id and breaks the "an id names a bus" invariant that undo, loops and the Mix window rely on.
Deliverables / paths: `common/model/include/sonora/model/{model.h,operations.h,routing_ops.h,session_file.h}` and their sources, `common/model/tests/`, `contracts/api/include/sonora/api/messages.h`, the operation codec, the `kProtocolVersion` wire test plus a new `test_direct_hw_wire.cpp`, the FakeEngine, `brain/decisions/ADR-0273-direct-hardware-outputs.md`, `brain/INDEX.md`.
Reserved numbers (ADR, protocol, format): ADR-0273, protocol 91, session format 30. On 2026-11-15 main is protocol 78, session format 29 and ADR-0248; open PRs hold protocols 79, 88, 90 and ADR-0260, 0263. Recheck at launch; if another PR landed 91, the coordinator renumbers, the ADR number stays.
Acceptance: the contract PR builds `sonora_model` and the api wire tests; both operations and the undo window round-trip; a v30 file round-trips (mono, odd stereo, implicit); a v29 file with the new keys is refused; RouteToHardware undo is one step and removes the implicit bus; two tracks to one channel share one bus; the overlap ADR-0060 refused now succeeds.

## 4. DAW core  (rt-engineer)
- Plan (`playback_plan.h`, `graph_levels.cpp`): `PlanNode` gains `hardware_width` beside `hardware_out`; `MixLayout::bus_hardware` carries first and width. No new node kind; sizes unchanged (`mix_graph_size()`, scratch `3 * max_buses`).
- Sink (`session.cpp`, `NodeKind::PathOut`, near line 2088): replace the stereo `memcpy` with an accumulating add into the block's outputs, bounds-checked against `AudioBlock::output_count` per channel. Stereo adds L and R at `hardware_out` and `+1`; mono adds (L+R) x 0.7071 at `hardware_out`. Several PathOuts on one channel add; the Master's HardwareOut still runs first and assigns. Channels past `output_count` are skipped.
- Output zeroing: the sink now relies on every output channel being zero at block start. Verify where the block's outputs are cleared; if some channel is not cleared on every block, clear all `output_count` channels at the top of `process()` (a memset of preallocated buffers, RT-safe).
- `compensate()` is unchanged: every PathOut takes the Master's latency, mono or stereo.
- A route change reaches the audio thread by the existing plan swap; creating an implicit path is a model edit, so nothing allocates on the audio thread.
- RT rules: nothing allocates, locks or throws in `process()`.
Deliverables / paths: `engine/core/include/sonora/playback_plan.h`, `engine/core/src/graph_levels.cpp`, `engine/core/src/session.cpp` (already past 500 lines: the sink goes in a new `engine/core/src/path_sink.cpp`, injected as a plain function), `engine/core/tests/`.
Acceptance: the section 7 engine tests pass under `tools/build-slot.sh ... ctest -L engine`.

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)
N/A - no processor changes.

## 6. UI  (ui-engineer)
Bound to RouteToHardware, SetBusPath (width) and Hello `output_count`.
- Out chooser model (shared by the header Out button, `ChannelStrip.qml` and the New Tracks dialog): Master, aux buses (implicit paths excluded), a Hardware group of mono and stereo entries built only from `output_count` and `output_names`; no entry past the device, no greyed entries, rebuilt when the device changes.
- A strip routed to a path the device lacks shows "Out 16 (missing)" with the notice of section 1 item 5 (strip, header Out button, tooltip); the missing route is never an entry of the list. The notice has its own model role so a test can read it. The Mix window's aux strips skip `implicit` buses.
- I/O Setup: New Path gains width (Mono/Stereo) and any first channel; overlap no longer shows a refusal; implicit paths are hidden.
- New Tracks dialog: its Out choice is applied right after the tracks are created (two undo steps are acceptable if the add-tracks step has no hook for a route).
- Screenshots of every scene touched regenerated under `docs/images` and opened by the author.
Deliverables / paths: `ui/qt/qml/{ChannelStrip.qml,AuxStrip.qml}`, the header Out button QML, the New Tracks dialog QML, the I/O Setup QML, the output chooser model in `ui/qt/src/`, `ui/qt/tests/`, `docs/images/`.
Acceptance: UI tests drive the chooser with FakeEngine at 10 and 20 outputs; at 12 the list has exactly 12 mono entries with the device's names and no more; a route to Out 16 on a 12-output device reads "missing" with the notice and is not in the list; picking a listed output sends one RouteToHardware.

## 7. Tests  (tester)
Labels: model tests `model`, wire `api`, engine `engine`, UI `ui` (ADR-0007 section 7); no wall-clock waits.
- Model and contract: as the section 3 acceptance; cleanup of implicit paths after SetOutput and RemoveTrack, and kept (promoted) when a send is added or a name is given.
- Engine, in `engine/core/tests/test_direct_hw_outputs.cpp`: a track to mono Out 8 puts the signal on index 7 only, at unity for a centred mono source; stereo to Out 15-16 and to odd Out 2-3; two tracks to one channel sum; mono Out 1 plus stereo Out 1-2 add; a path on the Master's pair adds to the Master; channels past `output_count` write nothing and nothing out of bounds (ASan); a stereo path straddling the end plays the left only.
- RT regression test, written first: route changes by plan swap while processing, with the repo's allocation guard as in `test_routing.cpp`, asserting zero allocations on the audio thread; RTSan target in the micro build.
- Run `tools/micro-build.sh` and paste `tools/local-ci.sh --dry-run` in the PR (contexts model, api, engine, ui).

## 8. QA  (tester)
Track 1 to a few listed outputs (8, 16, 20 as examples) with FakeEngine at 20 outputs with device names, then at 12 (list shrinks to 12, the route shows "missing" with the notice, silence, never in the list); a device change re-announces names; undo each; one output shared by two tracks; save and reopen; a v29 session opens; naming an implicit path in I/O Setup promotes it. A pass on a real UMC1820 is unverified until someone has the device (title the PR partial if it is not run). Screenshots are not committed by QA.

## 9. Quality checks
RTSan and ASan on the engine tests; `rt-safety-auditor` on the sink and plan change; `code-reviewer` focus: the removed overlap refusals (grep `SetBusPath` callers; the monitor bus rule in `SetMonitorBus` stays for its own pair), format 29 compatibility, variant growth limited to one entry. Files under about 500 lines. Docs: one-line pointers in `.claude/context/engine-rt.md` and `ui.md`.
Unverified, handed to the researcher: (1) how many output channels the UMC1820 exposes through PipeWire/ALSA at 44.1/48 kHz and at 88.2/96 kHz with ADAT (ADAT channel count halves at double rate on this class of device); the `output_count` the engine opens must match the device mode: measure with `pw-cli` and `aplay -l` plus the engine's Hello on the real unit; (1b) what port names the backend gives the UMC1820's outputs; (2) whether output buffers are zero at each block start in every driver (read the drivers' block setup); (3) the -3 dB mono fold-down is a convention, not a measurement.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`, `gates-and-checks.md`; RT rules in CLAUDE.md. Area files: `.claude/context/model-contracts.md`, `engine-rt.md`, `ui.md`.

## 11. Dependencies and order
Contract PR (S1, merged first, carries ADR-0273) -> S2 and S3 in parallel from it (S3 may use FakeEngine) -> integrator merges into one feature branch -> S4 tests and QA -> one PR.
| Slice | Agent | Difficulty (S/M/L) | Risk (low/med/high) | Tier (haiku/sonnet/opus) | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| S1 contract: model fields, ops, session format 30, wire, FakeEngine, ADR-0273 | model/contract owner | M | high | opus | feat/direct-hw-contract (its own PR) | origin/main | common/model, contracts/api, FakeEngine, brain/ |
| S2 engine: plan width, accumulating PathOut sink, mono fold, zeroing, RT test | rt-engineer | L | high | opus | feat/direct-hw-engine | S1 branch | engine/core |
| S3 UI: Out chooser group from device names, missing-route notice, I/O Setup width, New Tracks, screenshots | ui-engineer | L | med | sonnet | feat/direct-hw-ui | S1 branch | ui/qt, docs/images |
| S4 integration tests and QA | tester | M | low | sonnet | feat/direct-hw-tests | feature branch | engine/core/tests, ui/qt/tests |
Integrator: named by the lead (opus, conflicts only).
Contract PR title: "contracts: direct hardware outputs (RouteToHardware, mono and odd paths; ADR-0273, protocol 91, format 30)"
Single PR title (feature, after the contract PR): "routing.direct_hardware_outputs: a track's Out can be any hardware output, mono or stereo"

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Odd stereo starts? | Allowed by the model and I/O Setup; the chooser lists even pairs only |
| Pair exclusive to one path? | No; paths and the Master sum into the channel |
| Mono fold-down gain | (L+R) x 0.7071, unity for a centred mono track |
| Implicit path visible? | Hidden from aux strips and I/O Setup; promoted when named |
| Channels past the device (owner, 2026-11-15) | Never listed; a saved route shows "missing" with a notice, plays nowhere, never refused at load |
| Device gives no port names | "Out N", 1-based; assumption: the backend's port names are usable labels (researcher: print them for the UMC1820) |
| Protocol 91 lands while main is 78 | The contract PR sets 91; the coordinator renumbers if another PR takes it first |
| A path's extra fader stage on a direct route | Unity by default; accepted (same as an aux path today) |
| 256-bus cap reached by implicit paths | RouteToHardware refused with a message |

## 13. Done =
- [ ] contract PR merged
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
