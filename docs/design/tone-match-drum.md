# Tone Match Drum - window and plugin visual spec (kick and snare)

Plans: `planning/plans/ai.tone_match_drums_neural.md` (sections 0, 1.3, 1.4,
2, 6, 11 slice D3) and its base `planning/plans/ai.tone_match_drums.md`
(section 1 and the metric table of section 1).
Decisions: ADR-0311 (drum classes, reserved, not on main yet), ADR-0325, ADR-0326,
ADR-0327 (reserved, headers come with slice D0), ADR-0323 and ADR-0324 (neural
asset and fit method, on main), ADR-0309 (native-chain search, on main),
ADR-0304 (insert panel, on main), ADR-0066 (models: licence, no silent
fallback).
Base visual spec: `docs/design/tone-match.md` (guitar window). This document
uses its section numbers where it says "as tone-match section N"; it does not
repeat what is identical.
Companion: `docs/design/tone-match-neural.md` (not on main when this was written;
another designer is writing it). For the guitar Timbre card that document wins;
for drums, this one does. Reconcile at review.
Rules: `.claude/rules/design-faceplates.md`, skill `faceplate-design`.

Text only: no image is committed (owner, 2026-11-13). Everything here is an
original drawing: no photo, screenshot, icon or font file is added, so there is
no new licence to note. Fonts are the theme's own (`Theme.fontFamily`).
Sizes are px at 1x; 1 dp = 1 px at 1x.

The unit is **Tone Match Drum**. No brand, product, model, artist or song name
appears in any string, tooltip, example or file name in this spec. A drum stem
model's name is shown only as its manifest's display name, verbatim, as the
reference file name is echoed in tone-match section 5.1; it is never written
here, parsed or matched against a list.

## 0. What the window promises (help text, shown on Help)

> Tone Match Drum matches the kick or the snare of this track to a reference
> drum. It works with the drum's own processing (Shape), an optional fitted
> timbre model (Timbre), and reports what the stages cannot reach. It does not
> reproduce the room, overheads, bleed from other drums, the mix bus, the drum
> or its head, or tuning beyond what the stages reach. A reference taken from a
> mixed song is an approximation, and the window says so. Nothing is hidden:
> every value of the proposed stages is a normal parameter you can edit.

## 1. Layout

Window: default 760 x 920, minimum 680 x 760, resizable. Side padding
`Theme.space3` (12). The reference block, the mode and isolation rows and the
footer are fixed; the report and stages area scrolls vertically when the window
is short. Vertical rhythm as tone-match section 1.

```
+----------------------------------------------------------------------------+
| Tone Match Drum  -  Kick                                       [?]  [x]    |  header 36
+----------------------------------------------------------------------------+
| REFERENCE  my-reference-file.wav                  [Choose file...]         |  row 20
| [waveform well 736 x 96: min/max line; numbered ticks = used clean hits;   |
|  small grey ticks = onsets excluded as not clean]                           |  96
|            [=====region 20.0 s=====]                                        |
| Region 20.0 s  (5.0 to 30.0 s)     [Suggest 20 s] [Use region]              |  row 24
| CLASS    [ Kick ][ Snare ]          SOURCE  your track, 20.0 s  [Use selection] | row 28
| MODE     [ C  Exact capture ][ S  Isolated stem ][ M  Mixed song ]          |  row 40
|          [x] This is a mix                 Detected: isolated stem          |  row 24
| ISOLATION  (o) Drum stem model   ( ) HPSS (local)   [NC model]              |  row 24
|   HPSS (local) limits the level to Approximate.      Used: HPSS (local)     |  row 16
| HITS   [x 1 0.42 s >] [x 2 ...] ... 8 chips             8 used of 14 clean  |  row 24
| Ready. Match runs offline; no network.                                      |  row 16
+----------------------------------------------------------------------------+
| PROGRESS  Fitting Shape, step 2 of 4  [=========-----------]  [Stop]        |  row 24
| [x] Stop when good enough                                                   |  row 24
| FEATURES        TIER Matched (S)                                            |  row 20
| Feature        Meter                   Value    Target   Tol     Verdict    |  header 16
| Attack         [###|------------]      1.2 ms   1.0 ms   0.5 ms  WITHIN     |  row 40
|   residual note line                                                        |  16
| Body level     [##|-------------]      -0.4 dB  0.0 dB   1.5 dB  WITHIN     |
| Sub            [########|-----]       +3.1 dB  0.0 dB   1.5 dB  BEYOND     |
| Click / wires  ...                                                          |
| Ring           (snare only)                                                 |
| Decay          ...                                                          |
| Spectrum       ...                                                          |
| Saturation     ...                                                          |
| Body pitch     RESIDUAL  +9 Hz (+17 %)  Only Voice can reach it. Voice off. |  row 40
+----------------------------------------------------------------------------+
| STAGES                                                                      |  title 20
| SHAPE   [Gate][EQ pre][Transient][Compressor][Saturator][EQ post]           |  cards 112
| TIMBRE  [Timbre: model name or "not fitted"]                                |  card 136 x 112
| VOICE   [ VOICE  pending owner decision ]   dashed, disabled, reserved      |  card 136 x 112
+----------------------------------------------------------------------------+
| [ Reference | Mine | Native chain ]  [ Hits | In context ]  Matched to ref -1.2 dB |  row 28
| Applied as one undo step ...              [Cancel] [Apply native chain] [Apply] |  row 32
+----------------------------------------------------------------------------+
```

The Voice card and its row are always drawn (section 5.3). Shape cards are
sections of one plugin, not separate inserts (section 5.1).

## 2. Parts and sizes

### 2.1 Header and help

| Part | Size (px) | Detail |
|---|---|---|
| Header | 736 x 36 | `Theme.panel`; title `Tone Match Drum` at `kTextTitle` (15), class after a dash (`kTextBody`, `textSecondary`) |
| Help button | 24 x 24 | opens section 0 in a popover; no modal |
| Close | 24 x 24 | same as Cancel (section 7.7) |

