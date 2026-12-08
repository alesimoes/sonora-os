# Plan: time.pitch.vocal_editor - Vocal pitch editor (notes, vibrato, saved in tune) and the live tuner's clicks

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect, 2026-12-07
ADR: `brain/decisions/ADR-0360-vocal-pitch-editor.md`. Item id is proposed
(no BACKLOG line yet; the coordinator adds it). Related open item:
`native.tuner` (group A below belongs to it).

Nothing in this plan was built or run: the owner was recording on the
machine. Every cause below comes from reading the code; see section 12.

## 1. Goal and user experience  (architect)

Owner, 2026-12-07: the vocal pitch plugin clicks and flickers; redo it as a
note editor: take the vocal's pitch, correct it, leave it saved in tune, add
vibrato, keep it natural.

Flow: select a vocal region, open the Pitch editor. The take is analysed
(key shown with its confidence, notes drawn over the pitch curve). "Correct"
pulls every note to the scale with the natural defaults (centre 100 %, drift
50 %, vibrato kept). Per note: drag to another pitch, split, join, Centre,
Drift, Vibrato, Transition, Formant, Gain, Add vibrato (rate, depth, delay,
attack). Apply renders a new file from the original take and puts it on the
region; one undo brings the original back. Opening the editor on it later
shows the same notes and edits, still rendered from the original.

Out of scope: polyphonic material, time and timing edits of notes, audition
while dragging (Apply is the audition; follow-up), shifts beyond +-700 cents,
any change to the live tuner beyond its fixes.

### Root causes found by reading (ranked; C = cheap, ships in group A)

Live tuner (`plugins/native/tuner`). Stored vocadito figures, medium range:
raw pitch accuracy 0.917, voicing recall 0.941, false alarm 0.114
(`brain/research/native-tuner-eval.md:96-99`): the detector is wrong often
enough that what the processor does with a wrong frame decides the sound.

| # | Cause | Where | Fix |
|---|---|---|---|
| R1 | Release is a jump. After 60 ms unvoiced `snap_` goes false; the next grain reads at `a = u` while the last read up to one period behind: a phase jump of up to a period, and the correction is cut in that one grain (the 30 ms ease of `cents_` no longer reaches the audio). Hits breathy tails and every voicing dropout over 60 ms inside a note. The relax branch that would avoid it needs `r == 1.0` exactly, which an exponentially eased correction does not reach for about a second. | `src/tuner.cpp:118-129`; `tuner_pitch.h:401-402`, `410-415` | C: stay aligned until the correction has eased below 1 cent, then walk the read point onto the mark at a bounded rate; relax on `|r - 1| < 1e-4` |
| R2 | A wrong period reaches the shifter. The median of three is emptied by every unvoiced frame, so the first acted-on frame after any dropout is the raw one; two wrong frames in a row pass the median anyway. The detector has no continuity (first dip under the threshold). Grains of half a period are then taken "whole periods" apart: 16-30 ms of garble. A big period jump also opens a hole the `den` floor shows as a dip. | `src/tuner.cpp:89-107`; `tuner_pitch.h:189-198`, `330`, `407-409`, `420-437` | C: a period more than 20 % from the running one is used only after 4 frames; history kept across gaps shorter than the hold |
| R3 | The note flaps. It is chosen from the instantaneous pitch with a 0.3-semitone hold: a vibrato of +-70 cents on a note 35 cents off crosses the 0.65-semitone limit twice a cycle and the target jumps 100-200 cents at 5-6 Hz. | `tuner_pitch.h:65-79`; `src/tuner.cpp:114`; `tuner.h:55` | C: choose from a 150 ms smoothed centre, minimum dwell 80 ms |
| R4 | Voicing has one threshold and no memory: frames near 0.15 flip, each flip feeding R1 and R2. | `tuner_pitch.h:193`, `200` | C: enter at 0.15, stay up to 0.30 |
| R5 | Pitch marks are the highest raw sample within +-12 % of the period. On a low voice the first formant's ripple puts two peaks in that window; the mark hops between them, the grains lose coherence. | `tuner_pitch.h:371-390` | medium: pick on the low-passed signal or by similarity with the last grain; in A if class C holds, else follow-up |
| R6 | Period and ratio change in steps every 8 ms hop; at Speed 0 the detector's jitter goes straight into the pitch (roughness, not a click). | `src/tuner.cpp:107`, `128`; `tuner_pitch.h:323-325` | C: ramp the ratio across the hop |
| R7 | Detector delay and shifter latency are aligned by coincidence, not by design; the low range reads hum above -70 dBFS as a voice. | `tuner_pitch.h:98-101`, `169`, `286-287` | follow-up line |

