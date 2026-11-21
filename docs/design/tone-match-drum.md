# Tone Match Drum window - visual spec (ai.tone_match_drums_neural, slice D3a)

Plan: `planning/plans/ai.tone_match_drums_neural.md` (sections 1.2 to 1.5, 2,
5 to 7, 11). Base plan: `planning/plans/ai.tone_match_drums.md` (ADR-0311
metric and tolerances). Sibling spec: `docs/design/tone-match.md` (guitar
window; this spec reuses its header, reference block, status line, meter
rows, verdict scale, footer and tokens, and says where it differs).
Insert panel: ADR-0304 (`InsertParamSection`, `InsertParamCell`, cell sizes).
Plugin strip (the editor on the track, not this window): `docs/design/faceplate-tonematch-drum.md`
(PR #1122). Parameter ids and ranges here are its `kSpecs` reading (section 3.1);
the strip and this window must not disagree on an id. Shared tokens and the
three theme columns: `docs/design/faceplate-tonematch.md`.
Decisions this spec waits on: ADR-0311, ADR-0325, ADR-0326, ADR-0327 are
reserved, not yet in `brain/decisions/`; the contract headers are PR #1111, not
merged. Rules: `.claude/rules/design-faceplates.md`, skill `faceplate-design`.

Text only: no image is committed (owner, 2026-11-13). Everything here is an
original drawing: no photo, screenshot, icon or font file is added, so there is
no new licence to note. Fonts are the theme's own (`Theme.fontFamily`). Sizes
are px at 1x.

The unit is **Tone Match Drum**. The window is one window for two classes,
Kick and Snare. No brand, product, model, artist or song name appears in any
string, tooltip, example or report. The reference file name is the only
exception: it is echoed verbatim and never parsed. Model names are shown as the
installed manifest's own display name, or as "drum stem model" when none is
given; the window never names an upstream project.

## 0. What the window promises (help text, shown on Help)

> Tone Match Drum makes a kick or snare sound like the reference drum. It
> measures the close-mic character of clean hits: attack, body, sub, click,
> ring, decay, spectrum and saturation. It does not reproduce the room,
> overheads, bleed, the mix bus, the drum, the head or the tuning, unless the
> Voice stage is on and the owner allows it. When a feature stays red, the
> window says what the chain cannot reach. Every value of the proposed chain is
> an ordinary parameter you can edit. Nothing leaves the machine.

## 1. Layout

Window: default 760 x 900, minimum 680 x 680, resizable. Side padding
`Theme.space3` (12). The reference block and the footer are fixed; the results
area (progress, report, chain) scrolls vertically when the window is short.

```
+--------------------------------------------------------------------------+
| Tone Match Drum  -  [ Kick | Snare ]                         [?]  [x]    |  header 36
+--------------------------------------------------------------------------+
| REFERENCE  my-reference-file.wav                   [Choose file...]      |  row 20
| waveform well: 8 used hits = accent ticks, other clean = grey,           |  well 96
| excluded = dashed; [=====region 20.0 s=====]                             |
| Region 20.0 s  (5.0 to 30.0 s)   [Suggest 20 s] [Use region]             |  row 24
| CLASS  [ Kick ][ Snare ]                                                 |  row 28
| CASE   [ C Capture - exact ][ S Isolated - matched ][ M Mix - approx. ]  |  row 28
| PRINT  [Choose processed print...]   optional, needed for C              |  row 24
| ISOLATE [x] Drums in a mix   [Drum stem model v]   Used: HPSS (local)    |  row 24
| HPSS (local) limits the result to Approximate.                           |  row 16
| HITS  [#1 0.4 s][#2 ...] x8 chips    Used 8 of 11 clean hits             |  row 24
| Ready. Match runs offline; no network.                                   |  status 16
+--------------------------------------------------------------------------+
| PROGRESS  Phase Shape    Evaluations 132 / 400  [=====-------]           |  row 24
|           [x] Stop when good enough                   [Cancel search]    |  row 32
| MATCH  Tier: Matched                                  WITHIN 6 / 8       |  row 24
| Attack     [###|------]  1.2 ms   ref 1.0   tol 1.0 ms       WITHIN       |  row 40
|   prominence 1.5 dB (sub-row)                                            |
| Body       [##|-------]  0.8 dB   ref 0.0   tol 2.0 dB       WITHIN       |
|   f0 residual: reference 52 Hz, yours 61 Hz - only Voice can reach it    |  row 16
| Sub        [#####|----]  2.6 dB   ref 0.0   tol 2.0 dB       BEYOND       |
| Click      ...                                                           |
| Ring       not used for Kick                                             |
| Decay      ...    Spectrum ...    Saturation ...                         |
+--------------------------------------------------------------------------+
| PROPOSED CHAIN                                                           |  title 20
| SHAPE   [Gate][Transient][Compressor][EQ 4 bells][Saturator]             |  cards 96
| TIMBRE  [Timbre: variant Auto, model 1a2b3c4d ] [VOICE pending owner    ] |  cards 96
|                                                       decision (disabled)|
| Expanded: ADR-0304 parameter cells of the selected card                  |
+--------------------------------------------------------------------------+
| [ Reference | Mine | Native ]  [Hits | In context]  Loudness: Mine +0.8 dB |
|                                     [Cancel] [Apply native] [Apply]      |  footer 40
+--------------------------------------------------------------------------+
```

Vertical rhythm: `Theme.space2` (8) between blocks, `Theme.space1` (4) inside a
block.

## 2. Parts and sizes

### 2.1 Header, help, class

| Part | Size (px) | Detail |
|---|---|---|
| Header | 736 x 36 | `Theme.panel`; title `Tone Match Drum` at `kTextTitle` (15) |
| Class selector | 2 segments of 96 x 28 | in the header row, right of the title; section 3 row 1 |
| Help button | 24 x 24 | section 0 in a popover; no modal |
| Close | 24 x 24 | same as Cancel (section 5.7) |

### 2.2 Reference block

| Part | Size (px) | Detail |
|---|---|---|
| Name row | 736 x 20 | `REFERENCE` (`kTextOverline`, `textSecondary`) and the file name (`kTextBody`, `text`); middle-elided only when it does not fit, full name in the tooltip |
| Waveform well | 736 x 96 | `Theme.sunken`, 1 px `borderSubtle`, radius `kRadius` (4); min/max line per pixel column in `textSecondary`, not a texture |
| Hit ticks | 8 x 96 hit area per hit | inside the well; section 3 row 15 |
| Region body | edge to edge of region | confirmed: `kSelectionFill`, 1 px `kAccent`; suggested: no fill, 1 px dashed `borderStrong` |
| Region handle | hit 24 x 96, line 2 px | as `tone-match.md` section 2.2 |
| Region readout | 240 x 16 | `Region 20.0 s  (5.0 to 30.0 s)`, `kTextSmall`, `textSecondary` |
| Suggest / Use region | 96 x 24 each | Suggest: secondary; Use region: primary |
| Print row | 736 x 24 | optional second zone for case C (section 3 row 7) |
| Case row | 3 segments of 240 x 28 | section 3 row 8 |
| Isolation row | 736 x 24 | checkbox 16 x 16, label, backend combo 140 x 24, `Used:` readout 240 x 16 |
| HPSS warning | 736 x 16 | `kTextSmall`, `kCaution`; shown only when HPSS is the backend in use or selected |
| Hits row | 736 x 24 | eight chips of 80 x 24, gap 8: 8 x 80 + 7 x 8 = 696; readout right, 240 x 16 |
| Status line | 736 x 16 | `kTextSmall`; carries the state sentences of section 7 |

The case row shows the expected level under each segment in the segment's own
text (`C Capture - exact`, `S Isolated - matched`, `M Mix - approximate`); the
level words are the tier names of section 5.

### 2.3 Results area

| Part | Size (px) | Detail |
|---|---|---|
| Progress row | 736 x 24 | phase readout, count, bar 736 x 8 in its own row below; hidden when there is no search |
| Stop-when-good-enough row | 736 x 16 | checkbox 16 x 16, default on |
| Cancel search | 104 x 32 | visible while searching; section 8.4 |
| Tier badge | 96 x 20, radius 4 | text `Exact capture`, `Matched`, `Approximate` or `Not reached`; 1 px `borderStrong` outline, text `text`, no fill (it is not a verdict colour) |
| Feature row | 736 x 40 | line 1 (24 px): name 120 (`kTextBody`), bar min 200 x 10, yours 96, reference 96, tolerance 80, chip 72 x 20; line 2 (16 px, optional): sub-measure, `kTextSmall`, `textSecondary` |
| Meter bar | min 200 x 10 | `Theme.sunken`; fill = distance / (2 x tolerance), capped at 100 %; tick at 1 x tolerance; fill = verdict token |
| Verdict chip | 72 x 20, radius 4 | `WITHIN`, `CLOSE`, `BEYOND` (`kTextCaption`, bold); fill = verdict token, text `textOnAccent` |
| Body residual line | 736 x 16 | section 6.2; `kTextSmall`, `textSecondary` |
| Chain title | 736 x 20 | `PROPOSED CHAIN` (`kTextOverline`); during a search: `best so far` |
| Shape row | 5 cards x 120 x 96, gap 8: 632 px | section 2.4 |
| Timbre card | 360 x 96 | section 2.4 |
| Voice card | 368 x 96 | section 2.4; reserved, disabled |

Verdict scale is the analyzer's (`verdict_for`, as in `tone-match.md` 2.3):
within = distance <= 1 x tolerance; close = <= 2 x; beyond = more. The word is
always shown with the colour.

### 2.4 Chain cards (one per stage)

| Card | Size (px) | Stage | Detail |
|---|---|---|---|
| Gate | 120 x 96 | Shape | role `Gate`; readouts: threshold, release |
| Transient | 120 x 96 | Shape | role `Transient`; readouts: attack, sustain (dB) |
| Compressor | 120 x 96 | Shape | role `Compressor`; readouts: threshold, ratio |
| EQ | 120 x 96 | Shape | role `EQ`; name `4 bells`; readouts: the two bells with the largest gain |
| Saturator | 120 x 96 | Shape | role `Saturator`; readout: drive (dB) |
| Timbre | 360 x 96 | Timbre (neural) | role `Timbre`; name line: model id (first 8 hex of the sha256) or `no model`; readout: variant (Off, Auto, Feather, Eco); a `NC model` tag when its licence says so (section 2.6) |
| Voice | 368 x 96 | Voice (reserved) | role `Voice`; name line `pending owner decision`; readout `blend 0 %` in `textTertiary`; disabled (section 2.5) |

Card common: fill `raised`, 1 px `borderSubtle`, radius `kRadius`; selected:
1 px `kAccent`. Role line 16 px `kTextSmall` `textSecondary`; name line 20 px
`kTextBody` `text`; readouts 2 rows x 20 px, `kTextSmall`, tabular numerals.
Edited dot 6 x 6 at top right, `kCaution`, when the owner changed a value after
the match. A card's full parameters open below the row as ADR-0304 cells
(`insertCellMin` 88 px, `insertCellMax` 132 px, `insertSlotHeight` 16); the
section folds as in the insert panel.

Two meanings of the chain, one window: **Apply** writes one insert, `Tone
Match Drum`, with the Shape stages and the Timbre stage inside the plugin (the
Shape cards are the plugin's internal stages, not separate inserts).
**Apply native** writes the ADR-0311 native chain of the class profile as
separate native inserts, no Timbre (the fallback). The cards show the plugin's
Shape; the footer says which one Apply does. The native chain's insert count
depends on the profile's EQ split (section 11, question 11).

### 2.5 Voice card (reserved, disabled)

The Voice space is in the layout from the first release so that D4 (owner
veto pending) does not move anything. Its card is a ghost: no fill, 1 px
dashed `borderStrong`, text `textTertiary` on `panel`, the label
`Voice - pending owner decision`. No control in it is enabled. Its tooltip:
`Voice waits for the owner's decision. Until then Timbre and Shape carry the
match, and the f0 of the body stays a residual.`

### 2.6 NC tag

Label `NC model`, 56 x 16, radius 2, 1 px `kCaution` outline, text `kCaution`
at `kTextCaption` (10). Shown when a model in use has a non-commercial licence
in its manifest (ADR-0066): the drum stem model, the drum-piece model, or the
neural Timbre model. Tooltip: `This model's licence is non-commercial. Check it
before you use the result commercially.` It is absent when no such model is
used. It never names a product, an artist or a file.

### 2.7 Footer

| Part | Size (px) | Detail |
|---|---|---|
| A/B/C toggle | 3 segments of 88 x 28, gap 8: 280 px | `Reference` (A), `Mine` (B), `Native` (C: the ADR-0311 native chain); selected `kAccent` fill, `textOnAccent` |
| Preview mode | 2 segments of 96 x 24 | `Hits` (looped hit sequence) and `In context` (the region); section 8.5 |
| Loudness readout | flexible text | `Loudness matched: Mine +0.8 dB`; `Loudness matched: 0.0 dB` when already equal |
| Cancel | 88 x 32 | secondary (`raised`, `text`) |
| Apply native | 128 x 32 | secondary; writes section 2.4 native inserts; disabled per section 7 |
| Apply | 104 x 32 | primary (`kAccent`, `textOnAccent`); writes the neural insert; disabled per section 7 |

## 3. Controls

Columns: control | parameter id | range | unit | taper | size px at 1x | colour
token. Ids are proposed: the plan fixes names of stages and metrics, not the
final ids. ADR-0325 (report keys and plugin parameter ids) fixes them; the
dsp-engineer confirms ranges and tapers (section 11, question 4).

| # | Control | Parameter id | Range | Unit | Taper | Size px | Colour token |
|---|---|---|---|---|---|---|---|
| 1 | Class selector | `class` (`kick` \| `snare`) | 2 choices | enum | - | 2 x (96 x 28) | selected `kAccent`; text `text` |
| 2 | Reference drop zone | file (WAV/BWF, as the analyzer reads) | file at least 5 s | - | - | 736 x 96 | `sunken`, `borderSubtle` |
| 3 | Region start | `region_start_s` | 0 to (end - 5.0) | s, 0.1 | linear | handle 24 x 96 | `kSelectionFill`, `kAccent` |
| 4 | Region end | `region_end_s` | (start + 5.0) to min(start + 30.0, length) | s, 0.1 | linear | handle 24 x 96 | as row 3 |
| 5 | Region length | derived (E - S) | 5.0 to 30.0 | s, 0.1 | - | readout 240 x 16 | `textSecondary` |
| 6 | Suggest / Use region | - (suggests 20 s with most clean hits, least other energy) | default 20.0 s | s | - | 96 x 24 each | `raised`, `text` / `kAccent` |
| 7 | Processed print zone | `print_path` (optional, same hits) | file, same length as region | - | - | 736 x 24 | `raised`, `text` |
| 8 | Case selector | `case` (`capture` \| `isolated` \| `mix`) | C needs a print; S and M from detector; M is "This is a mix" override | enum | - | 3 x (240 x 28) | selected `kAccent`; C unavailable `textTertiary` |
| 9 | Isolation toggle | `isolate` (`none` \| backend) | on = backend chosen, off = `none` | bool | - | 16 x 16 + label | `kAccent` when on |
| 10 | Isolation backend | `isolate` = `stem` \| `hpss` | `Drum stem model` only when installed; `HPSS (local)` always | enum | - | 140 x 24 | `raised`, `text`; unavailable `textTertiary` |
| 11 | Isolation used | derived, from the report | `Drum stem model` \| `HPSS (local)` | text | - | 240 x 16 | `textSecondary` |
| 12 | NC tag | model manifest licence (ADR-0066) | shown when applicable | - | - | 56 x 16 | `kCaution` |
| 13 | Hit chip k (k = 1 to 8) | hit rank by clean score; `hit_index` | 8 used, rest greyed | count | - | 80 x 24 | `raised`, `text`; used `kAccent` outline |
| 14 | Hit marker | per onset, in the well | 8 used; clean others; excluded | - | - | 8 x 96 hit area; line 2 px used, 1 px other | `kAccent` used; `textSecondary` clean; `borderStrong` excluded (dashed) |
| 15 | Used count | derived | 0 to all clean hits | count | - | 240 x 16 | `textSecondary` |
| 16 | Match | runs `sonora-analyze tonematch-drum` (ADR-0325) | enabled per section 7 | - | - | 96 x 32 | `kAccent`, `textOnAccent` |
| 17 | Stop when good enough | `stop_when_good_enough` | on / off, default on | bool | - | 16 x 16 + label | `kAccent` when on |
| 18 | Cancel search | cancels the run (exit 130 or equivalent) | visible while searching | - | - | 104 x 32 | `raised`, `text` |
| 19 | Phase readout | `phase` | `baseline` \| `shape` \| `timbre` \| `voice` \| `verify` | enum | - | text, 240 x 16 | `text` |
| 20 | Progress bar | `evaluations` / `budget` | 0 to 400 (`budget` from the report) | count | linear | 736 x 8 | `sunken`, `kAccent` |
| 21 | Tier badge | `tier` | Exact capture \| Matched \| Approximate \| Not reached | enum | - | 96 x 20 | `borderStrong`, `text` |
| 22 | Meter bar | distance / (2 x tolerance) | 0 to 100 % | % | linear | min 200 x 10 | verdict token |
| 23 | Verdict chip | `verdict` (`green`, `amber`, `red`) | WITHIN, CLOSE, BEYOND | word | - | 72 x 20 | verdict token |
| 24 | Shape cards (5) | stage ids in section 3.1 | 5 cards | - | - | 120 x 96 each, gap 8 | `raised`, `borderSubtle` |
| 25 | Timbre card | model asset sha256 (read-only here, ADR-0323/0325) | one model or none | - | - | 360 x 96 | `raised`, `borderSubtle` |
| 26 | Timbre variant | `timbre_variant` | 0 Off, 1 Auto, 2 Feather, 3 Eco; default 1 | choice | stepped | 4 segments of 56 x 24 in the card | `kAccent` selected |
| 27 | Voice card | `voice_blend` (reserved, inert) | 0 to 1, default 0 | % | linear | 368 x 96 | `textTertiary`, `borderStrong` dashed; disabled |
| 28 | Edited dot | - | shown after a value changes | - | - | 6 x 6 | `kCaution` |
| 29 | A/B/C toggle | `ab` (`reference` \| `mine` \| `native`) | 3 choices | enum | - | 3 x (88 x 28) | `kAccent` selected |
| 30 | Preview mode | `preview_mode` (`hits` \| `in_context`) | 2 choices | enum | - | 2 x (96 x 24) | `kAccent` selected |
| 31 | Loudness readout | derived loudness difference, preview only | dB, 0.1 | dB | - | text | `textSecondary` |
| 32 | Cancel (close) | - | - | - | - | 88 x 32 | `raised`, `text` |
| 33 | Apply native | writes section 2.4 native inserts (ADR-0311) | enabled per section 7 | - | - | 128 x 32 | `raised`, `text` |
| 34 | Apply | writes the neural insert (ADR-0325) | enabled per section 7 | - | - | 104 x 32 | `kAccent`, `textOnAccent` |
| 35 | Help | - | - | - | - | 24 x 24 | `textSecondary` |

Minimum hit target 24 px everywhere; keyboard focus ring 1 px `kAccent`
outside the control. Hit chips are 24 px high on purpose: the chip is the
play target.

### 3.1 Plugin parameters shown in the cards

Ids, ranges and defaults are the contract's `kSpecs` as the drum faceplate spec
reads them (`docs/design/faceplate-tonematch-drum.md` section 3, from PR #1111,
not merged: re-check against the merged `kSpecs`). Tapers are this spec's
proposal, which `dsp-engineer` confirms (the contract holds ranges only).
Each control is an ADR-0304 cell in the card's folded section.

| Stage | Parameter id | Range (default) | Unit | Taper | Colour token |
|---|---|---|---|---|---|
| Plugin | `input_db` | -24 to +24 (0) | dB | linear | `text` |
| Plugin | `shape_amount` | 0 to 1 (1) | % | linear | `text` |
| Gate | `gate_threshold_db` | -96 to 0 (-96 = off) | dB | linear | `text` |
| Gate | `gate_range_db` | -80 to 0 (-80) | dB | linear | `text` |
| Gate | `gate_release_ms` | 1 to 2000 (100) | ms | log | `text` |
| Transient | `transient_attack_db` | -15 to +15 (0) | dB | linear | `text` |
| Transient | `transient_sustain_db` | -15 to +15 (0) | dB | linear | `text` |
| Compressor | `comp_threshold_db` | -60 to 0 (0) | dB | linear | `text` |
| Compressor | `comp_ratio` | 1 to 20 (1) | :1 | log | `text` |
| Compressor | `comp_attack_ms` | 0.05 to 300 (10) | ms | log | `text` |
| Compressor | `comp_release_ms` | 5 to 3000 (150) | ms | log | `text` |
| EQ | `eq1_freq_hz` ... `eq4_freq_hz` | 20 to 20000 (60, 400, 2500, 8000) | Hz | log | `text`, `textSecondary` |
| EQ | `eq1_gain_db` ... `eq4_gain_db` | -18 to +18 (0) | dB | linear | `text`, `textSecondary` |
| Saturator | `sat_drive_db` | 0 to 36 (0) | dB | linear | `text` |
| Timbre | `timbre_variant` | 0 Off, 1 Auto, 2 Feather, 3 Eco (1) | choice | stepped | `kAccent` selected |
| Voice (inert) | `voice_blend` | 0 to 1 (0) | % | linear | `textTertiary` |
| Voice (inert) | `voice_sensitivity`, `voice_delay_ms`, `voice_polarity` | 0 to 1 (0.5); -5 to +5 (0); 0 or 1 (0) | %, ms, switch | linear | `textTertiary` |
| Plugin | `aligned` | 0 off, 1 look-ahead (0) | switch | stepped | `kAccent` when on |
| Trim | `trim_low_db`, `trim_low_mid_db`, `trim_high_mid_db`, `trim_high_db` | -12 to +12 (0) | dB | linear | `text` |
| Plugin | `output_db` | -24 to +12 (0) | dB | linear | `text` |
| Plugin | `mix` | 0 to 1 (1) | % | linear | `text` |

Two differences from the plan, kept as open questions (section 11):

- The plan's Shape order is gate, EQ pre, transient, compressor, saturator, EQ
  post (`planning/plans/ai.tone_match_drums.md` section 1, S4d). The contract
  has one set of four bells. The cards show the contract's stages; the window
  shows one EQ card with four bells, placed in the contract's reading order.
- The contract has no saturator mode and no gate hold; neither is shown.

The Timbre stage has no searched value; `timbre_variant` is its only control
here. Voice is inert in the contract (`kVoiceAvailable = false`): its
controls exist and are drawn disabled, as section 2.5 says.

## 4. Metric and tiers by case

The tiers come from the neural plan (section 1.2). The window shows, for each
row, the tolerance of the selected case: a row that misses its gate drops one
tier, and the window says why.

| Feature | M: ADR-0311 tolerance (Approximate) | S: gate (Matched) | C: gate (Exact capture) |
|---|---|---|---|
| Attack (10 to 90 % rise) | 1 ms | 0.5 ms | 0.5 ms |
| Attack (prominence, peak to 50 ms RMS) | 1.5 dB | 1.0 dB | 1.0 dB (assumed) |
| Body level | 2 dB | 1.5 dB | 1.5 dB (assumed) |
| Body f0 | residual only | 3 %, with Voice; residual without | as S (assumed) |
| Sub (kick only) | 2 dB | 1.5 dB | 1.5 dB (assumed) |
| Click / wires (kick 2 to 6 kHz; snare 2 to 10 kHz) | 2 dB | 1.5 dB | 1.5 dB (assumed) |
| Wires flatness (snare only) | 0.05 | not gated (assumed) | not gated (assumed) |
| Ring (snare only, 200 Hz to 1 kHz) | 3 dB | not gated (assumed) | not gated (assumed) |
| Decay (T-20 dB) | 15 % | 10 % | 5 % |
| Spectrum (1/12 oct, 30 Hz to 12 kHz, RMS diff) | 1.5 dB | 1.0 dB | 0.5 dB |
| Saturation (crest) | 1.5 dB | 1.0 dB | 1.0 dB (assumed) |
| Saturation (H2 / H3 rel. H1) | 3 dB | 2 dB | 2 dB (assumed) |
| Waveform error (ESR, held-out 20 % of hits) | - | - | 0.03 max |

"Assumed" marks a value this spec copies from S, not a plan value; the
dsp-engineer confirms it. "Not gated" rows still show value and reference, with
a grey chip.

Tier words: **Exact capture** needs every C row and the ESR; **Matched** needs
every S row; **Approximate** needs the M tolerances (and is the highest tier
with HPSS); **Not reached** is anything below M, and the window keeps the best
of {neural, native chain} and never claims a match.

## 5. Report rows

### 5.1 Feature rows (eight, always shown; a row not used by the class is greyed)

| Row | Measure (per hit, mean of clean hits) | Kick | Snare |
|---|---|---|---|
| Attack | rise 10 to 90 % (ms); prominence (sub-row, dB) | used | used |
| Body | body level rel. total (dB); f0 (sub-row, Hz) | used | used |
| Sub | 30 to 60 Hz energy rel. total (dB) | used | not used |
| Click / wires | kick: 2 to 6 kHz level; snare: 2 to 10 kHz noise level + flatness (sub-row) | used | used |
| Ring | narrowband peaks 200 Hz to 1 kHz persisting > 80 ms, level | not used | used |
| Decay | T-20 dB of the envelope (%) | used | used |
| Spectrum | 1/12 oct, 30 Hz to 12 kHz, mean removed, RMS diff (dB) | used | used |
| Saturation | crest (dB); H2 / H3 rel. H1 (sub-row, dB) | used | used |

Report keys are reserved by ADR-0325; this spec does not invent them.

### 5.2 Body and the f0 residual

With Voice off (always, until the owner decides), the Body row is a level
verdict only. The f0 is shown on the residual line under the row, in the form:

> Body pitch: reference 52 Hz, yours 61 Hz - only Voice can reach it

The residual line is `textSecondary`, not a verdict, and it is never hidden
while Voice is off. With Voice on (a later state, D4), the f0 gets its own row
with tolerance 3 % and the blend percentage is shown on the Voice card.

## 6. States

Each state has one status line (`kTextSmall`, section 2.2) and a fixed set of
enabled controls. Strings are exact; the analyzer's first message line is
appended after `:` when it gives one.

| State | Trigger | Status line | Shown | Enabled |
|---|---|---|---|---|
| Empty | no reference | `Drop a reference recording here, or choose a file.` | drop zone hint | Choose file, class, Help |
| No region | reference loaded, no region confirmed | `Mark 5 to 30 s where the drum plays.` | dashed suggestion | handles, Suggest, Use region |
| Class mismatch | class and detector disagree (e.g. snare found under Kick) | `Class mismatch: the reference looks like a snare, the class is Kick.` | class selector with `kCaution` outline | class (to change), Choose file, Help |
| Ready | region confirmed | `Ready. Match runs offline; no network.` | Match | Match, Case, Isolation, Hits |
| Analysing | search running | `Searching. The best chain so far is shown.` | progress, meters labelled `best so far`, phase | Cancel search, Stop when good enough |
| Matched | every row within tolerance (case gates) | `Matched: every feature within tolerance.` | chain, tier `Matched` or `Exact capture` | Apply, Apply native, A/B/C, Cancel |
| Partly matched | at least one CLOSE or BEYOND | `Partly matched: 2 features beyond tolerance. Residuals show what the chain cannot reach.` | amber and red rows with notes | Apply, Apply native, A/B/C, Cancel |
| Not reached | best chain below M | `Not reached: the best chain is kept and the residual shows what it cannot reach.` | tier `Not reached`, residuals | Apply native, A/B/C, Cancel |
| Budget reached | `stopped_at_budget` true | `Stopped at budget: 400 of 400 evaluations. Best chain found; not converged.` | as partly matched, with the budget text | as partly matched |
| Too few clean hits | fewer than 4 clean hits (`N` default 8) | `Too few clean hits: 3 of 4 needed. Pick another region.` | hit strip with excluded hits; Match off | Choose region, Suggest, Cancel |
| Hit excluded by the owner | owner clicked a hit off before Match | `1 hit excluded by you. Used hits: 7 of 8.` (count varies) | excluded tick dashed | hits (before Match only) |
| HPSS in use | HPSS chosen (or the stem model not installed and HPSS as the pick) | `HPSS (local) limits the result to Approximate.` | warning row 16 px, tier capped at Approximate | as the state it is in |
| No model | stem backend selected, not installed | `Drum stem model not installed. Choose HPSS (local) to continue.` | backend combo marked | HPSS pick, Cancel; Match off until the pick |
| No print for Capture | C selected, no print zone | tooltip on C: `Add the processed print of the same hits to use Capture.` | C segment disabled | S, M, Cancel |
| Reference invalid | file cannot be read as audio | `This file cannot be read as audio.` | drop zone error, name kept | Choose file, Cancel |
| Reference too short | length under 5.0 s | `The file is shorter than 5 s.` | - | Choose file |
| Region silent | region has no signal | `The region has no signal. Mark another region.` | region outline `textSecondary` | handles |
| Sample rate converted | not at 48 kHz | `Analysed at 48 kHz: the file is converted for the analysis.` | status line (information) | as ready |
| Cancelled, baseline kept | cancel, and no search result beat the baseline | `Search cancelled. The baseline chain is kept: no search result beat it.` | progress frozen, baseline chain | Match (again), Apply native, Cancel |
| Cancelled, best kept | cancel, and the best so far beats the baseline | `Search cancelled. Best chain so far kept: it beats the baseline.` | progress frozen, best chain, tier as found | Apply, Apply native, Match (again), Cancel |
| Interrupted | analyzer ended before it wrote a report | `Search interrupted: the analyzer stopped before it wrote a report. No chain kept.` | none | Match (retry), Cancel |
| Error | any other failure | `Match failed: ` + the analyzer's first message line | none | Match, Cancel |
| Edited | a chain value changed after the match | `Edited after the match: the residuals are from the search, not from your edit.` | edited dots, residuals greyed | Apply, Apply native, A/B/C, Cancel |
| Not enough slots (neural) | fewer than 1 free insert slot | `Needs 1 free insert slot; this track has 0.` | Apply disabled | Apply native (if slots allow), Cancel |
| Not enough slots (native) | fewer than the profile's native insert count (question 11) | `Needs 5 free insert slots; this track has 2.` (the count is the profile's) | Apply native disabled | Apply, Cancel |
| Voice pending | always, until D4 | tooltip on the Voice card (section 2.5) | ghost card | none in the card |
| Applied | Apply or Apply native done | `Applied as one undo step. Undo restores the track's inserts.` | footer: Open insert panel, Close | Open insert panel, Close |

Wording rule: the words `Stop` and `Cancel` are not mixed. `Cancel search` ends
a run and keeps what the run's rules keep (section 8.4); `Cancel` in the footer
closes the window and writes nothing.

## 7. Enabled rules (summary)

- Match: reference, region, class and case set; isolation backend available
  (not `No model`); the hit set has at least 4 clean hits; no search running.
- Apply: a result exists (Matched, Partly matched, Not reached, Budget or
  Cancelled with a kept chain); the track has the free slot for one insert.
- Apply native: a result exists; the profile's native insert count of free slots; no Timbre written.
- A/B/C: a result exists for `Mine` and `Native`; `Reference` is always
  available once a region is confirmed.
- Hits: clickable (to play) at any time; clickable (to exclude) only before a
  Match. After a Match, changing hits needs a new Match.
- Class: changing the class clears the result and the region stays.

## 8. Behaviour

### 8.1 Reference and region

- Drop a file on the window or on the zone, or Choose file. One reference at a
  time. A new file replaces the old one and clears region, hits, progress and
  result.
- The file name is shown as given. The window never parses it for a name, an
  artist or a product.
- Region handles follow `tone-match.md` 5.2: linear axis, 5 s minimum, 30 s
  maximum, file edges; Left and Right move 0.1 s, Shift with them 1.0 s.
- Suggest picks the 20 s with the most clean hits and the least other energy.

### 8.2 Case, class and isolation

- Class is read from the track name when the window opens (`Kick` or `Snare`);
  the owner confirms it. A detector check runs on the reference; a mismatch
  shows the class mismatch state.
- Case: S or M from the detector (drum dominance and piece score). `This is a
  mix` forces M. C is enabled only with a print zone file of the same hits; the
  window does not check that the print is the same take beyond its length.
- Isolation default: `Drum stem model` when installed, else `HPSS (local)`. A
  stored `stem` with the model gone is the `No model` state, never a silent
  fallback (ADR-0066).
- `HPSS (local)` always shows the warning row: it caps the tier at Approximate.
  The `Used:` readout always names the backend that ran.

### 8.3 Hits

- Hits are the onsets of the class's kind, cleaned: no other onset, no cymbal
  crash, no bass note onset in the window. Clean hits are scored; the top 8 are
  `used` (N default 8, minimum 4). Others are grey, excluded ones dashed.
- Click a hit chip: play that hit through the audition output. The chip is 24
  px high because it is the play target.
- Click a marker on the waveform before Match: exclude or include the hit. The
  count readout updates; the 8 used are the best 8 of what is left.

### 8.4 Search, progress and cancel

- The phases are `baseline` (ADR-0311 native search, score to beat), `shape`
  (fixed DSP fit), `timbre` (neural fit), `verify` (through the C++ path). The
  voice phase is not shown while the stage is reserved.
- The count is the only progress signal: `Evaluations 132 / 400`. No ETA is shown
  (section 11, question 2).
- `Stop when good enough` (default on) ends the search once every row is within
  tolerance of the selected case.
- `Cancel search` ends the run and keeps what the rules keep: the best chain
  so far if it beats the baseline, else the baseline (states `Cancelled, best
  kept` and `Cancelled, baseline kept`). Cancel never writes to the track.
- The window cannot be closed while a search runs (Cancel search first).

### 8.5 A/B/C, preview and loudness

- A = reference hits (or, in context, the reference region). B = the owner's
  hits through the proposed plugin chain. C = the owner's hits through the
  native chain (ADR-0311).
- Loudness: per hit, the quieter of the two sides is raised to the louder's
  loudness, measured with the analyzer's loudness normalisation. The readout
  shows the dB applied to the quieter side. The preview gain is not written to
  the track.
- `Hits` loops the used hits in sequence; `In context` plays the region. A/B/C
  switch with no gap; the loop does not restart on a switch.
- Preview is rendered offline by the same processors as the search. The track
  is not touched.

### 8.6 Apply

- Apply writes one insert, `Tone Match Drum`, with the Shape and Timbre values
  shown (including edits): one undo group, named `Tone Match Drum: kick` or
  `Tone Match Drum: snare`. Undo restores the strip bit-exactly.
- Apply native writes the class profile's native chain as native inserts in
  the profile's order, one undo group, named `Tone Match: kick` or
  `Tone Match: snare`. No Timbre. The count is open question 11.
- Both go to the track's first free insert slots. The window stays open in
  `Applied`; Open insert panel selects the track's strip.

### 8.7 Cancel, close and assets

- Cancel closes the window and writes nothing. No take is recorded: the source
  is the owner's track region, which stays as it is.
- The reference is read through a temporary file for the run. The temporary
  files are removed when the run ends. No reference audio is stored: only the
  sha256 of an asset is kept (plan section 3.2).

### 8.8 Keyboard focus order

Choose file, region handles, Suggest, Use region, class, print zone, case,
isolation, backend, hits, Match, Stop when good enough, Cancel search, A/B/C,
preview mode, Cancel, Apply native, Apply. Enter runs Match when it is enabled.
Escape is Cancel search while searching, Cancel otherwise.

## 9. Integration with the insert panel (ADR-0304)

- Opened from the insert menu of a kick or snare track, as a menu item
  `Tone Match Drum...`. A separate window; it does not replace the insert panel.
- Parameter cells are the ADR-0304 cells: name (two lines, then elided with
  tooltip), control, readout (never elided). Tokens: `insertSlotHeight` 16,
  `insertCellMin` 88, `insertCellMax` 132, `insertPanelMinWidth` 360,
  `insertPanelMaxWidth` 720.
- A choice with at most six steps is segments; otherwise a drop-down
  (`choose_choice_style`, `panel_layout.h`).
- After Apply, the strip's insert panel shows the same plugins and values; the
  folded state is remembered per plugin kind, as the panel already does.

## 10. Colour tokens and themes

Two themes, **modern** (saturated) and **classic** (muted), as in
`tone-match.md` section 7. The verdict tokens are the same three, with the same
values and contrast (`toneWithin`, `toneClose`, `toneBeyond`); this spec adds
none. The classic column waits for the theme switch, which is not in code
(`tone-match.md` section 9, question 5).

Tokens used here (all exist): `Theme.panel`, `raised`, `sunken`, `window`,
`borderSubtle`, `borderStrong`, `text`, `textSecondary`, `textTertiary` (on
`panel` only, never on `raised`), `textOnAccent`, `kAccent`, `kRecord` (not used
here), `kCaution` (NC tag, edited dot, HPSS warning, class mismatch outline),
`kSelectionFill` (region body). `kAlarm` is not used.

Colour meaning rules:

- The tier badge has no fill: a tier is not a verdict. Verdict colours appear
  only on meter bars and chips.
- `kCaution` is used for warnings (HPSS, NC, class mismatch). It is not used
  for a red verdict, so an amber verdict and a caution note never share a
  surface in one row.
- Disabled text (`textTertiary` on `panel`) is the only grey used for disabled
  items; the Voice card keeps its label readable.

## 11. Open questions (each with the recommended default)

| # | Question | Default taken here | Who decides |
|---|---|---|---|
| 1 | One insert or the stages as inserts for Apply? | Apply = one insert with Shape and Timbre inside the plugin; Apply native = the native chain of the profile, no Timbre | architect (plan section 1.3, 5) |
| 2 | ETA in progress? The neural plan says "phase with ETA"; the guitar spec says no ETA (wall clock rule). | No ETA: phase and count only | architect (plan wording vs `tone-match.md` 5.4) |
| 3 | Voice card: show disabled (this spec, owner request) or hidden (neural plan section 6: "hidden when D4 is not merged")? | Shown disabled with `pending owner decision`, space reserved from the first release | architect (plan section 6 amendment); owner veto stays on D4 |
| 4 | Tapers of the parameters in section 3.1 (ranges are the contract's) | Tapers proposed here as in section 3.1; ranges re-checked when PR #1111 merges | dsp-engineer |
| 5 | Default isolation backend when the stem model is installed | the stem model (plan section 1.3, guitar spec question 3 wording) | architect |
| 6 | Whether the model name is shown | Manifest display name when the owner installed it, else `drum stem model`; never an upstream project name in the window | architect, owner |
| 7 | Hit exclusion after a Match | Not allowed: a new Match is needed | architect |
| 8 | Save as preset | Out of this window's first release; plan section 1.3 item 8 ("Save as Drum Tone preset") is a follow-up, owner names the preset | architect |
| 9 | Which Shape stage cards show a readout by default | the two strongest values per stage (section 2.4) | ui-engineer |
| 10 | Class mismatch rule | The detector's drum-dominance and piece score; a mismatch is shown, never blocks Match | architect |
| 11 | EQ split and native insert count: the plan (S4d) wants pre and post EQ of four bands each; the contract has one EQ of four bells. Which native chain does Apply native write? | Window shows one EQ card (contract); Apply native writes the profile's chain as the profile defines it; the count is shown in the state, never assumed to be six | architect, dsp-engineer (plan S4d vs PR #1111) |

## 12. Handoff

- `ui-engineer` (slice D3b, `ui/tone_match/`): build sections 1 to 9. Reuse the
  guitar window code for the header, reference block, status line, meter rows,
  footer and chain cards; the drum window adds the class selector, case row,
  isolation row, hit strip and hit chips, the feature rows of section 5, the
  Shape cards, the Timbre card and the reserved Voice card. Unit tests on the
  view model for each row of section 6 (the states, not the pixels). Layout
  measured at 680, 760 and 720 px wide.
- `dsp-engineer`: confirm section 3.1 tapers and the re-check of the ranges, the tolerances in section 4 marked "assumed", and the verdict scale.
- `plugin-engineer` (ADR-0325, ADR-0326): confirm the parameter ids, the
  report keys of section 5.1, the one-insert Apply (section 8.6), and that
  Apply native maps to existing insert operations with one undo group.
- `architect`: decide questions 1 to 3 and 10 of section 11 and amend plan
  section 6 for the Voice card if question 3 is accepted.
- `visual-designer`: no screenshot to commit. If the owner wants a render, it
  goes to `docs/images/` and is ignored by git (generated screenshot rule).

## 13. Unverified

- Font metrics, text clipping and DPI scaling. The status line, the chip text,
  the role line of the cards and the 80 x 24 hit chips are the first to clip.
  Measure at 680, 760 and 720 px wide.
- The hit chips and the 8 x 96 hit areas at 24 px minimum on a scaled display.
- Contrast of the classic column and of any light column: computed, not on
  screen.
- Render cost of the waveform well with hit ticks at a 30 s region; no texture
  is used, and the cost is not measured.
- Whether the Voice card's ghost style reads as disabled and not as broken on
  a real render (ui-engineer checks on a render).
- The plan's ADR numbers (ADR-0311, ADR-0325, ADR-0326, ADR-0327) are reserved;
  none is on main when this spec is written.
