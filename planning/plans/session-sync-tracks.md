# Plan: session.sync_tracks - Sync Tracks (offline multitrack time alignment)

Status: approved
Written by: architect (this session)   Dispatched by: coordinator (owner-authorised direct push to main)
Architect sign-off: 2026-12-01, owner corrections of 2026-12-01 included
(cut points chosen from the musical structure, not from silence; many cuts are
fine; one undo step; performance and limits measured)

## 1. Goal and user experience  (architect)
The operator chooses Edit > Sync Tracks... (key `edit.sync_tracks`). A window
opens and lists the session's audio tracks, with their units: edit groups and
stereo pairs move together. The reference is Auto, the beat grid, or a
chosen track. Analyse runs `sonora-analyze sync-tracks` offline with
progress, and Cancel stops it. The preview then shows:
- the song's measured tempo and its confidence next to the session tempo,
  with a "Set session tempo" button (the existing beat-to-tempo path), and
  the key found;
- one row per track: its unit, confidence, Applied or "left alone (low
  confidence)", number of cuts, median and largest offset in ms, worst join
  dip in dB. A row expands to every piece's offset in ms.
Apply makes one undo step, "Sync Tracks"; Undo restores everything and Redo
re-applies it. Cancel changes nothing. Low-confidence tracks are never moved.
Out of scope: stretching inside notes (Elastic Audio), tempo maps that
change within the song, MIDI tracks.
Acceptance: the QML test drives Analyse (scripted runner), then Preview, then
Apply, and checks that Undo restores the snapshot; the doc
`docs/user/sync-tracks.md` exists.

## 2. Design  (visual-designer)
N/A - a utility window in the existing AI-window style (Mix Assistant /
Vocal Glue layout: header, settings row, table, footer buttons); no faceplate.

## 3. Contracts and integrations  (architect + owner engineer)
- ADR-0353. Protocol 118 (operation `SetPlaylistRegions`, PlaylistOp family,
  `common/model/include/sonora/model/playlist_regions.h`; codec, apply and
  replication; `kMaxPlaylistRegions` = 65,536).
- The report schema `plugins/analyze/include/sonora/analyze/sync_tracks_report.h`
  (pass "sync-tracks", schema 1), with a strict reader, a writer and a
  round-trip test.
Reserved numbers: ADR-0353, protocol 118. No session or window format change.
Acceptance: `model_*` and `api_*` wire tests pass with protocol 118, and the op's
apply/undo/codec tests pass.

## 4. DAW core  (rt-engineer)
`SetPlaylistRegions` apply (`common/model/src/apply_playlist_regions.cpp`).
The operation is control-thread only and is never reached from `process()`.
Deliverables: the op, its validation (Decision 5), its codec, the
mix-only-revision table row, and the protocol notes.
Acceptance: `common/model/tests/test_playlist_regions.cpp` (apply, every
refusal, undo/redo, codec round trip, the limit, 12,000 regions applied and
undone, with the time printed).

## 5. Plugins, DSP, host  (dsp-engineer)
`plugins/analyze/src/synctracks/`:
- `onsets.*`: full-rate spectral-flux onsets with strength.
- `offsets.*`: per-onset deltas against the reference, robust piecewise
  constant segmentation (min one beat, change threshold 1.5 ms), and
  confidences.
- `joins.*`: the cut onset choice, the NCC/zero-crossing refinement of J,
  the crossfade length by material, and the join measurement.
- `units.*`: units from groups and stereo pairs, and the rendering through
  the bed renderer.
- `sync_pipeline.*`: the reference choice and the whole pass.
- `app/cmd_synctracks.cpp`: the CLI (exit codes 0/1/2/130, progress
  "sync-tracks: unit N of M" on stderr).
CPU: offline only, with no RT class. Budget (owner, 2026-12-01): 40 tracks x 5 min at 48 kHz in <= 3 minutes on 4 cores and < 1 GB, asserted by a slow/timing performance test; precision first within it. The UI shows progress and offers a clean Cancel.
Acceptance: `analyze_synctracks_*` tests pass in under 60 s in Release with
SONORA_DSP_QUICK=1.

