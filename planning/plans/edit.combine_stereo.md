# Plan: edit.combine_stereo - Combine to stereo / Split to mono, and the import fold fix

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect, 2026-11-17
Reserved numbers: ADR-0279 (`brain/decisions/ADR-0279-combine-to-stereo.md`),
protocol 98. No session, window or codec format change.

## 1. Goal and user experience  (architect)
Owner request, 2026-11-17.
- **Combine to stereo.** The user selects two mono audio tracks ("Teclado L"
  and "Teclado R"), or only one of them, and picks Track > Combine to Stereo
  (or right-click on the track name > Combine to Stereo). One stereo track
  "Teclado" replaces them at the L track's place: paired clips with L's
  edges, fades, clip gain and mute; L's inserts (now stereo), sends, fader,
  output and automation; pan becomes balance (hard L + hard R = centre).
  One Edit > Undo brings both mono tracks back exactly.
- **Split to mono.** On a stereo audio track, Track > Split to Mono (and the
  name context menu) gives "Teclado L" and "Teclado R", panned hard left and
  right, same fader, sends, output and inserts (now mono). One undo step.
- **Refusal.** When combining would change audio (a clip with no partner
  within 32 samples, an alternate playlist with clips, an insert with no
  stereo layout, an armed/recording/frozen track, not two mono audio
  tracks), nothing changes and a held notice names the first cause.
  Dropped right-side settings (fader, clip gain, inserts, sends, pan
  automation) do not refuse; a notice lists them.
- **Import.** AAF and ptx import fold "Teclado L/R" and "Over L/R" of the
  owner's session into stereo tracks.
Out of scope: more than two channels, surround, MIDI, combining tracks with
different sample positions beyond 32 samples, keymap bindings (none in Pro
Tools by default; menu only).
Acceptance: section 7 tests pass; section 8 scenarios done.

## 2. Design  (visual-designer)
N/A - two menu entries in existing menus and the existing held-notice
style; no new screen or faceplate. ui-engineer follows the current Track
menu and track-name context menu layout (entries after "Duplicate...",
separated, greyed when the selection does not qualify).

## 3. Contracts and integrations  (architect + rt-engineer)
Contract PR first, small, its own PR (slice C).
Deliverables / paths:
- `common/model/include/sonora/model/stereo_pair.h` + `common/model/src/stereo_pair.cpp`:
  `stereo_names_pair` (moved verbatim from `interchange/src/stereo_names.cpp`),
  `kStereoFoldTolerance = 32`, `StereoSpan`, `StereoMatch match_stereo_spans(...)`,
  `find_stereo_partners(...)` (ADR-0279 section 1). `interchange/include/sonora/interchange/stereo_names.h`
  becomes a forwarding include; its `.cpp` is deleted.
- `contracts/api/include/sonora/api/messages.h`: the protocol version constant set to 98, with
  the history comment; command names `track.combine_stereo`,
  `track.split_mono`; capability `track.stereo_combine`.
- `common/model/include/sonora/model/stereo_combine.h`: the planner
  interface `CombinePlan plan_combine(const Session&, TrackId l, TrackId r)`
  / `plan_split(const Session&, TrackId)` returning either a `Compound` plus
  a list of dropped settings, or a `Refusal { cause, text }`. Slice C ships
  it with a fake implementation (always refuses "not implemented") and a
  contract test.
- Test: `common/model/tests/test_stereo_pair.cpp` (label `model`) covering
  names, spans at 0/32/33 samples, lone spans, non-adjacent partners.
