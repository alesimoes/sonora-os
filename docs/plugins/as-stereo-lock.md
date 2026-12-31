# AS Stereo Lock - faceplate spec

Slice B (designer part) of `planning/plans/as-stereo-lock.md`. Plugin id `stereo_lock`
(never changes with the name). Display name `AS Stereo Lock`, panel line `STEREO LOCK`.
Mockup: `docs/images/as-stereo-lock-mockup.svg` (original vector written for this spec, project
licence GPL-3.0-or-later; a layout guide, not a render of the editor; no screenshots are committed).
No brand, logo, model number or artist name anywhere; the only printed text is the legends below.

## v2 (2026-12-27, ADR-0388): what the panel is now

This section wins over the ones below it, which describe the first panel and
stay for the look, the colours and the interaction rules.

- 900 x 415 (5U); the drawing is 1200 x 532 at 3/4.
- Top row: name, BYPASS, MIX, OUTPUT, STRENGTH, IGNORE BELOW (`threshold`), LISTEN TIME (`window`),
  MONITOR (`monitor`: STEREO, MID, SIDE, REMOVED).
- The ribbon with its five markers, unchanged.
- Six strips: name and range, SOLO, and four meters: balance, correlation, width (sides over middle,
  -30 to +6 dB) and compression (0 to 12 dB, middle above, sides below). A click selects the band.
- The selected band's controls, in signal order: CENTRE (switch, DEPTH, MAX SHIFT), NARROW (KEEP ABOVE,
  DEPTH, MAX CUT), SPEED (ATTACK, RELEASE), COMPRESS (OFF / MID / SIDE / BOTH, THRESHOLD, RATIO, ATTACK,
  RELEASE, MAKE-UP). Every knob prints its value with its unit. LINK BANDS moves the same control in all
  six bands, as one undo step.
- An insert on the old law shows the old ATTACK, RELEASE and AMOUNT instead, and CONVERT TO NEW: one undo
  step that copies attack and release to the bands, turns AMOUNT into MAX CUT, sets the depths to 100 %
  (0 % where AMOUNT was 0) and then the law.
- A band nothing works on (centring, narrowing and compression all off) is drawn at 55 %.
- Telemetry: curves `balance` and `width` hold in, out and applied; `correlation` in and out; `reduction`
  mid and side; six points a series (`stereo_lock_layout.h`).

What the narrowing does, measured by `dsp_stereo_lock_v2` (written, not yet run): DEPTH 25, 50, 75 and
100 % give that share, in dB, of the narrowing the band needs, within 0.3 dB.

## Look

A rack panel in the Bass Mono / Imager family, cooler: dark slate, cream legends, teal pointers
(a second accent, amber `sl.target`, is used only for the correlation target tick).

