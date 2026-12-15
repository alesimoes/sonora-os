# Guitar Rebuild window - visual and behaviour spec (ADR-0379, plan S4)

Schema `sonora.guitar_rebuild/2` (fine curves, closed loop, rendered track; ADR-0379
sections 5 and 6). Plan: `planning/plans/guitar-spectral-rebuild.md` (sections 1, 2, 6). Decision:
`brain/decisions/ADR-0379-guitar-rebuild-proposed-chain.md`. Proposal type:
`contracts/api/include/sonora/api/guitar_rebuild.h` (schema
`sonora.guitar_rebuild/1`). Apply goes through `mix.plan.apply` (ADR-0307).
Sibling specs: `docs/design/tone-match.md` (window frame, tokens, status
line), `docs/design/tone-match-drum.md` (stage cards, A/B wording). Rules:
`.claude/rules/design-faceplates.md`, skill `faceplate-design`.

Text only: no image is committed (owner, 2026-11-13). Every part is an
original layout; no photo, screenshot, icon or font file is added, so no new
licence needs noting. Fonts are the theme's own (`Theme.fontFamily`, see
`ui/qt/src/theme.h`). Sizes are px at 1x; 1 dp = 1 px at 1x.

The unit is **Guitar Rebuild**. No brand, product, model, artist or song name
appears in any string, tooltip, example or file name. The reference file name
is echoed verbatim and never parsed or matched against a list. The analysis
proposes ordinary inserts (AS EQ, AS Saturator, AS Imager) on aux buses; the
window never names a commercial device or sound.

## 0. What the window promises (help text, shown on Help)

> Guitar Rebuild measures your guitar bus and a reference region, then
> proposes a corrective EQ and up to four parallel layers. Every value is
> shown before you apply it. Apply adds them as ordinary inserts and sends in
> one undo step. The reference is a mix, not a clean guitar: its target is an
> approximate guide, so the window says so and shows what it cannot reach.
> Nothing is hidden: any inserts it adds can be edited or removed by hand.

Portuguese (`pt-BR`) help text:

> O Guitar Rebuild mede o barramento de guitarra e uma região de referência,
> depois propõe um EQ corretivo e até quatro camadas paralelas. Todo valor
> aparece antes de você aplicar. Aplicar cria inserts e envios comuns em um
> único passo de desfazer. A referência é uma mixagem, não uma guitarra limpa:
> o alvo é um guia aproximado, e a janela diz isso e mostra o que não alcança.
> Nada fica escondido: qualquer insert criado pode ser editado ou removido
> à mão.

## 1. Layout

Window: default 760 x 880, minimum 680 x 720, resizable. Side padding
`Theme.space3` (12). The header, the reference block, the source row and the
footer are fixed; the results area (curve, meters, layers, notes) scrolls
vertically when the window is short. Vertical rhythm: `Theme.space2` (8)
between blocks, `Theme.space1` (4) inside a block.

```
+--------------------------------------------------------------------------+
| Guitar Rebuild                                                [?]  [x]   |  header 36
+--------------------------------------------------------------------------+
| REFERENCE  my-reference-file.wav                  [Choose file...]       |  row 20
| [waveform well 736 x 96: min/max line per column]                        |  96
|            [=====region 20.0 s=====]                                      |
| Region 20.0 s  (5.0 to 30.0 s)           [Suggest 20 s] [Use region]    |  row 24
| GUITAR BUS  [ Guitars - Rhythm      v ]          [ Analyse ]            |  row 32
| Ready. Analysis runs offline; no network.                                |  status 16
+--------------------------------------------------------------------------+
| BAND CURVE  (level per region, dB rel. loudness)   -- yours  - - target  |  title 16
| +12 ..........................................................           |
|   .  [plot 736 x 200]                                                    |  200
| -12 ..........................................................           |
|   Low   Body   Low-mid   Presence   Bite   Fizz                          |  axis 16
+--------------------------------------------------------------------------+
| METERS                                                                   |  title 16
| Low       80-150 Hz   [----|=====o==|---]  now -2.1  target 0.0  after +0.3  WITHIN |  40
| Body     150-500 Hz   ...                                                |
| Low-mid  500-1.2k     ...                                                |
| Presence 1.2-3.5k     ...                                                |
| Bite     3.5-5k       ...                                                |
| Fizz     5-9k  ceiling ...                                                |
| Mud  -0.6 dB vs ref (limit +1.0)  WITHIN     Harsh  +1.4 dB (limit +1.0) BEYOND |  24
+--------------------------------------------------------------------------+
| EQ (corrective, 3 bands)                                                 |  title 16
| Bell   240 Hz  -2.5 dB  Q 1.2   ...                                       |  list 96
+--------------------------------------------------------------------------+
| LAYERS  (sends from the guitar bus)                                      |  title 16
| [Gtr Body      ][Gtr Presence ][                ][                ]        |  cards 152
| Summary: loudness +0.2 LU (limit 0.5)   low mono correlation 0.93 (min 0.80) |  16
| NOTES  presence cannot reach target: +2.1 dB short                      |  list
+--------------------------------------------------------------------------+
| Applied as one undo step.                         [Undo] [Apply]        |  footer 40
+--------------------------------------------------------------------------+
```

