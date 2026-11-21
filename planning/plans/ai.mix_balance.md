# Plan: ai.mix_balance - Mix Balance: offline analysis proposes a visible multiband + EQ chain that balances the mix before mastering

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-11-20
Research: `brain/research/2026-11-20-mix-balance-ai.md`.
Binds: ADR-0038/0045 (plan = session operations, diff, one undo), ADR-0066
(analysis passes, model loading, no silent fallback), ADR-0072 (reference
matching), ADR-0309 (Tone Match features/search core), ADR-0011 (CPU class,
no brands), ADR-0061 (micro build gate), ADR-0008 §1 (neutral modules).
Family: `ai.tone_match_plugin` (#1067), `ai.tone_match_drums` (#1068),
`ai.vocal_glue` (#1069). Distinct from `claude.assistant` (#1065: text,
gain/pan/send, optional Claude) and from `ai.master` (parallel plan).

Amended 2026-11-21 by `ai.agent_protocol` (ADR-0337, ADR-0338): exposed as ssp `plan.propose(mixbalance)` / `analyze.run(mixbalance)` (ai.agent_protocol T4); the window flow is unchanged.

## 0. On main today

- `plugins/analyze`: `mix_analysis.cpp` (Welch long-term spectrum of the
  mono sum, loudness), `timbre/`, `key/`, `mastering_plan/rules` (the
  master's rule engine), `sonora-analyze` subcommands (ADR-0066).
- `engine/control/src/mix_planner*.cpp`: mix assistant planners emitting
  session operations as one undo group (ADR-0038/0045), `mix_planner_inserts`
  already inserts native plugins by id with params.
- Natives: `multiband` (with `multiband_response.cpp`), `eq`, `compressor`,
  `mixbus`, `vocal_balance`. Faceplate spec `docs/design/multiband-faceplate.md`
  (#1066) and `planning/plans/ui.multiband_design.md` (named coloured bands,
  crossover strip).
- Tone Match core (ADR-0309, PR-A of #1067 pending): `ChainRenderer`,
  `ToneSearcher`, CMA-ES, `ChainProposal`.

## 1. Goal and user experience  (architect)

"Mix Balance" window, opened from the Mix window menu (and the mix bus
strip's insert menu):
1. Scope: the operator picks tracks (default: all audio tracks routed to the
   mix bus) and a region (default: whole song; suggested: loudest 60 s).
2. Target: **No reference** -> genre target curve from our own table (Rock,
   Pop, Acoustic, Electronic, Hip-hop, Jazz, Speech, Flat; default "Auto" =
   nearest curve to the current mix, shown) or **Reference** -> a file of the
   owner's (ADR-0072 path), long-term spectrum and band dynamics taken from it.
3. "Analyse": `sonora-analyze mixbalance` renders each track's current
   pre-fader output offline (existing bounce path) and runs. Progress shows
   per-metric meters (Band balance, Masking, Band dynamics, Crest) going
   green/amber/red against the tolerances.
4. Proposal, visible per track and on the mix bus, as **ordinary native
   inserts** appended after the existing chain:
   - per track (only where it improves the cost): `eq` with at most 3
     bands of complementary cuts (anti-masking) and a high-pass; at most
     one `multiband` on tracks whose band dynamics are out of tolerance;
   - on the mix bus: one `eq` (broad tilt/shelves, at most 4 bands) then
     one `multiband` (4 bands, gentle ratios <= 2.5:1, max 4 dB gain
     reduction per band).
   A diff list ("Bass: EQ -3.1 dB @ 220 Hz Q 1.4 - unmasks Guitar L") like
   the mix assistant's.
5. A/B: whole proposal on/off, loudness matched (integrated LUFS of the
   mix bus equalised before compare) so louder never wins.
6. "Apply" writes insert/parameter operations through the mix planner as
   **one undo step**; every knob is editable. "Apply only bus" / "only
   tracks" options. Cancel touches nothing.

Boundary with `ai.master` (agreed default): Mix Balance acts on **tracks
and the mix bus up to, not including, the master insert slots and never
targets a LUFS or ceiling**; it never inserts a limiter. `ai.master` acts
on the final master chain for LUFS/true peak. Mix Balance's bus output
stays at the input's integrated loudness +-0.5 LU (output trim). If both
run, order is Mix Balance then Master; the master plan re-analyses after.

Out of scope: gain/pan/send moves (mix assistant's job), reverb/delay,
automation, stereo width, any LUFS target, cloud calls, artist/brand names,
real-time continuous re-balancing.

Acceptance: §7 synthetic suite passes; Apply is one undo step and undo
restores the session bit-exactly (session diff empty).

## Metric and target (decision in ADR-0315)

All on region, 48 kHz, after loudness normalisation of the bus to -23 LUFS:
| Metric | Measure | Tolerance (green) |
|---|---|---|
| Band balance (bus) | long-term spectrum in 8 bands (20-60, 60-150, 150-400, 400-1k, 1-2.5k, 2.5-6k, 6-12k, 12-20k), tilt-free deviation from target | each band <= 2 dB; mean abs <= 1 dB |
| Masking (pairs) | per critical band, per pair of tracks, fraction of time frames where maskee is within 6 dB below masker energy and both active (ERB bands, symmetric, after Ronan/Reiss style) | worst contested band improves >= 3 dB or already below threshold |
| Band dynamics (bus and tracks) | per band, P95-P10 short-term level range (400 ms) vs target range | <= 3 dB |
| Crest (bus) | peak/RMS per band and broadband | broadband within 2 dB of target; never reduced > 4 dB |
| Do no harm | per-track EQ total cut <= 6 dB at any freq, boosts <= 3 dB, bus EQ <= 3 dB any band | hard limits, not a cost |
Out of metric: stereo image, reverb, absolute level, sub-20 Hz, > 20 kHz,
musical judgement (which instrument should lead): the leader is the track
the operator stars (default: the loudest vocal-classified track, else none;
the leader is never cut for masking, only others yield).

Targets: genre curves are 8-band means and band-dynamics ranges stored in
`plugins/analyze/data/mix_targets.json` with a provenance manifest; built
only from our own measurements of CC0/CC-BY multitracks and our own
recordings. NC datasets (MUSDB18, MedleyDB) may be measured for the owner's
personal use (2026-11-20, `ai.neural_models` §1.2), but a table derived from
them is a per-machine asset labelled NC, never the committed file. Until measured, the
initial table is "Flat + pink-tilt family" (-3 dB/oct-ish slopes, labelled
"provisional") so nothing ships pretending to be data it is not.
Reference mode: target = reference's 8-band spectrum and band dynamics
(ADR-0072 loader), tolerances same.

## What is AI and what is not (ADR-0315 §AI)

Honest label in the window: "analysis + optimisation". Concretely:
- Classical DSP: spectra, ERB masking, band dynamics, loudness (all ours).
- Optimisation: CMA-ES over visible params (ADR-0309 core), cost = weighted
  residuals / tolerances + do-no-harm penalties. This is the core.
- Learned parts (optional, never required): track role classification
  (vocal/bass/kick/snare/guitar/keys/other) to pick masking priorities;
  default implementation is rules on spectral centroid/onset rate from
  `timbre/`; a small model may replace it only with ADR-0066 manifest
  (sha256, licence, provenance), local, missing model -> rules with the
  message "role model not installed, using rules" (explicit, not silent).
No network, no download, no model in MVP.

## 2. Design  (visual-designer)

`docs/design/mix-balance.md`: window (scope list with role chips and leader
star, target selector, four metric meters with tolerance bands, masking
matrix heat-map track x band before/after, proposal diff list, per-track
mini faceplates reusing the multiband faceplate of #1066 and the eq one,
A/B, Apply variants). No brand words, no committed screenshots.
Acceptance: every state specified: empty, analysing, converged, partial,
nothing to do ("mix already within tolerance"), reference invalid,
cancelled, error.

## 3. Contracts and integrations  (architect + plugin-engineer)

PR-A (contract, small, first): ADR-0315 + headers in
`plugins/analyze/include/sonora/analyze/`:
- `mix_balance_features.h`: `BandBalance[8]`, `MaskingMatrix` (tracks x
  ERB bands, sparse), `BandDynamics[8]`, `Crest`, validity; strict JSON.
- `mix_balance_target.h`: `MixTarget` (genre id or reference), tolerances
  table of §Metric, loader for `mix_targets.json` + manifest check.
- `mix_balance_proposal.h`: `MixBalanceProposal` = per track id and for
  `bus`: ordered `{plugin_id in eq|multiband, params[]}`, per-metric
  residual and verdict, diff lines. Reuses ADR-0309 `ChainRenderer`
  interface (generalised to N inputs summed) and `ToneSearcher`.
- Fakes `mix_balance_fakes.h`; stub `cmd_mixbalance_stub.cpp`; CLI
  `sonora-analyze mixbalance --tracks manifest.json [--target GENRE|auto]
  [--reference ref.wav] [--region S:E] [--out p.json]`, exit codes as
  ADR-0072 §8 / ADR-0046.
- Contract test `analyze_mixbalance_contract`.
Reserved: **ADR-0315** (metric, targets, search, proposal, AI scope,
master boundary); **ADR-0316** held for a role-classifier model follow-up.
**No protocol change** (stays 104; 105 autosave, 106 assistant): the UI
spawns the analyzer like `ui/beat`; Apply goes through existing
insert/parameter operations. No session-format change.
Depends on ADR-0309 PR-A: if not merged when PR-A here starts, PR-A waits
for it (no stacked PR); `ChainRenderer` N-input generalisation is an
amendment asked of ADR-0309's owner in this PR's ADR, not a side edit.
Acceptance: contract test green in the micro build; `tools/pre-pr.sh` ADR check.

## 4. DAW core  (rt-engineer)

Small, non-RT: `engine/control/src/mix_planner_balance.cpp` turns a
`MixBalanceProposal` into insert/param operations (reusing
`mix_planner_inserts`) as one undo group, plus the offline per-track
pre-fader render manifest via the existing bounce path. Nothing reachable
from `Session::process()`.
Acceptance: unit test: proposal -> ops -> apply -> undo -> session equal.

## 5. Plugins, DSP, host  (dsp-engineer)

- S2 features: `plugins/analyze/src/mix_balance/` features (8-band spectrum
  reusing `mix_analysis` Welch, ERB masking, band dynamics, crest). Offline.
- S3 search: CMA-ES (ADR-0309 core) per stage: (1) bus EQ toward target,
  (2) pairwise anti-masking cuts on non-leader tracks, greedy over the
  worst contested bands, 3 bands max per track, (3) multiband on bus then
  tracks for band dynamics. Renders through the real `eq`/`multiband`
  processors offline (same code as RT). Caches per-track renders.
  Deterministic seed; budget 180 s for 40 tracks x 4 min (QUICK: 20 s).
- S4 targets: `mix_targets.json` provisional table + manifest + loader.
- RT: none. Applied plugins keep their CPU classes; proposal limits keep
  the added CPU to at most one multiband per track and one on the bus.

## 6. UI  (ui-engineer)

S6 `ui/mix_balance/` (new module like `ui/beat`): window per §2, track
manifest from the session, spawn analyzer, parse proposal, A/B on a preview
(bypass group of the proposed inserts, loudness matched), Apply via the
planner op API. View model unit-tested.

## 7. Tests  (tester)

No hardware; label `analyze`; names `dsp_`/`native_` where reachable from
`sonora_portable`. Synthetic mixes (seeded, free): pink-noise-shaped and
harmonic synthetic "instruments" (bass, kick, pad, lead) summed.
- Known imbalance per characteristic, one test each:
  (i) bus +6 dB at 150-400 Hz -> band balance back within 2 dB;
  (ii) bass and pad overlapping at 200 Hz -> masking in that band improves
  >= 3 dB, leader untouched;
  (iii) one band with 12 dB extra dynamic range -> band dynamics within 3 dB
  via multiband, other bands unchanged within 1 dB;
  (iv) reference mode: target = a synthetic reference spectrum -> balance
  within tolerance.
- Do no harm: an already balanced mix -> "nothing to do", empty proposal.
- Honest failure: imbalance needing a +10 dB boost (beyond limits) -> amber
  verdict with residual, never exceeds limits, exit 0.
- Loudness: bus integrated loudness after proposal within +-0.5 LU.
- Golden features JSON for 4 fixed signals; planner undo test (§4).
- Budget test, `timing` label, RUN_SERIAL. Suite < 60 s with SONORA_DSP_QUICK=1.

## 8. QA  (tester)

CLI scenarios on synthetic sessions; UI states via view-model tests.
Owner's ear -> `planning/FINAL-ACCEPTANCE.md`: on 3 of the owner's own
sessions, loudness-matched A/B blind; pass = owner prefers proposal or
cannot tell in >= 2/3 and no "worse" on any; residual verdicts recorded;
tolerances tuned from it.

## 9. Quality checks

ASan on analyze tests (nightly); RT audit confirms no RT code added; search
time and peak memory in the PR; files < 500 lines; review focus: limits
enforced, no network, strict parsers, no brand/artist names in curves.
Docs: `docs/user/mix-balance.md`.

## 10. Code standards

`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`, `design-faceplates.md`, ADR-0066, ADR-0008 §1.

## 11. Dependencies and order

Grouped by context, 3 PRs (CI budget):
1. **PR-A contract** (S1) after ADR-0309 PR-A lands.
2. **PR-B analyze + planner = MVP** (S2+S3+S4+S5+S7): CLI end to end, bus
   EQ + multiband and anti-masking cuts, planner applies with one undo
   (planner callable from the CLI test harness). Owner hears it via
   `sonora-analyze mixbalance` + apply command the same day.
3. **PR-C UI** (D + S6 + docs), from PR-A with fakes in parallel, lands
   after PR-B.
Follow-up items: `ai.mix_balance_roles_model` (ADR-0316); measured genre
curves once the researcher confirms sources.

| Slice | Agent | Diff | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| S1 contract | plugin-engineer | M | high | opus | feat/mixbalance-contract | main (after 0309 PR-A) | analyze/include, stub, test, ADR-0315 |
| S2 features | dsp-engineer | L | med | sonnet | feat/mixbalance-b/features | PR-A | analyze/src/mix_balance/features* |
| S3 search | dsp-engineer | L | med | sonnet | feat/mixbalance-b/search | PR-A | analyze/src/mix_balance/search*, cmd_mixbalance.cpp |
| S4 targets | dsp-engineer | S | med | sonnet | feat/mixbalance-b/targets | PR-A | analyze/data/mix_targets.json, loader |
| S5 planner | rt-engineer | M | med | sonnet | feat/mixbalance-b/planner | PR-A | engine/control/src/mix_planner_balance* |
| S7 tests | tester | M | med | sonnet | feat/mixbalance-b/tests | PR-A | analyze/tests/test_mixbalance_* |
| D design | visual-designer | S | low | haiku | feat/mixbalance-ui/design | main | docs/design/mix-balance.md |
| S6 UI | ui-engineer | L | med | sonnet | feat/mixbalance-ui/window | PR-A | ui/mix_balance/** |

S5 is med: it emits ordinary operations through an existing API, outside
the RT path; a mistake breaks this feature's Apply, not the engine.
Integrator: dsp-engineer (PR-B), ui-engineer (PR-C).
PR titles: "analyze: mixbalance - balance the mix with visible eq/multiband
(ADR-0315)"; "ui: Mix Balance window (ai.mix_balance)".

## 12. Risks and open questions

| Question | Recommended default |
|---|---|
| ADR-0309 PR-A not merged | PR-A waits; slices start after it |
| Boundary with ai.master | tracks + mix bus only, no LUFS/limiter, loudness preserved +-0.5 LU |
| Which track leads | operator star; default loudest vocal-classified track, else none |
| Genre curves without data | provisional Flat/tilt family labelled provisional; measured curves follow-up |
| NC datasets (MUSDB18, MedleyDB) | allowed for personal use (2026-11-20): derived curves are NC-labelled, per-machine, not committed; the committed table stays CC0/CC-BY/own; the proposal shows the NC label when such a table was used. Review trigger in `ai.neural_models` §12 |
| Insert after existing chain or replace | append only; never removes or edits the operator's plugins |
| CPU growth | max one multiband per track + one on bus; proposal reports added CPU class |
| Too many changes | cost penalises inserts; tracks within tolerance get nothing |
| Metric vs ear | tolerances start values, tuned from FINAL-ACCEPTANCE |
| Search time | budget 180 s, report "stopped at budget" |
| Model for roles | rules default; model only with manifest, never downloaded |

## 13. Done =
- [ ] contract PR merged
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done; owner A/B line in FINAL-ACCEPTANCE
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines

## Amendment (PR-B findings, 2026-11-21)

Source: PR #1113 (analysis and planner, ADR-0315). Three findings, each
decided with a default; nobody waits for the owner. Where this section
disagrees with section 7 or "Metric and target", this section wins.

### 1. Multiband: keep the 4 dB cap, shrink what is promised

Finding: test (iii) asks a 12 dB extra swing brought within 3 dB, but the
metric table's "never reduced > 4 dB" caps gain reduction per multiband, and
range reduction cannot exceed peak reduction (~4 dB). One bus multiband can
fix about 7 dB of excess (4 dB reduced, 3 dB tolerated), not 12.

Decision: keep the 4 dB cap. Raising it touches crest and transients of the
whole bus, and "do no harm" is the limit that protects a mix the owner already
likes; a 6 dB cap would fix 9 dB and still not 12, so the contradiction would
only move. A per-band multiband stage costs more CPU and more inserts on a
proposal whose cost already penalises inserts; it is deferred (follow-up C),
not rejected. The plan already allows one multiband per track, the right place
for a track-level swing.

Test (iii) becomes two cases, both reachable under the stated limits:
- 6 dB extra swing in one band: that band's dynamics within 3 dB (needs about
  3 dB of reduction, under the cap); other bands unchanged within 1 dB.
- 12 dB extra swing: amber verdict with the residual stated (about 8 dB at
  best), gain reduction never above 4 dB, dynamics improved by at least 3 dB,
  other bands unchanged within 1 dB. This is the honest-failure rule of
  section 7 applied to dynamics, not a loosened check.

### 2. Bus EQ bar: the 2 dB bar is revised for large imbalances

Finding: a bus 6 dB heavy at 200-400 Hz went from 5.17 to 2.64 dB against a
2 dB bar. The metric table also sets "bus EQ <= 3 dB any band" as a hard limit.
A 5 dB excess minus a 3 dB cut leaves 2 dB, and a 6 dB excess leaves 3 dB, by
the limits alone (the deviation is tilt-free, which is why 2.64 was possible).
The limit wins: it is the do-no-harm rule, and more EQ points do not buy more
range, only a smoother fit.

Decision: the bar is a function of the tilt-free worst-band imbalance D:
residual <= max(2 dB, D - 3 dB). The suite's 6 dB case (D = 5.17) therefore
asserts residual <= 3 dB and at most half of D (what the test asserts today,
now the plan's wording) and prints the 2 dB figure as a target. Follow-up B
tries to reach 2 dB (wider-Q bell, refit) before the target is dropped. A hard
2 dB assertion uses a +4 dB imbalance at 200-400 Hz (4 - 3 = 1 dB plus fit
error).

### 3. Why no multiband is proposed (unexplained, not decided)

Neither the surrogate nor the 6-point real probe lowered the residuals. This
is an open measurement: candidates are the surrogate ignoring the output trim,
the band split interacting with the 400 ms window, or the cost weighting
inserts above the gain. Do not guess: follow-up A traces it with
`SONORA_MIXBALANCE_TRACE=1` and the researcher gets the numbers.

### Final acceptance criterion (what the owner hears and measures)

On a synthetic or owner mix, Apply is one undo step and:
1. Band balance: every band within 2 dB of target, or the verdict is amber and
   names the band, the residual and the limit that stopped it (EQ 3 dB). Never
   red for a limit-bound residual that at least halved.
2. Band dynamics: a band with up to 6 dB excess range ends within 3 dB; more is
   amber with the residual, never a silent miss.
3. Hard limits never exceeded: gain reduction <= 4 dB, bus EQ <= 3 dB,
   per-track cut <= 6 dB, boost <= 3 dB; loudness within +-0.5 LU.
4. A/B by ear (FINAL-ACCEPTANCE line): proposal on vs off at matched loudness
   is preferred or neutral on at least 3 of the owner's mixes; no audible
   pumping from the multiband.
5. A multiband is proposed only when it measures as an improvement (current
   behaviour, kept): an absent multiband is honest, a wrong one is not.

### Follow-ups

| Id | What | Grade | Tier |
|---|---|---|---|
| `ai.mix_balance_multiband` (A) | Find why no bus multiband beats the residuals on a stepped-level band (`SONORA_MIXBALANCE_TRACE=1`, researcher measures first); restore the "range within 3 dB" assertion for the 6 dB swing | M, med | pleno |
| `ai.mix_balance_bus_eq_fit` (B) | Wider-Q bells and a refit to reach the 2 dB target when D <= 5.5 dB; if it fails the revised bar stays | S, med | pleno |
| `ai.mix_balance_track_multiband` (C) | Per-track multiband stage (one per track, CPU class reported) for swings beyond the bus stage; only after A shows the bus stage works | L, med | pleno |
| `ai.mix_balance_test_amend` (D) | Rewrite tests (i) and (iii) to the cases and bars above; may ride with A | S, low | junior |

Unverified: that range reduction is capped by peak reduction in the real
multiband (stated by PR-B, not re-measured here); that +4 dB reaches 2 dB
(arithmetic from the limits, not a run).
