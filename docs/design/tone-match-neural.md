# Tone Match neural - visual amendment (ai.tone_match_neural, N3a)

Amends `docs/design/tone-match.md` (on main, PR #1079). Where this file and
the base disagree, this file wins for the neural product; every base section
it does not name is unchanged. Plan: `planning/plans/ai.tone_match_neural.md`
(sections 1.1, 1.2, 2, 6). Decisions: ADR-0323 (asset, plugin state, card,
report, progress schema), ADR-0324 (cases, gates, tiers). Panel rules:
ADR-0304. Rules: `.claude/rules/design-faceplates.md`, skill
`faceplate-design`.

Text only: no image is committed (owner, 2026-11-13). Every drawing here is
an original ASCII sketch; no screenshot, photo, icon or font file is added,
so there is no new licence to note. Fonts are the theme's own. Sizes are px
at 1x. The UI never shows a brand, a product, a model number, an artist or a
song name, and never shows the model file's format name or extension. The
tag is `NC model`. Model files are named by their sha256 in the session.

## 0. What changes from the base

| Base section | Change in this amendment |
|---|---|
| 0 Help text | Adds the three tiers and the honest-measurement sentence (section 2.5). |
| 1 Layout | The window gets three tabs: **Match**, **Tone**, **Library**. Size unchanged (760 x 840, minimum 680 x 640). |
| 2.2 Reference block | A second drop zone `Dry of the same take` appears in Paired capture mode only (section 1). |
| 2.3 Results | Adds the tier badge, the phase stepper, the side-by-side score cards and the per-feature residual rows (sections 2 to 4). |
| 4 States | Keeps every base state. Adds the states of section 8 of this file. |
| 5.4 Progress | ETA is shown. The value is `eta_s` from the trainer, relayed by the analyzer; the window still never reads the clock itself. |
| 5.4 Cancel | Cancel keeps nothing in the session. The best model so far is offered as `Keep best so far` when it beats the baseline (section 11, question 2). |
| 5.5 A/B | Three sources: Reference, Model, Native chain. Loudness matched on LUFS-S of the region. |
| 5.7 Apply | Writes the model (by sha256) and its ten parameters as one undo group, named `Tone Match: guitar` as in the base. |
| 6 Insert panel | The Tone tab uses the ADR-0304 cells and sections (section 6). |
| 7 Colour | No new token. The verdict and tier colours reuse the base tokens (section 9). |

## 1. Mode: choose what you give the fit

Three modes. Each shows its ceiling BEFORE the fit starts. The ceiling is the
best tier the mode can reach, never a promise; the tier is measured after the
fit (section 2).

| Segment (240 x 40) | Line 1 (kTextBody, text) | Line 2 (kTextSmall, textSecondary) | Needs |
|---|---|---|---|
| Paired capture | `Paired capture` | `Up to Exact capture` | the reference (wet) and the dry of the same take |
| Isolated stem | `Isolated stem` | `Up to Matched` | the reference (guitar only) and your DI |
| Mix | `Mix` | `Up to Approximate` | the reference (full mix) and your DI |

- The three segments sit in a row of 240 x 40 with 8 px gaps (736 px).
- Selected segment: fill `kAccent`, text `kTextOnAccent`. Others: fill
  `raised`, text `text`, 1 px `borderSubtle`.
- The segment the detector chose carries a `Detected` tag (56 x 16, text
  `kTextCaption`, `textSecondary`, 1 px `borderStrong`). The detector reads
  the guitar-dominance score; the window shows the tag, not the score.
- Override: choose another segment. The Mix segment's tooltip reads `This is a
  mix. Up to Approximate.` (the plan's override wording).
- Choosing Paired capture shows the `Dry of the same take` drop zone (section
  7, row 2). Choosing Isolated stem or Mix hides it and shows the DI row.
- A dropped dry file selects Paired capture by itself (plan 1.2, step 2).

Ceiling sentences (shown under the chooser, `kTextSmall`, `textSecondary`):

| Mode | Sentence |
|---|---|
| Paired capture | `Up to Exact capture. Matches the device chain between DI and microphone, sample by sample.` |
| Isolated stem | `Up to Matched. Matches the rig's sound and its level behaviour. Not your strings, hands or playing.` |
| Mix | `Up to Approximate. The mix bus, the room and the other instruments are not recoverable.` |

When Mix runs on the local HPSS fallback, the line reads `Separation is HPSS
(local): Approximate at best.` (kCaution, status line).

Pre-start line (one row, 736 x 16, above Match): `Expected: up to <tier>.
Measured after the fit, not promised.`

## 2. Quality tiers: what the result can say

### 2.1 Names and badges

Tier names are the plan's names. The badge is 128 x 24, radius `kRadius`
(4), text `kTextSmall`, bold, uppercase. The shape differs as well as the
colour, so colour is never the only cue.

| Tier | Badge text | Fill | Border | Text | Used when |
|---|---|---|---|---|---|
| Exact capture | `EXACT CAPTURE` | `kToneWithin` | none | `kTextOnAccent` | paired capture, every gate of section 2.3 passes |
| Matched | `MATCHED` | `raised` | 1 px `kToneWithin` | `text` | isolated stem, or capture that drops one step |
| Approximate | `APPROXIMATE` | `kToneClose` | none | `kTextOnAccent` | mix, or any mode that drops one step |
| Not reached | `NOT REACHED` | `kToneBeyond` | none | `kTextOnAccent` | a feature misses the Approximate gate |

Overall tier rule (derived, shown as the badge): the badge is the LOWEST tier
any feature reached, bounded by the mode's ceiling. A single feature below
the Approximate gate makes the whole result `NOT REACHED`.

### 2.2 Per-feature verdict

Each feature row carries a verdict chip (72 x 20, the base verdict tokens,
text `kTextOnAccent`):

| Chip | Meaning | Tokens |
|---|---|---|
| `WITHIN` | passes the gate of the tier it is measured for | `kToneWithin` |
| `CLOSE` | misses that gate, passes the gate one step lower (the feature drops one tier) | `kToneClose` |
| `BEYOND` | misses the lowest gate of the mode | `kToneBeyond` |

Mix has no `CLOSE`: Approximate is its lowest tier, so a miss is `BEYOND`.

### 2.3 Gates shown per tier (from ADR-0324 section 4)

| Feature (row name) | Exact capture | Matched | Approximate (ADR-0309 tolerance) |
|---|---|---|---|
| ESR, held-out 20 % (capture only) | <= 0.02 | - | - |
| Spectrum, 1/12 oct | <= 0.5 dB | <= 1.0 dB | <= 1.5 dB |
| Timbre, MFCC mean and std | - | <= 1.5 | <= 2.0 |
| Harmonics H2 to H7, each | <= 1 dB | <= 2 dB | <= 3 dB (max) |
| Odd / even ratio | - | <= 1.5 dB | <= 2 dB |
| Level slope, 10 dB apart | - | <= 1.5 dB / 10 dB | <= 2 dB |
| Envelope crest | <= 0.5 dB | <= 1.0 dB | <= 1.5 dB |
| Decay 10 to 90 % | - | <= 15 % | <= 20 % |
| Fizz, level 5 to 12 kHz | - | <= 1.5 dB | <= 2 dB |
| Onset to sustain | - | - | <= 1.5 dB |
| Flatness above 5 kHz | - | - | <= 0.05 |

A dash means the feature is not gated at that tier. Capture gates ESR,
spectrum, harmonics and crest. Matched gates every row with a value in its
column except onset to sustain and flatness, which are Approximate only.
Approximate uses the base tolerances (base section 2.4 is the source for the
unit column).

### 2.4 Residual readout

Every row shows the residual and its gate in one line: `Residual 0.8 dB /
gate 1.0 dB`. The chip carries the verdict. A row that is not WITHIN shows a
second line (kTextSmall, `textSecondary`) with the reason, in one of these
exact forms:

- `<Feature>: residual <r> <unit> - beyond what the model reached`
- `Separation residue: the guitar stem is not clean (bleed <x> dB)`
- `<Feature>: residual <r> <unit>, gate <g> <unit> for <tier>`

The reason is the analyzer's `reason` field (ADR-0323 section 6). The window
does not write its own reason text when the analyzer gave one.

### 2.5 Help sentence (section 0 of the base, added)

> The result is measured on the region, loudness-normalised. Exact capture
> needs a dry track of the same performance. Matched and Approximate are
> measured on distributions, because a stem and a mix have no aligned truth.
> When a feature stays red the window says which one and why.

## 3. Match tab (layout)

Window tabs: `Match`, `Tone`, `Library` (segments 88 x 28 each, selected
`kAccent`, text `kTextOnAccent`; other tabs `kTextSecondary` on `panel`).

```
Tone Match - Guitar        [Match] [Tone] [Library]          [?] [x]
--------------------------------------------------------------------
REFERENCE  my-reference-file.wav                 [Choose file...]
  ~~~~~~~~~~~~~~ waveform well 736 x 96 ~~~~~~~~~~~~~~~~~~~~~~~~~~~~
  Region 20.0 s (5.0 to 30.0 s)     [Suggest 20 s] [Use region]
MODE
  [ Paired capture ] [ Isolated stem ] [ Mix ]          (Detected tag)
  Up to Exact capture. Matches the device chain between DI and mic.
  Dry of the same take  [drop zone 736 x 40]          (Capture only)
  DI "Tone Match DI 3" (20.0 s)  [o Record DI]  (Isolated, Mix only)
  Budget [ Fast ] [ Best ]        [x] Stop when good enough
  Expected: up to Exact capture. Measured after the fit, not promised.
  Ready. Fit runs offline; no network.                       (status)
--------------------------------------------------------------------
PHASE   Baseline > Warm start > Fitting > Verifying
[=========-----------------------]  Step 1240 / 3000   about 6 min left
Best ESR so far 0.034                          (Capture; else score)
  Native chain   [##########------]  2.31   <- baseline
  Neural model   [######----------]  1.87   beats baseline
  Never worse than the baseline: the lower score is kept.
--------------------------------------------------------------------
RESULT  [ APPROXIMATE ]                       Kept: neural model
  Spectrum        Residual 0.8 dB / gate 1.0 dB          [WITHIN]
  Timbre (MFCC)   Residual 1.7 / gate 1.5                [CLOSE ]
     Timbre: residual 1.7, gate 1.5 for Matched
  Harmonics H2-H7 Residual 2.6 dB / gate 2.0 dB          [CLOSE ]
     Harmonics H2 to H7: residual 2.6 dB, gate 2.0 dB for Matched
--------------------------------------------------------------------
[Cancel]   [Native chain only]                   [Keep best so far]
(Keep best so far: after a cancel only; section 4.4)
```

Sizes:

| Part | Size (px) | Detail |
|---|---|---|
| Tab bar | 280 x 28 | three segments 88 x 28 with 8 px gaps, left-aligned under the header |
| Mode chooser | 736 x 40 | three segments 240 x 40, 8 px gaps |
| Mode ceiling line | 736 x 16 | `kTextSmall`, `textSecondary` |
| Dry drop zone | 736 x 40 | `sunken`, 1 px `borderSubtle`, radius `kRadius`; visible in Paired capture only |
| Alignment readout | 240 x 16 | `Aligned: offset +12.4 ms` (Paired capture; `kTextSmall`, `textSecondary`) |
| Budget segments | 2 x 96 x 28 | section 7, row 6 |
| Phase stepper | 736 x 20 | four labels, 184 px each (section 4.1) |
| Progress bar | 736 x 8 | section 4.2 |
| Score cards | 360 x 56 each, gap 16 | section 4.3 |
| Feature row | 736 x 56 | line 1 (40): name 152, residual 240, chip 72; line 2 (16): reason |
| Tier badge | 128 x 24 | section 2.1 |

Under 680 px the mode chooser stacks its three segments in one column of 40
px each; the rest of the tab scrolls.

## 4. Progress of a fit by reference

### 4.1 Phases and time

| Phase (plan name) | Trainer `phase` | What the user reads |
|---|---|---|
| Baseline | `baseline` | `Native chain search (about a minute)`; no loss, so no ETA until the trainer gives one |
| Warm start | `warm_start` | `Teaching the model the native chain's sound` |
| Fitting | `fitting` | `Fitting to the reference` |
| Verifying | `verifying` | `Checking the model through the plugin's own engine` |

- Stepper: four labels 184 px wide. Current phase: `text` with a 2 px
  `kAccent` underline. Done phases: `textSecondary`. Pending: `textTertiary`
  (on `panel` only, never on `raised`).
- ETA: `about <n> min left` from `eta_s`, rounded to the minute. Under 60 s:
  `under a minute left`. No value yet: `estimating`.
- Budget reference, shown next to the budget segments (before the fit):
  `Fast: about 10 min on GPU, 45 min on CPU.` `Best: about 30 min on GPU.`

### 4.2 Progress bar

- Well `sunken`, fill `kAccent`, 736 x 8.
- Count from `step` and `total_steps`: `Step 1240 / 3000`, `kTextSmall`,
  tabular numerals.
- The count is the bar; the ETA is the only time shown besides it.

### 4.3 Side-by-side scores

- Left card: `Native chain` (the baseline, `baseline_score`). Bar fill
  `textSecondary`.
- Right card: `Neural model` (the best so far, `neural_score`). Bar fill
  `kAccent`. Before it beats the baseline the right card reads `Not yet better
  than the baseline`; once `beats_baseline` is true it reads `beats baseline`.
- Under both: `Never worse than the baseline: the lower score is kept.` (the
  invariant of ADR-0324 section 3).
- Score unit: a gate-normalised distance; `1.00` means every feature sits on
  its gate (section 11, question 3).
- Bar scale: 0 to 2 x the baseline score, capped at 100 %.
- Paired capture also shows `Best ESR so far` (240 x 16, `text`, three
  decimals). ESR is not shown for Isolated stem or Mix (section 11, question 4).

### 4.4 Cancel, stop and keep

| Control | Behaviour |
|---|---|
| Stop when good enough (16 x 16 + label, default on) | Ends the fit as soon as the tier's gates pass (`stop: good_enough`). |
| Cancel (88 x 32) | Sends SIGTERM. The trainer ends; nothing is written to the session. |
| Keep best so far (128 x 32, appears only after a cancel, and only when the neural model beats the baseline) | Writes the model to the session as one undo group. Without this press the session is untouched. After a good-enough or budget stop the result is written by Apply, as in the base. |
| Native chain only (128 x 32, secondary) | Runs the ADR-0309 chain search alone (section 8, state `No base model`). |

## 5. Library

Tab `Library`. Three sections, each a heading (`kTextOverline`, caps,
`textSecondary`) with rows 736 x 40, fill `raised`, 1 px `borderSubtle`,
radius `kRadius`, 8 px between rows, folding as the ADR-0304 sections fold.

### 5.1 Base models (our library, per machine)

| Column | Size (px) | Content |
|---|---|---|
| Name | 176 x 16 | our own name, e.g. `Base model A` |
| Architecture | 88 x 16 | `Full` or `Eco` |
| Trained on | 200 x 16 | `Our renders` / `Our renders, CC BY 4.0 inputs` / `Personal use only` |
| NC tag | 56 x 16 | section 9, shown for the personal-use base models |

Read-only in this window. Removing a base model is done in the library folder.
A damaged base model stays listed, marked `Damaged - not used` (kCaution), and
is never used by a fit. Empty: `No base model installed. Isolated stem and Mix
need one. Paired capture needs one for its warm start.`

### 5.2 Tones in this session (saved fits, they travel with the session)

Row content, left to right (total 728 of 736 px):

| Column | Size (px) | Content |
|---|---|---|
| Name | 176 x 24 | editable (sunken, 1 px `borderSubtle`); `Enter` commits, `Escape` reverts; the name lives in the card, never in the sha256 |
| Mode | 72 x 20 | `Capture`, `Isolated` or `Mix` (kTextCaption, 1 px `borderStrong`) |
| Tier | 96 x 20 | the section 2.1 badge, smaller: text 10, same fills and shapes |
| Date | 88 x 16 | ISO date of the fit, `2026-11-21`, `kTextSmall`, `textSecondary` |
| NC tag | 56 x 16 | section 9, when the card says `personal_non_commercial` |
| Open | 56 x 24 | secondary; opens the tone in the Tone tab for preview; no change to the plugin until Apply |
| Rename | 64 x 24 | secondary; inline edit of the name |
| Delete | 64 x 24 | secondary; asks first (row below) |

Delete confirmation, inline in the row, 736 x 40: `Delete this tone? Plugins
that use it are bypassed; the take is not affected.` Buttons: `Delete` (fill
`raised`, 1 px `kRecord` outline, text `text`; no red surface, as the alarm
rule keeps red for banners) and `Keep`. The model file is removed only when no
plugin, preset or other tone uses its sha256.

Empty: `No tones saved in this session. Save a fit to keep it with the
session.`

### 5.3 Presets (the user library, outside any session)

Same row as 5.2, with `Load into session` (120 x 24) in place of Open. Loading
copies the model and its card into `assets/tonematch/` by sha256; a file
already there is not rewritten. Empty: `No presets yet. Save a tone as a
preset from the Tone tab.`

## 6. Tone tab (post-model controls, ADR-0304 cells)

```
Tone Match - Guitar        [Match] [Tone] [Library]          [?] [x]
--------------------------------------------------------------------
Tone name  "Lead crunch"   [EXACT CAPTURE]  [NC model]   [Native chain instead]
[ Reference ] [ Model ] [ Native chain ]     Loudness matched (LUFS-S): model +0.8 dB
INPUT AND GATE          MODEL
  (Input)  (Gate)         [ Auto | Full | Eco ]         (Cab IR)
TRIM EQ
  (Low)  (Low mid)  (High mid)  (High)
LEVEL
  (Output)  (Mix)
--------------------------------------------------------------------
[Save as preset]                    [Cancel]     [Apply]
```

- Sections are `InsertParamSection` (ADR-0304): a heading that folds its body,
  folded state remembered by plugin kind and section name.
- Cells are `InsertParamCell`: content-sized height, name above, control,
  readout below; `Theme.insertCellMin` 88 px, `insertCellMax` 132 px; the
  readout is never elided. A knob cell is 88 px wide; its height follows its
  content (about 104 px is an estimate for ui-engineer to measure).
- A choice takes a whole row (ADR-0304): the Model choice is three segments,
  240 x 24 each with 8 px gaps (736 px).
- Native chain instead: ADR-0309 Apply, one undo group (base 5.7); secondary,
  160 x 32.
- A/B segments: 240 x 28 each, 8 px gaps. Only the loudness readout is
  preview-only; it changes no value.
- Apply writes the fitted model and the values shown, including edits, as one
  undo group. Apply is disabled until a model is fitted (state `No model
  fitted yet`).
- Changing `Model` reloads the model. The plugin reads it on the control
  thread, so the status line says `Reloading the model: a short gap in the
  sound.` The choice is not automatable (plugin code, ADR-0323).

## 7. Controls

Columns follow the base: control | parameter id | range | unit | taper | px at
1x | colour token. Window-only controls have `-` as the id. Ranges, ids and
defaults are ADR-0323 section 3 and the plugin's table
(`plugins/native/tonematch/src/tonematch.cpp`, which holds them equal to the
contract).

| # | Control | Parameter id | Range | Unit | Taper | Size px | Colour token |
|---|---|---|---|---|---|---|---|
| 1 | Reference drop zone | file (WAV or BWF, at least 5 s) | - | - | - | 736 x 96 | `sunken`, `borderSubtle` |
| 2 | Dry of the same take (Paired capture) | file (same take as the reference) | - | - | - | 736 x 40 | `sunken`, `borderSubtle` |
| 3 | Mode chooser | `--mode auto\|capture\|isolated\|mix` | 3 segments | enum | stepped | 240 x 40 each | `kAccent` selected; `raised` |
| 4 | Region start / end | `--region S:E` | 0 to end-5.0 s; length 5.0 to 30.0 s | s, 0.1 | linear | handles 24 x 96 | `kSelectionFill`, `kAccent` |
| 5 | Alignment readout (Paired capture) | derived offset | -500 to +500 ms (default limit, section 11, question 6) | ms, 0.1 | - | 240 x 16 | `textSecondary` |
| 6 | Budget | `--budget fast\|best` | Fast (default), Best | enum | stepped | 2 x 96 x 28 | `kAccent` selected; Best disabled without GPU |
| 7 | Stop when good enough | `--good-enough on\|off` | off, on (default on) | bool | stepped | 16 x 16 + label | `kAccent` when on |
| 8 | Record DI | `--di` (a normal take) | length = region, 5.0 to 30.0 | s | - | 120 x 32 | `raised`; dot `kRecord` |
| 9 | Match | runs `sonora-analyze tonematch-neural` | enabled per section 8 | - | - | 96 x 32 | `kAccent`, `kTextOnAccent` |
| 10 | Native chain only | runs the ADR-0309 chain search | enabled per section 8 | - | - | 128 x 32 | `raised`, `text` |
| 11 | Phase stepper | `phase` | baseline, warm_start, fitting, verifying | enum | - | 736 x 20 | `text`, `kAccent` underline, `textSecondary` |
| 12 | Progress bar | `step` / `total_steps` | 0 to total_steps | count | linear | 736 x 8 | `sunken`, `kAccent` |
| 13 | ETA readout | `eta_s` | 0 to the budget | min, rounded | - | 160 x 16 | `textSecondary` |
| 14 | Best ESR so far (Paired capture) | `scores` ESR | 0 to 1 | ratio, 3 dp | linear | 240 x 16 | `text` |
| 15 | Score cards | `baseline_score`, `neural_score`, `beats_baseline` | 0 to 2 x baseline | score, 2 dp | linear | 360 x 56 each; bar 328 x 8 | `textSecondary` (baseline), `kAccent` (neural) |
| 16 | Tier badge | `tier` | exact, matched, approximate, not_reached | word | - | 128 x 24 | section 2.1 tokens |
| 17 | Feature row | `features[].residual`, `gate`, `passed` | per feature (section 2.3) | per feature, 0.1 | linear | 736 x 56 | verdict tokens |
| 18 | Verdict chip | derived from the tier gates | WITHIN, CLOSE, BEYOND | word | - | 72 x 20 | `kToneWithin`, `kToneClose`, `kToneBeyond` |
| 19 | Kept line | `kept` | neural, chain | word | - | 736 x 16 | `textSecondary` |
| 20 | Library row | session tone, preset or base model | - | - | - | 736 x 40 | `raised`, `borderSubtle` |
| 21 | Tone name | card name (ours) | 1 to 48 characters (default, section 11, question 7) | text | - | 176 x 24 | `sunken`, `borderSubtle` |
| 22 | Mode tag (library) | card `mode` | capture, isolated, mix | enum | - | 72 x 20 | `text`, `borderStrong` |
| 23 | Date (library) | card creation date, local | ISO date | date | - | 88 x 16 | `textSecondary` |
| 24 | NC tag | card `licence_label` | shown for `personal_non_commercial` | - | - | 56 x 16 | `kCaution` |
| 25 | Open / Rename / Delete | - | - | - | - | 56 / 64 / 64 x 24 | `raised`, `text` |
| 26 | Save as preset | - | - | - | - | 120 x 28 | `raised`, `text` |
| 27 | Input | `input_db` | -24 to +24 | dB, 0.1 | linear | cell 88; knob 64 | `text`; arc `kAccent` |
| 28 | Gate | `gate_threshold_db` | -96 (Off) to 0 | dB, 0.1 | linear | cell 88; knob 64 | as row 27 |
| 29 | Model | `model_variant` | 0 auto, 1 full, 2 eco (not automatable) | enum | stepped | 240 x 24 per segment | `kAccent` selected; `raised` |
| 30 | Cab IR | `cab_ir` | 0 off (default), 1 on | bool | stepped | toggle 56 x 24 | `kAccent` when on |
| 31 | Low | `eq_low_db` | -12 to +12 | dB, 0.1 | linear | cell 88; knob 64 | as row 27 |
| 32 | Low mid | `eq_low_mid_db` | -12 to +12 | dB, 0.1 | linear | cell 88; knob 64 | as row 27 |
| 33 | High mid | `eq_high_mid_db` | -12 to +12 | dB, 0.1 | linear | cell 88; knob 64 | as row 27 |
| 34 | High | `eq_high_db` | -12 to +12 | dB, 0.1 | linear | cell 88; knob 64 | as row 27 |
| 35 | Output | `output_db` | -24 to +12 | dB, 0.1 | linear | cell 88; knob 64 | as row 27 |
| 36 | Mix | `mix` | 0 to 1, shown as 0 to 100 % | %, 1 | linear | cell 88; knob 64 | as row 27 |
| 37 | A/B source | - | Reference, Model, Native chain | enum | - | 240 x 28 each | `kAccent` selected |
| 38 | Loudness readout | derived LUFS-S difference (preview only) | dB, 0.1 | dB | - | 736 x 16 | `textSecondary` |
| 39 | Native chain instead | ADR-0309 Apply | - | - | - | 160 x 32 | `raised`, `text` |
| 40 | Apply | writes the model and values | enabled per section 8 | - | - | 104 x 32 | `kAccent`, `kTextOnAccent` |

Notes on the table:

- Knob 64 px inside an 88 px cell: the hit target is 64 px (above the 24 px
  minimum). Arc and pointer `kAccent`; face `raised`; ring `borderStrong`.
- Gate at -96 reads `Off` in the readout, not `-96.0 dB` (section 10).
- Mix reads as a percentage. Its default, 100 %, is the plugin's default.
- The plugin's bypass parameter (in the plugin's table) is the track's bypass
  and is not repeated here.
