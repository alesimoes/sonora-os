# Plan: fader-relative-automation - Volume automation is a dB offset on the fader

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect, 2026-12-12

Owner request (2026-12-12): "a automação tem que ser referente ao fader, proporcional ao fader
inicial" / "não devia ter uma linha default, um volume base, e só alterar proporcional onde eu
alterei?" / "do jeito que tá o fader não tá servindo pra nada". The fader is the track's base
level; the volume lane is an offset in dB on top of it. One PR (owner), ADR-0373.

## 1. Goal and user experience  (architect)

- The fader is always the **base** of the track, in every automation mode. It never follows the
  lane, never "caps" and is never frozen. Moving it moves the whole automated result by the same
  dB (gain = fader dB + lane offset dB, i.e. proportional in linear gain).
- The volume lane draws an **offset**: a 0 dB centre line means "at the fader". Where nothing was
  written the lane is at 0 and the track sits at the fader.
- Flows:
  1. Read: user plays a track with a ride; drags the fader down 3 dB; the whole ride is 3 dB lower,
     its shape intact. The lane drawing does not change (it is an offset); the base line label
     changes (e.g. "base -9.0 dB").
  2. Touch: user touches the fader during play and pushes +4 dB, releases. The lane gets +4 dB
     (relative to what it had at the touch) for the touched span; after release the fader cap
     glides back to the base over AutoMatch (250 ms, engine preference) and the lane holds the
     written offset. The base itself did not change.
  3. Latch: as Touch, the write continues until stop. Write: from play to stop, the offset is
     written flat at the value it had at play start, plus any fader delta. After a pass Write falls
     back to Latch (unchanged, ADR-0027 §3).
  4. Trim: the fader delta is **added** to the existing offset curve over the touched span (shape
     kept). This is the old VolumeTrim behaviour, now written into the one volume lane.
  5. Off: lane ignored; track at the fader.
  6. Stopped, not touching: dragging the fader edits the base (undoable mix edit, as today) in
     every mode.
  7. Clear button (plan `automation-clear-button`, ADR-0372): clearing the volume lane = offset 0
     everywhere = the track at the fader. No other meaning.
- Old sessions open and sound identical (section 3 migration).
- Out of scope: relative pan, sends or plugin parameters (they stay absolute, section 3); VCA and
  group behaviour (unchanged: they multiply on top as today); MIDI CC automation.

Acceptance: QA scenarios of section 8; the tests of section 7 green.

## 2. Design  (visual-designer)

Small, folded into the UI slice (no separate visual-designer slice):
- Volume lane: vertical scale is offset dB, 0 dB centre line drawn solid in the lane's colour at
  40 % alpha; a dashed **base line** at the same height labelled with the fader value
  ("base -9.0 dB") at the lane's left edge. Default visible range +12 / -24 dB with -inf at the
  bottom row (trim taper of `kMinTrimDb..kMaxTrimDb` reused); zoom as other lanes.
- Point readout and tooltip: "+2.3 dB (-6.7 dB)" = offset, then effective level.
- Mix strip: the fader shows the base. In Read/Touch/Latch/Write/Trim with a non-empty volume
  lane, a thin "effective level" tick beside the fader track and the level readout under it show
  base + current offset. No moving cap.
Deliverables: none committed (screenshots are not committed). Acceptance: QA 8.4, 8.5.

## 3. Contracts and integrations  (architect + rt-engineer)

Decisions (ADR-0373, amends ADR-0027 §1, §3, §8, §9 for volume lanes only):

1. **Semantic.** `AutomationParam::Volume` on audio tracks, aux returns and the Master is an
   offset in dB. Effective dB = `static fader dB + lane(t)`, clamped to
   `[kMinGainDb, kMaxGainDb]`; an offset at or below `kMinOffsetDb` (new, = `kMinGainDb` value
   representing -inf) is silence. Offset range stored: `kMinOffsetDb .. kMaxOffsetDb` with
   `kMaxOffsetDb = kMaxGainDb - kMinGainDb` so every old absolute lane migrates exactly.
2. **Outside the points:** before the first point the lane holds the first point's offset, after
   the last it holds the last's; an empty or missing lane is 0. Why: Pro Tools and Logic both hold
   the first/last breakpoint value outside the drawn range (a lane is a continuous line, not
   islands); ADR-0027's evaluator already does this, so evaluation code is unchanged and migration
   is exact (an old absolute lane held its end values too). Rejected: "0 outside the points" would
   make every migrated lane step at its ends and contradicts both DAWs.
3. **VolumeTrim is folded into Volume.** The enum value stays, decode-only, for files < 36; the
   model refuses new `EditAutomation` on it; the plan and the engine have no trim slot any more.
   Trim mode writes into the Volume lane (additive). Why: two relative lanes summed in dB is the
   same thing twice; one lane is what the user sees and clears. Rejected: keep VolumeTrim as a
   second relative lane (two lanes to read, the Clear button would leave sound changed).
