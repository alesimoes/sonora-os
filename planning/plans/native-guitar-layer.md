# Plan: native-guitar-layer - AS Guitar Layer (clean note-following layer under distorted guitar)

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect, 2026-12-15
Reserved: ADR-NNNN placeholder (next free on main is 0381; the coordinator
reserves the number at launch). Protocol: placeholder `P` (main is 126, 127 is
reserved for the strip automation branch; the coordinator reserves the next,
expected 128).

Names and ids (checked 2026-12-15: no `guitar_layer`, `GuitarLayer`,
`guitar-layer` or "Guitar Layer" anywhere on main): display name
`AS Guitar Layer` (design-faceplates.md, owner 2026-12-07), analysis id
`guitar.layer`, wire command `analysis.guitar_layer.*`, module
`plugins/analyze/src/guitar_layer/`, synth in `common/pluck/` (new neutral
module, no platform header; ADR-0008 §1). No brand, artist or song name in
code, fixtures, presets or docs (ADR-0011). It is an offline analysis plus a
render, not a real-time insert: there is no LV2 URI / VST3 UID; if a later
real-time version is wanted it gets its own plan.

Dependency on in-flight work: `plugins/analyze/src/guitar_rebuild` and the
spectral match of ADR-0379 are NOT on main yet (checked 2026-12-15). This plan
reuses from them only the render-to-new-track path (mix.plan.apply with paired
AddSource/PlaceRegion, ADR-0307 amendment, already on main) and the brightness
measurement. Default: if guitar-spectral-rebuild has not merged when S4
starts, S4 uses the ADR-0307 path directly and a local band-energy meter
(common/dsp), and does not wait.

## 1. Goal and user experience  (architect)
Distorted guitars lose definition: saturation smears attacks and turns notes
into a dense band. The layer adds a CLEAN plucked-string track that plays the
same notes, mixed low under the distorted guitar, for brightness and note
definition. Explicitly NOT saturation, exciter or harmonic generation from the
signal: the layer is synthesized from detected notes only.

Flow (same shape as the vocal pitch editor and the guitar rebuild):
1. User selects a guitar track or bus, opens Analyze > AS Guitar Layer,
   optionally picks a reference track (for brightness) and presses Analyze.
2. Offline, non-causal analysis (worker thread, progress bar, cancellable):
   onsets, pitch (single notes and power chords always; up to 4-note chords
   "where feasible", flagged low confidence), duration, palm-mute vs open,
   confidence per note.
3. Review: a note lane over the guitar waveform. User mutes/unmutes a note,
   drags its start/end, changes its pitch by semitone, deletes it. Low
   confidence notes are shown greyed and are muted by default (dropped from
   render unless the user unmutes them). Audition plays the layer alone or
   under the guitar (preview render of the visible range, offline, not RT).
