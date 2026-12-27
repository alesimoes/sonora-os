# Mix Balance window - visual spec (ai.mix_balance, slice D)

Plan: `planning/plans/ai.mix_balance.md` (sections 1, 2, 6 and the PR-B
amendment). Decisions: `brain/decisions/ADR-0315-mix-balance-native-chain-proposal.md`
(metric, targets, limits, seams). Insert panel: `brain/decisions/ADR-0304-generic-insert-panel-layout.md`
(tokens `insertSlotHeight`, `insertCellMin`, `insertCellMax`, `insertPanelMinWidth`,
`insertPanelMaxWidth`). Consistent with `docs/design/tone-match.md` (verdict
words, verdict tokens, NC tag, A/B and Apply rules) and
`docs/design/mix-assistant-window.md` (diff rows, panel grid, token table).
Rules: `.claude/rules/design-faceplates.md`, skill `faceplate-design`.

Text only: no image is committed (owner, 2026-11-13). Everything here is an
original drawing: no photo, screenshot, icon or font file is added, so there is
no new licence to note. Fonts are the theme's own (`Theme.fontFamily`,
`ui/qt/src/theme.h`). Sizes are px at 1x; 1 dp = 1 px at 1x.

The unit is **Mix Balance**. No brand, product, model, artist or song name
appears in any string, tooltip, example or curve name. Track and file names are
echoed verbatim and never parsed. The window does not claim to be AI: the honest
label is **analysis + optimisation** (ADR-0315 section AI).

## 0. What the window promises (help text, shown on Help)

> Mix Balance measures your tracks and the mix bus offline and proposes equaliser
> and multiband settings as ordinary inserts, placed after each strip's own
> chain. It moves the bus toward a genre curve or toward your reference. It works
> inside hard limits that are shown on screen, and it never goes past them. It
> does not change gain, pan, sends, reverb, the master chain or the loudness
> target. Every value is a normal insert parameter you can edit. Apply is one
> undo step; Cancel writes nothing.

## 1. Layout

Window: default 760 x 880, minimum 680 x 640, resizable. Side padding
`Theme.space3` (12), so content width is 736 at default and 656 at minimum. The
header, the target row and the footer are fixed; the balance report, the
masking list and the proposal cards scroll in one `Flickable` column. The
track scope list has its own scroll (section 2.2), because a session can hold
at least 100 tracks (track capacity rule).

```
+--------------------------------------------------------------------------+
| Mix Balance  -  analysis + optimisation                      [?]  [x]    |  header 36
+--------------------------------------------------------------------------+
| TARGET  [ Auto (nearest)        v ]  ( Genre | Reference )  [Choose...]  |  row 28
| ! Provisional curve: not measured yet. Results compare with a flat tilt. |  caution 16
+--------------------------------------------------------------------------+
| SCOPE  Tracks 38 of 40 selected   [All] [None]                           |  row 20
| [x] Lead Vox  Vocal  *leader   [x] Bass  Bass   [ ] FX return  Other ... |  list 96 (scroll)
| Region 0:00.0 to 3:42.1   [Whole song] [Loudest 60 s]   [ Analyse ]      |  row 32
| Ready. Analysis runs offline; no network.                                |  status 16
+--------------------------------------------------------------------------+
| SEARCH  Stage 2 of 3: masking                 [=====-------]  [ Stop ]   |  row 24
+--------------------------------------------------------------------------+
| BUS BALANCE         Before  Now   Target  Tol    verdict                |  head 16
| 20-60 Hz            +3.1   +1.2    0.0   2.0   [WITHIN  +1.2 dB]         |  row 20
| 150-400 Hz          +5.2   +2.6    0.0   2.0   [CLOSE   +2.6 dB]         |  row 20
|   limit: Bus EQ 3 dB reached. Residual 2.6 dB.                           |  note 16
| ... 8 bands ...                                                          |
| Masking       worst pair Bass masks Pad 200 Hz   [##|----]  CLOSE  -1.4 dB|  metric 40
| Band dynamics worst 150-400 Hz  range 14.2 dB     [####|--]  BEYOND +5.2 |  metric 40
| Crest         broadband  -1.1 dB (limit 4 dB)    [#|------]  WITHIN       |  metric 40
| Loudness      integrated -0.1 LU (held +-0.5)    [|-------]  WITHIN       |  metric 40
+--------------------------------------------------------------------------+
| MASKING PAIRS  6 of 14 shown                                  [Show all] |  title 20
| Bass masks Pad        150-400 Hz   34 % to 12 %    WITHIN    leader kept  |  row 24
| Guitar masks Keys     1-2.5 kHz    21 % to 18 %    CLOSE                  |  row 24
+--------------------------------------------------------------------------+
| PROPOSAL   limits  [GR 4 dB  2.1] [Bus EQ 3 dB  3.0] [Cut 6  0.0] [Boost 3 1.2]|  chips 24
| [ Bus  - Mix bus                                              2 steps ]   |  card header 24
|    EQ      bell 2  200 Hz  -3.0 dB  Q 1.4   "less low-mid build-up"      |
|    Multiband  not proposed: no measured gain above tolerance             |
| [ Track  - Bass                                               1 step  ]   |
|    EQ      high-pass 30 Hz   bell 3  2.8 kHz -2.0 dB  Q 1.2  unmasks Pad  |
+--------------------------------------------------------------------------+
| Matched: +0.4 dB on Without                                              |  footer 16
| [ Without | With proposal ]           [ All | Bus | Tracks ] [Cancel] [Apply] |  footer 40
+--------------------------------------------------------------------------+
```

