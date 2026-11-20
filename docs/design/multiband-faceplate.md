# Multiband faceplate - visual spec (slice D1)

Plan: `planning/plans/ui.multiband_design.md` (section 2). Built by
`ui-engineer` (slice U1), ranges confirmed by `dsp-engineer`/`plugin-engineer`
(slice P1). Rules: `.claude/rules/design-faceplates.md`. Text only: no image is
committed. Everything here is an original drawing; it uses no font, image or
icon file (system UI font through `Theme.fontFamily`), so there is no licence
to note. No brand, logo, model number or artist name appears; the unit is
"Sonora Multiband".

The look takes after a hardware multiband dynamics unit (crossover display on
top, one dynamics section per band under it, global section at the end), not
after a console channel strip. Sizes are dp at 1x (1 dp = 1 px at 1x).

## 0. Open question resolved: does today's panel show band 4 with 3 bands?

Verified by reading the code (no UI run, no session touched):

- `plugins/native/multiband/src/multiband.cpp` `kHints` always lists the
  "Band 4" section (`SONORA_MB_HINTS("b4", "Band 4")`), whatever `bands` is;
  `nb_` is 3 or 4 only inside the DSP (`value(kBands) >= 0.5f ? 4u : 3u`).
- `ui/qt/src/insert_model.cpp` (~line 436 to 535) builds `panelSections` from
  every parameter of the descriptor; the only parameter it skips is one past
  the automation cap (`kParamPastCap`). There is no "active when" rule in the
  hints, the model or `InsertPanel.qml` (grep for `active_when`, `enabled_when`
  and a `bands` test: empty).
- Result: with "3 bands" the panel still shows the "Band 4" section with all
  its knobs, S and B, and its "Band 4 reduction" meter row; they do nothing.
  Verified by reading, not on screen. The new panel hides it (section 6).

## 1. Names and strings

| Bands | Columns, low to high |
|---|---|
| 3 | `LOW`, `MID`, `HIGH` |
| 4 | `LOW`, `LOW-MID`, `HIGH-MID`, `HIGH` |

Parameter ids map by order, not by name: column 1 is `b1_*`, column 2 `b2_*`,
and so on, with `x1`..`x3` between them. With 3 bands the columns are `b1`,
`b2`, `b3` and crossovers `x1`, `x2` (the plugin ignores `b4`, `x3`).
Names are upper case, `Theme.textSmall` bold, letter-spacing 0.5.

Hz text, used in the strip handles, the column header and tooltips:

| Value | Text | Rule |
|---|---|---|
| 150 | `150 Hz` | below 1000: integer Hz |
| 1000 | `1.0 kHz` | 1000 to 9999: one decimal, kHz |
| 5000 | `5.0 kHz` | same |
| 16000 | `16 kHz` | 10000 and up: integer kHz |

Band span text (column header second line): both edges, unit once when they
share it: `20-150 Hz`, `150 Hz-1.0 kHz`, `1.0-5.0 kHz`, `5.0-20 kHz` (use the
ASCII hyphen; edge 20 Hz and 20 kHz are the fixed ends of the display). The
strip label is name plus the same span, `LOW 20-150 Hz`; if the region is too
narrow for it (less than text width + 8), show the name only and put the span
in the tooltip.

Fixed strings: global section "OUTPUT & DETECTOR" is not used; the global row
keeps the descriptor names (`Bands`, `Crossover phase`, `Look-ahead`, `Knee`,
`Side-chain high-pass`, `Side-chain high-pass frequency`, `Auto make-up`,
`Stereo link`, `Output`), drawn by the existing generic cells.
Column buttons: `S` (tooltip "Solo LOW", "Solo LOW-MID", ...), `B` (tooltip
"Bypass LOW"). Gain-reduction label above the bar: `GR`.

## 2. Colour tokens

New tokens in the theme, one set for the dark default and one for the light
variant (classic = the muted variant of each, modern = the saturated one; the
theme switch picks a column). The theme lives in `ui/qt/src/theme.h`
(C++ constants exposed by `theme_object.h`), not in a QML file: U1 adds the
constants there. The same hue is used for the strip region, the column header,
the knob accent, the GR bar and the curve fill of that band.