Not a cause: bypass (crossfaded and latency-matched in `processor_base.h:138`,
read at its declaration only); key, scale and amount changes (eased).

Offline note render (ADR-0143).

| # | Cause | Where | Fix |
|---|---|---|---|
| O1 | Each piece is rendered by its own stretcher and joined by a 5 ms linear crossfade to a signal of unrelated phase (its neighbour or the dry take): a cancellation dip at every join. Drift and vibrato edits make a piece every 50 ms. | `engine/pitch/src/rubberband_shifter.cpp:27-29`, `52`, `102-106`, `141-149`; `common/pitch/src/plan.cpp:115-118`; `common/pitch/src/plan_pieces.cpp:56-66` | the new render (ADR-0360 section 4) |
| O2 | Pitch staircase: one constant shift per piece, pieces doubled in length when 64 are passed. | `common/pitch/include/sonora/pitch/plan.h:6-10`; `plan.cpp:121-130` | target contour (section 3) |
| O3 | Gain is a hard step at a note's ends, and has no ramp at all on a gain-only note. | `rubberband_shifter.cpp:132-136`, `146` | C, in group D's engine slice |
| O4 | The editor tracks with plain YIN (no continuity); gaps are bridged by straight lines; an octave frame enters the vibrato correction unclamped and becomes a piece shifted by hundreds of cents. | `ui/qt/src/pitch_panel_controller.cpp:75`; `common/pitch/src/yin_tracker.cpp:85-92`; `segment.cpp:56-63`; `plan_pieces.cpp:31-36` | pYIN, 200 cent guard |
| O5 | A second edit analyses the shifted copy: artefacts compound. | ADR-0143 section 1 | render from the original (section 6) |
| O6 | 4096 frames of context may not cover the stretcher's longest window; a shortfall up to that size is left silent. | `rubberband_shifter.cpp:27`, `92` | unverified, left: the editor stops using this path |