Vertical rhythm: `Theme.space2` (8) between blocks, `Theme.space1` (4) inside a
block. The ASCII is a sketch of order and content, not of exact widths; the
widths are in section 2.

## 2. Parts and sizes

### 2.1 Header and help

| Part | Size (px) | Detail |
|---|---|---|
| Header | 736 x 36 | `Theme.panel`; title `Mix Balance` at `kTextTitle` (15); subtitle `analysis + optimisation` at `kTextBody`, `textSecondary` |
| Help button | 24 x 24 | opens the section 0 text in a popover; no modal |
| Close | 24 x 24 | same as Cancel (section 5.6) |

### 2.2 Target and scope

| Part | Size (px) | Detail |
|---|---|---|
| Target label | 56 x 24 | `TARGET` (`kTextOverline`, `textSecondary`) |
| Genre combo | 200 x 24 | drop-down (nine choices, section 3 row 1); popup list 200 wide |
| Target segments | 2 x 96 x 28 | `Genre` and `Reference`; selected `kAccent` fill, `textOnAccent` |
| Reference name | flexible, 24 | file name verbatim, `kTextBody`, elided in the middle with full name in tooltip |
| Caution line | 736 x 16 | section 2.6 (provisional curve) |
| Scope header | 736 x 20 | `SCOPE`, count `Tracks 38 of 40 selected`, `All` and `None` buttons 48 x 20 |
| Scope list | 736 x 96 | `Flickable`, rows 24 px, shows about four rows; scrolls for more |
| Scope row | 736 x 24 | checkbox 16 x 16 (accent when on), track name (`kTextBody`, `text`, elided with tooltip), role chip 72 x 16, leader star 24 x 24 |
| Role chip | 72 x 16, radius 2 | `Vocal`, `Bass`, `Kick`, `Snare`, `Guitar`, `Keys`, `Other`; `kTextCaption`, `textSecondary`, 1 px `borderSubtle` outline; tooltip `Role from rules (no model installed)` while the role model is absent |
| Leader star | 24 x 24 | toggle; on = star filled in `kAccent`; one leader at most; off = `textSecondary` outline |
| Region row | 736 x 32 | readout `Region 0:00.0 to 3:42.1` (`kTextSmall`, `textSecondary`), buttons `Whole song` and `Loudest 60 s` 96 x 24 (`raised`, `text`), `Analyse` 96 x 32 (primary) |
| Status line | 736 x 16 | `kTextSmall`; carries the state sentences of section 4 |

### 2.3 Search progress

| Part | Size (px) | Detail |
|---|---|---|
| Stage line | 736 x 16 | `SEARCH  Stage 2 of 3: masking`; `kTextSmall`, `text` for the stage name |
| Progress bar | 560 x 8 | well `Theme.sunken`, fill `kAccent`; no ETA; hidden when no search runs |
| Count | 96 x 16 | `eval 84 / 400`, `kTextSmall`, tabular numerals; the cap is the analyzer's per-stage cap (section 9, Q1) |
| Stop | 72 x 32 | `raised`, `text`; visible only while searching |

### 2.4 Balance report

Columns (the bus band rows and the metric rows share the grid):

| Column | Width (px) | Detail |
|---|---|---|
| Name | 88 | band range (`150-400 Hz`) or metric name; `kTextBody`, `text` |
| Bar | flexible, min 200 | section 2.5 |
| Before | 56 | value before the proposal, `kTextSmall`, tabular, `textSecondary` |
| Now | 56 | value with the proposal (preview residual); `-` before any search |
| Target | 56 | tilt-free target value (band rows) or the limit (metric rows) |
| Tol | 56 | `+-2.0` (band rows) |
| Verdict chip | 96 x 20, radius 4 | `WITHIN +1.2 dB`; word at `kTextCaption` bold, residual after the word; section 2.5 |

Grid: the fixed columns are name 88, before 56, now 56, target 56, tol 56 and
the chip 96, that is 408 px, plus six gaps of 8 px (48). The bar takes the rest:
736 - 408 - 48 = 280 px at the default width, and 656 - 456 = 200 px at the
680 minimum (content width 656). The bar never drops under 200 px.

| Part | Size (px) | Detail |
|---|---|---|
| Column header | 736 x 16 | labels `kTextCaption`, `textSecondary`; `BUS BALANCE` on the left |
| Band row | 736 x 20 | one row per band (8 rows, section 3 row 10) |
| Band note | 736 x 16 | shown only when the band is not WITHIN: names the limit that stopped it and the residual (section 4); `kTextSmall`, `textSecondary`, elided with tooltip |
| Metric row | 736 x 40 | line 1 as the band row with the metric name and the worst item; line 2 a note, 16 px |

Tilt-free: band values and targets have their mean removed (ADR-0315 section
2). The column header says so: `tilt removed` in the tooltip of `BUS BALANCE`.

### 2.5 Meter bar and verdict chip

