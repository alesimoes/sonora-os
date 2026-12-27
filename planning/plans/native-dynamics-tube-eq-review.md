# Plan: native-dynamics-tube-eq-review - de-esser redo, dynamics fixes, AS Tube EQ as two racks

Status: draft   (approved only by architect sign-off, below)
Written by: dsp-engineer (study and plan only, asked by the coordinator)   Dispatched by: lead   Architect sign-off: pending
Every section is filled or says `N/A - <reason>`.

Owner, 2026-12-27: "Our de-esser, gate and compressors need review,
especially the de-esser: I could not use it. We need a de-esser and
compressors like the best units in top studios. The tube EQ is not used,
because it only makes sense together with the other passive EQ: one works
the ends, the other the mids; the two together give the tone for kick,
snare, bass. So AS Tube EQ must be both racks together." And: "is there
mastering equipment we still need to create?"

How this was studied: the source of the eight processors and their panels
was read; nothing was built, run or measured for this plan. "Measured"
below always quotes `planning/reviews/2026-12-27-audit-plugins.md`
(installed build, 48 kHz). Everything else is "source" and is unverified
until slice A0 measures it. Unit behaviour comes from the public manuals
and reviews listed under Sources; brand and model names appear only there.

## 0. Audit (what the code does today)

### 0.1 AS De-esser (`plugins/native/deesser`), why it is unusable

The DSP does what its header says and passes its suite (identity, static
curve, times, zipper). The audit measured it as "works". The trouble is the
design, not a crash:

| # | Finding (source: `src/deesser.cpp`, `plugin_face_racks.cpp:78`) | Effect for the operator |
|---|---|---|
| D1 | The threshold is an **absolute** level of the detector band (-60..0 dBFS, default -30), `deesser.cpp:186-193`. Nothing compares the band with the voice. | The right setting depends on the track's level: a quiet verse is untouched, a loud chorus is de-essed all the time, bright vowels and cymbal bleed trigger it. The vocal planner already works around it (`seat_space.cpp:118` sets threshold = vocal RMS + offset). |
| D2 | The cut is a **bell** of the detector's own Q (default 1.4) at one frequency (default 6.5 kHz). | Sibilance spans roughly 4-12 kHz. A 12 dB cut at 6.5 kHz is about 3 dB at 10 kHz: the "s" stays harsh while the centre sounds lisped. The classic units cut everything above a crossover. |
| D3 | Nothing on the panel shows the level in the detector band; the graph is a compressor transfer curve (`deesser_response.cpp`). | No way to see where the sibilance sits against the threshold; it is set blind over a 60 dB knob. |
| D4 | Listen plays the detector band-pass, not what is removed. | You hear where it listens, never what it takes away. |
| D5 | Twelve controls (ratio, knee, attack, release, Q, link, mode...) where the studio units have two or three. Defaults: ratio 4, range 12, threshold -30. | Too many ways to get nothing or a lisp. |
| D6 | Wide mode multiplies the whole signal by a gain that follows a 0.46 ms RMS window through a 0.5 ms attack. | Gain rippling at audio rate on the whole voice; its distortion is not in `quality.json`. Unmeasured. |
| D7 | The gain-reduction meter reads the left channel only (`on_publish`, `red_[0]`). | Wrong on a stereo source with link under 100 %. |

Not a fault: zero latency, identity at no reduction, smoothing, RT rules.

### 0.2 The others