| Token | Band | Dark / modern | Classic (muted) | Light theme |
|---|---|---|---|---|
| `bandLow` | LOW | `#F28E2B` orange | `#D98A3F` | `#C2650A` |
| `bandLowMid` | LOW-MID | `#9BCB3B` yellow-green | `#8DB04A` | `#5E8C0F` |
| `bandHighMid` | HIGH-MID | `#4CB5E8` sky blue | `#5AA6CC` | `#1479B0` |
| `bandHigh` | HIGH | `#B58CF2` violet | `#A08AD0` | `#7A4FC8` |

Choice notes: the four hues follow the colour-blind-safe family (orange, green,
sky blue, violet) and also differ in lightness from low to high order, and the
name text always accompanies the colour, so colour is never the only cue. The
plan asked for teal for HIGH-MID; teal is `Theme.accent` (`#3fc1b0`, selection
and focus), and "each colour is used for one thing only" in `theme.h`, so it is
sky blue instead. LOW-MID is green, not yellow, to stay apart from `kSolo`
(`#f2c14e`) and `kCaution`. Not verified with a colour-blindness simulator
(unverified).

Derived, computed in QML from the band colour `c`:

| Token | Value | Use |
|---|---|---|
| `bandFill` | `c` at alpha 0.22 (0x38) | strip region fill, curve fill under the band |
| `bandFillSolo` | `c` at alpha 0.36 | region of the soloed band |
| `bandHeaderOff` | `Theme.raised` | header of a bypassed band |
| `bandOnColour` | `Theme.textOnAccent` (`#121417`) | text on a header filled with `c` (contrast above 7:1 on all four dark hues) |
| `bandDim` | `c` at alpha 0.45 | header of a column dimmed by another band's solo |

Existing tokens used as they are: `Theme.sunken` (strip well, GR bar well),
`Theme.panel`, `Theme.raised` (column body), `Theme.borderSubtle`,
`Theme.borderStrong`, `Theme.text`, `Theme.textSecondary`, `Theme.textTertiary`,
`Theme.graphGridMajor`, `Theme.graphAxisText`, `Theme.graphCurveSum` (the
summed response curve, drawn over the bands), `Theme.solo` (S button lit),
`Theme.mute` is NOT used for B (see states), `Theme.space1/2/3`,
`Theme.textSmall`, `Theme.textBody`, `Theme.fontFamily`.

## 3. Layout

The banded view replaces the generic sections of the generic panel
(`InsertPanel.qml` keeps its title bar, input/output meters and fault banner;
the loader swaps only the parameter area). Top to bottom, padding
`space3` (12) at the sides, `space2` (8) between blocks:

```
+--------------------------------------------------------------+
| Sonora Multiband   (title bar from InsertPanel)              |
+--------------------------------------------------------------+
| LOW 20-150 Hz | LOW-MID 150 Hz-1.0 kHz | HIGH-MID .. | HIGH  |  <- strip: names (16)
|  ::::::::::::::|::::::::::::::::::::::::|:::::::::::::|:::::: |  <- plot 88: regions,
|  ~~ response curve over the regions ~~~~~~~~~~~~~~~~~~~~~~~~  |     curve, handles
|  20      100    [150 Hz]   1k   [1.0 kHz]   5k  [5.0 kHz] 20k|  <- axis + handle Hz (16)
+--------------------------------------------------------------+
| [LOW   ]      | [LOW-MID ]      | [HIGH-MID]      | [HIGH   ]|  <- column header 40
| 20-150 Hz  S B| 150 Hz-1.0 kHz  | ...                        |
| GR  THRESH RATIO |                                           |
| ||  ( )    ( )   |   GR bar 10 wide + 2 x 3 knob grid        |
| ||  ATTACK RELEASE                                           |
| ||  ( )    ( )                                               |
| 6.2 GAIN                                                     |
| dB  ( )                                                      |
+--------------------------------------------------------------+
| Bands  Crossover phase  Look-ahead  Knee  SC HPF  Output ... |  <- generic cells (ADR-0304)
+--------------------------------------------------------------+
```

The strip (log frequency) and the columns (equal width) do not line up, so the
link between a region and its column is the colour and the name, never the
position.

