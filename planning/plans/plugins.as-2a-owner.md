# Plan: plugins.as-2a-owner - AS-2A, the owner's circuit as a native plugin

Status: approved   (approved only by architect sign-off, below)
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-12-02
ADR: ADR-0356 (`brain/decisions/ADR-0356-as-2a-owner-circuit.md`); research
`brain/research/as-2a-owner-circuit.md`. Read `.claude/context/plugins-dsp.md`
and `ui.md` first.

## 1. Goal and user experience  (architect)
The owner asked for a compressor that is exactly his AS-2A circuit (rev 2.2
drawing) with his hardware's faceplate. The user inserts "AS-2A" on a track
or bus and sees the faceplate: GAIN (left knob), PEAK REDUCTION (right
knob), VU meter in the centre with a warm backlight, LIMIT/COMPRESS toggle
and METER (GR/OUT) toggle at the left, HP SC toggle, pilot lamp and power
(bypass) switch at the right, round badge. Behaviour: tube colour from the
input transformer, V1, concertina and push-pull stage into the output
transformer; compression from the optical cell driven by a tube side chain,
program-dependent attack and release. The old reissue-manual plugin remains,
renamed on screen "AS-2R".
Out of scope: the rev 2.2 proposed changes (not in the base model), power
supply hum and heater noise, a measured model of the owner's real cell and
tubes (stand-ins documented), a migration of any saved session.
Acceptance: the plugin builds as LV2 and VST3 (stereo and mono), loads in
the host, the editor shows the faceplate, the section 7 tests pass.

## 2. Design  (visual-designer)
The visual-designer writes the faceplate spec separately (skill
`faceplate-design`, `docs/` spec path decided by it; names AS- series, no
maker name or logo). The ui-engineer starts the editor only when that spec
is merged or on the lead's say. Controls to draw: `peak_reduction` knob,
`gain` knob, `mode` toggle (LIMIT / COMPRESS), `meter` toggle (GR / OUT),
`hp_sidechain` toggle (HP SC), VU meter (telemetry), pilot lamp (on when not
bypassed), power switch (bypass), badge; `link`, `mix`, `external_sc`,
`quality` in an "extras" fold (not on the hardware).
Acceptance: spec reviewed by the owner or lead before the ui slice.

## 3. Contracts and integrations  (architect + owner engineer)
N/A - no contract change: a new processor id `org.sonora.as2a` with its own
`Descriptor` (state_version 1) and parameter table. No protocol, session or
state layout number is used. If a slice finds a contract change unavoidable
(a state migration hook, a new telemetry shape) it stops and reports; the
architect then splits a contracts-first PR.
Reserved numbers: ADR-0356 only.
Compatibility: `org.sonora.opto` is unchanged (id, params, state, presets,
golden files, ngspice cases); only its display name, catalog title and help
text become "AS-2R". Param ids of `as2a`, append-only from day one:
`bypass`, `peak_reduction`, `gain`, `mode`, `hp_sidechain`, `meter`, `link`,
`mix`, `external_sc`, `quality`. Same ids as `opto` for the same controls
(`peak_reduction`, `gain`, `mode`, `link`, `mix`, `external_sc`, `quality`).

## 4. DAW core  (rt-engineer)
N/A - the engine and model are untouched; the plugin is a native processor
hosted as the others.

## 5. Plugins, DSP, host  (dsp-engineer)
CPU class B (ADR-0011 3.5, p99.9 60 us, max 150 us per block); eco meets it.
RT rules: `process()` and everything it calls never allocate, lock, log or
throw; all buffers, the tube tables and the oversampler are sized in
`prepare()`; Newton iterations are bounded (at most 4) with a fixed fallback;
denormals flushed; a hot input stays finite. Latency: eco 0 (default);
standard/high report the oversampler's latency and delay the dry for `mix`.
Slices:
- **S1 audio path (dsp-engineer)**: new `common/dsp/include/sonora/dsp/as2a_input.h`
  and `as2a_stage.h` (+ `src/as2a_input.cpp`, `src/as2a_stage.cpp`,
  `src/as2a_tables.cpp`): T1, pads and Limit switch, V1, concertina V2,
  couplings, V3A/V3B Koren pair feeding `OutputStage` with the 3200:600
  turns; Koren tables for eco (built in `prepare()`); tube parameter sets in
  one header `as2a_tubes.h`. Reuses `triode.h`, `transformer.h`, `supply.h`,
  `oversampling.h`.