| Part | Size (px) | Detail |
|---|---|---|
| Band bar | min 200 x 10 | well `Theme.sunken`, 1 px `borderSubtle`; scale -4 dB to +4 dB around the centre (the 2x tolerance); centre tick 1 px `textTertiary`; tolerance ticks at -2 and +2 dB, 1 px `text` |
| Before marker | 1 x 10 | hollow: 1 px `textSecondary` line, no fill |
| Now marker | 4 x 10 | filled with the verdict token of the residual |
| Metric bar | min 200 x 10 | same well; fill = share of the required change reached (masking, dynamics), or residual / (2 x tolerance) (crest, loudness); metric notes say which |
| Verdict chip | 96 x 20, radius 4 | `WITHIN`, `CLOSE` or `BEYOND` (`kTextCaption`, bold) and the residual in the same chip, e.g. `CLOSE +2.6 dB`; fill = verdict token; text `textOnAccent` on all three |

Verdict scale (ADR-0315, the analyzer's `verdict_for`): WITHIN = |residual| <=
tolerance; CLOSE = <= 2 x tolerance; BEYOND = more. Words are always shown with
the colour. Chip width is fixed: the residual never widens it, it is elided
with its full value in the tooltip.

### 2.6 Caution line and NC tag

| Part | Size (px) | Detail |
|---|---|---|
| Provisional line | 736 x 16 | `!` glyph and text `Provisional curve: not measured yet. Results compare with a flat tilt.` in `kCaution`, `kTextSmall`; shown when the table is provisional and the target is a genre (section 4) |
| NC tag | 56 x 16, radius 2 | label `NC table`, 1 px `kCaution` outline, text `kCaution` at `kTextCaption`; shown only when a table derived from a non-commercial dataset is in use (ADR-0315 section 3, per-machine table). Tooltip: `This target table's licence is non-commercial. Check it before you use the result commercially.` Never shown for a file name or a track name |

The provisional line is information about the data, not an error: it does not
disable Analyse. It is absent for a reference target (the reference is the
data).

### 2.7 Masking pairs

| Part | Size (px) | Detail |
|---|---|---|
| Title | 736 x 20 | `MASKING PAIRS` (`kTextOverline`), count `6 of 14 shown`, `Show all` button 72 x 20 |
| Pair row | 736 x 24 | masker and maskee names in `kTextBody`, `text` (`Bass masks Pad`, elided with tooltip, 200 wide); band `150-400 Hz` 88 wide; contested `34 % to 12 %` 112 wide, tabular; verdict chip 72 x 20; `leader kept` text 80 wide, `textSecondary`, only when the leader is in the pair |
| List | 736 x 144 max | `Flickable`, sorted by the worst contested cell first; rows 24 px; no more than 6 visible without scrolling |

A pair is listed when its contested fraction is above zero before the proposal.
A pair whose maskee is the leader is listed with `leader kept`: the leader is
never cut, so only the other track can yield. The verdict of a pair is WITHIN
when the cell cleared (to the 0.5 dB floor) or dropped by 3 dB or more, CLOSE
when it dropped less, BEYOND when it did not move.

### 2.8 Proposal cards

| Part | Size (px) | Detail |
|---|---|---|
| Limits strip | 736 x 24 | four chips, 176 x 24 each, gap 8: `GR 4 dB`, `Bus EQ 3 dB`, `Cut 6 dB`, `Boost 3 dB`; each shows the value used (`2.1`) and a 4 px bar of used / limit, fill `text` below the limit and `kCaution` at 100 % |
| Card | 736 x auto, radius 4 | fill `raised`, 1 px `borderSubtle`; header 24 px: `Bus` or `Track` label, strip name, role chip, steps count right |
| Card header | 736 x 24 | label `kTextOverline`, name `kTextBody`, `text`, steps count `kTextSmall`, `textSecondary` |
| Step row (eq) | 736 x auto | title `EQ`, then ADR-0304 cells (section 2.9) for each proposed band; one reason line `kTextSmall`, `textSecondary` (`unmasks Pad`, `less low-mid build-up`) |
| Step row (multiband) | 736 x auto | title `Multiband`; cells for each band; a GR readout per band; `not proposed` line when no multiband is proposed (section 4) |
| Card when folded | 736 x 24 | header only; fold state remembered per window |
| Card limit | - | shown in the limits strip; a card never shows a value past its limit |

Cards are listed bus first, then tracks in the session's track order (the
mixer's order, as the mix assistant does). When more than eight tracks have a
proposal, cards after the eighth start folded, with a `Show n more` button 96 x 24.

### 2.9 Parameter cells (ADR-0304)

The step rows use the insert panel's cells: `InsertParamSection` (heading and
fold) and `InsertParamCell`. A `Flow` of cells, `insertCellMin` 88 px per column,
widened to `insertCellMax` 132 px for the widest readout. Each cell: name (wraps
to two lines, then elided with tooltip), control, readout (never elided). A
choice with six steps or fewer is segments, more is a drop-down
(`choose_choice_style`, `panel_layout.h`). `insertSlotHeight` 16 for the
one-line cells. Each cell shows its limit as a short tick on its scale (section 3).

### 2.10 Footer

