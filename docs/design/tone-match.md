# Tone Match window - visual spec (ai.tone_match_plugin, slice D)

Plan: `planning/plans/ai.tone_match_plugin.md` (sections 1, 2, 6). Decisions:
`brain/decisions/ADR-0309-tonematch-native-chain-search.md` (contract on main:
`plugins/analyze/include/sonora/analyze/`). Kick and snare: plan
`planning/plans/ai.tone_match_drums.md`, ADR-0311 (not in this slice; see
section 4). Rules: `.claude/rules/design-faceplates.md`, skill
`faceplate-design`.

Text only: no image is committed (owner, 2026-11-13). Everything here is an
original drawing: no photo, screenshot, icon or font file is added, so there is
no new licence to note. Fonts are the theme's own (`Theme.fontFamily`, see
`ui/qt/src/theme.h`). Sizes are px at 1x; 1 dp = 1 px at 1x.

The unit is **Tone Match**. No brand, product, model, artist or song name
appears in any string, tooltip or example. The reference file name is echoed
verbatim and never parsed or matched against a list.

## 0. What the window promises (help text, shown on Help)

> Tone Match matches the guitar chain's spectrum, distortion and dynamics to a
> reference region, using the chain's own native processors. It does not
> reproduce the mix bus, the room, the microphone blend, the guitar, the
> strings or your hands. When a feature stays red, the window says what the
> chain cannot reach. Nothing is hidden: every value of the proposed chain is a
> normal insert parameter you can edit.

## 1. Layout

Window: default 760 x 840, minimum 680 x 640, resizable. Side padding
`Theme.space3` (12). The reference block and the footer are fixed; the results
area (meters, chain) scrolls vertically when the window is short.

```
+--------------------------------------------------------------------------+
| Tone Match  -  Guitar                                        [?]  [x]    |  header 36
+--------------------------------------------------------------------------+
| REFERENCE  my-reference-file.wav                 [Choose file...]        |  row 20
| ~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~ |  waveform 96
|             [=====region 20.0 s=====]                                    |  (dashed = suggested)
| Region 20.0 s  (5.0 to 30.0 s)  [Suggest 20 s] [Use region]              |  row 24
| Class [ Guitar ][ Kick ][ Snare ]   [x] Guitar in a mix  [HPSS (local) v]|  row 28
| DI  "Tone Match DI 3"  (20.0 s)   [o Record DI 20 s]   [ Match ] [Stop]  |  row 32
| Ready. Match runs offline; no network.                                   |  status 16
+--------------------------------------------------------------------------+
| PROGRESS  Evaluations 132 / 400  [============------------]              |  row 24
| MATCH                                                    WITHIN 0 / 5    |
| Spectrum      [###|-----------]  0.9 dB   WITHIN                          |  row 56
|   residual note line                                                     |
| Cab           [##|------------]  1.1       CLOSE                          |
| Distortion    [#####|---------]  4.1 dB    BEYOND  > H2..H7, odd/even     |
| Dynamics      ...                                                        |
| Fizz          ...                                                        |
+--------------------------------------------------------------------------+
| PROPOSED CHAIN                                                           |  title 20
| [Pre EQ ][Saturator][Amp      ][Cab (IR)][Post EQ]                       |  cards 112
|  bells    drive     capture    IR        bells                           |
| Expanded: ADR-0304 parameter cells of the selected step                  |
+--------------------------------------------------------------------------+
| [ Reference | Mine ]   Matched to reference: -1.2 dB  [Cancel] [Apply]    |  footer 40
+--------------------------------------------------------------------------+
```

Vertical rhythm: `Theme.space2` (8) between blocks, `Theme.space1` (4) inside a
block.

## 2. Parts and sizes

### 2.1 Header and help

| Part | Size (px) | Detail |
|---|---|---|
| Header | 736 x 36 | `Theme.panel`; title `Tone Match` at `kTextTitle` (15), class name after a dash (`kTextBody`, `textSecondary`) |
| Help button | 24 x 24 | opens the section 0 text in a popover; no modal |
| Close | 24 x 24 | same as Cancel (section 5.6) |

### 2.2 Reference block

