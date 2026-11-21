# Sonora Tone Match Drum - faceplate spec (kick and snare)

Contract: ADR-0325 (32 stable parameter ids, stage status), ADR-0326 (fit),
ADR-0327 (Voice is reserved). Headers and ranges are read from PR #1111
(`feat/tmd-neural-contract`, not merged when this was written):
`plugins/native/tonematch_drum/include/sonora/tonematch_drum/plugin_state.h`
and `src/plugin_state.cpp` (`kSpecs`). Plan: `planning/plans/ai.tone_match_drums_neural.md`
section 1.3 step 7. Rules: `.claude/rules/design-faceplates.md`, skill
`faceplate-design`. This file needs PR #1111 on main before `ui-engineer`
builds it (ids and ranges below must be re-checked against the merged
`kSpecs`). The shared `face*` tokens, the knob cell and the three theme columns
are defined in `docs/design/faceplate-tonematch.md` (sections 2.3 and 7); this
file adds only what differs.

Text only: no image is committed (owner, 2026-11-13). Original drawing from the
general idea of a drum processing channel: a row per stage in signal order,
knobs in small groups under engraved section names, a stage strip on top like
the stage LEDs of a channel strip. No photo, icon or font file is added, so
there is no licence to note; type is the theme's. No brand, logo, model number
or artist name appears anywhere. The unit is "Sonora Tone Match Drum".

Technique is the same as the guitar faceplate and the multiband panel: a QML
view hosted by the insert panel (ADR-0304), bound to descriptor parameters,
`Knob.qml`, choice segments, telemetry meters (`InsertTelemetry.qml`). Sizes px
at 1x.

## 1. Signal flow and layout

    input -> Shape -> Timbre -> + Voice -> trim EQ -> output, mix

Shape = our fixed DSP: gate/expander, transient, compressor, four bells,
saturator (`plugin_state.h`). Timbre = a `.nam` session asset (ADR-0323).
Voice = reserved (`kVoiceAvailable = false`): its controls exist in the state
and are drawn, but inert. Content width 616 (panel 640), as in the guitar spec.

```
+--------------------------------------------------------------------------+
| TONE MATCH DRUM   [ KICK ]                     [NC model]  [ bypass ]     |  header 28
+--------------------------------------------------------------------------+
| [1 SHAPE  on ] -> [2 TIMBRE on ] -> [3 VOICE  off: not available]  IN ==  |  stage strip 40
|                                                                    OUT == |
+--------------------------------------------------------------------------+
| SHAPE (  ) | GATE  THRESH RANGE RELEASE | TRANSIENT ATTACK SUSTAIN |      |
|            |       (  )   (  )  (  )    |   (  )      (  )         |      |  row 1  100
|            | COMP  THRESH RATIO ATTACK RELEASE                      |      |
|            |       (  )   (  )  (  )   (  )                         |      |
+--------------------------------------------------------------------------+
| BELL 1   BELL 2   BELL 3   BELL 4  | SAT   | TIMBRE         | OUT   MIX  |  row 2  140
|  gain     gain     gain     gain   | drive | [Off][Auto]    | (  )  (  ) |
|  freq     freq     freq     freq   |  (  ) | [Feather][Eco] |            |
+--------------------------------------------------------------------------+
| VOICE (inert) BLEND SENS  DELAY  POLARITY ALIGNED | TRIM EQ  LOW LOMID HIMID HIGH |  row 3  100
+--------------------------------------------------------------------------+
```

Height: 28 + 8 + 40 + 8 + 100 + 8 + 140 + 8 + 100 + 12 = 452 at 616 wide.
Row 1 needs 1 + 3 + 2 + 4 = 10 cells of 56 (560) + 2 separators of 12 = 584 <= 616.
Row 2: 4 bell columns 224 + 12 + sat 56 + 12 + timbre block 112 + 12 + out/mix
112 = 540 <= 616. Row 3: voice 5 cells 280 + 12 + trim 4 cells 236 = 528.

## 2. Parts

### 2.1 Header (28)

