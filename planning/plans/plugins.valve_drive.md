# Plan: plugins.valve_drive - valve-based drive, oversampled colour defaults, tape harmonics and EQ

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect, 2026-12-07
Base: origin/main 5fef45891. Audit raw data: scratchpad `m/full.txt`, `m/quick.txt`,
program `m/meas.cpp` (to be committed by slice H as the harness, not as scratch).

## 1. Goal and user experience  (architect)
Owner order: drive and distortion plugins sound like valves, well applied, no
harsh digital-simulator distortion; AS Tape gives more harmonics ("body") and
its EQ is right. The user inserts AS Tube, AS Saturator, AS Tape or the mix-bus
colour and, with no settings touched, hears an alias-free, level-matched colour;
turning Drive up changes character, not loudness (auto level on).
Out of scope: NAM captures (tubeneural, amp; ADR-0011 3.3), FET and transformer
becoming valves, new faceplates (only new controls on existing ones).
Root cause recorded: ADR-0011 Amendment 3 made latency-0 (Quality off/eco, no
oversampling) the default and item 5 dropped the -90 dBc bar in off mode.
Acceptance: the measurements per slice in section 5, run by the harness of slice H.

## 2. Design  (visual-designer)
Only control additions on existing faceplates: AS Saturator shape selector gets
"Tube"; AS Tape gets Auto Level and Bias; AS Tube Auto Level stays. No new art.
Deliverables: faceplate spec lines in the existing plugin docs. Acceptance: the
ui-engineer can place them without a new spec. Owner: visual-designer (junior).

## 3. Contracts and integrations  (architect + dsp-engineer)
Reserved numbers:
- **ADR-0011 Amendment 5** (no new ADR number): oversampled default for colour
  plugins. Travels with PR-2. Text to add, verbatim:
  > ## Amendment 5, 2026-12-07: colour plugins default to 4x
  > Supersedes Amendment 3 for colour processors (tube, saturator, tape,
  > mix-bus colour; later the valve stages of vari-mu, AS-2A, AS Tube EQ when
  > they land). 1. A new instance defaults to Quality `standard` (4x
  > oversampling); latency 45 samples at 48 kHz, 76 at 44.1 kHz, under 1.7 ms,
  > reported to the host and compensated by PDC. 2. A saved session keeps its
  > explicit Quality value; only an absent value takes the new default, so no
  > existing take changes sound. 3. The -90 dBc alias bar (5 kHz, -6 dBFS,
  > inharmonic 20 Hz-20 kHz, 48 kHz) applies again to the DEFAULT mode at the
  > default drive and at +12; eco keeps <= -70 dBc; off is reported only.
  > 4. Above +24 drive the UI recommends `high` (8x); drive is not limited.
  > 5. FET and opto stay on eco until they own a valve stage. 6. A processor
  > over its CPU class at 4x follows 3.5 (eco mode that meets the class).
  > Why: the owner heard aliasing as "digital distortion"; latency under 2 ms
  > compensated by PDC costs less than a colour plugin that aliases.
  Check before landing: if absent Quality in old session state currently
  deserialises to the default (not to `off`), PR-2 adds a state-version bump so
  absent means "the old default" (off/eco). This is the one session-compat trap.
- **ADR-0357 valve stage** (`brain/decisions/ADR-0357-valve-stage.md`): checked
  against `brain/decisions/` (last ADR-0356) and `gh pr list` (no 0357+ in open
  PRs on 2026-12-07). Coordinator: confirm the reservation at launch.
  Contract header `common/dsp/include/sonora/dsp/valve_stage.h` (path follows
  the existing common/dsp layout):
  - `ValveStage` facade: `prepare(sample_rate, max_block, oversample_factor)`
    sizes everything; `process(float* io, int n) noexcept SONORA_RT`;
    `set_drive_db`, `set_bias`, `set_reference_level_dbfs`, `set_auto_level(bool)`;
    `latency_samples()`. Composition: TriodeStage (exists, triode.h) or new
    PentodeStage (Koren 1996), Oversampler, DC blocker inside the oversampled
    domain, optional SupplyCircuit (supply.h), makeup at the reference level.
  - Cheap path `ValveCurve`: static curve tabulated in `prepare` from the DK
    operating point, first-order ADAA (Parker et al. DAFx-16; Bilbao et al.
    IEEE SPL 2017), for eco modes and the vari-mu stage.
  - Files: `pentode.h`, `valve_stage.h`, `adaa.h`, each < 500 lines; stays in
    common/dsp (ADR-0007 DAG, no new edge); no platform header (ADR-0008 §1).
  - Fake: `FakeValveStage` (linear gain + fixed latency) for host tests.
  Contract PR = header + ADR-0357 + fake + contract test (prepare/latency/
  noexcept/no allocation in process under RTSan).