## 6. UI  (ui-engineer)
- `ui/sync_tracks/` (Qt-free): the job runner (spawns sonora-analyze, the
  same way as ui/vocal_glue), the planner (report + snapshot -> Compound),
  and the preview model.
- `ui/qt/src/sync_tracks_controller.*`, `ui/qt/qml/SyncTracksWindow.qml`,
  the AiWindows loader, the Edit menu entry, and the keymaps
  (`keymaps/*.json`, `edit.sync_tracks`).
Acceptance: `ui_sync_tracks_*` and `ui_sync_tracks_window` tests pass.

## 7. Tests  (tester)
Deterministic synthetic audio, no wall clock in any assertion:
- click tracks and noisy drum-like bursts with known offsets: recovered
  offsets within 1 ms (0.5 ms target);
- a wandering take (offset changes mid-song): a cut at every change, none
  elsewhere;
- sustained signals with no quiet frame (a harmonic bass tone with note
  changes; a distorted-guitar-like tone of saturated harmonics plus noise):
  synced, every join's dip under 1.5 dB and its derivative jump under 2x;
- every join has a crossfade; transient joins short, sustained joins long;
- low-confidence units untouched; group members get identical edits;
- the Compound is one undo step, and undo restores the snapshot exactly;
- the planner at the region cap and at the wire limit: refused by name;
- performance: 40 tracks x 300 regions planned, applied and undone, with
  the times printed.
Labels: analyze, model, ui.

## 8. QA  (tester)
Analyse on a real session; listen to the joins on bass and guitar; undo and
redo. Unverified here: no real multitrack recordings and no listening.