| Part | Size (px) | Detail |
|---|---|---|
| Name row | 736 x 20 | label `REFERENCE` (`kTextOverline`, caps, `textSecondary`); file name (`kTextBody`, `text`), echoed verbatim; elided in the middle only when it does not fit, full name in the tooltip |
| Drop zone | the whole block | a file dropped anywhere on the window loads it; empty state shows the hint in the waveform well |
| Waveform well | 736 x 96 | `Theme.sunken`, 1 px `borderSubtle`, radius `kRadius` (4); waveform drawn as a min/max line per pixel column in `textSecondary`, not as a texture |
| Region body | edge to edge of region | confirmed: fill `kSelectionFill` (accent at 20 %), 1 px outline `kAccent`; suggested (not yet confirmed): no fill, 1 px dashed `borderStrong` |
| Region handle | hit 24 x 96, line 2 px | line `text` at rest, `kAccent` when dragged or focused; grip 12 x 16, radius 3, fill `raised`, 1 px `borderStrong`, centred on the well's top edge |
| Region readout | 240 x 16 | `Region 20.0 s  (5.0 to 30.0 s)`, `kTextSmall` (11), `textSecondary` |
| Suggest button | 96 x 24 | secondary; label `Suggest 20 s`; sets the suggested region to the 20 s with most guitar-like sustained energy (ADR-0072 suggestion) |
| Use region button | 96 x 24 | primary (`kAccent` fill, `textOnAccent` text); confirms the suggested region; dragging a handle also confirms |
| Class selector | 3 segments of 96 x 28 | section 3 row 7 |
| Isolation row | 736 x 24 | checkbox 16 x 16 (accent when on) + label `Guitar in a mix`; backend combo 140 x 24 (section 3 row 9) |
| DI row | 736 x 32 | take name readout, Record DI button, Match, Stop |
| Status line | 736 x 16 | `kTextSmall`; carries the state sentences of section 4 |

### 2.3 Results area

| Part | Size (px) | Detail |
|---|---|---|
| Progress bar | 736 x 8 (row 24 with the count) | well `Theme.sunken`, fill `kAccent`; count `Evaluations 132 / 400` at `kTextSmall`; hidden when there is no search |
| Meter row | 736 x 56 | line 1 (40 px): name 128 wide (`kTextBody`, `text`), bar flexible (min 260) x 10 high, readout 112 wide (`kTextBody`, tabular), verdict chip 72 x 20. Line 2 (16 px): residual note, `kTextSmall`, `textSecondary`, one line, elided with tooltip |
| Meter bar | min 260 x 10 | well `Theme.sunken`; fill = distance / (2 x tolerance), capped at 100 %; tick at 1 x tolerance (1 px `text`); fill colour = verdict token |
| Verdict chip | 72 x 20, radius 4 | text `WITHIN`, `CLOSE` or `BEYOND` (`kTextCaption`, bold); fill = verdict token at full strength, text `textOnAccent` on all three (contrast in section 7) |
| Family expand | 24 x 24 | chevron; opens the sub-rows of section 2.4 (24 px each) |
| Chain title | 736 x 20 | `PROPOSED CHAIN` (`kTextOverline`); on a search in progress: `best so far` |
| Chain card | 136 x 112, gap 8 | section 2.5 |
| Chain row total | 5 x 136 + 4 x 8 = 712 | fits 736; under 712 px of content width the row scrolls sideways |

Verdict scale is the one the analyzer uses (`verdict_for`, ADR-0309 section 2):
within = distance <= 1 x tolerance; close = <= 2 x; beyond = more. Words are
always shown with the colour (colour is never the only cue).

### 2.4 Feature rows (report keys, shown when a family is expanded)

