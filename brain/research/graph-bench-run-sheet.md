# Graph benchmark run sheet: 18 x 4 at quantum 128

Status: runbook, no measurements yet (2026-11-18). Decision: ADR-0218.
Scope: the laptop run and the UMC1820 + RT kernel rerun that close the load
half of `plugins.graph.benchmark`. Docs only; nothing here changes code.

Until a run is recorded, "18 x 4 at q128 fits on the laptop" is an
**assumption**, and so is "fits on the UMC1820 with the RT kernel". Neither
is claimed anywhere else.

## 0. What the numbers mean

- Budget at quantum 128, 48 kHz: 128 / 48000 = **2.667 ms** per callback
  (`budget_us=2666.7` in the RESULT line).
- `sonora-graph-bench` drives `Session::process()` for 18 tracks of a
  4-plugin chain plus one aligned track (ADR-0218). It times each call and
  prints one `RESULT` line (`engine/core/bench/bench_report.cpp`).
- **The bench does not open an audio device.** In real mode it paces the
  callbacks at the period with a sleep between calls; the hosts are real
  `sonora-plugin-host` processes. So the UMC1820 run measures process() time
  on that box with the card present. An xrun on the card is only seen by the
  engine's own control state during a live session, not by the bench.
- The verdict that counts is `--strict-time`: exit 1 if any callback is over
  budget. Without it an overrun is reported and the run still passes.

## 1. Preconditions (both runs)

Quiet machine. Check, and paste the output into the record:

```
tools/build-slot.sh --list                   # no other heavy job holds or waits
uptime                                       # load average near idle
cat /sys/devices/system/cpu/cpu*/cpufreq/scaling_governor | sort -u   # want: performance
ulimit -l; ulimit -r                         # want: unlimited; rtprio >= 50
uname -v                                     # RT kernel: PREEMPT_RT (UMC run)
```

Laptop: on mains power, not battery, lid open, no other session running,
no screen recording. Note the power profile; a battery-saving profile is a
different machine.

If the governor is not `performance`, record it and stop: a run on
`powersave` is not the run this sheet asks for. Do not change the governor
to make a run pass.

## 2. Build (through the slot, narrowest target)

The bench and its host, nothing else:

```
tools/build-slot.sh cmake --build "$BUILD" -j"$(tools/build-slot.sh --jobs)" \
    --target sonora-graph-bench sonora-plugin-host sonora_native_bundles
```

`$BUILD` is the engine build directory of this worktree (`build-container`
unless `SONORA_BUILD_DIR` says otherwise). Build once; if it fails, read the
error before a second build (build budget: three cycles per task).

Locate what was built:

```
BENCH="$(find "$BUILD" -type f -name sonora-graph-bench | head -1)"
HOST="$(find "$BUILD" -type f -name sonora-plugin-host | head -1)"
LV2="$(dirname "$(find "$BUILD" -type d -name 'sonora-eq-mono.lv2' | head -1)")"
```

The in-tree chain is the one `plugin_client_bench_real` uses (`bench.cmake`):
`eq-mono`, `compressor-mono`, `delay-mono`, `reverb-mono`, each a bundle
`$LV2/sonora-<name>.lv2`. Their URIs come from the build's
`SONORA_NATIVE_<name>_LV2_URI` properties; print them with
`cmake -LA -N "$BUILD" | grep SONORA_NATIVE`, or read them from the
`plugin_client_bench_real` command line after a build with
`ctest -V -R plugin_client_bench_real`. Put the four URIs in shell variables
`U_EQ U_COMP U_DELAY U_REV`.

## 3. The runs

### 3a. Laptop, 18 x 4 at q128, aligned 2048 track, strict time

```
tools/build-slot.sh "$BENCH" --host "$HOST" \
    --bundle "$LV2/sonora-eq-mono.lv2" --bundle "$LV2/sonora-compressor-mono.lv2" \
    --bundle "$LV2/sonora-delay-mono.lv2" --bundle "$LV2/sonora-reverb-mono.lv2" \
    --chain "$U_EQ" --chain "$U_COMP" --chain "$U_DELAY" --chain "$U_REV" \
    --quantum 128 --rate 48000 --callbacks 20000 --strict-time
```

Run it three times, in sequence, never in parallel. Keep the three `RESULT`
lines; the worst one is the record. Save the output under
`brain/research/` with a name that says the host and the date, and do not
commit it: the numbers go in the PR body (section 5).

- `--callbacks 20000` is 53 s of audio at q128 (ADR-0218 default: 20000
  callbacks x 2.667 ms). For a soak, use `--callbacks 200000` (about 9 min)
  after the three short runs pass.
- The aligned 2048 track is the bench's own `--aligned` chain. If `--aligned`
  is omitted the bench uses `default_aligned_chain()` (LSP limiter plus DPL,
  Debian packages). Exit 77 means one of those is not installed: install it or
  pass `--aligned` with what is installed, and say which in the record.
  Do not drop the aligned track to get a pass.

### 3b. UMC1820 + RT kernel rerun, same chain, same flags