4. Shape: brightness toward reference (presence 2-5 kHz, air above), level
   (dB under the guitar, default -12 dB), low-cut (default 250 Hz), pluck
   position/brightness, decay. Fizz rule enforced: 5-9 kHz energy never above
   target + tolerance (tolerance default 1.0 dB, ADR-0379's value).
5. Render: a new track "<source> Layer" under `Audio Files/` with a sidecar
   (`.guitarlayer.json`: notes incl. muted ones, settings, version), routed to
   its own bus fed into the same destination as the guitar. Applied through
   mix.plan.apply as ONE undo step. Re-open from the sidecar to edit and
   re-render (replaces the file, new undo step).
No MIDI anywhere: notes live in the analysis result and the sidecar only.
Out of scope: real-time insert, MIDI export, bass, clean-guitar input, amp
modelling of the layer, re-pitching the original guitar.
Acceptance: QA scenario 8.1 runs end to end on the fixture; undo removes
track, bus and file reference in one step.

## 2. Design  (visual-designer)
Window (not a faceplate: an analysis tool like the vocal pitch editor), skill
`faceplate-design` for the shape controls panel. Note lane (piano-roll style
lane of notes on a pitch axis over the waveform, confidence as opacity, palm
mute as a hatched note), shape panel (Level, Low Cut, Presence, Air, Pluck,
Decay, Reference picker, fizz meter 5-9 kHz with target line), footer
(Analyze, Audition, Render, progress). Own look, no brand.
Deliverables: `docs/design/guitar-layer.md` spec, no committed screenshots.
Acceptance: spec names every control, range, default and keyboard binding
(M mute note, Del delete, Up/Down semitone, Space audition).

## 3. Contracts and integrations  (architect + plugin-engineer)
Small first PR, merged before slices S2-S6.
- `contracts/api/include/sonora/api/guitar_layer.h`: `LayerNote` (start,
  end samples, midi-free pitch as Hz + semitone index, chord voices up to 4,
  articulation {open, palm_mute}, confidence 0..1, muted flag, user_edited);
  `LayerSettings` (level dB, low-cut Hz, presence dB, air dB, pluck, decay,
  reference track id, fizz tolerance dB, confidence threshold default 0.6);
  `LayerAnalysis` (notes, source track, sample rate, analysis version).
  Plain data, JSON round-trip.
- Wire: `analysis.guitar_layer.analyze` (start job, progress events like the
  existing analysis jobs), `analysis.guitar_layer.render` (notes + settings ->
  file under Audio Files/ + sidecar -> returns a mix plan), applied by the
  existing `mix.plan.apply` (ADR-0307 AddSource+PlaceRegion pair, AddTrack,
  bus + routing) as one Compound. No new apply command.
- Protocol bump to `P` (placeholder, coordinator reserves; expected 128).
- Fake in `contracts/api/testing/src/fake_engine_guitar_layer.cpp`, wire test
  `contracts/api/tests/test_guitar_layer_wire.cpp`.
- ADR-NNNN `guitar-layer-note-following-synth` travels with this PR: offline
  note analysis + synthesized clean layer; alternatives rejected below.
Acceptance: `ctest -L api` passes the new wire test; JSON round-trip of every
field; the fake renders a silent file and its plan applies and undoes.

## 4. DAW core  (rt-engineer)
No RT-path change: render is offline on a worker; the result is an ordinary
audio track. Engine work is only the job handler wiring analyze/render to the
analysis worker pool (same as the vocal pitch jobs) and writing the sidecar
atomically (temp + rename) before the plan is returned; a failed render leaves
no track and no partial file.
Deliverables: `engine/src/analysis/guitar_layer_job.cpp` (< 300 lines).
Acceptance: render failure test (disk full fake) leaves session unchanged.

## 5. Plugins, DSP, host  (dsp-engineer)
S3 detection `plugins/analyze/src/guitar_layer/`:
- Onsets: spectral flux + phase deviation on a pre-emphasised signal,
  non-causal peak picking (look-ahead/back), backtracked to energy rise.
- Pitch: per segment, harmonic-sum salience over a CQT/log-spectrum with
  octave-error check; single note via `common/pitch` (pYIN tracker) on the
  low-passed (< 1.5 kHz) signal; power chord = root + fifth (+ octave)
  template match; polyphony beyond that by iterative salience peel-off, max 4
  voices, each voice capped confidence 0.5 (shown, muted by default).
- Duration: offset when the note's harmonic energy drops 20 dB or next onset.
- Palm mute: decay rate + high-band energy ratio in the first 80 ms.
- Confidence: product of salience margin, pitch stability, onset strength.
  Below threshold: dropped from render (kept muted in sidecar). Never invent a
  note to fill a gap.
S4 synth `common/pluck/`: extended Karplus-Strong (fractional delay via
Thiran all-pass, loss filter, pick-position comb, dynamic damping for palm
mute), per-voice, deterministic (fixed seed noise burst per note index), all
coefficients from Hz so results are sample-rate independent (44.1/48/96 k
match within tolerance). Then shaping: low-cut, presence and air shelves
fitted toward the reference band energies, fizz limiter on 5-9 kHz (static
gain so band <= target + tolerance), level.
CPU: offline. Bound: a 3-minute stereo 48 kHz song analyses + renders in
<= 30 s on the CI runner class (analysis <= 20 s, synth <= 10 s), measured by
the test with `SONORA_DSP_QUICK=1` on a 30 s excerpt and extrapolated; full
song timing is a nightly `slow` test. Assumption, unverified: pYIN on 3 min
fits 20 s; measured in S3 (researcher if over).
Acceptance: gate of section 7 passes.

## 6. UI  (ui-engineer)
Window per section 2, bound to `guitar_layer.h` and the two wire commands;
edits are local to the window until Render (no engine state per note edit).
Deliverables: `ui/src/analysis/guitar_layer/` (files < 500 lines each).
Acceptance: UI test drives analyze (fake) -> mute note -> render -> plan
applied; undo restores.

## 7. Tests  (tester)
- Fixture generator `plugins/analyze/tests/guitar_layer/fixture_gen.cpp`:
  synthesized guitar-like notes with KNOWN notes (single notes E2-E5, power
  chords, palm-muted chugs, a 3-note chord), then the existing saturator
  (`plugins/native/saturator`) at high drive. Deterministic, generated at test
  time, nothing binary committed.
- Quality gate (`dsp_guitar_layer_detect`): note match = same semitone and
  onset within 30 ms. Single notes recall >= 0.95, precision >= 0.95; power
  chords (root correct) recall >= 0.90, precision >= 0.90; palm-mute
  classification >= 0.85; onset error median <= 10 ms, p95 <= 25 ms;
  polyphonic (3+ voices) reported, not gated (precision >= 0.7 target).
  Precision is the stricter one: a wrong note is worse than a missing one.
- `dsp_pluck_synth`: determinism (bit-identical twice), SR independence
  (fundamental within 1 cent, decay T60 within 5% at 44.1/48/96 k), palm
  mute T60 shorter by >= 3x.
- `dsp_guitar_layer_shape`: presence/air within 1 dB of target; 5-9 kHz never
  above target + tolerance (asserted per 1 s window).
- Validate without listening: the above, plus a re-analysis round trip:
  detect on the rendered layer alone must recover the edited note list
  (recall/precision >= 0.98), and a null test that muted notes produce
  silence (< -90 dBFS) in their span.
- Labels: `dsp` (+ `slow` for full-song timing), targets reachable from
  `sonora_portable`, names `dsp_*`.
Acceptance: `SONORA_DSP_QUICK=1 ctest -L dsp -R guitar_layer|pluck` green,
each suite < 60 s in Release; output pasted in the PR.

## 8. QA  (tester)
8.1 Fixture song: analyze, mute two notes, shift one, render, check new track
under Audio Files/, sidecar contents, one undo removes all, redo restores.
8.2 Reopen from sidecar, change level, re-render. 8.3 Cancel mid-analysis.
8.4 Mono, stereo, 44.1 and 96 kHz sessions. 8.5 Silence input: zero notes,
Render disabled, clear message.

## 9. Quality checks
No RT path touched (confirm with rt-safety-auditor on the job wiring only).
ASan on the new tests (nightly). Files < 500 lines. Review focus: no note
invented below threshold, determinism, fizz rule, atomic sidecar. Docs:
`docs/user/guitar-layer.md`, `brain/INDEX.md` ADR line.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`, `design-faceplates.md`; `common/pluck` neutral
(ADR-0008 §1), DAG entry in `tools/module-deps.allow`.

## 11. Dependencies and order
S1 contract PR -> S2..S6 in parallel from it -> integrator -> one PR.
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| S1 contract + ADR + fake | plugin-engineer | M | high | opus | feat/guitar-layer-contract | main | contracts/api/..., brain/decisions/ADR-NNNN-* |
| S2 design spec | visual-designer | S | low | haiku | feat/guitar-layer-design | main | docs/design/guitar-layer.md |
| S3 note detection + fixture + gate | dsp-engineer | L | med | sonnet | feat/guitar-layer-detect | S1 | plugins/analyze/src/guitar_layer, tests |
| S4 pluck synth + shaping | dsp-engineer | M | med | sonnet | feat/guitar-layer-synth | S1 | common/pluck, plugins/analyze/src/guitar_layer/shape* |
| S5 job + render + sidecar | rt-engineer | M | high | opus | feat/guitar-layer-render | S1 | engine/src/analysis/guitar_layer_job.cpp |
| S6 UI window | ui-engineer | L | med | sonnet | feat/guitar-layer-ui | S1+S2 | ui/src/analysis/guitar_layer |
S5 is high because it writes to storage and the session (a take must not be
damaged). Integrator: integrator (sonnet). Single PR title:
"AS Guitar Layer: note-following clean layer for distorted guitar".
Delivery: S1 alone (small PR), then one feature PR; it shares no files with
guitar-spectral-rebuild and may land before or after it.

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Polyphonic detection on distorted chords is unreliable (intermodulation, missing fundamentals) | Gate only single notes and power chords; 3+ voices shown muted at confidence <= 0.5; documented limit |
| Octave errors under heavy distortion | Harmonic-sum with octave check; user shifts in review; gate measures it |
| Karplus-Strong vs additive | KS (cheap, natural pluck/damping, deterministic); additive rejected as costlier and less natural on decay |
| Alternative: exciter / harmonic generation | Rejected: owner order excludes it, and it adds fizz the fizz rule forbids |
| Alternative: MIDI track + instrument | Rejected: no MIDI in Sonora; notes stay in the sidecar |
| No reference track chosen | Use built-in default target (presence +2 dB, air +1 dB relative to the guitar) |
| Confidence threshold | 0.6, user-adjustable in the window |
| Layer stereo | Mono layer, panned with the source; stereo source -> analyze mid |
| Time bound unmet | Unverified assumption; S3 measures; researcher if > 30 s per 3 min |
| guitar_rebuild not on main | S4/S5 do not wait (see top) |

## 13. Done =
- [ ] contract PR merged
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