| Meter (plan name) | Report family.value | Row label | Unit | Tolerance (1 x) |
|---|---|---|---|---|
| Spectrum | spectrum.fine_db | Spectrum, 1/12 oct, 80 Hz to 8 kHz | dB RMS | 1.5 dB |
| Cab | timbre.mfcc | Cab texture (MFCC 1-13 mean and std) | distance | 2.0 |
| Distortion | harmonics.levels_db | Harmonics H2 to H7 (max) | dB | 3 dB |
| Distortion | harmonics.odd_even_db | Odd / even ratio | dB | 2 dB |
| Distortion | harmonics.slope_db_per_10db | Level slope (soft to loud, 10 dB apart) | dB per 10 dB | 2 dB |
| Dynamics | dynamics.crest_db | Envelope crest | dB | 1.5 dB |
| Dynamics | dynamics.onset_sustain_db | Onset to sustain | dB | 1.5 dB |
| Dynamics | dynamics.decay_ms | Decay 10 to 90 % | % | 20 % |
| Fizz | fizz.flatness | Flatness above 5 kHz | 0 to 1 | 0.05 |
| Fizz | fizz.level_db | Level 5 to 12 kHz rel. total | dB | 2 dB |

The plan names five meters: Spectrum, Distortion, Dynamics, Fizz and Cab. The
Cab meter reads the timbre family (MFCC), the only family that sees the cabinet
texture; the name is kept from the plan. If the owner reads it as wrong, the
label changes to "Timbre" (section 9, open question 7). The meter readout shows
the worst row of its group; expanded, every row shows its own value, target and
tolerance.

### 2.5 Chain step card (`ChainStepCard.qml`, one per proposal step)

| Part | Size (px) | Detail |
|---|---|---|
| Card | 136 x 112, radius 4 | fill `raised`, 1 px `borderSubtle`; selected: 1 px `kAccent` |
| Role line | 136 x 16 | `Pre EQ`, `Saturator`, `Amp`, `Cab`, `Post EQ` (`kTextSmall`, `textSecondary`) |
| Name line | 136 x 20 | our plugin name (`kTextBody`, `text`); amp shows the capture id verbatim |
| Readouts | 2 rows x 20 | the two most important values of the step (section 3 row 18), `kTextSmall`, tabular numerals |
| Edited dot | 6 x 6 | top right; `kCaution` when the user changed a value after the match |
| NC tag | 56 x 16 | section 2.6 |
| Ghost (no amp) | 136 x 112, dashed 1 px `borderStrong`, no fill | text `No amp` and `no captures installed`; the step is absent from the proposal |

The card is a summary. The full parameter list of the selected step opens below
the row as ADR-0304 cells (`InsertParamSection`, `InsertParamCell`): a `Flow` of
cells, `insertCellMin` 88 px per column, a choice with at most six steps as
segments, a readout never elided. The section folds as in the insert panel.

### 2.6 NC tag

Label `NC model`, 56 x 16, radius 2, 1 px `kCaution` outline, text `kCaution`
at `kTextCaption` (10). Shown only when a model in use carries a non-commercial
licence in its manifest (ADR-0066): the ML isolation backend, or the capture on
the amp step. Tooltip: `This model's licence is non-commercial. Check it before
you use the result commercially.` It is absent when no such model is in use,
and it is never a warning about an artist, a product or a file name.

### 2.7 Footer

| Part | Size (px) | Detail |
|---|---|---|
| A/B toggle | 2 segments of 96 x 28 | `Reference` (A) and `Mine` (B); selected: `kAccent` fill, `textOnAccent`; section 5.5 |
| Gain readout | text, flexible | `Matched to reference: -1.2 dB`; `kTextSmall`, `textSecondary`; `Matched to reference: 0.0 dB` when already equal |
| Cancel | 88 x 32 | secondary (`raised`, `text`) |
| Apply | 104 x 32 | primary (`kAccent`, `textOnAccent`); disabled as section 4 says |

## 3. Controls

Columns: control | parameter id (plugin param, or the CLI and report key) | range
| unit | taper | size px at 1x | colour token. Ids of chain parameters are the
native descriptor ids the analyzer uses (`instrument_profile.h`,
`guitar_profile()`); ranges are the profile's.

