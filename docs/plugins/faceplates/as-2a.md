# AS-2A faceplate spec (plugin `opto`, native id `org.sonora.opto`)

Owner request 2026-12-02: the AS-2A faceplate takes after the owner's own
optical levelling compressor. Layout, control types and colour mood only; every
shape, word and mark below is drawn from scratch, nothing is traced or copied
from a photo, and no maker name, logo, model number or artist name appears on
the panel. Names are the AS- series (ADR-0011). Assets: none; everything is
QML shapes, gradients and Canvas (original work, GPL-3.0-or-later like the
rest). Font: `Theme.fontFamily` (unverified at 1x on the target DPI).

Builds on `FacePanel` (900 wide, 2U = 166 high, `finish: "brushed"`, ears 26).
New file for the ui-engineer: `ui/qt/qml/FaceplateOpto.qml`, wired like
`FaceplateTalon.qml` (bypass signal, `covered` list, `face: FaceBridge`).

## 1. Panel and grid

Design size 900 x 166 px at 1x (design pixels, as `FacePanel`). Rack ears 26 px
each side, so the working area is x 26..874. Origin top-left; every position
below is the control CENTRE unless said.

| Token | Value | Use |
|---|---|---|
| `paintTop` / `paintBottom` | `#d9dbdc` / `#c3c6c8` | brushed silver, vertical gradient |
| `ink` | `#24262a` | engraved lettering (dark grey, not pure black) |
| `inkSoft` | `#5b5f64` | tick marks, small captions |
| `grooveLine` | `#8d9093` | panel outlines, 1 px |
| `blackKnob` | `#1b1c1e` body, `#2e3033` top highlight | knobs |
| `pointer` | `#f2f0ea` | knob pointer and bezel text on black |
| `scaleWarmHi` / `scaleWarmLo` | `#ffc46b` / `#e8791f` | VU backlight centre / edge |
| `scaleInk` | `#3a1f0c` | VU printing and needle |
| `redLampOn` / `redLampOff` | `#ff3b2a` / `#5a1512` | pilot lamp |
| `focus` | Theme accent | keyboard focus ring |

Finish: brushed grain from `FacePanel`; a 1 px light line (`#ffffff` 55 %) on
the top edge and a 1 px dark line (`#00000030`) on the bottom edge of the panel
give the bevel. Four slotted screws at (43,14) (43,152) (857,14) (857,152).

## 2. Layout (centres, 1x px)

Positions are the proportions of the reference layout (two toggles, knob,
meter, knob, lamp over toggle, badge) on a 900 grid, not measured from the
photo.

| Element | Centre (x,y) | Size | Notes |
|---|---|---|---|
| MODE toggle | 117, 83 | lever 14 x 30, bushing 22 | COMPRESS (down) / LIMIT (up) |
| METER toggle | 180, 83 | same | GR (down) / OUT (up) |
| GAIN knob | 252, 80 | 64 dia (skirt 72) | |
| VU meter window | 450, 76 | 150 x 92 (recess 162 x 104) | |
| PEAK REDUCTION knob | 648, 80 | 64 dia (skirt 72) | |
| Pilot lamp | 788, 52 | 16 dia (bezel 24) | |
| HP SC toggle | 788, 100 | lever 14 x 30, bushing 22 | OFF (down) / 150 Hz (up) |
| AS monogram badge | 837, 83 | 46 dia | |

Lettering (engraved, `ink`, 8 px caps, letterSpacing 1.4, centred under the
control at y+46 for knobs and toggles): `MODE`, `METER`, `GAIN`, `PEAK
REDUCTION`, `HP SC` (small caption above the lever top: `LIMIT` / `COMP` at the
two ends of MODE, `GR` / `OUT` for METER, `150` / `OFF` for HP; 7 px
`inkSoft`). Product name `AS-2A` 10 px at (36,16) left, tagline `OPTO LEVELLER`
8 px letterSpacing 2.4 right of it at (84,16). Hairline engraved box
(`grooveLine`) around the whole control field x 60..842, y 26..150, radius 3.

## 3. Knobs (GAIN, PEAK REDUCTION)

Primitives, bottom to top:
1. Contact shadow: `Rectangle` 76 dia, `#000000` at 30 %, offset (0,3), blurred
   by a 3-stop radial gradient (or `MultiEffect` shadow where GPU; Canvas
   fallback on software).
2. Skirt: circle 72 dia, linear gradient `#3a3c40` top to `#121315` bottom;
   knurl = Canvas, 48 short radial strokes `#00000055` at the skirt rim.
3. Body: circle 56 dia, radial gradient from `#34363a` (upper-left 30 %,30 %)
   to `#1b1c1e`; 1 px rim `#4a4d52` at the top half.
4. Cap: circle 40 dia, flat `#202124`, concentric Canvas rings (2) at 8 %
   white, specular arc (Canvas, 70 degrees, `#ffffff` 18 %) at the upper left.
5. Pointer: rounded `Rectangle` 4 x 16 px, `pointer`, from the cap edge
   inward, rotated about the knob centre; 1 px `#00000060` shadow.