Same as the guitar header (name `TONE MATCH DRUM`, `NC model` tag, bypass `B`),
plus a **class badge**: 56 x 20, radius 3, text `KICK` or `SNARE` (`kTextSmall`
11, bold), fill `faceCap`, 1 px `faceArc` outline. The class is the state's
`class` field (`DrumClass`), not a parameter: it is read-only here (set by the
fit window). With no fit it shows the default class from `default_state()`
(`KICK`).

### 2.2 Stage strip (40)

Three stage chips in signal order, joined by 12 px arrows (`faceLabel`), fed by
`stage_report()` (`Stage::Shape|Timbre|Voice`, `active`, `reason`). Each chip is
156 x 32, radius 4, number + name `1 SHAPE`, `2 TIMBRE`, `3 VOICE`
(`kTextSmall`, bold, upper case) and a state word.

| Chip state | Look | State word |
|---|---|---|
| Active | fill `faceCap`, 3 px left bar `faceOk`, text `faceText` | `on` |
| Inactive with reason | fill `faceBody`, 1 px outline `faceOff`, bar `faceOff`, text `faceLabel` | the reason's short form, elided, full `reason` in the tooltip |
| Voice reserved (`kVoiceAvailable == false`) | as inactive, bar `faceCaution` | `not available` ; tooltip `Voice is not available in this build` |
| Shape with `shape_amount` = 0 | inactive look | `bypassed` |
| Timbre with `timbre_variant` = 0 (Off) or no timbre asset | inactive look | `off` or `no model installed` (as the guitar display) |

The reason strings come from `StageStatus::reason`, verbatim in the tooltip;
the chip's short word is chosen by the UI from `active` and the stage, never
parsed from the reason text. Click on a chip scrolls to its section and moves
focus there (no state change). The two meters sit at the strip's right end:
`IN` and `OUT` horizontal bars 96 x 8 (wells `faceWell`), peak hold tick,
colours `meterGreen` to -12 dBFS, `meterAmber` to -3, `meterRed` above, with the
latched `meterOverOn` dot; one line `waiting for the plug-in` when no telemetry.

### 2.3 Sections

Each section has a caption (`kTextOverline` 9, upper case, `faceLabel`) over a
1 px `borderSubtle` rule and knobs in the guitar cell (56 x 84, knob 40, label
14, readout 14; section 2.3 of the guitar spec).

- **SHAPE** (row 1 left): the `shape_amount` knob, caption `SHAPE`, separated
  from the groups by a rule. 0 bypasses the whole Shape stage (the chip says
  `bypassed`); the groups below are not dimmed at 0 (they are still saved and
  the parameters still automate) but their knob arcs use `faceOff`.
- **Bell pair column** (row 2): 56 x 140, caption `BELL n`. Top knob 40 =
  `eqn_gain_db` (label `GAIN`), below it a 32 knob = `eqn_freq_hz` (label
  `FREQ`, log). Gain bipolar from 12 o'clock. Readouts: `+3.5 dB`, `2.5 kHz`
  (Hz text rules of `docs/design/multiband-faceplate.md` section 1).
- **Timbre block** (row 2): 112 x 84, caption `TIMBRE`, four-step choice as a
  2 x 2 grid of segments `Off | Auto` over `Feather | Eco`, each 56 x 24 (four
  steps = segments, ADR-0304). Tooltips: `Auto tries the feather model, then the
  eco variant when the budget refuses it`. A status line under it
  (`kTextCaption`, one line) shows the Timbre stage's reason when inactive,
  the loaded variant (`feather`, `eco`) otherwise, and uses the same lamp rules
  and no-model text as the guitar display (`no model installed`).
- **Voice section** (row 3 left): caption `VOICE`; while
  `kVoiceAvailable == false` the whole section is drawn at opacity 0.45, all
  five controls `enabled: false`, with an inline line `Voice is not available
  in this build` (`kTextCaption`, `faceCaution`). Their parameters still show
  the stored values and the 0 % default blend; nothing writes them. When Voice
  becomes available (D4 merged, owner did not veto) the section is enabled by
  one flag, with no layout change. With Voice enabled but no voice asset in
  the state, `voice_blend` is held at 0 and its readout shows `no voice`
  (the contract refuses blend > 0 without a voice, `parse_state`).