The meter rows and layer cards are the parts that carry the values; the ASCII
above is a placement guide, not a pixel mock.

## 2. Parts and sizes

### 2.1 Header and help

| Part | Size (px) | Detail |
|---|---|---|
| Header | 736 x 36 | `Theme.panel`; title `Guitar Rebuild` at `kTextTitle` (15) |
| Help button | 24 x 24 | opens the section 0 text in a popover; no modal |
| Close | 24 x 24 | same as Cancel (section 5.6) |

### 2.2 Reference block

Same as Tone Match section 2.2 (name row 20, waveform well 736 x 96, region
body, handles 24 x 96, region readout 240 x 16, Suggest 96 x 24, Use region
96 x 24). Differences only:

- The region rule is 5 to 30 s, as in Tone Match. The suggested region is the
  loudest 15 s with the lowest percussive ratio (plan section 12 default).
  `Suggest` sets that suggestion; the readout reads `Region 15.0 s`.
- A drop anywhere on the window loads the reference, as Tone Match.

### 2.3 Source row

| Part | Size (px) | Detail |
|---|---|---|
| Label | 96 x 16 | `GUITAR BUS` (`kTextOverline`, `textSecondary`) |
| Bus combo | 240 x 28 | lists the session buses; default is the bus the window was opened from (a track's insert menu opens with that track's bus); `raised`, `text`; no bus chosen: `Choose a bus` |
| Tolerance | 24 + 56 + 24 x 24 | a stepper, `-` value `+`, chosen before Analyse (owner, 2026-12-15): 0.25 to 6.0 dB in 0.25 steps, default 1.5 (the contract's `kMin/kMax/kDefaultRebuildToleranceDb`); it is the limit of every region meter and of the fine curve, and it also sets the fizz limit (target + tolerance, replacing the 0 dB ceiling); changing it clears the result |
| Analyse / Stop | 96 x 32 | primary (`kAccent`, `textOnAccent`); enabled per section 4; while a run goes it reads `Stop` and shows `iteration N` and the residual beside it |
| Status line | 736 x 16 | `kTextSmall`; carries the state sentences of section 4 |

The source is a bus (the guitar bus). Tracks are not listed in this slice; a
track's insert menu opens the window with that track's bus preselected. Plan
section 1 mentions "or tracks": that is a future choice, default off here
(section 9, question 1).

### 2.4 Band curve

| Part | Size (px) | Detail |
|---|---|---|
| Title row | 736 x 16 | `BAND CURVE`, and the legend on the right (see below) |
| Plot well | 736 x 200 | `Theme.sunken`, 1 px `borderSubtle`, radius `kRadius` (4) |
| Axis | y -12 to +12 dB, gridlines every 6 dB (labels at -12, -6, 0, +6, +12) | labels `kTextCaption` (10), `textTertiary` on `sunken` is not allowed (contrast); use `textSecondary` |
| Regions | six columns in order low, body, low-mid, presence, bite, fizz | x positions on a log frequency axis from 80 Hz to 9 kHz; column edges per ADR-0379 section 3; alternating fill `panel` / `sunken` at 50 % |
| Yours (now) | 2 px line, filled circle 6 x 6 at each region centre | `text` |
| Target | 2 px dashed line, hollow circle 6 x 6 | `kAccent` |
| After (predicted) | 2 px dotted line, filled square 6 x 6 | `toneWithin` (see section 7) |
| Legend | 256 x 16, right-aligned | `Yours now` / `Target (reference)` / `After chain` with the same marks |
| Axis labels | 736 x 16 | region names below each column, `kTextCaption` |

Schema `sonora.guitar_rebuild/2` (ADR-0379 sections 5 and 6): the curve is the
fine curve of `guitar_rebuild_curve.h` (1/96 octave or finer, 80 Hz to 10 kHz),
drawn plainly as three lines on a log axis: yours (`current.curve`), the
reference (`target.curve`) and what remains (target minus the render's
`predicted.measure.curve`, the contract's residual; above zero = still under the
target). Nothing elaborate: the window thins the grid to at most 512 points for
drawing and never changes a value. The legend reads `Yours now / Target
(reference) / Remaining difference`; before any proposal there is no curve.
The six region meters below it stay the summary.

Target points are clamped to +/-6 dB of the current level per region
(ADR-0379 section 3); a point at the plot edge is drawn with an arrow and its
value in the tooltip.

### 2.5 Meters (six regions)

| Part | Size (px) | Detail |
|---|---|---|
| Meter row | 736 x 40 | one row per region, in the order of section 2.4 |
| Name | 112 x 16 | `Low`, `Body`, `Low-mid`, `Presence`, `Bite`, `Fizz` (`kTextBody`, `text`); line 2 (16 px): the Hz range, `kTextSmall`, `textSecondary` (`80-150 Hz`; fizz: `5-9k ceiling`) |
| Bar | min 240 x 10 | well `Theme.sunken`, 1 px `borderSubtle`; axis -6 to +6 dB around the target, centre tick at the target (1 px `text`); shaded tolerance band of +/-1.5 dB in `raised` |
| Now marker | 8 x 8 | hollow circle, `text` outline |
| After marker | 8 x 8 | filled circle, verdict token (see below); absent before Analyse |
| Readout | 232 x 16 | `now -2.1   target 0.0   after +0.3 dB`, `kTextSmall`, tabular numerals; each value is always visible, never elided |
| Verdict chip | 72 x 20, radius 4 | `WITHIN` or `BEYOND` (`kTextCaption`, bold), text `textOnAccent` on the verdict fill |

Verdict rule (on the **after** value; before Analyse the chip shows `-`):

| Region | WITHIN | BEYOND |
|---|---|---|
| Low, Body, Low-mid, Presence, Bite | abs(after - target) <= 1.5 dB | > 1.5 dB |
| Fizz (ceiling) | after <= target | after > target (any amount) |

Owner decisions (2026-12-15): there is no intermediate zone, a band is WITHIN or
BEYOND, and `toneClose` is not used. The limit is the user's tolerance T (the
proposal's `tolerance_db`), not a fixed 1.5 dB; it also sets the fizz limit:
`after <= target + T` (the 0 dB ceiling is gone). The fizz row of the table
above reads `after <= target + T` / `after > target + T`, and the other rows
`abs(after - target) <= T` / `> T`. Mud and harsh keep the contract's +1.0 dB.

The result as a whole has one verdict, the contract's `rebuild_within_tolerance`
(fine residual 150 Hz to 5 kHz, fizz, mud, harsh, loudness, mono correlation):
`Within tolerance`, or `Outside tolerance: <first miss>. Apply is still
available.` with the stop reason and iteration count beside it (`37 iterations,
stopped: within tolerance`; the others are `precision exhausted` and `band cap
reached`). **Apply is never disabled by the verdict** (owner, 2026-12-15, "apply
anyway"): outside tolerance the window warns clearly and offers Apply.

Mud and harsh are not meters. They are index rows under the six meters: `Mud`
and `Harsh`, each a value relative to the reference (dB) with its limit
(`+1.0 dB`) and a verdict chip (`WITHIN` at or below the limit; `BEYOND` above). They use the same chip size and colour as section
2.5. Line 24 px, `kTextSmall` readouts.

Meter row names read to a screen reader in full (section 6).

### 2.6 EQ list (corrective)

| Part | Size (px) | Detail |
|---|---|---|
| Title | 736 x 16 | `EQ (corrective, N bands)`, `kTextOverline` |
| Band list | 736 x 16 per band, up to 6 | one row: kind (`Bell`, `Low shelf`, `High shelf`, `High pass`, `Low pass`), freq (`240 Hz`), gain (`-2.5 dB`; the passes show `-`), Q (`Q 1.2`), all `kTextSmall`, tabular |
| Empty | 736 x 16 | `No corrective EQ: the guitar bus is already within tolerance.` |

The list is the corrective AS EQ on the guitar bus, shown as the proposal's
`corrective_eq` order. Up to six rows (`kMaxRebuildEqBands`).

### 2.7 Layer cards

Four cards at most (`kMaxRebuildLayers`), in proposal order.

| Part | Size (px) | Detail |
|---|---|---|
| Card | 176 x 152, radius 4, gap 8 | fill `raised`, 1 px `borderSubtle`; selected: 1 px `kAccent` |
| Name | 176 x 20 | the layer name from the proposal (`kTextBody`, `text`), e.g. `Gtr Body` |
| Band row | 176 x 16 | `Band 110 to 950 Hz` (`kTextSmall`, tabular) |
| Notch row | 176 x 16 | `Notch 3300 Hz  -3.0 dB  Q 2.0` or `No notch` |
| Drive row | 176 x 16 | `Drive 0.0 dB` (AS Saturator) |
| Send row | 176 x 16 | `Send -12.0 dB` (from the guitar bus into the aux) |
| Width row | 176 x 16 | `Width 100 %` (AS Imager; shown as `Width 100 % (no Imager)` when 100) |
| Note row | 176 x 16 | the layer's one-line effect, e.g. `Adds to Body +0.4 dB` (`kTextSmall`, `textSecondary`), one line, elided with tooltip |

Every value of a layer is on its card. A card has no hidden parameter; the
full values after Apply are the ordinary inserts' own cells (ADR-0304, as
Tone Match section 6).

Row total: 4 x 176 + 3 x 8 = 728 px, fits 736. Under 728 px of content width
the row scrolls sideways.

Empty state: no layers when the guitar bus needs only EQ. The card row shows
`No layers needed.` in `kTextSmall`, `textSecondary`, one line.

### 2.8 Summary and notes

| Part | Size (px) | Detail |
|---|---|---|
| Summary line | 736 x 16 | `Loudness +0.2 LU (limit 0.5)   Low mono correlation 0.93 (min 0.80)`; `kTextSmall`, tabular; a value that breaks its limit is shown in `kCaution` text and a word (`over limit`) |
| Notes list | 736 x 16 per note, up to 16 | `kTextSmall`, `text`; the analyser's note text verbatim (`presence cannot reach target: +2.1 dB short`), one line each, elided with tooltip |

Notes are display only. The decoder caps them at 16 entries of 256 characters.

### 2.9 Footer

| Part | Size (px) | Detail |
|---|---|---|
| Result text | flexible | state sentence of section 4 (`kTextSmall`, `textSecondary`) |
| Undo | 88 x 32 | secondary (`raised`, `text`); enabled only while the Apply step is the last undo step (section 5.7) |
| Cancel | 88 x 32 | secondary (`raised`, `text`); closes without writing |
| Apply | 176 x 32 | primary (`kAccent`, `textOnAccent`); label `Apply as one undo step`; disabled per section 4 |

## 3. Controls

Columns: control | parameter id (contract field, or the CLI and report key) |
range | unit | taper | size px at 1x | colour token. Ranges are the contract's
(`guitar_rebuild.h`, ADR-0379 section 3).

| # | Control | Parameter id | Range | Unit | Taper | Size px | Colour token |
|---|---|---|---|---|---|---|---|
| 1 | Reference drop zone | file (WAV/BWF, whatever the analyser reader opens) | file at least 5 s | - | - | 736 x 96 | `sunken`, `borderSubtle` |
| 2 | Region start | `--region S` | 0 to (end - 5.0) | s, 0.1 | linear | handle 24 x 96 | `kSelectionFill`, `kAccent` |
| 3 | Region end | `--region E` | (start + 5.0) to min(start + 30.0, file length) | s, 0.1 | linear | handle 24 x 96 | as row 2 |
| 4 | Region length | derived (E - S) | 5.0 to 30.0 | s, 0.1 | - | readout 240 x 16 | `textSecondary` |
| 5 | Suggest 15 s | - (loudest, lowest percussive ratio) | default length 15.0 | s | - | 96 x 24 | `raised`, `text` |
| 6 | Use region | - (confirms S and E) | - | - | - | 96 x 24 | `kAccent` |
| 7 | Guitar bus | bus id of the session | one of the session buses | enum | - | 240 x 28 | `raised`, `text` |
| 8 | Analyse | runs `sonora-analyze guitar-rebuild` | enabled per section 4 | - | - | 96 x 32 | `kAccent`, `textOnAccent` |
| 9 | Band curve | `current.curve`, `target.curve`, `predicted.measure.curve` (fine grid) | -6 to +6 dB shown; plot range -12 to +12 | dB | linear | 736 x 200 | `sunken`, `text`, `kAccent`, `toneWithin` |
| 10 | Meter bar | after minus target, per region | -6 to +6 dB shown (tolerance +/-1.5) | dB | linear | min 240 x 10 | `sunken`, verdict token |
| 11 | Verdict chip | verdict from section 2.5 | WITHIN / BEYOND | word | - | 72 x 20 | verdict token |
| 12 | Mud index | predicted `measure.mud_index_db` minus `target.mud_index_db` (the reference) | limit +1.0 dB vs reference | dB | linear | row 24 | verdict token |
| 13 | Harsh index | `predicted.measure.harsh_index_db` minus `target.harsh_index_db` | limit +1.0 dB | dB | linear | row 24 | verdict token |
| 14 | EQ band rows | `corrective_eq[i]`: kind, `freq_hz`, `gain_db`, `q` | freq 20 to 20000 Hz; gain -12 to +12 dB; Q 0.1 to 10; up to 6 rows | Hz, dB, - | log for freq, linear others | 736 x 16 per row | `text`, `textSecondary` |
| 15 | Layer card | `layers[i]` | up to 4 cards | - | - | 176 x 152 | `raised`, `borderSubtle` |
| 16 | Layer name | `name` | 1 to 256 characters, no control byte | text | - | 176 x 20 | `text` |
| 17 | Layer band | `low_hz`, `high_hz` | 20 to 20000 Hz, low < high | Hz | log | 176 x 16 | `textSecondary` |
| 18 | Layer notch | `notch`, `notch_hz`, `notch_db`, `notch_q` | Hz 20 to 20000; dB -12 to 0; Q 0.1 to 10 | Hz, dB, - | log, linear, linear | 176 x 16 | `textSecondary` |
| 19 | Layer drive | `drive_db` | 0 to 24 | dB | linear | 176 x 16 | `textSecondary` |
| 20 | Layer send | `send_db` | -60 to +6 | dB | linear | 176 x 16 | `textSecondary` |
| 21 | Layer width | `width_pct` | 0 to 130 (Imager on the presence layer only) | % | linear | 176 x 16 | `textSecondary` |
| 22 | Loudness summary | `predicted.loudness_delta_lu` | within +/-0.5 LU | LU, 0.1 | - | summary 736 x 16 | `text`; over limit `kCaution` |
| 23 | Mono correlation | `predicted.low_mono_correlation` | min 0.80; range -1 to 1 | -, 0.01 | linear | summary 736 x 16 | `text`; below min `kCaution` |
| 24 | Notes | `notes[]` | up to 16 entries, 1 to 256 characters | text | - | 736 x 16 per note | `text` |
| 25 | Undo | engine undo of the Guitar Rebuild step | enabled while it is the last step | - | - | 88 x 32 | `raised`, `text` |
| 26 | Apply | `mix.plan.apply` with the proposal's members | enabled per section 4 | - | - | 176 x 32 | `kAccent`, `textOnAccent` |
| 27 | Cancel | - | - | - | - | 88 x 32 | `raised`, `text` |
| 28 | Help | - | - | - | - | 24 x 24 | `textSecondary` |

Row 12 note: the mud index is a predicted value relative to the reference, as
the contract defines it (`mud_index_db`, ADR-0379 section 3: energy 200-500 Hz
relative to 1-4 kHz). Show the predicted index minus the reference index,
which the proposal's `target.mud_index_db` carries. The dsp-engineer confirms
the exact field pairing before the build (section 9 question 4).

Unit note for row 14: `freq_hz` is in Hz (log slider scale), `gain_db` is in
dB and is not shown for the passes (`High pass`, `Low pass`), where it is
`-`.

Minimum hit target 24 px everywhere; keyboard focus ring 1 px `kAccent`
outside the control.

## 4. States

Each state has one status line (`kTextSmall`, status line row 2.3) and a fixed
set of enabled controls. These strings are exact. The English copy is the
source; the Portuguese copy is in section 8. Analyser or engine messages are
shown after `:` when they give one.

| State | Trigger | Status line (English) | Shown | Enabled |
|---|---|---|---|---|
| Idle, no reference | window opened, no file | `Drop a reference audio file here, or choose a file.` | drop zone hint | Choose file, bus, help |
| Idle, no region | reference loaded, no region confirmed | `Mark 5 to 30 s where the guitar is exposed.` | dashed suggestion | handles, Suggest, Use region, bus |
| Idle, no bus | no bus chosen | `Choose the guitar bus to analyse.` | bus combo marked | bus, reference controls |
| Idle, ready | reference, region and bus present | `Ready. Analysis runs offline; no network.` | Analyse | Analyse, bus, reference controls |
| Analysing | analysis running | `Analysing: step 2 of 4, measuring the guitar bus.`, then once the closed loop reports `Analysing: iteration 7, residual 1.2 dB.` | step, iteration and residual (section 5.4) | Stop |
| Result, matched | every meter WITHIN, mud and harsh WITHIN | `Matched: every region within tolerance. The reference is approximate.` | curve, meters, layers, notes | Apply, Cancel, Analyse |
| Result, outside tolerance | `rebuild_within_tolerance` is false | `Outside tolerance: fine residual +2.3 dB at 3312 Hz. 2 rows beyond. Apply is still available; the notes say what the chain cannot reach.` | red rows with notes | Apply, Cancel, Analyse |
| Result, no proposal needed | guitar bus already within tolerance everywhere | `No change needed: the guitar bus is within tolerance of the reference.` | curve, empty EQ and layers | Analyse, Cancel |
| Refused while recording | a take is recording on the session | `Stop the recording first. Guitar Rebuild does not change the session while a take records.` | Apply disabled, result kept | Analyse, Cancel |
| Stale session | the session changed after the analysis (`kMixPlanStale`) | `The session changed after the analysis. Nothing was applied. Analyse again.` | result greyed to `textSecondary`, no proposal kept | Analyse, Cancel |
| Applied | Apply done | `Applied as one undo step. Undo restores the guitar bus and its sends.` | footer: Undo, Close | Undo (while last step), Close |
| Undo refused | Undo pressed after another edit | `Undo is no longer this step. Undo the later edits first, one step at a time.` | footer | Close |
| Reference invalid | file cannot be read as audio | `This file cannot be read as audio.` | drop zone error, name kept | Choose file, Cancel |
| Reference too short | length under 5.0 s | `The file is shorter than 5 s.` | - | Choose file |
| Region silent | region has no signal | `The region has no signal. Mark another region.` | region outline in `textSecondary` | handles |
| Error | any other analyser failure | `Analysis failed: ` + the analyser's first message line | none | Analyse, Cancel |
| Interrupted | analyser ended before a report | `Analysis interrupted: the analyser stopped before it wrote a result. Nothing was kept.` | none | Analyse, Cancel |
| Invalid proposal | decoder refused the JSON (`decode_rebuild_proposal`) | `The analysis result was not valid: ` + the decoder's reason | none | Analyse, Cancel |

The `Refused while recording` and `Stale session` states keep the analysis
visible, so the user can read the proposal before running it again. Analyse
itself is offline and is allowed during a recording; only Apply is refused.

## 5. Behaviour

### 5.1 Reference

- Drop a file on the window or on the zone, or Choose file. One reference at a
  time. A new file replaces the old one and clears region, result and
  proposal.
- The file name is shown as given; the window never parses it for a name, an
  artist or a product.

### 5.2 Region

- Handles drag on a linear time axis. A handle stops at its limit (5 s minimum
  length, 30 s maximum, file edges); it never pushes the other.
- Keyboard on a focused handle: Left and Right move 0.1 s, Shift+Left and
  Shift+Right 1.0 s, Home and End go to the limits.
- Dragging a handle confirms the region. Suggest puts the dashed region back.

### 5.3 Source

- The guitar bus combo lists the session buses. The default is the bus of the
  track whose insert menu opened the window; otherwise `Choose a bus`.
- Changing the bus clears the result and the proposal (the analysis is of one
  bus).

### 5.4 Analysis and progress

- The analysis runs in four steps: reading the reference, measuring the guitar
  bus, solving the layers, rendering the prediction. The progress line reads
  `Analysing: step N of 4, <step>.`; no percentage, no ETA, no wall-clock
  reading (the step count is the only time signal).
- The match is offline and closed-loop (ADR-0379 sections 5 and 6): it renders
  the guitar bus through a per-bin gain, measures, and repeats. From the first
  pass the line reads `Analysing: iteration N, residual X dB.` (the iteration
  count is the time signal; no percentage, no ETA). The result reports how it
  ended (within tolerance, precision exhausted, band cap reached).
- Stop (the Analyse button while a run goes, and Escape) stops the run; a
  stopped analysis keeps nothing and writes nothing.
- While analysing, only Stop is enabled.

### 5.5 Result and loudness

- The result shows the proposal as received. The window does not recompute
  any value.
- The after values (predicted) come from the analyser's offline render of the
  proposed chain. They are not measured on the live session.
- Loudness is matched by the layer levels (ADR-0379 section 3), so Apply does
  not make the bus louder. The summary line shows the predicted integrated
  change; over 0.5 LU it is shown in `kCaution` with the word `over limit`.

### 5.6 Cancel and close

- Cancel or the close button leaves the session as it was. Nothing is written.
- While analysing, the window cannot be closed until the analysis has stopped.

### 5.7 Apply and Undo

- Apply sends one `mix.plan.apply` with the proposal's members. With a
  rendered match (`render`): a new audio track named `render.track_name` that
  plays the rendered file (AddTrack, the AddSource paired with its PlaceRegion
  as ADR-0307's 2026-12-15 amendment requires, SetOutput to the guitar bus's
  own output); the layers are fed from that track. The corrective bells are
  then a preview (the render holds them), listed under `EQ preview` and not
  added. Without a render: the corrective AS EQ inserts on the guitar bus
  (several, 4 bells each). Per layer an aux bus, a send at `send_db`, an AS EQ
  band-pass (with notch when set), an AS Saturator at `drive_db`, and an AS
  Imager only when `width_pct` is not 100 %. One undo step; the engine names
  the group (a plan carries no label).
- Apply mutes the guitar bus under 'Gtr Match' (a SetBusMix in the same
  apply), so the guitar does not play twice. Undo of the Apply step restores
  the bus's mix as it was, unmuted (the plan's undo carries the bus mix,
  `common/model/src/plan.cpp`). The window says so beside the result.