| Plugin | Findings |
|---|---|
| AS Gate (`gate`) | Source: in GATE mode `ratio` and `knee` do nothing; in EXP mode `hold` and `hysteresis` do nothing (`gate.cpp:158-171`); the panel shows all of them live. No look-ahead: with a 0.5 ms attack the first half-millisecond of every hit is shaved. No duck mode. No open/hold/closed indication. GR meter reads channel 0 only. Works as measured otherwise. |
| AS Compressor (`compressor`) | Clean feed-forward design, all controls live and on the panel. Measured: -5.1 dB level jump on insert at the defaults (audit row 15). GR meter channel 0 only. No key listen. |
| AS-1176 (`fet`) | Circuit model with SPICE references. Measured: -4.4 dB jump on insert. Source (its own header): at the fastest release the reduction halves in about 0.36 s from 11 dB, because a second, one-second stage dominates; the public figure for the class is 50 ms to 1.1 s. The header marks this "Unverified against hardware". All-buttons measures about 3.6:1 where the literature says 12-20:1, also marked unverified. Output stage and transformers (the colour) are "not yet". Eco (the default) aliases at -34 dBc in heavy fast limiting against -75 dBc in Standard. `quality` needs a re-activation (audit row 1). |
| AS-2A (`opto`) | Cell and side chain modelled, SPICE references. The tube amplifier and transformers are "not yet". `quality` is row 1. No other finding. |
| AS-436 (`varimu`) | Works. Measured: -7.2 dB jump on insert. `quality` has no control on the panel and is row 1. The iron is a simple flux stage, not the library's hysteresis core (header). No mid/side (lateral/vertical) operation, which is what the class is used for in mastering. |
| AS Bus Compressor (`mixbus`) | Works. `quality` has no control on the panel (so the colour stage can never be oversampled from the editor) and is row 1. `sag` acts only inside the colour stage: with `colour` at 0 (the default) it does nothing. No external key. Attack and release are continuous; the classic positions are not marked. |
| AS Tube EQ (`passiveeq`) | Program section only: low boost and cut (20/30/60/100 Hz), high boost with bandwidth (3-16 kHz), high cut (5/10/20 kHz), iron. **Measured (audit row 1): `lf_freq`, `hf_freq`, `hf_atten_freq` do nothing while playing.** Cause, source: the `pick()` helper marks them `reconfigures` (`passiveeq.cpp:30`), so the base never calls `on_param` for them (`processor_base.cpp:115`) although the processor retunes live when asked. Three of the four selectors on the panel are dead until a reload: reason enough for it to be unused. `iron` (and so `drive`) is also row 1, correctly: it allocates. No mid section. No tube stage despite the name. |

Shared: the re-activation of `reconfigures` parameters is BACKLOG N1 (audit
row 1). It is not planned again here; slices below that add or expose such a
parameter say so.

## 0.3 What the studio units publicly do (sources at the end)

- **Split-band, relative de-esser** [S1]: a two-pole crossover from 800 Hz
  to 8 kHz; the detector compares, in dB, the high band with the full-band
  signal, so de-essing is the same over a 60 dB range of input level with no
  threshold to set. Two controls: Frequency and Range (0 to 20 dB of maximum
  attenuation). Two modes: reduce the whole signal, or the high band only.
- **Program passive EQ** [S2]: low shelf boost and attenuation at
  20/30/60/100 Hz (about 13.5 dB up, 17.5 dB down), usable together; high
  peak boost at 3/4/5/8/10/12/16 kHz up to 18 dB with a bandwidth control;
  high shelf attenuation at 5/10/20 kHz to about 16 dB. Ours matches this
  layout already.
- **Midrange passive EQ** [S3]: three sections, peak / dip / peak. Low peak
  200 Hz to 1 kHz (commonly listed 200, 300, 500, 700, 1000), up to 10 dB.
  Dip 200 Hz to 7 kHz (commonly 200, 300, 500, 700, 1k, 1.5k, 2k, 3k, 4k,
  5k, 7k), up to 10 dB. High peak 1.5/2/3/4/5 kHz, 8 to 10 dB depending on
  the source. The exact low-peak steps and the high-peak maximum were not
  confirmed from a manual: unverified.
- **VCA bus compressor** [S4]: attack 0.1/0.3/1/3/10/30 ms; release
  0.1/0.3/0.6/1.2 s and Auto (depends on how long the peak lasted); ratios
  2/4/10 (the 10 was not confirmed in the pages read).
- **Expander-gate** [S5]: attack 10 us to 1 s, hold 2 ms to 2 s, decay 2 ms
  to 4 s, key high- and low-pass filters with key listen, gate or duck.
- FET limiter, optical leveller and variable-mu: the figures are already in
  the processors' headers and `brain/research/native-plugin-suite.md`
  sections 1.4-1.6; not repeated.

Boundary (ADR-0004, ADR-0011 section 5): published controls, ranges and
schematics only. No null, fit or capture against any plugin or unit we do
not own. Our names, our lettering.

## 1. Goal and user experience  (architect)

1. **AS De-esser**: insert on a vocal; with nothing touched the esses drop
   and the vowels do not, at any track level. Two knobs matter: FREQUENCY
   and RANGE; SENSITIVITY trims. A bar shows the sibilance level against
   the trigger point. LISTEN has two positions: the key, and what is being
   removed. Old sessions sound exactly as they did.
2. **Compressors and gate**: no level jump on insert; every control on a
   panel does something in the mode shown, or is greyed; the reduction
   meter is right in stereo; the gate keeps the front of the hit
   (look-ahead) and shows open / hold / closed.