- Size at 1x: 1200 x 400 px, scales uniformly. The panel is 4U, at the owner's request
  (2026-12-19), not the 2U of the plan: six strips with four controls and two meters do not fit 2U. It is a tall panel (3:1;
  the editor draws it 900 x 332, the rack framework's 4U). The
  editor may shrink the strips to a minimum of 150 px wide (width 1000) before it scales the whole
  panel. Minimum hit target 24 px.
- Rack ears 32 px each side with two 12 px screw heads each (decoration).
- Brushed finish: vertical 1 px streaks, 3 % noise, vector only (no bitmap).

## Colour tokens (hex = classic; modern in the second column)

| token | classic | modern | use |
|---|---|---|---|
| `sl.panel` | #2f3a40 -> #232c31 | #23292e -> #1a1f23 | panel body (vertical gradient) |
| `sl.panel.edge` | #171d21 | #101316 | ears, bevel |
| `sl.strip` | #1b2328 | #14191d | band strip background |
| `sl.legend` | #efe6c8 | #e8e3d4 | legends, readouts, name |
| `sl.legend.dim` | #b3ab92 | #9a968a | secondary legends, ticks, ranges |
| `sl.knob` | #171b1e | #101215 | knob / switch body |
| `sl.pointer` | #3fd0c4 | #3fd0c4 | pointers, lamp lit, markers, meter fill |
| `sl.pointer.off` | #2a4a47 | #243a38 | lamp unlit |
| `sl.window` | #10161a | #0b0f12 | axis ribbon, meter troughs |
| `sl.window.grid` | #27323a | #1f282e | grid, trough border |
| `sl.target` | #ffd36b | #ffd36b | correlation target tick |
| `sl.marker.hot` | #7ff0e6 | #7ff0e6 | crossover marker hover / drag |

Theme is switched by token only; geometry is identical.

## Layout (1x, origin top-left)

| zone | x range | y range | note |
|---|---|---|---|
| left / right ear | 0-32 / 1168-1200 | 0-400 | |
| name plate | 48-220 | 14-56 | "AS Stereo Lock" 16 px bold, "STEREO LOCK" 10 px |
| BYPASS (IN switch) + lamp | 236-308 | 26-60 | legend under at y 76 |
| MIX / OUTPUT | cx 372 / 452 | cy 38 | 40 px knobs, legends y 76 |
| SPEED group frame | 520-1156 | 10-82 | label "SPEED"; knobs 36 px at cx 600 ATTACK, 740 RELEASE, 880 WINDOW, 1020 THRESHOLD |
| frequency axis ribbon | 40-1160 | 90-122 | log 20 Hz-20 kHz, x = 48 + 368 * log10(f/20) |
| fan lines | | 122-144 | marker on the ribbon to the strip boundary, 1 px `sl.pointer` at 60 % |
| band strips (6) | x0 = 48 + 184 * b, width 176 | 144-392 | gap 8 |

The five crossover markers live on the ribbon; the six strips are equal width (a log-width strip
would make band 0-1 unreadably thin). A fan line ties each marker to the gap between two strips, so
the marker position reads as frequency and the strip order as band order. Strip headers print the
band range live from the crossover params ("150-400 Hz"); the name (LOW, LOW MID, MID, UPPER MID,
PRESENCE, AIR) is fixed.

Strip internals (relative to the strip's x0): header y 148-166 (name left, range right, 9 px dim);
BAL switch 60 x 24 at cx x0+44, cy 196; MAX knob 36 px at cx x0+132, cy 196; TARGET 36 px at
cx x0+44, cy 262; AMOUNT 36 px at cx x0+132, cy 262 (legends 10 px bold, 13 px under the knob edge);
balance meter y 312-332; correlation meter y 352-372; scale numbers y 383.

## Control table

Ids are the descriptor's (plan section 5, append-only). The editor binds by the descriptor's key;
the string keys are the dsp-engineer's, this spec uses the ids and constant names only.

| control | param id (constant) | range | default | unit | taper | size px | readout format | colour tokens |
|---|---|---|---|---|---|---|---|---|
| BYPASS | 0 (kBypass) | off/on | off | - | toggle | 72 x 34 switch + 10 px lamp | `ON` / `BYPASSED` | lamp `sl.pointer` lit when processing, else `sl.pointer.off` |
| MIX | 1 (kMix) | 0-100 | 100 | % | linear | 40 knob, 270 deg | `%.0f %%` | knob `sl.knob`, pointer `sl.pointer` |
| OUTPUT | 2 (kOutput) | -12..+12 | 0 | dB | linear dB | 40 knob, 270 deg | `%+.1f dB` (`0.0 dB` at zero) | same |
| THRESHOLD | 3 (kThreshold) | 0-3 | 0.5 | dB | linear | 36 knob, 270 deg | `%.1f dB` | same |
| WINDOW | 4 (kWindow) | 50-500 | 200 | ms | log (norm = ln(v/50)/ln(10)) | 36 knob, 270 deg | `%.0f ms` | same |
| ATTACK | 5 (kAttack) | 5-500 | 80 | ms | log (norm = ln(v/5)/ln(100)) | 36 knob, 270 deg | `%.0f ms` (< 10: `%.1f ms`) | same |
| RELEASE | 6 (kRelease) | 50-5000 | 800 | ms | log (norm = ln(v/50)/ln(100)) | 36 knob, 270 deg | `%.0f ms` (>= 1000: `%.2f s`) | same |
| crossover 1..5 | 7..11 (kXover1..5) | 40-18000, ordered by `order_crossovers` | 150 / 400 / 2000 / 8000 / 12000 | Hz | log (norm = ln(f/40)/ln(450)) | marker 12 x 24 on the ribbon | `%.0f Hz` (< 1000), `%.2f kHz` | `sl.pointer`, hover/drag `sl.marker.hot` |
| BAL (band b) | 12+4b (Balance) | off/on | b0 off, b1-5 on | - | toggle | 60 x 24 | `BAL ON` / `BAL OFF` | lamp as BYPASS |
| MAX (band b) | 13+4b (Max) | 0-6 | 3 / 3 / 3 / 3 / 4 / 6 (b0..b5) | dB | linear | 36 knob, 270 deg | `%.1f dB` | knob |
| TARGET (band b) | 14+4b (Target) | 0-0.95 | 0.80 / 0.65 / 0.50 / 0.50 / 0.50 / 0.50 | corr. coefficient | linear | 36 knob, 270 deg | `%.2f` | knob |
| AMOUNT (band b) | 15+4b (Amount) | 0-100 | 0 / 60 / 0 / 30 / 60 / 60 | % | linear | 36 knob, 270 deg | `%.0f %%` | knob |

Band ids: b0 12-15, b1 16-19, b2 20-23, b3 24-27, b4 28-31, b5 32-35. kParamCount = 36.
Scales printed round the knobs (9 px, numbers only): MIX 0 50 100; OUTPUT -12 0 +12; THRESHOLD 0 1 2 3;
WINDOW 50 100 200 500; ATTACK 5 50 500; RELEASE 50 500 5000; MAX 0 3 6; TARGET 0 0.5 0.95; AMOUNT 0 50 100.
Units are in the readout, not on the scale. Pointer sweep: 270 deg (-135..+135) for every knob, the big ones too (the framework's sweep).

## Meters (read telemetry only, never audio)

Source: the plugin's telemetry, 4 floats per band (plan section 5.8), published as four 6-point curves
(see "Editor as built"). Assumed order, to be
confirmed by the dsp-engineer: `[4b+0]` balance in dB, `[4b+1]` balance out dB, `[4b+2]` correlation in,
`[4b+3]` correlation out, b = 0..5 (24 floats). Balance sign: positive = right louder (as StereoImage).

- Balance bar, 160 x 12 px trough `sl.window`, centre zero line, scale +-6 dB (80 px per side),
  values clamped to the trough. In: 3 px wide `sl.legend` cursor and a `sl.pointer` fill at 45 % from
  centre to cursor. Out: 2 px `sl.pointer` tick, 9 px tall, drawn a little lower. Ticks at -6, -3, 0, +3, +6
  (1 px `sl.window.grid`; only 0 is drawn stronger). Readout above, right-aligned, 9 px:
  `in %+.1f  out %+.1f` (dB). Left label `L-R  dB`.
- Correlation bar, same size, scale -1..+1 (80 px per unit), zero at the centre, fill from zero to the
  cursor. In cursor and out tick as above. The target is a downward triangle (8 x 5 px, `sl.target`) on
  the top edge at the band's TARGET value, moved live with the knob. Readout: `in %.2f  out %.2f`.
  Left label `CORR`; scale numbers `-1  0  +1` under it (8 px dim).
- No reading (band below -90 dBFS on both sides, or no audio yet): the processor publishes the
  sentinel -1000 (`kNoReading`); cursors hidden, readouts `--`. A NaN counts as no reading too.
- Smoothing at UI rate only: one-pole, 100 ms, so cursors move calmly; at most 30 Hz repaint. Not
  smoothed in the processor's sense: the display never feeds back to a parameter.
- While BYPASS is on, the "out" ticks are hidden and the cursors dim (`sl.legend.dim`): the processor
  still reports what it measures at the input.

## States

| state | look |
|---|---|
| normal | as the table |
| hover (knob, switch, marker) | pointer +10 % brightness; marker turns `sl.marker.hot`; value tooltip after 400 ms |
| drag | readout pill 20 px high above the knob (`sl.window` background, `sl.pointer` text); a dragged marker shows its frequency in the pill and its strip headers update live; the fan line is drawn at 100 % |
| focus | 2 px `sl.pointer` ring; arrows step 1 % of the range, shift 0.1 %, PageUp / PageDown 10 % |
| bypass | BYPASS lamp unlit; out ticks hidden, meters dim; all controls stay live |
| band off (BAL off and AMOUNT 0) | strip drawn at 55 % opacity, as band 0 in the mockup; the controls stay live and bring it back at once; the meters keep showing in-values, out ticks hidden (the processor skips the band) |
| BAL off, AMOUNT > 0 | strip normal; the balance meter's out tick is hidden and the BAL lamp is unlit |
| no reading | see Meters |
| disabled | not used |

## Interaction

- Knobs: vertical drag or wheel; shift = fine (x0.1); double-click = default; right-click opens the
  numeric entry. Automation moves the pointer, never the readout.
- Crossover markers: drag horizontally on the ribbon (the whole 24 px marker is the hit target, 24 px
  minimum); the value is quantised to 1 Hz; the neighbour limit comes from `order_crossovers` (a marker
  pushes no other marker; it stops 1/6 octave short of its neighbour, display only, the DSP rule wins).
  Double-click = default, wheel = 1/24 octave, shift = fine. One undo step per drag (begin / end gesture).
- BAL and BYPASS: click toggles. Alt-click on a strip header solos the readout (display only).
- Tab order: BYPASS, MIX, OUTPUT, ATTACK, RELEASE, WINDOW, THRESHOLD, crossover 1..5, then per band
  BAL, MAX, TARGET, AMOUNT, band 0 to 5.

## Accessibility

- Every control has an accessible name and value: "Band 3 target, 0.50" / "Crossover 2, 400 hertz".
  Meters are read-only items with role "level indicator" and the readout text as value.
- State is never colour alone: lamp lit/unlit also changes the legend text in the tooltip, the band-off
  strip also dims, the target is a shape, the out value is a shape and a number.
- Contrast: `sl.legend` on `sl.panel` is above 9:1; `sl.legend.dim` on `sl.strip` above 5:1 (calculated, not
  measured on a screen). Minimum text 8 px (scale numbers only), 9 px legends, 10 px labels.
- Keyboard: everything reachable and steppable (see Interaction); no drag-only function.

## Assets and licences

All vector, drawn in code from the tokens (QPainter); no texture bitmap. The brushed streaks are a
deterministic vector pattern. Font: the Qt default UI sans used by the other faceplates (a system font; no
font file is shipped). No new licence.

## What the ui-engineer builds

1. A dedicated painter or rack variant (the shared rack kinds place neither a frequency ribbon nor the
   per-strip meters): name plate, BYPASS, MIX, OUTPUT, SPEED group, ribbon with five draggable markers
   and fan lines, six strips. Group entry "Modulation" for the insert menu.
2. A band-meter item (own file) that reads the telemetry slot and draws the two bars per band; a fake-feed
   test (values, clamping, no-reading, bypass dim). A marker item (own file) with a drag test.
3. Readout formats, scales and ids exactly as above; help JSON in the shape of `bass_mono.json`.

## Editor as built

Sources: `ui/qt/qml/FaceplateStereoLock.qml` (panel), `FaceStereoLockStrip.qml`, `FaceStereoLockMarker.qml`,
`FaceStereoLockSwitch.qml`; `ui/qt/src/stereo_lock_meter_item.*` (the meter pair, painted from the telemetry floats),
`stereo_lock_layout.*` (the numbers below), `stereo_lock_math.*` (the same numbers for QML).

- The panel is 4U, 900 x 332 (the rack framework's 4U); the 1200 x 400 drawing is scaled to 3/4 (300 high) and centred inside it. The minimum 24 px hit
  target is met by the markers and switches in the drawing's own pixels.
- Telemetry and ids, as the processor's `plugins/native/stereo_lock/src/descriptor.cpp` has them, all kept in
  `stereo_lock_layout.h` only: four curves of six points, one point a band (`balance_in`, `balance_out`, `corr_in`,
  `corr_out`; the telemetry region carries at most 16 meters, so 24 readings cannot be meters); a curve point that is not
  a number, a point at or under -500 (the processor's `kNoReading` sentinel, -1000), or a frame with no curve, is no
  reading. The processor publishes the sentinel below -90 dBFS rather than NaN (the telemetry block would turn a NaN into 0
  and count it rejected), so a silent band shows `--`, not a stale value. Parameter ids: `mix output threshold window attack release
  x1..x5` and `b1..b6` with `_balance _max _target _amount`. Bypass is the insert's own switch.
- Big knobs (MIX, OUTPUT) are 40 px and sweep 270 degrees like the rest of the framework, not 300.
- Only the classic palette is drawn; the faceplate framework has no theme switch yet.
- Fan lines stay as drawn at the 900 px panel width (the scaled drawing is always the same shape).
- Not built: the Alt-click solo of a strip header's readout, and the 400 ms tooltip delay (the framework's own tip, 500 ms, is used).
- The marker's display limit (1/6 octave short of a neighbour) is `stereo_lock_marker_hz`; a gap narrower than 1/3 octave puts the marker midway.

## Unverified

- The mockup renders as valid SVG (checked with rsvg-convert, viewed once); nothing was built or run in Qt.
- Legibility of 8-9 px text at 100 % on low DPI and HiDPI scaling; contrast ratios are computed only.
- Render cost of the brushed pattern plus 12 meter bars at 30 Hz (not measured).
- The 1200 x 400 size inside the host's plugin window.
- Default MAX/TARGET/AMOUNT values are the plan's; their musical fit is QA's (plan section 8).