Acceptance: the tests of ADR-0360 section 7 fail on main and pass on the
branches, and the owner says it is good on their own recorded takes (owner,
2026-12-08: no comparison against any other editor; "we need to build it and
I will say if it is good or not; it works on the recorded take"). The
dataset figures of ADR-0360 section 8 are targets, measured when the machine
is free; they block nothing.

Honest standing (ADR-0360 sections 9 and 10): the render is the weakest
choice (expected good up to about 200 cents on a dry voice; at risk beyond
300-400 cents, on breathy or creaky voice and on takes with room or bleed),
then the tracker (pYIN), then the rule-based note cutting. Each sits behind
a seam and has a named replacement, taken up only if the owner's listening
asks for it. The live tuner cannot do what needs the future (which note is
meant, centre against vibrato, octave and voicing repair); after group A it
can hold a note in tune without clicks.

### Shortest path to a first usable editor

Three PRs in a row, nothing else in the way: B (pYIN moves, mechanical) ->
C (contract) -> D (the editor). D's first version is: analyse the recorded
take, notes on the roll, Correct to the key, per-note pitch, centre, drift
and vibrato amount, added vibrato, Apply to a new file from the original
with its sidecar, undo, reopen and edit again. Left for after the owner has
heard it: the periodic/aperiodic split, formant and gain per note in the
UI (the engine takes them from day one), any tracker or render swap, the
evaluation tool. Group A (live tuner clicks) runs beside it and delays
nothing.

## 2. Design  (visual-designer)

Extends the existing Pitch panel (`ui/pitch/qt/PitchPanel.qml`,
`PitchRoll.qml`, `PitchInspector.qml`, `PitchScaleBar.qml`); our own look, no
brand, nothing traced.
Deliverables: `docs/design/pitch-editor.md`: the roll (notes as bars on the
semitone grid over the measured curve, the target curve drawn on top, the
transition handles), the inspector (seven controls and the Add vibrato
group), the scale bar (key, scale, confidence, Correct), the "edited from
the original" badge, refusal texts.
Acceptance: every control of section 1 has a place, a range and a default;
the `ui-engineer` has no open question.

## 3. Contracts and integrations  (architect + rt-engineer)

Own small PR, merged first.
Deliverables / paths:
- `brain/decisions/ADR-0360-vocal-pitch-editor.md`, `brain/INDEX.md` line.
- `contracts/api/include/sonora/api/pitch_tune.h`: `TuneNote`, `TuneSpec`,
  `kTuneVerb = "tune"`, `kCapabilityPitchTune = "pitch.tune"`,
  `kMaxTuneNotes = 512`, `kMaxTuneParamChars = 48 * 1024`, validate, format,
  parse (locale-free, `why` on every refusal). Test `contracts/api/pitch_tune`.
- `common/pitch/include/sonora/pitch/`: `marks.h` (`PitchMarks`),
  `analysis.h` (`VoiceAnalysis`: contour, marks, notes, key),
  `target_contour.h`, `contour_shifter.h` (`ContourShifter`, `RenderCurves`,
  `FakeContourShifter` that applies the gain curve and records the call),
  `tune_sidecar.h` (schema version 1, read and write to a string).
- Stub `.cpp` files for every slice of group D, already listed in
  `common/pitch/CMakeLists.txt`, so no two slices edit the build file.
- `tools/module-deps.allow`: no new edge expected; add only what the
  headers need.
Reserved numbers: ADR-0360 (0359 is held by plan/unlimited-tracks; none of
main, the open PR 1255 or the local plan branches uses 0360). Protocol: none.
Session format: none.
Acceptance: `tools/micro-build.sh` green on the PR; the contract test
round-trips the largest list (512 notes) and refuses overlap, disorder,
ranges and a 513th note; the fake renders identity for unit curves.

## 4. DAW core  (rt-engineer)

Nothing here runs on the audio thread. Control-thread work in `engine/pitch`:
- `engine/pitch/src/tune_render.cpp` (new; `pitch_render.cpp` is 387 lines
  and stays): the `tune` verb. Same guards and order as `render_pitch`
  (refuse while recording, model asked first, free space, exclusive create,
  sync before the Compound). Reads the ORIGINAL (from the sidecar when the
  region's source has one), analyses, builds curves, calls `ContourShifter`.
- `engine/pitch/src/tune_sidecar_file.cpp`: temporary name, fsync, rename,
  folder sync; written before the Compound.
- Reference set (ADR-0358 section 2 amendment, asked of its owner): the
  original named by a used source's sidecar is used; an unreadable sidecar
  refuses the scan.
- `rubberband_shifter.cpp`: gain ramps over the existing fade (O3).
Acceptance: `ctest -R "sample_edit_pitch|pitch_" -L control` (the module labels its tests `control;engine`) with: verb through
the fake shifter; copy removed on every failure path; sidecar present and
parsed after Apply; second Apply reads the original (the fake records which
file); scan keeps the original and refuses on a broken sidecar; gain-edge
test of ADR-0360 section 7.

## 5. Plugins, DSP, host  (dsp-engineer)

Group A, live tuner (`plugins/native/tuner`), class C kept:
- Tests first (`tests/suite_release.cpp`, `suite_follow.cpp`; `suite.cpp` is
  650 lines and takes no more): tuner release, note flap, period guard.
- New `include/sonora/native/tuner_follow.h`: voicing hysteresis, period
  guard, smoothed centre and dwell, as one small class the processor calls
  from `hop()`; `tuner_pitch.h` (448 lines) gains only the release change in
  `PsolaShifter::grain`. R1-R4, R6; R5 if the CPU bar holds.
- Goldens regenerated; `quality.json` bars unchanged unless a measured
  number says otherwise (then the number is in the PR).

Group B, refactor: `plugins/analyze/src/vocalglue/pyin_track.*` moves to
`common/pitch` (`sonora/pitch/pyin_tracker.h`), namespace and callers
updated, no behaviour change, its tests move with it.

Group D, `common/pitch` (neutral, offline, allocates freely):
- `src/pitch_marks.cpp`: dynamic-programming marks (ADR-0360 section 2.2).
- `src/note_centre.cpp`, `src/key_estimate.cpp`, `src/target_contour.cpp`.
- `src/psola_render.cpp` (+ `psola_grain.h`): the `ContourShifter`.
Acceptance: `SONORA_DSP_QUICK=1 ctest -R "pitch_|native_tuner"`;
seam, pitch continuity and identity tests of ADR-0360 section 7; marks
within 2 % of the true period on the vowel synth with vibrato and glide;
spectral envelope within 1.5 dB at +-300 cents on the two-formant vowel;
new suites under 60 s in Release, named `dsp_*`/`native_*` where they sit
under `sonora_portable`.

## 6. UI  (ui-engineer)

`ui/pitch` and `ui/qt/src/pitch_panel_controller.cpp`:
- Tracker becomes pYIN; analysis through `VoiceAnalysis`; the target curve
  drawn from `target_contour()` (the same function the engine renders with).
- Model: per-note edit of section 1, split, join, Correct with amount, key
  from the session or the estimate with its confidence.
- Apply sends `tune` (`api/pitch_tune.h`); capability `pitch.tune` absent:
  the panel says why and offers nothing.
- Region with a sidecar: load the original and the saved notes, show the
  badge.
- A selection of more than 512 notes: Apply is refused with "apply a shorter
  selection" before anything is sent.
Acceptance: `ctest -R ui_pitch_ -L ui` (model, view, apply tests extended); no file
past about 500 lines (`PitchPanel.qml` is 224).

## 7. Tests  (tester)

- ADR-0360 section 7 table: each test first run on main, the failing figure
  pasted; then on the branch.
- Labels as the modules have them today (`control;engine`, `ui`, `native`);
  new targets wired into the label function of the root
  `CMakeLists.txt`. No wall-clock waits.
- `tools/local-ci.sh --dry-run` output: not pasted; nothing was run while
  the owner records. The tester pastes it in the PR.
Acceptance: the commands and their output are in each PR body.

## 8. QA  (tester)

1. The owner's vocal stem (paths in the Sync Tracks notes): Correct with
   defaults, Apply, listen at every note boundary; no click, no flicker.
2. Vibrato 0 %, 100 %, 200 % on a held note; Add vibrato on a straight note.
3. Apply, save, reopen the session, reopen the editor: same notes, badge
   shown; Apply again; the new file is rendered from the take.
4. Remove unused audio after 3: the take is not in the preview; the older
   copy is.
5. Undo after Apply: the take plays.
6. Live tuner on the same stem, Speed 0 and 50 ms: no click at note ends
   and breaths.
7. The owner works on their own recorded takes and says whether it is
   good. What they name (a note, a phrase, a kind of fault) comes back to
   the architect as the next slice.

## 9. Quality checks

RTSan and `rt-safety-auditor` on group A (the only audio-thread code). ASan
on `common/pitch` and `engine/pitch` (nightly). CPU class C re-measured for
the tuner. `code-reviewer` focus: the identity invariant, the order of
writes around the Compound, the sidecar parser's refusals, no file past
about 500 lines. Docs: `docs/` page of the Pitch editor,
`.claude/context/plugins-dsp.md` line for the new tests,
`brain/research/native-tuner-eval.md` results rows.

## 10. Code standards

`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`, `design-faceplates.md`, `build-lock-and-machine.md`.
No brand or product name of any other editor in code, strings or docs.
Algorithms from published papers only; no code read from GPL-2.0-only or
proprietary implementations.

## 11. Dependencies and order

Four PRs, by context. A and B start now; C after B is open (it includes the
moved header); D starts from C's branch and is one PR. The editor's path is
B -> C -> D; A is beside it. E and F come after the owner has used D.

| Group | PR | Context | Lands |
|---|---|---|---|
| A | tuner: no clicks at release, note changes and dropouts | plugins | first, alone |
| B | refactor: pYIN moves to common/pitch | plugins + common | first, alone |
| C | contracts: vocal pitch editor (ADR-0360) | contracts + common | after B |
| D | pitch editor: notes, vibrato, render from the original (ADR-0360) | common + engine + ui | after C |
| E | targets measured (docs only, closure); the evaluation tool only if a follow-up needs it | brain | after D, blocks nothing |
| F | follow-ups from the owner's listening, re-planned then: periodic/aperiodic split, tracker, note model, wide-shift render | common / analyze | only when asked for |

| Slice | Agent | Difficulty (S/M/L) | Risk (low/med/high) | Tier (haiku/sonnet/opus) | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| A1 tuner tests then fixes | dsp-engineer | L | med | fable (owner, see 12) | fix/tuner-clicks | origin/main | `plugins/native/tuner/**` |
| A2 review + RT audit | rt-safety-auditor | M | med | opus | - | A1 | diff only |
| B1 move pYIN | refactor-engineer | M | low | sonnet | refactor/pyin-to-common-pitch | origin/main | `plugins/analyze/src/vocalglue/pyin_track.*`, `common/pitch/**` |
| C1 contract headers, fakes, stubs, ADR | rt-engineer | M | high | opus | contract/vocal-pitch-editor | B1 | section 3 paths |
| D0 design spec | visual-designer | M | low | sonnet | feat/pitch-editor-design | C1 | `docs/design/pitch-editor.md` |
| D1 pitch marks | dsp-engineer | M | med | fable (owner, see 12) | feat/pitch-editor-marks | C1 | `common/pitch/src/pitch_marks.cpp`, its test |
| D2 notes, key, target contour | dsp-engineer | M | med | sonnet | feat/pitch-editor-contour | C1 | `note_centre.cpp`, `key_estimate.cpp`, `target_contour.cpp`, tests |
| D3 PSOLA render | dsp-engineer | L | med | fable (owner, see 12) | feat/pitch-editor-render | C1 (uses D1 through the header; fake marks in its tests) | `psola_render.cpp`, `psola_grain.h`, tests |
| D4 engine verb, sidecar, reference set, gain ramp | rt-engineer | L | high | opus | feat/pitch-editor-engine | C1 | `engine/pitch/**`, the ADR-0358 scan file |
| D5 UI | ui-engineer | L | med | sonnet | feat/pitch-editor-ui | C1 + D0 | `ui/pitch/**`, `ui/qt/src/pitch_panel_controller.cpp` |
| D6 fail-first tests, QA | tester | M | med | sonnet | feat/pitch-editor-tests | C1 | test files of section 7 |
| E1 targets of ADR-0360 section 8 with what exists (`native_tuner_eval` and the pYIN tracker), render time | researcher | M | low | sonnet | docs only | D merged | `brain/research/native-tuner-eval.md` |

Fable slices run one at a time (quota rule): A1, then D1, then D3.
Integrator: `integrator` merges D0-D6 into `feat/vocal-pitch-editor`.
Single PR title (D): `pitch: vocal note editor, one continuous render from the original (ADR-0360)`.

## 12. Risks and open questions

| Question | Recommended default |
|---|---|
| The owner said "redo it with fable". The model rule makes fable the last resort. | The owner's words are newer and name this item: fable for A1, D1, D3 (the signal path that clicked), one at a time; every other slice by the grade table. The coordinator may lower them to opus if the weekly quota is short. |
| "Modeler" in the request. | Read as a note-based offline editor. No product is named or imitated; workflow only. |
| Nothing was reproduced; the ranking is by reading. | A1 and D6 run each fail-first test on main before any fix. A test that passes on main returns to the architect. |
| pYIN was never measured on vocadito. | E1 measures after D; a low figure is a follow-up, not a gate. |
| 48 KiB PARAM through `sample.edit`. | C1's contract test settles it; if it does not fit, the limit drops and the UI applies per selection. |
| Render time on the control thread. | Synchronous as ADR-0143; D6 times one 4-minute render in its PR. Over 2 s per minute, an amendment makes it a job. |
| ADR-0358's scan code and its owner. | D4 reads it first; the rule is an amendment asked of ADR-0358's owner, in D's PR. |
| R5 (mark by raw peak) in group A. | In A1 only if class C holds with the p999 bar; otherwise a BACKLOG follow-up. |
| The tuner's product name (the rule file of 2026-12-04 and a later owner note differ). | This plan renames nothing; ids never change. |
| Who decides it is good. | The owner, on their own takes (2026-12-08). D merges on the fail-first tests; the item closes on the owner's word. No other editor is compared, rendered or named. |
| A target of ADR-0360 section 8 is missed, or the owner names a fault. | A follow-up in group F, re-planned by the architect with what was heard or measured; nothing is adopted before its licence is confirmed from source. |
| Sidecar lost (session copied by hand). | Sound kept, re-edit lost; the take then counts as unused and goes to the Trash (restorable), never deleted by this feature. |

## 13. Done =
- [ ] contract PR merged
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done; the owner has said it is good on their takes
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
