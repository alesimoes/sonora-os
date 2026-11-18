# ADR-0200 - Close-out of the class-E budget: quiet-machine rerun

- Status: Accepted (records a rerun; no decision changes)
- Amends the measurement record of ADR-0152. ADR-0152 is not edited: its
  figures and verdicts stand as measured, on a machine that was not quiet.
- Item: `ampcab.budget` (close-out; code and ADR-0152 merged in #669)
- Wire: no protocol change, no format change, no code change.

## Summary

ADR-0152 measured the class-E cost of the amp networks with the 200 ms cabinet
IR included, but on a Windows host running Docker Desktop and other agents'
builds, and it said so. This ADR is the place for the quiet-machine rerun: the
same `ampcab-budget` tool, run through `tools/build-slot.sh` while the host has
no other heavy job. Its Results section states each verdict and the machine
state of the run. The verdicts are not re-decided here.

## Procedure

1. `tools/build-slot.sh --list` must show no holder and no waiter.
2. Build the narrowest target in the `sonora-build:trixie` container, through
   the lock: `cmake --build <dir> --target ampcab-budget`.
3. Run `ampcab-budget 20` (20 s per size, 200 untimed blocks, Release, q128,
   48 kHz, IR included) through the same lock, so no other build starts while
   it times.
4. Paste the output under Results, one row per architecture, both kernel
   tables (`generic` and `avx2`).
5. Re-read the verdict rule of ADR-0152 (class E: p99.9 <= 250 us and
   max <= 500 us, IR included) and state for each row whether it moves.

## Results

**Status: run on a quiet host, 2026-11-15. Six of twenty verdicts moved.**

Machine state of the run:

- Before the build: `tools/build-slot.sh --list` empty (no holder, no waiter);
  `docker ps` listed no containers.
- Build (step 2): `cmake -S . -B /build/ampcab -DCMAKE_BUILD_TYPE=Release`, then
  `cmake --build /build/ampcab --target ampcab-budget`, in one
  `sonora-build:trixie` container through `build-slot.sh`. `sonora_dsp` and
  `ampcab-budget` built, exit 0.
- Run (step 3): `ampcab-budget 20` in `sonora-build:trixie` through
  `build-slot.sh`, container `sonora-heavy-5014-1794764096`, from about 14:35 to
  14:37:12 local time (Windows 11 Enterprise 10.0.26300, Docker Desktop). During
  the run `--list` showed that one holder and no waiter, and `docker ps` showed
  only that container.
- After the run: `--list` empty again. The container exited 0 and was removed.
- The harness moved the foreground call to the background after 120 s. The run
  was observed with `docker wait`; no second copy was started.

Output, verbatim, Release, q128, 48 kHz, mono, cabinet IR included:

```
WaveNet per block at q128, 48000 Hz, mono; 7500 blocks (20 s) each
size      kernels   weights   p50 us   p99.9 us   max us   RT load   CPU us
nano      generic       842    108.4      513.0   2857.0      4.1%    121.7
nano      avx2          842     49.9      181.0    214.7      1.9%     54.7
feather   generic      3026    225.3      537.8   5727.3      8.4%    252.6
feather   avx2         3026     81.3      228.7    337.0      3.0%     85.5
lite      generic      6554    567.0     8507.3  10734.8     21.3%    623.8
lite      avx2         6554    137.3      381.6    773.6      5.1%    166.4
standard  generic     13802    682.4     1286.5   3623.1     25.6%    706.2
standard  avx2        13802    221.3      512.2   2780.1      8.3%    245.4
LSTM per block at q128, 48000 Hz, mono; 7500 blocks (20 s) each
size      kernels   weights   p50 us   p99.9 us   max us   RT load   CPU us
1x16      generic      1201    190.7      501.3   2190.8      7.2%    205.0
1x16      avx2         1201     38.5      167.9    218.0      1.4%     58.5
2x8       generic       905     88.0      209.4    314.6      3.3%     90.1
2x8       avx2          905     46.3      163.9    256.9      1.7%     50.6
1x24      generic      2569    136.1      417.7    842.9      5.1%    143.2
1x24      avx2         2569     57.1      191.4    313.1      2.1%     61.6
2x32      generic     12833    396.5     2580.2   9125.1     14.9%    443.2
2x32      avx2        12833    167.9     4768.1   8358.0      6.3%    232.9
4x64      generic    116545   2950.8    18674.5  30499.8    110.7%   3636.3
4x64      avx2       116545   2514.6    14585.8  14938.0     94.3%   2824.0
1x128     generic     66945   4099.0    16127.1  29327.6    153.7%   4600.6
1x128     avx2        66945   1335.2    12670.3  13006.5     50.1%   1601.6
class E: p99.9 <= 250 us, max <= 500 us, with the cabinet IR included
```

The tool prints p50 and p99.9, not p99. The class-E rule is on p99.9 and max,
so those are the figures the verdicts use.

Verdicts (class E: p99.9 <= 250 us and max <= 500 us). The ADR-0152 verdict is
in brackets. "Moved" marks a changed verdict.

| Architecture | generic | avx2 |
|---|---|---|
| WaveNet nano | does not fit, 513.0 / 2857.0 (moved; ADR-0152: fits) | fits, 181.0 / 214.7 (holds) |
| WaveNet feather | does not fit, 537.8 / 5727.3 (moved; ADR-0152: fits, margin 27 us) | fits, 228.7 / 337.0 (holds) |
| WaveNet lite | does not fit, 8507.3 / 10734.8 (holds) | does not fit, 381.6 / 773.6 (moved; ADR-0152: fits) |
| WaveNet standard | does not fit, 1286.5 / 3623.1 (holds) | does not fit, 512.2 / 2780.1 (moved; ADR-0152: fits) |
| LSTM 1x16 | does not fit, 501.3 / 2190.8 (moved; ADR-0152: fits) | fits, 167.9 / 218.0 (holds) |
| LSTM 2x8 | fits, 209.4 / 314.6 (holds; ADR-0152: fits, margin 248 us) | fits, 163.9 / 256.9 (holds) |
| LSTM 1x24 | does not fit, 417.7 / 842.9 (holds) | fits, 191.4 / 313.1 (holds) |
| LSTM 2x32 | does not fit, 2580.2 / 9125.1 (holds) | does not fit, 4768.1 / 8358.0 (moved; ADR-0152: fits) |
| LSTM 4x64 | does not fit, 18674.5 / 30499.8 (holds) | does not fit, 14585.8 / 14938.0 (holds) |
| LSTM 1x128 | does not fit, 16127.1 / 29327.6 (holds) | does not fit, 12670.3 / 13006.5 (holds) |

Six verdicts move, all from "fits" to "does not fit":

- generic: WaveNet nano, WaveNet feather, LSTM 1x16;
- avx2: WaveNet lite, WaveNet standard, LSTM 2x32.

The other fourteen cells hold. On this quiet run the generic kernel fits only
LSTM 2x8, and the avx2 kernel fits nano, feather, LSTM 1x16, 2x8 and 1x24.

No processor, kernel or eco-mode decision is taken here. ADR-0152's Reading
still governs the eco-mode question, and these figures are its new input.

## Rerun trigger

Run the Procedure when `tools/build-slot.sh --list` is empty at step 1 and
stays empty through step 3. Record the state of the lock at the start and the
end of the run in this section.

This run met the trigger: the lock was empty before the build and after the
run, and during the run it held only this run's container.

## Consequences

- No processor, kernel or eco-mode decision changes in this ADR. The quiet
  figures above are the record the eco-mode decision reads.
- A future quiet run that moves a verdict amends this ADR's Results, not
  ADR-0152.

## Unverified

- A single run. No repeat, so the spread between runs is not measured.
- The figures come from a Linux container under Docker Desktop on Windows, not
  a native Linux host. A native run was not made.
- Only the lock and `docker ps` were checked as the machine state. Other host
  processes outside the lock were not inspected.
- The p99 column is not printed by the tool; only p50 and p99.9 are, and
  p99.9 is the verdict figure.
