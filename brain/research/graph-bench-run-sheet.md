# Graph benchmark run sheet: 18 x 4 at quantum 128

Status: run sheet, not a result. Nothing in this note is measured yet.
Decision: ADR-0293 (closure). Bench: ADR-0218, `engine/core/bench`.
Hardware script: `tools/plugin-bench-hw.sh`.

**The laptop result is an assumption until measured.** The claim that
18 tracks x 4 plugins fit in the 2.667 ms callback at quantum 128 on the
laptop is a hypothesis. Until a run below is recorded, the budget is not
proven on any machine. The UMC1820 rerun on the installed RT system is the
evidence that counts for OS packaging.

## 1. What is being measured

- 18 load tracks, each a 4-plugin chain, plus one 2048-frame look-ahead
  track beside them (ADR-0218, `load_tracks = 18`).
- Quantum 128, 48 kHz: budget 128 / 48000 = 2.667 ms per callback.
- The bench reports, from `sonora-graph-bench`'s one `RESULT` line:
  `p50_us`, `p99_us`, `max_us`, `budget_us`, `misses` (callback over
  budget), `host_miss` and `drops` (ADR-0063), `allocs`, `lag`, `align_err`,
  `comp`, `verdict`.

## 2. Preconditions

| Item | Laptop run | UMC1820 rerun |
|---|---|---|
| Build | the normal engine build, which produces `sonora-graph-bench` | same build, on the installed system |
| Kernel | any, recorded | RT kernel (`uname -v` contains `PREEMPT_RT` or `/sys/kernel/realtime` exists) |
| CPU governor | `performance` on every CPU, or recorded as not set | `performance` on every CPU (required) |
| Limits | `ulimit -l` unlimited, `ulimit -r` >= 50, recorded | same, required |
| Capture | none needed for the paced host run | UMC1820, 18 capture channels (`arecord -l`) |
| Plugin host | `sonora-plugin-host` built, its bundle dir known | same |
| Machine | not the live stick, not the owner's running engine | installed system only, never the live stick |

Close other sessions and the engine before any run. Run with
`SONORA_DSP_QUICK` unset: this is a measurement, not a test.

## 3. Commands

### 3a. Laptop run (ADR-0293 decision 2: real host, paced, no capture card)

Choose four native processor ids from `plugins/native` (plugin URI
`urn:sonora:native:<id>`) and confirm each with the host probe:

    sonora-plugin-host --probe urn:sonora:native:<id>

Pick one look-ahead processor that reports 2048 frames of latency for the
aligned track. Confirm its latency with the same probe. Then:

    sonora-graph-bench --host <path/to/sonora-plugin-host> \
        --bundle <native-bundle-dir> \
        --chain urn:sonora:native:<id1> --chain urn:sonora:native:<id2> \
        --chain urn:sonora:native:<id3> --chain urn:sonora:native:<id4> \
        --aligned urn:sonora:native:<lookahead-id> \
        --quantum 128 --rate 48000 --callbacks 247500 --strict-time \
        | tee /tmp/graph-bench-laptop.out

