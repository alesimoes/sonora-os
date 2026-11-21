# Vocal Glue window - visual spec (ai.vocal_glue, slice D)

Plan: `planning/plans/ai.vocal_glue.md` (sections 1, 2, 6, 12). Decisions:
`brain/decisions/ADR-0312-vocal-glue-seat.md` (Seat: features, tolerances,
proposal, report) and `brain/decisions/ADR-0313-vocal-glue-harmony-layer.md`
(Harmony: key, voices, render, report, the PR-B amendment). Research:
`brain/research/2026-11-20-vocal-glue-ai.md`. Sibling specs:
`docs/design/tone-match.md` (the feature/verdict/A-B pattern we copy) and
`docs/design/mix-assistant-window.md` (the window, footer and status pattern).
Rules: `.claude/rules/design-faceplates.md`, skill `faceplate-design`.

Text only: no image is committed (owner, 2026-11-13). Everything here is an
original layout: no photo, screenshot, icon, logo or font file is added, so there
is no new licence to note. Fonts are the theme's own (`Theme.fontFamily`, see
`ui/qt/src/theme.h`). Sizes are px at 1x; 1 dp = 1 px at 1x.

The unit is **Vocal Glue**. Its two tabs are **Seat** and **Harmony**. No brand,
product, model, artist or song name appears in any string, tooltip, preset or
example. The track and file names are echoed verbatim and never parsed. The
library that shifts pitch is named in the UI only as "the pitch shifter".

This window is not a faceplate: it is a tabbed form with meters, the same family
as the Tone Match and Mix Assistant windows. It uses no knob art.

## 0. What the window promises (help text, shown on Help)

> Seat measures your vocal against the rest of the session and proposes ordinary
> native inserts, sends and small cuts on other tracks, so the vocal sits in the
> mix. It does not mix the song. Harmony makes a quiet support layer from the
> singer's own voice: it is not a choir and not a new singer. A wrong key makes
> wrong notes, so the key is shown with its confidence and must be confirmed when
> it is uncertain. Your vocal is never changed: every proposal is a diff you
> check, Apply makes one undo step, and the harmony voices are new files.

## 1. Layout

Window: default 760 x 840, minimum 680 x 640, resizable (the Tone Match size, so
the two windows sit side by side). Side padding `Theme.space3` (12). The header,
the tab bar and the footer are fixed; the results area scrolls vertically when
the window is short. Vertical rhythm: `Theme.space2` (8) between blocks,
`Theme.space1` (4) inside a block.

### 1.1 Seat tab

```
+--------------------------------------------------------------------------+
| Vocal Glue - Lead Vox                                        [?]  [x]    |  header 36
| [ Seat ]  [ Harmony ]                                                    |  tabs 32
+--------------------------------------------------------------------------+
| LEAD      Lead Vox                                   [Choose track v]    |  row 24
| BED       23 tracks, summed as the mix plays now, offline                |  row 20
| REGION    30.0 s  (41.0 to 71.0 s)   [Suggest 30 s]  [Use region]        |  row 24
| REFERENCE none (optional)       [Choose file...]  [ ] Vocal in a mix    |  row 24
| Ready. Analysis is offline. Your vocal is not changed.                   |  status 16
+--------------------------------------------------------------------------+
| [ Analyse ]   Evaluations 120 / 300  [=========-----------------]        |  row 32
| SEAT FEATURES                                              WITHIN 4 / 9  |  overline 16
| Vocal to bed   [####|------------]  +2.4 LU   +2 +/- 1 LU    WITHIN      |  row 40
|   residual note, one line                                                |  16
| Level spread   [##|--------------]  2.1 LU    <= 3 LU        WITHIN      |
| Masking        [######|---------]  5.2 dB    <= 4 dB        CLOSE       |
|   ...                                                                    |
| Ducking        off, not judged                                           |
+--------------------------------------------------------------------------+
| PROPOSAL                                                 6 of 8 checked  |  overline 16
| [x] VOCAL CHAIN                                                          |  group 20
|   [x] EQ           HPF 80 Hz   Bell 1 -2.0 dB   Air +1.5 dB        v     |  card 24 (v = edit)
|   [x] De-esser     6.5 kHz   -30.0 dB   range 6.0 dB               v     |
|   [x] Compressor   -20.0 dB   4.0:1   att 10 ms   rel 150 ms       v     |
|   [x] Saturator    drive 4.0 dB   mix 100 %                        v     |
|   [ ] Vocal balance  (optional)                                    v     |
| [x] SENDS (new aux returns)                                              |
|   [x] Glue Room    Reverb  pre-delay 10 ms  decay 1.1 s   send -18.0 dB  v|
|   [ ] Glue Slap    Delay   1/8  feedback 25 %  send -20.0 dB          v  |
| [x] BED CUTS (at most 3, each 3 dB or less)                              |
|   [x] Guitar 1     bell 2.8 kHz  -2.0 dB  Q 1.4                    v     |
|   [x] Keys         bell 3.2 kHz  -1.5 dB  Q 1.0                    v     |
|   [ ] Synth Pad    bell 1.6 kHz  -1.0 dB  Q 0.9                    v     |
| [ ] BUS DUCKING (off by default)                                         |
|     Not needed: masking loss 2.1 dB is under 4 dB.                       |
+--------------------------------------------------------------------------+
| [ Before | After ]  Loudness matched: Before +0.8 dB  [Cancel] [Apply 6]   |  footer 40
+--------------------------------------------------------------------------+
```

The ASCII is a sketch of order and content, not of exact pixels; the sizes are
in section 2.

### 1.2 Harmony tab