### 2.2 Reference block

| Part | Size (px) | Detail |
|---|---|---|
| Name row | 736 x 20 | label `REFERENCE` (`kTextOverline`, `textSecondary`); file name verbatim, middle-elided only when it does not fit, full name in tooltip |
| Drop zone | the whole block | a file dropped anywhere on the window loads it; empty state shows the hint in the well |
| Waveform well | 736 x 96 | `Theme.sunken`, 1 px `borderSubtle`, radius `kRadius` (4); min/max line per pixel column in `textSecondary`; no texture |
| Hit markers | on the well's top edge, 16 x 12 each | used hit: number `1` to `8` in a 16 x 12 chip, fill `raised`, 1 px `borderStrong`, text `text`; playing hit: fill `kAccent`, text `textOnAccent`; excluded onset: 1 px tick, `textTertiary`, no number |
| Region body | edge to edge of region | as tone-match section 2.2 (confirmed: `kSelectionFill` plus 1 px `kAccent`; suggested: dashed `borderStrong`) |
| Region handle | hit 24 x 96, line 2 px | as tone-match section 2.2 |
| Region readout | 240 x 16 | `Region 20.0 s  (5.0 to 30.0 s)`, `kTextSmall`, `textSecondary` |
| Suggest button | 96 x 24 | secondary; suggests the 20 s with most clean hits and least other energy (plan section 1.3 step 3) |
| Use region button | 96 x 24 | primary (`kAccent`, `textOnAccent`) |

### 2.3 Class, mode, isolation, hits

| Part | Size (px) | Detail |
|---|---|---|
| Class selector | 2 segments of 96 x 28 | Kick, Snare; section 3 row 7 |
| Source row | 736 x 28 | readout `SOURCE  your track, 20.0 s from 42.1 s`; button `Use timeline selection` 136 x 24 |
| Mode row | 3 segments of 184 x 40, gap 8 | section 3 row 8; each segment: line 1 the case letter and name (`kTextBody`), line 2 the expected tier (`kTextSmall`, `textSecondary`) |
| Mode checkbox | 16 x 16 + label | `This is a mix`; forces M and disables S and C |
| Detected line | 240 x 16 | `Detected: isolated stem` or `Detected: mixed song`; `kTextSmall`, `textSecondary` |
| Print zone | 736 x 24 | shown only in C: `PROCESSED PRINT  my-print.wav  [Choose file...]` (same rules as the reference) |
| Isolation row | 736 x 24 | segments `Drum stem model` (140 x 24) and `HPSS (local)` (140 x 24); `NC model` tag (section 2.6 of tone-match) |
| Isolation note | 736 x 16 | `kTextSmall`; `HPSS (local) limits the level to Approximate.` in `kCaution`; `Used: <backend>` after a run |
| Hit chips | 8 chips of 84 x 24, gap 8 (728 px) | each: checkbox 16 x 16 (used / excluded), label `1  0.42 s` (`kTextSmall`, tabular), play glyph 16 x 16; under 728 px the row scrolls sideways |
| Hit count | 200 x 16 | `8 used of 14 clean (min 4)`, `kTextSmall` |
| Status line | 736 x 16 | `kTextSmall`; carries the states of section 6 |

### 2.4 Report area

| Part | Size (px) | Detail |
|---|---|---|
| Progress row | 736 x 24 | label with phase and step (`Fitting Shape, step 2 of 4`), bar 360 x 8 `Theme.sunken` / `kAccent`, Stop 72 x 24 |
| Stop when good enough | 736 x 24 | checkbox 16 x 16 + label, default on |
| Tier line | 736 x 20 | `TIER` (`kTextOverline`) then the tier chip, 136 x 20: `Exact capture (C)`, `Matched (S)`, `Approximate (M)`, `Not reached`; tier chip outline `borderStrong`, text `text` (tiers are not verdict colours) |
| Column header | 736 x 16 | `Feature`, `Meter`, `Value`, `Target`, `Tol`, `Verdict` (`kTextOverline`) |
| Feature row | 736 x 40 | columns below; line 2 (16 px): the note, `kTextSmall`, one line, elided with tooltip |
| Feature columns | Feature 128 \| Meter min 200 \| Value 96 \| Target 96 \| Tol 64 \| Verdict 72; gaps 8 | sums to 696; the meter takes the rest; `kTextBody` for names, tabular numerals for numbers |
| Meter bar | min 200 x 10 | `Theme.sunken`; fill = distance / (2 x tolerance), capped at 100 %; tick at 1 x tolerance (1 px `text`); fill = verdict token |
| Verdict chip | 72 x 20, radius 4 | `WITHIN`, `CLOSE`, `BEYOND` (tone-match section 2.3) or `RESIDUAL` (section 4.2) |
| Group expand | 24 x 24 | chevron; opens the sub-rows of section 4.1, 24 px each |
| Body pitch row | 736 x 40 | section 4.2 |

### 2.5 Stage cards

| Part | Size (px) | Detail |
|---|---|---|
| Stage title | 736 x 20 | `SHAPE`, `TIMBRE`, `VOICE` (`kTextOverline`) with one line of stage text at the right |
| Shape card | 112 x 112, gap 8; six cards = 712 px | section 5.1; `raised`, 1 px `borderSubtle`; selected 1 px `kAccent` |
| Timbre card | 136 x 112 | section 5.2 |
| Voice card | 136 x 112 | section 5.3; dashed 1 px `borderStrong`, no fill (the ghost style of tone-match section 2.5) |

### 2.6 Footer