| Part | Size (px) | Detail |
|---|---|---|
| Loudness readout | 736 x 16 (own row, above the controls) | `Matched: +0.4 dB on Without`, `kTextSmall`, `textSecondary`; `Matched: 0.0 dB` when already equal |
| A/B toggle | 2 segments of 104 x 28 | `Without` (A, proposal off) and `With proposal` (B, on); selected `kAccent` fill, `textOnAccent` |
| Apply scope | 3 segments of 64 x 28 | `All`, `Bus`, `Tracks`; selected `kAccent`; section 5.7 |
| Cancel | 88 x 32 | secondary (`raised`, `text`) |
| Apply | 104 x 32 | primary (`kAccent`, `textOnAccent`); disabled as section 4 says |

The controls row is 208 + 192 + 88 + 104 + three gaps of 8 = 616 px, inside the
656 px minimum content width. The readout has its own row, so it never competes
with the buttons for width.

## 3. Controls

Columns: control | parameter id (plugin param, or the CLI and report key) |
range | unit | taper | size px at 1x | colour token. Plugin ids are the
descriptors of `plugins/native/eq` and `plugins/native/multiband`; ranges are
those descriptors' unless the proposal limit is stricter (marked `limit`).

| # | Control | Parameter id | Range | Unit | Taper | Size px | Colour token |
|---|---|---|---|---|---|---|---|
| 1 | Genre combo | `--target GENRE` (`auto`, `rock`, `pop`, `acoustic`, `electronic`, `hip-hop`, `jazz`, `speech`, `flat`) | eight choices; `auto` is not offered (amendment 2026-12-27) | enum | none | 200 x 24 | `raised`, `text` |
| 2 | Target segments | `--reference` present or not | Genre / Reference | enum | - | 2 x (96 x 28) | selected `kAccent` |
| 3 | Choose file | `--reference ref.wav` | any file the analyzer reads; at least 5 s | file | - | 96 x 24 | `raised`, `text` |
| 4 | Reference drop zone | file dropped on the window | as row 3 | file | - | whole window | - |
| 5 | Scope list | `--tracks manifest.json` (track ids) | tracks with audio routed to the mix bus | bool each | - | 736 x 96, rows 24 | `raised`, `text`, `borderSubtle` |
| 6 | Scope checkbox | track in or out of the run | on / off | bool | - | 16 x 16 | `kAccent` when on |
| 7 | Role chip | `role` from rules (`timbre/`), model not installed | Vocal, Bass, Kick, Snare, Guitar, Keys, Other | enum | - | 72 x 16 | `textSecondary`, `borderSubtle` |
| 8 | Leader star | `leader` (track id) | one or none | enum | - | 24 x 24 | `kAccent` when set |
| 9 | All / None | scope | - | - | - | 48 x 20 each | `raised`, `text` |
| 10 | Band row (x 8) | `band_balance` bands 20-60, 60-150, 150-400, 400-1k, 1-2.5k, 2.5-6k, 6-12k, 12-20k Hz | value dB, 0.1 | dB, tilt removed | linear | row 736 x 20 | verdict token |
| 11 | Band bar | residual / (2 x tol), centre 0 | -4 to +4 dB shown | dB | linear | min 200 x 10 | verdict token, `sunken` well |
| 12 | Verdict chip | `verdict` (`green`, `amber`, `red`) and residual | WITHIN, CLOSE, BEYOND | word + dB, 0.1 | - | 96 x 20 | `toneWithin`, `toneClose`, `toneBeyond` (section 7) |
| 13 | Masking metric | worst cell after / before | 0 to 100 % contested; improvement >= 3 dB | % | linear | row 736 x 40 | verdict token |
| 14 | Dynamics metric | worst band P95-P10 range, target range | range dB; within 3 dB | dB | linear | row 736 x 40 | verdict token |
| 15 | Crest metric | broadband peak / RMS against target; reduction | within 2 dB; GR never more than 4 dB | dB | linear | row 736 x 40 | verdict token |
| 16 | Loudness metric | bus integrated loudness, output trim | +-0.5 LU | LU, 0.1 | linear | row 736 x 40 | verdict token |
| 17 | Masking pair row (list) | `masking` cells `{masker, maskee, band, contested_fraction, contested_db}` | sorted, top 6 visible | % | linear | row 736 x 24 | verdict token |
| 18 | Limit chip | `GR` (`multiband_max_gr_db`) | 0 to 4 dB | dB | linear | 176 x 24 | `text` below limit, `kCaution` at limit |
| 19 | Limit chip | `Bus EQ` (`bus_eq_db`) | 0 to 3 dB | dB | linear | 176 x 24 | as row 18 |
| 20 | Limit chip | `Cut` (`track_cut_db`) | 0 to 6 dB | dB | linear | 176 x 24 | as row 18 |
| 21 | Limit chip | `Boost` (`track_boost_db`) | 0 to 3 dB | dB | linear | 176 x 24 | as row 18 |
| 22 | EQ band freq (bell N, N = 1 to 4) | `bellN_freq` (`bellN_on` toggles it) | 20 to 20000 Hz | Hz, 1 | log | cell 88 to 132 | `text`, `textSecondary` |
| 23 | EQ band gain | `bellN_gain`; bus `limit` -3 to +3; track `limit` -6 to +3 | -24 to +24 dB descriptor; limit as stated | dB, 0.1 | linear | cell | `text` |
| 24 | EQ band Q | `bellN_q` | 0.1 to 18 (descriptor); the proposal's own Q bounds are for dsp-engineer to set (section 9 Q6) | Q, 0.01 | log | cell | `text` |
| 25 | EQ shelf / high-pass | `low_shelf_freq`, `low_shelf_gain`, `high_shelf_freq`, `high_shelf_gain`, `hpf_on`, `hpf_freq` (10 to 2000 Hz, log), `hpf_slope` (choice) | as the descriptor; gain limit as row 23; the track gains at most 3 gain bands plus one high-pass | Hz / dB / choice | log / linear / stepped | cell | `text` |
| 26 | Multiband band N threshold | `bN_threshold` (N = 1 to 4) | -60 to 0 dB | dB, 0.1 | linear | cell | band colour (section 7) |
| 27 | Multiband band N ratio | `bN_ratio` | 1 to 2.5 `limit` (descriptor 1 to 20) | :1, 0.01 | log | cell | band colour |
| 28 | Multiband band N attack | `bN_attack` | 0.05 to 300 ms | ms, 0.01 | log | cell | band colour |
| 29 | Multiband band N release | `bN_release` | 5 to 3000 ms | ms, 1 | log | cell | band colour |
| 30 | Multiband band N make-up | `bN_makeup` | -4 to +4 dB `limit` (descriptor -12 to +24) | dB, 0.1 | linear | cell | band colour |
| 31 | Multiband GR readout | gain reduction per band (search output, read-only) | 0 to 4 dB | dB | linear | readout | `textSecondary` |
| 32 | Edited dot | - | shown after a value changes | - | - | 6 x 6 | `kCaution` |
| 33 | A/B toggle | `Without` (off) / `With proposal` (on) | enum | - | - | 2 x (120 x 28) | `kAccent` selected |
| 34 | Loudness readout | gain applied to the preview only | dB, 0.1 | dB | - | flexible x 16 | `textSecondary` |
| 35 | Apply scope | `All` / `Bus` / `Tracks` | enum | - | - | 3 x (72 x 28) | `kAccent` selected |
| 36 | Cancel | - | - | - | - | 88 x 32 | `raised`, `text` |
| 37 | Apply | writes the proposal (section 5.7) | enabled per section 4 | - | - | 104 x 32 | `kAccent`, `textOnAccent` |
| 38 | Stop | cancels the search (exit 130) | visible while searching | - | - | 72 x 32 | `raised`, `text` |
| 39 | Analyse | runs `sonora-analyze mixbalance` | enabled per section 4 | - | - | 96 x 32 | `kAccent`, `textOnAccent` |
| 40 | Help | - | - | - | - | 24 x 24 | `textSecondary` |