- **Trim EQ** (row 3 right): four knobs `LOW`, `LOW MID`, `HIGH MID`, `HIGH` as
  in the guitar spec, bipolar +/-12 dB. The corners are the DSP's fixed values;
  the plugin engineer supplies them (unverified; the drum DSP is not built, so
  the captions `120 Hz ...` of the guitar spec are not copied here).
- **Output block** (row 2 right): `OUT` and `MIX`.

## 3. Controls table

Ids, ranges, defaults and stepped flags are the contract's `kSpecs` (all 32, in
enum order). Tapers are NOT in the contract (it holds ranges only; the drum
descriptor does not exist yet): the column below is this spec's proposal
following the natives the Shape stage takes after, for `dsp-engineer` to
confirm. Size column: knob px; every control sits in a 56 x 84 cell unless noted.
Colour tokens are in section 5.

| # | Control | Param id | Range | Default | Unit | Taper | Size (px) | Colour token |
|---|---|---|---|---|---|---|---|---|
| 1 | Input | `input_db` | -24..+24 | 0 | dB | Linear | knob 40 | `faceArc` bipolar |
| 2 | Shape amount | `shape_amount` | 0..1 | 1 | % | Linear | knob 40 | `faceArc` |
| 3 | Gate threshold | `gate_threshold_db` | -96..0 (-96 = off) | -96 | dB | Linear | knob 40 | `faceArc` |
| 4 | Gate range | `gate_range_db` | -80..0 | -80 | dB | Linear | knob 40 | `faceArc` |
| 5 | Gate release | `gate_release_ms` | 1..2000 | 100 | ms | Log | knob 40 | `faceArc` |
| 6 | Transient attack | `transient_attack_db` | -15..+15 | 0 | dB | Linear | knob 40 | `faceArc` bipolar |
| 7 | Transient sustain | `transient_sustain_db` | -15..+15 | 0 | dB | Linear | knob 40 | `faceArc` bipolar |
| 8 | Comp threshold | `comp_threshold_db` | -60..0 | 0 | dB | Linear | knob 40 | `faceArc` |
| 9 | Comp ratio | `comp_ratio` | 1..20 | 1 | :1 | Log | knob 40 | `faceArc` |
| 10 | Comp attack | `comp_attack_ms` | 0.05..300 | 10 | ms | Log | knob 40 | `faceArc` |
| 11 | Comp release | `comp_release_ms` | 5..3000 | 150 | ms | Log | knob 40 | `faceArc` |
| 12 | Bell 1 freq | `eq1_freq_hz` | 20..20000 | 60 | Hz | Log | knob 32 | `faceArc` |
| 13 | Bell 1 gain | `eq1_gain_db` | -18..+18 | 0 | dB | Linear | knob 40 | `faceArc` bipolar |
| 14 | Bell 2 freq | `eq2_freq_hz` | 20..20000 | 400 | Hz | Log | knob 32 | `faceArc` |
| 15 | Bell 2 gain | `eq2_gain_db` | -18..+18 | 0 | dB | Linear | knob 40 | `faceArc` bipolar |
| 16 | Bell 3 freq | `eq3_freq_hz` | 20..20000 | 2500 | Hz | Log | knob 32 | `faceArc` |
| 17 | Bell 3 gain | `eq3_gain_db` | -18..+18 | 0 | dB | Linear | knob 40 | `faceArc` bipolar |
| 18 | Bell 4 freq | `eq4_freq_hz` | 20..20000 | 8000 | Hz | Log | knob 32 | `faceArc` |
| 19 | Bell 4 gain | `eq4_gain_db` | -18..+18 | 0 | dB | Linear | knob 40 | `faceArc` bipolar |
| 20 | Saturation drive | `sat_drive_db` | 0..36 | 0 | dB | Linear | knob 40 | `faceArc` |
| 21 | Timbre variant | `timbre_variant` | 0 Off, 1 Auto, 2 Feather, 3 Eco | 1 | choice | Stepped | segments 2 x 2 of 56 x 24 | on `faceArc` |
| 22 | Voice blend | `voice_blend` | 0..1 | 0 | % | Linear | knob 40, inert | `faceArc` at 0.45 |
| 23 | Voice sensitivity | `voice_sensitivity` | 0..1 | 0.5 | % | Linear | knob 40, inert | same |
| 24 | Voice delay | `voice_delay_ms` | -5..+5 | 0 | ms | Linear | knob 40, inert | same, bipolar |
| 25 | Voice polarity | `voice_polarity` | 0 normal, 1 inverted | 0 | switch | Stepped | 2 x 32 x 24, inert | same |
| 26 | Aligned | `aligned` | 0 off, 1 look-ahead | 0 | switch | Stepped | 2 x 32 x 24 | on `faceArc` |
| 27 | Trim low | `trim_low_db` | -12..+12 | 0 | dB | Linear | knob 40 | `faceArc` bipolar |
| 28 | Trim low mid | `trim_low_mid_db` | -12..+12 | 0 | dB | Linear | knob 40 | same |
| 29 | Trim high mid | `trim_high_mid_db` | -12..+12 | 0 | dB | Linear | knob 40 | same |
| 30 | Trim high | `trim_high_db` | -12..+12 | 0 | dB | Linear | knob 40 | same |
| 31 | Output | `output_db` | -24..+12 | 0 | dB | Linear | knob 40 | `faceArc` bipolar from 0 dB |
| 32 | Mix | `mix` | 0..1 | 1 | % | Linear | knob 40 | `faceArc` |
| - | Bypass | (index 0) | off/on | off | switch | Stepped | 24 x 24 | `Theme.bypass` |
| - | Input meter | telemetry `in_peak_db` (to add) | -60..+6 | - | dBFS | Linear | 96 x 8 | meter tokens |
| - | Output meter | telemetry `out_peak_db` (to add) | -60..+6 | - | dBFS | Linear | 96 x 8 | meter tokens |
| - | Comp GR (optional) | telemetry `gr_db` (to add) | 0..24 | - | dB | Linear | 8 x 44 in the COMP group | `faceCaution` |