| Part | Size (px) | Detail |
|---|---|---|
| A/B toggle | 3 segments of 112 x 28, gap 8 | `Reference`, `Mine`, `Native chain`; selected `kAccent` fill, `textOnAccent` |
| Hits / In context | 2 segments of 80 x 28 | loop of the used hits, or the region in context |
| Gain readout | flexible, min 200 | `Matched to reference: -1.2 dB`; `kTextSmall`, `textSecondary`; `Matched to reference: 0.0 dB` when equal |
| Status text | flexible | the applied or error sentence of section 6 |
| Cancel | 88 x 32 | secondary (`raised`, `text`) |
| Apply native chain | 152 x 32 | secondary; the ADR-0311 route (section 7.8) |
| Apply | 104 x 32 | primary (`kAccent`, `textOnAccent`); disabled as section 6 says |
| Save preset | 120 x 32 | secondary; enabled only in `Applied` (`Save as Drum Tone preset`) |

## 3. Controls

Columns: control | parameter id (plugin parameter, CLI flag, or report key) |
range | unit | taper | size px at 1x | colour token. Ids marked **proposed**
are not in any plan or ADR yet; ADR-0325 owns the final ids and the plugin
engineer confirms them before the build.

| # | Control | Parameter id | Range | Unit | Taper | Size px | Colour token |
|---|---|---|---|---|---|---|---|
| 1 | Reference drop zone | file (WAV/BWF, what the analyzer reader opens) | file at least 5 s | - | - | 736 x 96 | `sunken`, `borderSubtle` |
| 2 | Region start | `--region S` (`region_start_s`) | 0 to (end - 5.0) | s, 0.1 | linear | handle 24 x 96 | `kSelectionFill`, `kAccent` |
| 3 | Region end | `--region E` (`region_end_s`) | (start + 5.0) to min(start + 30.0, length) | s, 0.1 | linear | handle 24 x 96 | as row 2 |
| 4 | Region length | derived (E - S) | 5.0 to 30.0 | s, 0.1 | - | readout 240 x 16 | `textSecondary` |
| 5 | Suggest 20 s | - (suggestion) | default length 20.0 | s | - | 96 x 24 | `raised`, `text` |
| 6 | Use region | - (confirms S and E) | - | - | - | 96 x 24 | `kAccent` |
| 7 | Class selector | `--class` (`class`) | `kick`, `snare` | enum | - | 2 x (96 x 28) | selected `kAccent`; not chosen `raised` |
| 8 | Mode (case) | **proposed** `--case capture\|isolated\|mix` (`case`) | C needs the print; S and M always; M forced by row 9 | enum | - | 3 x (184 x 40) | selected `kAccent`; disabled `textTertiary` |
| 9 | This is a mix | **proposed** `case = mix` | bool | - | - | 16 x 16 + label | `kAccent` when on |
| 10 | Print zone (C) | `--print` (`print_path`) | file at least 5 s, same hits | - | - | 736 x 24 | `sunken` |
| 11 | Source region | `--source S E` (**proposed**) | 5.0 to 30.0 | s, 0.1 | linear | readout 736 x 28 | `textSecondary` |
| 12 | Isolation: drum stem model | `--isolate ml` (plan) | enabled only with the model installed | enum | - | 140 x 24 | `raised`, `text`; unavailable `textTertiary` |
| 13 | Isolation: HPSS (local) | `--isolate hpss` (plan) | always enabled in M | enum | - | 140 x 24 | as row 12 |
| 14 | NC model tag | manifest licence (ADR-0066), `licence_nc` | shown when applicable | - | - | 56 x 16 | `kCaution` |
| 15 | Hit chip (used) | `hits[i].used` (**proposed**; report `hits_used`) | 8 chips, min 4 used | bool | - | 16 x 16 | `kAccent` when used |
| 16 | Hit play | preview of hit `i` (no report key) | 0.0 to hit length (400 ms kick, 300 ms snare) | s | - | 16 x 16 | `kAccent` |
| 17 | Match | runs `sonora-analyze tonematch-drum` (plan) | enabled per section 6 | - | - | 96 x 32 | `kAccent`, `textOnAccent` |
| 18 | Stop | cancels the child (exit 130) | visible while running | - | - | 72 x 24 | `raised`, `text` |
| 19 | Stop when good enough | **proposed** (plan default on) | bool | - | - | 16 x 16 + label | `kAccent` when on |
| 20 | Progress bar | `phase`, `step` / `steps` (plan JSON progress) | 0 to steps (4, or 5 with Voice) | count | linear | 360 x 8 | `sunken`, `kAccent` |
| 21 | Meter bar | `distance / (2 x tolerance)` | 0 to 100 % | % | linear | min 200 x 10 | verdict token |
| 22 | Verdict chip | `verdict` (`green`, `amber`, `red`) | WITHIN, CLOSE, BEYOND | word | - | 72 x 20 | verdict token |
| 23 | Residual chip | `residual` (**proposed**, see section 4.2) | RESIDUAL | word | - | 72 x 20 | `raised`, `textSecondary` |
| 24 | Shape stage cards | plugin sections (section 5.1) | per section 5.1 | - | - | 112 x 112 | `raised`, `borderSubtle` |
| 25 | Timbre card | model sha256 + `timbre_eco` (plan) | model present or not | - | - | 136 x 112 | `raised`, `borderSubtle` |
| 26 | Voice card | reserved (section 5.3) | disabled | - | - | 136 x 112 | `borderStrong` dashed |
| 27 | Reference / Mine / Native chain | preview only | enum | - | - | 112 x 28 each | `kAccent` selected |
| 28 | Hits / In context | preview only | enum | - | - | 80 x 28 each | `kAccent` selected |
| 29 | Gain readout | derived loudness difference, preview only | dB, 0.1 | dB | - | text | `textSecondary` |
| 30 | Cancel | - | - | - | - | 88 x 32 | `raised`, `text` |
| 31 | Apply native chain | ADR-0311 route | enabled per section 6 | - | - | 152 x 32 | `raised`, `text` |
| 32 | Apply | writes the plugin insert (section 7.8) | enabled per section 6 | - | - | 104 x 32 | `kAccent`, `textOnAccent` |
| 33 | Save preset | `Save as Drum Tone preset` (plan 1.3 step 8) | after Apply | - | - | 120 x 32 | `raised`, `text` |
| 34 | Help | - | - | - | - | 24 x 24 | `textSecondary` |

