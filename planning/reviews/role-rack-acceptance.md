# Role rack acceptance report

Session: the rack session built by `tools/build-rack-session.py` from the raw backup (a folder under the owner's recordings, not committed).
Reference A/B: the hand-made bounce of the same range (the `_11` bounce).

Result: NOT within tolerance (Learn applied). Pass is reported as "within tolerance", never "same".

## Commands

```
tools/rack-acceptance.py SESSION --reference HAND_BOUNCE --check
sonora-analyze finisher-learn ...            # 29 inserts; the live route needs an agent token
sonora-cli mix.bounce --out SESSION/rack.wav
sonora-analyze compare SESSION/rack.wav HAND_BOUNCE --targets brain/research/2026-12-20-role-profiles-from-the-mix.json --check
```

## Simplification (`--check`)

| | hand-made | rack |
|---|---|---|
| buses | 22 | 5 |
| EQ inserts | 72 | 0 |
| inserts | 169 | 31 |

Gate ok. No `guitar_base` role is present in the rack session.

## Measures (rack / hand-made bounce)

| Measure | Rack | Hand | Verdict |
|---|---|---|---|
| Integrated LUFS | -11.52 | -9.45 | out (diff -2.08, tol 1.0) |
| LRA | 3.75 | 3.76 | in |
| Crest (400 ms) | 11.60 | 8.68 | out (+2.93, tol 1.0) |
| Crest, whole | 12.85 | 10.30 | out (+2.54) |
| True peak (dBTP) | -1.71 | -2.14 | |
| Correlation | 0.88 | 0.66 | out (tol 0.05) |
| Side/mid (dB) | -12.0 | -6.96 | out (tol 1.5) |

Per band side/mid and correlation are out in every band.

Spectrum (1/6 octave, 58 bands, hand-made reference): rack too strong at 25-57 Hz (+4 to +8.5 dB), too weak at 100-400 Hz (-2 to -5 dB) and 0.64-2.6 kHz (-2 to -5 dB), too strong at 4.5-7.2 kHz (+4 to +7.4 dB).

Many Learn values sit on the +-6 dB rail.

## Manual touches

- `learn_*` written into the session file: there is no `insert.set_params` route to a running engine without an agent token.
- `monitor_bus.inserts` key removed by hand: builder bug, fixed in `tools/build-rack-session.py` and covered by `model_rack_session_open`.

## Owner listening

Requested with the bounce path.
