# Plan: native.console_channel - AS Console EQ and AS Channel

Status: draft (design only; architect sections and sign-off pending)
Written by: visual-designer, 2026-12-27
Mockup: `docs/design/console-channel/console-channel.html` (static SVG, classic
and modern themes, 1x, 1280x720). Original vector drawing, GPL-3.0-or-later;
Inter (OFL 1.1) is referenced, not embedded. Facts: section 8 of the 2026-12-27
reference gear note. Items marked (U) are not in that note.

## 1. Goal
Two console units that read as the hardware type: **AS Console EQ** (vertical
three-band module) and **AS Channel** (large-format strip: filters, 4-band EQ,
compressor, gate/expander, order switch). Each shows on the mixer as a slot, a
compact view in the strip, and the full faceplate in the insert panel.

## 2. Geometry (px at 1x)
Insert panel at 1280x720 leaves about 868x556 for a faceplate (U: measure).
Faceplates get their own design size; scale = min(1, w/dw, h/dh).

| Unit | Design size | Layout (x ranges) |
|---|---|---|
| Console EQ module | 330x544 | rows: name 0-38, drive 38-112, high 112-226, mid 226-340, low 340-454, HPF + HP Q + buttons 454-544. Band row: concentric at x 96, Q 32 px at x 214, BELL 44x26 at x 262 |
| Console EQ response drawer | 420x544, 12 px right of module | curve 392x268, four readouts, IN/OUT ladders, output knob. CURVE button hides it (module alone) |
| AS Channel | 868x544 | header 0-38 (chain display, IN); A 0-140 input, HP, HP Q, LP, LP Q, feed, order; B 140-500 EQ (curve 342x76, rows HF, HMF, LMF, LF at 98 px); C 500-780 comp (38-282), gate (282-536); D 780-868 meters, output |

Knobs: 46-50 px (main), 40 px (secondary), 32-34 px (Q, HPF). Concentric
knob: outer ring 80 px = stepped frequency, inner 46 px = gain; the ring (17 px)
also takes clicks on its printed values (hit boxes 24x16) and the wheel.
Buttons at least 34x22 drawn, hit area at least 34x24. LED ladders: 7 px
segments, 2 px gap.