Notes for the engineers:

- Row 22 to 25 and 26 to 30: the proposal writes only values inside the limits
  shown. A cell on a Mix Balance card clamps at its limit and says so in its
  tooltip (`Limit: bus EQ 3 dB. Edit the insert in the insert panel to go
  further.`). The insert panel itself keeps the descriptor range; this window
  does not widen it.
- Row 26 to 30: band index N is `1` to `4` as `multiband-faceplate.md`
  section 1 names them (`bn_` prefix). `dsp-engineer` confirms the prefix and
  the crossover ids (`crossover_db`, `crossover_lin_db`) before the build.
- Row 24: the proposal's Q range is not in the descriptor; the default here
  is a proposal range, to be confirmed by `dsp-engineer` (section 9 Q6).
- Row 10 unit: dB relative to the tilt-free mean; the target row shows the
  target's tilt-free value, so `before`, `now` and `target` share one scale.
- Row 16: loudness is held by the output trim of the proposal, not a control.
  The window shows it and never sets a LUFS target (ADR-0315).

Minimum hit target 24 px everywhere; keyboard focus ring 1 px `kAccent` outside
the control.

## 4. States

Each state has one status line (`kTextSmall`, the status line of section 2.2)
and a fixed set of enabled controls. Strings are exact; the analyzer's
own message follows `:` when it gives one.