- Session/format: no new param ids change; new params (tape `auto_level`,
  `bias`; saturator shape `Tube` appended after Soft/Warm/Hard) carry
  absent_value that reproduces today's sound.
Acceptance: `ctest -L dsp -R valve_stage` passes; RTSan clean on process.

## 4. DAW core  (rt-engineer)
N/A - no engine change; latency is reported through the existing plugin
latency path and PDC already compensates it (ADR-0011 Amendment 2).

## 5. Plugins, DSP, host  (dsp-engineer)
Alias metric everywhere: 5 kHz sine at -6 dBFS, 48 kHz, inharmonic energy
20 Hz-20 kHz re fundamental (dBc). Targets marked (J) are architect judgement;
(L) await the researcher's literature figure; (O) await owner listening.

H. Harness (PR-1). Commit meas.cpp as a test tool under the dsp test tree:
alias metric, drive sweep 0/+12/+24/+36, level-match per drive, harmonics
H2..H7, small-signal response, DC. Bars in `quality.json` for the DEFAULT
mode. Tightens saturator eco bars (hard -20 dBc is too loose: eco <= -70).
Acceptance: harness reproduces the audit numbers within 1 dB on main.

Q. Defaults 4x (PR-2, ADR-0011 Amendment 5). tube, saturator, tape, mixbus
default `standard`. Targets in default mode: tube 0/+12 <= -120/-110 dBc (J,
measured -149/-129 at 4x); saturator 0/+12 <= -120 (measured -151/-150);
tape 0/+12 <= -75/-90 (J; measured 4x -79/-100; tape 0 dB misses -90 today,
fixed by slice T1's level change, until then reported); mixbus <= -90.
Goldens regenerated, before/after numbers in the PR body.

A. Auto level (PR-3). tube and saturator: makeup from the static curve's RMS
gain at the reference level (-18 dBFS) instead of `/ drive`. Target: output
RMS at -18 dBFS input within +-1 dB across drive 0..+36 (J). Tape gets
`auto_level` (absent = off): same target 0..+24.

V1. Valve stage + tube migration + saturator "Tube" shape (PR-5, after the
contract PR-4). Tube sound must not regress: H2/H3/H4 at drive 0 within 1 dB of
-32/-52/-73 dBc. Saturator Tube: H2 > H3 at drive 0, H2 in -25..-40 dBc (J);
alias in default mode as tube. Eco path (ADAA) <= -70 dBc at +12 (ADR bar).

V2. Vari-mu push-pull (PR-6): remote-cutoff pair with balance trim replaces the
polynomial. Targets: balanced trim gives H3 > H2 with H2 <= -60 dBc (J);
unbalanced trim raises H2; alias eco <= -70 at in 0 and in +24 (today -22).

V3. AS-2A 6AQ5 output stage (PR-7, partial: T2 waits on the owner). Pentode
via PentodeStage; T2 primary inductance a documented textbook default until the
owner measures it; DC < -120 dBFS with +40 dB makeup (today -65). Title says
"partial: T2 inductance pending owner measurement".

V4. AS Tube EQ triode makeup before the iron (PR-8): even-order present
(H2 > H3 at nominal level, J); DC < -120 dBFS (today -87); default 4x.

T1. Tape electronics and bias (PR-9): record/replay electronics through
ValveStage (owner default: valve). H2 at reference level in -50..-60 dBc (L:
researcher confirms from published measurements of tape machines); bias control
linearises low level; unity gain 0 dB +-0.3 at reference (today +3.1).

T2. Tape EQ (PR-10): LF fall below the head bump per speed, 3180 us NAB LF part
as an optional alignment term (NAB and IEC must differ at LF), level/bias-
dependent HF loss and HF self-erasure. Test: small-signal response within
+-0.5 dB 31 Hz-16 kHz of the curve computed from the published time constants
(L: researcher supplies the NAB/IEC constants and head-bump references).

D. DC (folded): opto makeup in V3, passiveeq in V4, fet (< -120 dBFS at +24)
goes with PR-3 as a one-function fix (fet is its own context but small; if the
reviewer objects, a follow-ups line).

CPU: each plugin measured at 4x against its ADR-0011 class; over class follows
3.5 (eco that meets the class), stated in each PR.

## 6. UI  (ui-engineer)
Bound to the param contracts above: saturator shape list gains "Tube" (PR-5);
tape Auto Level toggle (PR-3) and Bias knob (PR-9); hint "8x recommended above
+24" on tube/saturator Quality (PR-2). Each UI bit ships in the PR of its
param. Acceptance: control round-trips the param in the existing UI tests.

## 7. Tests  (tester)
Per PR: the harness bars of section 5 as ctest cases named `dsp_*` (reachable
from `sonora_portable`), `SONORA_DSP_QUICK=1`, each suite < 60 s Release;
session-compat test: a state blob saved before PR-2 loads with its old Quality
and renders bit-identical to the old golden. Labels: dsp / native per ADR-0007 §7.
`tools/local-ci.sh --dry-run`: not run (plan-only task; unverified).

## 8. QA  (tester)
New instance of each colour plugin: latency reported, PDC aligns against a dry
track (null test). Old session opens with identical sound (null vs pre-change
render). Drive sweep at auto level: no loudness jump. Owner listening (O) after
V1 and T1, before tick.

## 9. Quality checks
RTSan on every process path; rt-safety-auditor on PR-4/5/6/9 (sized in
prepare, no alloc/lock/throw); ASan/TSan nightly. Files < 500 lines (tape.cpp
and tube.cpp to be split first if a slice grows them past it). Review focus:
session compat of the defaults, latency reporting on Quality change.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`, `gates-and-checks.md`,
`design-faceplates.md` (AS- names only: AS Tube, AS Saturator, AS Tape,
AS-436, AS-2A, AS Tube EQ; no maker or valve-brand names in shipped strings;
valve type numbers only in brain/ research notes).

## 11. Dependencies and order
Wave 1 (start NOW, in parallel, independent of the contract): PR-1 H, PR-4
contract. PR-2 and PR-3 start now on their branches but MERGE AFTER today
(owner records today) and after PR-1 so their bars are measured.
Wave 2: PR-5 (after PR-4). Wave 3 in parallel: PR-6, PR-7, PR-8, PR-9; PR-10
after PR-9 (same files tape.cpp/tape.h).

| Slice | Agent | Difficulty (S/M/L) | Risk (low/med/high) | Tier (haiku/sonnet/opus) | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| PR-1 H harness + bars | tester/dsp-engineer | M | low | sonnet | feat/valve-harness | origin/main | dsp tests, quality.json |
| PR-2 Q defaults 4x + Amendment 5 | dsp-engineer | S | med | sonnet | feat/colour-default-4x | origin/main | tube/saturator/tape/mixbus .cpp, ADR-0011, goldens |
| PR-3 A auto level (+fet DC) | dsp-engineer | M | med | sonnet | feat/auto-level | origin/main | tube.h, saturator, tape params, fet |
| PR-4 contract valve_stage | dsp-engineer | L | high (shared common/dsp contract) | opus | contract/valve-stage | origin/main | valve_stage.h, pentode.h, adaa.h, ADR-0357, fake, test |
| PR-5 V1 tube + saturator Tube | dsp-engineer | L | med | sonnet | feat/valve-tube | PR-4 merged | tube.cpp, saturator_curves.h |
| PR-6 V2 vari-mu | dsp-engineer | M | med | sonnet | feat/valve-varimu | PR-4 | varimu*.h/.cpp |
| PR-7 V3 AS-2A 6AQ5 (partial) | dsp-engineer | M | med | sonnet | feat/valve-opto | PR-4 + researcher | opto.* |
| PR-8 V4 Tube EQ makeup | dsp-engineer | M | med | sonnet | feat/valve-passiveeq | PR-4 | passiveeq.* |
| PR-9 T1 tape electronics + bias | dsp-engineer | M | med | sonnet | feat/tape-electronics | PR-4, PR-3 + researcher | tape.* |
| PR-10 T2 tape EQ | dsp-engineer | M | med | sonnet | feat/tape-eq | PR-9 + researcher | tape.h EQ |
| Design lines | visual-designer | S | low | haiku | with each PR | - | docs |

Reviews at the author's tier, min sonnet; rt-safety-auditor opus on PR-4.
Integrator: N/A - one agent per PR; each PR is one complete feature of one plugin context.
Single PR titles: as the slice names, e.g. "dsp: valve stage contract (ADR-0357)".

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Latency in colour defaults vs Amendment 3 | 4x default (Amendment 5); FET, opto eco |
| Tube max drive +36 aliases at 4x (-37 dBc) | recommend 8x above +24, drive not limited |
| Which plugins become valves | tube, saturator (new shape), vari-mu, AS-2A, Tube EQ makeup; tape/transformer/fet stay |
| Tape electronics model | valve via ValveStage |
| T2 primary inductance (waits on owner) | textbook default documented; PR-7 partial |
| Tape H2/H3 targets, NAB/IEC constants, head bump (researcher) | -50..-60 dBc H2 until cited |
| Pentode/6AQ5 parameter provenance (researcher) | Koren-form params fitted from published data sheets only, provenance noted in brain/research |
| Does absent Quality load as new default? (session compat) | PR-2 verifies; bump state version if so |
| Sound change on owner's sessions today | PR-2/3/5..10 change sound only of new instances or new params at absent_value, but none merges today; PR-1 and PR-4 are sound-neutral |

## 13. Done =
- [ ] contract PR merged
- [ ] every slice merged (one PR each, in the order of section 11)
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done, owner listening after V1 and T1
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