- Apply writes the values shown. No value is changed on the way.
- After Apply the window stays open in `Applied`. Undo runs the normal undo
  of the same step; the window's Undo button is enabled only while that step
  is the last one in the history, and is disabled (with the `Undo is no longer
  this step` line) otherwise.
- Undo restores the session as it was before Apply (session diff test in the
  plan, section 7).
- A stale session (`kMixPlanStale`) refuses Apply, applies nothing and returns
  to `Stale session` (section 4).

### 5.8 Keyboard focus order

Choose file, region handles, Suggest, Use region, guitar bus, Analyse, Cancel
(while analysing), band list (rows are not tab stops; arrow keys move between
them), layer cards (one stop, arrow keys move between cards), Mud, Harsh,
Undo, Cancel, Apply. Enter runs Analyse when enabled and Apply when Apply has
focus. Escape cancels an analysis while running, otherwise closes the window
(same as Cancel). Ctrl+Z is the normal undo of the session, not a window key.

## 6. Accessibility

- Verdicts always show the word (`WITHIN`, `BEYOND`) with the colour.
  Colour is never the only cue, as in Tone Match.
- Meter rows have one accessible name, read in full, e.g. `Presence, 1.2 to
  3.5 kilohertz, now minus 2.1 decibels, target 0.0, after plus 0.3 decibels,
  within tolerance`. Layer cards read name, band, notch, drive, send and width
  in order.