Reserved numbers: ADR-0279, protocol 98 (main is at 97; open PRs #893 and
#894 reserve none; no remote branch carries 98 or ADR-0276..0279).
Acceptance: `ctest -L model -R stereo_pair` passes; `ctest -L interchange`
still passes after the move (behaviour unchanged in slice C).

## 4. DAW core  (rt-engineer)
### 4.1 Combine / split planner (slice E)
`common/model/src/stereo_combine.cpp` (+ split into `stereo_combine_clips.cpp`
and `stereo_combine_mix.cpp` to stay under 500 lines): builds the Compound of
ADR-0279 sections 3 and 5 from existing leaves; the insert transfer reuses the
state-snapshot path `track.duplicate` uses. Runs on the command thread; the
audio thread only sees the swapped snapshot. Nothing in `Session::process()`
changes; no allocation, lock or throw is added to the RT path.
### 4.2 Engine command (slice E)
Engine command handler for `track.combine_stereo` (args: one or two track
ids) and `track.split_mono` (one id): find the partner with
`find_stereo_partners` when one id is given; apply the Compound as one undo
step; send the refusal or dropped-settings notice. Capability advertised.
Acceptance: section 7 engine/model tests.
### 4.3 Import fold fix (slice I)
Why the owner's "Teclado L/R" and "Over L/R" stayed mono. Unverified until
reproduced with the owner's files; three causes in the code, ranked:
1. **Adjacency.** Both `fold_stereo_pairs` (AAF) and `pair_stereo_tracks`
   (ptx) only test track i against i+1. Any track between L and R (or R
   before L) leaves them mono. Both pairs failing in one session points here.
2. **AAF index-by-index compare.** `align_pair` requires the same number and
   kinds of components. Edges up to 32 samples apart are "allowed", but a
   sub-tolerance filler at the start of one side only (L starts at 0, R at
   12) or a transition on one side gives different counts and refuses the
   pair; its own tolerance check never runs.
3. **AAF tolerance in edit units.** `32 * num / (den * sample_rate)` is
   integer arithmetic; at a slot edit rate that is not the sample rate it
   rounds to 0, so any offset refuses.
Fix: AAF and ptx call `find_stereo_partners` and `match_stereo_spans` from
`stereo_pair.h`, AAF converting component positions to sample spans first.
The plugin-engineer first reproduces with the owner's AAF/ptx if the lead can
supply them (path not known to the architect), else with synthetic fixtures,
one per cause, written as failing tests before the fix; the report says
which cause the owner's file hit.
Deliverables: `interchange/src/aaf_stereo.cpp`, `interchange/ptx/src/ptx_stereo.cpp`,
tests in `interchange/tests/test_aaf_stereo.cpp` and the ptx stereo test file.
Acceptance: `ctest -L interchange` passes, with new cases "L and R not
adjacent", "R first", "12-sample leading filler on R" each folding.

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)
N/A - no processor changes. Insert re-instantiation at another channel
count uses the existing host path; a plugin with no such layout refuses.

## 6. UI  (ui-engineer)
Bound to section 3's command names and capability.
- Track menu: "Combine to Stereo" and "Split to Mono" after "Duplicate...",
  enabled per selection (two mono audio, one marked mono with a partner, or
  one stereo audio track) and only when the engine advertises
  `track.stereo_combine`.
- Track-name context menu: the same two entries.
- The refusal shows as a held notice (existing notice widget).
- Paths: `ui/qt/src/edit_tracks.cpp`, `ui/qt/src/session_model_commands_track.cpp`,
  the context-menu source beside it; tests in `ui/qt/tests/test_tracks.cpp`
  (or a new `test_tracks_stereo.cpp` if that file is past 500 lines).