- The band centre frequencies of the four EQ bands are not in ADR-0323 or the
  plugin table (section 11, question 5). The bands are named by position only.

## 8. States

Base section 4 states stay as written. This table adds the neural states. The
status strings are exact; the analyzer's own message follows `:` when it gives
one. "Enabled" lists the controls that stay usable.

| State | Trigger | Status line | Shown | Enabled |
|---|---|---|---|---|
| No base model installed | library has no usable base model | `No base model installed. Isolated stem and Mix need one; Paired capture needs one for its warm start.` | Library empty note | Native chain only, mode chooser, Cancel. Match off. |
| No model fitted yet | plugin has no model in its state | `No model fitted yet: the plugin is bypassed and the signal passes through.` (plugin behaviour to confirm, section 11, question 8) | Tone tab shows the empty state | Match, Native chain instead, Cancel. Apply off. |
| Dry missing | Paired capture chosen, no dry file | `Paired capture needs the dry of the same take. Add it, or choose Isolated stem.` | drop zone hint | Dry drop zone, mode chooser, Cancel |
| No alignment | cross-correlation finds no offset | `No alignment between the reference and the dry. Check that both are the same take.` | offset readout in caution | Dry drop zone, Cancel |
| GPU unavailable | no CUDA device at the start | `No GPU found. Fitting runs on the CPU: Fast takes about 45 min.` | pre-start confirm row | `Start on CPU` (96 x 32, primary), Cancel. Best off, tooltip `Best needs a GPU (about 30 min).` |
| Analysing (neural) | fit running | `Fitting. The best model so far is shown.` (phase text as section 4.1) | progress, score cards, stepper | Cancel only (the budget and good-enough choices are made before the start) |
| Good enough | stop `good_enough` | `Stopped: good enough. <Tier> reached.` | tier badge, features | Apply, A/B, Native chain instead, Cancel |
| Budget reached | stop `budget` | `Stopped at budget: <Fast or Best> limit reached. Not converged. The best model is kept only if it beats the baseline.` | tier badge, features | Apply, A/B, Native chain instead, Cancel |
| Cancelled | stop `cancelled` | `Fit cancelled. Nothing is written to the session.` | progress frozen; Keep best so far when it beats the baseline | Match (again), Keep best so far (if offered), Cancel |
| Interrupted | trainer ended before it wrote a report | `Fit interrupted: the trainer stopped before it wrote a report. No model kept.` | none | Match (retry), Cancel |
| Not reached | a feature below Approximate | `Not reached: <n> features below Approximate. Kept: <neural model or native chain>.` | badge, feature rows with reasons | Apply, A/B, Native chain instead, Cancel |
| Model kept: neural | `kept` neural | `Kept: neural model. It scores better than the native chain.` | Kept line | Apply, A/B, Save as preset |
| Model kept: chain | `kept` chain | `Kept: native chain. The neural model did not beat it.` | Kept line | Apply, A/B; Save as preset is off (no neural model to save) |
| Model file missing | plugin load finds no file for the sha256 | `Model file missing from the session: plugin bypassed. Restore the session backup, or fit again. The take is not affected.` | Tone tab warning (kAlarm banner rules apply: a banner, not a meter row) | Match, Native chain instead, Library (Delete) |
| Model file damaged | checksum or validation fails on load | `Model file damaged (checksum does not match): plugin bypassed. The take is not affected.` | as missing | as missing |
| Eco in use | the Full model refused at load | `Full model too heavy for this machine: Eco is in use.` (information, `textSecondary`, not a warning) | Model segment shows Eco | Model, Apply |
| No variant fits | both refused | `No model fits this machine's real-time budget: plugin bypassed. Use fewer instances or a smaller model.` | plugin warning | Model, Native chain instead |
| NC model in use | card or base licence is personal use | tooltip: `This model's licence is non-commercial. Check it before you use the result commercially.` | NC tag | unchanged |
| Edited after the fit | a Tone value changed after the fit | `Edited after the fit: the scores are from the fit, not from your edit.` | edited dots (`kCaution`), scores in `textSecondary` | Apply, A/B, Cancel |
| Applied | Apply done | `Applied as one undo step. Undo restores the plugin's model and controls.` | footer: Open insert panel, Close | Open insert panel, Close |
| Saved as preset | Save as preset | `Saved as preset "<name>". The model is copied with its card.` | preset in Library | unchanged |
| Reloading the model | Model segment changed | `Reloading the model: a short gap in the sound.` | status line | none until it finishes |