### 3.1 Strip (`BandStrip.qml`)

| Part | Size (dp) | Detail |
|---|---|---|
| Strip total height | 120 | 16 names row + 88 plot + 16 axis row |
| Names row | 16 | region name + span, `textSmall`, colour = band colour (dark) |
| Plot | 88 high, full width | well `Theme.sunken`, 1 px `borderSubtle`, radius 4 |
| Regions | edge to edge in the plot | x from log(20..20000); fill `bandFill`; top 2 px line in the band colour |
| Grid | 1 px | vertical at 100, 1k, 10k, horizontal at 0 dB, `graphGridMajor` |
| Curve | 2 px | the "response" curve, `graphCurveSum`, over the regions; 128 points as today |
| Handle line | 2 px wide, full plot height | colour `Theme.text` at rest, `Theme.accent` when dragged or focused |
| Handle grip | 12 x 16, radius 3, centred at the plot's top edge | fill `Theme.raised`, 1 px `borderStrong` |
| Handle hit area | 24 wide (>= 24 dp), full strip height | the pointer area is wider than the line; cursor `SizeHorCursor` |
| Handle Hz text | `textSmall`, in the axis row under the handle | `Theme.text`, on `Theme.panel` pill, radius 3, padding 4 x 1; shifts left or right to stay inside the strip and not overlap the next one |
| Axis labels | 16 row | `100`, `1k`, `10k`, `graphAxisText`; hidden where a handle's Hz pill covers them |