6. Scale ring (on the panel, radius 44 from the knob centre): Canvas, 270 degree
   sweep from -135 to +135 degrees (7 o'clock to 5 o'clock); 11 ticks (major
   every 2, 10 px long, minor 6 px, 1 px `inkSoft`); numerals 8 px `ink` at
   radius 56.

Scales and values:
- PEAK REDUCTION numerals `0 2 4 6 8 10`, which is 0..100 % (value text shows
  the %, e.g. `70 %`; default 70 % points at 7).
- GAIN numerals in dB: `-12 0 10 20 30 40`; the 0 dB tick is longer. Range is
  -12..+40 dB, so 0 dB is 23 % of the sweep (about -80 degrees); the default
  pointer sits there. A soft 1.5 degree detent at 0 dB when dragging (Shift =
  fine, double-click = default).
- Drag: vertical, 200 px per full range, Shift 1000 px, wheel 1 %, arrow keys
  1 % (Shift 0.1 %, PageUp/Down 10 %), Home/End min/max.

## 4. VU meter

Window 150 x 92 inside a recessed bezel 162 x 104 (radius 4).
- Bezel: 6 px `Rectangle`, vertical gradient `#8c8f93` to `#d4d6d8`
  (inverted light: top inner edge dark, bottom lit); inner 1 px `#00000070`.
- Scale face: rectangle with radial gradient centred at (50 %, 120 %) of the
  window, `scaleWarmHi` to `scaleWarmLo`, plus a 4-stop darkening vignette at
  the corners (`#00000030`). Backlight breathes with the lamp (below), 0.9 to
  1.0 opacity, never flickers.
- Arc: Canvas, pivot at (75, 128) in window coords, radius 100, sweep -40 to
  +40 degrees. Scale printed `scaleInk`: `-20 -10 -7 -5 -3 0` black, then
  `+1 +2 +3` in `#b3260f` (the right arc as a thick red band 3 px, from 0
  to +3). Major ticks 8 px, minor 4 px, 1 px. Labels 7 px. Caption `VU` at
  (75, 70). A small `GR` / `OUT` caption (8 px) at the bottom right toggles
  with METER.
- Needle: Canvas line 1.5 px `scaleInk`, length 92, from the pivot, with a
  short 14 px counterweight tail; 1 px soft shadow offset (2,2) at 20 %. The
  pivot cover is a 10 dia circle clipped by the bezel bottom.
- Glass: top gloss `Rectangle` over the whole window, gradient `#ffffff` 38 %
  at the top edge to 0 % by 45 % of the height, plus a thin diagonal streak
  (`Shape`, polygon) at 10 % opacity. Does not move with the needle.
- Behaviour (driven by `face` meter values; the UI never computes DSP):
  - GR mode: the meter shows gain reduction. The needle rests at 0 (right
    end of the black scale, labelled `0`) with no reduction and moves LEFT as
    reduction grows, 0 to -20 dB over the arc, labelled in dB of reduction.
  - OUT mode: output level in VU against +4 dBu = 0 VU at -18 dBFS (the
    engine's reference; the engineer reads it from the existing meter
    `kMeterOut`). Needle moves right with level.
  - Ballistics: critically-damped second order, 300 ms to 99 % of final
    value from a step, about 1 % overshoot (a VU meter). Implement as two
    one-pole smoothers in series on the UI side, updated per frame from
    the meter value (no parameter, no audio-thread work).
  - Peak hold: none. Bypassed or no signal: needle at rest and the face dims
    to 60 % opacity.

## 5. Toggles (MODE, METER, HP SC)

Primitives: hex nut `Shape` 22 dia (`#b5b8bb` to `#8d9093` gradient, 1 px
`#00000050`), round bushing 14 dia (radial gradient silver), lever
`Rectangle` 7 x 20 px, radius 3.5, gradient `#e8eaec` to `#9a9da1` across the
width, with a 8 dia tip ball. Lever rotates +/- 28 degrees about the bushing
centre (up/down), 80 ms ease-out. Soft shadow under the lever (offset 2, 3 px).
Click toggles; drag past the middle switches; Space/Enter toggles when
focused; wheel steps. Labels as in section 2.

## 6. Pilot lamp

Bezel ring 24 dia (silver gradient), lens 16 dia: radial gradient
`redLampOn` (centre) to `#a8160c` (edge) at full power; `redLampOff` when
bypassed. Glow: a second circle 36 dia, `redLampOn` at 0 to 35 % opacity,
blurred. Brightness: off when bypassed; on = 80 % at no reduction, rising
smoothly (same smoothers as the needle) to 100 % at 10 dB of gain reduction,
so the lamp glows with the reduction like the cell's lamp. It never flickers
or blinks. Click on the lamp toggles bypass (the host insert bypass), as an
alternate to the plugin header.

## 7. Logo mark (original)