- The band curve has a text table alternative: the region values are reported
  to a screen reader as a list, one line per region, `now, target, after`.
- Focus ring: 1 px `kAccent` outside the control, never removed.
- Minimum hit target 24 px; the region handles are 24 px wide.
- Text contrast: `text` on `panel`/`raised`, `textSecondary` on `panel` only for
  readouts; `textTertiary` is not used for text on `raised` (3.9:1, Tone Match
  section 7). Verdict text is `textOnAccent` on its fill (section 7).
- No animation is required. The analysing state moves a text count, not a
  spinner; motion settings are respected if any animation is added later.
- The window is usable with the keyboard alone: every control in section 3
  has a focus stop or is reached by arrow keys from one.

## 7. Colour tokens and themes

Two themes: **modern** (saturated) and **classic** (muted), as Tone Match. The
verdict tokens are the ones Tone Match defines (`toneWithin`,
`toneBeyond`, `docs/design/tone-match.md` section 7); this window reuses them
and adds no new colour. The after series of the band curve uses `toneWithin`.

| Token | Use here |
|---|---|
| `Theme.panel`, `raised`, `sunken`, `window` | surfaces; plot well `sunken`; layer cards `raised` |
| `borderSubtle`, `borderStrong` | wells, cards, the region handle |
| `text`, `textSecondary`, `textTertiary` | values, readouts (`textTertiary` on `panel` only) |
| `textOnAccent` | text on `kAccent` and on verdict fills |
| `kAccent` | Analyse, Apply, Use region, the target series, focus ring |
| `kSelectionFill` | confirmed region body |
| `kCaution` | over-limit summary values, the `over limit` word, the NC tag if a model is ever in use |
| `kAlarm` | banners only; not used in this window |
| `toneWithin`, `toneBeyond` | verdict chips and meter markers; the after series |

