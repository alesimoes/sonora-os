# AS Tonal Trim - faceplate spec (adaptive +/-3 dB master EQ)

Plan: `planning/plans/dsp.master_adaptive_eq.md` (PR #1134), slice E, section 2
and section 6. Decision record: ADR-0333 (Proposed, travels with the DSP
slice). Plugin id `sonora.tonaltrim`, directory `plugins/native/tonaltrim`.
Rules: `.claude/rules/design-faceplates.md`, skill `faceplate-design`. Sibling
specs this one copies the technique of: `docs/design/faceplate-tonematch.md`
(panel, knob cell, display, theme tokens) and `docs/design/multiband-faceplate.md`
(log/ERB handles, Hz pills, keyboard rules).

Text only: no image is committed (owner, 2026-11-13). Everything is an original
drawing from the general idea of a hardware graphic equaliser: a centre-zero
row of faders, a spectrum above it, a few knobs, a lamp row for limits. No
photo, icon or font file is added; the type is the theme's (`Theme.fontFamily`),
so there is no licence to note. No brand, logo, model number, product or artist
name appears in any string, token or sentence below. The unit is "Sonora Tonal
Trim", title text `TONAL TRIM`. Sizes are px at 1x (1 dp = 1 px).

Status: every parameter id, meter id and curve slot below is **proposed**: the
plugin-engineer confirms them against `plugins/native/tonaltrim/descriptor.json`
before `ui-engineer` binds them. Ranges and tapers are proposed for
`dsp-engineer` to confirm (section 12).

## 0. What the faceplate must make clear

1. What the plugin is doing now: 24 bands, each moving at most +/-3 dB, shown
   live, next to what it measured and what it is aiming at.
2. That it never does loudness, never does more than 3 dB, and that a larger
   need is a chain problem (the warning of section 7).
3. That A/B is loudness-matched, always (owner requirement, 2026-11-21).
4. The latency it declares, because it is a mastering insert before the limiter.

## 1. Reference and what is ours

The reference is the general type, described without any product:

- a row of centre-zero faders or lamps, 0 at the middle, boost up, cut down;
- a spectrum or analyser drawn above the row, on a shared frequency scale;
- a few knobs in one line, engraved labels, a small lamp row for limits.

Ours: the spectrum with a dashed target and a separate excess lane, the
applied curve drawn through the bar tips, the ceiling lamps (lit at the user's
range), the target-source segments, the warning rule, the matched A/B, and the
Live/High latency readout. Nothing here is taken from a screenshot.

## 2. Signal flow, layout and widths

The plugin sits last before the master limiter (or after the Master Assistant
chain). The face reads top to bottom in the order the signal is judged: what is
measured, what it is compared with, what is applied, then the controls that
change the judgement.

Content width 432 at the default panel 456 (panel - 24, ADR-0304). Panel min
360, max 720 (section 6).

```
+--------------------------------------------------------------------------+
| TONAL TRIM                       match -0.4 dB        [ A/B ]            |  header 28
+--------------------------------------------------------------------------+
| (o) tracking: Neutral                          IN   OUT                  |  display 56
|     LIVE 256 smp (5.3 ms)  sat 2/24  trim 0.8 dB    [ || ] [ || ]        |
+--------------------------------------------------------------------------+
| MEASURED vs TARGET   -- measured  -- target  -- excess   ERB scale        |  legend 14
| +20 |                                                                   |
|   +0 |_____________target (dashed)__________________________________     |  spectrum 80
| -20 |                                                                   |
| exc +6 |-------------------------------------------------------------- |  excess lane 32
|     -6 |  ~~~~ violet line ~~~~                                       |
|   100 Hz        1 kHz        10 kHz                                       |  axis 14
+--------------------------------------------------------------------------+
|        .   .   .   .   .   .   .  (ceiling lamps, one per band)           |  lamps 8
| +3 |  ||  |||  |||  |||  .....  bars: applied, centre 0, 16 px per dB      |  bars 96
|  0 |------------------------------------------------------------------    |
| -3 |  ~~ applied curve through the bar tips ~~                             |
|     53  106  169  244  334 ...  8.6k 10k 12k 15k   (24 labels)           |  labels 14
+--------------------------------------------------------------------------+
|   (DEPTH)      (RANGE)       (SPEED)      (BALANCE)                      |  knobs 84
|   50 %         3.0 dB        1.0x         T 50 / P 50                    |
+--------------------------------------------------------------------------+
| TARGET   [ Neutral ][ Master Assistant ][ Reference ][ Preset ]          |  target 84
| target file: none (Neutral: pink tilt -4.5 dB/oct, mean removed)  [...]  |
+--------------------------------------------------------------------------+
| STEREO  [ Linked | M/S ]              QUALITY  [ Live | High ]           |  mode 40
+--------------------------------------------------------------------------+
```

Total height: 28 + 8 + 56 + 8 + 148 + 8 + 120 + 8 + 84 + 8 + 84 + 8 + 40 + 12
= 620 at 456 wide (the panel scrolls vertically, as the generic panel does).

## 3. Parts

### 3.1 Header (28)

| Part | Size | Detail |
|---|---|---|
| Name | text, `kTextTitle` 15, bold, letter-spacing 0.5 | `TONAL TRIM`, `faceText` |
| Match readout | 96 x 14, `kTextSmall` 11, `faceLabel`, right of the name | `match -0.4 dB` (the loudness compensation of section 6); `match 0.0 dB` when equal; `match -` before the first measurement |
| A/B button | 56 x 24, label `A/B` | the bypass (processor index 0). Off = processing, label `A`, outline `faceArc`. On = raw, label `B`, fill `faceBypass` with `textOnAccent`. Tooltip: `A is processed, B is raw. Both are loudness-matched.` |
| Automation dot | 4 x 4, `Theme.accent` | left of a control's label when automated, as the generic cell does |

### 3.2 Status display (56 high, full width)

A recessed window (`faceWell`, radius 4, 1 px inner `borderSubtle`), two text
lines in `faceDisplayText`, plus two IN/OUT meters on the right (section 3.6).

| Item | Source | Rule |
|---|---|---|
| Lamp | target valid, transport, silence gate | 10 px dot at x 12. See the state table (section 8). |
| Line 1 (status text) | from the state, never empty | `tracking: Neutral` (the target's name) in `kTextBody` 13 |
| Line 2 left | `quality`, `in`, `sat`, `trim_rms` | `LIVE 256 smp (5.3 ms)` / `HIGH 1280 smp (26.7 ms)` in `kTextSmall` 11, tabular; then `sat 2/24`; then `trim 0.8 dB` |
| Eco chip | `quality` = Live | 40 x 14 chip `eco`, outline `faceDisplayText`, `kTextCaption` 10. Shown only for Live. It names the eco mode; it is not an alarm, so it is not coloured caution. |
| Latency text | session sample rate | the declared latency of the chosen quality, in samples and ms at the session rate (256 smp at 48 kHz = 5.3 ms; 1280 smp = 26.7 ms). Shown only, never edited here. |

### 3.3 Analysis panel (148 high, full width)

Shows the measured spectrum against the target, and the excess between them.
The frequency axis is ERB-spaced, the same as the bars (section 3.4), so a band
sits under its own spectrum. Axis labels show Hz.

| Part | Size | Detail |
|---|---|---|
| Legend | 14 | swatches: `measured` (1 px `faceLabel` line over a 18 % `faceLabel` fill), `target` (dashed `faceTarget`), `excess` (2 px `faceExcess`). Text `kTextCaption` 10, `faceLabel`. Right: `ERB scale` |
| Spectrum well | 432 x 80, radius 4, `faceWell`, 1 px `borderSubtle` | vertical scale **+/-20 dB** about the mean of the active bands (0 at the middle), grid at +/-10 (`graphGridMajor`), zero line 1 px `graphGridMajor` |
| Measured | fill + 1 px outline | the pre-processor spectrum from the telemetry spectrum ring (ADR-0272), resampled to 128 points, mean removed over the active band range. Fill `faceLabel` at alpha 0.18, outline 1 px `faceLabel`. Display only: the DSP decides from its own bands. |
| Target | 1.5 px dashed line | the target shape (the file slot `target`, mean removed over the same range), `faceTarget` |
| Off-scale | chevron 8 x 6 at the well edge | a target or measured point beyond +/-20 dB is clipped to the edge with a chevron, not drawn outside the well |
| Excess lane | 432 x 32, `faceWell` | vertical scale +/-6 dB, zero line, the excess curve (slot 1) in 2 px `faceExcess`; above zero = too much of the band against the target |
| Axis row | 14 | `100 Hz`, `1 kHz`, `10 kHz` in `kTextCaption` 10, `graphAxisText`; hidden where a handle pill covers them |
| Frequency handles | 2 lines, 2 px wide, full height of both wells | `low` and `high` (section 4). Colour `faceText` at rest, `Theme.accent` when focused or dragged. Grip 12 x 16, radius 3, `Theme.raised`, 1 px `borderStrong`, at the top edge. Hit area 24 wide. Hz pill as multiband. |
| Outside the active range | overlay `faceWell` at alpha 0.6 | the bands outside `low`..`high` are not adapted; the overlay says so |

### 3.4 Band bars (120 high, full width)

24 vertical bars, one per ERB band, centre-zero. They show the **applied** gain
live.

| Part | Size | Detail |
|---|---|---|
| Scale column | 20 wide, left | `+3`, `0`, `-3` in `kTextCaption` 10, `faceLabel`, aligned to the zero line and the +/-3 dB lines |
| Bar well | 96 high, `faceWell`, radius 4 | 16 px per dB: the full height is +/-3 dB, fixed, whatever `range` is, so a lower range reads as a shorter bar, not a bigger one |
| Slot | 17 wide at 456 (408 / 24) | bar 9 px wide, centred in the slot |
| Bar | from the zero line to the gain | boost `faceBoost` up, cut `faceCut` down; the sign is also the direction from the centre line, so colour is never the only cue |
| Ceiling guide | 1 px dashed `faceCeiling` at +/-`range` | the user's range; full width of the well |
| Zero line | 1 px `faceLabel` at alpha 0.5 | |
| Applied curve | 1.5 px `faceText` at alpha 0.8, through the bar tips | smooth curve over the 24 tips (slot 0; section 4.3). Drawn with at most 128 points. |
| Ceiling lamp | 6 x 6 dot, one per slot, row of 8 above the well | lit `faceCeiling` when `|g|` is at the user's range (`range` - 0.1 dB or more); `faceCap` otherwise. Lamps show the user's limit; they do not warn (that is section 7). |
| Band label | 14 high, `kTextCaption` 10, centred under the slot | the centre frequency (table 4.2). At 456 every label; at 360 every second one. |
| Hover | tooltip on a slot | `2.4 kHz  -1.2 dB applied  +0.3 dB excess` |

### 3.5 Controls row (84 high)

Four knob cells (section 3.7 cell rule: 56 x 84, label 14, knob 40, readout 14),
centred, 8 px gap: 4 x 56 + 3 x 8 = 248 at 456.

| Cell | Label | Readout format |
|---|---|---|
| Depth | `DEPTH` | `50 %` |
| Range | `RANGE` | `3.0 dB` (0.5 to 3.0) |
| Speed | `SPEED` | `1.0x`, with a 1x tick on the arc |
| Balance | `BALANCE` | `T 50 / P 50` (tonal over peaks, the two must sum to 100) |

The frequency limits are not knobs: they are the handles of section 3.3.

### 3.6 Meters (IN, OUT)

Vertical bars 10 x 40 at the right of the display, in a `faceWell` well with a
peak-hold tick (`Theme.meterHold`), captions `IN` and `OUT` (`kTextCaption`
10), readout `-12.3` under each in `kTextCaption` 10, `-` below -60. Colour by
level: `Theme.meterGreen` to -12 dBFS, `Theme.meterAmber` to -3, `Theme.meterRed`
above. Input is at the plugin input, output after the last stage. With no
telemetry the bar is not drawn and the text is `waiting for the plug-in`, as
`InsertTelemetry.qml` does.

### 3.7 Knob cell

Same as `docs/design/faceplate-tonematch.md` section 2.3: cell 56 x 84, label 14
(`kTextSmall` 11, caps, `faceLabel`), knob 40 x 40 (`Knob.qml`: cap `faceCap`,
track `borderStrong` 3 px, value arc `faceArc` 3 px, pointer `facePointer` 2 x
12, sweep 270 degrees). Balance is bipolar (starts at 12 o'clock, default 0.5).
Speed is log: its arc has a 1x tick. Readout 14 high, never elided, shrinks to
10 px if wider than 56. Hit area 56 x 56. Drag vertical, wheel 1 % (Shift 0.1 %),
double click resets to the default, click on the readout opens a typed-value
field.

### 3.8 Target block (84 high)

| Part | Size | Detail |
|---|---|---|
| Caption | `TARGET`, `kTextOverline` 9, `faceLabel` | 14 high |
| Source segments | 4 segments, 24 high: `Neutral` 72, `Master Assistant` 120, `Reference` 96, `Preset` 84, gaps 4 (384 total) | on `faceArc` fill, `textOnAccent` text. Four choices stay segments (ADR-0304: a drop-down only above six, or when they do not fit: see section 5). |
| File line | 14 high, `kTextSmall`, `faceLabel` | `target file: none` for Neutral (the built-in shape, caption `Neutral: pink tilt -4.5 dB/oct, mean removed`); the file name for Reference and Preset |
| File button | 24 x 24, label `...` | opens the SDK file-slot picker for the slot `target` (Reference: a long-term spectrum file, ADR-0072; Preset: the preset library, `ai.presets_agent`). Hidden for Neutral and Master Assistant. |
| Hint | 14 high, `kTextCaption` 10, `faceLabel` | Reference: `average spectrum only, never the audio`. Master Assistant: `from the last Master Assistant report`. Preset: the preset's name and `factory` or `library`. |

### 3.9 Mode row (40 high)

| Part | Size | Detail |
|---|---|---|
| Stereo | caption `STEREO` 14 + 2 segments 72 x 24 | `Linked` (default) and `M/S`. Tooltip Linked: `one gain curve for both channels: no image shift`. Tooltip M/S: `middle and side get their own curve; side is limited to +/-1.5 dB`. |
| Quality | caption `QUALITY` 14 + 2 segments 72 x 24 | `Live` (default) and `High`. Tooltip Live: `256-tap filter, 1024-point analysis, latency 256 samples, no lookahead`. Tooltip High: `512-tap filter, 2048-point analysis, latency 1280 samples (256 + 1024 lookahead)`. Both: `applies at stop: the latency is set when the plug-in is prepared`. |
| Pending | while playing and `quality` was changed | the segment outline is dashed and the display line 2 reads `High applies at stop`. |

## 4. Controls table

Amendment 2026-11-22 (F4, plan section 14): the ids below are the processor's
own (`plugins/native/tonaltrim/src/processor.cpp`), which win over the ids this
spec proposed (`range_db`, `balance`, `low_hz`, `high_hz`, `stereo_mode`). Ranges
and tapers are the processor's too: Range 0.5..3 dB, Speed 0.5..4 (x), Tonal
0..100 %, Low and High in Hz, Target 0..3. The processor index is the contract
index + 1 (index 0 is bypass), as in every native plug-in.

What v1 builds of this spec (F4, ADR-0345): the faceplate over the generated
descriptor draws the bars of the applied trim (full height is the curve's own
+/-3 dB), the Range guide, the excess marks, the in and out meters, the
saturation lamp and its warning, and the target file button. The knobs, the
Stereo and Target choices stay in the generic sections under it, and the
frequency handles on the plot, the spectrum wells, Quality (Live only in v1,
no parameter), the Master Assistant, Reference and Preset sources and the
`Open Master Assistant` link are later items. A/B is the `match` toggle
(level match) plus the insert's bypass. The File button is shown only when
`plugin.file.get` answered with the slot; with an engine that does not have it
the button is hidden.

| Control | Param id | Range | Default | Unit | Taper | Size (px, 1x) | Colour token |
|---|---|---|---|---|---|---|---|
| Depth | `depth` | 0..1, shown 0..100 | 0.5 | % | Linear | knob 40, cell 56 x 84 | arc `faceArc` |
| Range | `range` | 0.5..3.0 | 3.0 | dB | Linear | knob 40 | arc `faceArc` |
| Speed | `speed` | 0.5..4.0 | 1.0 | x | Log (1x tick) | knob 40 | arc `faceArc` |
| Tonal / Peaks | `tonal` | 0..100 % (100 follows slow trends only, 0 only short peaks) | 50 | % | Linear | knob 40 | arc `faceArc` |
| Low limit | `low` | 30..16000 | 30 | Hz | Log | handle hit 24 x 96 | `faceText`, `Theme.accent` focused |
| High limit | `high` | 30..16000 | 16000 | Hz | Log | handle hit 24 x 96 | same |
| Stereo | `stereo` | 0 Linked, 1 M/S | 0 | choice | Stepped | segments 2 x 72 x 24 | on `faceArc` |
| Quality | `quality` | 0 Live, 1 High | 0 | choice | Stepped, reconfigures (applies within a second or so while playing, after a take) | segments 2 x 72 x 24 | on `faceArc` |
| A/B | bypass (index 0) | off / on | off | switch | Stepped | 56 x 24 | `faceBypass` |
| Level match | `match` | off, on | off | switch | Stepped | 56 x 24 | `faceBypass` |
| Target source | `target` | 0 Neutral, 1 Warm, 2 Open, 3 File (v1; the other sources are later) | Neutral | choice | Stepped | segments 4 x 24 | on `faceArc` |
| Target file | file slot `target` | file | none | - | - | button 24 x 24 | `faceLabel` |

Constraint, enforced by the DSP and only shown here: `low` stays at least one
third of an octave (ratio 1.26) below `high`. While dragging, the handle stops
against its neighbour; it never pushes it. The DSP clamps again on read.

Not a parameter: the hard ceiling of 3 dB (a constant in the DSP), and the
Neutral tilt (a built-in target shape, not a control). No knob moves either.

### 4.1 Meters (telemetry, up to 8: five used)

| Meter | Id | Range | Unit | Where shown |
|---|---|---|---|---|
| Input peak | `in` | -60..0 | dBFS | IN meter, section 3.6 |
| Output peak | `out` | -60..0 | dBFS | OUT meter |
| Saturated bands | `sat` | 0..100 | % of the bands pinned at the Range | the lamp lights from 25 %; the warning text comes from the last second of the applied curve (3 or more bands held in 80 % of it) |
| Trim RMS | `trim_rms` | 0..3 | dB | display line 2 (`trim 0.8 dB`) |
| A/B compensation | `ab_comp` | -4..4 | dB | header readout; 0 when the level match is off |

`ab_comp` is the level-match gain the processor applies (within 4 dB, section 6), scaled by how far the match is engaged; 0 when `match` is off.

### 4.2 Band centres (24 ERB bands, 30 Hz to 16 kHz)

Computed from the plan's formula, ERB(f) = 21.4 log10(4.37 f / 1000 + 1), 24
equal ERB cells between 30 Hz and 16 kHz, centre of each cell. These are the
labels; the DSP edges and triangular weights are `dsp-engineer`'s (section 12).

| # | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 | 11 | 12 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Hz | 53 | 106 | 169 | 244 | 334 | 439 | 565 | 715 | 892 | 1.1k | 1.4k | 1.7k |

| # | 13 | 14 | 15 | 16 | 17 | 18 | 19 | 20 | 21 | 22 | 23 | 24 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Hz | 2.0k | 2.4k | 2.9k | 3.5k | 4.2k | 5.1k | 6.1k | 7.2k | 8.6k | 10k | 12k | 15k |

The lowest band is 30 to about 80 Hz wide in the analysis (23 Hz resolution at
the High window): low bands are coarse, which the DSP handles with slower time
constants (plan section 5). The label is the band centre, not a claim of the
band's resolution.

### 4.3 Curves and spectrum

| Curve | Source | Points | Unit and scale | Drawn as |
|---|---|---|---|---|
| applied | telemetry slot 0 (`PluginCurveInfo`) | 24 by plan; up to 128 (kMaxCurvePoints) if `dsp-engineer` sends the interpolated curve | dB, +/-3 (the bar well) | 1.5 px line through the bar tips (section 3.4) |
| excess | telemetry slot 1 | 24 by plan | dB, +/-6 (excess lane) | 2 px `faceExcess` |
| measured | pre spectrum ring (ADR-0272) | 128 by resampling | dBFS, shape only, mean removed in the UI | fill and outline (section 3.3) |
| target | file slot `target`, JSON `{bands_hz[], db[]}` | the file's points, resampled to 128 | dB, mean removed | dashed line (section 3.3) |

The SDK has two curve slots (`kMaxPluginCurves` = 2) and eight meter slots. The
measured spectrum does not use a curve slot: it comes from the spectrum rings
that the engine already runs for the response graphs, which is why the plan
needs no protocol change. Interpolating the applied curve to 128 points is the
DSP's choice, not the UI's: the UI draws what it receives and never invents a
curve from the 24 bands.

## 5. Widths

Panel width 360..720 (ADR-0304), default 456. Content = panel - 24.

| Panel | Content | Result |
|---|---|---|
| 640 and up | 616+ | Wells grow. Bar slot (616 - 20) / 24 = 24.8 px, bar 10 px wide; all 24 labels. Knob row centred. Target and mode rows as at 456. |
| 456 (default) | 432 | Section 2 as drawn. Bar slot 17 px, bar 9 px, all labels. |
| 360 (min) | 336 | Bar slot (336 - 20) / 24 = 13.2 px, bar 7 px; labels every second band (12). The four knobs fit (248 of 336). Target segments: the four choices no longer fit in one row at this width, so they become a drop-down (ADR-0304 choice style) with the same four items. The header keeps the match readout and A/B. Nothing else scrolls sideways; only the panel scrolls vertically. |

Height at 456 is 620; the panel scrolls vertically, the header and the display
stay fixed (as the tonematch and generic panels).

## 6. A/B and loudness matching (required)

- A/B is **always** loudness-matched. There is no un-matched A/B and no
  parameter to turn matching off. (Owner requirement, 2026-11-21.)
- The A/B button is the bypass switch of the plug-in (index 0). A host track
  bypass is a separate thing and is not changed by this rule.
- While B is held, the DSP keeps a running K-weighted loudness difference over
  3 s (plan section 5, `loudness.h`) and applies it to the **louder** path only,
  as an attenuation. `ab_comp` reports it (0 to -6 dB). The header reads
  `match -0.4 dB`; the tooltip says which path was attenuated.
- The bypass path is delayed by the declared latency, so the two paths line up
  in time as well as in level.
- The UI does not compute a loudness. It only shows the value the DSP sends.
- Target for the spec's QA: the matched difference under 0.5 LU (plan section 8).

## 7. Warning: correction above 3 dB needed

Purpose: when the chain above (or the Master Assistant) is the real fix, say so,
and do nothing else. Nothing is sent or changed automatically.

- Rule: a band is flagged when its applied gain is at or beyond 2.9 dB in
  magnitude (3.0 dB ceiling minus 0.1) for **more than 4 s of the last 10 s**.
- Time is measured with the editor's clock over the 30 Hz telemetry pull, not by
  counting frames. The clock is injected, so tests do not wait on wall time
  (`testing-and-flakes.md`).
- Shown: one line in the display, line 2, in `faceCaution` text, wrapping to two
  lines at most (the display is 56 high, so nothing moves). If several bands
  qualify, the one with the most time at the limit is named.
- EN product text: `Correction above 3 dB needed at 2.4 kHz: see the chain above / Master Assistant`
- PT gloss (the owner's wording for this spec, not a product string):
  `Ajuste maior que 3 dB necessário em 2,4 kHz: veja a cadeia acima / Master Assistant`
- Its own button `Open Master Assistant` (text button, 24 high, `faceArc` outline)
  appears in the line only when the warning is shown. It opens the existing
  panel; it does not run anything.
- The warning is not a meter and not telemetry. It clears on its own when the
  condition stops.

Decision recorded here (differs from plan section 6, which uses the user's
range R): the warning uses 3 dB, the hard ceiling, because the owner's wording is
about 3 dB and a band held at a range the user chose is not a chain problem. A
lower range therefore never raises this warning. The lamps (section 3.4) keep
using the user's range. Architect to confirm (section 12).

## 8. States

| State | Lamp | Line 1 | Line 2 |
|---|---|---|---|
| Tracking (target valid, playing) | `faceOk` filled | `tracking: <target name>` | quality, latency, sat, trim |
| Idle (stopped or silence gate open) | `faceOff` ring | `idle: gains return to 0 dB in silence` | quality, latency |
| No target (sel. source has no data) | ring `faceCaution` | `no target: flat, gains 0 dB` | `pick a source above` (Master Assistant with no report: `run Master Assistant first`; Reference or Preset with no file: `open a file with the button`) |
| Correction above 3 dB needed | `faceCaution` filled | `tracking: <target name>` | the warning of section 7 (two lines max) |
| Quality pending (playing, changed) | `faceOk` | as tracking | `High applies at stop` |
| Eco mode (quality Live) | as tracking | as tracking | the `eco` chip (section 3.2) and `LIVE 256 smp` |
| Plug-in faulted | all at 0.45 opacity, controls `enabled` false | (generic panel text) | |

Notes:
- With no target the bars are flat and the DSP holds gains at 0 dB; this is
  proposed (section 12), so the bars never show a stale move.
- "Eco mode" is the plan's Live quality ("Eco mode = Live quality"). There is no
  automatic fallback from High to Live in this plan. If one is added later it
  gets its own lamp state; it is not specified here.
- The silence gate decays gains to 0 when the band energy is below the floor.
  The display says so in the idle line; the bars move to 0 without a warning.

## 9. Colour tokens and the three themes

Three columns: **dark** (modern, the default), **classic** (muted, warm) and
**light**. The theme switch picks a column; `ui/qt` has no theme switch yet
(as the tonematch spec notes), so classic and light are specified and wait for
it. Shared names reuse the tonematch `face*` family with the same values; the
five new tokens (`faceBoost`, `faceCut`, `faceExcess`, `faceCeiling`,
`faceTarget`) are this spec's.

| Token | Use | Dark | Classic | Light |
|---|---|---|---|---|
| `faceBody` | faceplate surface | `#1a1d22` (`kPanel`) | `#26231f` | `#e9ebee` |
| `faceWell` | display, bar well, spectrum and lane wells | `#0d0f12` (`kSunken`) | `#14110d` | `#f7f8fa` |
| `faceCap` | knob cap, segments at rest, handle grip | `#252930` (`kRaised`) | `#3b362e` | `#d3d7dd` |
| `faceLabel` | labels, legend, measured line and fill | `#a3abb5` (`kTextSecondary`) | `#cdbf9f` | `#3a424b` |
| `faceText` | values, name, applied curve, handles | `#e8ebef` (`kText`) | `#efe3c4` | `#14181d` |
| `faceTarget` | target dashed line | `#e8ebef` (= `faceText`) | `#efe3c4` | `#14181d` |
| `faceDisplayText` | display readout, eco chip | `#3fc1b0` (`kAccent`) | `#e0aa48` | `#0b6b5f` |
| `faceArc` | value arc, selected segment | `#3fc1b0` | `#d2a85a` | `#0b6b5f` |
| `facePointer` | knob pointer | `#e8ebef` | `#efe3c4` | `#14181d` |
| `faceBoost` | bars above zero | `#4fd1c5` | `#7fb8a0` | `#0f7f72` |
| `faceCut` | bars below zero | `#f08c5e` | `#d98a5a` | `#b8552c` |
| `faceExcess` | excess lane | `#c792ea` | `#b98fc4` | `#7a3fa8` |
| `faceCeiling` | user-range lamps and guide | `#e8b04b` | `#e0aa48` | `#8a5a00` |
| `faceCaution` | warning text, no-target ring, sat > 0 | `#e8b04b` (`kCaution`) | `#e0aa48` | `#8a5a00` |
| `faceOk` | tracking lamp | `#4cd98f` (`kToneWithin`) | `#8fc2a3` | `#1e7d4a` |
| `faceAlarm` | plug-in fault banner only | `#ff5a5f` (`kAlarm`) | `#e58a85` | `#b3261e` |
| `faceOff` | idle lamp | `#7c8590` (`kTextTertiary`) | `#9b9078` | `#59626c` |
| `faceBypass` | A/B on (B, raw) | `Theme.bypass` `#9d7cf0` | `Theme.bypass` `#9d7cf0` | `Theme.bypass` `#9d7cf0` |

Reused with no new value: `Theme.accent`, `Theme.hover`, `borderSubtle`,
`borderStrong`, `graphGridMajor`, `graphAxisText`, `Theme.raised`, `Theme.meterGreen`,
`meterAmber`, `meterRed`, `meterHold`, `textOnAccent`. Type: `kTextTitle` 15,
`kTextBody` 13, `kTextSmall` 11, `kTextCaption` 10, `kTextOverline` 9 (the theme
scale, `theme.h`).

The spectrum fill is a derived colour: `faceLabel` at alpha 0.18 (`0x2e`), not a
token of its own. The lamp "off" colour is `faceCap`.

Contrast ratios, computed from the sRGB values above with the WCAG 2.x relative
luminance (not measured on a screen):

| Pair | Dark | Classic | Light | Need |
|---|---|---|---|---|
| `faceLabel` on `faceBody` | 7.3 | 8.6 | 8.5 | 4.5 (text) |
| `faceText` on `faceBody` | 14.1 | 12.3 | 14.9 | 4.5 (text) |
| `faceText` on `faceWell` | 16.0 | 14.7 | 16.8 | 4.5 (text) |
| `faceDisplayText` on `faceWell` | 8.7 | 9.0 | 6.0 | 4.5 (text) |
| `faceCaution` on `faceWell` (warning text) | 9.8 | 9.0 | 5.6 | 4.5 (text) |
| `faceOff` on `faceWell` (text) | 5.1 | 6.0 | 5.8 | 4.5 (text) |
| `faceLabel` on `faceCap` (segment text at rest) | 6.3 | 6.6 | 7.1 | 4.5 (text) |
| `textOnAccent` on `faceArc` (selected segment) | 8.3 | 7.1 | 6.0 | 4.5 (text) |
| `faceBoost` on `faceWell` | 10.3 | 8.3 | 4.6 | 3 (graphic) |
| `faceCut` on `faceWell` | 7.9 | 6.9 | 4.5 | 3 (graphic) |
| `faceExcess` on `faceWell` | 8.0 | 7.0 | 6.4 | 3 (graphic) |
| `faceLabel` line (measured) on `faceWell` | 8.3 | 10.4 | 9.6 | 3 (graphic) |
| `faceCeiling` lamp on `faceCap` | 7.5 | 5.7 | 4.1 | 3 (graphic) |
| `faceArc` on `faceBody` | 7.6 | 7.1 | 5.4 | 3 (graphic) |

The selected-segment text figure for dark is 8.3 from this calculation; the
tonematch spec quotes about 8.6 for the same colours. The two were not
reconciled here: both pass 4.5, and the difference is the formula's rounding,
to be checked by the reviewer on the real token values. Bars are not
distinguished by colour alone: sign and the centre line carry it.

Dashed lines and text on the well are read at 1x; the classic and light columns
are not on screen (unverified, section 12).

## 10. Interaction

| Element | Rule |
|---|---|
| Hover on a bar | tooltip with Hz, applied and excess (section 3.4); no fill change |
| Handles | drag on the ERB axis; Left/Right 1/12 octave, Shift+Left/Right 1/3 octave, Home/End the limits; wheel steps like Left/Right; double click resets to 30 Hz / 16 kHz; a click on the Hz pill opens a typed field (`1.2k`, `1200 Hz`) |
| Knobs | section 3.7 |
| Tab order | A/B, Depth, Range, Speed, Tonal, Low limit, High limit, Stereo, Quality, Target source, Target file. Bars and the spectrum are read-only and not in the order. |
| Target segments | Left/Right move the selection; Enter applies |
| Automation | the automation dot (section 3.1); a read-only parameter under a `Read` lane is not dimmed |
| Reduced motion | no lamp blink; the meter follows the 30 Hz pull only (ADR-0272) |
| Quality while playing | the change is accepted and shown pending (section 3.9); it is never applied mid-play |

## 11. What the engineers build

`ui-engineer` (slice F):

- Tokens `face*` in `ui/qt/src/theme.h` and properties in `theme_object.h`
  (section 9 table, three columns), plus one constant per row height of
  section 2 (header 28, display 56, analysis 148, bars 120, knobs 84, target 84,
  mode 40), knob 40, cell 56 x 84, meter 10 x 40.
- `ToneTrimFace.qml` (header, display, analysis, bars, rows), reusing `Knob.qml`,
  the choice segments and the drop-down rule of ADR-0304, and the telemetry meter
  path (`InsertTelemetry.qml`); the file slot picker is the SDK's existing one.
- A small tested helper for the ERB axis (30 Hz..16 kHz, 24 centres, the
  log/ERB mapping of section 4.2) shared by the bars, the spectrum and the
  handles. The centres are read from one constant, not copied in two places.
- View-model unit tests: each row of the state table (section 8); the warning
  rule (section 7) with an injected clock and a fake 24-band history; the
  matched readout text from a fake `ab_comp`; the 24 bars from fake
  telemetry; the 128-point curves drawn from fake data. No pixel tests.

`plugin-engineer` (slice B) and `dsp-engineer` (slices A and C):

- Descriptor: the ids, ranges, defaults, tapers and the reconfigures flag of
  section 4; the meters of section 4.1; the file slot `target` of section 3.8.
- Publish the curves of section 4.3 and confirm the point count (24 or 128).
- Declare the latency: 256 samples Live, 1280 High, at the session rate.
- The A/B rule of section 6 in the processor (bypass = B, compensation on the
  louder path, delayed bypass path).
- Confirm the -4.5 dB/oct target span with the owner's intent (section 12, question 1).

`tester` (slice D): the view-model tests above, and the QA of plan section 8 on
the editor (match readout, warning, states, A/B always matched).

## 12. Open questions (default taken)

| # | Question | Default |
|---|---|---|
| 1 | The Neutral tilt of -4.5 dB/oct over 30 Hz..16 kHz is about 40 dB end to end. Does the owner mean that span, or a tilt over a shorter range? | Keep the plan's value. The spectrum is +/-20 dB with chevrons at the ends (section 3.3). `dsp-engineer` and the owner decide; a retune changes the built-in shape only. |
| 2 | Is `speed` log with the 1x tick at the arc's centre? (At log taper the centre of the knob is about 1.4x.) | Log taper, 1x tick drawn, default at 1.0. |
| 3 | No target: flat gains, or hold the last? | Flat gains (section 8). |
| 4 | Is the warning at 3 dB or at the user's range? | 3 dB (section 7), differs from plan section 6; architect to confirm. |
| 5 | Is the target a file slot or a parameter? | A file slot `target` with four sources (plan section 6), not a parameter. |
| 6 | Does Quality change apply at stop only? | Yes; shown pending while playing (section 3.9). |
| 7 | Are the ids of section 4 final? | Proposed; `plugin-engineer` confirms before `ui-engineer` binds. |
| 8 | Plugin-only bypass vs host bypass | A/B is the plug-in bypass; a host bypass is not changed (section 6). |
| 9 | Language of the warning: English or the owner's Portuguese wording? | English is the product string (the UI has no translation files yet); the Portuguese is recorded in section 7 as the owner's wording. |

## 13. Unverified

- Font metrics and clipping for the status lines, the knob labels, the Master
  Assistant segment, the Hz pills and the warning text (the system font may be
  wider).
- DPI scaling at 125 and 150 %: the 24 bars at 17 px and the 7 px bars at 360 are
  drawn from the width budget, not rendered.
- Classic and light columns are not on screen; their contrast is calculated only.
- The contrast figures are formula values from the sRGB tokens, not a colour
  measurement; the selected-segment figure differs from the tonematch note
  (section 9).
- Render cost: 24 bars, a 128-point polyline, a spectrum fill and dashed lines
  at 30 Hz are rectangles and polylines, no texture; not measured.
- ERB centres are from the formula of section 4.2, not from the DSP's weights.
- The latency figures are at 48 kHz (256 and 1280 samples); other rates are
  recalculated by the UI from the session rate, not measured.
- That the spectrum ring can supply a 128-point measured curve for the editor
  while playing (the ring is in the response graphs path; not read to the end).