Round badge 46 dia, no text from any real brand. Monogram: a ring (2 px
`ink`, 42 dia) with the letters `AS` set in `Theme.fontFamily` bold 17 px,
centred; a horizontal line 28 px long beneath the letters (a stylised
"level") 1.5 px, and a small filled dot (4 px) centred above. Fill: the
brushed silver with a 1 px `#ffffff` 60 % highlight arc on the upper-left and
a 1 px dark arc lower-right (engraved, flat). Decorative only; no pointer
events, hidden from accessibility.

## 8. Mapping control -> parameter

| Control | Parameter id | Range | Default | Taper | Display | Status |
|---|---|---|---|---|---|---|
| GAIN knob | `gain` | -12 to +40 dB | 0 dB | linear in dB | `%+.1f dB` | existing |
| PEAK REDUCTION knob | `peak_reduction` | 0 to 100 % | 70 % | linear control, DSP applies the audio law | `%.0f %%` | existing |
| MODE toggle | `mode` | 0 compress, 1 limit | compress | stepped | `COMPRESS` / `LIMIT` | existing |
| HP SC toggle | `sc_hp` | 0 off, 1 on (150 Hz high-pass in the side chain) | off | stepped | `OFF` / `150 Hz` | NEW |
| METER toggle | `meter_mode` | 0 GR, 1 OUT | GR | stepped | `GR` / `OUT` | NEW (state of the view; saved with the plugin state, does not touch the audio) |
| Pilot lamp / power | `bypass` (kBypassParam) | off, on | on | stepped | `ON` / `BYPASSED` | existing |
| Needle | meter GR (`kMeterGr`), OUT (`kMeterOut`) | -20..0 dB GR; VU | - | - | `GR -4.2 dB` / `OUT -1.3 VU` | existing |

Not on the panel (kept for the circuit; drawn in a collapsible "service"
strip below the panel, 40 px high, same tokens): `emphasis` (side-chain
emphasis, knob), `link`, `mix`, `external_sc`, `quality`. The `sc_hp` toggle
is the fixed 150 Hz option; `emphasis` stays the variable one. Open question
for the dsp-engineer: if `sc_hp` and `emphasis` duplicate the C6 high-pass in
the model, one of them drives it and the other is hidden.

## 9. States and accessibility

- Hover: knob rim `#6a6d72`, scale numerals `ink` to `#000000`; toggle bushing
  brightens 8 %. Cursor `PointingHand`.
- Active (dragging): knob skirt shadow offset 1 px, pointer `#ffffff`, value
  tooltip above the knob (value text, 11 px on `#101113` 90 %, radius 3).
- Focus: 2 px `focus` ring, offset 3 px, around the knob/toggle/lamp (not the
  bezel); Tab order: MODE, METER, GAIN, PEAK REDUCTION, HP SC, lamp.
- Disabled (host does not allow, or `face` not bound): controls 45 % opacity,
  no hover, tooltips off.
- Bypassed: lamp off, meter face 60 %, needle at rest; controls stay live.
- Accessibility: each control sets `Accessible.role` (Slider for knobs,
  CheckBox/Button for toggles), `Accessible.name` (our label), and
  `Accessible.description`/value text as in the display column
  (`GAIN, +6.0 dB`, `MODE, LIMIT`). Needle: `Accessible.role: ProgressBar`,
  name `Gain reduction` / `Output level`, value text `-4.2 dB`. Contrast:
  `ink` on silver is 9:1; the 7 px captions are decorative duplicates of the
  value text.
- Themes: classic = this spec. Modern = same layout, panel `#2b2d31` to
  `#222428`, lettering `#d7d9dc`, knobs `#e6e8ea` body with a `#1b1c1e`
  pointer, meter backlight cooler `#ffe3a8` to `#f0a03a`; the toggle
  levers stay silver.

## 10. Resizing

Design size 900 x 166; the plugin window scales the whole panel uniformly
(`scale = min(w/900, h/166)`, `transformOrigin: TopLeft`), integer-pixel
snapping of the panel origin, never a stretch. Minimum 0.6 (540 px; the
7-px captions hide below 0.8 and the numerals stay). Maximum 2.0. The
service strip is not scaled with the panel: it is a regular row below, full
window width, laid out by the plugin window. Brushed texture is baked once at
the panel's design size and scaled; it must be checked at 0.6 and 2.0 for
moire (unverified).

## 11. What the engineers must build

- ui-engineer: `FaceplateOpto.qml` and a catalog entry for `opto`
  (`ui/qt/src/scenes/faceplate_catalog.h`) with `covered` = `peak_reduction`,
  `gain`, `mode`, `sc_hp`, `meter_mode`, and the service strip; VU needle
  ballistics; the monogram; a screenshot scene. A screenshot is not committed.
- dsp-engineer: params `sc_hp` and `meter_mode` in `kParams` + `kHints`; a
  decision on `sc_hp` vs `emphasis`; the VU reference level for OUT mode; GR
  meter ranges. Gain range change is optional (a 0..+40 dB range would match a
  hardware 0-10 knob; this spec keeps -12..+40).

Unverified: fonts and the 7-px legibility at 1x, DPI behaviour, GPU cost of
the shadows/blur on the software scene graph, and every px position (laid out
on a grid from the reference's proportions, not rendered).
