# Master Assistant window - visual spec (ai.master, slice D)

Plan: `planning/plans/ai.master.md` (sections 1, 2, 6, 8). Decisions:
`brain/decisions/ADR-0318-master-assistant-loudness-chain-search.md` (target,
metric, method, loudness ownership, report). Search pattern and verdict scale:
ADR-0309. Companions: `docs/design/tone-match.md` (verdict tokens, chain cards,
NC tag, A/B) and `docs/design/mix-assistant-window.md` (token table, Mix
Balance hand-off). Rules: `.claude/rules/design-faceplates.md`, skill
`faceplate-design`.

Text only: no image is committed (owner, 2026-11-13). Everything here is an
original drawing: no photo, screenshot, icon or font file is added, so there is
no new licence to note. Fonts are the theme's own (`Theme.fontFamily`, see
`ui/qt/src/theme.h`). Sizes are px at 1x; 1 dp = 1 px at 1x.

The unit is the **Master Assistant**. The chain cards use the names the
processors already carry in their descriptors: `Sonora EQ`, `Sonora Multiband`,
`Sonora Imager`, `Sonora Mastering Console`. No brand, service, product, model,
artist or song name appears in any string, tooltip, preset or example. The
destination presets are named by their figure and their class (`Streaming`,
`Album`, `Broadcast`), never by a service.

The assistant is measured optimisation plus rules, with no network and no
model. The window says so in its help text (section 0), so nobody reads the
word "assistant" as a language model.

## 0. What the window promises (help text, shown on Help)

> The Master Assistant reaches a loudness target on the Master strip by
> searching the settings of four of our own processors: EQ, multiband,
> imager and the mastering console. It measures the result, not a rule of
> thumb, and it says which measure it could not reach and why. The crest
> (peak to loudness) is a hard limit: it never buys loudness silently. Problems
> that a master cannot fix without harm are sent to Mix Balance; the assistant
> never edits a track. Nothing is hidden: every value of the chain is a normal
> insert parameter you can read and change. Analysis runs offline on this
> machine; no audio leaves it.

## 1. Layout

Window: default 760 x 900, minimum 680 x 680, resizable. Side padding
`Theme.space3` (12). The target, scope and curve block and the footer are
fixed; the results area (diagnosis, cost, chain, expanded parameters) is a
`Flickable` column and scrolls vertically when the window is short.

```
+--------------------------------------------------------------------------+
| Master Assistant  -  Master                                  [?]  [x]    |  header 36
+--------------------------------------------------------------------------+
| TARGET  [Sonora -12][Streaming -14][Album -16][Broadcast -23][Custom]    |  row 28
|         Integrated -12.0 LUFS    True peak ceiling -2.0 dBTP            |  row 16
| SCOPE   [Whole song][Marked region  1:02.0 - 2:14.5]                     |  row 28
| CURVE   [Sonora curve][Reference file...]  [ ] Match reference loudness  |  row 28
| [Analyse] [Propose chain] [Stop]    Ready. Analysing changes nothing.    |  row 32
+--------------------------------------------------------------------------+
| DIAGNOSIS                                                  Curve: Sonora |  title 20
| [-18.4 LUFS ] [ -0.3 dBTP  ] [ -9.1 LUFS ] [ LRA 9.8 LU  ]              |  tiles 64
|  6.4 dB to    over ceiling   short-term    info only                    |
|  target       by 0.1 dB      max                                         |
| 1/3-oct deviation from the curve, +-6 dB                                 |  chart 136
|  |   |   | |||| |  ||  |   |     ...                                     |
| Stereo  correlation 0.71 WITHIN   low-end side -14 dB   mono loss 1.8 dB |  row 40
+--------------------------------------------------------------------------+
| COST                                                     always visible |  title 20
| Gain reduction  peak 3.1 dB   average 1.2 dB                             |  rows
| Crest (peak/RMS) before 14.2  after 9.1 dB   loss 5.1 of 6.0 dB limit    |
| LRA 9.8 -> 8.4 LU (info)   Quiet 10 s gain reduction 0.4 dB of 1.0       |
| Services at -14 LUFS turn this master down 2.0 dB.                       |
| Album at -16 LUFS turns it down 4.0 dB.                                  |
+--------------------------------------------------------------------------+
| PROPOSED CHAIN                                                 best so far|  title 20
| [Sonora EQ][Sonora Multiband][Sonora Imager][Sonora Mastering Console]   |  cards 128
|  4 cuts     3 bands          low width      gain, shelves, limiter       |
+--------------------------------------------------------------------------+
| Expanded: all parameters of the selected card (ADR-0304 cells)           |
+--------------------------------------------------------------------------+
| [Before|After]  (Matched)  louder side -1.2 dB  [Open Mix Balance] [Cancel] [Apply] |  footer 40
+--------------------------------------------------------------------------+
```

Vertical rhythm: `Theme.space2` (8) between blocks, `Theme.space1` (4) inside a
block. Blocks in order: target, scope, curve, actions, diagnosis, cost, chain,
expanded parameters, footer.

## 2. Parts and sizes

### 2.1 Header and help