3. **AS Tube EQ**: one window, two racks one over the other: PROGRAM (the
   ends) and MID (peak / dip / peak), each with its IN switch, one response
   curve for both. The frequency selectors work while playing. A session
   saved before this loads with MID flat and sounds identical.
4. A written answer on the mastering pieces still missing (section 5.6).

Out of scope: BACKLOG N1 itself; the AS-2A tube output stage on the owner's
own circuit (its own item); anything in `native-mastering-v2.md`; presets
named after units, engineers or artists.

Acceptance: section 7.

## 2. Design  (visual-designer)

- De-esser panel, same blue-grey 2U: big FREQUENCY, SENSITIVITY, RANGE;
  small RELEASE, OUTPUT; switches SPLIT / BAND / WIDE, REL / ABS, LISTEN
  (OFF / KEY / S); a horizontal "S" bar (detector level, trigger mark) over
  the reduction meter. Ratio, knee, attack, width and link leave the panel
  for the generic list beside it (`FaceplateView.qml`).
- AS Tube EQ: `FaceplateAurea.qml` grows a second unit under the first, same
  paint and knobs: LOW PEAK (freq selector + boost), DIP (selector +
  attenuation), HIGH PEAK (selector + boost), IN. Lettering "AS Tube EQ"
  once, PROGRAM and MID as section names.
- Gate: a three-lamp state (closed / hold / open); controls of the other
  mode greyed. Bus compressor and AS-436: a QUALITY selector; bus compressor
  attack and release ticks at the classic positions; SAG greyed at COLOUR 0.

Deliverables / paths: specs in `docs/plugins/faceplates/` (skill
`faceplate-design`); no committed screenshots.
Acceptance: every parameter of the eight processors is on its panel or in
the generic list; no control is live-looking while inert (a headless scene
test per panel asserts the enabled state per mode).

## 3. Contracts and integrations  (architect + owner engineer)

No wire, protocol or session-format change. Parameter tables are append-only
(ids, indices, URIs and UIDs do not move):

| Processor | Appended parameters (absent value for old states) |
|---|---|
| `deesser` | `detect` {absolute, relative} (def relative, absent absolute); `sensitivity` dB -30..0 (def -10); `listen_removed` toggle; `mode` gains a third choice `split` (def split for a new instance; a saved state keeps its value) |
| `gate` | `lookahead` {0, 2, 5 ms} (reconfigures, def 0, absent 0); `mode` gains `duck` |
| `varimu` | `stereo_mode` {L/R, M/S} (def and absent L/R) |
| `compressor` | `key_listen` toggle |
| `passiveeq` | `mid_in` (def on), `mid_lo_boost` 0..10 dB, `mid_lo_freq` (5), `mid_dip` 0..10 dB, `mid_dip_freq` (11), `mid_hi_boost` 0..10 dB, `mid_hi_freq` (5); all gains default and absent 0 |

New meter slots (ui_hints, ADR-0272): de-esser slot 3 "sibilance level";
gate slot 3 "state". `state_version` of each changed processor goes 1 -> 2,
bumped together with `descriptor.json` and the `.ttl`.

One ADR for the two design decisions (relative split-band detection with a
matched shelf; the mid network as part of `org.sonora.passiveeq`). It
travels with the code.
Reserved numbers: ADR to be reserved by the coordinator; no protocol, no format.
Acceptance: a state written by today's build loads in the new one and the
existing golden files pass unchanged (`golden_abs` 1e-6, no regeneration)
for `deesser`, `gate`, `varimu`, `compressor`, `passiveeq`.

## 4. DAW core  (rt-engineer)

N/A - no engine change. The gate's `lookahead`, like every `reconfigures`
parameter, only becomes live with BACKLOG N1 (rt-engineer, separate item).

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)

All neutral C++17, zero allocation in `process`, sized in `prepare`,
`noexcept SONORA_RT`. CPU class A for all (20 us p99.9) unless stated.

### 5.1 De-esser redo (`plugins/native/deesser`)

- **Relative detection** (`detect` = relative): per channel, the level of
  the band above FREQUENCY (two-pole matched high-pass, Vicanek 2016) minus
  the full-band level, both mean-square over the same window, in dB. The
  gain computer runs on that difference against `sensitivity`. A level floor
  (full band under -70 dBFS) holds the reduction at zero so noise does not
  trigger it. Principle as published for the split-band unit [S1]; our own
  filters and constants.
