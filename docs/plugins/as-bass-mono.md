# AS Bass Mono - faceplate spec

Slice B (designer part) of `planning/plans/as-bass-mono.md`. Plugin id `bass_mono`
(never changes with the name). Display name `AS Bass Mono`, panel line `BASS MONO`.
Mockup: `docs/images/as-bass-mono-mockup.svg` (original vector, drawn for this spec;
a layout guide, not a render of the finished editor; no screenshots are committed).

## v2 (2026-12-27, ADR-0388): what the panel is now

This section wins over the ones below it.

- 3 rack units. Top row: MONO BELOW, FOLD dB/OCT (6, 12, 18, 24, CLEAN), CLEAN ON DIAL (`clean_law`, live
  with Clean only). Second row: LOW WIDTH, HIGH WIDTH, LISTEN REMOVED (`monitor`).
- The window (260 x 204): the level of the sides in dB, +6 to -36, against 20 Hz to 2 kHz; a dashed line at
  MONO BELOW; a dot where the sides are 6 dB down, with its frequency in words; a dotted line for how far
  the sides lead the middle, 0 to 180 degrees on the right-hand scale. Under it the measured low-end
  correlation and side level, in and out.
- A new insert starts on Clean, on the dial. Sessions saved before keep their slope and the old Clean.

Computed from the formulas (90 Hz, LOW WIDTH 0 %, HIGH WIDTH 100 %):

| Fold | Sides at 30 Hz | at 90 Hz | Lead at 90 Hz | Sides change places |
|---|---|---|---|---|
| 6 dB/oct | -10.0 dB | -3.0 dB | 45 deg | no |
| 12 dB/oct | -20.0 dB | -6.0 dB | 180 deg | yes |
| 18 dB/oct | -28.6 dB | -3.0 dB | 135 deg | yes |
| 24 dB/oct | -38.3 dB | -6.0 dB | 180 deg | yes |
| Clean, old | -4.3 dB | +1.0 dB | 27 deg | no |
| Clean, on the dial | -15.1 dB | -6.0 dB | 68 deg | no |

## Look

A low 1U-style rack strip in the Imager family (slate rack, same knob family), but
darker: brushed dark graphite, cream legends, amber pointers. No brand, logo, model
number or artist name anywhere; the only printed text is the legends below.

- Size at 1x: 1040 x 120 px (rack ratio 19:1.75 plus legend room); scales
  uniformly. Minimum hit target 24 px.
- Two rack-ear screw heads (12 px) at each end, decoration only.
- Brushed finish: vertical 1 px streaks, 4 % luminance noise, vector gradient only
  (no bitmap). Same "brushed" finish keyword the rack table already has.

## Colour tokens (hex is the classic value)

| token | classic | modern | use |
|---|---|---|---|
| `bm.panel` | #34373a | #26292d | panel body |
| `bm.panel.edge` | #232527 | #181a1d | bevel, ear shading |
| `bm.legend` | #efe4c2 | #e8e3d4 | legends, scale ticks, name |
| `bm.legend.dim` | #b9ae8f | #9a968a | secondary legends, minor ticks |
| `bm.knob` | #1d1e20 | #15161a | knob body |
| `bm.pointer` | #ffb02e | #ffb02e | pointer line, lamp lit, curve line |
| `bm.pointer.off` | #5a4a2a | #4a3f2a | lamp unlit |
| `bm.window` | #12161a | #0c0f12 | window background |
| `bm.window.grid` | #2b343b | #232a30 | window grid |
| `bm.window.shade` | #ffb02e @ 18 % | same | transition-region shading |

Theme is switched by token only; geometry is identical.

## Layout (1x, left to right, origin top-left, y of knob centres 56)

| item | x range | note |
|---|---|---|
| left ear + screws | 0-36 | |
| FREQ | 52-132 | big knob |
| SLOPE | 148-228 | rotary switch |
| curve window | 256-656 | 400 x 84 px at y 18 |
| WIDTH LOW | 684-748 | small knob |
| WIDTH HIGH | 772-836 | small knob |
| BYPASS | 868-940 | toggle + lamp |
| right ear | 1004-1040 | |

Name block (resolved by the editor): the 48 px slot at 956-1004 cannot hold
"AS Bass Mono" at 14 px (about 100 px), so the slot is dropped. The name moves to
the left of the strip, above the BYPASS toggle and lamp, in the left ear zone's
column (x 40-188): "AS Bass Mono" bold cream, "BASS MONO" 10 px under it. This is
the rack panel's own name plate, with BYPASS as its IN switch and lamp. The window
is the element that shrinks (min 280 px), controls keep their size.

