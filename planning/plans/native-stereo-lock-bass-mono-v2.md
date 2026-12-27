# Plan: native-stereo-lock-bass-mono-v2 - AS Stereo Lock and AS Bass Mono, reviewed

Status: draft   (approved only by architect sign-off, below)
Written by: dsp-engineer (study and plan only, asked by the coordinator)   Dispatched by: lead   Architect sign-off: pending
Every section is filled or says `N/A - <reason>`.

Owner, 2026-12-27: "The Lock is good but needs a review: I can't understand
what each control is, amount centres the band to the middle, it is very
sensitive; the other controls don't say what they do or what they affect. No
attack and release on the lock? Can't each lock band be compressed? Bass Mono
also needs review: the curve, how it works."

Two BACKLOG items, two PRs: `native.stereo_lock_v2` and `native.bass_mono_v2`.
Related: `planning/reviews/2026-12-27-usability-space-mod.md` (its findings
are folded in here), ADR-0383, ADR-0382, `planning/plans/as-stereo-lock.md`,
`as-bass-mono.md`, `as-bass-mono-phase.md`.

## 0. What the controls do today (measured)

Measured on the installed LV2 bundles, package
`sonora 0.0.1+20261224170130.g6482701d4` (built 2026-12-24), with a throwaway
ctypes host: 48 kHz, 256-frame blocks, synthetic noise and sines of 2 to 14 s,
on an i7-11800H. The build is older than `origin/main`, but `git log
6482701d4..origin/main` and `..integration/2026-12-27` show no commit under
`plugins/native/stereo_lock`, `plugins/native/bass_mono` or the crossover
header, so the DSP measured is the DSP in the tree. Nothing was built.

### AS Stereo Lock (41 parameters: 7 global, 5 crossovers, 6 bands x 4)

| Control | What it does, in plain words | Measured |
|---|---|---|
| MIX | How much of the correction is applied. Not a dry/wet: at 0 % the six-band split is still in the path (level unchanged, phase rotated) | review: -171 deg at 100 Hz at Mix 0 % |
| OUTPUT | Level after everything | - |
| THRESHOLD | Left/right difference, in dB, that is ignored | Not gradual: at 0.5 dB, a 0.4 dB difference is left alone, 0.8 dB leaves 0.26 dB, 1.0 dB and more is corrected to 0.0 dB. It is a switch between T and 2T |
| WINDOW | How long the unit listens before it trusts a reading | It sets most of the reaction time (below) |
| ATTACK | How fast a correction grows | Almost no effect: 5 / 80 / 500 ms give 710 / 790 / 1470 ms to 90 % of the narrowing (window 200 ms). The window, and a rule that moves the last 0.25 dB at the release rate, dominate |
| RELEASE | How fast a correction lets go | 800 ms gives 1.9 s to 90 % recovered; 5 s had not recovered after 5.9 s |
| X1..X5 | The five band edges (150, 400, 2k, 8k, 12k Hz) | - |
| band BALANCE | On: the louder side of this band is turned down and the other up, until both are equal | R +3 dB in, +0.02 dB out; total level unchanged (0.00 dB) |
| band MAX | The most each side may move. The difference corrected is twice the dial | Max 3: a 6 dB difference is fully corrected, 10 dB leaves 4.0 dB |
| band TARGET | The lowest left/right correlation allowed; a band below it has its sides (the stereo part) turned down until it reaches the target | Input correlation 0.30: target 0.5 takes 2.1 dB off the sides, 0.65 4.0 dB, 0.8 6.8 dB, 0.95 13.2 dB. Above the target, nothing happens |
| band AMOUNT | Not "how much": the lowest the side gain may go, as a linear factor (60 % = sides may fall to 0.4) | below |

Why AMOUNT feels so sensitive: it is a limit, not a proportion. Whatever
narrowing TARGET asks is applied in full until the limit is hit. Target 0.5,
all bands:

| Input correlation | 5 % | 10 % | 20 % | 30 % | 42 % | 60-100 % |
|---|---|---|---|---|---|---|
| 0.00 (very wide) | -0.4 dB | -0.9 | -1.9 | -3.1 | -4.7 | -4.8 (target reached) |
| 0.30 | -0.4 | -0.9 | -1.9 | -2.1 (reached) | -2.1 | -2.1 |
| 0.45 | -0.4 | -0.6 (reached) | -0.6 | -0.6 | -0.6 | -0.6 |

All the effect is in the first 10 to 42 % of the travel and the rest of the
knob is dead; the defaults (60 % on three bands) are already "everything".
The mid is never touched (+0.00 dB), so the band does move to the centre.
The panel has ATTACK and RELEASE (group SPEED), but as measured the attack
knob does almost nothing, which is why it reads as missing.

### AS Bass Mono (5 parameters)

It never touches the mid (L+R). It turns the side (L-R) down below MONO
BELOW. WIDTH LOW is the side level left below (0 % = mono), WIDTH HIGH the
side level above (100 % = unchanged, 200 % = +6 dB). SLOPE picks the filter.
Side level, MONO BELOW 90 Hz, widths 0 / 100 % (phase of the side against the
mid in brackets):

| Slope | 30 Hz | 45 Hz | 60 Hz | 90 Hz | 127 Hz | 180 Hz | 360 Hz | side is -6 dB at |
|---|---|---|---|---|---|---|---|---|
| 6 dB/oct | -10.0 | -7.0 | -5.1 | -3.0 (+45) | -1.8 | -1.0 | -0.3 (+14) | 52 Hz |
| 12 dB/oct (default) | -20.0 | -14.0 | -10.2 | -6.0 (180) | -3.5 | -1.9 | -0.5 (+56) | 90 Hz |
| 18 dB/oct | -28.6 | -18.1 | -10.9 | -3.0 (+135) | -0.5 | -0.1 | 0.0 (+29) | 75 Hz |
| 24 dB/oct | -38.3 | -24.6 | -15.7 | -6.0 (180) | -2.0 | -0.5 | 0.0 (+41) | 90 Hz |
| Clean | -4.3 | -1.7 | -0.2 | +1.0 (+27) | +1.2 | +1.1 | +0.4 (+2) | 24 Hz |

- The dial does not mean the same thing on each slope: -6 dB at the dial on
  12 and 24, -3 dB on 6 and 18, and on CLEAN the fold starts near a quarter of
  the dial (at 90 Hz it does almost nothing above 45 Hz, and adds 1.2 dB of
  side from 90 to 180 Hz). CLEAN exists to keep the side in phase with the mid
  (2 deg at 360 Hz against 56 deg for 12 dB/oct); the price is the gentle fold.
- 12 and 24 dB/oct turn the side over (180 deg) at the dial: a hard-left 90 Hz
  tone comes out L -12.0, R -2.5 dB, louder on the wrong side. At 60 Hz: 12
  dB/oct L -7.8 / R -4.2, 24 dB/oct L -6.6 / R -5.3 (centred would be -6 / -6).
- Review: a single-sample click when WIDTH LOW reaches 100 % with WIDTH HIGH
  at 100 % (the processor switches to a straight copy).
- The curve window draws the side's magnitude only, 20 to 500 Hz, from a copy
  of the formulas in `ui/qt/src/bass_mono_curve.cpp`; no phase, no live reading.

## 1. Goal and user experience  (architect)

Stereo Lock: the operator inserts it on a bus, sees per band how wide and how
off-centre the band is before and after, turns one STRENGTH knob, and only
then opens a band to refine it. Every control says what it changes and in
which unit; every knob works over its whole travel. Each band can also
compress its mid or its side. Bass Mono: the window shows the real width
against frequency, where the side is -6 dB, the phase cost of the chosen
slope, and what is being removed.

Old sessions sound the same: every existing parameter id, range and law is
kept; new behaviour is reached only through appended parameters whose
`absent_value` / `absent_from_id` (`plugins/native/sdk/include/sonora/native/param.h:55-69`)
give a state that does not mention them the old behaviour.