`--callbacks 247500` is (600 s measured + 60 s warm-up) x 48000 / 128, the
same count `tools/plugin-bench-hw.sh --seconds 600 --warmup 60` computes.
Run it once for the 10-minute figure; repeat it three times for the table in
section 5. Keep each output file. Paste the `RESULT` line and the header
line (it prints the aligned track's latency) into the PR.

### 3b. UMC1820 rerun on the installed RT system

    tools/plugin-bench-hw.sh --buffer 128 --seconds 600 --warmup 60 --runs 3 \
        --device UMC --out brain/research

This writes `brain/research/plugin-benchmark-umc1820.md` (the name the script
fixes). It refuses before starting if a precondition in section 2 fails, with
exit 2 and a `REFUSED:` line; a refusal is not a result.

**Known defect, found while writing this sheet.** As of this note the
hardware branch of `tools/plugin-bench-hw.sh` passes `--backend alsa
--alsa-period N --device X` to `sonora-graph-bench`. The bench has no such
options (`engine/core/bench/graph_bench.cpp` accepts only `--fake`, `--host`,
`--bundle`, `--chain`, `--aligned`, `--callbacks`, `--quantum`, `--rate`,
`--strict-time`, `--inject-overrun`). Every hardware run therefore exits 2 at
once and the script records a FAIL. The script also passes no `--host`,
`--bundle` or `--chain`, so even with the flags removed the real-host path is
not reached. Until the script is fixed, use section 3a's command on the
installed system, and do not record a `tools/plugin-bench-hw.sh` result as
hardware evidence. The fix is a follow-up item (section 7); it is not done here.

Do not point the laptop run and the UMC1820 run at the same report file: the
script fixes one name, so use `--out` for any second run and copy results
into the note.

## 4. The 2048-sample alignment check

The bench checks alignment itself. Pass means, on every run:

1. The header line shows the aligned track's latency as **2048** frames
   (`source->latency(aligned)`). If it shows any other number, the look-ahead
   processor is wrong and the run is void.
2. `lag=0` in the `RESULT` line.
3. `align_err` within the bench's tolerance (`verdict` PASS, no reason
   `align_err`).
4. `comp` is non-zero: the compensation was applied, not skipped.
5. `reasons` does not contain `no_alignment_window`. A short run (fewer
   callbacks than the alignment window) fails this; that is a setup error, not
   a timing result.

Record the four numbers (latency, lag, align_err, comp) in the results table.

## 5. What to record

For each run, one row:

| Machine | Kernel | Governor | Run | Callbacks | p50 us | p99 us | max us | misses | host_miss | drops | allocs | xruns | overruns | Aligned: latency / lag / align_err / comp | verdict |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|

- **xruns / overruns** come from the card or the engine's control state. The
  bench's `RESULT` line does not print them. `tools/plugin-bench-hw.sh` reads
  them only through the `SONORA_XRUN_CMD` hook, which the default run does not
  set; its report then says so ("xruns come from the bench's RESULT line
  only"). On the laptop run, record `na` and say why. Do not write `0` for a
  number you did not read.
- **DSP load** is `p50_us / budget_us` and `p99_us / budget_us` as a
  percentage, computed from the RESULT line. Record both.
- **p99 block time** is `p99_us` from the RESULT line.
- Machine, kernel (`uname -a`), governor
  (`cat /sys/devices/system/cpu/cpu*/cpufreq/scaling_governor | sort -u`),
  limits (`ulimit -l; ulimit -r`), and the bench's full output file.

## 6. Pass and fail

PASS for the 18 x 4 claim needs all of these, on every run, on the machine
named:

- `drops=0`, `allocs=0`, `host_miss=0`.
- `misses=0`: no callback over 2.667 ms.
- `max_us` under `budget_us` (the bench's own `--strict-time` verdict).
- Section 4's alignment checks pass.
- UMC1820 rerun only: zero xruns and zero overruns from the control state,
  and the preflight passed (no REFUSED line).

FAIL: any of the above missed on any run. A FAIL is recorded, not retried
until it passes. One run does not average over the others: the worst run is
the result.

A laptop PASS does not close the UMC1820 item. A laptop FAIL does not fail
OS packaging by itself, but it means the 18 x 4 claim is not proven on that
machine and the failing row is recorded.

## 7. Where the result goes

- Laptop: the `RESULT` lines and the header line go into the PR body that
  ticks the item (ADR-0218 decision 5). The raw `.out` file stays out of git.
- UMC1820: `tools/plugin-bench-hw.sh` writes `brain/research/plugin-benchmark-umc1820.md`.
  That file is committed in the rerun PR, with the verdict and the table.
- Open follow-ups (BACKLOG lines, for the coordinator to add): fix the
  hardware branch of `tools/plugin-bench-hw.sh` to the bench's real CLI and to
  pass `--host/--bundle/--chain`; wire the control-state xrun counter so the
  report has an xrun column from the card; correct the script's citation of
  ADR-0135, which is not on main (ADR-0218 is the decision).