As built (rack table, `ui/qt/src/plugin_face_racks_more.cpp`): the editor is the
shared rack faceplate (design width 900, 2 units high), so the strip is: name plate
and IN/lamp at the left, MONO BELOW (big knob) and dB/OCT (4-position wheel) on the
top row, WIDTH LOW and WIDTH HIGH (small knobs) under them, and the curve window at
the right, 260 x 110 design px. IN is the insert's bypass (the panel's switch, the
same as every rack), not a toggle bound to parameter 0; the descriptor's `bypass`
stays automatable from the generic list. The widths carry no printed scale (small
knobs never do); their readouts give the units.

## Control table

Param ids are the descriptor's (plan section 5). Readout = text shown while the
control is dragged / hovered and in the value tooltip; units are printed in the readout.

| control | param key (id) | range | default | unit | taper | size px | readout format | colour tokens |
|---|---|---|---|---|---|---|---|---|
| MONO BELOW (descriptor name "Mono below") | `freq` (1 kFreq) | 20-500 | 90 | Hz | log (norm = ln(f/20)/ln(25)) | 64 knob in 80 cell, 300 deg sweep (-150..+150) | `%.0f Hz` (>= 100), `%.1f Hz` (< 100) | knob `bm.knob`, pointer `bm.pointer`, scale `bm.legend`/`bm.legend.dim` |
| SLOPE | `slope` (2 kSlope) | enum 6/12/18/24/Clean | 12 | dB/oct | stepped, 5 detents | 48 knob in 80 cell, detents at -67.5, -22.5, +22.5, +67.5 deg | `%d dB/oct` | same; the active number turns `bm.pointer` |
| WIDTH LOW | `width_low` (3 kWidthLow) | 0-100 | 0 | % | linear | 40 knob in 64 cell, 270 deg sweep | `%.0f %%` | same |
| WIDTH HIGH | `width_high` (4 kWidthHigh) | 0-200 | 100 | % | linear | 40 knob in 64 cell, 270 deg sweep | `%.0f %%` | same |
| BYPASS | `bypass` (0 kBypass) | off/on | off | - | toggle | 72 x 40 switch + 10 px lamp | `ON` / `BYPASSED` | lamp `bm.pointer` (lit when processing active), `bm.pointer.off` when bypassed |

Confirmed against the descriptor (`plugins/native/bass_mono/src/bass_mono.cpp`): the keys
are `bypass`, `freq`, `slope`, `width_low`, `width_high` (ids 0-4). The editor binds the
big knob to `freq` (an earlier draft used `mono_below`; the descriptor's key wins, ids and
keys never change with a label). Bypass is the rack's IN switch, see "As built".

Scales printed round the knobs (legend 9 px, tick 1 px; every label is the number
only, unit is in the readout and in the legend under the knob):

- FREQ: 20, 50, 100, 200, 500 at their log positions.
- SLOPE: 6, 12, 18, 24, CLEAN at the detents. Clean (ADR-0382 amendment 3) folds at 6 dB/oct but keeps the side in phase with the mid; 6-24 fold deeper but the side leads the mid above the corner (up to 56 deg at 12 dB/oct).
- WIDTH LOW: 0, 50, 100. WIDTH HIGH: 0, 50, 100, 150, 200 (same marks as the Imager).

Legends under knobs (11 px, cream, caps), as built: MONO BELOW, dB/OCT (the slope
wheel), WIDTH LOW, WIDTH HIGH; the bypass is the rack's IN switch.

## Interaction (as the other native faceplates)

- Drag vertically / wheel; shift = fine (x0.1); double-click = default; right-click
  opens the numeric entry. Every control is automatable; automation shows the
  pointer moving, never the readout.
