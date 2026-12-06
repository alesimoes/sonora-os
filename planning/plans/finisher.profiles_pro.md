# Plan: finisher.profiles_pro - Finisher / Finisher Track profiles that behave like a professional recording

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect, 2026-12-06

Source: owner order (pt-BR) "implement ALL fixes of the Fable audit of Finisher
/ Finisher Track profiles; profiles don't behave like a professional
recording". Audit evidence: `plugins/native/finisher/*`,
`plugins/native/tonaltrim/src/bands.cpp:16-23`, `tonaltrim/src/config.cpp:22-23`,
`finisher/data/profiles_master.json`,
`plugins/analyze/src/finisher_tips/tips.cpp:43` + `data/finisher_tips.json`,
`finisher/src/processor.cpp:137`, `stages.cpp:67/174/183-194`,
`decider.cpp:89-95`, tests `test_profiles.cpp`, `test_spectral.cpp`,
`test_profile_validation.cpp`. Binding ADRs: ADR-0333 (Tonal Trim adaptive
EQ, 24 ERB bands, FFT 1024 Live / 2048 High), ADR-0345 (Tonal Trim editor
contracts), ADR-0318 / ADR-0172 (Master Assistant loudness chain), ADR-0011
(plugin CPU class, naming).

## 1. Goal and user experience  (architect)
The user inserts Sonora Finisher on the Master (or Finisher Track on a
track), picks a profile, and gets: (a) the same perceived level out as in
(level match on by default, within +-0.5 LU); (b) a peak that never exceeds
the ceiling as true peak (-1.0 dBTP default); (c) audibly different
profiles (each profile its own tonal curve, dynamics and width, measurably
apart); (d) honest meters: compressor GR and ceiling GR shown separately,
tips that can actually fire; (e) bass decisions made on real low-frequency
resolution, or, where not possible (Live), no fake points drawn.
Out of scope: new modern target curves from a reference corpus (finding 6,
waits on the owner); loudness normalisation to a streaming LUFS target
(finding 9, decided: stays in limiter / Master Assistant, ADR-0172/0318).
Acceptance: section 7 tests pass; before/after golden report per profile in
the PR body.

## 2. Design  (visual-designer)
Only the GR meter changes: two bars (COMP, CEIL) instead of one summed bar,
plus a "LEVEL MATCH" toggle (default on) and the readout of the
ceiling in dBTP. Faceplate keeps its existing mood; no brand names (Sonora
/ AS- naming). Live-mode spectrum draws no points below the lowest resolved
band (finding 4).
Deliverables: spec note in `docs/plugins/finisher.md` (section "Meters").
Acceptance: ui-engineer builds from it without questions; no screenshot committed.

## 3. Contracts and integrations  (architect + plugin-engineer)
Changes, all within the finisher plugin (no `contracts/` change, no engine wire):
- Parameter table (`finisher/src/param_tables.cpp`): add `level_match`
  (bool, default on), `ceiling_dbtp` (default -1.0, range -3..0); split
  meter outputs `gr_comp_db` and `gr_ceiling_db` (replacing the summed `gr_db`;
  old id kept as a read-only alias = max of the two, for saved sessions and
  the tips analyser for one release).
- Profile JSON schema (`profiles_master.json`, track profiles): remove the
  dead `side` field (finding 10, default: remove, not implement; the M/S width
  stage already carries width), add per-profile `comp_role` fields (see 5.4).
  The loader accepts and ignores `side` in old files (no session break).
- Saved-state version of the plugin bumped by 1 (plugin state, not the session
  format); old state loads with `level_match` = off so an old mix sounds the same.
Reserved numbers: ADR-0356 "Finisher profiles: level match, true-peak
ceiling, bass resolution, compressor role" (0354/0355 are held by open PRs,
checked 2026-12-06). No protocol or session-format number needed.
Contract PR (PR A): param table + schema change + ADR-0356 + fake (meters
report the split values from the current code paths unchanged) + a
`native_finisher` test that the ids, defaults and old-state load hold.
Acceptance: `ctest -L finisher -R native_finisher` green; old state test loads.

## 4. DAW core  (rt-engineer)
N/A - no engine, model or session change; everything is inside one native plugin.