- **S2 side chain (dsp-engineer)**: `as2a_sidechain.h/.cpp`: pot and 470p,
  4.7k, the paralleled double triode with the 1k cathode, .022, HP switch,
  stopper, Koren pentode with the screen's sag, EL law into `OptoCell`
  (`opto.h`, reused unchanged). Both wirings of the pair behind one
  constant (research 5.2); default as the drawing reads.
- **S3 plugin (plugin-engineer)**: `plugins/native/as2a/` (CMakeLists,
  `include/sonora/native/as2a.h`, `src/as2a.cpp`, `quality.json`,
  `tests/`), parameter table, calibration (0 dBFS = +12 dBu, unity at
  minimum reduction), telemetry for the meter (GR or OUT), `link`, `mix`,
  `external_sc`, bundle via `sonora_native_plugin(as2a ... DISPLAY "AS-2A"
  UID SNa2 MONO_UID SMa2 ... SIDECHAIN TELEMETRY)`, registration where the
  others register (`plugins/native/CMakeLists.txt`, editor_tests lists).
Acceptance: section 7 commands pass; no file past ~500 lines (split the
tables from the stages from the side chain); `tools/pre-pr.sh` clean.

## 6. UI  (ui-engineer)
Bound to the descriptor's params and telemetry; no new contract.
- **S4 faceplate**: `ui/qt/src/scenes/faceplate_catalog.h` new entry
  `as2a()` (knobs, toggles in the order of the spec), the faceplate drawing
  in the place `plugin_faceplate.cpp` dispatches `"opto"` (a new face
  following the designer's spec, own drawing, no copied artwork),
  `insert_model.h` and `plugin_help_model.h` registrations, new
  `docs/plugins/help/as2a.json`, and the rename of the reissue to "AS-2R" in
  the catalog entry, `docs/plugins/help/opto.json` and the tests that spell
  "AS-2A" for it (`test_plugin_groups.cpp`, `test_plugin_help.cpp`,
  `editor_tests`).
Acceptance: UI tests for the catalog entry and the help page pass; the
editor builds for the descriptor (`editor_tests`).

## 7. Tests  (tester)
Labels per ADR-0007 section 7; `SONORA_DSP_QUICK=1` in PR CI; a suite under
about 60 s in Release; every new target named `dsp_*` or `native_*` and
reachable from `sonora_portable` (collected under common/dsp and
plugins/native; verify with `grep sonora_portable plugins/native/CMakeLists.txt`),
and, if it needs a CI `--target` list entry, added there.
- `dsp_as2a_audio` (S1): the bars of ADR-0356 section "Measurement bars":
  neutrality, response, gain, THD against level, operating points, the
  transformer's reflected load, eco versus standard, aliasing.
- `dsp_as2a_sidechain` (S2): HP corner, pot law, limit versus compress
  ratio, cell attack/release and program dependence through the whole
  loop (the reissue bars).
- `native_as2a` (S3): the quality suite through `sonora_native_quality_test(as2a TIMING)`
  with `quality.json`, golden files at 44.1, 48 and 96 kHz, descriptor and
  state round trip, zipper, hot input, CPU class B (block time), latency 0
  by default (`editor_tests` `test_default_latency`).
- `spice_as2a_*` (S3, where `ngspice` is installed): the audio path netlist
  of the owner's circuit regenerated like `opto`'s; the audio-path agreement
  bar and gain reduction through six tone bursts at 0.1 dB.
- UI: `test_plugin_groups`, `test_plugin_help`, an editor test for `as2a`.
- Regression: the whole `opto` suite stays green unchanged (the proof of
  section 3).
Local-ci contexts touched: plugins and ui (`tools/local-ci.sh --dry-run`
output pasted in the PR by the implementer).

## 8. QA  (tester)
Insert on a vocal and a bass: GR meter moves with PEAK REDUCTION, LIMIT is
firmer than COMPRESS, HP SC changes the low-end pumping, METER OUT reads the
output, power switch bypasses with no click, GAIN does not change the
compression, mono and stereo bundles load, session save and reload keep
every control, the reissue "AS-2R" loads old sessions identically. Hot
drums: finite, no spike. Screenshots are not committed.

## 9. Quality checks
Sanitizers: ASan and UBSan on the dsp targets in the nightly, TSan not
relevant (no threads added), RTSan on `process()` (PR gate micro build). RT
audit (rt-safety-auditor) on S1, S2, S3 before merge. CPU: block time bars
by class B; if standard misses, report and gate standard off, eco ships.
File size: split headers by domain. Code-review focus: stand-in constants
in one place with provenance, no brand names, no copied artwork, comments say
why. Docs to update: `docs/plugins/help/as2a.json`, `opto.json` (rename),
`brain/INDEX.md` entry for ADR-0356 and the research note (added in the PR
that carries this plan).

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`, `design-faceplates.md`, `agents-and-models.md`;
`.claude/context/plugins-dsp.md` and `ui.md`.

## 11. Dependencies and order
No contract PR. Order of delivery as one feature, one PR (owner, 2026-11-04):
research handoff (cost of Tube plugin per sample, optional) -> S1 and S2 in
parallel on sub-branches -> S3 (needs S1, S2) -> S4 (needs the visual-designer
spec and S3's descriptor) -> integrator -> one PR. A second small PR is not
needed.
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| S1 audio path | dsp-engineer | L | med | sonnet | as2a-s1 | origin/main | common/dsp/{include,src}/as2a_input, as2a_stage, as2a_tables, as2a_tubes; common/dsp tests dsp_as2a_audio |
| S2 side chain | dsp-engineer | M | med | sonnet | as2a-s2 | origin/main | common/dsp/{include,src}/as2a_sidechain; tests dsp_as2a_sidechain |
| S3 plugin | plugin-engineer | M | med | sonnet | as2a-s3 | S1+S2 | plugins/native/as2a/**, plugins/native/CMakeLists.txt, editor_tests lists |
| S4 faceplate and rename | ui-engineer | M | low | sonnet | as2a-s4 | S3 + designer spec | ui/qt/src/scenes/faceplate_catalog.h, plugin_faceplate.cpp, insert_model.h, plugin_help_model.h, docs/plugins/help/{as2a,opto}.json, ui tests |
| Tests (extra suites) | tester | M | low | sonnet | as2a-t | S3 | ngspice netlists, golden, QA |
Risk is med at most: one plugin; nothing touches `contracts/`, the engine,
the build core or opto's code. `OptoCell` is reused unchanged; if it must
change, that edit is a separate refactor commit held by the reissue suite.
Integrator: integrator agent (conflicts only).
Single PR title: "plugins: AS-2A, the owner's circuit (tube audio path and tube side chain); reissue renamed AS-2R (ADR-0356)"

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| What the GAIN knob does in hardware | Output make-up, -12..+24 dB, after the output transformer model; does not change the compression. The drawing has no gain control |
| METER switch positions | GR (the cell's light, default) / OUT (output level) |
| Keep the old behaviour selectable, or replace | Kept as a separate plugin `opto`, display name "AS-2R"; neither replaced nor a mode of the new one (ADR-0356, alternatives 1-2) |
| Mono / stereo link | Two channels with the EL drives joined, `link` on by default (as `opto`); mono bundle supplied |
| Tube types V3A/V3B | Stand-in low-mu triode, Koren set of the owner's study (12AU7 class), in `as2a_tubes.h`; the owner replaces it when he names the tube |
| Tube type of the pentode | A published small-signal sharp-cutoff pentode set, cited in the header; operating point from the drawing |
| The rev 2.2 "proposed changes" | Not modelled; the passives already drawn (stoppers, 470p, 10k+47u) are in the model as drawn |
| Peak Reduction pot signal source | Node A (junction of 68k series and 10k/Limit), as the reissue model; node B or the output are one constant |
| Side-chain pair wiring | Paralleled double triode with the 1k unbypassed cathode, as the image reads; the long-tailed reading is a second wiring behind a constant, measured both ways |
| Limit switch polarity | Closed = COMPRESS (bypasses the 10k); open = LIMIT |
| HP SC corner | Model the drawn parts and report the corner (the .001/4.7k values do not give 150 Hz alone); the label stays "HP SC" until confirmed |
| Calibration | 0 dBFS = +12 dBu at the transformer primary; unity gain at minimum reduction and GAIN 0 dB |
| Display name of `opto` | "AS-2R" (R: reissue); the id never changes |
| Default quality | eco (0 latency, ADR-0011 amendment 3) |
| CPU class fit at 4x | Assumption; researcher measures the Tube plugin's per-sample cost; if standard misses, ship eco only and gate standard |
| UID collision (`SNa2`, `SMa2`) | Implementer greps the repo; picks the next free pair if taken |

## 13. Done =
- [x] contract PR merged (N/A: no contract)
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