- SLOPE: click on a number or drag; no in-between positions.
- BYPASS (the rack's IN switch): click toggles; while bypassed the window curve is
  drawn flat at 100 % in `bm.legend.dim` and the knobs stay live. The processor copies
  its input bit for bit when bypassed and when both widths are 100 %.
- States per knob: normal, hover (pointer +10 % brightness), drag (readout shown in
  a 20 px pill above the knob, `bm.window` background, `bm.pointer` text), focus
  (2 px `bm.pointer` ring, keyboard arrows step 1 %, shift 0.1 %), disabled (not used
  in v1).

## Curve window

400 x 84 px, `bm.window`, inner margin 8 px (plot 384 x 68 at x 264, y 26). Drawn
from the five parameter values only: no audio, no analysis, no RT traffic; redraw on
a param change (and at most at 60 Hz while dragging).

- X axis: log frequency 20 Hz - 20 kHz (3 decades, 128 px per decade). Grid lines
  and 9 px legends at 20, 100, 1k, 10k, 20k.
- Y axis: side width in percent, linear, 0-200 %. Grid at 0, 100, 200 (the 100 %
  line is drawn stronger as the "unchanged" reference). Legends "0" "100" "200".
- Curve: 2 px `bm.pointer` line, 128 points per decade (384 points), computed as
  `curve = |wL * LP + wH * HP| * 100` where wL = WIDTH LOW / 100, wH = WIDTH HIGH / 100
  and LP, HP are the complex leg gains of the side crossover at s = jx, x = f / FREQ
  (ADR-0382 section 2: the processor's legs, not the plan's). The display uses the
  analytic response, not the processor.
  - 6 dB/oct: LP = 1/(1+s), HP = s/(1+s)
  - 12 dB/oct (Linkwitz-Riley 2, high leg inverted, both legs through the first-order
    all-pass A = (1-s)/(1+s)): LP = A / (1+s)^2, HP = -A s^2 / (1+s)^2
  - 18 dB/oct (Butterworth 3, no inversion): B = s^3 + 2s^2 + 2s + 1, LP = 1/B, HP = s^3/B
  - 24 dB/oct (Linkwitz-Riley 4): D = s^2 + sqrt(2) s + 1, LP = 1/D^2, HP = s^4/D^2
  - There is one path for every pair of widths, G = wL * LP + wH * HP (no blend: the
    earlier 5 % blend of the dry side with the legs' all-pass sum notched at the corner,
    ADR-0382 amendment). Equal widths give the flat line w (the sum is an all-pass).
    Sample the curve in percent and clamp to the plot.
  - Magnitudes: the legs are in phase (12, 24) or in quadrature (6, 18), so the closed
    forms hold at every frequency: (wL + wH x^2) / (1 + x^2) (12), (wL + wH x^4) /
    (1 + x^4) (24), and for 18 dB/oct the square root of a ratio of squares,
    sqrt((wL^2 + wH^2 x^6) / (1 + x^6)).
  - No 0.5 dB bump at 18 dB/oct (the plan's figure): the response is monotonic
    between the two widths.
- Transition region: a vertical band shaded `bm.window.shade` between FREQ / 4 and
  FREQ * 4 for 6 dB/oct, FREQ / 2.5 and FREQ * 2.5 for 12, /2 and *2 for 18, /1.6
  and *1.6 for 24 (a visual hint, the same for every width setting); a 1 px dashed
  `bm.legend.dim` line at FREQ with the readout "90 Hz" above it (9 px, same format
  as the FREQ readout), clipped inside the plot.
- Fill under the curve: `bm.pointer` at 10 %, so the shape reads at a glance.
- Hover over the plot shows the curve value at the cursor ("1.2 kHz  100 %"); it
  is informative only, not an editor.

## Assets and licences

- Panel, ears, screws, knobs, lamp, window, curve: all vector, drawn in code from
  the tokens (QPainter), original. No texture bitmap; the brushed streaks are a
  deterministic vector pattern seeded by the panel width.
- Mockup `docs/images/as-bass-mono-mockup.svg`: original, written for this spec,
  released under the project licence (GPL-3.0-or-later).
- Font: the Qt default UI sans used by the other faceplates (a system font; no font
  file is shipped by this spec). No new font licence.

## What the ui-engineer builds

1. One entry in the rack table (`ui/qt/src/plugin_face_racks_more.cpp`, next to
   imager; native `bass_mono`, name/product `AS Bass Mono`, line `BASS MONO`,
   finish `brushed`, pointer knobs) using `big` for FREQ, `select` or `wheel` for
   SLOPE (positions "6","12","18","24"), `small` for the two widths, `toggle` for
   BYPASS, with the panel colours as the closest ARGB of `bm.panel`,
   `bm.panel.edge`, `bm.legend` (classic) - or a dedicated painter if the shared
   rack kinds cannot place the window between the controls.
2. A curve-window item (new file, one domain) computing the response above from
   the five params, with a unit test of the formula (values at FREQ/4, FREQ, 4 FREQ
   per slope vs the formulas; flat when wL == wH).
3. Readout formats as in the table; SLOPE enum labels `6`, `12`, `18`, `24`.

## Where the processor departs from the plan (ADR-0382)

- 12 dB/oct: both legs carry a first-order all-pass at FREQ, so the sum is a
  second-order all-pass and the side is not turned over above FREQ (the plan's inverted
  high leg alone would swap left and right there). 18 dB/oct is a third-order
  Butterworth pair with no inversion: no bump, monotonic.
- The crossover is always in the path (no 5 % blend); the side magnitude stays between
  the two widths for every slope and frequency. Only exactly 100 % / 100 % is copied bit
  for bit.
- Default response (12 dB/oct, 90 Hz, 0 % / 100 %): the side at 30 Hz is at most
  -19.9 dB (the plan said below -20 dB).
- FREQ is log 20-500 Hz, norm = ln(f/20)/ln(25), the display and the descriptor share it.
- M = (L+R)/2 is never touched, so L'+R' = L+R for every setting; latency is 0.

## Unverified

- Render cost of the brushed streaks and the curve at 60 Hz (not measured).
- Legibility of 9 px legends at 100 % scale on a low-DPI screen, and HiDPI scaling.
- The 1040 x 120 size inside the host's plugin window (the host may force its own
  width); the window shrink rule above is a proposal.
- The exact AARRGGBB values for the rack table are derived from the tokens, not
  yet compared on the real panel.