| Part | Size (px) | Detail |
|---|---|---|
| Header | 736 x 36 | `Theme.panel`; title `Master Assistant` at `kTextTitle` (15), the strip name after a dash (`kTextBody`, `textSecondary`) |
| Help | 24 x 24 | opens section 0 in a popover; no modal |
| Close | 24 x 24 | same as Cancel (section 5.8) |

### 2.2 Target, scope and curve block

| Part | Size (px) | Detail |
|---|---|---|
| Overline `TARGET` | 736 x 16 | `kTextOverline`, caps, `textSecondary` |
| Destination segments | 5 x 96 x 28 | section 3 row 1; selected `kAccent` fill, `textOnAccent` |
| Target readout | 736 x 16 | `Integrated -12.0 LUFS    True peak ceiling -2.0 dBTP`; `kTextSmall`, tabular numerals, `textSecondary` |
| Custom fields | 2 x 96 x 24 | visible only under Custom; section 3 rows 2 and 3 |
| Scope segments | 2 x 96 x 28 | `Whole song`, `Marked region`; region readout to the right, `kTextSmall` |
| Curve segments | 2 x 96 x 28 | `Sonora curve`, `Reference file...` (opens a file chooser, 96 x 24, beside it) |
| Loudness match option | checkbox 16 x 16 + label | `Match reference loudness`; off by default; shown only with a reference file |
| Actions row | 736 x 32 | `Analyse` 104 x 32 (primary); `Propose chain` 120 x 32 (secondary, enabled after a diagnosis); `Stop` 88 x 32 (only while running) |
| Status line | 736 x 16 | `kTextSmall`; carries the strings of section 4 |

### 2.3 Diagnosis

| Part | Size (px) | Detail |
|---|---|---|
| Title | 736 x 20 | `DIAGNOSIS`; right side: `Curve: Sonora` or `Curve: reference, <file name verbatim>` (`kTextSmall`, `textSecondary`) |
| Readout tiles | 4 x 176 x 64, gap 8 | radius `kRadius` (4), fill `raised`, 1 px `borderSubtle`. Value line 24 px, `kTextReadout` (new size token, 20 px, tabular; not in `theme.h` today), `text`; caption line 16 px, `kTextSmall`, `textSecondary` |
| Tile content | - | Integrated LUFS (with `N dB to target`), true peak (with `over ceiling by` or `under ceiling`), short-term max LUFS, LRA (information, no verdict) |
| Tile verdict chip | 72 x 20, radius 4 | on the integrated and true-peak tiles only; `WITHIN`, `CLOSE`, `BEYOND` (section 7 tokens) |
| Spectrum chart | 736 x 136 | well `Theme.sunken`, 1 px `borderSubtle`; section 2.4 |
| Stereo row | 736 x 40 | two lines of `kTextSmall`; section 2.5 |

### 2.4 Spectrum chart (27 bands, 40 Hz to 16 kHz, 1/3 octave)

| Part | Size (px) | Detail |
|---|---|---|
| Columns | 27 slots of 27.2 px | bar 16 px wide, centred in its slot |
| Zero line | full width, 1 px `borderStrong` | the curve: 0 dB deviation |
| Scale | 1 dB = 8 px; +-6 dB = +-48 px | centre at y = 68 within the 136 px chart; no axis numbers, the readout is in the status and in the tooltip |
| Tolerance band | per column, full slot | `raised` fill: +-1.5 dB for the core bands 125 Hz to 8 kHz; +-3 dB outside |
| Bar | 16 px wide | filled from zero to the measured deviation; colour = band verdict (section 7); bars above +-6 dB are clipped with a 2 px cap in `kToneBeyond` |
| Ghost tick | 16 px wide, 2 px high | `textSecondary`, marks the before value once the after values show |
| Band labels | `kTextCaption` (10), under the chart | at the octave bands only: 40, 100, 250, 500, 1k, 2k, 4k, 8k, 16k |
| Worst band line | 736 x 16 | `Worst: 250 Hz, 2.8 dB too much` (plain words, the wording of plan section 1) |