Same command as 3a, on the installed system booted into the RT kernel, with
the UMC1820 connected and the engine stopped (the card's xrun count comes from
step 3c, a live session, not from the bench).

```
uname -v | grep -q PREEMPT_RT || echo "not an RT kernel: stop"
```

Record the card with `arecord -l` and the channel count
(`arecord -D hw:N,0 --dump-hw-params -d 1 /dev/null`). The UMC1820 is expected
to report 18 capture channels; if it reports fewer, the device check of
`tools/plugin-bench-hw.sh` refuses the run and that is the answer for now.

### 3c. Live session with the UMC1820 (xruns)

Only after 3b passes. Run the engine on the card at quantum 128 for at least
10 minutes with the 18 x 4 session loaded, then read the xrun and overrun
counts from the engine's control state. The source of that count is the
hook `tools/plugin-bench-hw.sh` expects (`SONORA_XRUN_CMD`); confirm which
control-state field prints it on the box before the run and write the
command in the record. Zero xruns and zero overruns are the criterion.

## 4. What to record, every run

From the `RESULT` line, verbatim:

| field | meaning | pass condition |
|---|---|---|
| `callbacks` | callbacks run | the N asked for |
| `p50_us`, `p99_us`, `max_us` | process() time | `max_us` < `budget_us` (2666.7) |
| `budget_us` | 2.667 ms at q128 | fixed |
| `misses` | callbacks over budget | 0 |
| `host_miss` | a plugin host missed its deadline (ADR-0063) | 0 |
| `drops` | plugin dropped for a block | 0 |
| `allocs` | allocations on the audio path | 0 |
| `lag`, `align_err` | aligned track vs dry tracks | `lag=0`, `align_err` tiny |
| `comp` | compensation applied | the aligned track's latency |
| `verdict`, `reasons` | the bench's own verdict | PASS |

Also record, per run:

- CPU: run the bench under `/usr/bin/time -v`, inside the slot:
  `tools/build-slot.sh /usr/bin/time -v "$BENCH" ...`. Take user+system
  seconds over wall seconds (CPU share) and the maximum resident size.
- Host: `hostname`, `uname -a`, CPU model (`grep -m1 'model name' /proc/cpuinfo`),
  RAM, power source, governor, `ulimit -l`/`-r`.
- The four plugin URIs and the aligned chain. The "in-tree mix" is a default
  until these are written down.
- Xruns and overruns (3c only): count and the time of the first one.
- Date (UTC), commit SHA of this branch, the exact command line.

Verdict per machine:

- **PASS**: three runs, each `verdict=PASS` with `--strict-time`, every field
  in the table at its pass condition, no xrun in 3c.
- **FAIL**: any run with `verdict=FAIL`, a miss, a drop or an xrun. Keep the
  output; it is evidence, not a reason to rerun until it passes.
- **NOT RUN**: any step not done, with the reason (no RT kernel, card not
  found, plugin missing, governor not `performance`).

## 5. Where to record it

- **Laptop and UMC1820 numbers go in the PR body** of the PR that runs them
  (ADR-0218 decision 5: the item is ticked on a laptop PASS run pasted in the
  PR). Paste the three `RESULT` lines and the host block verbatim.
- **The closure goes in ADR-0218**, under "Closure", with the two verdicts,
  the date and the commit. ADR-0293 is not on main, so ADR-0218 is the place.
- **The UMC1820 rerun belongs to OS packaging.** The `BACKLOG.md` line for it
  is the coordinator's to edit; the implementer names it in the PR body.
  Nothing in this sheet edits BACKLOG, progress or INDEX.
- This sheet is a runbook. Results do not go into it; they go in the two
  places above.

## 6. Known problems with the tooling (found while writing this sheet)

These are not fixed here (docs only). Each needs its own item.

1. **`tools/plugin-bench-hw.sh` cannot run the hardware pass as written.** It
   passes `--backend alsa`, `--alsa-period` and `--device`, which
   `sonora-graph-bench` does not accept (`graph_bench.cpp` prints
   "unknown or incomplete argument" and exits 2). It also passes no `--host`
   or `--chain`, so the bench refuses a real run (exit 2, "a real run needs
   --host and --chain"). After the preflight passes, the script's runs will
   fail with exit 2 and it will write a FAIL report. Until it is fixed, run
   the commands in section 3 by hand, and do not cite the script's report as
   a measurement.
2. **The bench has no ALSA backend.** Its paced driver is not the audio
   device. Section 3c is the only thing that exercises the card.
3. **`SONORA_XRUN_CMD` has no default source.** The script reads an xrun count
   from a hook; the engine's control-state field that prints it is not named
   in this repo's docs. Section 3c names it only after it is confirmed.

## 7. What is still unknown

- Whether 18 x 4 at q128 fits on the laptop (3a). Assumption until measured.
- Whether it fits on the UMC1820 with the RT kernel (3b, 3c). Assumption.
- Whether the in-tree chain (EQ, compressor, delay, reverb) is the mix the
  operator will use. ADR-0218 records it as a default.
- Whether the 2048-frame aligned track has the latency the spec assumes;
  `lag` and `comp` in the RESULT line are the evidence, not this sheet.