Notes: "Aligned" is the only parameter that changes reported latency; with
`aligned` on the faceplate shows a `1.5 ms` tag (`kAlignedLookaheadMs`,
`latency_samples()`) beside the switch and the tooltip `Adds 1.5 ms of
look-ahead, reported as latency`; off = 0 samples (ADR-0011 Amendment 3). The
Aligned switch stays enabled while Voice is inert (it only affects Voice's
alignment today; the tag still reports the real latency). Readout formats:
dB `%.1f dB`, ms `%.1f ms` (`%.0f` at 100 and above), Hz as in the guitar spec,
percent `100 %`, ratio `4.0:1`, gate `off` at -96, `1.0:1` shown as `1.0:1`.

Shape group order inside row 1 follows the DSP order: gate, transient,
compressor (the bells and saturator follow in row 2, which is the profile's
`gate -> eq -> transient -> compressor -> saturator -> eq` simplified to the
contract's parameter order; the UI order is for reading, not routing).

## 4. States

| State | Appearance |
|---|---|
| No fit yet (fresh insert) | class badge `KICK`; Shape chip `on` (it has defaults and `shape_amount` 1, all neutral), Timbre chip `no model installed`, Voice chip `not available`; knobs live |
| Shape fitted, no model | as above, Shape knobs show the fitted values |
| Timbre refused (budget) | chip inactive with the contract reason; Eco chip fallback is the plugin's, shown in the status line under the Timbre block |
| Voice not available | section drawn, opacity 0.45, disabled, inline line (section 2.3) |
| Voice available, not enabled by a fit | blend 0 %, readout `0 %`; sensitivity, delay, polarity live |
| `aligned` on | `1.5 ms` tag; the host reports the latency, PDC moves (the UI does not compute it) |
| Plug-in faulted | whole view opacity 0.45, `enabled` false |

Interaction, hover, focus ring, keyboard and automation dot are the guitar
spec's (sections 2.3 and 4). Tab order: header, stage chips, row 1, row 2,
row 3, left to right; inert Voice controls are skipped by Tab while disabled.

## 5. Tokens, themes and contrast

Shared tokens `faceBody`, `faceWell`, `faceCap`, `faceLabel`, `faceText`,
`faceDisplayText`, `faceArc`, `facePointer`, `faceCaution`, `faceOk`,
`faceAlarm`, `faceOff` and their dark, classic and light values are in
`docs/design/faceplate-tonematch.md` section 7; the contrast table there
applies unchanged (the same pairs: labels, text and readouts on the face and the
wells, lamps on the wells, pointer on the cap). Pairs used only here, computed
with the same method (WCAG 2.x, from the sRGB values; not measured on screen):

| Pair | Dark | Classic | Light | Need |
|---|---|---|---|---|
| `faceLabel` on `faceCap` (chip text at rest) | 6.3 | 6.6 | 7.1 | 4.5 |
| `faceOff` on `faceBody` (inactive chip outline and text) | 4.5 | 5.0 | 5.2 | 3 (outline), 4.5 (text) |
| `faceCaution` on `faceBody` (`not available`, GR bar) | 8.6 | 7.5 | 5.0 | 4.5 |
| Inert Voice controls (opacity 0.45) | n/a | n/a | n/a | disabled controls are exempt (WCAG 1.4.3); the line `Voice is not available in this build` is not dimmed and uses `faceCaution` |

Type scale as the guitar spec; chips use `kTextSmall` 11 bold upper case.
The stage chip's left bar and the lamp never carry meaning by colour alone: each
chip also writes its state word.

## 6. Widths

Panel 360..720, default 456, content = panel - 24.

| Panel | Result |
|---|---|
| 640 and up | layout of section 1; extra width spreads the gaps between sections and widens the stage chips (max 200) |
| 456 | each row wraps its groups (a group is never split): row 1 in two lines (SHAPE + GATE + TRANSIENT, then COMP), row 2 in two (bells, then SAT + TIMBRE + OUT/MIX), row 3 in two (VOICE, then TRIM); the meters go under the stage chips; height about 760, vertical scroll |
| 360 | horizontal `Flickable` per row; stage strip and header stay fixed |

## 7. What the engineers build

`ui-engineer`:

- `DrumFace.qml` and its rows, reusing the guitar faceplate's knob cell, header
  and the `face*` tokens (both faceplates share one set of tokens and one knob
  cell; build the guitar one first or together); a `StageChip` component bound
  to `stage_report()`; a flag that enables the Voice section when
  `kVoiceAvailable` is true. View-model tests for the stage-chip table and the
  Voice-inert state, not pixels.
- Class badge read from the state's `class`.

`plugin-engineer` / `dsp-engineer`:

- The drum descriptor (ids in enum order, index 0 bypass, ranges as the
  contract), confirm the tapers of section 3, the trim EQ corners, and the
  telemetry meters `in_peak_db`, `out_peak_db` and optionally `gr_db`.
- Expose `stage_report()` and the Timbre status to the editor on the control
  thread (never from `process`).

## 8. Open questions (default taken)

| # | Question | Default |
|---|---|---|
| 1 | Show the Voice section while it is inert? | Yes, disabled and labelled: the state is final and the decision to enable it is the owner's (ADR-0327 section 3); hiding it would move the layout later. If the owner vetoes Voice, the section and its chip are removed together, rows 3 left and the chip strip shrink. |
| 2 | Comp GR meter | Optional (listed in section 3), off by default until `plugin-engineer` publishes `gr_db`. |
| 3 | Per-class layouts | None: kick and snare share the faceplate; only the badge and the fitted values differ. |

## 9. Unverified

- The merged ids and ranges (PR #1111 was open when this was written); the
  tapers of section 3 (the contract has none); trim EQ corners; whether the
  drum DSP's gate threshold at -96 dB reads as off in the descriptor's format.
- Font metrics at 11 px for `TRANSIENT`, `SUSTAIN`, `Feather`; DPI at 125 and
  150 %; classic and light columns on screen; selected-segment text contrast
  in classic and light.
- Render cost of four rows of 22 knobs plus chips and two meters: not measured
  (rectangles and arcs, no texture). The 456 px wrapped heights are from the
  width budget, not a render.
- That the insert panel can host a 452 px-tall custom view (the multiband
  panel is 304 plus the strip; no larger one was read).