4. **Stays absolute** (default, unchanged): Pan, Mute, send level, send pan, plugin parameters.
   Why: owner asked about the fader; sends and plugin parameters have no "base" control that the
   user rides against, and Pro Tools/Logic keep them absolute too. A relative send lane is a
   later, separate decision if asked.
5. **Migration (file format 33/35 -> 36)**, on load of a file < 36, per track/return/Master with a
   Volume lane: `offset_i = v_i - F` where F = static fader dB saved in the file. VolumeTrim lane,
   if any, is summed in: the result is piecewise linear in dB at the union of both lanes'
   breakpoints, so `offset(t) = vol(t) - F + trim(t)` evaluated at the union is exact. Edge: F at
   -inf: base := the lane's maximum value, offsets := v_i - base (<= 0); a track in Off mode with
   a -inf fader and a lane then plays at that base instead of silence, the one non-identical case;
   counted in the load report and listed in the ADR. Saving writes format 36 only.
6. **Numbers:** ADR-0373; session format **36** (34 = PR #1255, 35 = track-filters PR; window
   format unchanged unless the UI slice finds lane-scale state in it, then next free); protocol
   **124** (122 on main, 123 = track-filters). Protocol bumps because the meaning of Volume lane
   values on the wire changes and `VolumeTrim` is refused: an old UI must not draw offsets as
   absolute levels. Re-check all three against origin/main and open PRs with `tools/pre-pr.sh`
   before pushing; if one moved, take the next free and say so in the PR.
7. **Live writes (control thread, `automation_writer`):** written value =
   `offset_at_touch + (fader_now - fader_at_touch)` for Touch/Latch/Write (replace), and
   `old_offset(t) + (fader_now - fader_at_touch)` for Trim (add). Touching without moving writes
   no change (no jump). The base (static fader) is not changed by a write pass; on release the
   live fader value returns to the base over AutoMatch on the existing return path.

Deliverables / paths: `common/model/include/sonora/model/model.h` (kMinOffsetDb/kMaxOffsetDb,
comment on Volume), new `common/model/src/automation_migrate_36.cpp` (+ header, keep model.cpp
under 500 lines), `session_file.h` kFormatVersion 36, `contracts/api/include/sonora/api/messages.h`
kProtocolVersion 124 with a comment, `fake_engine.cpp`, conformance, `brain/decisions/ADR-0373-fader-relative-volume-automation.md`,
`brain/INDEX.md` line. Contract slice lands FIRST on the feature branch (the owner asked for one
PR; it is not a separate PR), other slices start from it.
Acceptance: `ctest -L model` and `ctest -L api` green; migration unit tests (section 7).

## 4. DAW core  (rt-engineer)

- `engine/control/src/plan_builder.cpp`: copy Volume lane as offset; drop the trim slot
  (`kAutoParams` 3 -> 2); plan carries no VolumeTrim.
- `engine/core/src/session.cpp` (automation block ~L2295-2440): the volume path becomes today's
  `kTrimLane` path generalised: `track_level = gain(static_db + lane_offset(t))` whenever a volume
  lane plays; the fader under a lane is **heard**, so a fader move under a lane ramps as a static
  fader does (`static_moved` no longer excludes `vol_lane`). Live: in Touch/Latch/Write/Trim the
  held value is the offset computed from the fader delta (section 3.7). The return glides the
  *offset* back to the lane (or 0) over `touch_return_frames_`. Off: no lane.
  session.cpp is far past 500 lines: move the automation evaluation into
  `engine/core/src/automation_apply.cpp` first, as a **separate refactor commit** in the same
  branch (code-structure rule: refactor and feature never share a commit).
- `engine/control/src/automation_writer.cpp`: record offsets (3.7); Trim adds to the old lane.
- Aux returns and the Master: same path (ADR-0027 §9 lanes).
- RT: no allocation, lock or throw; all arrays sized at session creation as today; the removed trim
  slot frees memory, adds none. Live = bounce: bounce/offline render builds the same plan and runs
  the same `process()`, so equality is asserted by test, not by a second code path.
Acceptance: `ctest -L engine_core`, `-L engine_control`; RTSan on the touched targets via
`tools/micro-build.sh`.

## 5. Plugins, DSP, host

N/A - plugin parameter lanes stay absolute (section 3.4); no processor changes.

## 6. UI  (ui-engineer)