```
+--------------------------------------------------------------------------+
| Vocal Glue - Lead Vox                                        [?]  [x]    |
| [ Seat ]  [ Harmony ]                                                    |
+--------------------------------------------------------------------------+
| KEY       D major     confidence 0.82  [========------] 0.50 tick        |  row 28
|           Detected from the mix and the lead's own pitches               |  16
|           Key [ D     v ]  Mode [ major   v ]  [Confirm]  [Use detected]  |  row 28
+--------------------------------------------------------------------------+
| PRESET [ Third above + sixth below          v ]                          |  row 28
| Use  Voice        Interval         Level      Pan          Humanise   |  head 16
| [x]  1            +2  third above  -12.0 dB   R 40 %       >            |  row 28
|        timing 15 ms   pitch 8 ct   vibrato 0.6 (not applied)            |  sub 24
| [x]  2            -5  sixth below  -12.0 dB   L 40 %       >            |  row 28
| [+ Add voice]  2 of 4                                                    |  row 24
+--------------------------------------------------------------------------+
| Low cut 200 Hz   Formant offset 0.0 st   Formants: preserved             |  row 28
| Notes: 3 unvoiced or out-of-scale segments follow the lead at -6 dB.     |  16
| Formants are approximate. Vibrato is not applied in this version.        |  16  caution
| [ Render ]                             [ Preview ]  [ Add as tracks ]    |  row 32
| [Rendering] Shifting voice 1 of 2, note 41 of 96  [======------] [Cancel]|  row 24
| Ready. The lead's file is never written; voices are new files.           |  status 16
+--------------------------------------------------------------------------+
```

## 2. Parts and sizes

### 2.1 Header, tabs and help

| Part | Size px at 1x | Content and rule | Colour tokens |
|---|---|---|---|
| Header | full x 36 (`kBarHeight`) | title `Vocal Glue` at `kTextTitle` 15, then `- ` and the lead's track name (`kTextBody`, `textSecondary`), elided in the middle with the full name in the tooltip | fill `panel`, title `text` |
| Help button | 24 x 24 | opens section 0 in a popover; no modal | glyph `textSecondary` |
| Close | 24 x 24 | same as Cancel (section 5.7) | glyph `textSecondary` |
| Tab bar | full x 32 | two tabs, `Seat` and `Harmony`, 96 x 28 each; selected: label `text`, 2 px underline `kAccent`; not selected: label `textSecondary` | fill `panel` |
| Tab | 96 x 28 | label `kTextBody` 13; keyboard `Ctrl+1` Seat, `Ctrl+2` Harmony | as stated |

Switching tabs keeps the state of both: the Seat results and the Harmony spec
stay as they were. A running job keeps running on its tab (section 5.8).

### 2.2 Lead, bed and region (Seat)

| Part | Size px at 1x | Content and rule | Colour tokens |
|---|---|---|---|
| Lead row | full x 24 | label `LEAD` (`kTextOverline` 9, caps, `textTertiary`); the track name (`kTextBody`, `text`); `Choose track` drop-down 136 x 24 listing the audio tracks | label `textTertiary` on `panel`; drop-down fill `raised` |
| Bed row | full x 20 | label `BED`; `N tracks, summed as the mix plays now, offline` (`kTextSmall` 11, `textSecondary`) | as stated |
| Region row | full x 24 | label `REGION`; readout `30.0 s  (41.0 to 71.0 s)` at 240 x 16; `Suggest 30 s` 96 x 24 (secondary); `Use region` 96 x 24 (primary) | readout `textSecondary`; Suggest `raised` / `text`; Use `kAccent` / `textOnAccent` |
| Region strip | full x 48 | a small time axis of the lead's region: waveform as a min/max line per column in `textSecondary`, region fill `kSelectionFill`, outline 1 px `kAccent` when confirmed, dashed 1 px `borderStrong` when only suggested; no texture | well `sunken`, border `borderSubtle`, radius `kRadius` 4 |
| Reference row | full x 24 | label `REFERENCE`, `none (optional)` or the file name echoed verbatim; `Choose file...` 112 x 24; checkbox 16 x 16 in 24 x 24 `Vocal in a mix` | file name `text`; checkbox `kAccent` when on |
| Status row | full x 16 | one sentence, `kTextSmall` 11 (section 4) | `textSecondary`; warnings `kCaution` |

The reference is optional. Without it the analysis uses the session's own bed
and the region above. With it, the reference region (10 to 30 s, section 3 row
S8) replaces the session's region for the reference measurement only.

### 2.3 Results (Seat)

| Part | Size px at 1x | Content and rule | Colour tokens |
|---|---|---|---|
| Analyse button | 104 x 32 | primary; label `Analyse`; disabled as section 4 says | `kAccent` / `textOnAccent`; disabled `raised` / `textTertiary` |
| Progress | min 200 x 8, count 120 x 16 | `Evaluations 120 / 300`; well `sunken`, fill `kAccent`; hidden when no search has run | `sunken`, `kAccent`, count `kTextSmall` `textSecondary` |
| Overline `SEAT FEATURES` | full x 16 | with the count `WITHIN 4 / 9` (judged features only, section 2.4) right-aligned | `textTertiary`; count `text` |
| Feature row | full x 40 | line 1 (24 px): name 128 wide (`kTextBody`, `text`), bar min 260 x 10, readout 96 wide (tabular), target text 112 wide (`textSecondary`), verdict chip 72 x 20. Line 2 (16 px): the residual note, `kTextSmall`, one line, elided with tooltip | as the meter rows of `tone-match.md` 2.3 |
| Meter bar | min 260 x 10 | well `sunken`; fill = distance / (2 x tolerance), capped at 100 %; tick at 1 x tolerance, 1 px `text` | fill = verdict token |
| Verdict chip | 72 x 20, radius 4 | `WITHIN`, `CLOSE` or `BEYOND` (`kTextCaption` 10, bold); fill = verdict token; text `textOnAccent` on all three | `toneWithin`, `toneClose`, `toneBeyond` |
| Expand | 24 x 24 | chevron; opens the rule line (section 2.4) as a 24 px sub-row | `textSecondary` |
| Ducking off | full x 40 | the row reads `off, not judged` in `textTertiary`; no bar, no chip | `textTertiary` |

The verdict words are always printed with the colour. Verdict scale: as the
analyzer (`verdict_for`, ADR-0309 section 2): within = distance <= 1 x
tolerance; close = <= 2 x; beyond = more. For a ceiling the tolerance is the
ceiling itself, so amber is up to twice the ceiling.

### 2.4 Feature rows (the nine fields of ADR-0312)