- **Split** (`mode` = split): the reduction drives a matched **high shelf**
  at FREQUENCY, redesigned per 16-sample block as the bell is today. Zero
  reduction is the identity and there is no latency, the same argument the
  header makes for the bell against a crossover. Band and Wide stay.
- **Absolute** detection stays for old sessions and the planners; the panel
  shows SENSITIVITY in relative and THRESHOLD in absolute, in the same place.
- `listen_removed`: output is input minus processed (before the output trim).
- Meters: reduction is the larger of the channels; slot 3 is the detector's
  level relative to the trigger point, in dB.
- Wide mode: detector window lengthened or the gain smoothed until the
  measured distortion meets the bar of section 7; first measure today's.
- Follow-up, not in this PR: the vocal planner moves to relative detection.

### 5.2 Gate (`plugins/native/gate`)

Look-ahead (delay line sized for 5 ms at `prepare`, latency reported
exactly, bypass compensated); duck mode (attenuates while the key is above
the threshold, same detector); state meter; reduction meter over both
channels. The inert-by-mode controls are a panel matter (section 6).

### 5.3 Compressors

- All: defaults that do not change loudness on insert; reduction meter over
  both channels where it reads one (`compressor`; `fet` and `opto` already
  take the larger).
- `compressor`: key listen.
- `fet`: decide the release tail and the all-buttons ratio with a SPICE
  **transient** of the published schematic added to `tests/spice` (today's
  references are steady-state). If SPICE disagrees with the model, fix the
  model, test first; if it agrees, the header's "unverified" becomes
  "verified against SPICE" and nothing changes. Output-stage colour: use
  `common/dsp` `OutputStage` behind a new `iron` amount, default and absent
  0.
- `varimu`: M/S operation (encode, two cells, decode; link applies to M and
  S); iron moved to the library's hysteresis core only if its CPU stays in
  class and the golden change is recorded (deliberate regeneration, report
  before and after).
- `mixbus`: nothing in the DSP; panel only. An external key is not added
  (default answer, section 12).

### 5.4 AS Tube EQ, both racks (`plugins/native/passiveeq`)

- Fix first, test first: `lf_freq`, `hf_freq`, `hf_atten_freq` lose
  `reconfigures`; they already retune through the ramped SVF without a
  click. Regression test: the selector changed during `process` changes the
  response within one control block. `iron` stays a reconfiguration.
- **Mid section**, after the program network and before the iron: three
  matched second-order sections (peak, dip, peak) with the frequency lists
  of section 3 and our own bandwidths, written beside the existing
  constants in `passiveeq.h`. A section whose gain is 0 and not moving is
  skipped, not run at 0 dB, so old sessions stay within the golden bar.
  `mid_in` off skips all three (smoothed over a block).
- Reference: a SPICE run of the published passive mid network if the
  researcher clears a published schematic; until then the bar is the
  design against its analog prototype, as for the program section.
- The response model (`passiveeq_response.cpp`) draws both sections;
  curve slot 1 follows the section being turned.
- Source split: `passiveeq.cpp` is 240 lines; the mid section goes in
  `src/mid_section.{h,cpp}`.
- A tube make-up stage (the library has `valve_stage.h`) is a follow-up
  with its own CPU measurement, not this item.

### 5.5 Measurement first (slice A0)

Before any change, `sonora-dsp-measure` scenarios for: a synthetic voice
(200 Hz harmonic tone through three formants, with 5-9 kHz noise bursts as
esses) at four levels; default-insert loudness change; gate onset loss;
`fet` release steps. Today's figures go in the PR as the "before".

### 5.6 Mastering pieces still missing (answer; nothing built here)

`native-mastering-v2.md` covers the adaptive master (low-end leveller, hit
weight, resonance tamer, multiband dynamics, width, clip and two-band
limiter, A/B, delta, mono and phone check) and names dither, codec preview
and album sequencing as its follow-ups. Beyond it, from the source:

| Missing | Why | Proposed item |
|---|---|---|
| Mid/side and linear-phase operation in AS EQ (it has neither; source: one `mode` choice, no M/S parameter) | The manual mastering EQ move: lows on mid, air on side | `native.eq.ms_linear` |
| A dynamic EQ for tracks and buses (bells that move with level) | v2 has one inside the master only | `native.dynamic_eq` |
| Variable-mu in M/S | section 5.3, in this plan | here |
| The two passive racks as one EQ | section 5.4, in this plan | here |
| A reference-track player in the monitor path, loudness matched | v2's A/B compares only with its own input | `ui.reference_ab` |
| A spectrum analyser with a reference overlay | not found in `ui/qt` (only response views); unverified on screen | `ui.spectrum_analyser` |
| Release formats: album assembly, track IDs and codes, DDP | v2 follow-up, restated for completeness | after v2 |