## 5. Plugins, DSP, host  (dsp-engineer)
All processing stays RT-safe: buffers sized in prepare, no alloc/lock/throw in
process; oversampler and longer FFT/FIR allocated at prepare by quality mode.
5.1 Meter split (finding 1): `processor.cpp:137` reports comp GR and ceiling
GR separately. Retune `tips.cpp:43` / `finisher_tips.json` thresholds for
`peaky` and `track_uneven` against the reachable `max_gr_db` of the
compressor alone (default: threshold = 60 % of the profile's max_gr_db).
5.2 Level preservation (finding 3): default = gain compensation after the
chain, measured by a running BS.1770 short-term loudness of input and output
(K-weighted, 3 s window, gated), gain slewed <= 1 dB/s, clamp +-6 dB; plus the
decider's mean switched to energy-weighted (`decider.cpp:89-95`) so the EQ
curve itself carries less net tilt. Target: |out - in| <= 0.5 LU integrated
per profile on the test corpus.
5.3 True-peak ceiling and chain position (finding 5): the ceiling becomes the
LAST stage, after EQ and the compressor (docs said "after limiter"; the EQ's
up to +8 dB after it undid it: default = move it to the end, cap EQ boost
before it unchanged). True-peak detection by 4x polyphase oversampling
(BS.1770-4 Annex 2 filter), lookahead >= the oversampler's delay, latency
reported to the host. Default ceiling -1.0 dBTP.
5.4 Compressor role (finding 8): default role = "glue": program-level
detector with a 2nd-order 80 Hz HPF sidechain, auto makeup tied to level match
(so makeup is not doubled), freeze below -60 dBFS (was -90), ratio per profile
ranging 1.5-4 effective (see 5.5).
5.5 Profile differentiation (finding 7): re-spread parameters so the 3
collapsed families become distinct: effective dynamics ratio range
1.2-3.0 across profiles, width change >= 1.5 dB S/M where the profile asks
for width, distinct tilt and low-shelf. Done by retuning JSON values only,
measured by the test of 7.2.
5.6 Bass resolution (finding 4, L split in two):
 a) High mode: FFT 4096 / FIR 1024 at 48 kHz (11.7 Hz bins) and 4 extra
    bands below 150 Hz (centres ~35, 50, 70, 100 Hz) in `tonaltrim/src/bands.cpp`
    and `config.cpp:22-23`; Finisher Track gets a "Bass" option that selects
    the High analysis on a track. CPU class checked against ADR-0011; if over,
    eco = High stays opt-in (it is today).
 b) Live mode: declare the limit (lowest resolved band ~94 Hz at 1024/48 kHz):
    drop the dead points from the curve and the sub tips that cannot be
    measured in Live; ADR-0356 records the limit.
 This changes Tonal Trim's bands too (shared code): Tonal Trim goldens regenerate in the same PR.
5.7 Per-profile loudness / TP target (finding 9): default decision, recorded
in ADR-0356: Finisher does NOT target a LUFS; it preserves level (5.2) and
guards true peak (5.3). LUFS targets stay in the limiter / Master
Assistant (ADR-0172, ADR-0318). No code beyond the ceiling.
5.8 Modern targets (finding 6): WAITS ON THE OWNER (needs licensed reference
masters or a corpus). Split out as item `finisher.modern_targets`; this plan
only leaves the target tables loadable from JSON (already the case).
Acceptance: per-slice tests of section 7; goldens regenerated with a
before/after report (per profile: LUFS in/out, dBTP max, band curve delta,
GR comp/ceiling) in the PR body; `SONORA_DSP_QUICK=1` suite < 60 s Release.

## 6. UI  (ui-engineer)
Bound to section 3 params: two GR bars, LEVEL MATCH toggle, ceiling in dBTP,
Live spectrum hides bands below the resolved limit, Finisher Track "Bass"
analysis option. Paths: finisher editor sources under `plugins/native/finisher`
(editor part) / the UI faceplate module that hosts it.
Acceptance: editor test asserts both meters bind to separate ids; toggle round-trips.

## 7. Tests  (tester)
Label `finisher` (and `tonaltrim` for 5.6), targets named `native_*`/`dsp_*`
reachable from `sonora_portable`.
7.1 Meter split: a signal that triggers only the ceiling shows 0 comp GR, and vice versa; tips `peaky`/`track_uneven` fire on a crafted signal (finding 1).
7.2 Profile distinction (finding 2): pink noise + a drum/bass/vocal synthetic
mix (`fin_signals.h`) through every profile; applied curve per band in dB;
minimum pairwise RMS difference over the 24(+4) bands >= 0.75 dB, and
at least one of (curve, ratio, width) differs by its own floor (ratio 0.2,
width 0.5 dB). Default floor 0.75 dB chosen as ~1.5x the 0.5 dB JND for broad
spectral tilts; tune only upward.
7.3 Loudness (finding 3): BS.1770 integrated in vs out per profile, |delta| <= 0.5 LU with level match on.
7.4 True peak (finding 5): inter-sample-peak test signals (fs/4 sine at 45 deg phase, clipped square) -> output true peak <= ceiling + 0.1 dB measured with an independent 8x oversampled meter in the test.
7.5 Compressor role: freeze below -60 dBFS; HPF sidechain: 40 Hz burst moves GR < 1 dB.
7.6 Bass: High mode resolves two sines at 40 and 60 Hz into different bands; Live mode draws no point below the limit and emits no sub tip.
7.7 Schema: old JSON with `side` loads; new JSON has no `side`.
7.8 Goldens: `finisher/tests/golden` and Tonal Trim goldens regenerated by the tool in `finisher/tools`, report committed as the PR body text (not as file).
Acceptance: `tools/micro-build.sh` green on the diff; DSP suites timed with SONORA_DSP_QUICK=1.

## 8. QA  (tester)
Load each profile on a real mix: level-matched A/B sounds equal level; meters
show two bars; no true-peak overs on a loudness meter; Live vs High bass curve;
old session opens sounding the same (level match off).