The plan's section 1 counts eight meters because `Space` holds two relations.
ADR-0312 has nine fields; this spec shows nine rows, `Space` split into two.

| Row label | Report field | Judged as | Target or limit | Tolerance | Unit |
|---|---|---|---|---|---|
| Vocal to bed | `vocal_to_bed_lu` | abs(value - target) | target +2 LU (control S9) | 1 LU | LU |
| Level spread | `level_iqr_lu` | ceiling | 3 | 3 | LU |
| Masking | `masking_loss_db` | ceiling | 4 | 4 | dB |
| Tonal balance | `tonal_rms_db` | ceiling | 2 | 2 | dB |
| Sibilance | `sibilance_db` | ceiling | 6 | 6 | dB |
| Crest | `crest_db` | band: centre 11, half width 3 | 8 to 14 | 3 | dB |
| Direct to reverb | `direct_to_reverb_db` | band: centre 12, half width 4 | 8 to 16 | 4 | dB |
| Reverb RT60 | `reverb_rt60_s` | ceiling | 1.2 | 1.2 | s |
| Ducking | `ducking_db` | ceiling; judged only when the ducking block is on | 2 | 2 | dB |

Expanded, a row shows the value, the target or band, the tolerance and the rule
in words (for example `ceiling 4 dB: amber up to 8 dB`). The residual note is the
analyzer's own text, printed as given; the window adds no advice of its own.

### 2.5 Proposal (Seat)

| Part | Size px at 1x | Content and rule | Colour tokens |
|---|---|---|---|
| Overline `PROPOSAL` | full x 16 | count `6 of 8 checked` right-aligned | `textTertiary`; count `textSecondary` |
| Group row | full x 20 | `VOCAL CHAIN`, `SENDS (new aux returns)`, `BED CUTS`, `BUS DUCKING`; each with a group checkbox 16 x 16 in 24 x 24 | group label `kTextOverline` `text`; checkbox as section 2.6 |
| Block row (step) | full x 24 | checkbox (16 x 16 in 24 x 24), plugin name (`kTextBody`, our name), one-line summary of the two or three values that matter (`kTextSmall`, tabular), edit chevron 24 x 24 | name `text`, summary `textSecondary` |
| Expanded block | full x 24 per parameter, cells as ADR-0304 | the full parameter list of the step: a flow of cells, `kInsertCellMin` 88 px per column, readout never elided; same rule as `tone-match.md` 2.5 | `text`, `textSecondary` |
| Ducking note | full x 16 | `Not needed: masking loss 2.1 dB is under 4 dB.` when the block is off by the rule; or `Proposed: masking loss 4.6 dB after the EQ.` when on | `textSecondary` |
| Edited dot | 6 x 6 | top right of a block whose value the operator changed after the analysis | `kCaution` |

A block is one of the proposal parts of ADR-0312 section 3: the vocal chain
(`eq`, `deesser`, `compressor`, `saturator`, optional `vocal_balance`), the
sends (`reverb`, `delay` on new aux returns), the bed cuts (at most three `eq`
bells on other tracks, each `gain_db` -3..0, distinct tracks), and the optional
bus ducking (`compressor` with external key from the vocal). Nothing else is
proposed.

Default checks: vocal chain EQ, De-esser, Compressor, Saturator checked; Vocal
balance unchecked (optional); send Glue Room checked; send Glue Slap unchecked;
the three bed cuts checked; bus ducking unchecked and not proposed unless the
rule in section 3 holds.

### 2.6 Harmony rows (key, voices, preset)

| Part | Size px at 1x | Content and rule | Colour tokens |
|---|---|---|---|
| Key readout | 144 x 24 | `D major` (`kTextBody`, `text`); `Key uncertain` in `kCaution` when confidence < 0.50 and not confirmed | `text`; uncertain `kCaution` |
| Confidence bar | 96 x 6 | well `sunken`, fill `textSecondary`, 1 px tick at 0.50 `text`; the numeric readout `confidence 0.82` at `kTextSmall` 11, `textSecondary` | as stated |
| Key drop-downs | 96 x 24 each | `Key` (12 tonic names) and `Mode` (`major`, `minor`) | fill `raised`, text `text` |
| Confirm | 88 x 24 | secondary; sets the key as the operator's | `raised`, `text` |
| Use detected | 104 x 24 | secondary; resets the drop-downs to the detected key | `raised`, `text` |
| Preset drop-down | 224 x 24 | the five presets (section 3 row H5) | fill `raised`, text `text` |
| Voice table head | full x 16 | `Use`, `Voice`, `Interval`, `Level`, `Pan`, `Humanise`; `kTextOverline` 9 | `textTertiary` |
| Voice row | full x 28 | checkbox 16 x 16 in 24 x 24 (`Use`); number (`kTextBody`); interval drop-down 152 x 24; level slider 96 x 16 with readout 64 x 16; pan slider 96 x 16 with readout 56 x 16; humanise expand 24 x 24 | `kAccent` when on |
| Humanise sub-row | full x 24 (shown when expanded) | timing slider 96 x 16 (`ms`), pitch slider 96 x 16 (`ct`), vibrato slider 96 x 16 (disabled, section 4 caution), readouts 56 x 16 each | sliders `textSecondary` with `kAccent` fill; vibrato disabled `textTertiary` |
| Add voice | 96 x 24 | secondary; disabled at 4 voices; `2 of 4` count at the right | `raised`, `text` |
| Formant row | full x 28 | `Low cut` slider 96 x 16 (`Hz`, log); `Formant offset` slider 96 x 16 (`st`); `Formants: preserved` as a fixed label, not a control | as stated |
| Notes block | full x 32 | two lines (`kTextSmall` 11): the count of segments that follow the lead at -6 dB, and the standing warnings of section 4 | `textSecondary`; warnings `kCaution` |

### 2.7 Render, preview and tracks (Harmony)

