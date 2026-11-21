# Plan: ai.master - Master Assistant: reach a loudness target with spectral balance, as a visible native master chain

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-11-20
Research: `brain/research/2026-11-20-ai-mastering.md`.
Binds: ADR-0011 §3 (mastering assistant) §3.5 §4, ADR-0038, ADR-0045,
ADR-0046, ADR-0066, ADR-0072, ADR-0309 (Tone Match search pattern),
ADR-0061. Last of the AI plugin family (guitar #1067, drums #1068, vocal
#1069, `ai.mix_balance`).

Amended 2026-11-21 by `ai.agent_protocol` (ADR-0337, ADR-0338): exposed as ssp `plan.propose(master)` / `analyze.run(master)` (ai.agent_protocol T4); the window flow is unchanged.

## 0. On main today

- `sonora-analyze mastering` (ADR-0046): `MixAnalysis` (integrated and max
  short-term LUFS, LRA, true peak, crest, PLR, correlation, side/mid,
  10 octave bands) + rules -> `MasteringPlanner` (ADR-0038 `PlanSource`)
  that inserts the mastering console. One-shot rules, no search, no
  verification that the result lands on target.
- Mastering console: EQ (4 bands), compressor, saturator eco, M/S width,
  gain, true-peak limiter, BS.1770 meter, optional auto-level.
- Natives usable on the Master: `eq`, `multiband`, `imager` (3 width bands),
  `limiter`, `mixbus`, `utility`. Master insert chain exists (`StripKind::Master`).
- Bounce: `normalise=<LUFS>` one gain capped at -1 dBFS sample peak;
  Bounce window default Normalise on, -12 LUFS (owner).
- Tone Match (ADR-0309, plan #1067): offline CMA-ES over native params,
  real processors rendered offline, report + window. Reused here.

## 1. Goal and user experience  (architect)

Boundary: `ai.master` acts **only on the Master chain and on loudness**.
`ai.mix_balance` acts on tracks, buses and their levels. If the master
analysis finds a problem a master chain cannot fix without harm (one band
>6 dB off target, side >0 dB, correlation <0), it says "fix in the mix" and
offers to open Mix Balance; it never touches a track.

Flow (Master Assistant window, Master strip insert menu or Window menu):
1. **Analyse**: source = the session's master, rendered offline through the
   existing bounce path to a temp file (inserts on the Master excluded only
   when they are a previous Master Assistant chain, so re-runs start from the
   mix). Scope: whole song (default) or a marked region; the search itself
   always uses an excerpt (default: the loudest 30 s by short-term LUFS plus
   the quietest 10 s above -40 LUFS, so the limiter is tuned on the chorus and
   the quiet parts are checked for pumping); whole-song verification at the end.
2. **Diagnosis** (before any proposal): LUFS integrated vs target, true peak,
   max short-term, LRA, crest/PLR, per-band deviation vs target curve
   (1/3 octave bars, green/amber/red), correlation and mono-sum loss per
   band, low-end side energy. Plain words: "2.8 dB too much at 250 Hz".
3. **Target**: destination menu (below) + curve source: Sonora curve
   (default) or the owner's reference file (ADR-0072 reference matching,
   loudness-normalised, spectrum only; its loudness is not copied unless
   the owner picks "Match reference loudness").
4. **Propose**: `sonora-analyze master` searches the chain and returns it:
   `eq` (corrective: up to 4 narrow cuts on excesses, high-pass if
   sub < 25 Hz excess) -> `multiband` (3-4 bands, gentle, only when a band's
   short-term variance is the problem) -> `imager` (WidthLow toward mono
   below ~120 Hz when low-end side is high; mid/high width only within
   +-15 %) -> **mastering console** (tonal broad shelves/bells that add what
   is missing, glue compression, saturator eco 0-30 %, gain, true-peak
   limiter with ceiling). Every insert a normal plugin, every knob visible.
5. **Cost panel** (always shown): gain reduction peak and average, crest
   before/after, LRA before/after, and "louder than the destination by
   X dB: the service turns it down X dB; you paid Y dB of crest for nothing"
   when target > destination normalisation level.
6. **A/B, loudness matched (mandatory)**: A = mix, B = mix through the
   proposed chain; the louder side is turned down by the offline-measured
   integrated difference (static gain, both renders known), so the ear
   compares tone and dynamics, not level. A "Matched" badge is always lit;
   unmatched listening is not offered in this window.
7. **Apply**: one ADR-0038 plan = one undo step (replace any previous
   Master Assistant chain); undo restores the Master chain bit-exactly.
   Cancel leaves nothing.

Loudness ownership rule (no two normalisations in cascade):
- One stage owns loudness. When the Master's last insert is the mastering
  console placed by this assistant (the plan records it in the console's
  existing parameters: limiter ceiling set, auto-level off), the Bounce
  window opens with **Normalise off and disabled**, with the line
  "Loudness set by the master chain (target -12 LUFS, -2 dBTP)". The owner
  can still enable it via "Override", which shows the gain it would add.
- Bounce normalise never adds gain on top of a limited master by default;
  if overridden and the gain is positive it warns that peaks will exceed
  the chain's ceiling (the bounce stage caps at -1 dBFS sample peak only).
- Without an assistant chain the bounce behaves as today.
- Auto-level of the console stays off in assistant chains (it would be a
  second, time-varying normaliser).

Target (decision for ADR-0318):
| Destination | Integrated | True-peak ceiling |
|---|---|---|
| **Sonora default = bounce default -12 LUFS** | -12 | -2 dBTP (louder than -14: Spotify guidance) |
| Streaming (track-normalising services) | -14 | -1 dBTP |
| Album / Apple-class / AES-class | -16 | -1 dBTP |
| Broadcast EBU R128 | -23 | -1 dBTP |
| Custom | -30..-6 | -0.1..-3 dBTP |
Default -12, not -14: the owner chose -12 for bounces, and one session
loudness target must serve both (two defaults would make the assistant and
the bounce disagree on the first run). The cost panel tells the truth that
-12 is turned down 2 dB on -14 services. Configurable per session (stored in
the plan's notes and the session's existing bounce target; no format change).

Metric and tolerances (whole song, after the chain):
| Measure | Green |
|---|---|
| Integrated LUFS | target +-0.5 LU |
| True peak (4x oversampled, BS.1770) | <= ceiling |
| Spectral deviation, 1/3 oct 40 Hz-16 kHz, shape anchored 500 Hz-2 kHz | 125 Hz-8 kHz each band <= 1.5 dB; outside <= 3 dB; RMS <= 1.0 dB |
| Crest loss (sample peak/RMS before - after) | <= 6 dB at -12; <= 4 dB at -14; amber above, never hidden |
| Short-term LUFS pumping on the quiet excerpt | GR on quiet 10 s <= 1 dB |
| Stereo correlation | >= 0.2 and not lower than input - 0.1 |
| Mono sum loss | <= 3 dB per band 60 Hz-8 kHz |
Out of the metric: genre judgement, arrangement, per-instrument balance
(that is `ai.mix_balance`), lossy-codec overs (noted, see research), any
artist or product reference.

Honest failure: if after the budget a measure is red, the report says
which and why ("target needs 9 dB of limiting; crest cost over limit; lower
the target or fix in the mix") and proposes the best chain that respects
the crest limit, not one that hits LUFS at any cost. Loudness never wins
silently over the crest limit; the owner may raise the limit explicitly.

Out of scope: network calls; real-time continuous re-mastering; stem
mastering; dither choice (stays in bounce); codec preview.

Acceptance: §7 synthetic suite green; Apply = one undo step, undo bit-exact;
bounce of an assistant master lands within +-0.5 LU and <= ceiling.

## Method (decision recorded in ADR-0318)

| Method | Verdict |
|---|---|
| (a) rules only (ADR-0046 today) | kept as **seed**: fast, explained, but never checks it landed |
| (b) **search over native chain params** (CMA-ES, ADR-0309 engine), real processors rendered offline, objective = weighted tolerances above with crest as a hard constraint | **chosen**: the outcome is measured, not hoped |
| (c) neural predictor of params from features | follow-up `ai.master_predictor` (ADR-0319 reserved), warm start only, trained on renders of our own chain; needs (b) first |
| (d) end-to-end neural mastering (audio in, audio out) | rejected: output is not a visible editable chain, breaks "nothing hidden", models with clear licence for commercial music are not available to us (ADR-0066) |
"AI" here = measured optimisation + rules; honest in the UI help. No
network; any later model ships with manifest (sha256, licence, provenance)
per ADR-0066.

Search space (~20 params, bounded): eq 4 x (freq, gain <= 0, Q);
multiband thresholds/ratios per band (ratio <= 3); imager WidthLow,
low crossover; console shelf/bell gains (+-4 dB), comp threshold
(ratio fixed 2:1), saturator amount, gain, limiter ceiling (= destination,
fixed) and release. Budget: pop 12, <= 300 renders of the excerpt, QUICK 40;
deterministic seed. Then one whole-song render verifies; if verification
misses LUFS by > 0.5 LU, a final gain correction (bounded +-1 dB before the
limiter) and re-verify once.

## 2. Design  (visual-designer)

`docs/design/master-assistant.md`: diagnosis panel (LUFS/TP big readouts,
1/3-oct deviation bars with tolerance band, stereo/mono row), destination
menu, curve source, cost panel, chain row of mini faceplates, A/B with
Matched badge, Apply/Cancel. Original drawing, no brand words.
Acceptance: spec covers empty, analysing (progress, cancel), diagnosed,
proposed green, proposed partial (amber/red with reason), "fix in the mix",
cancelled, error, bounce-window loudness-owned line.

## 3. Contracts and integrations  (architect + plugin-engineer)

PR-A (contract, small, first): **ADR-0318** + headers in
`plugins/analyze/include/sonora/analyze/`:
- `master_target.h`: `LoudnessTarget {lufs, ceiling_dbtp}`, destination
  table, `SpectralTarget` (1/3-oct dB, source curve|reference),
  `MasterTolerances` (table §1), strict JSON.
- `master_report.h`: `MasterDiagnosis` (extends `MixAnalysis` with 1/3-oct
  bands, mono-sum loss per band, quiet-excerpt GR), `MasterProposal`
  (ordered `{plugin_uri, params}` restricted to eq|multiband|imager|mastering),
  `verdict` per measure, `cost` (GR, crest/LRA before-after, turn-down at
  destination), `matched_ab_gain_db`.
- `master_search.h`: reuses ADR-0309 `ChainRenderer`/searcher interfaces
  (generalised plugin set, no copy); `master_fakes.h`.
- `MasterAssistantPlanner : model::PlanSource` declaration (strip =
  `StripKind::Master`); subcommand slot `master` + stub; CLI
  `sonora-analyze master <mix.wav> [--target-lufs N] [--ceiling N]
  [--curve sonora|<ref.wav>] [--region S:E] [--quick] [--out r.json]`;
  exit codes as ADR-0046.
- Contract test `analyze_master_contract`.
Reserved: **ADR-0318** (target, metric, method, loudness ownership);
**ADR-0319** for the predictor follow-up only. **No protocol change**
(stays 104; 105 autosave, 106 assistant): the UI spawns the analyzer like
`ui/beat`, Apply uses existing insert/parameter ops, A/B uses ADR-0038
preview + insert bypass with a static compensating gain. No session-format
change. Depends on PR-A of Tone Match (ADR-0309 interfaces) being merged;
if not yet, PR-A here waits for it (no stacking).
Acceptance: contract test passes in the micro build; pre-pr ADR check clean.

## 4. DAW core  (rt-engineer)

N/A for new engine work: the chain is existing native processors on the
existing Master chain; render is the existing bounce path; A/B is insert
bypass plus a gain on an existing utility insert during preview. If A/B
via ADR-0038 preview cannot hold a static gain without an undo entry, the
ui-engineer reports to the architect (default: preview ops are outside the
undo stack, as ADR-0038 already previews snapshots).

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)

No new processor. Offline only, in `plugins/analyze` (never on an audio
thread): 1/3-oct analysis + mono-sum loss (S2), offline renderer of
eq/multiband/imager/console via their C++ processors (S3, reuse ADR-0309
renderer), search + verify + cost (S4), planner + CLI (S5). CPU class of
the chain on the Master is the sum of existing classes; the report lists it
and the planner refuses a chain over the Master budget (eco modes first).

## 6. UI  (ui-engineer)

`ui/master_assistant/**`: window of §1/§2, spawns `sonora-analyze master`
through `platform::ChildProcess`, reads JSON, A/B, Apply via plan. Bounce
window: loudness-owned line, Normalise off/disabled + Override (QML in
`ui/qt/qml/BounceWindow.qml` and its model). Bound to PR-A report JSON.

## 7. Tests  (tester)

Label `analyze` (and `ui` for window logic). `tools/local-ci.sh --dry-run`
to be pasted by the integrator in each PR.
- Synthetic mixes generated in-test (pink noise + tones + transients,
  48 kHz, 30-60 s): (1) +4 dB at 250 Hz, -18 LUFS; (2) -5 dB above 6 kHz,
  -20 LUFS; (3) wide sub (side at 60 Hz); (4) already -9 LUFS crushed;
  (5) quiet intro + loud chorus; (6) target -23 broadcast.
  Each: after Apply, LUFS +-0.5, TP <= ceiling, band tolerance; (4) must
  report crest red / "fix in the mix" honestly, not hit target by
  over-limiting; (3) WidthLow moves toward mono, correlation improves.
- Determinism: same input + seed = same proposal.
- Plan: one undo step; undo restores Master chain bit-exact.
- Bounce rule: assistant chain present -> normalise off; override warns.
- `SONORA_DSP_QUICK=1` suite < 60 s Release.
Owner listening: ABX lines in `planning/FINAL-ACCEPTANCE.md` (3 own mixes,
default target, matched A/B).

## 8. QA  (tester)

Run on the owner-like session: analyse whole song, diagnose, propose,
A/B, apply, undo, re-apply, bounce with default settings, measure bounce
with `sonora-analyze mastering` (LUFS/TP). Cancel mid-analysis leaves no
temp file and no chain. Region scope. Reference curve with a WAV.

## 9. Quality checks

No RT code added; rt-safety-auditor reviews only that nothing in
`plugins/analyze` is linked into an engine target. ASan on analyze tests
(nightly). Files < 500 lines (split search, verify, cost, planner). Code
review focus: crest constraint cannot be bypassed by weights; loudness
ownership rule; no network include. Docs: ADR-0318, `docs/` user page.

## 10. Code standards

`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`, `design-faceplates.md`; context
`.claude/context/plugins.md` / `ui.md`.

## 11. Dependencies and order

3 PRs grouped by context; lands after Tone Match PR-A (ADR-0309 interfaces).
1. **PR-A contract** (S1).
2. **PR-B analyze = MVP** (S2+S3+S4+S5+S7): `sonora-analyze master` end to
   end; the planner applies via the existing mix-assistant plan path, so
   the owner hears the chain on the Master the day it lands (CLI + apply
   from the existing assistant plan UI).
3. **PR-C UI** (D + S6 + S8): window + bounce rule. Starts from PR-A with
   fakes in parallel to PR-B; lands after PR-B.

| Slice | Agent | Diff | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| S1 contract | plugin-engineer | M | high | opus | feat/master-contract | main | analyze/include/master_*, stub, test, ADR-0318 |
| S2 diagnosis | dsp-engineer | M | med | sonnet | feat/master-b/diag | PR-A | analyze/src/master_diagnosis* |
| S3 renderer | plugin-engineer | M | med | sonnet | feat/master-b/render | PR-A | analyze/src/chain_renderer* (generalise) |
| S4 search+verify+cost | dsp-engineer | L | med | sonnet | feat/master-b/search | PR-A | analyze/src/master_search*, master_cost* |
| S5 planner+CLI | plugin-engineer | M | med | sonnet | feat/master-b/plan | PR-A | analyze/src/master_plan*, cmd_master.cpp |
| S7 tests | tester | M | med | sonnet | feat/master-b/tests | PR-A | analyze/tests/test_master_* |
| D design | visual-designer | S | low | haiku | feat/master-ui/design | main | docs/design/master-assistant.md |
| S6 window | ui-engineer | L | med | sonnet | feat/master-ui/window | PR-A | ui/master_assistant/** |
| S8 bounce rule | ui-engineer | S | med | sonnet | feat/master-ui/bounce | PR-A | BounceWindow.qml + model |

Integrator: plugin-engineer (PR-B), ui-engineer (PR-C).
PR titles: "contracts: master assistant target, report, planner (ADR-0318)";
"analyze: master - loudness and spectral balance via native master chain search (ai.master)";
"ui: Master Assistant window and bounce loudness ownership (ai.master)".
Shared core touched: none in the engine; shared `chain_renderer` with Tone
Match (generalise, do not fork: coordinate with its owner if it is in flight).

## 12. Risks and open questions

| Question | Recommended default |
|---|---|
| Default target -12 or -14 | -12 (owner's bounce default, one session target); cost panel shows the -14 turn-down |
| Ceiling at -12 | -2 dBTP (louder than -14, Spotify guidance); -1 dBTP at -14 and below |
| Two normalisations | assistant chain owns loudness; bounce normalise off and disabled, explicit Override |
| Excerpt vs whole song | search on excerpt, verify on whole song, one bounded gain fix |
| Crest vs loudness conflict | crest limit is a hard constraint; report red, never over-limit silently |
| Search too slow | QUICK 40 renders; budget 300; "stopped at budget" in report (research item 1) |
| Target curve vs ear | ADR-0046 curve refined to 1/3 oct; tuned from FINAL-ACCEPTANCE results (data change) |
| Problem not fixable on master | "fix in the mix" + open Mix Balance; never edits tracks |
| Reference file names | echoed verbatim only, no identification |
| Previous chain on the Master | replaced by the new plan as one step; foreign inserts kept and analysed as part of the mix |
| Models later | ADR-0319 predictor, manifest + licence, never downloaded |

## 13. Done =
- [ ] contract PR merged
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done; owner ABX lines in FINAL-ACCEPTANCE
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