Dither exists in the bounce (`engine/control/src/bounce_sink.cpp`); a
goniometer and loudness monitor exist (`ui/qt/src/loudness/`).

Deliverables / paths: `plugins/native/{deesser,gate,compressor,fet,varimu,passiveeq}/{include,src,tests}`,
their `quality.json`, `plugins/native/measure/src/` scenarios,
`docs/plugins/help/{deesser,gate,compressor,fet,varimu,mixbus,passiveeq}.json`.
Acceptance: section 7.

## 6. UI  (ui-engineer)

`ui/qt/src/plugin_face_racks.cpp` (de-esser, gate, compressor),
`plugin_face_racks_rest.cpp` (bus compressor), `plugin_face_racks_more.cpp`
(AS-436), `ui/qt/qml/FaceplateAurea.qml`, `FaceplateTalon.qml`, and
`plugin_faceplate.cpp` (the `aurea` required keys gain the mid keys). The
rack table gains a per-control "enabled when" rule (parameter, value) used
by the gate modes, SAG and the de-esser's SENSITIVITY/THRESHOLD swap. Until
N1 lands, a `reconfigures` control shows "applies on reload".
Acceptance: section 2's; scenes `mix_face_sibila.cpp`, `mix_face_aurea.cpp`
updated; headless tests pass.

## 7. Tests  (tester)

Suites stay `native_*`, reachable from `sonora_portable`, under 60 s with
`SONORA_DSP_QUICK=1`, at 44.1, 48 and 96 kHz. Each new test is run once
against the old code and must fail there.

De-esser (new instance defaults unless said):
1. Level independence: the synthetic voice at -6, -18, -30, -42 dBFS: mean
   reduction on the esses within +-1 dB across the four levels, and at
   least 5 dB; on the vowels under 0.5 dB.
2. Split shape: at 10 dB of reduction, the cut at 1.5x FREQUENCY and at
   16 kHz is 10 +-1.5 dB; at FREQUENCY/2 under 1 dB.
