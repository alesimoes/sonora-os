# AS Console EQ

A three-band console module with a driven transformer input (ADR-0405,
`plugins/native/console_eq`, `urn:sonora:native:console_eq`).

| Control | Id | Range | Default |
|---|---|---|---|
| Drive | `drive` | -20 to +10 dB, level kept | 0 dB |
| High frequency | `high_freq` | 8, 10, 12, 16 kHz | 12 kHz |
| High Q / shape / gain | `high_q` `high_bell` `high_gain` | 0.5-2.5 / shelf, bell / +/-16 dB | 0.71 / shelf / 0 |
| Mid frequency | `mid_freq` | off, 360, 700 Hz, 1.6, 3.2, 4.8, 7.2 kHz | off |
| Mid gain / Q | `mid_gain` `mid_q` | +/-18 dB / 0.5-2.5 | 0 / 0.9 |
| Low frequency | `low_freq` | off, 35, 60, 110, 220 Hz | off |
| Low Q / shape / gain | `low_q` `low_bell` `low_gain` | 0.5-2.5 / shelf, bell / +/-16 dB | 0.71 / shelf / 0 |
| High pass (18 dB/oct) | `hpf_freq` `hpf_q` | off, 50, 80, 160, 300 Hz / 0.5-2.5 | off / 1.0 |
| EQ in, Phase, Output | `eq_in` `phase` `output` | on/off, on/off, +/-18 dB | on, off, 0 |

Q: on a bell it is the width (the centre gain does not move); on a shelf it is
the shelf's resonance (0.71 plain) and the frequency stays the half-gain point;
on the high pass it is the corner's height (1.0 flat).

Status: not installed (`EXPERIMENTAL`). CPU and golden files are unmeasured.
Run `sonora-dsp-measure --processor console_eq --regenerate-golden`, then
`--cpu` on the reference machine; class B (ADR-0405).