| # | Control | Parameter id | Range | Unit | Taper | Size px | Colour token |
|---|---|---|---|---|---|---|---|
| 1 | Reference drop zone | file (WAV/BWF, whatever the analyzer's reader opens) | file at least 5 s | - | - | 736 x 96 | `sunken`, `borderSubtle` |
| 2 | Region start | `--region S` (`region_start_s`) | 0 to (end - 5.0) | s, 0.1 | linear | handle 24 x 96 | `kSelectionFill`, `kAccent` |
| 3 | Region end | `--region E` (`region_end_s`) | (start + 5.0) to min(start + 30.0, file length) | s, 0.1 | linear | handle 24 x 96 | as row 2 |
| 4 | Region length | derived (E - S) | 5.0 to 30.0 | s, 0.1 | - | readout 240 x 16 | `textSecondary` |
| 5 | Suggest 20 s | - (ADR-0072 suggestion) | default length 20.0 | s | - | 96 x 24 | `raised`, `text` |
| 6 | Use region | - (confirms S and E) | - | - | - | 96 x 24 | `kAccent` |
| 7 | Class selector | `--class` (`class`) | `guitar` enabled; `kick`, `snare` disabled | enum | - | 3 x (96 x 28) | selected `kAccent`; disabled `textTertiary` |
| 8 | Isolation toggle | `--isolate none` / `hpss` | on = backend chosen, off = `none` | bool | - | 16 x 16 + label | `kAccent` when on |
| 9 | Isolation backend | `--isolate hpss` / `ml` | `HPSS (local)` always; `ML stem model` only when installed | enum | - | 140 x 24 | `raised`, `text`; unavailable `textTertiary` |
| 10 | Record DI | `--di` (a normal take) | length = region length, 5.0 to 30.0 | s | - | 120 x 32 | `raised`; the dot `kRecord` |
| 11 | DI take readout | take name | - | - | - | 240 x 16 | `text` |
| 12 | Match | runs `sonora-analyze tonematch` | enabled per section 4 | - | - | 96 x 32 | `kAccent`, `textOnAccent` |
| 13 | Stop | cancels the search (exit 130) | visible while searching | - | - | 72 x 32 | `raised`, `text` |
| 14 | Progress bar | `evaluations` / `budget` | 0 to 400 (`budget` from the report) | count | linear | 736 x 8 | `sunken`, `kAccent` |
| 15 | Meter bar | `distance / (2 x tolerance)` | 0 to 100 % of 2 x tolerance | % | linear | min 260 x 10 | verdict token |
| 16 | Verdict chip | `verdict` (`green`, `amber`, `red`) | WITHIN / CLOSE / BEYOND | word | - | 72 x 20 | verdict token |
| 17 | Chain step card | `plugin_id` in the chain template | 4 or 5 steps | - | - | 136 x 112 | `raised`, `borderSubtle` |
| 18 | Chain values (listed, editable) | `saturator`: `drive` 0 to 36, `shape` 0 to 2, `mode` 0 to 1, `focus` 500 to 8000 Hz, `tone` -12 to 12; `amp`: `input` -24 to 24; `eq`: `bellN_freq` 20 to 20000 Hz, `bellN_gain` -24 to 24 dB (N = 1 to 4, pre and post) | as the profile | see note | `focus`, `bellN_freq` log; the rest linear | cells per ADR-0304 | `text`, `textSecondary` |
| 19 | A/B toggle | - | Reference / Mine | - | - | 96 x 28 each | `kAccent` selected |
| 20 | Gain readout | derived loudness difference, preview only | dB, 0.1 | dB | - | text | `textSecondary` |
| 21 | Cancel | - | - | - | - | 88 x 32 | `raised`, `text` |
| 22 | Apply | writes the proposal (section 5.7) | enabled per section 4 | - | - | 104 x 32 | `kAccent`, `textOnAccent` |
| 23 | NC tag | model manifest licence (ADR-0066) | shown when applicable | - | - | 56 x 16 | `kCaution` |
| 24 | Edited dot | - | shown after a value changes | - | - | 6 x 6 | `kCaution` |
| 25 | Help | - | - | - | - | 24 x 24 | `textSecondary` |

Unit note for row 18: the profile gives the ranges but not the units of
`drive`, `shape`, `mode` and `tone`. The cells show the descriptor's own unit;
`dsp-engineer` confirms those units and their tapers before the build (section
9, open question 6). The chain's `output` is never shown as a search control:
level is matched by loudness (section 5.5), and the output stays as the track
has it.

Minimum hit target 24 px everywhere; keyboard focus ring 1 px `kAccent` outside
the control.

## 4. States

Each state has one status line (`kTextSmall`, status line row 2.2) and a fixed
set of enabled controls. These strings are exact; the analyzer's own messages
are shown after `:` when it gives one.

| State | Trigger | Status line | Shown | Enabled |
|---|---|---|---|---|
| Empty | no reference | `Drop a reference audio file here, or choose a file.` | drop zone hint | Choose file, class, help |
| No region | reference loaded, no region confirmed | `Mark 5 to 30 s where the guitar is exposed.` | dashed suggestion | handles, Suggest, Use region |
| No DI | region confirmed, no DI take | `Record a DI take of 20.0 s on this track first.` | Record DI | Record DI, Choose file, Cancel |
| Ready | region and DI present | `Ready. Match runs offline; no network.` | Match | Match |
| Analysing | search running | `Searching. The best chain so far is shown.` | progress, best-so-far meters (labelled `best so far`) | Stop |
| Matched | all five meters WITHIN | `Matched: every feature within tolerance.` | chain, A/B | Apply, A/B, Cancel |
| Partly matched | at least one CLOSE or BEYOND | `Partly matched: 2 features beyond tolerance. Residuals show what the chain cannot reach.` | amber and red rows with notes | Apply, A/B, Cancel |
| Budget reached | `stopped_at_budget` true | `Stopped at budget: 400 of 400 evaluations. Best chain found; not converged.` | as partly matched or matched, with the budget text | Apply, A/B, Cancel |
| No captures installed | `captures_installed` false | `no captures installed: distortion is matched by the saturator only.` | ghost amp card with `no captures installed` | as matched |
| No model | ML backend selected, not installed | `ml stem model not installed. Choose HPSS (local) to continue.` | backend combo marked | `HPSS (local)` pick, Cancel; Match off until the pick |
| Reference invalid | file cannot be read as audio | `This file cannot be read as audio.` | drop zone error, name kept | Choose file, Cancel |
| Reference too short | length under 5.0 s | `The file is shorter than 5 s.` | - | Choose file |
| Region silent | region has no signal | `The region has no signal. Mark another region.` | region outline in `textSecondary` | handles |
| Sample rate converted | file not at 48 kHz | `Analysed at 48 kHz: the file is converted for the analysis.` (information, not an error) | status line | as ready |
| Cancelled | user pressed Stop (exit 130) | `Search stopped. No chain kept. The DI take stays on the track.` | progress frozen, no proposal | Match (again), Cancel |
| Interrupted | the analyzer ended before it wrote a report | `Search interrupted: the analyzer stopped before it wrote a report. No chain kept.` | none | Match (retry), Cancel |
| Error | any other exit 1 | `Match failed: ` + the analyzer's first message line | none | Match, Cancel |
| Edited | a chain value changed after the match | `Edited after the match: the residuals are from the search, not from your edit.` | edited dots, residuals greyed to `textSecondary` | Apply, A/B, Cancel |
| Not enough slots | the track has fewer free insert slots than steps | `Needs 4 free insert slots; this track has 2.` | Apply disabled | Cancel |
| Applied | Apply done | `Applied as one undo step. Undo restores the track's inserts.` | footer: Open insert panel, Close | Open insert panel, Close |
| Kick and snare | class selected while its profile is missing | tooltip `Kick and snare arrive with ADR-0311.` | class segment disabled | Guitar only |
| Too few hits (reserved, ADR-0311) | drums only | `Too few clean hits: 3 of 4 needed.` | hit strip (ADR-0311) | not in this slice |

The `No amp` ghost keeps the chain's shape visible, so the operator sees why
distortion is short. The `no captures installed` text is the analyzer's own
message (`kNoCapturesMessage`), printed as it is.

## 5. Behaviour

### 5.1 Reference

- Drop a file on the window or on the zone, or Choose file. One reference at a
  time. A new file replaces the old one and clears region, progress and
  proposal. The DI take stays (it is a normal take).
- The file name is shown as given; the window never parses it for a name, an
  artist or a product.

### 5.2 Region

- Handles drag on a linear time axis. A handle stops at its limit (5 s minimum
  length, 30 s maximum, file edges); it never pushes the other.
- Keyboard on a focused handle: Left and Right move 0.1 s, Shift+Left and
  Shift+Right 1.0 s, Home and End go to the limits.
- Dragging a handle confirms the region. Suggest puts the dashed region back.

### 5.3 DI recording

- Record DI records through the track's normal record path, length equal to
  the region (default 20.0 s). The take is kept on the track; Cancel or Stop
  never deletes it.
- The DI and the reference region are rendered to temporary files for the run;
  the temporary files are removed when the run ends.

### 5.4 Search and progress

- Progress comes from the analyzer's per-evaluation callback. Meters show the
  best-so-far residuals while searching and say `best so far`.
- Stop cancels the search. There is no partial proposal after a cancel: a
  cancelled search keeps nothing (exit 130 has no report).
- The window never reads the wall clock for progress: the count is the only
  time signal. No ETA is shown.

### 5.5 A/B and loudness

- A = Reference region. B = Mine: the DI through the proposed chain, rendered
  offline by the same chain processors the search used.
- Loudness: the quieter of the two is raised to the louder one's level, both
  measured with the analyzer's loudness normalisation. The gain readout shows
  the dB applied to the quieter side. The gain applies to the preview only; the
  track and the chain's output are not changed.
- A/B switches with no gap in the preview; the region loops.

### 5.6 Cancel and close

- Cancel or the close button leaves the track as it was. Nothing is written.
  While a search runs only Stop is enabled; the window cannot be closed until
  the search has stopped.

### 5.7 Apply

- Apply writes the steps as ordinary inserts and parameter values: one undo
  group, named `Tone Match: guitar`. Undo restores the strip bit-exactly.
- Steps go to the track's first free insert slots, in chain order. New aux and
  bus targets are not used for guitar (section 9, open question 2).
- Apply writes the values shown, including edits. After Apply the window stays
  open in `Applied`; Open insert panel selects the track's strip.

### 5.8 Keyboard focus order

Choose file, region handles, Suggest, Use region, class, isolation, backend,
Record DI, Match, Stop, A/B, Cancel, Apply. Enter runs Match when Match is
enabled; Escape is Stop while searching, Cancel otherwise.

## 6. Integration with the insert panel (ADR-0304)

- Opened from the insert menu of a guitar track, as a menu item `Tone Match...`.
  The window is a separate window; it does not replace the insert panel.
- Chain parameter cells are the ADR-0304 cells: name (wraps to two lines, then
  elided with tooltip), control, readout (never elided; the section widens its
  cells for the widest readout, up to `insertCellMax` 132). Tokens:
  `insertSlotHeight` 16, `insertCellMin` 88, `insertCellMax` 132,
  `insertPanelMinWidth` 360, `insertPanelMaxWidth` 720.
- The chain's `saturator` mode and the amp input are stepped or continuous as
  the descriptor says: a choice with at most six steps is segments, else a
  drop-down (`choose_choice_style`, `panel_layout.h`).
- After Apply, the strip's insert panel shows the same plugins and values; the
  folded state is remembered per plugin kind, as the panel already does.

## 7. Colour tokens and themes

Two themes: **modern** (saturated) and **classic** (muted), as the multiband
spec does. The theme switch picks a column. The switch is not in the code yet
(a grep for classic and modern finds nothing in `ui/qt`), so the classic column
is specified and waits for it (section 9, open question 5). A light column is
given for the verdicts only.

New verdict tokens (for `theme.h`; ui-engineer adds them, exposed through
`theme_object.h`):

| Token | Meaning | Modern (dark) | Classic (dark) | Light | Text on fill |
|---|---|---|---|---|---|
| `toneWithin` | WITHIN, green meter, Matched banner | `#4cd98f` | `#7fb89a` | `#1e7d4a` | `textOnAccent` |
| `toneClose` | CLOSE, amber meter | `#f0b64a` | `#c9a66a` | `#8a5a00` | `textOnAccent` |
| `toneBeyond` | BEYOND, red meter | `#ff7a7a` | `#d9807f` | `#b3261e` | `textOnAccent` |

Contrast, computed from the sRGB values (not measured on screen). Text on the
fill: `textOnAccent` (`#121417`) gives 10.2:1 on `toneWithin` modern, 10.1:1 on
`toneClose` modern, 7.3:1 on `toneBeyond` modern; 6.5 to 8.1:1 on the classic
values. The light text colour `text` is not used on any verdict fill (1.5 to
2.4:1). Fill against surface, for the meter bars: `toneWithin` modern 9.4:1 on
`panel`; `toneBeyond` modern 6.3:1 on `panel`, 5.4:1 on `raised`. Light column:
unverified (no light surface values were read; the text colour on a light fill
is not decided here).

Reused tokens (no new value): `Theme.panel`, `raised`, `sunken`, `window`,
`borderSubtle`, `borderStrong`, `text`, `textSecondary`, `textTertiary` (only
on `panel`, never on `raised`: 3.9:1), `textOnAccent`, `kAccent`, `kRecord`
(Record DI dot only), `kCaution` (NC tag, edited dot), `kSelectionFill`
(region body), `kAlarm` (banners only, not used here).

Colour meaning rule: `toneBeyond` is a new red (`#ff7a7a`), close to `kAlarm`
(`#ff5a5f`, banners). They must not look alike in one window: the banner of an
engine error and a red meter row never share a surface. ui-engineer checks this
on a render (unverified).

## 8. Sizes, DPI and cost (not measured)

- All sizes are px at 1x. Font metrics are unverified: `Inter` may be missing
  and `DejaVu Sans` is wider; the status line, chip text and card role line are
  the first to clip. Measure at 680, 760 and 720 px wide.
- DPI scaling: unverified; hit sizes stay 24 px minimum at any scale.
- The waveform is a line per column, redrawn on resize. Its GPU cost is not
  measured; no texture is used. The meter bars are rectangles.
- The results area is a `Flickable` with a column; the chain row is a `Row` of
  five cards with the 712 px budget above.

## 9. Open questions (each with the recommended default)

| # | Question | Default taken here | Who decides |
|---|---|---|---|
| 1 | Re-measure after a chain edit? | No button in this window: edits mark the report `Edited` and the residuals stay from the search. A re-measure needs an evaluate-only analyzer mode that ADR-0309 does not define. | architect |
| 2 | Where does Apply put the steps? | First free insert slots on the track, in chain order; blocked with a message when there are too few. | architect, ui-engineer |
| 3 | Isolation backend when ML is installed | The plan says ML replaces HPSS automatically. Default here: the backend combo defaults to `ML stem model` when installed, and `HPSS (local)` otherwise; a stored `ml` with the model gone is an explicit `No model` state, never a silent fallback (ADR-0066). | architect (plan wording vs explicit choice) |
| 4 | Preview path for B (Mine) | Offline render of the chain, played through the existing audition output; the track is never touched. The engine route is not defined here. | ui-engineer, architect |
| 5 | Classic theme column | Specified; waits for the theme switch (not in code). | ui-engineer |
| 6 | Units of drive, shape, mode, tone | Shown as the descriptor gives them; not in the profile. | dsp-engineer |
| 7 | Name of the Cab meter | `Cab` (plan wording), reads the timbre family. | owner, after the ABX |
| 8 | Colour of BEYOND and the banner red | `#ff7a7a` modern, new token; checked on a render. | ui-engineer |
| 9 | `NC model` label scope | Only models in use with a non-commercial manifest licence (ADR-0066). The default image ships none, so the tag appears only for a model the operator installs. | architect |

## 10. Handoff

- `ui-engineer` (slice S6, `ui/tone_match/`): build sections 1 to 7; add the
  three verdict tokens; unit tests on the view model for each row of section 4
  (the states, not the pixels); layout measured at 680, 760 and 720 px.
- `dsp-engineer`: confirm the units and tapers of row 18 and the verdict scale
  (section 2.3) against `chain_proposal.h` and `tone_features.h`.
- `plugin-engineer`: confirm that `Apply` maps to existing insert and parameter
  operations with one undo group (no new operation).
- `visual-designer`: no screenshot to commit; if the owner wants a render, it
  goes to `docs/images/` ignored by git, as the generated screenshot rule says.

## 11. Unverified

- Font metrics, text clipping and DPI scaling (section 8).
- Contrast of the light column; the classic column is computed, not on screen.
- Render cost of the waveform redraw on a 30 s region.
- Whether the Tone Match menu item fits the insert menu (InsertSlot.qml is not
  read for its menu here).