- Screenshots: regenerate the Track menu and track-name context menu scenes
  under `docs/images`, open them, list them in the PR (isolated
  XDG_RUNTIME_DIR, never the owner's live engine).
Acceptance: `ctest -L ui -R tracks` passes; screenshots committed.

## 7. Tests  (tester)
- `model`: `test_stereo_pair.cpp` (slice C); `test_stereo_combine.cpp`:
  combine then undo gives back the exact session (round-trip compare), split
  then combine is identity, each refusal cause, balance mapping, dropped
  list, 100-track session performance sanity (planner under 50 ms, no
  wall-clock assertion: count operations instead).
- `engine`: command round trip through the API (`track.combine_stereo` one
  id and two ids, `track.split_mono`), notice on refusal, Hello refuses 97.
- `interchange`: the three import cases of 4.3.
- `ui`: menu enablement per selection and capability.
- Local-CI contexts touched: model, engine, interchange, ui
  (`tools/local-ci.sh --dry-run` pasted by the integrator in the PR).

## 8. QA  (tester)
- The owner's session: import AAF and ptx; "Teclado" and "Over" arrive
  stereo.
- Two mono tracks recorded as a pair: Combine, play, compare null against
  the two mono tracks panned hard (bounce both, invert, sum = silence).
- Combine with one R clip moved 40 samples: refused, held notice, nothing
  changed. Move it back within 32: combines.
- Split, Undo, Redo, save, reopen.

## 9. Quality checks
RTSan on the engine target (no RT path change expected; the auditor
confirms the Compound is applied by the existing swap). Code review focus:
undo exactness, refusal before any mutation, the moved function unchanged.
Files under 500 lines. Docs: user manual Track menu page; ADR-0279.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`; `.claude/context/` files for model, engine,
interchange and ui. Refactor (slice C's move) and feature stay in separate PRs.

## 11. Dependencies and order
Contract PR (C) -> parallel E, I, U from C's branch -> integrator -> one PR.
Delivery grouping: two PRs total. PR 1 = slice C (contract, small).
PR 2 = E + I + U + this plan's tests and docs as one feature PR: they share
the `stereo_pair` module and one QA pass, so one CI run covers them.

| Slice | Agent | Difficulty (S/M/L) | Risk (low/med/high) | Tier (haiku/sonnet/opus) | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| C contract: stereo_pair move + planner interface + protocol 98 + fake + test | rt-engineer | M | high | opus | feat/edit.combine_stereo.contract | origin/main | common/model stereo_pair.*, stereo_combine.h, contracts/api messages.h, interchange stereo_names.h |
| E engine op: planner Compound, command handler, notices, undo | rt-engineer | L | high | opus | sub/edit.combine_stereo/engine | C | common/model/src/stereo_combine*.cpp, engine command handler, tests |
| I import fold fix (AAF + ptx on the shared rule) | plugin-engineer (owner of `interchange/**`) | M | med | sonnet | sub/edit.combine_stereo/import | C | interchange/src/aaf_stereo.cpp, interchange/ptx/src/ptx_stereo.cpp, interchange tests |
| U UI: Track menu + track-name context menu + screenshots | ui-engineer | M | med | sonnet | sub/edit.combine_stereo/ui | C | ui/qt/src/edit_tracks.cpp, session_model_commands_track.cpp, ui/qt/tests, docs/images |
| T tests and QA | tester | M | med | sonnet | (on feature branch) | integrated branch | tests of section 7, QA of section 8 |

Integrator: the rt-engineer of slice E merges I and U into `feat/edit.combine_stereo`.
Single PR title: `edit.combine_stereo: Combine to Stereo / Split to Mono (one undo step, protocol 98, ADR-0279) and the AAF/ptx stereo fold fix`

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Tolerance | Keep 32 samples (#916), one constant in `stereo_pair.h`. |
| Pair marker | "Name L"/"Name R", also `_L`, `.L`, `Left`/`Right` (the moved rule). |
| How a refusal shows | Held notice, nothing changed, first cause named. |
| Two selected tracks without markers | Upper track is L; the combined name is L's name. |
| R's differing fader/clip gain/inserts | L's kept; listed in a notice; no refusal. |
| Pan not hard L/R | Balance = mean of the two pans; noted. |
| Alternate playlists with clips | Refuse (a take could be lost). |
| Insert with no stereo/mono layout | Refuse, naming the plugin. |
| Owner's AAF/ptx not available to the agent | Synthetic fixtures per cause; report which cause stays unconfirmed. |
| Researcher measurement needed | None: no PipeWire or disk-throughput assumption. |

## 13. Done =
- [ ] contract PR merged
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
