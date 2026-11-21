# Sonora Tone Match - faceplate spec (guitar)

Contract: ADR-0323 (`brain/decisions/ADR-0323-tonematch-neural-model-asset.md`),
parameters in `plugins/native/tonematch/include/sonora/tonematch/plugin_state.h`
and `plugins/native/tonematch/src/plugin_state.cpp`; processor and status in
`plugins/native/tonematch/include/sonora/native/tonematch.h`. Rules:
`.claude/rules/design-faceplates.md`, skill `faceplate-design`. Sibling spec
(drums): `docs/design/faceplate-tonematch-drum.md`, which reuses the shared
`face*` tokens defined in section 7 here. The fit window is a different
surface: `docs/design/tone-match.md`.

Text only: no image is committed (owner, 2026-11-13). Everything is an original
drawing from the general idea of a modern studio amplifier head: a flat dark
face, one row of large knobs in signal order, a small status display with a
phosphor-style readout, engraved upper-case labels. No photo, icon or font file
is added, so there is no licence to note; the type is the theme's
(`Theme.fontFamily`). No brand, logo, model number or artist name appears in any
string below. The unit is "Sonora Tone Match".

Technique, as the existing editors do it (multiband, `docs/design/multiband-faceplate.md`):
the faceplate is a QML view hosted by the insert panel (ADR-0304) and bound to
the descriptor's parameters; controls are `Knob.qml` and the choice controls
the panel already has; plugin meters arrive by the telemetry path
(`InsertTelemetry.qml`, ADR-0272/ADR-0057), not by a new channel. Sizes are px
at 1x (1 dp = 1 px).

## 1. Signal flow and layout order

The plugin is mono at heart, result to every output (`tonematch.h`):

    input -> gate -> input gain -> neural model -> cab IR (opt.) -> 4-band trim EQ -> output, mix

The faceplate reads left to right in that order, as a head does. Panel content
width 616 (panel 640, 12 px side padding, ADR-0304); the panel's min 360 and
max 720 are handled in section 6.

```
+--------------------------------------------------------------------------+
| TONE MATCH                                          [NC model]  [ bypass ] |  header 28
+--------------------------------------------------------------------------+
| (o) no model installed                         eco: -     load  ---|---   |  status display 56
|     MODEL  none       CLASS  --                                          |
+--------------------------------------------------------------------------+
| IN  GATE   INPUT   +-- MODEL ----------------+  OUTPUT   MIX      OUT     |
| ||  (  )   (  )    | [Auto][Model][Eco]       |  (  )    (  )      ||     |  row 1 (knobs) 104
| ||  -96dB  +0.0dB  | CAB IR  [ off | on ]     |  +0.0dB  100 %     ||     |
+--------------------------------------------------------------------------+
| TRIM EQ  LOW    LOW MID   HIGH MID   HIGH     +-- EQ response ---------+ |
|          (  )    (  )      (  )      (  )     |   ___/\___    __/--    | |  row 2 (EQ) 104
|          120 Hz  450 Hz    2.5 kHz   6.0 kHz  +-------------------------+ |
+--------------------------------------------------------------------------+
```

Total height: 28 + 8 + 56 + 8 + 104 + 8 + 104 + 12 padding = 328 at 616 wide.

## 2. Parts

### 2.1 Header (28)

