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

## Round 2 (reference A/B; Master Dense on, role-level gain, Learn via MCP, loud solve)

Measured, rack vs hand bounce (rack / hand): LUFS -5.72 / -9.45; LRA 5.84 / 3.76; crest 8.06 / 10.30; crest400 6.92 / 8.68; correlation 0.81 / 0.66; side/mid -9.8 / -6.96 dB; true peak -1.68 / -2.14 dBTP. NOT within tolerance (LUFS, LRA, crest, crest400, correlation, side/mid, 35 spectrum bands). The loud solve could not reach the target: loud 0 % is already 4.3 LU above it (loud only raises). Counts: 5 buses, 0 EQ inserts, 35 inserts (gate ok). Round 1 for comparison: LUFS -11.52, crest400 11.60, corr 0.88, side/mid -12.0.
Convention (sonora-analyze compare A B, A = rack, B = hand): the scalar measures (LUFS, LRA, crest, crest400, correlation, side/mid) print off as B minus A, i.e. hand minus rack (LUFS -3.73 off = rack 3.73 LU louder); the per-band spectrum notes print A minus B, i.e. rack minus hand (positive = rack stronger in that band). Round 1's spectrum note is correct as written.
Tolerances used: the plan 0b defaults printed by `compare --check` (LUFS 1.0, LRA 1.0, crest 1.0, crest400 1.0, correlation 0.05, side/mid 1.5, band 1.5, tone band 1.5).
Commands: `sonora-analyze compare /mnt/dados/gravacoes/uofend-rack/rack.wav <_11 mp3> --check` (exit 3); `rack-loud-solve.py <throwaway session dir> --endpoint <socket> --master-insert ins:3764/0 --schemas docs/protocol/ssp/v1` (exit 3, stop reason limit).
Spectrum (rack minus hand, from the run's compare output; 35 bands out of tolerance, listed in that output): 28-31 Hz about -3 dB, 56-160 Hz -2 to -7 dB (63-80 Hz worst, -6.4 to -7.0), 320 Hz -2.3, 0.64-2.6 kHz -1.8 to -4.0, 452 Hz +1.6, then 4.1-14.5 kHz +2.3 to +11.9 dB (rack stronger above 4 kHz). The tone `air` note -7.83 is a tone-delta note, not a plain band difference: its sign was not checked.
Manual touches: none to the session file; learn_* through insert.set_params and agent.commit; rack-loud-solve.py needed a fix (underscore tool names, agent.begin/commit, real master insert id).