Band verdict: within tolerance = green; beyond tolerance and up to 6 dB = amber
(`CLOSE`); more than 6 dB = red with the chip `FIX IN MIX` (section 4). A band
without a measurement (the signal is below the metric's floor) is drawn as an
empty slot with `not measured` in the tooltip, never as zero.

### 2.5 Stereo and mono row

| Part | Size (px) | Detail |
|---|---|---|
| Line 1 (16 px) | 736 x 16 | `Correlation 0.71  WITHIN` (floor 0.2 and not below input - 0.1); `Low-end side -14 dB` (side energy under 120 Hz against mid); `Worst mono loss 1.8 dB at 250 Hz` (60 Hz to 8 kHz, limit 3 dB) |
| Line 2 (16 px) | 736 x 16 | the verdict of each, as a chip of 72 x 16, or the words when the chip does not fit |

### 2.6 Cost panel (always visible)

The cost panel is never folded and never behind a tab. Before a proposal it
shows the diagnosis figures and `-` for every chain figure.

| Part | Size (px) | Detail |
|---|---|---|
| Title | 736 x 20 | `COST`, `kTextOverline`; no collapse control, so the panel cannot be folded away |
| Gain reduction row | 736 x 16 | `Gain reduction  peak 3.1 dB   average 1.2 dB` (chain, 50 ms blocks, ADR-0318 section 8); no verdict, a cost |
| Crest row | 736 x 16 | `Crest (peak/RMS)  before 14.2  after 9.1 dB  loss 5.1 of 6.0 dB limit` (section 4 for the red case) |
| LRA row | 736 x 16 | `LRA 9.8 -> 8.4 LU (information)`; no tolerance exists for LRA, so no chip |
| Quiet row | 736 x 16 | `Quiet 10 s gain reduction 0.4 dB of 1.0 dB` (pumping check); chip green or red |
| Service rows | 2 x 16 | section 2.6.1 |
| Dynamic line | 736 x 32, two lines | `You pay 3.4 dB of crest for a level that streaming services turn down 2.0 dB.` Shown only when the target is louder than a service figure and the crest loss is above zero |

#### 2.6.1 Service turn-down rows

Two fixed rows, always present:

- `Services at -14 LUFS turn this master down 2.0 dB.` Value: max(0, target -
  (-14)). At -14 or below: `Services at -14 LUFS: no turn-down at this target.`
- `Album at -16 LUFS turns it down 4.0 dB.` Same rule with -16.

The text names the figure, never a service. The rows are the only place the
cost of a louder target is put in words; the bounce window repeats the figure
(section 5.9).

### 2.7 Proposed chain

| Part | Size (px) | Detail |
|---|---|---|
| Title | 736 x 20 | `PROPOSED CHAIN` (`kTextOverline`); during a search `best so far` |
| Chain card | 176 x 128, gap 8 | 4 cards = 4 x 176 + 3 x 8 = 728, fits 736; under 728 px of content width the row scrolls sideways |
| Card | 176 x 128, radius 4 | fill `raised`, 1 px `borderSubtle`; selected: 1 px `kAccent` |
| Role line | 176 x 16 | `Corrective EQ`, `Multiband`, `Imager`, `Mastering console` (`kTextSmall`, `textSecondary`) |
| Name line | 176 x 20 | our descriptor name (`kTextBody`, `text`) |
| Readouts | 4 rows x 16 | the values of section 3 that the card summarises, `kTextSmall`, tabular numerals |
| Pruned card | 176 x 128, dashed 1 px `borderStrong`, no fill | text `Not needed` and the reason (`0 dB, nothing to cut`); the step is absent from the plan |
| Edited dot | 6 x 6 | top right; `kCaution` when the user changed a value after the proposal |

The card is a summary. The full parameter list of the selected card opens
below the row as ADR-0304 cells (`InsertParamSection`, `InsertParamCell`): a
`Flow` of cells, `insertCellMin` 88 px per column, a readout never elided. It
folds as the insert panel folds.

### 2.8 A/B and footer

| Part | Size (px) | Detail |
|---|---|---|
| A/B toggle | 2 x 96 x 28 | `Before` (A) and `After` (B); selected `kAccent` fill, `textOnAccent` |
| Matched badge | 72 x 20, radius 4 | `Matched`, fill `kToneWithin`, text `textOnAccent`; always lit (section 5.6) |
| Gain readout | text, flexible | `Louder side turned down 1.2 dB` or `Levels already equal: 0.0 dB`; `kTextSmall`, `textSecondary` |
| Open Mix Balance | 136 x 32 | secondary; enabled only in the fix-in-the-mix state (section 4) |
| Cancel | 88 x 32 | secondary (`raised`, `text`) |
| Apply | 104 x 32 | primary (`kAccent`, `textOnAccent`); disabled as section 4 says |

## 3. Controls

Columns: control | parameter id (plugin parameter, or the CLI and report key)
| range | unit | taper | px | colour token. Ids are the descriptor ids in
`plugins/native/*/src/*.cpp` (confirmed for the names that are listed as
such). The window's own ids (section 3.1) are spec names until the analyzer's
JSON fixes them. "Search" is the bound the search may use (ADR-0318 section 5);
the control's own range is the descriptor's.

### 3.1 Target and scope (window, not plugin parameters)

| # | Control | Parameter id | Range | Unit | Taper | px | Colour token |
|---|---|---|---|---|---|---|---|
| 1 | Destination | `target.destination` (CLI: implied by `--target-lufs`, `--ceiling`) | sonora, streaming, album, broadcast, custom | - | stepped | 96 x 28 each | `kAccent` selected |
| 2 | Integrated target (Custom) | `target.lufs` (CLI `--target-lufs`) | -30.0 to -6.0 | LUFS | linear, step 0.5 | 96 x 24 | `text`, `sunken` well |
| 3 | True-peak ceiling (Custom) | `target.ceiling_dbtp` (CLI `--ceiling`) | -3.0 to -0.1 | dBTP | linear, step 0.1 | 96 x 24 | as 2 |
| 4 | Scope | `scope` (`whole` or `region`) | - | - | stepped | 96 x 28 each | `kAccent` selected |
| 5 | Region start, end | `region.start`, `region.end` (CLI `--region S:E`) | 0 to file length | s, shown m:ss.s | linear | 96 x 24 each | `text` |
| 6 | Curve source | `curve` (`sonora` or a file; CLI `--curve`) | sonora, reference | - | stepped | 96 x 28 each | `kAccent` selected |
| 7 | Reference file | `curve` path | a readable audio file | - | - | 96 x 24 | `text` |
| 8 | Match reference loudness | `curve_loudness_match` (UI only; no CLI flag yet) | off, on | toggle | stepped | 16 x 16 | `kAccent` when on |
| 9 | Analyse, Propose, Stop | (actions, no value) | - | - | - | 104, 120, 88 x 32 | `kAccent`, `raised` |

Rule for 2 and 3: the Custom fields accept only the ranges above and the
preset rows are fixed. A preset holds exactly its row (ADR-0318 section 2);
any edited figure turns the destination into `custom`.

### 3.2 Chain parameters (cells in the expanded section; values are written by Apply)

Search bounds are the ADR-0318 section 5 bounds; a control outside the search
is shown read-only at the value the assistant writes.

| # | Card | Parameter id | Range (descriptor) | Search | Unit | Taper | px | Colour token |
|---|---|---|---|---|---|---|---|---|
| 10 | EQ, bell b = 1..4 | `bell{b}_on` | off, on | on when the bell is used | toggle | stepped | cell 88 x 24 | `kAccent` |
| 11 | EQ bell b | `bell{b}_freq` | descriptor range (dsp-engineer confirms) | free | Hz | log | cell 88 x 24 | `text` |
| 12 | EQ bell b | `bell{b}_gain` | descriptor range (dsp-engineer confirms) | <= 0 dB (cuts only) | dB | linear | cell 88 x 24 | `text` |
| 13 | EQ bell b | `bell{b}_q` | descriptor range (dsp-engineer confirms) | free | Q | log | cell 88 x 24 | `text` |
| 14 | Multiband | `bands` | 3 bands, 4 bands | fixed by the proposal | choice | stepped | segments | `kAccent` |
| 15 | Multiband band b | `band{b}.threshold` (band block, field 0 of 7 per band) | descriptor range | searched | dB | linear | cell 88 x 24 | `text` |
| 16 | Multiband band b | `band{b}.ratio` (field 1) | descriptor range; >= 1:1 | <= 3:1 | ratio | log | cell 88 x 24 | `text` |
| 17 | Multiband band b | `band{b}.attack`, `.release`, `.makeup` (fields 2, 3, 4) | descriptor range | fixed, not searched | ms, dB | per descriptor | cell 88 x 24 | `text` |
| 18 | Imager | `low_xover` | 40 to 500 | searched (confirm) | Hz | log | cell 88 x 24 | `text` |
| 19 | Imager | `width_low` | 0 to 200 | 0 to 100 % (narrowing only; 0 % is mono bass) | % | linear | cell 88 x 24 | `text` |
| 20 | Imager | `width_mid`, `width_high` | 0 to 200 | fixed at 100 % (not searched; the +-15 % rule belongs to a later slice) | % | linear | read-only cell | `textSecondary` |
| 21 | Console | `low_gain` (shelf at 100 Hz) | -9.0 to 9.0 | +-4 dB | dB | linear | cell 88 x 24 | `text` |
| 22 | Console | `lowmid_freq`, `lowmid_gain` | 80 to 1000; -9.0 to 9.0 | gain +-4 dB, freq searched | Hz, dB | log, linear | cell 88 x 24 | `text` |
| 23 | Console | `highmid_freq`, `highmid_gain` | 1000 to 8000; -9.0 to 9.0 | gain +-4 dB, freq searched | Hz, dB | log, linear | cell 88 x 24 | `text` |
| 24 | Console | `high_gain` (shelf at 10 kHz) | -9.0 to 9.0 | +-4 dB | dB | linear | cell 88 x 24 | `text` |
| 25 | Console | `comp_threshold` | -40.0 to 0.0 | searched | dB | linear | cell 88 x 24 | `text` |
| 26 | Console | `comp_ratio` | 1.00 to 20.00 (display `%.2f:1`) | fixed 2.00:1 | ratio | log | read-only | `textSecondary` |
| 27 | Console | `comp_attack`, `comp_release`, `comp_mix` | 5 to 100 ms, 50 to 1000 ms, 0 to 100 % | fixed at descriptor default, 100 % mix | ms, %, % | per descriptor | read-only | `textSecondary` |
| 28 | Console | `sat_drive` | 0.0 to 24.0 | fixed by the search's saturator amount | dB | linear | read-only | `textSecondary` |
| 29 | Console | `sat_mix` (saturator amount) | 0 to 100 | 0 to 30 % (eco cap) | % | linear | cell 88 x 24 | `text` |
| 30 | Console | `width` | 0 to 200 | fixed 100 % | % | linear | read-only | `textSecondary` |
| 31 | Console | `gain` | -12.0 to 12.0 | searched; larger moves spill to the EQ output (ADR-0318 section 8) | dB | linear | cell 88 x 24 | `text` |
| 32 | Console | `ceiling` | -6.0 to 0.0 | fixed at the destination ceiling | dBTP | linear | read-only | `kAccent` marker |
| 33 | Console | `limit_release` | 10 to 1000 | searched | ms | log | cell 88 x 24 | `text` |
| 34 | Console | `target_lufs` | -24.0 to -6.0 | not written: auto-level stays off | LUFS | linear | read-only, hidden in the cell list | - |
| 35 | Console | `auto_level` | off, on | fixed off (a second normaliser) | toggle | stepped | read-only, shows `off` | `textSecondary` |
| 36 | Console | `latency` | zero latency, true-peak look-ahead | fixed `true-peak look-ahead` (section 9, Q2) | choice | stepped | segments | `kAccent` |

## 4. States

Each state has one status line (`kTextSmall`, row 2.2) and a fixed set of
enabled controls. The strings are exact; an analyzer message follows the colon
when it gives one.

| State | Trigger | Status line | Shown | Enabled |
|---|---|---|---|---|
| Empty | window opened, nothing analysed | `Analyse the master to see where it stands. Analysing changes nothing.` | target and scope set, diagnosis area empty with `-` | Analyse, target, scope, curve, Cancel |
| No audio | the session's master has no audio in the range | `The master has no audio to analyse. Bounce a mix to the master first.` | empty | target, scope, Cancel |
| No region | scope is `Marked region`, no region marked | `Mark a region on the timeline, or choose Whole song.` | region readout `no region` | scope, Cancel |
| Analysing | render and diagnosis running | `Rendering the master offline. No network.` (phase 1 of 3) | progress bar (section 5.4), no diagnosis | Stop |
| Diagnosed | diagnosis done, no proposal yet | `Diagnosed. Propose a chain to reach -12.0 LUFS and -2.0 dBTP.` | diagnosis, cost with `-` for the chain | Propose chain, Analyse, target, scope, curve, Cancel |
| Searching | search running (phase 2 of 3) | `Searching. The best chain so far is shown: 132 of 300 evaluations.` | progress, best-so-far rows labelled `best so far` | Stop |
| Verifying | whole-song check (phase 3 of 3) | `Checking the whole song against the target.` | progress bar, last proposal greyed | Stop |
| Matched | all measures green | `Matched: every measure within tolerance.` | chain, cost green, A/B | Apply, A/B, Cancel, Analyse |
| Partly matched | at least one red or amber measure | `Partly matched: 2 measures red. Each red row says why.` | the red and amber rows with their reason | Apply, A/B, Cancel, Analyse |
| Budget reached | `stopped_at_budget` true | `Stopped at budget: 300 of 300 evaluations. Best chain found; not converged.` | as partly matched or matched, with the budget text | Apply, A/B, Cancel, Analyse |
| Crest limit reached | the target needs more crest loss than its limit | `Partly matched: loudness is short by 1.9 LU. The crest limit holds.` | crest row red (section 4.1), chain shown at the limit | Apply, A/B, Cancel, Analyse |
| Fix in the mix | a band > 6 dB off, low-end side louder than mid, or correlation < 0 (`needs_fix_in_mix`) | `Fix in the mix: 250 Hz is 7.4 dB too much. A master chain cannot fix this without harm. No chain is offered.` | band chip `FIX IN MIX`, reason block (section 4.2) | Open Mix Balance, Analyse, Cancel |
| Already dense | PLR under 8 dB (ADR-0318 section 8) | `Fix in the mix: the master is already dense (PLR 6.1 dB, under 8 dB). Nothing is left to trade for loudness.` | chain shown as a report only, every card ghosted, crest row note `the mix itself is dense` | Open Mix Balance, Analyse, Cancel |
| Already limited | the master's crest is past its limit before any chain (the plan's "already -9 LUFS crushed" case) | `Already limited: the master has less crest than its limit allows. No chain is offered without more crest loss.` | diagnosis and cost; crest row red; chain not offered | Analyse, Cancel |
| No reference | curve is `Reference file...` and no file is loaded | `No reference file: the Sonora curve is used.` | curve label `Curve: Sonora`; information, not an error | Choose file, Analyse, Cancel |
| Reference unreadable | file cannot be read as audio | `This file cannot be read as audio. The Sonora curve is not used in its place.` | drop zone error, file name kept | Choose file, Sonora curve, Cancel |
| Reference too short | under 10 s | `The reference is shorter than 10 s.` | - | Choose file, Sonora curve |
| No quiet passage | no 10 s above -40 LUFS | `No 10 s above -40 LUFS: the quiet check is not measured.` | quiet row `not measured` (grey) | as Matched |
| Edited | a chain value changed after the proposal | `Edited after the proposal: the verdicts are from the search, not from your edit.` | edited dots, verdicts greyed to `textSecondary` | Apply, A/B, Cancel, Analyse |
| Cancelled | Stop pressed (exit 130) | `Search stopped. No chain kept. The master is unchanged.` | progress frozen, no proposal | Analyse, Cancel |
| Interrupted | analyzer ended before it wrote a report | `Analysis interrupted: the analyzer stopped before it wrote a report. No chain kept.` | none | Analyse (retry), Cancel |
| Error | any other exit 1 | `Master assistant failed: ` + the analyzer's first message line | none | Analyse, Cancel |
| Applied | Apply done | `Applied as one undo step. Undo restores the Master chain exactly.` | footer: Close, Open Master strip | Close, Open Master strip |