Colour meaning rule (as Tone Match): `toneBeyond` is a red (`#ff7a7a` modern)
that must not look like the engine-error banner `kAlarm` in one window. An
engine error never appears inside the results area; it is a status line. The
render check is unverified (section 10).

Classic column: specified; waits for the theme switch (Tone Match open
question 5). Light column: unverified; not decided here.

## 8. Copy (English and Portuguese, pt-BR)

Every string below is a complete, exact string. The English is the source; the
Portuguese is what the translation file carries. Use the same meaning, not a
word-for-word match.

| Key | English | Portuguese (pt-BR) |
|---|---|---|
| Title | Guitar Rebuild | Guitar Rebuild |
| Reference label | REFERENCE | REFERÊNCIA |
| Choose file | Choose file... | Escolher arquivo... |
| Region readout | Region {length} s ({start} to {end} s) | Região {length} s ({start} a {end} s) |
| Suggest | Suggest {length} s | Sugerir {length} s |
| Use region | Use region | Usar região |
| Bus label | GUITAR BUS | BARRAMENTO DE GUITARRA |
| Bus empty | Choose a bus | Escolha um barramento |
| Analyse | Analyse | Analisar |
| Analyse again | Analyse again | Analisar de novo |
| Band curve title | BAND CURVE | CURVA DE BANDAS |
| Legend | Yours now / Target (reference) / After chain | Agora / Alvo (referência) / Depois da cadeia |
| Meters title | METERS | MEDIDORES |
| Mud | Mud | Lama |
| Harsh | Harsh | Aspereza |
| Verdict words | WITHIN / BEYOND | DENTRO / FORA |
| EQ title | EQ (corrective, {n} bands) | EQ (corretivo, {n} bandas) |
| EQ empty | No corrective EQ: the guitar bus is already within tolerance. | Sem EQ corretivo: o barramento já está dentro da tolerância. |
| Layers title | LAYERS (sends from the guitar bus) | CAMADAS (envios do barramento de guitarra) |
| Layers empty | No layers needed. | Nenhuma camada necessária. |
| Summary | Loudness {lu} LU (limit 0.5)   Low mono correlation {corr} (min 0.80) | Loudness {lu} LU (limite 0,5)   Correlação mono graves {corr} (mín. 0,80) |
| Over limit | over limit | acima do limite |
| Notes title | NOTES | NOTAS |
| Apply | Apply as one undo step | Aplicar em um passo de desfazer |
| Undo | Undo | Desfazer |
| Cancel | Cancel | Cancelar |
| Close | Close | Fechar |
| Help tooltip | Help: what Guitar Rebuild does | Ajuda: o que o Guitar Rebuild faz |
| Idle drop hint | Drop a reference audio file here, or choose a file. | Solte aqui um arquivo de áudio de referência, ou escolha um arquivo. |
| Approximate note (always shown on the result) | The reference is a mix, so the target is approximate. | A referência é uma mixagem, então o alvo é aproximado. |
| Matched | Matched: every region within tolerance. The reference is approximate. | Equilibrado: todas as regiões dentro da tolerância. A referência é aproximada. |
| Outside tolerance | Outside tolerance: {why}. {n} rows beyond. Apply is still available; the notes say what the chain cannot reach. | Fora da tolerância: {why}. {n} linhas fora. Aplicar continua disponível; as notas dizem o que a cadeia não alcança. |
| Tolerance | Tolerance | Tolerância |
| Stop reasons | within tolerance / precision exhausted / band cap reached | dentro da tolerância / precisão esgotada / limite de bandas atingido |
| Iterations | {n} iterations, stopped: {why} | {n} iterações, parou: {why} |
| Stop (button) | Stop | Parar |
| Recording refused | Stop the recording first. Guitar Rebuild does not change the session while a take records. | Pare a gravação primeiro. O Guitar Rebuild não altera a sessão enquanto um take grava. |
| Stale | The session changed after the analysis. Nothing was applied. Analyse again. | A sessão mudou depois da análise. Nada foi aplicado. Analise de novo. |
| Applied | Applied as one undo step. Undo restores the guitar bus and its sends. | Aplicado em um passo de desfazer. Desfazer restaura o barramento de guitarra e seus envios. |
| Undo gone | Undo is no longer this step. Undo the later edits first, one step at a time. | Desfazer já não é este passo. Desfaça as edições posteriores primeiro, um passo de cada vez. |
| Analysing | Analysing: step {n} of 4, {step}. | Analisando: passo {n} de 4, {step}. |
| Steps | reading the reference / measuring the guitar bus / solving the layers / rendering the prediction | lendo a referência / medindo o barramento de guitarra / resolvendo as camadas / renderizando a previsão |
| Cannot reach (note style) | presence cannot reach target: +2.1 dB short | presença não alcança o alvo: faltam 2,1 dB |
| Analysis failed | Analysis failed: {message} | Análise falhou: {message} |

