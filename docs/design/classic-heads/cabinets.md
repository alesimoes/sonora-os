# Cabinet view (AS Cab)

900 x 560. Left: name and type, grille switch, the cabinet at 0.47 px per mm
with 12 in speakers (143 px) and the microphone on the first one, side view and
distance. Right: speaker plate (434 x 68), response graph (408 x 226),
microphone and position buttons, low and high cut, the existing output, mix,
trim and normalise.

## Controls

| Control | Param id | Range | Unit | Taper | px |
|---|---|---|---|---|---|
| Cabinet (list; the mockup uses side buttons) | `cabinet` | Own, six of today 0-6, then 7.. | - | stepped | 200 x 28 |
| Microphone | `mic` | dynamic, ribbon, large dynamic, condenser (appended) | - | stepped | 105 x 28 each |
| Position, shown centre outwards | `position` | cap 0, cap edge 1, cone 2, mid-cone 3, surround 4 (3, 4 appended) | - | stepped | 84 x 28 each |
| Distance | `distance` (new) | 0 to 30, default 0 = today's sound | cm | linear | 232 x 24 |
| Low cut | `low_cut` | 20 to 500 | Hz | log | 204 x 24 |
| High cut | `high_cut` | 2000 to 20000 | Hz | log | 204 x 24 |
| Grille on/off | none (view state) | - | - | - | 92 x 26 |

"Own" (a loaded file) shows no cabinet drawing: the graph and cuts only.
Tokens: view `#16171a`, graph `#0f1114`, grid `#2a2d33`, curve `lamp-amber`,
selected `#2f6fa8`, plate `#c9ccd1`.

## Cabinets

| Id | Name | W x H mm | Speakers | Back, baffle | Speaker plate | Head | Size figure |
|---|---|---|---|---|---|---|---|
| slant | 4x12 Slant | 770 x 755 | 4 | closed, angled | Broad 75: 75 W, ceramic, 16 ohm | Razor, Crown, Anchor | research [K1] |
| warm | 4x12 Warm | 770 x 755 | 4 | closed, straight | Warm 25: 25 W, ceramic, 16 ohm | Brass | assumed equal to slant |
| bigbox | 4x12 Big Box | 835 x 765 | 4 | closed, straight | Forward 60: 60 W, ceramic, 16 ohm | Anvil, Spike | research [K3] |
| tight | 4x12 Tight | 760 x 760 | 4 | closed, straight | Tight 20: 20 W, 16 ohm, magnet not shown | Vector | **unconfirmed** |
| bell | 2x12 Bell | 700 x 560 | 2 | open, straight | Bell 15: 15 W, alnico, 16 ohm | Chime | **unconfirmed** |
| thick | 4x12 Thick | 740 x 760 | 4 | closed, straight | Focus 60: 60 W, ceramic, 16 ohm | second choice for Anchor, Spike | **unconfirmed** |
| block | 1x12 Block | 540 x 460 | 1 | closed, straight | Focus 60 | Ember | **unconfirmed** |

Which cabinet goes with Spike, Anchor and Vector is our choice (their makers'
own cabinets were not researched). Choosing a head does not change the cabinet
by itself: AS Amp and AS Cab are separate inserts.

The last two are not in the plan: they need `cabinet` values after its 7..11.
Speaker data for Thick and Block is the 60 W ceramic speaker's published
figures; the rest is from the research note.

The curve is the model's response and is labelled so. No published speaker or
cabinet graph is traced.