- `ui/qt/src/timeline_scene.cpp`, `automation_edit.cpp`, `scenes/edit_automation_trim.cpp`
  (delete or fold), `edit_automation.cpp`: volume lane drawn on the offset scale with centre and
  base line (section 2); pencil/line/thin write offsets; copy/paste and Automation Follows Edit
  carry offsets (intended: pasting a ride onto another track keeps its shape relative to that
  track's fader).
- `mix_model.*`, `scenes/mix_automation_trim.cpp`: fader binds to the static base in every mode;
  remove "fader follows lane" in Read; effective-level tick and readout.
- `session_model_state.cpp`: no VolumeTrim lane listed; lane menu has one "Volume".
- Clear button (ADR-0372) needs no change beyond its tooltip: "Clear (track at fader)". If the
  clear-button PR merges first, rebase; if this lands first, it rebases. No file is shared except
  `session_model_state.cpp` / `EditWindow.qml`; the integrator resolves.
Acceptance: `ctest -L ui_qt` green (`ui/qt/tests/test_automation.cpp`, `test_mix.cpp` updated).

## 7. Tests  (tester)

- model: migration exactness: random absolute lanes + random F + random trim lanes, evaluate old
  formula vs new at every grid frame, max error < 1e-4 dB; -inf fader edge; file 35 load -> save
  36 -> load round trip; VolumeTrim EditAutomation refused.
- api: wire round-trip at protocol 124; conformance against the fake.
- engine_core: fader move under a lane shifts output by exactly that dB (sample-compared, after
  ramp); empty lane = static fader; hold before first / after last point; Off ignores the lane;
  live vs bounce bit-identical for a session with rides, a fader move and a Trim pass (offline
  render vs `process()` callbacks cut at random sizes).
- engine_control: writer: Touch without move writes nothing changed; Touch +4 dB writes
  offset_at_touch+4; Trim keeps shape; Write flat at start offset; release returns over AutoMatch.
- RT regression: RTSan run on the session test target.
- ui_qt: lane scale, base line label follows the fader, fader not moved by Read playback.
Labels: `model`, `api`, `engine_core`, `engine_control`, `ui_qt` (existing functions in root
CMakeLists). No wall-clock waits.

## 8. QA  (tester)

1. Open a pre-36 session with rides and trim passes; bounce before (old build) and after: null
   test below -120 dBFS.
2. Read: move the fader during play: the ride follows, shape kept, no zipper.
3. Touch/Latch/Write/Trim passes as section 1; undo each is one step.
4. Lane shows 0 dB centre and base line; readout shows offset and effective level.
5. Mix strip: cap does not move in Read; effective tick moves.
6. Clear lane -> track at fader.

## 9. Quality checks

RTSan on engine targets (micro build), rt-safety-auditor on the session/automation diff (opus),
code-reviewer (opus) focused on migration exactness and writer semantics. TSan not needed (no new
shared state). Files: split session.cpp automation out (refactor commit); model.cpp gets a new
file for migration. Docs: `docs/` automation user page ("volume automation is relative to the
fader"), ADR-0373, INDEX line, ADR-0027 Summary note "amended by ADR-0373 for volume lanes".

## 10. Code standards

`.claude/rules/code-structure.md`, `testing-and-flakes.md`, `gates-and-checks.md`; CLAUDE.md
real-time rules; ADR-0008 §1 (no platform code in model/engine core).

## 11. Dependencies and order

contract slice A -> B and C in parallel -> D -> integrator -> one PR.

| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| A. contract + migration + ADR-0373 + format 36 + protocol 124 + fake | rt-engineer | M | high | opus | feat/fader-rel-auto-a | origin/main | model.h, session_file.h, automation_migrate_36.*, messages.h, fake_engine.cpp, conformance, ADR, INDEX, model/api tests |
| B. engine: refactor-commit split of session automation, then relative evaluation, plan builder, writer | rt-engineer | L | high | opus | feat/fader-rel-auto-b | A | session.cpp, automation_apply.cpp, plan_builder.cpp, automation_writer.cpp, engine tests |
| C. UI: lane scale, base line, mix fader base + effective tick, remove trim lane UI | ui-engineer | L | med | sonnet | feat/fader-rel-auto-c | A | timeline_scene.cpp, automation_edit.cpp, edit_automation*.cpp, mix_model.*, mix_automation_trim.cpp, session_model_state.cpp, ui tests |
| D. tests (live = bounce, QA 8.1 null test) + docs page | tester | M | med | sonnet | feat/fader-rel-auto-d | B+C | engine tests, docs |

Integrator: rt-engineer of slice B (owns the feature branch `feat/fader-relative-automation`).
Single PR title: "Volume automation is a dB offset on the fader; old sessions migrate exactly (ADR-0373, format 36, protocol 124)"

## 12. Risks and open questions

| Question | Recommended default |
|---|---|
| Outside first/last point: hold or 0? | Hold first/last offset (Pro Tools/Logic; exact migration). Empty lane = 0 |
| Keep VolumeTrim? | Fold into Volume; decode-only enum for old files |
| Pan, sends, plugin params relative? | Stay absolute |
| Does a write pass change the base? | No; only a fader drag outside a touch-write changes the base |
| Touch without movement | Writes the existing offset (no change, no jump) |
| Fader at -inf in an old session | Base := lane max; listed as the one non-identical case (Off mode only) |
| Format/protocol numbers moved by another PR | Take the next free, say so in the PR |
| Clear button meaning | Lane empty = offset 0 = track at the fader |
| Group/VCA | Unchanged, multiply on top of base+offset |
| Unverified | Exact null of QA 8.1 with denormal/float order differences: assumed below -120 dBFS; the test measures it |

## 13. Done =
- [ ] contract slice merged into the feature branch
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