Out of scope: a transient hold for panned hits (review finding; BACKLOG line),
folding Bass Mono into AS Imager, presets (suite-wide item), any change to
`contracts/plugin` (see section 3), widening (the Lock never widens).

Acceptance: sections 5 to 8.

## 2. Design  (visual-designer)

Own names, no brand, `AS Stereo Lock`, `AS Bass Mono`
(`.claude/rules/design-faceplates.md`). Skill `faceplate-design`.

Stereo Lock, 4U plate, three zones:
- Display (top, full width): log-frequency ribbon 20 Hz to 20 kHz with the
  five draggable crossovers (kept). In each band column: a WIDTH bar (side
  against mid, 0 to 150 %, ghost = before, solid = after), an L/R balance
  line (-6..+6 dB, tick before, bar after), the correlation as a number, two
  thin gain-reduction bars (M, S), a SOLO button. Clicking a column selects it.
- Global row: STRENGTH (%), MIX (%), OUTPUT (dB), IGNORE BELOW (dB L/R),
  LISTEN TIME (ms), MONITOR (Stereo / Mid / Side / Removed), BYPASS.
- Selected band row, two groups. CENTRE: on/off, DEPTH (%), MAX SHIFT (+-dB
  per side). NARROW: KEEP CORRELATION ABOVE (0..0.95), DEPTH (%), MAX NARROW
  (dB), ATTACK (ms), RELEASE (ms). COMPRESS: OFF / MID / SIDE / BOTH,
  THRESHOLD (dB), RATIO (n:1), ATTACK (ms), RELEASE (ms), MAKE-UP (dB).
  A LINK BANDS switch makes an edit apply to all six.

Bass Mono, 2U plate: curve window 20 Hz to 2 kHz, left axis side level in dB
(+6..-36) with the % equivalents, the curve from the DSP's own response, a
marker at MONO BELOW and a second marker with a readout at the real -6 dB
point ("side -6 dB at 24 Hz"), a thin phase trace (side against mid, degrees,
right axis), and two live readings: low-end correlation before / after and
side removed (dB). Controls: MONO BELOW (Hz), FOLD SLOPE (6 / 12 / 18 / 24
dB/oct / CLEAN), LOW WIDTH (%), HIGH WIDTH (%), LISTEN REMOVED.

