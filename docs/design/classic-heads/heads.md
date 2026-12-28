# Head control tables (AS Amp)

**The parameter ids below are the first proposal. ADR-0417 section 4 replaces
them** (channel 1 plain, `_2`, `_3`; `depth` for resonance; `power`; channel
choices 1-3), and the plan's section 2 lists where a head's controls changed.
The tables stay as the record of each panel's layout and ranges.

"div" = 0 to 10, linear, default 5, shown with one decimal (`AMP_DIVISION`).
"toggle" = 0/1, stepped. Positions in px are in `panels.js` / `panels_more.js`
(x, y on the 900 px face). `new` = not in `amp.cpp` today; `new*` = also not in
the plan, proposed here so the panel is true to the unit. Ids never change
with a name. Token for every legend: `panel-ink` on `panel`.

`voice` choices: Capture, Glass, Tweed, Crown, Molten (0-4, unchanged), then
Razor, Brass, Anvil, Chime (the plan), then Bulwark, Forge, Ember, Apex
(order to be fixed by the architect; append only).

## Studio strip (all heads), 30 px knobs, tokens `strip`, `strip-ink`

| Control | Param id | Range | Unit | Taper |
|---|---|---|---|---|
| Voice list, 132 x 26 | `voice` | choices above | - | stepped |
| Input | `input` | -24 to 24 | dB | linear |
| Gate | `gate` | -80 to -20 (bottom = out) | dB | linear |
| Tight | `tight` | 20 to 300 | Hz | log |
| Sag | `sag` | 0 to 100 | % | linear |
| Depth (Brass, Crown, Anvil, Ember) | `depth` | div | - | linear |
| Bright (Brass, Crown, Anvil, Chime, Bulwark, Ember, Apex) | `bright` | toggle | - | stepped |
| Mix | `mix` | 0 to 100 | % | linear |
| Output | `output` | -24 to 12 | dB | linear |
| Normalise | `normalise` | toggle | - | stepped |

Power switch on a panel = the existing bypass. A parameter not listed for a
head is hidden, and keeps its value.

## Razor (40 px knobs)

| Control | Param id | Range | Taper |
|---|---|---|---|
| Channel button + lamp | `channel` (new: rhythm, lead) | 0-1 | stepped |
| Rhythm pre | `rhythm_gain` (new*) | div | linear |
| Bright | `bright` (rhythm only) | toggle | stepped |
| Crunch | `crunch` (new) | toggle | stepped |
| Lead pre | `gain` | div | linear |
| Low, Mid, High | `bass`, `middle`, `treble` | div | linear |
| Rhythm post | `rhythm_master` (new*) | div | linear |
| Lead post | `master` | div | linear |
| Resonance | `resonance` (new) | div | linear |
| Presence | `presence` | div | linear |

## Brass (40 px)

| Control | Param id | Range | Taper |
|---|---|---|---|
| Presence, Bass, Middle, Treble | `presence`, `bass`, `middle`, `treble` | div | linear |
| Volume I (bright) | `gain` | div | linear |
| Volume II (normal) | `volume2` (new) | div | linear |
| Cascade | `cascade` (new), default on | toggle | stepped |

No master: the unit has none. `master` is hidden.

## Crown (40 px, silver caps)

| Control | Param id | Range | Taper |
|---|---|---|---|
| Presence, Bass, Middle, Treble | `presence`, `bass`, `middle`, `treble` | div | linear |
| Master | `master` | div | linear |
| Pre-amp | `gain` | div | linear |

## Anvil (32 px, two rows: upper channel 1, lower channel 2)

| Control (upper / lower) | Param id | Range | Taper |
|---|---|---|---|
| Channel switch, two lamps | `channel` (new) | 0-1 | stepped |
| Master | `rhythm_master` (new*) / `master` | div | linear |
| Presence | `rhythm_presence` (new*) / `presence` | div | linear |
| Bass, Mid, Treble | `rhythm_bass`, `rhythm_middle`, `rhythm_treble` (new*) / `bass`, `middle`, `treble` | div | linear |
| Gain | `rhythm_gain` (new*) / `gain` | div | linear |
| Rear: Silicon / Tube | `rectifier` (new) | 0-1 | stepped |
| Rear: 6L6 / EL34 | `tubes` (new) | 0-1 | stepped |
| Rear: Vintage / Modern | `mode` (new) | 0-1 | stepped |

If dsp keeps the plan's single set, draw one row (the lower) and no channel
switch; do not draw knobs that do nothing.

## Chime (40 px, pointer knobs)

| Control | Param id | Range | Taper |
|---|---|---|---|
| Volume | `gain` | div | linear |
| Treble, Bass | `treble`, `bass` | div | linear |
| Cut | `cut` (new), 10 = most cut | div | linear |
| Master | `master` | div | linear |

No middle and no presence: hidden.

## Bulwark (40 px)

| Control | Param id | Range | Taper |
|---|---|---|---|
| Depth, Presence | `depth`, `presence` | div | linear |
| Bass, Middle, Treble | `bass`, `middle`, `treble` | div | linear |
| Channel switch | `channel` | 0-1 | stepped |
| Rhythm gain, volume | `rhythm_gain`, `rhythm_master` (new*) | div | linear |
| Lead gain, volume | `gain`, `master` | div | linear |

## Forge (32 px and 28 px)

| Control | Param id | Range | Taper |
|---|---|---|---|
| Presence | `presence` | div | linear |
| Foundation | `resonance` | div | linear |
| Rhythm bass, middle, treble, gain 2 | `rhythm_bass`, `rhythm_middle`, `rhythm_treble`, `rhythm_gain` (new*) | div | linear |
| Pull notch (under rhythm middle) | `notch` (new*) | toggle | stepped |
| Pull bright (under rhythm treble) | `bright` | toggle | stepped |
| Lead master, treble, middle, bass, gain 1 | `master`, `treble`, `middle`, `bass`, `gain` | div | linear |
| Pull boost (under master) | `boost` (new*) | toggle | stepped |
| Pull select (under gain 1) | `channel` | 0-1 | stepped |

The real unit's reverb is not offered, so it is not drawn.

## Ember (compact head 540 x 218)

| Control | Param id | Range | Taper |
|---|---|---|---|
| Output 15 W / 7 W | `power_mode` (new*) | 0-1 | stepped |
| Volume (46 px) | `master` | div | linear |
| Tone (38 px) | `tone` (new*) | div | linear |
| Gain (46 px) | `gain` | div | linear |

`bass`, `middle`, `treble`, `presence` are hidden. The real unit's middle
position of the output switch is standby, which is not a sound.

## Apex (30 px, two rows)

| Control | Param id | Range | Taper |
|---|---|---|---|
| Channel buttons 1, 2, 3 (36 x 24) | `channel` (third choice, new*) | 0-2 | stepped |
| CH1 gain, volume | `clean_gain`, `clean_master` (new*) | div | linear |
| CH2 gain, volume | `rhythm_gain`, `rhythm_master` (new*) | div | linear |
| Low, Mid, High (channels 1 and 2) | `rhythm_bass`, `rhythm_middle`, `rhythm_treble` (new*) | div | linear |
| CH3 gain, low, mid, high, volume | `gain`, `bass`, `middle`, `treble`, `master` | div | linear |
| Resonance, Presence | `resonance`, `presence` | div | linear |

`channel` is one parameter: if Razor and Apex share it, its choices must be
declared with three values from the start (0 = the first or clean channel,
the highest used one = lead), or Apex needs its own id. dsp-engineer decides
before any session stores it.