| State | Trigger | Status line | Shown | Enabled |
|---|---|---|---|---|
| Empty | no track has audio routed to the mix bus | `No audio track feeds the mix bus. Route a track to the bus, or pick tracks.` | scope list empty with that line | scope, Cancel, help |
| Ready | scope and region set, target chosen | `Ready. Analysis runs offline; no network.` | region, Analyse | Analyse, scope, target, region |
| No reference | target is Reference, no file | `Choose a reference file, or pick a genre.` | Choose file highlighted | Choose file, Genre, Cancel |
| Reference invalid | file cannot be read as audio | `This file cannot be read as audio.` | reference name kept, error on the name row | Choose file, Genre, Cancel |
| Reference too short | length under 5 s | `The file is shorter than 5 s.` | - | Choose file |
| Analysing | search running | `Searching. The best proposal so far is shown; it may change.` | stage line, progress, report labelled `best so far` | Stop |
| Stage limit reached | the stage stops at its own cap | `Stage 2 stopped at its cap. Best so far kept.` | as analysing, frozen | Stop off; Apply and A/B as the result below says |
| Nothing to do | every band, metric and pair within tolerance: empty proposal | `Nothing to do: the mix is already within tolerance. No insert is proposed.` | all verdicts WITHIN; no cards; the proposal title reads `PROPOSAL  none` | Cancel, Analyse; Apply off; A/B shown disabled (`No difference`) |
| Balanced | proposal written, all verdicts WITHIN | `Balanced: every band and metric within tolerance.` | cards, A/B | Apply, A/B, Cancel |
| Partly balanced | at least one CLOSE or BEYOND | `Partly balanced: 2 items beyond tolerance. Residuals show what the limits cannot reach.` | amber and red rows with notes | Apply, A/B, Cancel |
| Limit stop (honest fail) | a residual needs a change past a limit | `Out of reach: 150-400 Hz needs -4.8 dB; the bus EQ stops at 3 dB. Residual 1.8 dB.` | the band note names the limit, the residual and the change needed; the limit chip at 100 % | Apply, A/B, Cancel |
| Budget reached | `stopped_at_budget` true | `Stopped at budget: 180 s. Best proposal so far; not converged.` | as partly balanced, with the budget text | Apply, A/B, Cancel |
| Not proposed (multiband) | no multiband gives a measured gain above tolerance | `Multiband: not proposed. No measured gain above tolerance.` | Multiband step row, one line | as the parent state |
| Role model absent | role model not installed (default) | `Role model not installed, using rules.` | role chip tooltip; this line once under the scope | as the parent state |
| Provisional target | genre target and table provisional | `Provisional curve: not measured yet.` (section 2.6) | caution line | as the parent state |
| Sample rate converted | file not at 48 kHz | `Analysed at 48 kHz: the file is converted for the analysis.` (information) | status line | as the parent state |
| Loudness not held | integrated loudness outside +-0.5 LU after the trim | `Loudness moved by 0.8 LU and could not be held. Apply is off.` | loudness row in `BEYOND` | Cancel, scope, Analyse |
| Not enough slots | a strip has fewer free insert slots than steps | `Needs 2 free insert slots on Bus; it has 1.` | the card header in `kCaution` | Apply Tracks (if its strips fit), Cancel |
| Cancelled | user pressed Stop (exit 130) | `Search stopped. No proposal kept.` | progress frozen; no cards | Analyse (again), Cancel |
| Interrupted | the analyzer ended before it wrote a report | `Search interrupted: the analyzer stopped before it wrote a report. No proposal kept.` | none | Analyse (retry), Cancel |
| Error | any other exit 1 | `Analysis failed: ` + the analyzer's first message line | none | Analyse, Cancel |
| Edited | a value changed after the analysis | `Edited after the analysis: the residuals are from the search, not from your edit.` | edited dots, residuals greyed to `textSecondary` | Apply, A/B, Cancel |
| Applied | Apply done | `Applied as one undo step. Undo restores the inserts of the strips.` | footer: Open insert panel, Close | Open insert panel, Close |

The `Out of reach` text is the honest-fail rule of the plan: the limit is named,
the change it would take is named, and the residual is shown. The window never
says `balanced` for a residual that a limit stopped.

## 5. Behaviour

### 5.1 Target and reference

- Amendment 2026-12-27: the window opens without a target and Analyse waits
  for a reference file or a genre; `Auto` is left to the command line. A FADERS
  block above the cards lists the proposed fader moves, each `Move` or `Leave`,
  the scope row gains `Faders`, and `Put faders back` shows after an Apply
  that moved faders (ADR-0315, amendment 2026-12-27).
- Genre: one of nine choices on the command line. `Auto` resolves to the nearest curve to the
  current mix at analysis time; the report then shows `Auto: nearest is Rock`.
  The window never stores `auto` as a value.
- Reference: one file at a time. A new file replaces the old one and clears
  the report and the proposal. The file name is shown as given; it is never
  parsed for an artist, a product or a genre.
- The reference's region defaults to the whole file; `Loudest 60 s` applies to
  it too. The reference spectrum and band dynamics replace the genre table; the
  tolerances are the same (section 3 row 10 to 16).

### 5.2 Scope and region

- The scope starts with every track that has audio routed to the mix bus
  (`All`), leader unset. `None` clears it; checkboxes pick.
- The leader is one track or none. A leader is never cut for masking; only the
  other tracks yield. The default is the plan's: the loudest vocal-classified
  track when one exists, else none. The window shows that default as a set star
  and the operator can clear it or move it.
- Region: the default is the whole song; `Loudest 60 s` picks the loudest 60 s.
  The region handles drag as in `tone-match.md` section 5.2 (keyboard Left and
  Right 0.1 s, Shift 1.0 s, Home and End to the limits). Minimum region length
  5.0 s (section 9 Q3).

### 5.3 Analysis and progress

- Analyse runs `sonora-analyze mixbalance` offline. The window never reads the
  wall clock for progress; the stage and the count are the only progress
  signals. No ETA.
- The stage line names the stage: `Stage 1 of 3: bus balance`, `Stage 2 of 3:
  masking`, `Stage 3 of 3: band dynamics`. Stage order is the plan's.
- The report updates with the best-so-far values while searching and is
  labelled `best so far` until the search ends.
- Stop cancels the search. A cancelled run keeps no proposal (exit 130 has no
  report). The track and the mix are not touched.

### 5.4 Proposal reading

- The proposal lists the Bus card first, then the tracks in the session's
  track order. A track with no change gets no card.
- Each step row shows the change in words before the values: `less low-mid
  build-up`, `unmasks Pad`, `tames 150-400 Hz dynamics`. The words come from the
  analyzer's diff lines (`diff`, ADR-0315); the window does not write its own
  reasons.