Deliverables / paths: `docs/plugins/as-stereo-lock.md`, `docs/plugins/as-bass-mono.md`
(interaction spec, control table with units); design sources where the
existing plates keep theirs. Screenshots are not committed.
Acceptance: every control in the tables of section 5 has a position, a label
with its unit and a tooltip sentence; both plates fit 1280x720 (#1390).

## 3. Contracts and integrations  (architect + dsp-engineer)

No change to `contracts/plugin`. Telemetry stays at 8 meters and 4 curves
(`telemetry.h:59-63`); the Lock repacks its four curves by unit (section 5).
Parameter ids are append-only. `state_version` goes 1 -> 2 for both, with the
migration test `state.cpp:285` asks for (a v1 golden state loads and renders
the v1 golden audio).

Deliverables / paths: ADR-0383 Amendment 2 and ADR-0382 Amendment 4 (they
travel with the code, no new ADR number); the parameter tables of section 5.
Reserved numbers (ADR, protocol, format): none.
To verify first (slice C0, before any DSP): that the engine restores a native
insert through `load_state` (so `absent_value` applies) on the LV2 and the
in-process paths; that the Finisher, which builds both processors through
`path_factory_native.cpp`, sets the compatibility parameters explicitly.
Acceptance: a session saved by the installed build loads on the new build and
nulls against the old render below -120 dB (both plugins, defaults and one
non-default state each); Finisher goldens unchanged.

## 4. DAW core  (rt-engineer)

N/A - no engine, model or session change; the processors run in the plugin host.

## 5. Plugins, DSP, host  (dsp-engineer)

### 5.1 Stereo Lock

Appended parameters (ids fixed here; existing 41 untouched):

| Id | Panel name, unit | Range, default | Absent (old session) | Meaning |
|---|---|---|---|---|
| `law` | not on the panel | 0 legacy, 1 v2; def 1 | 0 | which narrowing law and ballistics run |
| `strength` | STRENGTH, % | 0..100, def 100 | 100 | scales every band's two depths |
| `monitor` | MONITOR | Stereo/Mid/Side/Removed, def Stereo | Stereo | Removed = input bands' sum minus output, before OUTPUT |
| `bN_bal_depth` | CENTRE DEPTH, % | 0..100, def 50 | 100 | share of the L/R difference corrected |
| `bN_depth` | NARROW DEPTH, % | 0..100, def 50 | n/a in legacy | share, in dB, of the narrowing the target asks |
| `bN_range` | MAX NARROW, dB | 0..18, def 6 | n/a in legacy | the most the side is turned down |
| `bN_attack` | ATTACK, ms | 10..5000 log, def 300 | from `attack` | per band |
| `bN_release` | RELEASE, ms | 50..10000 log, def 2000 | from `release` | per band |
| `bN_solo` | SOLO | off/on | off | as AS Multiband's solo crossfade |
| `bN_comp` | COMPRESS | Off/Mid/Side/Both, def Off | Off | which part of the band is compressed |
| `bN_comp_thr` | THRESHOLD, dB | -60..0, def -24 | def | |
| `bN_comp_ratio` | RATIO, n:1 | 1..10 log, def 2 | def | |
| `bN_comp_att` | ATTACK, ms | 0.5..200 log, def 20 | def | |
| `bN_comp_rel` | RELEASE, ms | 20..2000 log, def 200 | def | |
| `bN_comp_gain` | MAKE-UP, dB | 0..12, def 0 | def | |

Renamed on the panel only (ids kept): `threshold` IGNORE BELOW, `window`
LISTEN TIME, `bN_balance` CENTRE, `bN_max` MAX SHIFT, `bN_target` KEEP
CORRELATION ABOVE. `bN_amount`, `attack`, `release` stay in the table and
drive the legacy law only; the panel shows them only when `law` is 0, with a
"convert to the new law" button (an undoable parameter edit, UI side).

Laws:
- Legacy (`law` 0): today's code path, bit for bit. The existing goldens are
  not regenerated; that is the proof.
- v2 narrowing: `k_need` as ADR-0383 step 4 (unchanged). Applied side gain in
  dB = `max(strength * depth * 20 log10(k_need), -range)`. Proportional over
  the whole travel: for the 0.00-correlation case of section 0, 25 / 50 / 100 %
  give -1.2 / -2.4 / -4.8 dB (today 20 % already gives -1.9 and 42 % all).
- v2 balance: correction = `strength * bal_depth` x the dead-banded difference,
  and the dead band's knee widens from T..2T to T..4T so 0.8 dB at T = 0.5 dB
  is no longer a switch.
- v2 ballistics: per band; the attack applies until the correction is within
  0.05 dB of its target (today 0.25 dB, which hands most of the move to the
  release); estimator noise is kept out by a 0.25 dB hysteresis on a settled
  target instead. Bar: with LISTEN TIME 50 ms, the time to 90 % of a step is
  between 1.5 and 3.5 x the dial for dials of 100 ms and more.
- Compression, per band, after the correction: mid = (l+r)/2, side = (l-r)/2
  of the corrected band; feed-forward gain computer with a fixed 6 dB soft
  knee from `common/dsp` (the primitive AS Multiband uses; not a copy, not a
  link to that plugin); BOTH links the two detectors. The gain is added as a
  delta in phase with the band, as the corrections are, so latency stays 0
  and Off adds exactly zero.
- Solo and Monitor crossfade over 10 ms (no click).
- Telemetry, four curves, one unit each, x = series x band: `balance` (in,
  out, shift applied: 18 points, dB), `correlation` (in, out: 12), `width`
  (side/mid before, after, narrowing applied: 18, dB), `reduction` (mid, side:
  12, dB). `kNoReading` kept.
- Help text: "with nothing to correct the output is the input" is wrong and is
  corrected (level unchanged, six-band phase).

Files (each under 500 lines): `src/descriptor.cpp` split into
`descriptor_params.cpp` and `descriptor_ui.cpp`; new `src/narrow_law.{h,cpp}`,
`src/band_compressor.{h,cpp}`, `src/band_monitor.{h,cpp}`; `band_corrector`
keeps the legacy law and takes the v2 one through `narrow_law`.

CPU: class B today; must stay in class B with all six compressors on
(`master_cpu.h:53`), measured by the existing bench at 44.1/48/96 kHz.

### 5.2 Bass Mono

| Id | Panel name, unit | Change | Absent (old session) |
|---|---|---|---|
| `freq` | MONO BELOW, Hz | none | - |
| `slope` | FOLD SLOPE | choices 0..4 unchanged in sound; choice 4 is shown as "Clean (old)" and only when a session uses it; new choice 5 "Clean": the same two one-poles with the pole at 3.769 x the dial, so the side is -6 dB at the dial (3x^4 + 14x^2 - 1 = 0, x = 0.2653); new-instance default becomes 3 (24 dB/oct) | 1 (12 dB/oct) |
| `width_low` | LOW WIDTH, % | none | - |
| `width_high` | HIGH WIDTH, % | none | - |
| `monitor` (new) | LISTEN REMOVED | off/on; on outputs input minus output | off |

- New Clean, stated honestly in the help and visible on the curve: fold of
  6 dB/oct, side bump of at most 1.25 dB up to about 5 x the dial, phase lead
  27 deg at 3.8 x the dial and under 2 deg from 15 x the dial. It trades
  depth for phase; 24 dB/oct trades phase for depth. The window shows both.
- Click fix (regression test first): the bit-exact copy at 100 % / 100 % is
  entered and left through a 10 ms crossfade; a settled 100 / 100 state is
  still a bit-exact copy.
- One source for the picture: `side_response(slope, f / dial, wl, wh)`
  (complex) in a public header of the neutral library, tested against the
  processor's measured response within 0.1 dB and 1 deg, and used by the UI
  (section 12 for where it lives).
- Meters: in, out, low correlation in / out, low side level in / out (band
  below the dial, one-pole trackers, 400 ms).
- `SideCrossover` slopes 0..4 untouched: the Finisher's `band_width` is
  unchanged (its goldens prove it). CPU class A kept.

Acceptance (both, by `sonora-dsp-measure` and the suites, `SONORA_DSP_QUICK=1`,
each suite under 60 s Release):
- existing goldens pass unregenerated with `law` 0 / old states; new goldens
  for `law` 1 and for slope 5 at 44.1/48/96 kHz;
- narrowing at depth 25/50/75/100 % is 25/50/75/100 % +-0.3 dB of the dB the
  target asks, on the section 0 signals; never past `range`; mid +-0.02 dB;
- per-band attack: the 1.5..3.5 x bar above, for 100, 300, 1000 ms;
- band comp: static curve +-0.5 dB at ratio 2 and 4; Off nulls against a
  build without it (bit-exact); mid-only leaves the side +-0.02 dB and vice versa;
- Bass Mono slope 5: side -6.0 +-0.2 dB at the dial at 20, 90 and 500 Hz;
  slopes 0..4 within 0.05 dB of the section 0 table;
- no sample step above 1.5 x the signal's own largest step when any control
  moves, including widths to 100 / 100 (zipper bar);
- latency 0 reported and measured; bypass null; NaN, Inf and denormal input;
  no allocation in `process`; RTSan clean.

## 6. UI  (ui-engineer)

Deliverables / paths: `ui/qt/qml/FaceplateStereoLock.qml`,
`FaceStereoLockStrip.qml` (becomes the band column and the selected-band
row), `ui/qt/src/stereo_lock_{layout,math,meter_item}.*`,
`ui/qt/src/scenes/faceplate_catalog_stereo_lock.h`;
`ui/qt/qml/FaceBassMonoCurve.qml`, `ui/qt/src/bass_mono_curve{,_item}.*`.
Acceptance: `ui_stereo_lock_panel`, `ui_stereo_lock_layout` and the Bass Mono
curve tests updated and passing; every parameter of section 5 reachable at
1280x720; a `law` 0 instance shows the legacy controls and the convert
button; the width bars read the `width` curve and show "--" on `kNoReading`;
the Bass Mono -6 dB marker equals the DSP response within 1 Hz at 20, 90, 500 Hz.

## 7. Tests  (tester)

- `native_stereo_lock`: new files `test_stereo_lock_law.cpp` (taper, range,
  strength), `test_stereo_lock_timing.cpp`, `test_stereo_lock_comp.cpp`,
  `test_stereo_lock_state.cpp` (v1 state golden); one behaviour per file.
- `native_bass_mono`: `test_bass_mono_clean2.cpp`, `test_bass_mono_copy_fade.cpp`
  (written before the fix; fails on today's code), `test_bass_mono_state.cpp`.
- Every new test is run once against the old code and must fail there.
- Labels as the existing suites; targets reachable from `sonora_portable`.
- `tools/local-ci.sh --dry-run`: to paste when the slices exist (not run in
  this study).

## 8. QA  (tester)

1. Open a session saved before this change with both plugins: same sound
   (null test of a bounce), legacy controls shown on the Lock.
2. New Lock on a mix bus: STRENGTH 0 to 100 % moves the width bars evenly;
   solo each band; MONITOR Removed lets the operator hear what is taken out.
3. Compress the side of band 5 only: S bar moves, M bar does not.
4. Bass Mono on hard-panned guitars: each slope, the -6 dB marker, LISTEN
   REMOVED; LOW WIDTH swept to 100 % with no click.

## 9. Quality checks

RTSan on both suites; `rt-safety-auditor` on both diffs (new `process`
reach: compressor, monitor, crossfades); `code-reviewer` on every slice; CPU
class B (Lock) and A (Bass Mono) measured and reported with machine and
settings; no file past ~500 lines (`descriptor.cpp` is split first); help in
its three copies (`docs/plugins/help/`, `site/assets/help/`, `site/data/help/`)
and `docs/plugins/as-*.md` updated.

Comparable tools, public documentation only (features, never algorithms or
presets; ADR-0004, ADR-0011 section 5):
- per-band width, correlation trace and width display: iZotope Ozone Imager
  help, https://s3.amazonaws.com/izotopedownloads/docs/ozone9/en/imager/index.html
- per-band correlation meter and draggable crossovers: Steinberg Imager
  reference, https://steinberg.help/nuendo_plugin_reference/v12/en/_shared/topics/plug_ref/imager_r.html
- per-band mid or side processing, band solo, attack and release per band:
  FabFilter Pro-MB help, https://fabfilter.com/help/pro-mb/using/basicbandcontrols
- band enable and solo on the meters: UA Precision Multiband manual,
  https://help.uaudio.com/hc/en-us/articles/33537058867860-Precision-Multiband-Manual

## 10. Code standards

`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`, `design-faceplates.md`; ADR-0008 (neutral modules),
ADR-0011 sections 1.4, 3.5 and 5.

## 11. Dependencies and order

C0 -> (L1, L2, B1, D1 in parallel) -> (U1, U2, H1) -> T1 -> two PRs.

| Slice | Agent | Difficulty (S/M/L) | Risk (low/med/high) | Tier (haiku/sonnet/opus) | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| C0 state path check, parameter tables, ADR amendments | dsp-engineer + architect | S | med | sonnet | `feat/lock-v2-c0` | `origin/main` | ADR-0383, ADR-0382, both descriptors (tables only), state tests |
| L1 Lock v2 law, per-band timing, strength, solo, monitor, telemetry | dsp-engineer | L | med | sonnet | `feat/lock-v2-law` | C0 | `plugins/native/stereo_lock/src`, tests, goldens |
| L2 Lock per-band mid/side compression | dsp-engineer | M | med | sonnet | `feat/lock-v2-comp` | L1 | `band_compressor.*`, `test_stereo_lock_comp.cpp` |
| B1 Bass Mono: slope 5, copy crossfade, monitor, meters, `side_response` | dsp-engineer | M | med | sonnet | `feat/bassmono-v2-dsp` | C0 | `plugins/native/bass_mono`, tests, goldens |
| D1 faceplate specs for both | visual-designer | M | low | sonnet | `feat/lock-v2-design` | `origin/main` | `docs/plugins/as-stereo-lock.md`, `as-bass-mono.md` |
| U1 Lock panel | ui-engineer | L | med | sonnet | `feat/lock-v2-ui` | L1 + D1 | `ui/qt` Lock files |
| U2 Bass Mono curve window | ui-engineer | M | med | sonnet | `feat/bassmono-v2-ui` | B1 + D1 | `ui/qt` Bass Mono files |
| H1 help JSON, three copies each | dsp-engineer | S | low | haiku | `feat/lock-v2-help` | L2, B1 | `docs/plugins/help`, `site/*/help` |
| T1 QA of section 8 | tester | M | low | sonnet | - | integrated branches | - |

Integrator: `integrator`, into `feat/stereo-lock-v2` (C0 Lock part, L1, L2,
U1, H1 Lock) and `feat/bass-mono-v2` (C0 Bass Mono part, B1, U2, H1 Bass Mono).
PR titles: "AS Stereo Lock v2: proportional narrowing, per-band timing and
mid/side compression, width display" and "AS Bass Mono v2: calibrated Clean,
real curve window, no click at 100 %".

## 12. Risks and open questions

| Question | Recommended default |
|---|---|
| Does every restore path go through `load_state`, so `absent_value` gives old sessions the legacy law? | C0 proves it with a session from the installed build; if a path restores raw values, that path sets `law` 0 when the parameter is missing. No DSP slice starts before this is green |
| Old automation of the global `attack` / `release` no longer reaches a v2 band | Accepted: under `law` 0 they work as before; "convert" copies their current value to the bands |
| New-instance defaults: correct at once, or measure only (review)? | Correct gently: depths 50 %, attack 300 ms, release 2 s, band 1 off; STRENGTH is the one knob to back off |
| Per-band compression: the owner said "maybe" | Ship it as L2, Off by default; it can be dropped without touching L1 |
| AS Multiband is under review too; its gain computer may change | L2 uses the `common/dsp` primitive at the commit C0 starts from; if only the plugin has it, L2 lifts it to `common/dsp` in its own refactor commit |
| Repacked telemetry curves change the four curve ids | Fine: the only reader is our panel (grep: no other user); no contract change |
| Where `side_response` lives so the UI can use it (`tools/module-deps.allow` has no `ui/qt -> plugins/native`) | In `common/dsp` if `ui/qt -> common/dsp` is allowed; otherwise the UI keeps its copy and both sides test against one shared table of numbers |
| New Bass Mono default 24 dB/oct changes what a fresh insert does | Yes, on purpose (review: a panned bass ends nearer the centre); saved states carry their slope, and an absent one takes 12 dB/oct |
| Old "Clean" (choice 4) sessions | Unchanged in sound; shown as "Clean (old)" with its real -6 dB marker, so the operator sees why it did little |
| Panned hits pull the image for 0.3 to 0.5 s (review) | Slower v2 defaults reduce it; a transient hold is a separate BACKLOG line |

## 13. Done =
- [ ] C0 merged into both feature branches, session from the installed build nulls
- [ ] every slice merged into its feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PRs)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported, CPU figures with machine and settings
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