The approximate-target note is shown on every result, not only in Help. It is
in the result footer text in `kTextSmall`, `textSecondary`, when the state is
Matched, Partly matched or No change needed. A reference that is a full mix
is never presented as a clean stem.

## 9. Open questions (each with the recommended default)

| # | Question | Default taken here | Who decides |
|---|---|---|---|
| 1 | Tracks as a source, not only the bus? | Bus only in this slice; the insert menu opens with the track's bus. Plan wording "or tracks" is left for later. | architect |
| 2 | Intermediate CLOSE zone | Dropped by the owner (2026-12-15): WITHIN or BEYOND only; the limit is the user's tolerance, fizz target + tolerance. | owner (decided) |
| 9 | Muting the guitar bus on Apply | Decided (2026-12-15): Apply mutes the bus under 'Gtr Match'; the plan's undo restores the bus mix, also for a bus with no mix entry. | architect (decided) |
| 3 | Preview of the after chain (A/B) | No A/B in this slice; the after series of the curve and the `after` readout are the preview. Audition is a later item. | architect |
| 4 | Mud index pairing for the readout (row 12) | predicted index minus reference index; the dsp-engineer confirms against `guitar_rebuild.h` field meanings. | dsp-engineer |
| 5 | Undo of the Apply step | Window Undo is enabled only while the Apply step is the last one; otherwise the Edit-menu undo is used. | ui-engineer |
| 6 | Fizz as a ceiling wording | `Fizz` with `ceiling` in its range line. | owner, after the listening test |
| 7 | Classic theme column | Waits for the theme switch (not in code). | ui-engineer |
| 8 | Region default | Loudest 15 s with the lowest percussive ratio (plan section 12). The window shows it as `Suggest 15 s`. | architect |