Base states that stay as written: Empty, No region, No DI, Ready, Reference
invalid,
Reference too short, Region silent, Sample rate converted, Not enough slots,
Kick and snare, Too few hits (reserved).

## 9. Colour tokens and themes

No new token. Every colour below exists in `ui/qt/src/theme.h` (verdict tokens
`kToneWithin`, `kToneClose`, `kToneBeyond` from the base section 7; the rest
are the theme's own).

| Use | Token | Contrast (sRGB, computed, not on screen) |
|---|---|---|
| Exact capture badge text on fill | `kTextOnAccent` on `kToneWithin` | 10.2 : 1 |
| Approximate badge text | `kTextOnAccent` on `kToneClose` | 10.1 : 1 |
| Not reached badge text | `kTextOnAccent` on `kToneBeyond` | 7.3 : 1 |
| Matched badge text | `text` on `raised` | 12.2 : 1 |
| Matched badge border (non-text, needs 3 : 1) | `kToneWithin` on `raised` | 8.1 : 1 |
| Tab labels (inactive) | `kTextSecondary` on `panel` | 7.3 : 1 |
| Library meta text | `kTextSecondary` on `raised` | 6.3 : 1 |
| NC tag text | `kCaution` on `raised` | 7.5 : 1 |
| Progress fill (non-text, needs 3 : 1) | `kAccent` on `sunken` | 8.7 : 1 |
| Baseline bar (non-text) | `textSecondary` on `sunken` | 8.3 : 1 |
| Delete confirm outline (non-text) | `kRecord` on `raised` | checked in the render (unverified) |

- `textTertiary` appears on `panel` only (pending phase labels), never on
  `raised` (3.9 : 1, base section 7).
- `kAlarm` is banners only. The missing-model and damaged-model messages are
  plugin banners and use `kAlarm` with `kAlarmSurface`; a red feature row
  (`kToneBeyond`) never shares a surface with them (base section 7 rule).
- Light column: unverified; no light surface values are read.

## 10. Differences the plugin code and this spec must settle

The plugin (N2, on main) already has display strings. This spec does not
change them itself; each line is a request to the owner of the code.

| Item | Code on main | This spec | Owner |
|---|---|---|---|
| Model choice label 1 | `model` (`kVariants`) | `full`: the word `model` is ambiguous next to the fitted model | plugin-engineer (a string; the index stays) |
| Mix readout | `%.2f` (0.00 to 1.00) | percentage, 0 to 100 % | plugin-engineer (format string) |
| Gate at the floor | `-96.0 dB` | `Off` | plugin-engineer (readout) |
| Model choice automatable | no (reload) | no; the gap is announced (section 6) | nothing to change |

## 11. Open questions (each with the recommended default)

| # | Question | Default taken here | Who decides |
|---|---|---|---|
| 1 | Paired capture: does it also need a recorded DI? | No. The dry file is both the pair input and the warm-start source. Recording is for Isolated stem and Mix. | architect |
| 2 | Cancel: the plan says "keeps the best model so far" and also "leaves the session untouched". | Both: Cancel writes nothing to the session; `Keep best so far` writes it on press, offered only when it beats the baseline. | architect |
| 3 | Score unit (`baseline_score`, `neural_score`) is not defined. | Gate-normalised distance: 1.00 means every feature sits on its gate. | architect, dsp-engineer |
| 4 | ESR for Isolated and Mix. Plan section 1.1 says they have no aligned truth, but section 7 gates mode S on ESR <= 0.10 on the synthetic suite. | ESR is shown for Paired capture only. The synthetic suite may use it internally; the window does not. | architect (plan conflict) |
| 5 | Band centre frequencies of the four trim-EQ bands. | Not shown; bands named by position. | dsp-engineer |
| 6 | Alignment search range. | +/-500 ms; a larger offset is `No alignment`. | dsp-engineer |
| 7 | Tone name length. | 48 characters. | ui-engineer |
| 8 | Plugin behaviour with no model fitted: bypass (signal passes) or silence. | Signal passes unchanged, as a bypass. Silence is refused (plan 1.3). | plugin-engineer |
| 9 | Native chain only, without a base model: offered or hidden. | Offered: the ADR-0309 chain search needs no neural base. | architect |
| 10 | IR file for the Cab IR toggle: which file is loaded. ADR-0323 has no IR parameter. | The ampcab default IR; the window shows only the toggle. | plugin-engineer |
| 11 | Best on CPU. The plan gives Best for GPU only. | Disabled on CPU with a tooltip; Fast is the CPU choice. | architect |
| 12 | Tab names `Match`, `Tone`, `Library`. | As written. | ui-engineer |

## 12. Handoff

- `ui-engineer` (`ui/tone_match/`, amends the N3b window): tabs (section 3),
  mode chooser and Dry zone (section 1), tier badge and feature rows (section
  2), progress, score cards and Keep best so far (section 4), library and
  preset rows (section 5), Tone tab on ADR-0304 cells (section 6), states
  (section 8). Unit tests on the view model for each row of section 8, at 680,
  760 and 720 px wide. No new token.
- `plugin-engineer` (`plugins/native/tonematch/src/tonematch.cpp`): the three
  string changes of section 10; confirm questions 8 and 10.
- `dsp-engineer`: questions 3, 5 and 6; confirm the score unit against the
  feature code.
- `architect`: questions 1, 2, 4, 9 and 11 (conflicts with the plan and the
  base), and the plan's section 7 wording on ESR.
- `tester`: the states of section 8 with the fake trainer (ADR-0323 section 7);
  cancel leaves the session unchanged (question 2).
- `visual-designer`: no screenshot to commit. A render, if the owner asks,
  goes to `docs/images/` ignored by git (the generated-screenshot rule).
- `docs/design/tone-match-plugin.md` (the compact faceplate of plan section
  2) is not written here. It is the next design slice.

## 13. Unverified

- Font metrics and clipping: `Inter` may be missing; `DejaVu Sans` is wider.
  The badge text, the chip words, the stepper labels and the library date are
  the first to clip. Measure at 680, 720 and 760 px.
- Contrast values in section 9 are computed from sRGB, not measured on
  screen. The Delete outline is not computed.
- DPI scaling: unverified; hit sizes stay 24 px minimum at any scale.
- Render cost of the waveform redraw and the score bars: not measured.
- The ETA accuracy: `eta_s` is the trainer's estimate; its error is not known
  until the owner host runs a fit (plan section 1.3).
- Whether the ceiling sentences fit the 736 px width in the chosen font.