- A multiband is shown only when the analyzer proposed one. When it did not,
  the card says why (`Not proposed`) and nothing is added. An absent multiband is
  honest; a wrong one is not (plan amendment, acceptance 5).

### 5.5 A/B and loudness

- `Without` = the mix with the proposal off. `With proposal` = the mix with all
  proposed inserts on, rendered offline by the same processors the search used.
- Loudness: integrated loudness of the mix bus is measured for both sides, and
  the quieter side is raised to the louder one's level. The readout shows the dB
  applied to the quieter side, on the preview only. The track and the mix are
  not changed by A/B.
- A/B switches with no gap in the preview; the region loops.
- A/B is available only after a proposal exists. In `Nothing to do` both sides
  are the same, so the toggle is shown but disabled with the text `No difference`.

### 5.6 Cancel and close

- Cancel or the close button writes nothing. The window cannot close while a
  search runs; only Stop is enabled then.

### 5.7 Apply

- Apply writes the proposal as ordinary inserts and parameter values through the
  mix planner: one undo group, named `Mix Balance: <target>` (`Mix Balance:
  Rock`, `Mix Balance: reference`). Undo restores the strips bit-exactly.
- Apply scope: `All` writes bus and tracks, `Bus` writes only the bus card,
  `Tracks` only the track cards. Each scope is one undo group, so a scope change
  is never half applied.
- Steps go to the first free insert slots of each strip, in chain order. The
  operator's own plugins are never removed or edited (ADR-0315).
- Apply writes the values shown, including edits within the limits. After Apply
  the window stays open in `Applied`; Open insert panel selects the strip.
- `Applied` is shown only after the engine's Ok: the interface shows the edit
  at once and takes it back if the engine refuses, so the window waits for the
  answer (Apply is ignored meanwhile). A refusal stays on the window as a held
  notice with the engine's words (`The engine refused Mix Balance: ... Nothing
  was applied.`), never the 2.5 s status line; nothing is on the Undo stack.
  A connection lost before the answer says the engine may have applied it
  (look at the strips, run Analyse again), and that proposal is not sent a
  second time. An answer that arrives after Analyse, a value or the scope
  changed is said, and the new proposal is not marked `Applied`.
- A mono strip gets the `-mono` twin of the native plugin (`eq-mono`): the
  stereo plugin is 2 in / 2 out and the engine refuses it on one channel. The
  bus and the Master keep the stereo plugin.

### 5.8 Keyboard focus order

Target segments, Genre combo, Choose file, scope checkboxes and stars, All,
None, region handles, Whole song, Loudest 60 s, Analyse, Stop, Show all (masking),
the cards (fold toggles), A/B, Apply scope, Cancel, Apply. Enter runs Analyse
when it is enabled; Escape is Stop while searching, Cancel otherwise.

## 6. Integration with the insert panel (ADR-0304) and the mixer

- Opened from the Mix window menu, and from the insert menu of the mix bus
  strip, as a menu item `Mix Balance...`. A separate window; it does not replace
  the insert panel.
- Width: the window opens at 760 (not the 456 of the mix assistant), and its
  step cells follow the insert panel's rules (`insertPanelMinWidth` 360,
  `insertPanelMaxWidth` 720), so a card reads like a panel.
- Cells: `insertSlotHeight` 16, `insertCellMin` 88, `insertCellMax` 132. The
  readout rule of ADR-0304 applies to the limit chips and to the diff values.
- Folding: each card and each step row folds as `InsertParamSection` does; the
  fold state is remembered per plugin kind, as the panel already does.
- After Apply, the strips' insert panels show the same plugins and values; the
  folded state of the window does not reset when a session opens.

## 7. Colour tokens and themes

Two themes: **modern** (saturated) and **classic** (muted), as the multiband
and Tone Match specs do. The theme switch picks a column. The switch is not in
the code yet (a grep for classic and modern finds nothing in `ui/qt`), so the
classic column waits for it (section 9 Q5). Until then the window must not ship
as classic; the modern values are used.

Verdict tokens are the three of `tone-match.md` section 7, not new ones:
`toneWithin` (`#4cd98f` modern, `#7fb89a` classic), `toneClose` (`#f0b64a`,
`#c9a66a`), `toneBeyond` (`#ff7a7a`, `#d9807f`). Mix Balance reuses them, so a
red meter means the same thing in both windows. `ui-engineer` adds them once,
for whichever window lands first.

Reused tokens (no new value):

| Use | Token |
|---|---|
| window, header, cards' surround | `window`, `panel` |
| card, column body, cell tray | `raised` |
| bar well, progress well, limit bar well | `sunken` |
| borders | `borderSubtle`, `borderStrong` |
| text, labels, notes, before markers | `text`, `textSecondary` |
| hints and centre tick (on `panel` only, never on `raised`) | `textTertiary` |
| fills on accent: primary buttons, selected segments, checked boxes, leader | `kAccent`, `textOnAccent` |
| focus ring | `kAccent` |
| provisional line, NC tag, edited dot, limit at 100 %, `Not enough slots` line | `kCaution` |
| hard error banner only | `kAlarm` (not used on a meter row) |
| selected region, when the reference region is shown | `kSelectionFill` |
| band colours of multiband cells | the four band tokens of `multiband-faceplate.md` section 2 |

