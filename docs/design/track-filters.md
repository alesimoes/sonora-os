# Strip filters: HPF / LPF row (ADR-0371)

Our own names only: the row says **HPF** and **LPF** (narrow: **HP**, **LP**).

## Where

- Mix window: every audio track strip, in the top section, under the
  automation mode selector and directly above the inserts. A MIDI or
  instrument strip keeps the row's height empty, so every fader starts at
  the same height; the Master strip has a 36 px spacer for the same reason.
- Edit window: a tall track header (170 px and up) shows the narrow form
  under the pan, above the inserts row.

## Row (36 px high in both forms)

Wide strip (128 px, `Theme.stripWide`): two units side by side, HPF left,
LPF right, 48 px each, 4 px apart.

| Part | Size | Behaviour |
|---|---|---|
| In button ("HPF"/"LPF") | 26 x 16 | lit in the accent colour when in; click switches |
| Slope toggle ("12"/"24") | 20 x 16 | click flips 12 / 24 dB/oct |
| Knob | 18 x 18 | ring and pointer in the accent colour when in, secondary text colour when out; drag up/down, Ctrl fine (a tenth), Alt-click resets (80 Hz / 12 kHz); pointer sweeps 270 degrees over the log range |
| Value | caption size, tabular figures | "80 Hz", "1.25 kHz", "12 kHz"; secondary colour when in, tertiary when out |

Narrower strips (regular 96 px, narrow 64 px) and the Edit header: two
buttons ("HP", "LP"), each half the row, lit when in, with the frequency in
caption size under each. Right-click on either opens a popover (raised
colour, subtle border, small radius) just below the row with the two wide
units; right-click again closes it. The tooltip names the filter, its
frequency, and the right-click.

## Ranges

HPF 20 Hz to 2 kHz, LPF 1 kHz to 20 kHz, logarithmic taper; both default out.