| Part | Size | Detail |
|---|---|---|
| Name | text, `kTextTitle` 15, bold, letter-spacing 0.5 | `TONE MATCH`, `faceText` |
| NC tag | 56 x 16, radius 2, 1 px `faceCaution` outline | label `NC model`, `kTextCaption` 10, `faceCaution`. Shown only when the card's `tonematch` block carries the NC propagation of ADR-0323 (the model in use is non-commercial). Tooltip: `This model's licence is non-commercial. Check it before you use the result commercially.` Absent otherwise; never names an artist or product. Same tag as `docs/design/tone-match.md` section 2.6. |
| Bypass | 24 x 24 button, label `B` | the bypass every native carries (processor index 0, `kBypass`); off `faceCap`; on `bypass` token fill (`Theme.bypass`) with `textOnAccent` |
| Automation dot | 4 x 4, `Theme.accent` | left of a control's label when that parameter has automation, as the generic cell does |

### 2.2 Status display (56 high, full width)

A recessed window (`faceWell`, radius 4, 1 px inner `borderSubtle`) with two
lines in `kTextBody` 13, tabular numerals, `faceDisplayText`:

| Item | Source | Text and rule |
|---|---|---|
| Lamp | `Status.playing` | 10 px dot. `None`: ring only, `faceOff`. `Model`: filled `faceOk`. `Eco`: filled `faceCaution`. |
| Line 1 (status text) | `Status.text`, never empty | Verbatim, one line, elided in the middle with a tooltip. With no model it is exactly `no model installed` (`kNoModelText`). The UI never rewrites or translates it. |
| Line 2 left | `Status.playing` | `MODEL  none` / `MODEL  full` / `MODEL  eco`, labels `kTextOverline` 9 in `faceLabel`, values `kTextSmall` 11 in `faceDisplayText` |
| Eco chip | `Status.has_eco` | 44 x 16 chip `eco ok` (outline `faceDisplayText`) when the asset carries an eco variant; `no eco` in `faceOff` otherwise. Shown only when a model exists. |
| Load bar | `Status.p999_us`, `max_us` against the budget `Budget{250, 500}` us (ADR-0011 class E) | 120 x 8 bar in a `faceWell` well; fill = `p999_us / 250` clamped 0..1.2, `faceOk` up to 0.8, `faceCaution` 0.8..1.0, `faceAlarm` above 1.0; a 1 px tick at 1.0. Caption `load` `kTextOverline`. Hidden (not zero) with no model: a bar at zero would read as an idle model. |
| Notice row | `notice()` | When non-empty it replaces line 2 with the refusal text in `faceCaution` and a 14 px `!` glyph. It stays until a model loads or is cleared (the header comment in `tonematch.h`): no timeout, no fade. |

States of the display:

| State | Lamp | Line 1 | Line 2 |
|---|---|---|---|
| No model installed (fresh insert) | ring `faceOff` | `no model installed` | `MODEL  none`, no chip, no load bar; hint text `Fit one in the Tone Match window` in `faceLabel` |
| Model plays | `faceOk` | status text (empty of problems) | `MODEL  full`, eco chip, load bar |
| Eco plays (auto fallback or forced) | `faceCaution` | e.g. `eco variant: the model is over class E here` | `MODEL  eco`, load bar |
| Load refused, input passes | ring `faceAlarm` | `no model installed` or the refusal | notice row |
| Loading (`LoadResult::Busy`) | `faceCaution` blinking 1 Hz, steady if reduced motion | `loading model...` (UI string, not a `Status.text`) | previous line kept |
| Plug-in faulted | all 0.45 opacity, control `enabled` false | (as the generic panel) | |

When no model is installed every knob after the model still works (the plugin
passes audio through the post-model controls, `plugin_state.h`), so the knobs
are never dimmed for that reason. The Model block is dimmed only in the sense
that its variant segments are disabled (section 2.4).

### 2.3 Knob cell

Every knob uses the same cell, as the multiband column does.

| Part | Size | Detail |
|---|---|---|
| Cell | 56 x 84 | 4 gap between cells |
| Label | 14 high, upper case, `kTextSmall` 11, `faceLabel`, 1 line | tooltip carries the descriptor name |
| Knob | 40 x 40 (`Knob.qml`) | cap `faceCap`, track arc `borderStrong` 3 px, value arc `faceArc` 3 px, pointer `facePointer` 2 x 12; unipolar arcs start at min, bipolar (EQ, trim) start at 12 o'clock; sweep 270 degrees |
| Readout | 14 high, `kTextSmall`, `faceText`, tabular, never elided | shrinks to 10 px if wider than 56 (ADR-0304 rule) |
| Hit area | 56 x 56 over label+knob (>= 24) | drag vertical, wheel steps 1 % of range (Shift 0.1 %), double click resets to default, click on readout opens a typed-value field |
| Focus | 2 px `Theme.accent` ring, offset 1 | |

### 2.4 Model block (row 1, centre)

Box 280 wide x 84, `faceCap` at alpha 0.5, radius 4, caption `MODEL` `kTextOverline`.

- Variant: three-step choice `Auto | Model | Eco` as segments (a choice of at
  most six steps is segments, ADR-0304 `choose_choice_style`), 3 x 72 x 24.
  Segment on: `faceArc` fill, `Theme.textOnAccent` text. Tooltip: `Auto tries the
  full model, then the eco variant when the budget refuses it`.
- With no model installed the three segments stay visible and set the
  parameter (it is saved), but the lamp, not the segments, reports the state.
- With `Status.has_eco` false, `Eco` carries a 4 px `faceCaution` dot and the
  tooltip `This model has no eco variant`; it stays selectable (the plugin
  handles it).
- Cab IR: two-step switch `off | on`, 2 x 48 x 24, label `CAB IR`. Tooltip:
  `Off by default: a miked reference already has a cabinet in it`. When `on`
  and no cab IR is loaded (`load_cab_ir` was not called) the label shows a
  `faceCaution` dot and the tooltip `No cabinet response loaded`.

## 3. Controls table

Parameter ids are the contract's (`plugin_state.cpp` `kSpecs`); the processor's
parameter index is the contract index + 1 (index 0 is bypass). Ranges, defaults
and the stepped flag are read from the contract, not chosen here. Tapers: the
descriptor says Linear for every continuous parameter; none is changed.

| Control | Param id | Range | Default | Unit | Taper | Size (px) | Colour token |
|---|---|---|---|---|---|---|---|
| Gate | `gate_threshold_db` | -96..0 (-96 = off) | -96 | dB | Linear | knob 40, cell 56 x 84 | arc `faceArc` |
| Input | `input_db` | -24..+24 | 0 | dB | Linear | knob 40 | arc `faceArc`, bipolar |
| Model variant | `model_variant` | 0 Auto, 1 Model, 2 Eco | 0 | choice | Stepped | segments 3 x 72 x 24 | on `faceArc` |
| Cab IR | `cab_ir` | 0 off, 1 on | 0 | switch | Stepped | segments 2 x 48 x 24 | on `faceArc` |
| Low | `eq_low_db` | -12..+12 | 0 | dB | Linear | knob 40 | arc `faceArc`, bipolar |
| Low mid | `eq_low_mid_db` | -12..+12 | 0 | dB | Linear | knob 40 | same |
| High mid | `eq_high_mid_db` | -12..+12 | 0 | dB | Linear | knob 40 | same |
| High | `eq_high_db` | -12..+12 | 0 | dB | Linear | knob 40 | same |
| Output | `output_db` | -24..+12 | 0 | dB | Linear | knob 40 | arc `faceArc`, bipolar from 0 dB |
| Mix | `mix` | 0..1 | 1 | shown as % | Linear | knob 40 | arc `faceArc` |
| Bypass | (index 0) | off/on | off | switch | Stepped | 24 x 24 | `Theme.bypass` |
| Input meter | telemetry `in_peak_db` (to add, section 5) | -60..+6 | - | dBFS | Linear | 10 x 72 | `Theme.meterGreen`/`Amber`/`Red` |
| Output meter | telemetry `out_peak_db` (to add) | -60..+6 | - | dBFS | Linear | 10 x 72 | same |

Readout formats: dB `%.1f dB` (descriptor), gate `off` at -96, Mix as `100 %`
(the value stays 0..1; the descriptor's `%.2f` is what the generic cell shows),
Hz of the EQ corners as in `docs/design/multiband-faceplate.md` section 1
(`120 Hz`, `450 Hz`, `2.5 kHz`, `6.0 kHz`).

### 3.1 Trim EQ row

Four knobs under one label `TRIM EQ`, left to right `LOW`, `LOW MID`,
`HIGH MID`, `HIGH`. The corners are fixed in the DSP (`tonematch.h`: low shelf
120 Hz, bells 450 Hz and 2500 Hz at Q 0.9, high shelf 6000 Hz) and are not
parameters, so the faceplate shows them as a small `kTextCaption` 10 caption
under each knob (`120 Hz` ...), `faceLabel`, not as controls. Tooltip: `These
only trim the fitted tone; the corners are fixed`.

EQ response mini-graph (368 x 84 beside the four knobs, 236 wide for the knobs
plus 12 gap): a read-only plot, 20 Hz..20 kHz log, +/-12 dB, `faceWell`
background, 1 px grid at 100, 1k, 10k and 0 dB (`graphGridMajor`), curve 2 px
`graphCurveSum`. The curve is drawn by the UI from the four gains and the fixed
corners (analytic, as the response graphs of ADR-0272); no DSP data is needed.
Flat (all 0 dB) draws the zero line only, no fill.

### 3.2 Meters

Input meter (row 1 left edge) and output meter (right edge): vertical bars
10 x 72 in a `faceWell` well, with a peak-hold tick (`Theme.meterHold`), a
caption `IN` / `OUT` (`kTextOverline`) and a readout under it (`-12.3`,
`kTextCaption`, `faceText`; `-` below -60). Colour by level: `meterGreen` to
-12 dBFS, `meterAmber` to -3, `meterRed` above. The `OVER` latch is the existing
`meterOverOn` dot, 6 x 6, above the bar, cleared by click. With no telemetry the
meter follows the rule of `InsertTelemetry.qml`: one line `waiting for the
plug-in` and the bar is not drawn (a meter at zero reads as silence).
Input is measured at the insert input (before the gate), output after Mix.

## 4. Interaction and states

| State | Appearance |
|---|---|
| Hover on a knob | cap `Theme.hover`; tooltip with the full name and value |
| Drag | readout becomes `faceDisplayText` on a `faceWell` pill; no animation |
| Keyboard | Tab order is the layout order of section 1; Up/Down 1 %, PageUp/PageDown 10 %, Home/End range ends, Enter edits the value, Esc closes the field |
| Automated | automation dot, section 2.1; read-only parameters while a lane is in `Read` are not dimmed (the generic panel does not either) |
| Plug-in faulted | whole view opacity 0.45, `enabled` false |
| Disabled model block | none; segments stay enabled |

Reduced motion: no blink, no meter smoothing beyond the 30 Hz telemetry pull
(ADR-0272).

## 5. What the engineers build

`ui-engineer`:

- Tokens `face*` in `ui/qt/src/theme.h` + properties in `theme_object.h` (the
  table in section 7), the three theme columns, and `tmRowHeight` 104,
  `tmKnob` 40, `tmCellW` 56, `tmCellH` 84, `tmDisplayH` 56, `tmMeterW` 10,
  `tmMeterH` 72.
- `ToneMatchFace.qml` (header, display, rows), reusing `Knob.qml`, the choice
  segments and the telemetry meter path; the display is bound to a status
  property of the insert model (`Status.text`, `playing`, `has_eco`, `p999_us`,
  `max_us`, `notice`). View-model unit tests for each row of the display state
  table, not pixels.
- The EQ mini-graph from the four gain values and the constants of
  `tonematch.h` (a small tested helper, mirrored from the DSP constants; if
  the DSP corners change the helper must, so read them from a shared
  constant, not a copy).

`plugin-engineer` / `dsp-engineer`:

- Publish the plugin status and the two peak meters through telemetry
  (`in_peak_db`, `out_peak_db`; hints for the meters so
  `InsertModel::panelMeters` lists them). Today the descriptor declares none;
  this is the only change the faceplate needs outside the UI. Status
  (`Tonematch::status()`, `notice()`) is read on the control thread; the
  publish path must not read it from the audio thread.
- Confirm the corner constants and Q are exposed for the graph, and that the
  `-96 dB` gate reads as off in the readout.

## 6. Widths

Panel width 360..720 (ADR-0304), default 456. Content = panel - 24.

| Panel | Content | Result |
|---|---|---|
| 640 and up | 616+ | layout of section 1; extra width goes to the EQ graph (row 2) and to the gaps in row 1 (centred) |
| 456 (default) | 432 | row 1 wraps: meters sit beside the display (IN left, OUT right, 72 high), then GATE, INPUT, OUTPUT, MIX in one row of 4 cells (236), then the Model block full width (432 x 84); row 2: the four EQ knobs (236) and the graph below them (432 x 84) |
| 360 (min) | 336 | a horizontal `Flickable` on rows 1 and 2 (the display and header stay fixed), 6 px scroll bar |

Height at 456: about 540 (the panel scrolls vertically, as the generic panel does).

## 7. Colour tokens and the three themes

Three variants: **dark** (the theme's current values), **classic** (muted,
warm, amber display) and **light**. The theme switch picks a column; there is
no switch in `ui/qt` yet (`docs/design/tone-match.md` section 9, question 5),
so classic and light are specified and wait for it. Dark values reuse existing
`theme.h` constants wherever one exists.

| Token | Use | Dark | Classic | Light |
|---|---|---|---|---|
| `faceBody` | faceplate surface | `#1a1d22` (`kPanel`) | `#26231f` | `#e9ebee` |
| `faceWell` | display, meter and graph wells | `#0d0f12` (`kSunken`) | `#14110d` | `#f7f8fa` |
| `faceCap` | knob cap, segments at rest | `#252930` (`kRaised`) | `#3b362e` | `#d3d7dd` |
| `faceLabel` | engraved labels | `#a3abb5` (`kTextSecondary`) | `#cdbf9f` | `#3a424b` |
| `faceText` | values, name | `#e8ebef` (`kText`) | `#efe3c4` | `#14181d` |
| `faceDisplayText` | display readout | `#3fc1b0` (`kAccent`) | `#e0aa48` | `#0b6b5f` |
| `faceArc` | value arc, selected segment | `#3fc1b0` | `#d2a85a` | `#0b6b5f` |
| `facePointer` | knob pointer | `#e8ebef` | `#efe3c4` | `#14181d` |
| `faceCaution` | eco lamp, NC tag, notice | `#e8b04b` (`kCaution`) | `#e0aa48` | `#8a5a00` |
| `faceOk` | model lamp, load bar | `#4cd98f` (`kToneWithin`) | `#8fc2a3` | `#1e7d4a` |
| `faceAlarm` | refused lamp, over budget | `#ff5a5f` (`kAlarm`) | `#e58a85` | `#b3261e` |
| `faceOff` | idle lamp, `no eco` | `#7c8590` (`kTextTertiary`) | `#9b9078` | `#59626c` |