Owner decisions: none blocking. The owner may veto the no-fused-plugin default
after the listening test (plan section 8); that does not change this window's
layout.

## 10. Sizes, DPI and cost (not measured)

- All sizes are px at 1x. Font metrics are unverified: `Inter` may be missing
  and `DejaVu Sans` is wider; the status line, the verdict chips, the layer
  card rows and the summary line are the first to clip. Measure at 680, 736 and
  760 px wide.
- DPI scaling: unverified; hit sizes stay 24 px minimum at any scale.
- The band curve is redrawn on resize: six points, a few lines; no texture.
  Its GPU cost is not measured.
- The meter bars are rectangles; the results area is a `Flickable` with a column.
- Card row budget: 728 px for four 176 px cards and gaps; the scroll rule in
  section 2.7 applies below that.
- The render check for the `toneBeyond` red against `kAlarm` is unverified.

## 11. Handoff

- `ui-engineer` (slice S5, the window files beside the Tone Match window):
  build sections 1 to 8; reuse the three verdict tokens from Tone Match; unit
  tests on the view model for each state of section 4 (states, not pixels);
  layout measured at 680, 736 and 760 px; the copy table of section 8 is the
  string source for both languages.
- `dsp-engineer`: confirm the mud pairing
  (section 3 row 12) and the units of section 3 rows 14 to 21 against
  `guitar_rebuild.h`.
- `plugin-engineer` and `rt-engineer` (S3): confirm that Apply maps to
  `mix.plan.apply` members with one undo group named `Guitar Rebuild`, and that
  the recording refusal of section 4 is raised by the apply path.
- `visual-designer`: no screenshot is committed; a render, if the owner wants
  one, goes to `docs/images/` and stays ignored by git.

## 12. Unverified

- Font metrics, text clipping and DPI scaling (section 10).
- The Portuguese copy is drafted here for review by a native reader; it has not
  been checked in the running window.
- The classic and light columns: not on screen.
- The `toneBeyond` red against the error banner: not rendered.
- Render cost of the band curve redraw and of the four layer cards.
- Whether the guitar bus preselection works from every track's insert menu
  (the insert menu item is added by ui-engineer; not read here).