Contrast, computed from the sRGB values of `theme.h` (not measured on screen).
Pairs with `textSecondary` on `panel` and `raised` and with `textOnAccent` on
`kAccent` are those of `mix-assistant-window.md` section 10 (7.3:1, 6.3:1, 8.3:1
on the modern column). Verdict fills: `textOnAccent` on `toneWithin` 10.2:1,
`toneClose` 10.1:1, `toneBeyond` 7.3:1 (`tone-match.md` section 7). The
`kCaution` provisional line on `panel`: 8.6:1. Classic column ratios: computed
when the palette is drawn (unverified here).

Colour meaning rule: `toneBeyond` (`#ff7a7a`) is close to `kAlarm`
(`#ff5a5f`). They never share one surface in this window: the provisional and
limit notes use `kCaution`, the hard error uses `kAlarm` on the status line
only. `ui-engineer` checks this on a render (unverified).

## 8. Sizes, DPI and cost (not measured)

- All sizes are px at 1x. Font metrics are unverified: `Inter` may be missing and
  `DejaVu Sans` is wider. Clipping starts with the verdict chips (`CLOSE +2.6 dB`
  in 96 px), the role chips (72 px) and the masking pair names (200 px). Measure
  at 680, 760 and 736 px wide.
- DPI scaling: unverified; hit sizes stay 24 px minimum at any scale.
- The bars are rectangles and markers, not textures. The masking list and the
  card list are `Flickable` columns; rows are created lazily for 100-track
  sessions. Their cost is not measured.
- Render cost of the report on a window resize is not measured.

## 9. Open questions (each with the recommended default)

| # | Question | Default taken here | Who decides |
|---|---|---|---|
| Q1 | Progress payload: the analyzer's per-stage cap and count. The plan gives a 180 s time budget, not a count. | The stage line shows `eval n / cap` with the cap the analyzer reports; no ETA, no clock read by the window. Shown only if the analyzer reports both. | dsp-engineer, plugin-engineer (report fields) |
| Q2 | Where does Apply put the steps on the bus? | First free slots of the mix bus, before the master slots (ADR-0315 section 1); blocked with a message when there are too few. | architect, ui-engineer |
| Q3 | Minimum region length | 5.0 s, as Tone Match and the analyzer's reader. The plan does not set one. | dsp-engineer |
| Q4 | Reference region default | Whole file, with `Loudest 60 s` available. | architect |
| Q5 | Classic theme column | Specified; waits for the theme switch (not in code). | ui-engineer |
| Q6 | Proposal Q range and defaults for bells | Descriptor range 0.1 to 18; proposal range 0.7 to 3 to be confirmed by the search's bounds. | dsp-engineer |
| Q7 | Clamp on the cards versus the descriptor range | Clamp at the limit on the card, with the tooltip; the insert panel keeps the full range. | owner, after the ear test (plan section 8) |
| Q8 | Leader default | The plan's default: the loudest vocal-classified track, else none; shown as a set star that the operator can clear. | architect (plan default) |
| Q9 | Plan path | The plan's section 2 names `docs/design/mix-balance.md`; this window spec is `docs/design/mix-balance-window.md` as the lead asked. The plan should point here. | architect |
| Q10 | Multiband not proposed (plan amendment, follow-up A) | The card says `Not proposed` and the reason in one line; no multiband is drawn as a placeholder. | dsp-engineer (trace), this spec as is |

## 10. Handoff

- `ui-engineer` (slice S6, `ui/mix_balance/`): build sections 1 to 7; add the
  three verdict tokens if the tone-match window has not; unit tests on the view
  model for each row of section 4 (the states, not the pixels); layout measured
  at 680, 760 and 736 px.
- `dsp-engineer`: confirm the multiband id prefix (`bN_`), the crossover ids, the
  bell Q range (row 24), the progress fields (Q1), the minimum region (Q3) and
  the verdict scale of section 2.5 against `mix_balance_proposal.h` and
  `mix_balance_target.h`.
- `plugin-engineer` (report contract): the report must carry, per band, before
  and after values and the limit that stopped a stage; the top masking pairs
  with contested fraction before and after; the limit used per family; the
  `diff` lines; `target_provisional`; the resolved genre for `auto`. Apply maps
  to existing insert and parameter operations with one undo group per scope.
- `tester`: view-model tests for the states of section 4, including
  `Nothing to do`, `Out of reach`, `Loudness not held` and `Cancelled`.
- `visual-designer`: no screenshot to commit; if the owner wants a render, it
  goes to `docs/images/` ignored by git, as the generated screenshot rule says.

## 11. Unverified

- Font metrics, text clipping and DPI scaling (section 8).
- Contrast of the classic column; the modern values are computed, not on screen.
- Render cost of the bars, the masking list and the cards at 100 tracks.
- Whether the Mix Balance menu items fit the Mix window menu and the bus strip's
  insert menu (not read in `ui/qt` for this spec).
- The multiband id prefix, the crossover ids and the bell Q range (section 3
  notes): read from `multiband-faceplate.md` and the EQ descriptor, not from a
  running plugin.
- The limit-stop example in section 4 (`-4.8 dB` for 150-400 Hz) is an example
  string, not a measured run.