Reused with no new value: `Theme.accent` (focus ring), `Theme.hover`,
`borderSubtle`, `borderStrong`, `Theme.bypass` (`kBypass`), `meterGreen`,
`meterAmber`, `meterRed`, `meterHold`, `meterOverOn`, `graphGridMajor`,
`graphCurveSum`, `textOnAccent`. Type: `kTextTitle` 15, `kTextBody` 13,
`kTextSmall` 11, `kTextCaption` 10, `kTextOverline` 9 (the theme's scale,
`theme.h`); upper-case labels get letter-spacing 0.5.

Contrast ratios, computed from the sRGB values above (WCAG 2.x relative
luminance; not measured on a screen):

| Pair | Dark | Classic | Light | Need |
|---|---|---|---|---|
| `faceLabel` on `faceBody` | 7.3 | 8.6 | 8.5 | 4.5 |
| `faceText` on `faceBody` | 14.1 | 12.3 | 14.9 | 4.5 |
| `faceText` on `faceWell` | 16.0 | 14.7 | 16.8 | 4.5 |
| `faceDisplayText` on `faceWell` | 8.7 | 9.0 | 6.0 | 4.5 |
| `faceCaution` on `faceWell` | 9.8 | 9.0 | 5.6 | 4.5 (text) |
| `faceCaution` on `faceBody` (NC tag) | 8.6 | 7.5 | 5.0 | 4.5 |
| `faceOff` on `faceBody` | 4.5 | 5.0 | 5.2 | 4.5 |
| `faceOff` on `faceWell` | 5.1 | 6.0 | 5.8 | 4.5 |
| `faceOk` on `faceWell` | 10.6 | 9.3 | 4.8 | 3 (graphic) |
| `faceAlarm` on `faceWell` | 6.3 | 7.4 | 6.2 | 3 (graphic) |
| `facePointer` on `faceCap` | 12.2 | 9.4 | 12.3 | 3 (graphic) |
| `faceArc` on `faceBody` | 7.6 | 7.1 | 5.4 | 3 (graphic) |
| `faceLabel` on `faceCap` (segment text at rest) | 6.3 | 6.6 | 7.1 | 4.5 |