### 4.1 The crest row, red and amber

Two numbers, never one. The crest row reads:

- `Needed for target: 9.4 dB (limit 6.0 dB)`: the crest loss the target would
  need. Red (`kToneBeyond`, chip `BEYOND`) when it is over the limit.
- `Achieved by the chain: 5.8 dB`: the loss of the chain shown. Green when it
  is within the limit.

Red on the first number is the honest signal that the target asks for more
limiting than the crest allows. The chain still stops at the limit, so the
loudness row is then red with the reason. Loudness never wins silently over
the crest limit; the owner may raise the limit only by choosing Custom and
accepting the red row (ADR-0318 section 4 and the plan's honest failure).

The crest limit is 6.0 dB at -12 LUFS or louder and 4.0 dB below -12 LUFS
(ADR-0318 section 3). Amber on the achieved number: within 0.5 dB of the limit.

### 4.2 Fix in the mix block

Shown in place of the chain, in the chain area:

```
FIX IN THE MIX
250 Hz is 7.4 dB too much on the master.
A master chain cannot take it out without harm to the rest of the mix.
[Open Mix Balance]   This assistant never edits a track.
```

Title `kTextOverline` in `kToneBeyond`; body `text`; the button is the only
action. The reason is the first reason only; the rest are listed under it.

### 4.3 Status words of the band chips

`WITHIN` (green), `CLOSE` (amber), `BEYOND` (red), `FIX IN MIX` (red, band
more than 6 dB off). Words always go with colour.

## 5. Behaviour

### 5.1 Scope

- `Whole song` (default): the diagnosis and the verification use the whole
  master render.
- `Marked region`: the diagnosis, and the search's excerpt, use the region. The
  chain still applies to the whole master (it is one set of inserts, not
  automation). The whole-song figures are then shown as `whole song, for
  information` in the cost panel, and the verification is on the region. See
  section 9, Q1.
- The search always uses an excerpt (default: the loudest 30 s by short-term
  LUFS plus the quietest 10 s above -40 LUFS). The excerpt is not shown as a
  control; the cost panel says `Search: loudest 30 s + quiet 10 s`.

### 5.2 Analyse

- Analyse renders the master offline through the bounce path to a temporary
  file and runs the diagnosis (section 2.3 to 2.5). It writes nothing to the
  session.
- Inserts on the Master that are a previous Master Assistant chain are excluded
  from the render, so a re-run starts from the mix. Foreign inserts are kept and
  part of the mix (ADR-0318 section 8).
- Temporary files are removed when the run ends, including on Stop and on error.

### 5.3 Propose chain

- Proposal runs the search (ADR-0318 section 5): population 12, at most 300
  excerpt renders, a fixed seed. The result is the same for the same input.
- Then one whole-song verification: the crest limit is re-checked (the console
  gain lowered 1 dB at a time, at most 8 times, until it holds), then at most
  one loudness correction of +-1 dB before the limiter.
- A pruned step (EQ bell at 0 dB, multiband at 1:1, imager at 100 %) is shown as
  `Not needed` and is not in the plan.

### 5.4 Progress and Stop

- Progress is three phases, each with its own count: `1 of 3 Rendering`,
  `2 of 3 Searching  132 / 300`, `3 of 3 Checking`. The bar is 736 x 8,
  well `Theme.sunken`, fill `kAccent`.
- The window never reads the wall clock for progress: the count is the only time
  signal. No ETA is shown.
- Stop cancels whichever phase runs. A cancelled run keeps nothing and removes
  its temporary files (exit 130, no report). Only Stop is enabled while a run
  is in progress; the window cannot be closed until it has stopped.

### 5.5 Edited values

- Any chain value may be changed before Apply. The first change moves the
  proposal to `Edited` (section 4): the edited card gets its dot, the verdicts
  are greyed, and there is no re-measure button (section 9, Q3, same default as
  Tone Match).

### 5.6 A/B, loudness matched (mandatory)

- A = `Before`: the master as it is now (previous assistant chain excluded).
  B = `After`: the same master through the proposed chain. Both are offline
  renders the analyzer already made.
- The louder side is turned down by `matched_ab_gain_db` (= minus the absolute
  difference of the two integrated loudness values). The gain applies to the
  preview only; the Master and the chain are not changed.
- The `Matched` badge is always lit. There is no unmatched listening in this
  window: no switch exists to turn the match off.
- A/B switches with no gap and the region loops. A and B play the same
  position.

### 5.7 Apply

- Apply writes the chain as ordinary inserts and parameter values in one undo
  step, named `Master Assistant: Sonora -12` (the destination's name and
  figure). Undo restores the Master chain bit-exactly.
- Any previous Master Assistant chain is replaced by the same step. Foreign
  inserts are kept, and the chain is placed after the last of them so the
  console stays the last stage.
- Apply is disabled in `Fix in the mix`, `Already dense` and while a run is in
  progress. After Apply the window stays open in `Applied`.

### 5.8 Cancel and close

- Cancel or the close button leaves the Master as it was. Nothing is written.
  Escape is Stop while a run is in progress and Cancel otherwise.

### 5.9 Bounce window: loudness ownership (ADR-0318 section 1, PR-C)

The Master chain owns loudness when the last active Master insert is a tagged
mastering console, not bypassed, with a ceiling set and auto-level off
(`master_loudness_owner()`, ADR-0318 section 8). The Bounce window reads that
same predicate from the session model; the UI does not re-implement it.

**Owner: yes.** The Bounce window opens with the loudness block in this shape:

```
LOUDNESS
[Normalise]  off, disabled        [Override...]
Loudness set by the master chain (target -12 LUFS, -2 dBTP).
```

- `Normalise` is off and disabled (`available` false, opacity 0.45, the same
  token as today's disabled stepper). It is not hidden: the owner sees why.
- The target stepper shows the chain's target, read-only.
- The line text is `textSecondary`, `kTextCaption`.
- `Override...` is a secondary button (104 x 24). It is off each time the window
  opens; the choice is never remembered.

**Override on** (after the owner presses Override, and confirms the summed
gain on the same row):

```
LOUDNESS   [Normalise] on   [-] -12 LUFS [+]
Chain -12.0 LUFS  +  override +1.8 dB  =  bounce -10.2 LUFS
Peaks may exceed the chain's -2.0 dBTP ceiling: the bounce caps sample peaks at -1 dBFS only.
[Remove override]
```

- The summed line is always shown when the override is on: chain's integrated
  loudness (from the last Master Assistant report), the override gain, and the
  bounce's result. When there is no report, it reads `Run Master Assistant to
  see the gain the override adds.`; the bounce recomputes the real gain when it
  renders.
- When the override gain is positive, the peak line appears in `kCaution`. A
  negative gain shows no warning: it is a turn-down.
- `Remove override` returns to the owner state.

**Owner: no** (no chain, the console bypassed or moved, or auto-level on). The
block is today's block (Normalise on, target -12 LUFS by default, the existing
hint). When the owner changes from yes to no while the window is open, the
status line shows once: `The master chain no longer owns loudness: Normalise is
on again.`

**Stems and one file each.** Unchanged: `Does not apply to one file each: stems
are never normalised.` The owner line is not shown in that mode.

### 5.10 Mix Balance hand-off

- `Open Mix Balance` opens the Mix Balance window (`ai.mix_balance`) on the same
  session. It is enabled only when that window exists; until then it is disabled
  with the tooltip `Mix Balance is not in this build.` (section 9, Q5).
- The assistant never edits a track. The Master window does not change when the
  hand-off is taken.

## 6. Integration

- Opened from the Master strip's insert menu as `Master Assistant...`, and from
  the Window menu. A separate window; it does not replace the insert panel.
- Chain parameter cells are the ADR-0304 cells, the same tokens as in
  `tone-match.md` section 6: `insertSlotHeight` 16, `insertCellMin` 88,
  `insertCellMax` 132, `insertPanelMinWidth` 360, `insertPanelMaxWidth` 720.
- After Apply the Master strip's insert panel shows the same plugins and values.
  The folded state is remembered per plugin kind, as the panel does now.

## 7. Colour tokens and themes

Two themes: **modern** (saturated) and **classic** (muted), as in the other
windows. The theme switch is not in the code yet (`tone-match.md` section 7,
open question 5); the classic column is specified and waits for it.

Reused verdict tokens (already in `ui/qt/src/theme.h`, no new value):

| Token | Meaning | Modern (dark) | Classic (dark), from tone-match section 7 | Text on fill |
|---|---|---|---|---|
| `kToneWithin` | WITHIN, green bars, Matched badge | `#4cd98f` | `#7fb89a` | `textOnAccent` |
| `kToneClose` | CLOSE, amber bars, crest amber | `#f0b64a` | `#c9a66a` | `textOnAccent` |
| `kToneBeyond` | BEYOND, FIX IN MIX, crest red, clipped bars | `#ff7a7a` | `#d9807f` | `textOnAccent` |

Contrast of text on these fills is the one `tone-match.md` section 7 computes
for the same hex values: `textOnAccent` on `kToneBeyond` 7.3:1, on `kToneClose`
10.1:1, on `kToneWithin` 10.2:1 (sRGB, computed, not on screen).

Reused tokens: `Theme.panel`, `raised`, `sunken`, `window`, `borderSubtle`,
`borderStrong`, `text`, `textSecondary`, `textTertiary` (only on `panel`, never
on `raised`), `textOnAccent`, `kAccent` (selection, focus, the chain's ceiling
marker), `kCaution` (override peak line, edited dot, NC tag), `kSelectionFill`
(the region on the timeline).

Not used: `kAlarm`. Its surfaces are reserved for engine banners, and a red
crest row or a red band never shares a surface with an engine error. The
`kToneBeyond` and `kAlarm` pair is checked on a render (unverified).

Colour meaning rule: the verdict colour is never the only cue. Every bar and
row carries its word (`WITHIN`, `CLOSE`, `BEYOND`, `FIX IN MIX`) or its number.

## 8. Sizes, DPI and cost (not measured)

- All sizes are px at 1x. Font metrics are unverified: `Inter` may be missing
  and `DejaVu Sans` is wider. The first lines to clip are the status line, the
  readout captions (`N dB to target`) and the card role lines. Measure at 680,
  760 and 720 px wide.
- DPI scaling: unverified. Hit sizes stay 24 px minimum at any scale.
- The spectrum chart is 27 rectangles and a zero line, redrawn on resize. No
  texture is used. Its GPU cost is not measured.
- The results area is a `Flickable` with a column. The chain row is a `Row` of
  four cards with the 728 px budget in section 2.7.
- The analysis is offline in the analyzer process; the window's cost is the
  JSON read and the progress text, not audio.

## 9. Open questions (each with the recommended default)

| # | Question | Default taken here | Who decides |
|---|---|---|---|
| 1 | Marked region: the chain is whole-master; is the verification on the region or the whole song? | Diagnosis and verdicts on the region (the target is the region's); whole-song figures shown as information. ADR-0318 says whole-song verification; the default changes that only for region scope. | architect |
| 2 | Latency mode of the console. `zero latency` makes the ceiling a sample peak; the target is in dBTP. | `true-peak look-ahead` for every assistant chain, shown as a fixed read-only choice. The latency it adds is written in the cost panel. | dsp-engineer, architect |
| 3 | Re-measure after a chain edit? | No button. Edits mark the proposal `Edited`; the verdicts stay from the search. Same as Tone Match. | architect |
| 4 | Custom integrated target -30 to -24 LUFS: the console's `target_lufs` descriptor range is -24 to -6, so -30 does not fit there. | The assistant never writes `target_lufs` (auto-level off). The Custom figure is kept in the plan's notes and the bounce target, not in the console. | dsp-engineer |
| 5 | Mix Balance window: no UI for it on main (the `mix_balance_*` headers exist). | Button disabled with a tooltip until the window exists. | ui-engineer, architect |
| 6 | Mid and high width (the imager's `width_mid`, `width_high`) and the +-15 % rule. | Shown at 100 % and not searched in this slice. | dsp-engineer |
| 7 | `Match reference loudness` has no CLI flag in ADR-0318. | UI option `curve_loudness_match`, off by default. The window does not send it until the CLI has a flag; plugin-engineer adds the flag with the renderer. | plugin-engineer, architect |
| 8 | Crest row: one number or two. | Two numbers (section 4.1): what the target needs, and what the chain achieves. The report carries both. | architect |
| 9 | Chain card names. | The descriptor names (`Sonora EQ`, `Sonora Multiband`, `Sonora Imager`, `Sonora Mastering Console`); role lines are generic. | owner, after the first listen |
| 10 | NC tag scope. | Shown only when a model or curve in use carries a non-commercial licence (ADR-0066, ADR-0318 section 7). Nothing in this slice ships one, so the tag does not appear. | architect |
| 11 | Override scope in the Bounce window. | Per opening of the window (off each time). Never saved to the session. | ui-engineer |

## 10. Handoff

- `ui-engineer`, slice S6 (`ui/master_assistant/`): build sections 1 to 7 and
  the states of section 4 (unit tests on the view model for each row of
  section 4, the states, not the pixels); layout measured at 680, 760 and 720
  px. Add the `kTextReadout` size token (section 2.3) and expose the three
  verdict tokens through `theme_object.h` only if they are not already exposed.
- `ui-engineer`, slice S8 (bounce), in two commits. First, a move only: the
  LOUDNESS block of `ui/qt/qml/BounceWindow.qml` (lines 353 to 399 on main) goes
  to `ui/qt/qml/BounceLoudnessBlock.qml`, the way `BounceRangeBlock` and
  `BounceStemsBlock` are made. `BounceWindow.qml` is exactly 500 lines on main,
  so the feature cannot be added in place; the code-structure rule and the
  refactor-and-feature rule both say the split goes first and separately. Then
  the feature: section 5.9, as a second commit in the same PR.
- `dsp-engineer`: confirm the ranges in section 3.2 against the descriptors
  (the EQ bell ranges and the multiband band fields are not read here), the
  search bounds, and Q2 and Q4 of section 9.
- `plugin-engineer`: confirm that Apply maps to existing insert and parameter
  operations with one undo group (no new operation), and that the Master's
  `latency` choice can be set by a parameter write.
- `visual-designer`: no screenshot to commit. A render, if the owner wants one,
  goes to `docs/images/` and stays ignored by git.

## 11. Unverified

- Font metrics, text clipping and DPI scaling (section 8).
- The EQ bell ranges, the multiband band-field order and the imager crossover
  search bounds: read from the names, not from the descriptors' numbers.
- Contrast of the classic column; the classic verdict values are carried from
  `tone-match.md`, not drawn on screen.
- The render cost of the 27-bar chart on resize.
- That the bounce's override readout (section 5.9) matches the bounce's own
  measurement after a render: it is the last report's figure until then.
