# Plan: automation-bus-master-send-playback - Play mute, send, aux-return and Master lanes (#317)

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect, 2026-12-15

BACKLOG: (#317) "Plan builder and audio thread play mute, send level/pan,
aux-return and Master lanes (Track 1); automation mode on aux returns and the
Master (BusMix / MonitorBus), until then strip lanes play as Read; send mute as
an `AutomationParam`." Checked on origin/main a67e7c30b: not done.
`git log origin/main -S master_automation` shows only the model half (format 18,
ADR-0027 §9); `PlanAutoParam` still has `kAutoParams = 2`
(`engine/core/include/sonora/playback_plan.h:105`), `plan_builder.cpp` copies
only a track's Volume/Pan and plugin lanes, `BusMix` and `MonitorBus` have no
automation mode, and no file under `ui/qt/src` reads `master_automation` or a
bus's `automation`.

Decision record: **ADR-0027 §10 (update)**, travels with the feature PR. No new
ADR number: it extends §2/§3/§9 and contradicts none of them. ADR-0373 binds:
a Volume lane on any strip is a dB offset on that strip's fader.

## 1. Goal and user experience  (architect)
The engineer draws or writes volume automation on an aux return (bus), on the
Master, on a send's level/pan, or a mute lane on a track or bus, and hears it
in live play and in the offline bounce, identically. A bus and the Master get
an automation mode (Off / Read / Touch / Latch / Write; trim modes only where
the strip has a trim lane, i.e. not in this item) as tracks have.
Flow: open the bus's (or Master's) lane menu in the Edit window -> pick Volume
-> draw a ramp -> play: the bus level follows. Set the bus to Touch, play,
grab the bus fader: the moves are written while touched and the lane resumes
on release (Latch: holds until stop; Write: overwrites the whole pass).
Out of scope: trim modes on buses/Master; Automation Follows Edit for mute
lanes (separate #317 line); send mute as a param (kept a BACKLOG line, below);
VCA automation.
Acceptance: section 7 tests pass live and offline; QA section 8 done.

## 2. Design  (visual-designer)
N/A - no new screen or faceplate. Bus/Master strips reuse the track's
automation mode selector and the Edit window's existing lane look.

## 3. Contracts and integrations  (architect + rt-engineer)
Own small PR, merged first ("automation: mode on aux returns and the Master").
- `common/model/include/sonora/model/model.h`: `BusMix::automation`
  and `MonitorBus::automation` (`AutomationMode`, default `Read`). A bus or
  the Master refuses `WriteTrim/TouchTrim/LatchTrim/ReadTrim` (no trim lane):
  `apply` returns the existing mode-refused error. Put the check in a new
  `apply_strip_automation.cpp`, not at the end of `apply_mix.cpp`.
- Operation: reuse the track's set-automation-mode operation with the
  strip key of ADR-0027 §9 (`kMasterOutput` = 0 for the Master, a bus id for
  a bus). No new `Operation` variant (operations.h compile-time trap).
- Session format: **kFormatVersion 36 -> 37 (placeholder; the coordinator
  confirms the number at launch)**. Every bus and `monitor_bus` gain
  `"automation_mode"`; the migration fills `"read"`, which plays what a v36
  session would now play. Migration in `session_file_migrate.cpp` style, new
  file `session_file_migrate_37.cpp` if `session_file_migrate.cpp` is near 500.
- Protocol: **PROTOCOL_VERSION_PLACEHOLDER (current 124; the coordinator
  reserves 125 or later)**: a version-124 peer refuses a strip-keyed mode
  change and the new mix keys. Window format bump only if BusMix crosses in it
  (check `window_format`; default: bump with the same reservation).
- Fake + contract test: `common/model/tests/test_strip_automation_mode.cpp`
  (round-trip, migration v36->v37, trim refused on a bus, op codec version
  refusal); `contracts/api/tests/test_strip_automation_wire.cpp`.
Session JSON example (format 37), a bus at -12 dB offset between 2 s and 4 s at 48 kHz:
```json
"buses": [{
  "id": 7, "name": "Drums Aux", "automation_mode": "read",
  "automation": [{
    "param": "volume",
    "points": [
      {"at": 95904,  "value": 0.0},
      {"at": 96000,  "value": -12.0},
      {"at": 192000, "value": -12.0},
      {"at": 192096, "value": 0.0}
    ]}]
}],
"monitor_bus": {"gain_db": 0.0, "automation_mode": "read",
  "automation": [{"param": "volume", "points": [{"at": 0, "value": -3.0}]}]}
```
(Send lane: `{"param": "send_level", "send": 3, "points": [...]}` on the
track or bus that owns send 3; mute: `{"param": "mute", "points": [{"at":
96000,"value":0},{"at":96000,"value":1}]}`, a step = two points on one frame.)
Acceptance: `ctest -L model` and `ctest -L contracts` green; pre-pr clean.

## 4. DAW core  (rt-engineer)
Plan (`engine/core/include/sonora/playback_plan.h`, new
`plan_strip_lanes.h` to keep the header light):
- Track params: extend `PlanAutoParam` to `kAutoVolume, kAutoPan, kAutoMute,
  kAutoParams = 3`. Send lanes are per send: new `PlanSendLane {track or
  strip slot, send slot, param (level|pan), first, count}` table, bounded by
  `limits.engine_tracks * kStripSendSlots * 2`.
- Strip lanes: `PlanStrip {first[kStripParams], count[kStripParams]}` for
  each bus slot (Volume, Pan, Mute, SendLevel/SendPan via the send table)
  and one for the Master (Volume only). Sized from `cfg.playback.max_buses`.
- All point arrays live in the plan's single allocation (§2): the builder
  counts, then copies; nothing is allocated after the plan is built.
Plan builder (`engine/control/src/plan_builder.cpp` is 519 lines: split
first, in its own commit of the same PR, into `plan_builder_lanes.cpp` holding
the existing track/plugin lane copy, then add `plan_builder_strip_lanes.cpp`).
Non-finite or out-of-range points: lane left out, as plugin lanes are; a mute
lane with a value not 0/1 is left out (the model refuses it; a broken file).
Audio thread (`engine/core/src/automation_apply.cpp` is 465 lines: add
`automation_apply_strips.cpp`):
- Bus/Master volume = fader dB + lane offset (ADR-0373), converted with the
  existing `lane_gain`; smoothed by the same per-block ramp the track volume
  lane uses (no zipper, no new smoother type).
- Mute lane: evaluated per frame like every lane (linear, a step at equal
  frames), applied through the strip's existing mute ramp (declick).
- Send level dB / send pan, pan only while `follow_pan` is false.
- Modes on a strip, same table as tracks (§3): Off ignores lanes; Read plays;
  Touch plays until the strip's fader/mute is touched, writes while touched,
  resumes after release with the existing glide; Latch writes from touch to
  stop; Write writes the whole pass. Written rides go out through the
  existing ride ring (`RingBuffer`) keyed by strip; a full ring counts an
  overrun, never blocks. The control thread turns rides into
  `EditAutomation` with the strip key, as for tracks.
- No allocation, lock, log, throw or syscall in any of it; all functions
  `SONORA_RT`/noexcept.
Offline bounce (`engine/control/src/bounce_offline_loop.cpp`): it drives the
same `Session` through `PlaybackController`, so it plays the same plan. The
work is to prove parity: no code change expected; if the bounce path builds
a plan with lanes skipped, fix there. Bounce in Write/Touch/Latch never
writes (rides are dropped off-line, as for tracks today: verify, test it).
Acceptance: section 7 engine tests pass under ASan and RTSan.

## 5. Plugins, DSP, host
N/A - no processor or host change; plugin lanes are untouched.

## 6. UI  (ui-engineer)
Gap today (grep, origin/main): the Edit window builds lane menus only for
track Volume/Pan/VolumeTrim/plugin params; nothing shows bus lanes, Master
lanes, send or mute lanes; `clamp_lane_value` and `lane_position` know no
SendLevel or Mute; bus and Master strips have no automation mode selector.
Build (bound to section 3 contract):
- Automation mode selector on bus strips and the Master strip (Mix and Edit),
  trim modes hidden.
- Lane menu entries: Mute and Send N level/pan on tracks and buses; Volume,
  Pan, Mute on bus rows; Volume on a Master row (Edit window shows a Master
  track row when "Show Master" is on; default: on when Master has lanes).
- `clamp_lane_value` / `lane_position` for SendLevel (fader dB range) and
  Mute (two-state, drawn as steps; the pencil writes steps only).
- Touch on bus/Master faders sends touch/release as the track fader does.
Paths: `ui/qt/src/automation_*`, `ui/qt/src/mix_*`; new files, not growth
past 500 lines.
Acceptance: `ctest -L ui` green; QA section 8.

## 7. Tests  (tester; regression tests written first by rt-engineer)
- `engine/core/tests/test_automation_strips.cpp` (label `core`, runs in the
  RTSan job): bus volume lane at -12 dB over [2 s, 4 s) vs no lane: output
  RMS in that range differs by 12.0 +- 0.05 dB and is equal outside (after the
  ramp); Master volume lane; mute step silences after the declick; send level
  lane changes the send's contribution; send pan ignored while follow_pan.
  Uses `automation_rig.h`; no wall clock.
- RTSan: the strip tests run in the existing `SONORA_RTSAN` build (CI rtsan
  job); a test that allocates in `process()` aborts.
- `engine/control/tests/test_plan_builder_strip_lanes.cpp`: counts, bounds,
  NaN lane dropped, mute non-0/1 dropped, over-limit refusal message.
- `engine/control/tests/test_bounce_strip_automation.cpp`: same -12 dB
  session bounced offline; the 12 dB difference holds; live (rig) and
  offline sample-equal within 1e-6 over the range.
- Write/Touch/Latch on a bus: `engine/control/tests/test_strip_rides.cpp`
  (touch, release, latch until stop, write pass) producing the expected
  `EditAutomation` with the bus key.
- Model/contract tests of section 3. UI: lane menu and mode selector tests.
Contexts: model, contracts, core, control, ui (run `tools/local-ci.sh
--dry-run` in the PR and paste it).

## 8. QA  (tester)
Load the JSON of section 3; play: bus drops 12 dB at 2 s, Master -3 dB;
bounce offline, compare in an analyser; Touch on a bus fader writes and
resumes; Latch holds; Write overwrites; mute lane step is click-free; save,
reopen, undo/redo each write; open a v36 session: buses read "read", plays
as before.

## 9. Quality checks
ASan, TSan (ride ring), RTSan on core; `rt-safety-auditor` on the core diff
(opus); `code-reviewer` focus: plan bounds, single allocation, migration;
files under ~500 lines (plan_builder and automation_apply split first);
docs: ADR-0027 §10, `docs/` session-format page for format 37.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`; CLAUDE.md real-time rules; ADR-0007 module DAG.

## 11. Dependencies and order
contract PR -> core (plan + builder + RT + bounce) || UI -> integrator -> one PR.
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| A contract: modes on BusMix/MonitorBus, format 37, protocol, ADR-0027 §10 | rt-engineer | M | high | opus | feat/strip-auto-contract | origin/main | common/model, contracts/api, brain/decisions/ADR-0027 |
| B split plan_builder.cpp / automation_apply.cpp (refactor commit) | refactor-engineer | M | high | opus | feat/strip-auto/core | A merged | engine/control/src/plan_builder*.cpp, engine/core/src/automation_apply*.cpp |
| C plan + builder strip/send/mute lanes, tests first | rt-engineer | L | high | opus | feat/strip-auto/core | B | playback_plan.h, plan_strip_lanes.h, plan_builder_strip_lanes.cpp |
| D audio thread apply + modes + rides, RTSan tests first | rt-engineer | L | high | opus | feat/strip-auto/core | C | automation_apply_strips.cpp, session.h, ride ring |
| E offline bounce parity test (+ fix if any) | rt-engineer | S | high | opus | feat/strip-auto/core | D | bounce_offline_loop.cpp, tests |
| F UI: mode selectors, lane menus, clamp/position | ui-engineer | L | med | sonnet | feat/strip-auto/ui | A merged | ui/qt/src/automation_*, mix_* |
| Review core | rt-safety-auditor + code-reviewer | - | high | opus | - | - | - |
| Review UI / tests | code-reviewer, tester | - | med | sonnet | - | - | - |
Integrator: rt-engineer of slice C/D (merges feat/strip-auto/ui into feat/strip-auto).
Delivery grouping: PR 1 = slice A alone (contract). PR 2 = B-F together,
"automation: aux-return, Master, send and mute lanes play live and offline (#317)".
The follow-on #317 line (Automation Follows Edit on mute) ships later in the
UI track's follow-ups PR, not here.

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Send mute as an `AutomationParam` (BACKLOG names it) | Not in this item: stays a BACKLOG line; needs its own format bump and the send-key rules are already set. |
| Trim modes on buses/Master | Refused; no trim lane on strips (ADR-0027 §9). |
| Master Pan/Mute lanes | None: MonitorBus has neither (§9). |
| Strip lanes over the bus limit (`max_buses`) | Plan build fails loudly with a message, as plugin lanes do; never silently skipped. |
| Bounce in a write mode | Plays as Read, writes nothing. |
| Ride ring sizing for strips | Same capacity per strip as a track; overrun counted. Unverified: whether 1 + max_buses extra writers fit the ring's current size under a 64-frame block; the tester measures overrun count in the Touch test at 64 frames. |
| Window format bump | Bump with the protocol reservation if BusMix crosses the window. |

## 13. Done =
- [ ] contract PR merged
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
