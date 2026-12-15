# AS Guitar Layer window (design spec)

ADR-0381, plan `planning/plans/native-guitar-layer.md` §2. An analysis tool in
the family of Guitar Rebuild and the vocal pitch editor, not a plugin
faceplate: it opens over the mixer from a strip's insert menu ("Guitar
Layer..."), on a guitar track or bus. Own look, own names; no brand, logo or
artist anywhere (`.claude/rules/design-faceplates.md`). The shape panel takes
its mood from a clean studio DI box with a rack of trim knobs: dark warm
grey, cream legends, one amber accent for the fizz line.

## 1. Layout

```
+-------------------------------------------------------------------------+
| AS Guitar Layer - <source>                                      [Close] |
+-------------------------------------------------------------------------+
| NOTE LANE                                          | SHAPE              |
|  pitch axis (semitones, C2..C7, names E2, A2 ...)  |  Level    (knob)   |
|  guitar waveform behind, 40 % opacity              |  Low Cut  (knob)   |
|  notes as bars: opacity = confidence               |  Presence (knob)   |
|  palm mute: diagonal hatch                         |  Air      (knob)   |
|  muted: outline only, grey                         |  Pluck    (knob)   |
|  selected: amber border                            |  Decay    (knob)   |
|  playhead line during audition                     |  Threshold (slider)|
|                                                    |  Fizz tol. (slider)|
|                                                    |  Reference [Pick]  |
|                                                    |  Fizz meter 5-9k   |
+-------------------------------------------------------------------------+
| [Analyze] [Audition: Layer | Under] [Render]   progress bar   notice    |
+-------------------------------------------------------------------------+
```

Minimum size 960 x 560; the note lane takes the free width. Theme tokens
only (`Theme.*`), no hard-coded colours except the amber accent
`#E0A040` and the hatch at 45 degrees, 6 px pitch.

## 2. Note lane

- Horizontal: time, zoom with Ctrl+wheel (1 s to whole file in view),
  scroll with wheel. Vertical: one row per semitone, 14 px, C rows ruled.
- A note is a rounded bar from start to end on its root's row; extra voices
  of a chord are thinner bars (60 % height) on their rows, joined by a 1 px
  stem. Opacity 0.35 + 0.65 x confidence.
- Click selects; Shift+click extends; drag on empty space rubber-bands.
- Drag a bar's left or right edge (6 px hot zone) to move start or end;
  snaps to 1 ms, never past a neighbour's start. Marks the note edited.
- Status line under the lane: count of notes, sounding, muted, low
  confidence.

## 3. Shape panel controls

| Control | Range | Default | Step | Meaning |
|---|---|---|---|---|
| Level | -40 .. 0 dB | -12 dB | 0.5 dB | layer level under the guitar |
| Low Cut | 20 .. 1000 Hz | 250 Hz | log | high-pass on the layer |
| Presence | -12 .. +12 dB | 0 dB | 0.5 dB | offset on the 2-5 kHz target |
| Air | -12 .. +12 dB | 0 dB | 0.5 dB | offset on the >5 kHz target |
| Pluck | 0 .. 100 % | 50 % | 1 % | dark (mid string) .. bright (bridge) |
| Decay | 0 .. 100 % | 50 % | 1 % | short .. long ring |
| Threshold | 0 .. 1 | 0.60 | 0.05 | notes under it are muted (unless edited) |
| Fizz tolerance | 0.25 .. 6 dB | 1.0 dB | 0.25 dB | 5-9 kHz ceiling over the target |
| Reference | file picker | none | - | brightness target; none: +2 dB presence, +1 dB air over the guitar |

Fizz meter: a horizontal bar of the layer's 5-9 kHz level after shaping,
with the target as a cream tick and target + tolerance as the amber line;
the render's limiter keeps the bar left of the amber line.

Every knob: double-click resets to default; the value is shown under it
in the unit of the table.

## 4. Footer and states

| State | Analyze | Audition | Render | Message |
|---|---|---|---|---|
| Empty | on | off | off | "Analyze the guitar to find its notes." |
| Analyzing | becomes Stop | off | off | progress: Bouncing, Finding notes |
| Reviewed | on | on | on when a note sounds | counts |
| No notes | on | off | off | "No notes found: the track is silent or too noisy." (held notice) |
| Rendering | off | off | becomes Stop | progress |
| Rendered | on | on | on (re-render) | "Placed on <source> Layer. Undo removes it." |
| Failed | on | as before | as before | held notice with the analyser's reason |

A refusal the operator must see is a held notice (dismiss button), never the
2.5 s status line. Opening the window starts fresh, or from the sidecar
when the strip already has a "<source> Layer" render.

## 5. Keyboard

| Key | Action |
|---|---|
| M | mute / unmute the selected notes |
| Delete, Backspace | delete the selected notes |
| Up / Down | selected notes one semitone up / down |
| Space | audition start / stop |
| Ctrl+A | select all notes |
| Escape | clear selection; closes the window when nothing is selected |

## 6. Audition

Audition renders the visible range offline (the same synth as Render, no
file kept) and plays it through the shell's preview player: "Layer" alone,
or "Under" the guitar bounce at the chosen level. Never a live voice on the
audio thread.

## 7. Words

English and Portuguese, in the window's text table: title "AS Guitar Layer",
buttons Analyze / Analisar, Stop / Parar, Audition / Ouvir, Render /
Renderizar, Layer / Camada, Under / Sob a guitarra.