Handle behaviour (the data rules are the plan's, section 3):

- Drag is on the log axis; the value is `x = 20 * 1000^(px / width)`.
- x1 < x2 < x3 with at least 1/3 octave between neighbours (ratio 1.26); the
  UI clamps while dragging (the handle stops against its neighbour, it never
  pushes it), the plugin clamps again on read.
- Parameter ranges stay as they are (`x1` 40..1000, `x2` 150..8000, `x3`
  1000..16000 Hz, log taper): a handle is also limited to its own range.
  The strip itself shows 20 Hz..20 kHz.
- Keyboard: focusable; Left/Right step 1/12 octave, Shift+Left/Right 1/3
  octave, Home/End the limits; double click resets to the default (150 Hz,
  1.0 kHz, 5.0 kHz). Mouse wheel over a handle steps like Left/Right.
- The value text is also an editor: a click on the Hz pill opens a text field
  taking "150", "1.2k", "1200 Hz" (the Pro Tools-style typed value).
- With 3 bands only x1 and x2 handles exist; no object for x3 and band 4.

### 3.2 Column (`BandColumn.qml`)

| Part | Size (dp) | Detail |
|---|---|---|
| Column width | 144 at 640 panel with 4 bands (see 3.3) | min 144, max 220 |
| Gap between columns | 8 | |
| Header | 40 high, full width, radius 4 top | fill = band colour, text `bandOnColour`; line 1 name (`textBody`, bold, upper case), line 2 span (`textSmall`) |
| S button | 24 x 24 | in the header, top right; label `S`; off: `Theme.raised` + `Theme.textSecondary` text; on: `Theme.solo` fill + `textOnAccent` |
| B button | 24 x 24 | right of S, 4 gap; label `B`; on: `Theme.textTertiary` fill with `Theme.window` text (grey, not blue) |
| Body | `Theme.raised`, radius 4 bottom, padding 6 | |
| GR bar | 10 wide x 252 high | well `Theme.sunken`; fill from the top down in the band colour, 0..24 dB (0 at top); ticks at 6, 12, 18 dB (1 px `borderStrong`); label `GR` above (`textSmall`, `textSecondary`) and the value below as `-6.2 dB` (`textSmall`, `Theme.text`), `-` shown only when above 0.1 dB; the same look as the gain-reduction meter of `ui.meter_notation` (U1 reuses `GainReductionMeter.qml` if it fits, else a thin variant) |
| Knob grid | 2 columns x 3 rows, cell 56 x 84, 4 gap | order: THRESH, RATIO / ATTACK, RELEASE / GAIN, empty |
| Knob cell | 56 x 84 | label (`textSmall`, caps, 1 line, tooltip with the full parameter name) 14; knob 40 px (`Knob.qml`, arc in the band colour, track `borderStrong`, pointer `Theme.text`); readout 14 (`textSmall`, `Theme.text`, never elided; if wider than 56, shrink down to 10 px like ADR-0304) |
| Column total height | 40 + 6 + 252 + 6 = 304 | |

Knob map (the labels above are the column's; the tooltip carries the
descriptor name "Band 1 threshold", ...):

| Control | Param id (n = 1..4) | Range | Unit | Taper | Size (dp) | Colour token |
|---|---|---|---|---|---|---|
| Crossover handle 1 | `x1` | 40..1000 | Hz | Log | 24 hit x 120 | `Theme.text`, `Theme.accent` dragged |
| Crossover handle 2 | `x2` | 150..8000 | Hz | Log | 24 x 120 | same |
| Crossover handle 3 | `x3` | 1000..16000 | Hz | Log | 24 x 120 | same (4 bands only) |
| THRESH | `bn_threshold` | -60..0, default -18 | dB | Linear | 40 knob | band colour |
| RATIO | `bn_ratio` | 1..20, default 2 | :1 | Log | 40 | band colour |
| ATTACK | `bn_attack` | 0.05..300 ms; defaults 30/20/10/5 | ms | Log | 40 | band colour |
| RELEASE | `bn_release` | 5..3000 ms; defaults 300/200/150/100 | ms | Log | 40 | band colour |
| GAIN (make-up) | `bn_makeup` | -12..+24, default 0 | dB | Linear | 40 | band colour |
| S | `bn_solo` | off/on | - | Stepped | 24 x 24 | `Theme.solo` |
| B | `bn_bypass` | off/on | - | Stepped | 24 x 24 | `Theme.textTertiary` |
| GR bar / readout | meter `bn_gr` | 0..24 | dB | Linear | 10 x 252 | band colour |
| Bands (global) | `bands` | 3 bands / 4 bands | - | Stepped | generic cell | generic |
| Phase (global) | `phase` | minimum phase / linear phase | - | Stepped | generic cell | generic |
| Look-ahead | `lookahead` | 0..10 | ms | Linear | generic cell | generic |
| Knee | `knee` | 0..24 | dB | Linear | generic cell | generic |
| Side-chain HPF | `sc_hpf_on`, `sc_hpf_freq` | off/on, 20..500 | -, Hz | Stepped, Log | generic cell | generic |
| Auto make-up | `auto_makeup` | off/on | - | Stepped | generic cell | generic |
| Stereo link | `link` | 0..100 | % | Linear | generic cell | generic |
| Output | `out_gain` | -12..+12 | dB | Linear | generic cell | generic |

Ranges are read from `plugins/native/multiband/src/multiband.cpp`; none is
changed by this spec. `dsp-engineer`/`plugin-engineer` confirm them and the
crossover clamp (x2 >= 1.26 x1, x3 >= 1.26 x2).

The global row is the existing `InsertParamSection` (cells from content,
`insertCellMin` 88 .. `insertCellMax` 132, choices by `choose_choice_style`
per ADR-0304), under a heading "GLOBAL" (name of the section in the hint),
foldable like any section. `Bands` and `Crossover phase` are choices of two
steps and so draw as segments.

### 3.3 Widths and the narrow rule

The generic panel is resizable between `insertPanelMinWidth` 360 and
`insertPanelMaxWidth` 720 (default 456; ADR-0304). The plan named 640 and 900
px; 900 is above the current clamp (720), so the banded view is specified for
640 and 720 and for the default 456, and 900 is listed as unverified: if the
owner wants 900 the max clamp must change first (a separate decision; the
rules below scale to any width).

Content width = panel width - 2 x 12. Column width = (content - 8 x (n - 1)) / n,
clamped to 144..220; if n x 144 + 8 x (n - 1) is more than the content, the
columns sit in a horizontal `Flickable` (scroll bar 6 px at the bottom, wheel
scrolls sideways) and the strip stays fixed on top and does not scroll.

| Panel width | Content | 4 bands: column | 3 bands: column | Result |
|---|---|---|---|---|
| 456 (default) | 432 | 144, needs 600 | 144, needs 448 | scrolls (4 and 3 bands, 3 bands by 16 dp) |
| 640 | 616 | 148 | 200 | 4 bands fit, 3 bands fit |
| 720 | 696 | 168 | 220 (max; row centred) | both fit |
| 900 (unverified, above the clamp) | 876 | 207 | 220 | both fit |

Strip height stays 120 at every width; the plot scales horizontally. Handle
Hz pills drop to the names row if two would touch.

## 4. State table

| State | Strip region | Column header | Body / GR bar |
|---|---|---|---|
| Normal | `bandFill`, top line in band colour | band colour, `bandOnColour` text | band-colour knobs and GR fill |
| Hover on a column | no change | no change | `Theme.hover` body; matching region gets a 1 px band-colour outline |
| Solo on this band | `bandFillSolo` (alpha 0.36) | band colour; S lit with `Theme.solo` | normal |
| Solo on another band | normal fill (the audio is not heard; the display is still the filter) | `bandDim` (alpha 0.45) | normal but knobs at 0.7 opacity |
| Bypass on this band | fill `Theme.raised` at alpha 0.5, no top line | `bandHeaderOff` fill, text `textTertiary`; B lit | knobs at 0.45 opacity, GR bar empty and not drawn in colour (outline only) |
| Bypass and solo on the same band | as solo (solo wins for the audio) | as solo, B lit | as bypass |
| Band inactive (3 bands, band 4) | not drawn, no object | not drawn, no object | not drawn |
| GR 0..24 dB | n/a | n/a | fill length = GR / 24; colour = band colour; above 18 dB the fill gets a 2 px top cap in `Theme.alarm` (clipping of range, `kAlarm` `#ff5a5f`) |
| Handle at rest | `Theme.text` line, grip `Theme.raised` | n/a | n/a |
| Handle hover / focus | `Theme.accent` line, grip `Theme.hover` | n/a | n/a |
| Handle dragged | `Theme.accent` line, Hz pill `Theme.accent` fill with `textOnAccent` | n/a | n/a |
| Handle against its neighbour | the line stops there, no animation; the Hz pill keeps the clamped value | n/a | n/a |
| Param automated | n/a | a 4 x 4 dot in `Theme.accent` at the header's left of the name, as the generic cell does | n/a |
| Plug-in faulted | the whole banded view at opacity 0.45, `enabled` false (as the generic panel) | | |

Focus ring everywhere: 2 px `Theme.accent`, offset 1.

## 5. What the engineers build

For `ui-engineer` (U1), from this file only, no colour or size to choose:

- Constants in `ui/qt/src/theme.h` + properties in `theme_object.h`: the four
  band colours (and their muted and light variants), `bandStripHeight` 120,
  `bandPlotHeight` 88, `bandHandleHit` 24, `bandHeaderHeight` 40,
  `bandColumnMin` 144, `bandColumnMax` 220, `bandKnobSize` 40,
  `bandGrWidth` 10, `bandGrHeight` 252.
- `BandPanel.qml`, `BandStrip.qml`, `BandColumn.qml` as in the plan; the strip
  strings and Hz text from section 1 (a small C++ or JS helper, tested).
- Hidden, not dimmed, inactive bands: the Repeater model has `count_base + bands`
  entries (3 or 4); no `Loader` stays for the rest.
- Writes go through the existing parameter path; typed Hz in the pill.

For `dsp-engineer`/`plugin-engineer` (P1): confirm the ranges in the table and
the 1.26 crossover ratio; nothing changes in the DSP.

## 6. Unverified

- 900 px width (above the panel's 720 clamp, section 3.3).
- Colour-blind simulation of the four hues; contrast of the light-theme values
  (computed by eye from the dark values, not measured).
- Text widths (`THRESH`, `RELEASE`, `150 Hz-1.0 kHz` at 11 px in the system UI
  font) on the target fonts and at 125 / 150 % scaling; the shrink-to-10 px
  rule is the fallback.
- That the panel body leaves 12 px side padding (read from ADR-0304 and
  `InsertPanel.qml` structure, not measured).
- GPU cost of the strip (128-point curve plus 4 translucent regions): small,
  not measured.
- "Band 4 shown with 3 bands" is verified by reading code only (section 0).