## 9. Quality checks
No RT path is touched, because the op runs on the control thread (micro-build
--no-rtsan). Files stay under 500 lines. Code review looks at the op's
validation (it must not accept what Split/Move/SetCrossfade would refuse)
and at the planner's id reservation. Docs: `docs/user/sync-tracks.md`, the
help index, and the protocol notes in messages.h.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`, `gates-and-checks.md`.

## 11. Dependencies and order
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| op SetPlaylistRegions | rt-engineer | M | high | opus | main (direct) | main | common/model, contracts/api |
| analysis + CLI | dsp-engineer | L | med | sonnet/opus | main | main | plugins/analyze |
| planner + runner | ui-engineer | M | high (undo integrity) | opus | main | op | ui/sync_tracks |
| window + keymaps | ui-engineer | M | med | sonnet | main | planner | ui/qt, keymaps |
| docs | ui-engineer | S | low | haiku | main | window | docs/user |
Integrator: this session. Single change set pushed to main in stages (owner-authorised).

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Reference choice | Auto = tightest unit to its own beat grid; Grid and a named track are offered |
| Different instruments' attacks differ (pick vs stick) | only strong onsets are matched; median per segment |
| Offset larger than half the note spacing | search span 60 ms; a bigger offset gives low confidence and the track is left alone |
| Tempo set inside the undo step? | No: SetSettings is not undoable; a separate button |
| Over 256 tracks | refused by name (Compound cap) |

## 13. Done =
- [x] plan and ADR
- [ ] op + tests; analysis + CLI + tests; planner + tests; UI + tests; docs
- [ ] micro-build green at each stage; no file past ~500 lines

## 14. Amendment: kit gestures (2026-12-07, ADR-0353 "Kit gestures")
Fixes `analyze_synctracks_kit_pipeline` without editing it. One PR, area
plugins/analyze (one context, one gate).

| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| gesture attacks + anchor + join + follow | dsp-engineer | M | med | sonnet | fix/synctracks-kit-gesture | origin/main (reuse ideas of 14635f8c6, not its whole-signal pass) | plugins/analyze/src/synctracks/phase2 (new `kit_gesture.{h,cpp}`), onsets.cpp untouched, plugins/analyze/tests (new unit test `test_synctracks_kit_gesture.cpp`, label analyze) |

Steps: (1) per-role local flux around pooled onsets (rule 2); (2) gesture
grouping + anchor priority (rules 1, 3); (3) planner: join before earliest
attack, fade fit/skip (rules 5, 6), `hits_moved` per gesture; (4) followers
on anchor shift (rule 7). Unit test: kick 3/15/29 ms before a hat moves with
it, join before the kick, 31 ms is two gestures, a 1.5 ms gap skips.
Done = kit_pipeline, kit_joins, kit_rules green unchanged; suite time <= 51 s
printed in the PR; per-gesture attacks printed once for the unverified item.
Default for any open point: keep the pooled behaviour for cymbal-only events.

Amendment 2 (2026-12-07): same slice and branch (fix/synctracks-kit-gesture),
add ADR-0353 decision 8 (copy-flagged onsets as return points, option b) and
a unit test (moved follower returns on a copy-flagged onset at an unmoved
kick; a copy-flagged onset never starts a move). Grade unchanged M/med,
sonnet. Researcher: measure the kit-stage +10% on the owner's session.

## 15. Amendment: window price (2026-12-07, ADR-0353 "Window price")
Fixes `analyze_synctracks_phase2_tempo` (D2 18.06 ms / 4 windows, D3
15.38 ms) without editing any test, limit or fixture. One PR, area
plugins/analyze.

| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| two-pass window cut | dsp-engineer | M | med | sonnet | fix/synctracks-window-price | origin/main | plugins/analyze/src/synctracks/phase2/drum_windows.cpp (`cut_windows`; split ramp pass into a new `ramp_refine.{h,cpp}` if the file passes ~500 lines), new unit test plugins/analyze/tests/test_synctracks_phase2_ramp.cpp (label analyze) |

Rule (ADR-0353 "Window price"): pass 1 unchanged at `4 s^2 ln M`; if
>= 3 windows, every maximal run of >= 3 consecutive usable windows whose
slope changes share one non-zero sign is re-cut by the same DP inside its
span at `s^2 ln M`, never fewer windows than it had; grid unchanged.
Fallback only if D2 or D3 still fail: per-window quadratic test
`c^2 S_qq / s^2 > 2 ln M_j` inside ramps, as the ADR states.
Unit test: synthetic ramp of 3 monotone windows gets refined; a step
(2 windows) and a non-monotone 3-window run are left alone.

Acceptance (all unchanged, `SONORA_DSP_QUICK=1`, printed in the PR with
times): `analyze_synctracks_phase2_tempo` (D2-D5, D7),
`analyze_synctracks_phase2_steady` (D1 every seed one window, D6),
`analyze_synctracks_phase2_live`, `_phase2_fill`, `_phase2_guard`,
`_phase2_runover`, `_phase2_roles`, `analyze_synctracks_kit_pipeline`,
`_kit_joins`, `_kit_rules`, `analyze_synctracks_tempo`, plus the new unit
test; or simply `ctest -L analyze -R synctracks`. Print per-scenario window
counts and worst errors once. Default for any open point: keep pass 1's
result.

Revision 1 (2026-12-07, ADR-0353 "Window price" Revision 1): replaces the
rule and fallback above. In a run of >= 3 monotone windows the two end
windows are plateaus, each kept as one window holding >= 0.75 of its bars
(knot only in its inner quarter); the span between is re-cut at
`s^2 ln M`; plateau knots and interior chosen jointly; a turning window
shared by two runs keeps its middle half. Quadratic fallback withdrawn;
new fallback: keep 0.5 plus a one-time plateau merge when the slopes
differ by < 2 standard errors. Unit test adds: the flat ends of a ramp are
not split. Acceptance list unchanged and run in full (steady D1 every
seed, D6, live, fill, guard, runover, roles, kit suites), not only tempo.