Minimum hit target 24 px everywhere; keyboard focus ring 1 px `kAccent`
outside the control.

Plugin controls on the Tone Match Drum insert (section 8 shows them in the
insert panel). They are the plan's section 1.3 step 7 list. Ids and ranges
are **proposed** until the ADR-0311 profile and the ADR-0325 state exist:

| Control | Parameter id (proposed) | Range | Unit | Taper | Size px | Colour token |
|---|---|---|---|---|---|---|
| Input | `input_db` | -24 to +24 | dB | linear | cell (ADR-0304) | `text` |
| Shape amount | `shape_amount` | 0 to 100 | % | linear | cell | `text` |
| Timbre eco switch | `timbre_eco` | off, on | bool | - | toggle | `text` |
| Voice blend | `voice_blend` | 0 to 100, default 0 | % | linear | no cell in the insert panel until D4 (sections 5.3, 8) | - |
| Aligned (lookahead) | `aligned` | off, on | bool | - | toggle; on shows `latency 1.5 ms` | `text` |
| Trim EQ bands 1 to 4 | `trim_bandN_freq` 20 to 20000 Hz (log), `trim_bandN_gain` -24 to +24 dB | as stated | Hz, dB | log (freq), linear (gain) | cells | `text`, `textSecondary` |
| Output | `output_db` | -24 to +12 | dB | linear | cell | `text` |
| Mix | `mix` | 0 to 100 | % | linear | cell | `text` |

Shape stage parameters are the plugin's own fixed DSP. Their ranges come from
the ADR-0311 profile (plan section 5, S4d list): gate `threshold`, `attack`,
`hold`, `release` (ids as on the gate plugin); transient `attack`, `sustain`;
compressor `threshold`, `ratio`, `attack`, `release`; EQ pre and post 4 bands
each, `bellN_freq` and `bellN_gain` as the guitar profile uses them; saturator
`drive`, `mode`. Units and tapers of these are not yet written in any profile:
dsp-engineer confirms them (section 12, question 6).

## 4. Report

### 4.1 Feature rows

Tolerances are the one-times tolerance of the verdict scale (within <= 1 x,
close <= 2 x, beyond above; as `verdict_for`, ADR-0309 section 2). Two columns:
`S / C` is the gate of the Isolated stem and Exact capture cases (plan section
1.2); `M` is the ADR-0311 starting tolerance for a mixed song. The window shows
the column of the case that is selected.

| Group (meter) | Sub-row (report key, shown when expanded) | Unit | Tol S / C | Tol M | Kick | Snare |
|---|---|---|---|---|---|---|
| Attack | rise 10-90 % (`attack.rise_ms`) | ms | 0.5 | 1.0 | yes | yes |
| Attack | prominence, peak vs 50 ms RMS (`attack.prominence_db`) | dB | 1.0 | 1.5 | yes | yes |
| Body | level rel. total, body mode (`body.level_db`) | dB | 1.5 | 2.0 | yes | yes |
| Sub | 30-60 Hz level rel. total (`sub.level_db`) | dB | 1.5 | 2.0 | yes | - |
| Click / wires | kick 2-6 kHz level (`click.level_db`) | dB | 1.5 | 2.0 | yes | - |
| Click / wires | snare 2-10 kHz noise level (`wires.level_db`) | dB | 1.5 | 2.0 | - | yes |
| Click / wires | snare noise flatness (`wires.flatness`) | 0 to 1 | 0.05 (proposed = M) | 0.05 | - | yes |
| Ring | 200 Hz-1 kHz peaks > 80 ms, level (`ring.level_db`) | dB | 1.5 (proposed) | 3.0 | - | yes |
| Decay | T-20 dB of the envelope (`decay.t20_pct`) | % | 10 (S), 5 (C) | 15 | yes | yes |
| Spectrum | 1/12-oct, 30 Hz-12 kHz, mean removed, RMS diff (`spectrum.rms_db`) | dB | 1.0 (S), 0.5 (C) | 1.5 | yes | yes |
| Saturation | crest of the hit (`saturation.crest_db`) | dB | 1.0 | 1.5 | yes | yes |
| Saturation | harmonics H2 and H3 rel. H1, max (`saturation.h23_db`) | dB | 2.0 | 3.0 | yes | yes |
| Waveform error | ESR on held-out 20 % of hits (`capture.esr`) | ratio | 0.03 (C only) | - | yes | yes |

Values in S/C and M are the plan's: S from plan section 1.2 (spectrum 1.0 dB,
attack 0.5 ms / 1.0 dB, body level 1.5 dB, sub 1.5 dB, click and wires 1.5 dB,
decay 10 %, crest 1.0 dB, H2/H3 2 dB, C's ESR 0.03 and spectrum 0.5 dB, T-20 5 %);
M from ADR-0311's table (plan `ai.tone_match_drums.md`, section 1). Ring level in
S/C and snare wire flatness in S are not in any plan; the proposed values are
marked and go to dsp-engineer.

The group row shows the worst of its sub-rows. Expanded, each sub-row shows
value, target and tolerance. `Target` is the reference's averaged hit measured
the same way; `Value` is the owner's hits through the proposal (the preview
side). Before a run both columns read `-`.

Rows that are not in the chosen class are not drawn: Sub and Click (kick),
Ring and Wires (snare).

### 4.2 Body pitch residual (f0 of the body) - Voice off

The body pitch (the tuning of the drum) is reported on its own row, below the
group rows, because the stages cannot change it.

