# Cabinet view (AS Cab)

900 x 560. Left: name and type, grille switch, the cabinet at 0.47 px per mm
with 12 in speakers (143 px) and the microphone on the first one, side view and
distance. Right: speaker plate (434 x 68, with the speaker list), response graph (408 x 226),
microphone and position buttons, low and high cut, the existing output, mix,
trim and normalise.

## Controls

| Control | Param id | Range | Unit | Taper | px |
|---|---|---|---|---|---|
| Cabinet (list; the mockup uses side buttons) | `cabinet` | Own 0, today's 1-6, shapes 7-11 | - | stepped | 200 x 28 |
| Microphone | `mic` | dynamic, ribbon, large dynamic, condenser | - | stepped | 105 x 28 each |
| Position, shown centre outwards | `position` | cap 0, cap edge 1, cone 2, mid cone 3, surround 4 (3, 4 appended) | - | stepped | 84 x 28 each |
| Distance | `distance` (new) | 0 to 30, default 2.5 (new shapes only) | cm | linear | 232 x 24 |
| Low cut | `low_cut` | 20 to 500 | Hz | log | 204 x 24 |
| High cut | `high_cut` | 2000 to 20000 | Hz | log | 204 x 24 |
| Grille on/off | none (view state) | - | - | - | 92 x 26 |

"Own" (a loaded file) shows no cabinet drawing: the graph and cuts only.
Tokens: view `#16171a`, graph `#0f1114`, grid `#2a2d33`, curve `lamp-amber`,
selected `#2f6fa8`, plate `#c9ccd1`.

## Cabinets

The list, names, speakers, microphones, places and head partners are
`common/cabinets/include/sonora/cabinets/catalog.h` (ADR-0417); the mockup
copies it. Shapes drawn: 4x12 slant (7), 4x12 straight (8), 4x12 oversize (9),
2x12 combo (10, two speakers, open), 2x12 closed (11). The five older choices
have no speaker to name and keep their voicing. "speaker" (Matched and six) is
a list on the speaker plate, 146 x 26.

The curve is the model's response and is labelled so. No published speaker or
cabinet graph is traced.