`faceOff` is exactly 4.5:1 in dark and only as text on `faceBody`/`faceWell`
(never on `faceCap`, as for `kTextTertiary`). Selected-segment text is
`textOnAccent` on `faceArc`; its ratio was computed for the dark column only
(`#121417` on `#3fc1b0` is about 8.6, the figure `theme.h` states); classic and
light are unverified.

## 8. Open questions (default taken)

| # | Question | Default |
|---|---|---|
| 1 | Meters: in the plugin's telemetry or measured by the host at the insert? | Plugin telemetry (ADR-0057 path), `plugin-engineer` decides; the faceplate shows the one-line `waiting for the plug-in` until they exist |
| 2 | Show a `class` or `tier` badge (Exact capture / Matched / Approximate)? | No: that belongs to the Tone Match window's result, not to the faceplate; the card is not read by the editor |
| 3 | Can the user load a `.nam` from the faceplate? | No: the model is a session asset set by the fit/Apply flow (ADR-0323); the faceplate only reports it |
| 4 | Loudness-matched A/B in the faceplate? | No: Bypass is the A/B; matching is in the Tone Match window |

## 9. Unverified

- Font metrics and clipping (`Inter` may be missing; the system font is wider)
  for the status line, `HIGH MID` and the readouts; DPI scaling at 125 and 150 %.
- Classic and light columns are not on screen; the light `faceCaution`,
  `faceOk` figures are text-contrast values only for labels, and the
  selected-segment text on classic and light.
- The display lamp blink, the vertical meters and the EQ mini-graph: render
  cost not measured (all are rectangles and a 128-point polyline, no texture).
- That `InsertModel` can carry the status properties and the two meters without
  a protocol change (not read to the end; `plugin-engineer` confirms).
- The 456 px wrapped layout and the 336 px scroll are drawn from the width
  budget, not from a render.