| State | Row | Verdict chip | Note line |
|---|---|---|---|
| Voice off (now, and until D4 is decided) | `Body pitch` | `RESIDUAL`, text `textSecondary`, no fill, no meter bar (the well is dashed) | `reference 52 Hz, yours 61 Hz: +9 Hz (+17 %). Only the Voice stage can reach it.` |
| Voice on (only after D4 and the owner's yes) | `Body pitch` | `WITHIN` / `CLOSE` / `BEYOND` against 3 % (S/C) | the note line shows the blend % (section 5.3) |

Why `RESIDUAL` and not red: a residual is a known limit the stages cannot
reach; it is not a failure the owner can fix with the knobs. Colour is not used
for it, so it cannot be read as a result the chain failed. `residual` is a new
report flag: ADR-0325 must list it, or the report carries `residual: true` next
to the `f0` value. Plan section 7 asks for this row (honesty test: without Voice
f0 is reported as residual).

### 4.3 Tier rule

The tier is the lowest tier of the rows that are scored in the chosen case
(plan section 1.2). A row below its gate drops one tier and says why in its
note line, for example `Decay contaminated by room: bleed -12 dB. Tier drops to
Approximate.` Below the Approximate gate the tier is `Not reached`, and the
window keeps the better of the native chain and the proposal (the proposal
never claims a match it did not reach).

## 5. Chain

The chain is three bands, top to bottom in signal order: Shape (the plugin's
fixed DSP), Timbre (the optional fitted model), Voice (reserved). The bands are
the plugin's sections; the window does not show them as separate inserts.

### 5.1 Shape (six cards, 112 x 112)

Order as the ADR-0311 template (plan `ai.tone_match_drums.md`, section 1 step
5): `Gate`, `EQ pre`, `Transient`, `Compressor`, `Saturator`, `EQ post`. The
brief for this window listed one EQ; the plan has a pre and a post 4-band EQ,
so both are drawn. Each card:

| Part | Size (px) | Detail |
|---|---|---|
| Role line | 112 x 16 | `Gate`, `EQ pre`, `Transient`, `Compressor`, `Saturator`, `EQ post` (`kTextSmall`, `textSecondary`) |
| Name line | 112 x 20 | the stage's own name (`kTextBody`, `text`) |
| Readouts | 2 rows x 20 | the two most important values (below), tabular numerals, `kTextSmall` |
| Edited dot | 6 x 6 | top right; `kCaution` when a value changed after the match |

Readouts per card (the two that the report moves most): Gate `threshold`,
`release`; EQ pre and post the band with the largest gain and its frequency;
Transient `attack`, `sustain`; Compressor `threshold`, `ratio`; Saturator
`drive`, `mode`. A Shape card with no change from the baseline shows its
readouts in `textSecondary`.

A stage the proposal does not use (its value at the baseline's identity) is
drawn as the ghost card style (dashed `borderStrong`, `No change`), so the
shape of the chain stays visible.

### 5.2 Timbre (one card, 136 x 112)

| Part | Size (px) | Detail |
|---|---|---|
| Card | 136 x 112, radius 4 | `raised`, 1 px `borderSubtle`; ghost when not fitted |
| Role line | 136 x 16 | `TIMBRE (neural)` |
| Name line | 136 x 20 | the model's manifest display name verbatim, elided with tooltip; `not fitted` when none |
| Readouts | 2 rows x 20 | `Amount` (the Shape-to-Timbre mix, `shape_amount` context) and `Eco` (on or off) |
| NC tag | 56 x 16 | as tone-match section 2.6, shown when the model's licence is non-commercial (ADR-0066) |

Ghost text when not fitted: `Not fitted: Shape only.` The card never reads a
model name from the file name; the manifest name is the only one.

### 5.3 Voice (reserved, disabled, one card, 136 x 112)

The owner has not decided on Voice (plan section 1.4). The stage is in the
layout so that its place does not move when D4 lands, but it has no controls
and no function in this window.

| Part | Size (px) | Detail |
|---|---|---|
| Card | 136 x 112, radius 4 | no fill, 1 px dashed `borderStrong`, text `textTertiary` on `panel` (never on `raised`: 3.9:1) |
| Role line | 136 x 16 | `VOICE` |
| Name line | 136 x 20 | `reserved` |
| Status line | 136 x 40 | `pending owner decision` (`kTextSmall`); second line `Shape and Timbre do not depend on it.` |
| Tooltip | - | `Voice is a blend of a synthesised hit, not a replacement. It waits for the owner's decision (plan ai.tone_match_drums_neural section 1.4).` |

Disabled: not focusable, no hit target beyond the card itself, skipped in the
focus order (section 7.10). Blend and sensitivity controls exist in the plan
(section 1.3 step 7) and are shown in the insert panel only after D4
(section 8).

## 6. States

Each state has one status line (`kTextSmall`, section 2.3) and a fixed set of
enabled controls. Strings are exact; the analyzer's own message follows `:`
when it gives one.

| State | Trigger | Status line | Shown | Enabled |
|---|---|---|---|---|
| Empty | no reference | `Drop a reference audio file here, or choose a file.` | drop zone hint | Choose file, class, help |
| No region | reference loaded, no region confirmed | `Mark 5 to 30 s where the drum plays. The suggestion avoids dense parts.` | dashed suggestion | handles, Suggest, Use region |
| No source | the track has no audio under the source region | `This track has no audio in the source region. Move the playhead or select another region.` | source row in error (`kCaution`) | Use timeline selection, class, Cancel |
| Ready | reference region and source present | `Ready. Match runs offline; no network.` | Match | Match, mode, isolation, class |
| Searching | run in progress | `Fitting Shape, step 2 of 4. The best so far is shown.` (the phase changes; `Baseline`, `Fitting Shape`, `Fitting Timbre`, `Verifying`) | progress; meters labelled `best so far` | Stop, Stop when good enough (before the run) |
| Matched | all scored rows WITHIN for the tier | `Matched: every feature within tolerance for this tier.` | report, stages, A/B | Apply, Apply native chain, A/B, Cancel |
| Partly matched | at least one CLOSE or BEYOND | `Partly matched: 2 features beyond tolerance. Residuals show what the stages cannot reach.` | amber and red rows with notes | as Matched |
| Stopped at budget | hard cap reached | `Stopped at budget: 2 of 4 steps finished. Best so far kept, not converged.` | as Partly matched, with the budget text | as Matched |
| Not reached | no proposal beats the native baseline on the tier gate | `Not reached: the network did not beat the native chain. The better of the two is shown.` | the native chain selected; Timbre ghost | Apply native chain, A/B, Cancel |
| Too few clean hits | fewer than 4 clean hits (exit 1) | `Too few clean hits: 3 of 4 needed. Pick another region.` | hit strip with excluded ticks | handles, Suggest, Cancel |
| Class mismatch | the region has no low body (Kick) or no snare band (Snare) | `The reference does not look like a Kick: no low body found. Check the class or mark another region.` | class in caution (`kCaution`) | class, handles, Cancel |
| Drum stem model missing | Drum stem chosen, not installed | `Drum stem model not installed. Choose HPSS (local) to continue.` | isolation row marked | HPSS pick, Cancel; Match off until the pick |
| Reference invalid | file cannot be read as audio | `This file cannot be read as audio.` | drop zone error, name kept | Choose file, Cancel |
| Reference too short | under 5.0 s | `The file is shorter than 5 s.` | - | Choose file |
| Reference silent | region has no signal | `The region has no signal. Mark another region.` | outline in `textSecondary` | handles |
| Print mismatch (C) | print does not contain the same hits | `The print does not match the reference hits. Choose the processed print of the same hits.` | print zone in error | Choose file, M, Cancel |
| Sample rate converted | not 48 kHz | `Analysed at 48 kHz: the file is converted for the analysis.` (information) | status line | as Ready |
| Cancelled | Stop (exit 130) | `Search stopped. Nothing is written to the track.` | progress frozen; a best-so-far proposal stays in the window only if it beat the baseline | Match (again), Apply native chain if kept, Cancel |
| Interrupted | analyzer ended before a report | `Search interrupted: the analyzer stopped before it wrote a report. No chain kept.` | none | Match (retry), Cancel |
| Error | any other exit 1 | `Match failed: ` + the analyzer's first message line | none | Match, Cancel |
| Edited | a value changed after the match | `Edited after the match: the residuals are from the search, not from your edit.` | edited dots; residuals in `textSecondary` | Apply, A/B, Cancel |
| No free slot | the track has no free insert slot | `No free insert slot on this track. Free one, then Apply.` | Apply disabled | Cancel, Apply native chain (disabled too) |
| Applied | Apply done | `Applied as one undo step. Undo restores the track's inserts.` | footer: Save preset, Open insert panel, Close | Save preset, Open insert panel, Close |
| Asset missing (later) | a saved Timbre file is gone | `Timbre file missing: the plugin is bypassed. Re-fit or remove the Timbre.` | Timbre card in caution | Re-fit, Remove, Cancel |

Voice is not a state of this window. Its card is always the reserved one of
section 5.3 until the owner decides.

## 7. Behaviour

### 7.1 Reference

- Drop a file on the window or on the zone, or Choose file. One reference at a
  time. A new file replaces the old one and clears region, hits, progress and
  proposal. The source region and the track are not changed.
- The file name is shown as given. The window never parses it for a name, an
  artist or a product.

### 7.2 Region and hits

- Handles drag on a linear time axis, as tone-match section 5.2. Dragging a
  handle confirms the region.
- After a region is confirmed, the window finds the onsets in it and classifies
  them. The eight best clean hits are numbered on the well (the strongest
  first, in time order on the strip). A hit with another onset, a crash or a
  bass onset inside its window is not clean: it is a grey tick and is never
  averaged (plan section 1.1).
- A chip's checkbox excludes a hit from the average. Excluding changes the
  set, so a run is needed to use it: the window then says `Hit set changed:
  Match again to use it.` A click on a hit's chip or number plays that hit.
- Keyboard: on a focused chip, Space plays it; Left and Right move between
  chips; Enter toggles the checkbox.

### 7.3 Source

- The source is a region of the owner's track (plan section 1.3 step 4). It is
  read from the timeline selection (`Use timeline selection`), or from the
  playhead's 20 s when there is no selection. The window shows its start and
  length; it does not draw a second waveform (section 10, unverified cost).
- No recording step: drums are not re-playable like a DI. Nothing is recorded,
  and no take is created.

### 7.4 Mode and class

- The detector sets S or M (`Detected:` line). `This is a mix` forces M and
  disables S and C. C is enabled only with a print zone that holds the same
  hits (ESR and held-out 20 % need it).
- The class is Kick or Snare. It defaults from the track name (plan section 1.3
  step 1), and the operator confirms it. The window never changes the class
  without the operator.

### 7.5 Isolation

- Isolation applies to M only. In S and C the row is greyed with the note
  `Not used: the reference is an isolated stem.` (S) or `Not used: exact
  capture.` (C).
- Default backend: `Drum stem model` when one is installed (ADR-0066, the
  same rule as tone-match section 9, question 3), else `HPSS (local)`.
  A stored `Drum stem model` with the model gone is the `Drum stem model
  missing` state, never a silent fallback.
- `HPSS (local) limits the level to Approximate.` stays in the isolation note
  while HPSS is selected for M.
- `Used: <backend>` after a run names the backend that ran. With a drum stem
  model its manifest name is shown verbatim.
- The `NC model` tag (section 2.3) appears when the stem model's licence is
  non-commercial. It is absent for HPSS and for a commercially licensed model.

### 7.6 Run, progress, cancel

- Match runs the analyzer child: baseline (ADR-0311 CMA-ES), Shape fit, Timbre
  fit, verify through the C++ path (plan section 1.3 step 5). Voice is not a
  phase in this window.
- Progress shows the phase and `step k of n`. There is no ETA and no wall-clock
  reading in the progress (tone-match section 5.4; the testing rule). The budget
  is a hard stop for compute, not a display.
- `Stop when good enough` is on by default: the run ends when every scored row of
  the tier is WITHIN.
- Cancel (Stop) kills the child and leaves the track and the session untouched
  (plan section 11 acceptance). A best-so-far proposal stays in the window if it
  beat the native baseline; it is written only by Apply.

### 7.7 Cancel and close

- Cancel or the close button leaves the track as it was. Nothing is written.
  While a run is going only Stop is enabled; the window cannot close until the
  run has stopped.

### 7.8 A/B, loudness and Apply

- A/B is three segments: `Reference` (the reference hits or region), `Mine`
  (the owner's hits through the proposed Tone Match Drum), and `Native chain`
  (the ADR-0311 chain, the baseline). Plan section 1.3 step 6 names three; the
  brief named two, so the third is kept as the native baseline and is labelled
  by its name, not by a letter.
- `Hits` loops the used hits as a sequence. `In context` plays the region in the
  loop. The segments do not change the track.
- Loudness: as tone-match section 5.5. The quieter side is raised to the louder
  one's level, both measured with the analyzer's loudness normalisation, per hit
  in `Hits` and per region in `In context`. The readout shows the gain applied
  to the quieter side. The gain is for the preview only.
- Apply writes the **Tone Match Drum** insert on the track: one insert, one undo
  group named `Tone Match Drum: kick` (or `snare`), the Shape values as shown
  (edits included), the Timbre model as a session asset (ADR-0323 and ADR-0325
  path, content-addressed), and no Voice. It needs one free insert slot.
- Apply native chain instead writes the ADR-0311 natives in chain order (Gate,
  EQ pre, Transient, Compressor, Saturator, EQ post) into the track's first free
  slots, one undo group named `Tone Match Drum: kick (native chain)`. It needs six
  free slots and says so when it has fewer (section 6, No free slot).
- After Apply the window stays open in `Applied`; `Open insert panel` selects
  the track's strip.

### 7.9 Keyboard

Focus order: Choose file, region handles, Suggest, Use region, class, mode,
This is a mix, isolation, hit chips, Stop when good enough, Match, Stop,
A/B, Hits / In context, Cancel, Apply native chain, Apply. Enter runs Match
when enabled. Escape is Stop while running, Cancel otherwise. Space starts and
stops the A/B preview when focus is outside a chip.

### 7.10 Focus skips

The Voice card and its controls are skipped in the focus order while the stage
is reserved (section 5.3).

## 8. Insert panel (ADR-0304)

After Apply, the track's insert panel shows the Tone Match Drum insert with the
same values. The layout follows ADR-0304 exactly: cells from content, column
grid of `insertCellMin` 88, `insertCellMax` 132, choices with at most six steps
as segments, and folded state remembered per plugin kind and section name.

| Section | Contents | Notes |
|---|---|---|
| Shape | six sub-sections (Gate, EQ pre, Transient, Compressor, Saturator, EQ post), each folds | sub-sections are sections of one plugin, folded by ADR-0304 state |
| Timbre | model name (manifest verbatim, read-only), `timbre_eco`, `shape_amount` | a missing model shows the caution state of section 6 |
| Voice | reserved, not automatable, text `pending owner decision` | same card as section 5.3; no cells until D4 |
| Trim and output | trim EQ 4 bands, `aligned`, `input_db`, `output_db`, `mix` | the ids of section 3 |

The Voice section is shown disabled, not hidden. Plan section 6 says it is hidden
until D4 is merged; this spec keeps it visible and disabled, as the brief asked,
so that the panel's layout does not move when D4 lands (section 11, item 2).

Cells never elide a readout (ADR-0304). A stage name wraps to two lines and
then elides with a tooltip.

## 9. Colour tokens and themes

Two themes, as tone-match section 7: **modern** (saturated) and **classic**
(muted). The theme switch is not in the code yet (a grep for classic and modern
finds nothing in `ui/qt`), so the classic column is specified and waits for it
(tone-match section 9, question 5).

No new tokens beyond the three verdict tokens of `docs/design/tone-match.md`
section 7 (`toneWithin`, `toneClose`, `toneBeyond`). They are reused unchanged
here. The values are repeated only where a row needs them:

| Token | Modern (dark) | Classic (dark) | Used for |
|---|---|---|---|
| `toneWithin` | `#4cd98f` | `#7fb89a` | WITHIN chip and bar |
| `toneClose` | `#f0b64a` | `#c9a66a` | CLOSE chip and bar |
| `toneBeyond` | `#ff7a7a` | `#d9807f` | BEYOND chip and bar |

Reused tokens: `Theme.panel`, `raised`, `sunken`, `window`, `borderSubtle`,
`borderStrong`, `text`, `textSecondary`, `textTertiary` (only on `panel`, never
on `raised`), `textOnAccent`, `kAccent`, `kCaution` (NC tag, edited dot, HPSS
note, class and source cautions), `kSelectionFill` (region body), `kRecord`
(not used: no recording in this window).

Not used here: `kAlarm` (banners only) and any red other than `toneBeyond`.
The residual chip has no colour of its own (section 4.2).

Colour meaning rules:
- The verdict is shown with its word and its colour; colour is never the only
  cue (tone-match section 2.3).
- Tier chips use outline and text only. A tier is not a verdict and never gets a
  green, amber or red fill.
- `kCaution` marks what the owner should look at (HPSS, NC, edited, missing);
  it never marks a result.

Contrast (computed from sRGB values, not measured on screen): `textOnAccent`
(`#121417`) on the verdict fills is as tone-match section 7 gives (6.5 to 10.2:1).
`textTertiary` on `panel` is used for the reserved Voice card text and disabled
controls only.

## 10. Sizes, DPI and cost (not measured)

- All sizes are px at 1x. Font metrics are unverified: `Inter` may be missing and
  `DejaVu Sans` is wider. The first to clip are the hit chips (84 px, `1  0.42 s`),
  the feature sub-row notes, the stage role lines (112 px cards) and the A/B
  segments (112 px). Measure at 680, 760 and 720 px wide.
- The footer is two rows (28 and 32 px) so that the controls fit 736 px. A single
  row does not fit (sum above 1,100 px).
- DPI scaling: unverified; hit sizes stay 24 px minimum at any scale.
- The waveform is a line per column, redrawn on resize, with 8 to 14 marker
  chips on top. Its GPU cost is not measured; no texture is used. The source
  region is not drawn (section 7.3) to keep one waveform.
- The meter bars are rectangles. The feature table is a column of rows in a
  `Flickable`.

## 11. Changes against the plans (for the architect and the leads)

| # | Plan says | This spec says | Why |
|---|---|---|---|
| 1 | Plan 1.3 step 5: progress with ETA | no ETA; `step k of n` only | tone-match section 5.4 and the testing rule (no wall clock) |
| 2 | Plan section 6: Voice section hidden until D4 | Voice card shown, disabled, reserved (section 5.3) | owner's brief; the layout does not move when D4 lands |
| 3 | Plan 1.3 "same Tone Match window, class Guitar / Kick / Snare" | a separate Tone Match Drum window, class Kick or Snare | the drum product is its own native plugin (plan 0); the guitar window keeps Guitar |
| 4 | Plan 1.3 step 5: Cancel keeps best so far if it beats baseline | kept in the window only; nothing written until Apply | the plan's rule, stated; the guitar window keeps nothing on cancel (tone-match 5.4), so the two windows differ on purpose (decide at review) |
| 5 | Plan 1.3 step 6: A/B/C (reference, mine, native) | three segments named by their words | the brief named A/B; the third is the native baseline the plan asks for |
| 6 | Plan section 5: one plugin with Shape, Timbre and Voice; section 1.3 step 9: Apply native chain | Apply writes the one plugin insert; Apply native chain writes the six ADR-0311 natives | the Shape cards are the plugin's sections; the native route is the plan's own fallback |
| 7 | Plan 1.3 "tier badge, blend %" | tier chip now; blend % line only after D4 | Voice is not in this window until D4 |
| 8 | ADR-0311 template: Gate, EQ pre, Transient, Compressor, Saturator, EQ post | the same six cards, in that order | the brief listed one EQ; the plan has two |
| 9 | Plan 1.1: HPSS caps the tier at Approximate; plan 1.2: M is Approximate for any isolation | the HPSS warning is shown as asked; M is Approximate in both | the cap and the M tier land on the same tier; the architect confirms that no extra cap is meant (section 12, question 8) |
| 10 | Plan section 7 gate: f0 reported as residual without Voice | `RESIDUAL` chip, not a verdict colour (section 4.2) | a residual is a known limit, not a failed result |
| 11 | Plan 1.3 step 3: hit strip, "click to exclude" | click plays the hit; the chip's checkbox excludes it (section 7.2) | a click that both plays and excludes is easy to hit by mistake |

## 12. Open questions (each with the recommended default)

| # | Question | Default taken here | Who decides |
|---|---|---|---|
| 1 | Re-measure after a stage edit? | No button: edits mark the report `Edited`; the residuals stay from the search (as tone-match question 1). | architect |
| 2 | Where does Apply put the Shape stages? | One plugin insert; the native route only on its own button. | architect, ui-engineer |
| 3 | Hit set after exclude | the window says `Match again to use it`; no silent re-run | ui-engineer |
| 4 | Stop when good enough: default | on (plan 1.3) | owner, after the first run |
| 5 | Eight best clean hits or all | the eight best are numbered; the rest are grey ticks; average uses the used set (default eight, minimum four) | dsp-engineer |
| 6 | Units and tapers of the Shape ranges (gate, transient, compressor, EQ, saturator) | shown as the ADR-0311 profile gives them when it is written; not in any profile yet | dsp-engineer |
| 7 | Snare ring and snare flatness tolerances in S/C | 1.5 dB and 0.05 (proposed; plan gives only M) | dsp-engineer, after the ear test |
| 8 | HPSS cap and M tier | warning shown as asked; M is Approximate in both | architect |
| 9 | `residual` as a verdict flag | proposed; ADR-0325 lists it | architect |
| 10 | Voice card visibility | visible and disabled (section 5.3) | owner (veto stands; D4 dropped means the card stays reserved or is removed) |
| 11 | Class from the track name | default from the name, operator confirms; never silent | ui-engineer |
| 12 | Classic theme column | specified; waits for the theme switch (tone-match question 5) | ui-engineer |

## 13. Handoff

- `ui-engineer` (slice D3b, `ui/tone_match/**` drum part): build sections 1 to
  9; add no tokens beyond the three verdict tokens; unit tests on the view model
  for each row of section 6 (states, not pixels), for the feature table's sub-row
  logic (section 4.1), and for the Voice card being disabled and unfocusable.
  Measure at 680, 760 and 720 px wide.
- `dsp-engineer`: confirm the Shape ranges, units and tapers (section 3, section 5.1),
  the S/C values marked proposed (section 4.1), and the verdict scale against
  `tone_features.h` and the drum profile.
- `plugin-engineer`: confirm that Apply maps to existing insert and parameter
  operations with one undo group, and the six-slot native route; confirm the
  ids marked proposed against ADR-0325.
- `architect`: decide the flags of section 11 and the questions of section 12
  (items 8, 9 and 10 need a decision before D3 starts).
- `visual-designer` (this spec's owner): no screenshot is committed; a local
  render, if the owner asks, goes to `docs/images/`, which git ignores.

## 14. Unverified

- Font metrics, text clipping and DPI scaling (section 10).
- The classic and light columns are computed from the guitar spec's values, not
  seen on screen. Light column: text colour on a light verdict fill not decided.
- Render cost of the waveform redraw with 8 to 14 markers on a 30 s region.
- Whether the Tone Match Drum menu item fits the track's insert menu.
- The ranges, units and tapers of the Shape stages: not in any profile yet.
- The S/C values for ring and snare flatness: proposed, not in a plan.
- The tolerances of M: ADR-0311's starting values, tuned later from the ear test.
- `docs/design/tone-match-neural.md`: not on main when this was written, so not
  reconciled line by line; the review must check the guitar Timbre card and the
  NC tag wording against it.