3. Identity under 0.01 dB with no reduction; latency 0 measured = reported.
4. `listen_removed` + output = input, residual under -100 dB (output trim 0).
5. Wide mode: a 1 kHz tone under a sustained ess, distortion products of the
   tone under -60 dBc (today's figure reported first).
6. Old state: version-1 state, golden files unchanged.
7. Zipper on the new parameters under -60 dBFS; CPU inside class A.

Gate: 8. onset loss on a 0.1 ms rise burst with 2 ms look-ahead under
0.1 dB (today's figure first); 9. measured latency = reported at each
look-ahead and rate, bypass nulls; 10. duck: attenuation equals range while
the key is over the threshold, within 0.5 dB.

Compressors: 11. loudness change on insert at the defaults, -18 dBFS RMS
pink noise, within +-1.5 dB for `compressor`, `fet`, `varimu`, `opto`,
`mixbus`; 12. a right-only burst reads on the reduction meter (link 0);
13. `fet` release and all-buttons against the SPICE transient within 20 %
and 1 dB; 14. `varimu` M/S: a pure side signal is reduced and a pure mid
signal under the threshold is not (0.1 dB); L/R state unchanged, goldens
unchanged.

AS Tube EQ: 15. each of the three selectors changed while processing moves
the response (fails today); 16. mid sections against their prototypes
within 0.3 dB to a third of the rate, every frequency step; 17. all mid
gains 0, or `mid_in` off: existing goldens unchanged and response flat
within 0.02 dB; 18. zipper on the three mid gains; 19. CPU class A with
both racks and iron on.

Deliverables / paths: `plugins/native/<name>/tests/` (one file per
behaviour area: `suite_relative.cpp`, `suite_mid.cpp`...), `ui/qt/tests/`.
`tools/local-ci.sh --dry-run`: not run (study only; no build allowed).
Acceptance: the 19 criteria, numbers reported with machine and settings.

## 8. QA  (tester)

- Owner's lead vocal: de-esser inserted, untouched; then FREQUENCY and RANGE
  only. Quiet verse and loud chorus de-essed alike.
- Kick, snare and bass through AS Tube EQ with both racks; a session saved
  before the change reopened and bounced: null against the old bounce.
- Each compressor inserted on a drum bus: no jump; gate on a tom track with
  look-ahead: attack intact.

## 9. Quality checks

RTSan on every changed `process`; rt-safety-auditor on the de-esser, gate
look-ahead, `varimu` M/S and the mid section; code-reviewer on each diff;
CPU class per processor reported; golden regeneration only where section 5
says so, with before and after reports; files under about 500 lines; help
JSON updated in `docs/plugins/help` and the site copies.

## 10. Code standards

`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`, `design-faceplates.md`; ADR-0004, ADR-0008,
ADR-0011 (sections 1.5, 3.2, 3.5, 5).

## 11. Dependencies and order

Three backlog items, each one PR on base `main`, complete end to end:
`native.deesser_redo`, `native.tube_eq_two_racks`, `native.dynamics_fixes`.
They touch different processors and may run in parallel; A0 goes first
inside each.

| Slice | Agent | Difficulty (S/M/L) | Risk (low/med/high) | Tier (haiku/sonnet/opus) | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| A0 measure scenarios, "before" figures | dsp-engineer | M | low | sonnet | `feat/dyn-measure` | `origin/main` | `plugins/native/measure` |
| S1 de-esser: relative detection, split shelf, listen removed, meters, ADR | dsp-engineer | M | med | sonnet | `feat/deesser-dsp` | A0 | `plugins/native/deesser` |
| S2 de-esser panel, S bar, help | ui-engineer + visual-designer | M | med | sonnet | `feat/deesser-ui` | S1 table | `ui/qt/src/plugin_face_racks.cpp`, help |
| T1 Tube EQ: selectors live (test first) | dsp-engineer | S | med | sonnet | `feat/tubeeq-live` | `origin/main` | `plugins/native/passiveeq` |
| T2 Tube EQ: mid section, response, tests | dsp-engineer | M | med | sonnet | `feat/tubeeq-mid` | T1 | `plugins/native/passiveeq` |
| T3 Tube EQ: two-rack faceplate, help | ui-engineer + visual-designer | M | med | sonnet | `feat/tubeeq-ui` | T2 table | `FaceplateAurea.qml`, `plugin_faceplate.cpp` |
| T4 provenance of a published mid-network schematic | researcher | S | low | haiku | none | - | `brain/research` |
| G1 gate: look-ahead, duck, state meter | dsp-engineer | M | med | sonnet | `feat/gate-dsp` | A0 | `plugins/native/gate` |
| K1 defaults, meters, key listen, `varimu` M/S | dsp-engineer | M | med | sonnet | `feat/comp-dsp` | A0 | `compressor`, `varimu`, `fet`, `opto`, `mixbus` |
| K2 `fet` SPICE transient, release and all-buttons, iron | dsp-engineer | L | med | sonnet | `feat/fet-release` | A0 | `plugins/native/fet` |
| U1 panels: enabled-when rule, quality selectors, ticks, state lamps | ui-engineer | M | med | sonnet | `feat/dyn-ui` | G1, K1 tables | `ui/qt/src/plugin_face_racks*.cpp`, `FaceplateTalon.qml` |

Integrator: one per item, named by the lead.
Single PR title (per item): "AS De-esser: relative split-band detection" /
"AS Tube EQ: program and mid racks in one unit" / "Dynamics: gate
look-ahead, insert levels, meters, AS-1176 release".

## 12. Risks and open questions

| Question | Recommended default |
|---|---|
| Does the redo replace the old de-esser behaviour? | No: same id; new instances open in relative + split; old states keep absolute + band. |
| De-esser look-ahead | None: it stays zero latency for tracking. Revisit only if criterion 1 fails on the onset. |
| Mid section frequency lists and maxima unconfirmed from a manual | Use the lists of section 0.3 and 10 dB on all three; they are ours once chosen. T4 only decides whether SPICE is the reference. |
| Mid network bandwidths | Our constants, broad (Q near 1), fixed per section; documented in the header. |
| One plugin or two for the tube EQ | One (`org.sonora.passiveeq`), as the owner asked; no separate mid plugin. |
| Tube stage in AS Tube EQ | Follow-up after its CPU is measured; iron stays the only colour now. |
| `fet` SPICE confirms the slow tail | Keep the circuit; add nothing fake. Say so in the help text. |
| `fet` default quality (Eco aliases in heavy limiting) | Stays Eco until N1 makes Quality switchable live; the panel names the trade. |
| Changing defaults breaks goldens | Goldens use explicit settings; if one relies on a default, regenerate it deliberately with the report. |
| External key on the bus compressor | Not added; AS Compressor has it. |
| Gate look-ahead needs N1 to switch live | Ship it as "applies on reload"; N1 is its own item. |
| AS-2A tube stage on the owner's circuit | Separate item; not started here. |
| Owner hardware or SPICE for the opto and vari-mu | None asked now; their suites stand. |

## 13. Done =
- [ ] contract PR merged (N/A: tables are appended inside each item's PR)
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines

## Sources

- [S1] Split-band de-esser manuals and spec pages:
  https://www.manualslib.com/manual/586761/Dbx-902.html ,
  https://www.barryrudolph.com/recall/manuals/dbx520.pdf ,
  https://gearspace.com/gear/dbx-902.483/
- [S2] Program passive EQ manual and reviews:
  https://www.manualslib.com/manual/1402888/Pultec-Eqp-1a.html ,
  https://www.soundonsound.com/reviews/pulse-techniques-eqp-1a ,
  https://www.sweetwater.com/insync/pultec-shootout-with-sound-samples/
- [S3] Midrange passive EQ: https://mixdownmag.com.au/features/gear-icons-pultec-eq/ ,
  https://equipboard.com/items/pultec-meq-5 ,
  https://www.bhphotovideo.com/c/product/1959739-REG/pultec_meq_5_midrange_eq_with_tube.html
- [S4] VCA bus compressor guides:
  https://www.solidstatelogic.com/assets/uploads/downloads/SSL_500_Series_G_Comp_Module_User_Guide.pdf ,
  https://help.uaudio.com/hc/en-us/articles/30847649785748-SSL-4000-G-Bus-Compressor-Manual
- [S5] Expander-gate manual: https://vintageking.com/cdn/shop/files/drawmer-ds201-manual.pdf ,
  https://www.soundonsound.com/techniques/drawmer-ds201-dual-gate-tips
- Giannoulis, Massberg, Reiss, JAES 60(6), 2012; Vicanek, "Matched Second
  Order Digital Filters", 2016; Reiss and McPherson, *Audio Effects*, 2014.

## Not verified

Nothing was built or measured for this plan. The search results were read
as summaries; the manuals themselves were not opened. Panels were read from
source, not seen on screen. The low-peak steps and the high-peak maximum of
the midrange unit, the 10:1 bus ratio and the gate's 80 dB range were not
confirmed. Whether a spectrum analyser exists in the UI was checked by grep
only.

## Corrections from measurement (2026-12-27)

Source: `planning/reviews/2026-12-27-usability-dynamics.md` (installed build
g6482701d4 of 2026-12-24, 48 kHz, the owner's stems as copies, a synthetic
voice). The architect folds these into the sections above before sign-off;
until then, where they disagree with sections 0 and 5, these are the
measured ones. Part of slice A0's "before" is therefore already taken.

Claims of section 0 against the measurement:

| Claim | Result |
|---|---|
| D1 absolute threshold | Confirmed: the same voice at -10 / -20 / -30 / -40 dBFS gets 7.2 / 5.0 / 0.7 / 0 dB on the "s". |
| D2 narrow bell | Confirmed: -11.4 dB at 6-7 kHz, -4.5 dB at 9.5-11 kHz. |
| D4 listen | Confirmed. |
| D6 wide-mode distortion | **Not supported**: products at -57 dB re a 500 Hz tone at the defaults, -49 dB at the fastest times. Drop it as a reason; the measured fault of wide mode is that the vowels duck 6.6 dB at the defaults. |
| D7, GR meter channel 0 | Not measurable from the bundle (meters are not ports); still source only. |
| Gate: per-mode dead controls | Confirmed. |
| Gate: look-ahead needed | **Weaker than written**: at 0.5 ms attack the first millisecond loses 3.5-6.5 dB but the 10 ms peak loses 0.0 dB median, 1.9 dB worst. Make it optional, after the items below. |
| Compressor -5.1 dB, fet -4.4, varimu -7.2 on insert | Confirmed on noise; **worse on the stems**: compressor -7.7 dB (kick), fet -10.3 (kick) and -7.0 (snare), varimu -11.4 (kick) and -9.2 (snare). AS-2A also jumps: -5.4 (kick), -2.5 (voice). |
| fet release, 0.36 s to half at the fastest | **Worse**: 63 % recovery in 0.54-0.93 s at the fastest (59 ms on the knob), 1.3 s at the default 250 ms, 3.3 s at the slowest; about ten times the knob throughout. Attack has a slow second stage: 90 % in 20-580 ms. |
| fet all-buttons about 3.6:1 | Confirmed (about 3:1, threshold 13 dB lower). |
| fet eco aliasing -34 dBc | Measured -68 dBc (5 kHz tone, fast limiting, input +12); the plan's case was not reproduced. |
| mixbus `sag` only inside colour | **Stronger**: inaudible in every setting (-77 dB re signal with colour 50, -102 dB with oversampling). Remove it from the panel. |
| mixbus `quality` should be on the panel | **Withdraw**: on against off is -91.7 against -94 dBc of aliasing. Same for AS-2A (-132 dBc in every mode): take `quality` off its panel. |
| Tube EQ selectors dead live | Confirmed (-217 dB). |

What the study missed (each needs a line in section 5 and a test in 7):

1. **AS Tube EQ, default 20 Hz**: LOW BOOST at maximum is +7.0 dB at 20 Hz and
   +0.8 dB at 60 Hz, so with the dead selector at its default the knob is
   inaudible on kick and bass. Default to 60 Hz (S); check each position's
   corner against the published curves (M). LOW ATTEN printed 16 cuts 11.2 dB.
2. **AS Limiter, default look-ahead 0**: 3 % distortion on a 100 Hz tone 5 dB
   into limiting, 13 % at release 5 ms, true peak -0.79 / -0.57 dBTP for a -1
   ceiling; clean (-137 dBc, -1.05 dBTP) only with look-ahead, which needs a
   reload. Default look-ahead and true peak on (S), programme-dependent
   release (M). Not in this plan's scope today; add it or open its own item.
3. **Gate closes late**: with hold 0 the gain starts to fall 39-49 ms after a
   -10 dBFS tone stops, whatever the release knob says (detector release).
   Fix with a test first (S).
4. **EXT KEY with a silent key**: the gate mutes the track; the compressor,
   AS-1176, AS-2A and AS-436 stop compressing. Fall back to the internal
   detector, or draw the switch only with a route (S-M). What the application
   feeds an unrouted key is unverified.
5. **AUTO make-up** (compressor, multiband) is a fixed gain: +4.1 to +5.6 dB
   RMS on the stems, snare peak to +6.5 dBFS; multiband +4.4 LU with no band
   compressing. Level-match from the measured reduction (M).
6. **Attack scales**: compressor, multiband and the mastering compressor
   measure 1.5x the knob, the bus compressor 2.2x; release is exact (S each).
7. **AS-436 reduces at every level** at the defaults (-0.7 dB at -30 dBFS):
   default threshold near -8 (S).
8. **AS-2A**: PEAK REDUCTION at 40 or less does nothing on any stem; rescale (S).
9. **AS Multiband**: the panel table has the meter off, so its four band
   reduction meters are never drawn; the band-4 column is drawn and dead in
   3-band mode (M + S). Its DSP does the low-end levelling the owner asks for
   (range below 150 Hz 16.7 -> 11.3 dB, rest unchanged), so it is a base for
   the mastering low stage in 5.6.
10. **AS Mastering**: declares no meters; AUTO LEVEL rides for about 15 s
    from the start of every playback or bounce; drive at full saturation
    drops the mix 4.4 LU. Verdict: remove once `native-mastering-v2` ships.
11. **Read-outs** (source): log-taper knobs are printed 0 to 10 and show their
    value only in the tooltip, so no FREQUENCY, ATTACK, RELEASE or RATIO on
    these panels shows a unit. One change for all rack panels (M); section 6
    should carry it.
12. De-esser details for 5.1: attack under 0.5 ms does nothing (RMS window),
    `knee` is inaudible (-50 dB re signal), cymbals trigger the default
    (overheads over 1 dB for 75 % of the time).

Already on open branches (unbuilt, unmeasured): live reconfiguration
(`origin/feat/live-reconfigure`) covers the Tube EQ selectors and every
`quality`, look-ahead, crossover and latency parameter; the limiter's TRUE
PEAK is drawn only with look-ahead (`origin/fix/dead-controls-removed`);
#1387 on main renames the AS Mastering tone columns. The `pick()` change of
5.4 is unnecessary if live reconfiguration lands first.