## 9. Quality checks
RTSan on finisher and tonaltrim process paths (oversampler, loudness meter,
compensation gain); rt-safety-auditor on 5.2/5.3/5.6a; CPU class of High mode
with FFT 4096 (ADR-0011 §3.5; eco mode if over); files < 500 lines (new
stages go in new files: `true_peak.cpp`, `level_match.cpp`, `loudness.cpp`);
docs: `docs/plugins/finisher.md`, Tonal Trim page for bands.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`, `design-faceplates.md` (no brands; Sonora / AS- names).

## 11. Dependencies and order
PR A (contract) -> PR B (Finisher core sound) and PR C (bass resolution) in
parallel -> PR D (profiles retune + distinction test, after B since level
match changes the measurements). Finding 6 is a separate item waiting on the owner.

| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| A1 contract: params, schema (`side` removed), state version, ADR-0356, fake + test | plugin-engineer | S | med | sonnet | fin-pro/contract | origin/main | param_tables.cpp, profile.cpp, data/*.json, ADR-0356 |
| B1 meter split + tips thresholds (1) | dsp-engineer | S | low | haiku | fin-pro/meters | A | processor.cpp:137, analyze/finisher_tips/* |
| B2 level match: BS.1770 meter + compensation + energy-weighted decider (3) | dsp-engineer | M | med | sonnet | fin-pro/level | A | new level_match.cpp, loudness.cpp, decider.cpp |
| B3 true-peak ceiling 4x, moved last, latency (5) | dsp-engineer | M | med | sonnet | fin-pro/tp | A | ceiling.cpp, new true_peak.cpp, stages.cpp |
| B4 compressor role glue: HPF detector, freeze -60, makeup with level match (8) | dsp-engineer | M | med | sonnet | fin-pro/comp | A | stages.cpp:174-194 |
| B5 UI: two GR bars, level match toggle, dBTP readout | ui-engineer | S | low | haiku | fin-pro/ui | A | finisher editor |
| B6 tests 7.1, 7.3, 7.4, 7.5, 7.7 + goldens + report | tester | M | med | sonnet | fin-pro/tests | A | tests/* |
| C1 High bands below 150 Hz, FFT 4096/FIR 1024, Track Bass option (4a) | dsp-engineer | L | med | sonnet | fin-pro/bass-high | A | tonaltrim/bands.cpp, config.cpp, finisher config |
| C2 Live limit declared: drop dead points and sub tips; UI hides them (4b) | dsp-engineer + ui-engineer | S | low | haiku | fin-pro/bass-live | A | tips data, spectrum view |
| C3 tests 7.6 + Tonal Trim/Finisher goldens + report | tester | S | med | sonnet | fin-pro/bass-tests | A | tests |
| D1 retune profiles: distinct ratio/width/tilt (7) | dsp-engineer | S | low | haiku | fin-pro/profiles | B merged | data/profiles_*.json |
| D2 distinction test 7.2 + goldens + report (2) | tester | S | low | haiku | fin-pro/profiles-test | B merged | test_profiles.cpp |
| W1 modern target curves (6) - WAITS ON THE OWNER | - | - | - | - | - | - | split out as `finisher.modern_targets` |

PRs (one per complete feature, grouped by context):
- PR A: "finisher: profile params contract, level match / dBTP / split GR ids, ADR-0356" (A1).
- PR B: "finisher: level match, true-peak ceiling last in chain, glue compressor, split GR meters" (B1-B6); integrator: dsp-engineer of B2.
- PR C: "tonaltrim/finisher: bass resolution (High bands < 150 Hz, Live limit declared)" (C1-C3); integrator: dsp-engineer of C1.
- PR D: "finisher: distinct profiles and pairwise distinction test" (D1-D2).
ADR-0356 is written in PR A and amended (sections filled with the measured numbers) in B, C, D.

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Ceiling default | -1.0 dBTP, user range -3..0 |
| Level match default | on for new instances, off for old saved state; target ~0 LU, +-6 dB clamp |
| Compensation or energy-weighted mean? | both: energy-weighted decider and post-chain compensation |
| Ceiling position | last stage, after EQ and compressor |
| Pairwise minimum difference | 0.75 dB RMS over bands (measurement design in 7.2) |
| True-peak method | 4x polyphase, BS.1770-4 Annex 2 |
| Per-profile LUFS target in Finisher? | no; limiter / Master Assistant own it (ADR-0172/0318) |
| `side` field | remove; loader ignores it in old files |
| Compressor role | glue: HPF 80 Hz detector, freeze -60 dBFS, makeup via level match |
| Live bass | declare limit, no fake points; High gets the extra bands |
| Modern targets | waits on the owner (licensed references); current curves kept |
| ASSUMPTION: FFT 4096 High fits the plugin CPU class | researcher measures CPU per instance at 48/96 kHz, 64-sample buffer, before C1 merges; eco fallback = 2048 + the 4 bands |
| ASSUMPTION: 0.75 dB floor is audible | researcher: blind A/B of the two closest profiles after D1 |

## 13. Done =
- [ ] contract PR A merged
- [ ] every slice merged into its feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
- [ ] `finisher.modern_targets` recorded as waiting on the owner