| Part | Size px at 1x | Content and rule | Colour tokens |
|---|---|---|---|
| Render | 104 x 32 | primary; label `Render` (or `Render 2 voices` when the count is in); disabled as section 4 says | `kAccent` / `textOnAccent` |
| Preview | 96 x 32 | secondary; plays the preview file of the last render (lead centred, voices at their pan); disabled until a render has finished | `raised` / `text` |
| Add as tracks | 128 x 32 | primary; disabled until a render has finished | `kAccent` / `textOnAccent` |
| Progress | full x 8 | `sunken` well, fill `kAccent`; stage label `Shifting voice 1 of 2, note 41 of 96` (`kTextSmall`) | as stated |
| Cancel | 72 x 24 | secondary; visible only while rendering | `raised`, `text` |
| Status row | full x 16 | section 4 | `textSecondary`; warnings `kCaution`; errors `kAlarm` |

## 3. Controls

Columns: control | parameter id (plugin parameter, or the CLI and report key)
| range | unit | taper | size px at 1x | colour token. Plugin ids and
ranges are the descriptors on main (`plugins/native/<name>/src/*.cpp`). Where
the contract names no range, the value is marked **proposed**: `dsp-engineer`
confirms it before the build (section 9).

### 3.1 Seat

| # | Control | Parameter id | Range | Unit | Taper | Size px | Colour token |
|---|---|---|---|---|---|---|---|
| S1 | Choose track (lead) | `--track` (track id) | audio tracks only | name | - | 136 x 24 | `raised`, `text` |
| S2 | Analyse | runs `sonora-analyze vocalglue seat` | enabled per section 4 | - | - | 104 x 32 | `kAccent`, `textOnAccent` |
| S3 | Bed region start | `--region` start (`region_start_s`) | 0 to (end - 10.0) | s, 0.1 | linear | handle 24 x 48 | `kSelectionFill`, `kAccent` |
| S4 | Bed region length | derived | 10.0 to 60.0 (**proposed**; plan says 30 s default around the densest vocal section) | s, 0.1 | - | readout 240 x 16 | `textSecondary` |
| S5 | Suggest 30 s | ADR-0072 style suggestion | default length 30.0 | s | - | 96 x 24 | `raised`, `text` |
| S6 | Use region | confirms S3 and S4 | - | - | - | 96 x 24 | `kAccent` |
| S7 | Reference file | `--ref` (file name echoed verbatim) | a readable audio file | - | - | 112 x 24 | `raised`, `text` |
| S8 | Reference region | `--region A:B` | 10.0 to 30.0 s length (plan, section 0) | s, 0.1 | linear | handle 24 x 48 | as S3 |
| S9 | Target vocal to bed | report key `vocal_to_bed_lu` target | +1.0 to +4.0 (genre default +2.0) | LU, 0.5 | linear | slider 96 x 16 | `textSecondary`, `kAccent` fill |
| S10 | Vocal in a mix | `--isolate hpss` (only backend in the MVP) | on / off | bool | - | checkbox 16 x 16 in 24 x 24 | `kAccent` when on |
| S11 | Analyse progress | `evaluations` / `budget` | 0 to 300 (40 under `SONORA_DSP_QUICK`) | count | linear | 200 x 8 | `sunken`, `kAccent` |
| S12 | Feature meter bar | distance / (2 x tolerance) | 0 to 100 % | % | linear | min 260 x 10 | verdict token |
| S13 | Verdict chip | `verdict` (`green`, `amber`, `red`) | WITHIN / CLOSE / BEYOND | word | - | 72 x 20 | verdict token, `textOnAccent` |
| S14 | Block checkbox | step id (`eq`, `deesser`, `compressor`, `saturator`, `vocal_balance`, `aux.reverb`, `aux.delay`, `cut.1` to `cut.3`, `bus.duck`) | checked 1, unchecked 0 | bool | - | 16 x 16 in 24 x 24 | checked `kAccent`, tick `textOnAccent` |
| S15 | EQ high-pass | `hpf_on`, `hpf_freq` | on/off; 10 to 2000 (default 80) | Hz | log | toggle 16 x 16; cell per ADR-0304 | `text` |
| S16 | EQ bell 1 | `bell1_freq`, `bell1_gain`, `bell1_q` | 20 to 20000 Hz (default 250, the cut is the operator's read of mud); -24 to +24 dB; Q 0.1 to 18 (default 1.0) | Hz, dB, Q | log, linear, log | cells 88 x 56 | `text`, `textSecondary` |
| S17 | EQ bell 2 | `bell2_freq`, `bell2_gain`, `bell2_q` | as S16 (default 1000 Hz); search bound **proposed** -3 to +3 dB | Hz, dB, Q | as S16 | as S16 | as S16 |
| S18 | EQ air shelf | `high_shelf_on`, `high_shelf_freq` (default 10000), `high_shelf_gain`, `high_shelf_q` (0.5 to 1.5) | freq 1000 to 20000 Hz; gain search bound **proposed** -3 to +6 dB | Hz, dB | log, linear | as S16 | as S16 |
| S19 | De-esser frequency | `deesser` `frequency` | 2000 to 16000 Hz (default 6500) | Hz | log | cell 88 x 56 | `text` |
| S20 | De-esser threshold | `deesser` `threshold` | -60.0 to 0.0 dB (default -30.0) | dB | linear | cell 88 x 56 | `text` |
| S21 | De-esser range | `deesser` `range` | 0 to 40 dB (default 12); search bound **proposed** 0 to 12 | dB | linear | cell 88 x 56 | `text` |
| S22 | De-esser ratio | `deesser` `ratio` | 1.0 to 20.0 :1 (default 4.0) | ratio | log | cell 88 x 56 | `text` |
| S23 | Compressor threshold | `compressor` `threshold` | -60.0 to 0.0 dB (default -20.0) | dB | linear | cell 88 x 56 | `text` |
| S24 | Compressor ratio | `compressor` `ratio` | 1.0 to 20.0 :1 (default 4.0) | ratio | log | cell 88 x 56 | `text` |
| S25 | Compressor attack | `compressor` `attack` | 0.05 to 300 ms (default 10) | ms | log | cell 88 x 56 | `text` |
| S26 | Compressor release | `compressor` `release` | 5 to 3000 ms (default 150) | ms | log | cell 88 x 56 | `text` |
| S27 | Compressor make-up | `compressor` `makeup` | -12.0 to +24.0 dB (default 0.0) | dB | linear | cell 88 x 56 | `text` |
| S28 | Saturator drive | `saturator` `drive` | 0 to 36 dB (default 12); proposal bound **proposed** 0 to 12 (low drive) | dB | linear | cell 88 x 56 | `text` |
| S29 | Saturator mix | `saturator` `mix` | 0 to 100 % (default 100) | % | linear | cell 88 x 56 | `text` |
| S30 | Vocal balance (optional) | `vocal_balance` band values (proximity, boxiness, nasal, presence, sibilance, air) | per band as the descriptor gives it; ids not read in this slice | dB | linear | cells as S28 | `text` |
| S31 | Reverb pre-delay | `reverb` `predelay` (aux) | 0 to the descriptor maximum (default 10.0 ms); proposal **proposed** 0 to 30 ms | ms | linear | cell 88 x 56 | `text` |
| S32 | Reverb decay | `reverb` `decay` (aux) | 0.20 to 20.0 s (default 2.0) on the descriptor; **the proposal is capped at 1.2 s** (ADR-0312 `reverb_rt60_s`) | s | log | cell 88 x 56 | `text` |
| S33 | Reverb size | `reverb` `size` (aux) | 0 to 100 % (default 70); proposal **proposed** 40 to 80 | % | linear | cell 88 x 56 | `text` |
| S34 | Reverb low and high cut | `reverb` `low_cut` (20 to 1000 Hz, default 20), `high_cut` (1000 to 20000 Hz, default 20000) | as stated | Hz | log | cells 88 x 56 | `text` |
| S35 | Delay time | `delay` `time_l` (aux), tempo sync `sync` on, note `note_l` = 1/8 or 1/4 | 1 to the descriptor maximum (default 375 ms) when not synced | ms | log | cell 88 x 56 | `text` |
| S36 | Delay feedback | `delay` `feedback` (aux) | 0 to 95 % (default 35); proposal **proposed** 0 to 25 | % | linear | cell 88 x 56 | `text` |
| S37 | Delay filter | `delay` `hpf` (20 to 2000 Hz, default 20; proposal **proposed** 300 Hz) | as stated | Hz | log | cell 88 x 56 | `text` |
| S38 | Send level (aux) | send level, `set_send_level` `level_db` | -24.0 to 0.0 dB (**proposed** bound; the wire allows -144 to +24) | dB, 0.1 | linear in dB | cell 88 x 56 | `text` |
| S39 | Bed cut frequency | `bellN_freq` on the other track | 1000 to 5000 Hz (presence band, **proposed**) | Hz | log | cell 88 x 56 | `text` |
| S40 | Bed cut gain | `bellN_gain` on the other track | -3.0 to 0.0 dB (ADR-0312 section 3) | dB | linear | cell 88 x 56 | `text` |
| S41 | Bed cut Q | `bellN_q` on the other track | 0.7 to 4.0 (**proposed**; descriptor 0.1 to 18) | Q | log | cell 88 x 56 | `text` |
| S42 | Bed cut track | `track_id` of the cut | the three busiest instrument tracks, distinct | track | - | drop-down 136 x 24 | `raised`, `text` |
| S43 | Ducking threshold | `compressor` `threshold` on the instrument bus | set so bed gain reduction is 2.0 dB or less (ADR-0312) | dB | linear | cell 88 x 56 | `text` |
| S44 | Ducking external key | `compressor` `external_sc` from the vocal | on (fixed in the proposal) | bool | - | label 88 x 16 | `textSecondary` |
| S45 | Before / After | - | Before, After | - | - | 96 x 28 each | `kAccent` selected |
| S46 | Loudness readout | derived, preview only | dB, 0.1 | dB | - | text | `textSecondary` |
| S47 | Cancel | - | - | - | - | 88 x 32 | `raised`, `text` |
| S48 | Apply | writes the checked blocks (section 5.6) | enabled per section 4 | label `Apply n` | - | 104 x 32 | `kAccent`, `textOnAccent` |

Cells use the ADR-0304 rules: `kInsertCellMin` 88 px, `kInsertCellMax` 132 px;
a choice with at most six steps is segments, else a drop-down
(`choose_choice_style`). Log tapers apply to Hz, ms, ratio and Q.

### 3.2 Harmony

| # | Control | Parameter id | Range | Unit | Taper | Size px | Colour token |
|---|---|---|---|---|---|---|---|
| H1 | Key tonic | `KeyEstimate.tonic` (and `HarmonySpec.key`) | 0 to 11: C, C#, D, D#, E, F, F#, G, G#, A, A#, B | name | - | 96 x 24 | `raised`, `text` |
| H2 | Mode | `KeyEstimate.mode` | `major` or `minor` (natural minor); no other mode in the MVP (ADR-0313) | enum | - | 96 x 24 | `raised`, `text` |
| H3 | Confidence readout | `KeyEstimate.confidence`; flag `needs_confirmation` (true when confidence is below 0.50 until the operator confirms, ADR-0313 section 3) | 0.00 to 1.00 (derived, not editable) | - | linear | bar 96 x 6, text 80 x 16 | `textSecondary`; tick `text`; flag `kCaution` |
| H4 | Confirm key | `key_confirmed` true | on press | bool | - | 88 x 24 | `raised`, `text` |
| H5 | Preset | the five presets: third above + sixth below (default, +2 and -5 degrees); third above (+2); thirds above and below (+2 and -2); octave down and fifth (-7 and +4); unison double (0 with humanise) | five choices | enum | - | 224 x 24 | `raised`, `text` |
| H6 | Voice use | presence of the voice in `voices` | on / off, at most 4 voices | bool | - | 16 x 16 in 24 x 24 | `kAccent` when on |
| H7 | Voice interval | `HarmonyVoice.degree_offset` | -7 to +7 (integer), 0 is unison; label `+2 third above`, `-5 sixth below` | scale degrees | stepped | drop-down 152 x 24 | `raised`, `text` |
| H8 | Voice level | `level_db` | -40.0 to 0.0 dB (default -12.0; plan: -12 dB relative to the lead) | dB, 0.1 | linear in dB | slider 96 x 16, readout 64 x 16 | `textSecondary`, `kAccent` fill |
| H9 | Voice pan | `pan` | -1.00 to +1.00, shown as `L 40 %` / `R 40 %` (default +/-0.40; upper voices right, lower voices left) | % of travel | linear | slider 96 x 16, readout 56 x 16 | as H8 |
| H10 | Humanise timing | `humanise.timing_ms` | 0 to 30 ms (default 15) | ms | linear | slider 96 x 16 | as H8 |
| H11 | Humanise pitch | `humanise.cents` | 0 to 25 ct (default 8) | ct | linear | slider 96 x 16 | as H8 |
| H12 | Humanise vibrato | `humanise.vibrato_scale` | 0.0 to 1.5 (default 0.6). **Not applied in this version**: the control is shown disabled with the caution of section 4 | scale | linear | slider 96 x 16 (disabled) | `textTertiary` |
| H13 | Formants | `formant_preserved` | always on; a fixed label `Formants: preserved` | - | - | label 136 x 16 | `textSecondary` |
| H14 | Formant offset | `formant_st` | -2.0 to +2.0 st (default 0.0), 0.1 steps | st | linear | slider 96 x 16, readout 56 x 16 | as H8 |
| H15 | Low cut | `low_cut_hz` | 20 to 1000 Hz (default 200); plan says 200 Hz | Hz | log | slider 96 x 16, readout 64 x 16 | as H8 |
| H16 | Render | runs `sonora-analyze vocalglue harmony --vocal --mix --spec --out-dir` | enabled per section 4 | - | - | 104 x 32 | `kAccent`, `textOnAccent` |
| H17 | Render progress | stages `notes` and `voice n of N` (report stages) | 0 to 100 % | % | linear | full x 8 | `sunken`, `kAccent` |
| H18 | Cancel render | cancels the job (exit 130) | visible while rendering | - | - | 72 x 24 | `raised`, `text` |
| H19 | Preview | plays `<vocal>_harmony_preview.wav` of the last render | enabled after a render | - | - | 96 x 32 | `raised`, `text` |
| H20 | Add as tracks | new mono tracks in one folder under the lead, pan from H9, one undo group | enabled after a render, with free track slots | - | - | 128 x 32 | `kAccent`, `textOnAccent` |
| H21 | Preset menu item `Unison double` | sets H7 = 0 for each voice and H10 to H11 to the preset values | - | - | - | menu item | `text` |

Levels are always relative to the lead. The voice file carries its level and
low cut; the pan stays in the spec and is applied on the new track (ADR-0313
amendment). The lead's own track is not in any of these controls: it has no
level, pan or processing control here.

## 4. States

Each state has one status line (`kTextSmall`, row 2.2 for Seat, the status row
for Harmony). The strings are exact; the analyzer's or the shifter's own message
is shown after `:` when it gives one. Enabled controls are listed; everything
else is disabled.

### 4.1 Seat

| State | Trigger | Status line | Shown | Enabled |
|---|---|---|---|---|
| Empty, no vocal | no audio track selected as lead | `Select a vocal track to start.` | lead row shows `Choose track` | Choose track, Help, Close |
| Ready | lead chosen, region set | `Ready. Analysis is offline. Your vocal is not changed.` | region strip | Analyse, Choose track, region, reference, Help |
| Reference optional | no reference | `No reference: the session's own bed is used.` (information) | reference row `none (optional)` | as Ready |
| Reference invalid | file cannot be read as audio | `This file cannot be read as audio.` | reference row in `kAlarm` text, name kept | Choose file, Cancel |
| Reference too short | length under 10 s | `The reference is shorter than 10 s.` | - | Choose file |
| Region silent | the region has no voiced vocal or no bed | `The region has no signal. Mark another region.` | region outline `textSecondary` | region handles, Suggest |
| Sample rate converted | file not at 48 kHz | `Analysed at 48 kHz: the file is converted for the analysis.` (information) | status line | as Ready |
| Analysing | search running | `Searching. The best proposal so far is shown.` | progress, meters labelled `best so far` | Cancel only |
| Converged | all judged features WITHIN | `Matched: every judged feature within tolerance.` | proposal, Before / After | Apply, Before / After, Cancel, edits |
| Partly matched | at least one CLOSE or BEYOND | `Partly matched: 2 features beyond tolerance. Residuals show what the chain cannot reach.` | amber and red rows with residual notes | as Converged |
| Budget reached | `stopped_at_budget` true | `Stopped at budget: 300 of 300 evaluations. Best proposal found; not converged.` | as Partly matched or Converged, with the budget text | as Converged |
| Ducking not needed | rule of section 5.4 false | `Bus ducking is not needed: masking loss is under 4 dB.` | ducking note | ducking checkbox disabled |
| Edited after analysis | a value changed after the search | `Edited after the analysis: the residuals are from the search, not from your edit.` | edited dots, residuals in `textSecondary` | Apply, Before / After, Cancel |
| Not enough slots | the lead, a bed track or the bus has too few free insert slots | `Needs 4 free insert slots on Lead Vox; it has 2.` | Apply disabled, the count in `kAlarm` | Cancel, unchecking blocks |
| Cancelled | Cancel pressed during analysis (exit 130) | `Analysis stopped. No proposal kept. Your session is unchanged.` | progress frozen, no proposal | Analyse (again), Cancel |
| Interrupted | the analyzer ended before it wrote a report | `Analysis interrupted: the analyzer stopped before it wrote a report. No proposal kept.` | none | Analyse (retry), Cancel |
| Error | any other exit 1 | `Analysis failed: ` + the analyzer's first message line | none | Analyse, Cancel |
| Applied | Apply done | `Applied as one undo step. Undo restores the session.` | footer: Close, Open the lead's insert panel | Close, Open insert panel |

### 4.2 Harmony

| State | Trigger | Status line | Shown | Enabled |
|---|---|---|---|---|
| No vocal selected | no audio track as lead | `Select a vocal track to start.` | key and voices hidden; the lead row shows `Choose track` | Choose track (Seat tab shows the same) |
| Key detecting | the detection is running (the window reads the key first) | `Detecting the key from the mix and the vocal.` | key row shows `detecting` | Cancel |
| Key certain | confidence 0.50 or more | `D major, confidence 0.82. Confirm it or choose another key.` | key row in `text` | Render, presets, voices, Confirm, drop-downs |
| Key uncertain | confidence below 0.50 and not confirmed | `Key is uncertain (0.41). Confirm or choose the key to render.` | `Key uncertain` in `kCaution`, bar tick in `kCaution` | Confirm, Use detected, drop-downs, voices; **Render disabled** |
| Key confirmed by you | `key_confirmed` true | `Key confirmed: D major.` | label `confirmed` in `textSecondary` | as Key certain |
| No shifter | the pitch shifter is not in this build | `No pitch shifter installed: harmony refuses instead of writing unshifted copies.` | status line in `kAlarm`; Render disabled; the voices stay editable | voices, presets, Help |
| No voice | no voice is in use | `Turn on at least one voice.` | voice table | Add voice, voices |
| Ready | key allowed, a voice on | `Ready. The lead's file is never written; voices are new files.` | - | Render, presets, voices |
| Rendering | render running | `Rendering voice 1 of 2. The lead is not changed.` | progress, stage label | Cancel only |
| Rendered | render finished | `Rendered 2 voices. Preview them, then add them as tracks.` | Preview and Add as tracks enabled | Preview, Add as tracks, Render again |
| Render interrupted | Cancel pressed, or the job stopped before the end | `Render stopped. No voice was added; the lead is unchanged.` | progress frozen, no tracks | Render (again), Cancel |
| Render failed | any other exit 1 | `Render failed: ` + the analyzer's first message line | none | Render, Cancel |
| Added | Add as tracks done | `Added as one folder of 2 tracks. Undo removes them.` | folder name `Lead Vox Harmony` | Close, Open the folder |
| Formant and vibrato notice | always, under the render | `Formants are approximate. Vibrato is not applied in this version.` | caution line | - |

## 5. Behaviour

### 5.1 Lead and bed

- The lead is an audio track chosen from the list or taken from the selection
  when the window opens from its insert menu. Its audio is read; it is never
  written, in either tab.
- The bed is the sum of every other track, rendered offline over the region as
  the mix plays now (mutes and gains included). It is never a real-time tap.
- One job runs at a time per window: Analyse and Render are disabled while the
  other runs.

### 5.2 Reference

- Optional. One file at a time; a new file clears the region, progress and
  proposal. The file name is shown as given and never parsed.
- Vocal in a mix: the reference vocal is isolated locally (HPSS). No model is
  shipped; a later separation model is labelled with its licence (the NC tag of
  Tone Match, section 2.6 of `tone-match.md`).

### 5.3 Region

- Handles drag on a linear axis; a handle stops at its limit and never pushes
  the other. Keyboard: Left and Right move 0.1 s, Shift with them 1.0 s, Home and
  End go to the limits.
- Suggest puts the dashed region back; Use region confirms it. Dragging a handle
  confirms.

### 5.4 Ducking rule

- The bus ducking block is proposed only when the masking loss is above 4 dB
  after the EQ and the bed cuts (plan, section 12). Otherwise its checkbox is
  disabled with the `Not needed` line of section 2.5.
- When it is on, its gain reduction is held at 2 dB or less by the search, and
  the `ducking_db` row is judged.

### 5.5 Search and progress

- Progress comes from the analyzer's per-evaluation callback; the count is the
  only time signal (no ETA, no wall clock).
- Meters show the best-so-far residuals while the search runs, labelled
  `best so far`.
- A cancelled search keeps nothing (exit 130 has no report).

### 5.6 A/B, loudness and Apply

- Before = the session as it is. After = the checked blocks, rendered offline by
  the same processors the search used. Played through the normal preview path.
- Loudness matched: the quieter side is raised to the louder side's short-term
  loudness median over the region (BS.1770, as Tone Match section 5.5). The gain
  readout shows the dB applied to the quieter side. The gain is for the preview
  only.
- A and B switch with no gap; the region loops.
- Apply writes the checked blocks as ordinary inserts, sends to new aux returns,
  bed cuts on the other tracks, and the bus ducking if checked. One undo group,
  named `Vocal Glue: seat`. Undo restores the session bit-exactly. Apply writes
  the values shown, including edits.
- Steps go to the first free insert slots, in chain order. Aux returns are
  created as new tracks named `Glue Room` and `Glue Slap` (our names).

### 5.7 Harmony: render, preview, tracks

- Render runs `vocalglue harmony` offline and writes one file per voice, in a
  job folder. The files are not added to the session until Add as tracks.
- Preview plays the preview file of the last render: the lead centred, each
  voice at its pan. Nothing is written to the session.
- Add as tracks creates a folder named `<lead> Harmony` under the lead, with one
  mono track per voice named `<lead> Harmony 1`, `<lead> Harmony 2`, and so on.
  Each track gets its pan from H9. Undo removes the folder and its tracks in one
  step.
- A key below 0.50 is refused by the render (ADR-0313): the window disables
  Render and shows the uncertain key. The operator's confirmation makes the key
  the spec's key.

### 5.8 Cancel, close and tabs

- Cancel or close leaves the session as it was. While a job runs only Cancel
  (Stop) is enabled; the window closes after the job has stopped.
- A cancelled or interrupted render adds no track. A file left by a cut render
  sits in the job folder until the next run replaces it; it is never mistaken
  for a voice in the session.
- Switching tabs does not stop a job.

### 5.9 Keyboard, focus and workflow

- Focus order, Seat: Choose track, region handles, Suggest, Use region,
  reference, Analyse, the blocks top to bottom, Before / After, Cancel, Apply.
- Focus order, Harmony: Key, Mode, Confirm, Use detected, preset, voices top to
  bottom (use, interval, level, pan, humanise), Add voice, Render, Preview, Add
  as tracks, Cancel.
- Enter runs Analyse or Render when enabled; Escape is Cancel while a job runs,
  otherwise Cancel; `Ctrl+1` and `Ctrl+2` switch tabs.
- The workflow goal: the voices arrive as a folder of ordinary, editable tracks
  under the lead, so comping, mute and fader work the way the rest of the
  session does. No hidden processing is added to the lead.

## 6. Colour tokens and themes

Two themes: **modern** (saturated) and **classic** (muted), as the multiband and
Tone Match specs. The theme switch is not in the code yet (the same gap
`tone-match.md` section 7 records). The classic column waits for it.

Vocal Glue adds **no new colour token**. It reuses the three verdict tokens that
`tone-match.md` section 7 defines (`toneWithin`, `toneClose`, `toneBeyond`); if
the Tone Match slice has not landed them in `theme.h` when the window is built,
the UI engineer adds them once, with the values of that section.

| Token | Use in this window | Modern (dark) | Classic (dark) | Text on fill |
|---|---|---|---|---|
| `toneWithin` | WITHIN chip and meter bar | `#4cd98f` | `#7fb89a` | `textOnAccent` |
| `toneClose` | CLOSE chip and meter bar | `#f0b64a` | `#c9a66a` | `textOnAccent` |
| `toneBeyond` | BEYOND chip and meter bar | `#ff7a7a` | `#d9807f` | `textOnAccent` |

Reused tokens (no new value): `Theme.panel`, `raised`, `sunken`, `window`,
`borderSubtle`, `borderStrong`, `text`, `textSecondary`, `textTertiary` (only on
`panel`, never on `raised`), `textOnAccent`, `kAccent` (selection, focus, the
Analyse and Render primaries, sliders' fill), `kSelectionFill` (region body),
`kCaution` (uncertain key, edited dot, NC tag, the advisory notes), `kAlarm`
(errors only, never a verdict).

Colour meaning rule: `toneBeyond` (red) and `kAlarm` are close in hue. They
never share a surface in one window: an error banner and a BEYOND row are not
shown together, or the error is shown in the status line only. The UI engineer
checks this on a render (unverified).

Contrast, from the sRGB values (not measured on screen): `textOnAccent` on
`toneWithin` modern 10.2:1; on `toneClose` modern 10.1:1; on `toneBeyond` modern
7.3:1 (same figures as `tone-match.md` section 7). `caution` text on `panel`
8.6:1, as in the Mix Assistant window. Light column: not decided here.

## 7. Sizes, DPI and cost (not measured)

- All sizes are px at 1x. Font metrics are unverified: `Inter` may be missing and
  `DejaVu Sans` is wider. The status lines, the verdict chips, the interval
  drop-down and the voice-row labels clip first. Measure at 680, 760 and 720 px
  wide.
- DPI scaling: unverified. Hit sizes stay 24 px minimum at any scale; sliders
  are 16 px high with a 24 px hit area.
- Waveform: one line per column, redrawn on resize; GPU cost not measured. No
  texture is used.
- Feature and voice rows are plain rows of a `Flickable`; no list model with
  thousands of items.

## 8. Accessibility and reading

- Colour is never the only cue: each verdict prints its word; each voice row
  prints its interval, level and pan as text; the key prints its confidence.
- Minimum text size is `kTextCaption` 10 (chips only); body text is 11 or more.
- Sliders expose their value to a screen reader as text (`level -12.0 dB`).

## 9. Open questions (each with the recommended default)

| # | Question | Default taken here | Who decides |
|---|---|---|---|
| 1 | Bed region length range (S4) | 10 to 60 s, default 30 s; the plan gives the default only | dsp-engineer |
| 2 | Vocal to bed target control (S9) | a slider +1 to +4 LU, default +2; the plan calls it a genre default with no genre list in the MVP | architect |
| 3 | Search bounds not in the contract (S17, S18, S21, S28, S31, S33, S36, S37, S39, S41) | marked **proposed** in section 3; `dsp-engineer` confirms each before the build | dsp-engineer |
| 4 | Vibrato control (H12) | shown disabled with the caution; the value is stored and reported, not applied | architect (ADR-0313 amendment) |
| 5 | Humanise seed | fixed per render, shown in the report only; no re-roll button in the MVP | architect |
| 6 | Voice pan default (H9) | upper voices right, lower voices left, 40 % | ui-engineer, owner ABX |
| 7 | Harmony track folder naming | `<lead> Harmony`, voices `<lead> Harmony 1..n` | owner |
| 8 | Vocal balance step: default | unchecked (optional, plan) | owner, after the ABX |
| 9 | Aux return names | `Glue Room` and `Glue Slap`, our names | owner |
| 10 | Undo name | `Vocal Glue: seat` and `Vocal Glue: harmony` | ui-engineer |
| 11 | Key modes | major and natural minor only (ADR-0313) | architect |
| 12 | Preset offsets for octave-down-and-fifth (H5) | -7 and +4 degrees; a fifth below (-4) is the other reading and the ABX decides | owner, after the ABX |

## 10. Handoff

- `ui-engineer` (slice S6, `ui/vocal_glue/`): build sections 1 to 6 on the
  Tone Match window's structure; view-model unit tests for each state of
  section 4 (the states, not the pixels); the three verdict tokens if they are
  not yet in `theme.h`; layout measured at 680, 760 and 720 px.
- `dsp-engineer`: confirm each **proposed** range and the units of section 3,
  and the verdict scale of section 2.3 against `vocal_seat_features.h` and
  `harmony_spec.h`.
- `plugin-engineer`: confirm that Apply and Add as tracks map to existing insert,
  parameter, send, new-aux, new-track and folder operations in one undo group
  (no new operation type).
- `visual-designer`: no screenshot is committed. If the owner wants a render, it
  goes to `docs/images/` and stays ignored by git, as the generated screenshot
  rule says.

## 11. Unverified

- Font metrics, text clipping and DPI scaling (section 7).
- Contrast of the classic column and the light column (computed or not decided).
- Whether the window's density works at 680 px with the Harmony voice row (four
  voices, expanded humanise): a render is needed.
- The vocal balance parameter ids (S30) and the reverb pre-delay maximum (S31):
  not read in this slice.
- The render time of a 4-minute take with two voices (plan: under 60 s, assumed).
- The default pans and the preset offsets (sections 3.2, open questions 6 and 12):
  musical defaults, not measured; the owner's ABX decides.