## 3. Controls: AS Console EQ (`org.sonora.console_eq`)
| Control | param id | Range / steps | Default | Unit | Taper | px | Token |
|---|---|---|---|---|---|---|---|
| Drive (input, transformer) | `drive` | -20 to +10 | 0 | dB | linear | 48 | cap-drive |
| High frequency | `high_freq` | 8000, 10000, 12000, 16000 | 12000 | Hz | stepped | 80 ring | ring |
| High Q | `high_q` | 0.5 to 2.5 | 0.71 | Q | log | 32 | cap-grey |
| High bell | `high_bell` | shelf/bell | shelf | - | stepped | 44x26 | btn |
| High gain | `high_gain` | -16 to +16 | 0 | dB | linear | 46 | cap-grey |
| Mid frequency | `mid_freq` | OFF, 360, 700, 1600, 3200, 4800, 7200 | OFF | Hz | stepped | 80 ring | ring |
| Mid gain | `mid_gain` | -18 to +18 (U) | 0 | dB | linear | 46 | cap-grey |
| Mid Q | `mid_q` | 0.5 to 2.5 | 0.9 (U: match the unit's fixed width) | Q | log | 32 | cap-grey |
| Low Q | `low_q` | 0.5 to 2.5 | 0.71 | Q | log | 32 | cap-grey |
| Low bell | `low_bell` | shelf/bell | shelf | - | stepped | 44x26 | btn |
| Low frequency | `low_freq` | OFF, 35, 60, 110, 220 | OFF | Hz | stepped | 80 ring | ring |
| Low gain | `low_gain` | -16 to +16 | 0 | dB | linear | 46 | cap-grey |
| High pass, 18 dB/oct | `hpf_freq` | OFF, 50, 80, 160, 300 | OFF | Hz | stepped | 34 | cap-hpf |
| High pass Q | `hpf_q` | 0.5 to 2.5 | 1.0 (flat Butterworth 18 dB/oct) | Q | log | 28 | cap-hpf |
| EQ in | `eq_in` | off/on | on | - | stepped | 40x26 | btn, led-amber |
| Phase | `phase` | off/on | off | - | stepped | 38x26 | btn, led-amber |
| IN (unit) | `bypass` (insert bypass) | off/on | in | - | stepped | 38x26 | btn, led-red |
| Output | `output` | -18 to +18 | 0 | dB | linear | 40 | cap-grey |

## 4. Controls: AS Channel (`org.sonora.channel`)
| Control | param id | Range / steps | Default | Unit | Taper | px | Token |
|---|---|---|---|---|---|---|---|
| Input trim | `input` | -20 to +20 (U) | 0 | dB | linear | 50 | cap-white |
| Phase | `phase` | off/on | off | - | stepped | 48x24 | btn |
| High pass, 12 dB/oct | `hpf_freq` | off, 20 to 500 | off | Hz | log | 40 | cap-filter |
| High pass Q | `hpf_q` | 0.5 to 3 | 0.71 (flat) | Q | log | 28 | cap-filter |
| Low pass, 12 dB/oct | `lpf_freq` | 3000 to 16000, off | off | Hz | log | 40 | cap-filter |
| Low pass Q | `lpf_q` | 0.5 to 3 | 0.71 (flat) | Q | log | 28 | cap-filter |
| Filters feed | `filter_pos` | PATH, EQ, KEY (before EQ / in EQ / dynamics side-chain) | PATH | - | stepped | 34x24 each | btn |
| Order | `order` | DYN>EQ, EQ>DYN | DYN>EQ | - | stepped | 51x24 each | btn |
| EQ type | `eq_type` | A: +/-15 dB, Q 0.5-2.5; B: +/-18 dB, Q 0.5-4 (pairing is ours) | A | - | stepped | 48x20 each | btn |
| EQ in | `eq_in` | off/on | on | - | stepped | 34x22 | btn |
| HF / HMF / LMF / LF gain | `hf_gain` `hmf_gain` `lmf_gain` `lf_gain` | per eq_type | 0 | dB | linear | 44 | cap-hf/hmf/lmf/lf |
| HF frequency | `hf_freq` | 1500 to 16000 | 8000 | Hz | log | 44 | cap-hf |
| HMF frequency | `hmf_freq` | 600 to 7000 | 3000 | Hz | log | 44 | cap-hmf |
| LMF frequency | `lmf_freq` | 200 to 2500 | 600 | Hz | log | 44 | cap-lmf |
| LF frequency | `lf_freq` | 30 to 450 | 100 | Hz | log | 44 | cap-lf |
| HMF / LMF Q | `hmf_q` `lmf_q` | per eq_type | 1.0 | Q | log | 34 | cap-hmf/lmf |
| HF / LF Q | `hf_q` `lf_q` | per eq_type | 0.71 | Q | log | 34 | cap-hf/lf |
| HF / LF bell | `hf_bell` `lf_bell` | shelf/bell | shelf | - | stepped | 40x24 | btn |
| Comp in | `comp_in` | off/on | off | - | stepped | 34x22 | btn |
| Ratio | `comp_ratio` | 1 to 100 (100 shown as inf, a limiter) | 2 | :1 | log | 46 | cap-white |
| Threshold (printed reversed) | `comp_threshold` | -40 to 0 (U) | 0 | dBFS | linear | 46 | cap-white |
| Release | `comp_release` | 0.1 to 4 | 0.4 | s | log | 46 | cap-white |
| Fast attack | `comp_fast` | off: 30 ms, on: 3 ms per 20 dB | off | - | stepped | 56x26 | btn |
| Knee | `comp_soft` | hard/soft | soft | - | stepped | 56x26 | btn |
| Release law | `comp_lin_release` | log/linear | log | - | stepped | 56x26 | btn |
| Make-up | `comp_makeup` | 0 to +24 | 0 | dB | linear | 40 | cap-white |
| Mix | `comp_mix` | 0 to 100 | 100 | % | linear | 40 | cap-white |
| Link (comp and gate) | `link` | off/on | on | - | stepped | 48x26 | btn |
| Gate in | `gate_in` | off/on | off | - | stepped | 34x22 | btn |
| Gate threshold | `gate_threshold` | -60 to 0 (U) | -40 | dBFS | linear | 46 | cap-gate |
| Range | `gate_range` | 0 to 40 | 40 | dB | linear | 46 | cap-gate |
| Release | `gate_release` | 0.1 to 4 | 0.4 | s | log | 46 | cap-gate |
| Mode | `gate_mode` | GATE, EXPAND | EXPAND | - | stepped | 56x24 each | btn |
| Fast attack | `gate_fast` | off: 1.5 ms, on: 0.1 ms | off | - | stepped | 56x24 | btn |
| Hold | `gate_hold` | 0 to 2 | 0.02 | s | linear | 40 | cap-gate |
| Hysteresis | `gate_hysteresis` | 0 to 20 | 4 | dB | linear | 40 | cap-gate |
| External key / listen | `external_sc`, `listen` | off/on | off | - | stepped | 48x24 | btn |
| Output | `output` | -20 to +20 (U) | 0 | dB | linear | 48 | cap-white |
| IN (unit) | insert bypass | | in | | | 44x24 | led-red |

Meters: AS Channel `gain_reduction` (comp, 0-20 dB, 20 LEDs, falls from top),
`gate_gr` (0-40 dB), input and output level. Console EQ: input, output.
Curve: `response` for both (band markers drawn by the editor).

### What Q does (owner, 2026-12-27; beyond the original hardware)
Printed reversed (clockwise is wider) on the EQ bands; printed low to high on
the Channel HP/LP.

| Filter | Q means | Default sound |
|---|---|---|
| Bell (mids; high/low with BELL on) | width: low Q wide, high Q narrow; gain at the centre unchanged | classic width |
| Shelf (high/low, BELL off) | shelf resonance (second-order shelf): above 0.71 a bump toward the corner on the boosted side and a dip on the other; below 0.71 a gentler slope. The frequency stays the half-gain point | 0.71: plain shelf, no bump |
| HP / LP | height of the bump at the corner; 0.71 (18 dB/oct: 1.0 on the second-order section, plus one first-order) is flat, lower is softer | flat |

A band at 0 dB is flat whatever its Q; a filter at OFF ignores Q. The curve
windows, full and compact, are computed from the same coefficients as the audio
(`response` curve), so every Q change redraws them; readouts show Q.

## 5. Colour tokens
| Token | classic | modern |
|---|---|---|
| ceq-top / ceq-bot | #63757f / #4a5a64 | #232b33 / #1b2229 |
| chn-top / chn-bot | #55585c / #424548 | #22262c / #1a1d22 |
| ink / accent | #f1efe6 / #ffd34d | #e8ebef / #3fc1b0 |
| cap-drive / cap-grey / cap-hpf | #a52a2a / #a9b0b3 / #3f6f9f | #c24a4a / #6f7a84 / #4a86c4 |
| cap-white / cap-filter / cap-gate | #d9d7cf / #8d8a80 / #5f8f6a | #8b939c / #6c737b / #4f8f70 |
| cap-hf / hmf / lmf / lf | #b3362f / #3c8a50 / #33689f / #6b4a3a | #c95750 / #4aa567 / #4a83c4 / #9a7260 |
| screen / curve | #10161a / #f2c25a | #0c0e11 / #3fc1b0 |
| led-green / amber / red | #3dd68c / #f2b33d / #f0524f | same |

Finish: `grain` (FacePanel), slotted screws, no rack ears.

## 6. States
| State | Look |
|---|---|
| Unit bypassed | IN lamp dark, ladders empty, curve drawn flat and dimmed |
| Section off (EQ, comp, gate) | its lamp dark, its ladder empty, its chip dim, chain pill struck at 45 % opacity; knobs stay usable |
| Order / filters feed changed | header chain redraws (KEY: FILTER pill moves to a side-chain tag) |
| Stepped value OFF | pointer on OFF; no gain change from that band |
| Hover / drag | value tooltip (Knob.qml plain mode); Alt-click default, Ctrl fine, double-click types |
| No meter frames | ladders dark with "no data"; never a zero reading |
| Faulted / missing | generic panel, as today |

## 7. On the mixer
- **Slot**: name "AS Channel" plus four dots (filter, EQ, comp, gate; lit =
  in) and a 2 px GR bar. Console EQ: name plus GR-less slot.
- **Compact view** (Mix view option "Channel view", off by default; regular and
  wide strips, 88x98, above the inserts; one per strip, the first of these two
  units in the chain): 82x34 curve; Channel: FLT/EQ/CMP/GTE chips (click
  toggles the section), GR bar, order text; Console EQ: four band values. Click
  elsewhere opens the full view. Narrow 64 px strips keep the slot only.
- It takes 104 px; the inserts frame scrolls first, the fader floor stays.
- **Full view**: insert panel, Faceplate / Controls, as today; Float works.

## 7a. No overlapping or clipped text (owner condition of approval)
Rule: no text overlaps another text, crosses a knob, tick, rule, ladder, curve
or button edge, or is clipped, at the minimum window (1280x720), in both themes,
in every state, and with the fallback fonts (DejaVu Sans is the widest tried).
- Scale numbers sit at knob radius + 8 px (concentric ring: 48 px), anchored
  away from the knob: left-aligned right of it, right-aligned left of it,
  centred above and below. Ladder numbers sit right of their ladder.
- A text that does not fit is re-laid out; never shrunk below 7.5 px or elided
  on a faceplate. Track and plug-in names on strips may elide.

UI test (`ui_faceplate_text_layout`, label `ui`): for each faceplate and compact
view, at 1280x720, per theme, per font (default and forced DejaVu Sans), and per
state of section 6 plus longest values (every stepped position, min and max,
order both ways, "no data"): walk the visible `Text` items, map their ink
rectangle (`TextMetrics.tightBoundingRect`, `mapToItem`) to the window, and
require (a) no two intersect with less than 1 px between them, (b) none
intersects a registered obstacle (knob circle plus ticks, button and ladder
rectangles, rules, curve polyline) unless that item is its own background and
contains it whole, (c) each is inside its panel and the window, and
`truncated` is false on faceplate text. Failure prints both item names.
The mockup was measured the same way in headless Chrome: 0 findings for
classic and modern with Noto Sans (the default here), DejaVu Sans and
Liberation Sans.

## 8. What the engineers build
ui-engineer:
1. `FaceplateView`: design width and height per kind (today 900 wide, scaled by
   width only) and `min(w/dw, h/dh)`; panel centres a narrow unit.
2. New parts: `FaceDualKnob`, `FaceLadder`, `FaceLitButton`, `FaceChain`.
3. `FaceplateConsoleEq.qml`, `FaceplateChannel.qml` (split per column to stay
   under 500 lines), response drawer on the existing curve view.
4. `StripChannelView.qml` in `StripSections`, Mix view option, slot dots.
5. Theme tokens of section 5.

dsp-engineer:
1. Two processors reusing eq, compressor, gate and transformer stages; ids and
   ranges above, every Q with the meaning in section 4 (20 ms smoothing, no
   zipper on a Q sweep; `response` includes Q); confirm every (U), the eq_type pairing and the ratio top.
2. New `gate_gr` meter; stepped frequency params as `Unit::Choice`; 20 ms
   smoothing, click-free switching of order, filters feed and sections.
3. CPU class per ADR-0011 3.5 (Console EQ transformer oversampled: eco mode if
   over).

Contract (architect first): the compact view and slot dots need curve, meters
and section states for every visible strip, not only the open panel (U: whether
today's telemetry can do that). If it needs a protocol change, ship the full
view first and draw the compact view from parameter values only.

Acceptance: every param above exists with that range (descriptor test); both
faceplates fit 1280x720 with no scroll (UI layout test); each control moves its
param.

Unverified: DPI above 100 %, font metrics with DejaVu fallback, GPU cost of the
ladders and finish, 9 px legends at scales below 1.

## 9. Layout direction for the other units (not specified yet)
All: own design size up to 868x544, same parts as above.

| Unit | Direction |
|---|---|
| AS Drum Trigger | 3U-plus screen unit: waveform with hit markers and a threshold line on top; lanes Kick, Snare, Tom with layered sample slots, blend, velocity curve, MIDI out. A sample picker: load a song, it proposes clean kick and snare hits to keep (owner idea) |
| AS Micro Pitch | 1U dark rack: two mirrored voices (cents, delay, level), centre width and mix, two small amber readouts |
| AS Resonance | Modern, screen-led: full-width spectrum with live reduction, five draggable nodes, two large knobs (depth, sharpness), delta listen |
| AS Stepped EQ | Narrow vertical module like Console EQ: four concentric frequency/gain controls, bell/shelf switches on the outer bands; same `FaceDualKnob` |
| AS Punch | 1U black rack: four large white knobs (input, attack, release, output), ratio buttons with lamps, LED GR row, distortion buttons |
| AS Air | 2U: six vertical columns of one knob each, the high shelf set apart with a frequency selector |
| AS Exciter | 1U: two halves (low, high), tune and drive knobs, mix, harmonic lamp |
| AS Spring | 2U with a window showing the springs, decay, tone, drive; "drip" lamp |
| AS Rotary | Wood-toned panel: slow/brake/fast lever, horn and drum indicators turning at their speeds, mic distance and balance |
| AS Filter | Ladder-synth panel: big cutoff, resonance, envelope amount, 2/4 pole switch, ADSR row |
| AS Vocal Rider | A tall motor-style fader that shows the ride, range brackets, target line, gain history strip, write-automation button |
