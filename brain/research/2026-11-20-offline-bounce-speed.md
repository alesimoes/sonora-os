# Offline bounce with inserts: speed, spawn, round trip and RAM (R0)

Date 2026-11-20. Measurement R0 of `planning/plans/engine.offline_bounce_with_inserts.md`
(ADR-0305 reserved, not yet written). Nothing in the tree was changed: the
benches are scratch programs, printed in the appendices.

## What was run, and where

- Machine: the owner's Ubuntu host, 16 logical CPUs, 61 GB RAM, Linux 7.0,
  native build (`build-r0`, Release, `-O3`; the host and the native bundles
  built by CMake in this worktree). Driver and hosts ran as `SCHED_OTHER`
  with memory not locked (memlock limit 8 MiB): these are not appliance
  figures, and there is no RT kernel.
- **The machine was not quiet.** Other agents were building the whole time:
  load average 19 to 35 during most runs, up to 71 in a few. Every table says
  which run it comes from. Where two runs of the same cell disagree, both are
  given. Run-to-run spread was 2 to 4 times for the same cell; do not read a
  single number as a promise. A re-run on a quiet machine is the first open
  item at the end.
- Three build cycles used: (1) `sonora-plugin-host`, `plugin_driver`,
  `sonora_test_lv2`, `sonora_native_bundles`; (2) `sonora_core`; (3) none.
  The scratch programs were compiled by hand against those libraries (a single
  translation unit each, `g++ -O2/-O3`).
- Plug-ins available here: Sonora's native LV2 bundles (28 kinds), Debian's
  `eg-amp`, the in-tree test plug-ins. **No** LSP, x42, VST3 or NAM plug-in is
  installed on this machine, so no third-party and no VST3 figure exists.

Three sources of numbers, kept apart:

1. What the specification says: contracts/plugin `protocol.h` and ADR-0012
   (cited below).
2. What the existing code does: read in the tree (cited with file and line).
3. What was measured here: the tables.

## Findings in one page

1. **Engine side, without any plug-in cost**: `Session::process` driven as
   fast as it goes, one InsertChain node per track with a free runner, is
   about 50 us per block for 1 track, 67 to 79 us for 8, 138 to 172 us for 32
   and 235 to 487 us for 100 (one block is 2667 us at 128 frames, 48 kHz), so
   the mix alone caps an offline bounce at roughly 5 to 19 times real time at
   100 to 32 tracks, before decoding the sources, resampling or writing the
   file (not measured). The bounce's Session has no graph scheduler
   (`engine/control/src/bounce.cpp` never sets one; default is the serial walk,
   `session.h` line 274), so the cost of nodes executed in this process adds
   up: 32 nodes burning 20 us each gave 942 us per block (3x real time).
2. **Per-block futex round trip to a host, one chain**: p50 5.6 us (eg-amp,
   a gain, quiet moment, load 23) to 10 to 20 us (native EQ) on a lightly
   loaded machine; 20 to 26 us at load 19 to 28; the host-reported worst DSP block
   is 9 to 110 us for the plug-ins tried. The plan's assumption "< 50 us per chain per block"
   **holds for the median** of a serialised chain with up to 32 hosts under
   load 20 (p50 20 to 40 us, mean wall per chain-block 15 to 70 us), and **does
   not hold for the tail**: p99 is 0.4 to 1.4 ms and the worst block 5 to 50
   ms under load, because a sleeping host process has to be scheduled.
3. **A shared clock is the wrong wake for render mode.** The session clock's
   tick is one futex word with `wake_all`; with N hosts on one clock every
   submit wakes all N, each looks at its own `submitted_block` and goes back
   to sleep. Measured with serial chains, shared against one clock per host:
   host CPU per chain-block 51 to 64 us against 16 to 28 us (8 hosts) and 177
   to 227 us against 29 to 34 us (32 hosts); wall 2 to 6 times worse. Each
   render host needs its own wake word (S0/S2 decision).
4. **Batching independent chains** (submit the whole wave, then wait for the
   whole wave) is neutral at 1 chain, mixed for 8 cheap chains, and large for
   many chains or heavy plug-ins: 32 cheap EQs, 3.0 to 4.6 us per chain-block
   batched against 22 to 141 serial (clean-ish run), 23 to 43 against 47 to 64
   in the loaded run; 8 reverbs best 15.6 us batched against 45 serial. The
   cheap-chain case at 8 hosts is dominated by wake-up latency (p50 per wave
   220 to 880 us for 8 chains), not by DSP.
5. **Spawn**: one host to Ready 18 to 60 ms (typically 30 to 45) with the
   engine's Load path; 64 hosts spawned in parallel were all Ready in 330 to
   450 ms (load about 30). State restore of a small state costs nothing visible
   over a spawn (43 to 61 ms against 18 to 120 ms).
6. **RAM**: a host with one native plug-in is 7.6 to 8.5 MB RSS (1.6 to 2.2 MB
   anonymous, about 6 MB file-backed libraries shared with the live hosts'
   page cache); outliers `delay` 15.9 MB (9.9 anonymous) and `cab` 10.8 MB
   (4.8 anonymous). 64 hosts: 501 MB RSS, 110 MB anonymous. Growth during a
   bounce was 0 to 0.2 MB per host.

## Recommended defaults for S3 (RenderChainRunner / RenderHosting)

These are recommendations from the measurements above; the ones marked
provisional need the quiet-machine re-run.

| Setting | Recommendation | Evidence |
|---|---|---|
| Wake per render host | Its own futex word (own clock region, or the channel's submit word); never `wake_all` on the session tick | finding 3, measured |
| Batching | Wave = the independent chains of one graph level: submit all, then wait all; width capped at `hardware_concurrency()` (16 here); a wave of 1 degrades to submit and wait. A constant in `RenderChainRunner`, not an option and not a contract | findings 2 and 4; neutral at width 1, wins with many or heavy chains; cheap 8-chain case is a wash (provisional) |
| Wait | Bounded spin of about 20 us on `idle()`, then futex wait with the 10 s wall timeout (provisional: one run, load 23) | serial, 8 hosts: p50 12.9 us with spin against 21 to 36 without (m3, m4), engine CPU 13.8 us against 6 to 11 |
| Spawn | All hosts started first, then all awaited; Ready timeout 30 s per host is more than 60 times the worst seen (450 ms for 64) | finding 5 |
| Block timeout | 10 s as planned; the worst block seen was 54 ms at load 70 | measured |
| RAM | No pre-check needed for natives up to about 100 hosts (about 0.8 GB RSS gross, about 0.2 GB anonymous); report each host's `VmRSS` after Ready in the bounce log; abort only on a spawn or Ready failure, as planned. Third-party plug-ins with sample libraries are unmeasured | finding 6 |
| UI speed text | Show x-real-time as measured by the loop; do not promise a figure: 1x to 10x was seen, and 32 serial chains under load reached about 1x | tables |
| Default mode | Offline stays the default regardless of speed, as the plan says: no run lost a block (0 failures in every cell) | all cells |

Expected speed, a model fed with the measured numbers (an estimate, not a
measurement): per block, wall ~ engine mix (0.07 to 0.5 ms for 8 to 100
tracks) + sum over waves of (slowest chain's DSP + wake latency of about 20
to 40 us, up to 1 ms in the tail). For 32 inserts of an EQ-class plug-in
(about 25 us of DSP) serialised: 0.16 + 32 x (25 + 20) = 1.6 ms, about 1.7x
real time (the measured 32-host serial cells gave 0.9x to 3.8x); batched the
wave costs the slowest p50 wave latency, 0.07 to 1 ms measured, so about 2x
to 11x. A 213 s bounce is 79 950 blocks: at 1.6 ms per block it takes 128 s,
at 0.4 ms 32 s.

## 1. x-real-time of the insert path

### 1a. Engine alone (`bench_engine`, load 11 to 18)

`Session::process` offline, 128 frames, tracks in monitor-input mode, no
regions, one InsertChain node per track run by a fake runner (copies in to
out; `busy` burns that much CPU per node), default (serial) scheduler. 20000
blocks (6000 for busy runs).

| tracks | chains | busy per node | us per block | x real time |
|---|---|---|---|---|
| 1 | 0 | 0 | 50.0 | 53 |
| 1 | 1 | 0 | 50.3 | 53 |
| 8 | 0 | 0 | 67.2 | 40 |
| 8 | 1 | 0 | 79.0 | 34 |
| 32 | 0 | 0 | 160.7 | 17 |
| 32 | 1 | 0 | 171.5 and 138.1 | 16 and 19 |
| 100 | 0 | 0 | 349.0 | 8 |
| 100 | 1 | 0 | 487.1 and 234.7 | 5 and 11 |
| 8 | 1 | 20 us | 199.4 | 13 |
| 8 | 1 | 50 us | 464.0 | 6 |
| 32 | 1 | 20 us | 942.1 | 3 |
| 32 | 1 | 50 us | 2254.0 | 1.2 |

The 50 us for one track is a fixed per-block cost of the Session. This is
`process()` only: the disk reader, decoding, sample-rate conversion, the
Sink's encoding and the file write of `bounce_offline` are not in it.

### 1b. Protocol path to real hosts (`obench`, a scenario added to a scratch copy of plugin_driver)

Per block the driver submits (copy into the region, `submit_block`, clock
tick, futex wake) and sleeps on `done_word` until `completed_block` catches
up, then copies the output out: exactly the engine half the RenderChainRunner
would do, with the futex wake the engine's `PluginClient` has gated off
(`kHostWakeEnabled = false`, `protocol.h` line 342; `engine/plugin_client/src/rt.cpp`
line 109), so this path cannot be reached through `PluginClient` today and the
bench uses the driver's own `Host` class. HostControl was on (Hello, Load,
Loaded), stereo regions, one plug-in per host unless K says otherwise.
Chains in "serial" mode are submitted and waited one after the other (what
the graph order forces for dependent chains); "batch" submits N then waits N.
"own" is one clock region per host, "shared" is one for all.

Run `m3` (3 repetitions per cell, load 19 to 29), cheap native EQ unless
noted; "wall per chain-block" is wall time of the loop divided by blocks x chains, so
it includes the driver's copies and everything. Medians, with the best
repetition in brackets:

| cell | x real | wall us per chain-block | round trip p50 us | host CPU us per chain-block |
|---|---|---|---|---|
| 1 host serial, own | 125 (182) | 21 (15) | 16 (11) | 12.5 |
| 1 host batch, own | 90 (153) | 30 (17) | 19 (12) | 15 |
| 8 hosts serial, own | 8.6 (14.7) | 39 (23) | 21 (21) | 16 |
| 8 hosts serial, shared | 2.8 (3.0) | 120 (110) | 64 (41) | 51 |
| 8 hosts batch, own (per wave) | 4.5 (12.8) | 74 (26) | 236 (74) | 20 |
| 8 hosts batch, shared | 6.5 (21) | 51 (16) | 230 (80) | 20 |
| 32 hosts serial, own | 0.9 (3.8) | 88 (22) | 36 (20) | 29 |
| 32 hosts serial, shared | 0.5 (2.4) | 165 (35) | 82 (33) | 177 |
| 32 hosts batch, own (per wave) | 25 (28) | 3.3 (3.0) | 89 (72) | 14.5 |
| 32 hosts batch, shared | 13 (26) | 6.2 (3.2) | 122 (93) | 16 |
| 8 reverbs serial, own | 3.7 (7.4) | 91 (45) | 74 (38) | 67 |
| 8 reverbs batch, own | 3.6 (21) | 92 (16) | 532 (101) | 78 |

Same cells repeated, run `m4` (load 19 to 71, the worst of the session):
1 host serial 70 us (59), 8 serial own 70 (54), 8 serial shared 139 (123),
8 batch own 45 (39), 32 serial own 64 (47), 32 serial shared 338 (329), 32
batch own 43 (23), 8 reverbs serial own 293 (114), 8 reverbs batch own 149
(28). Every figure above is a mean wall per chain-block; the ordering of the
cells holds in both runs except batch against serial for 8 cheap chains (batch
worse in `m3`, better in `m4`).

Earlier single runs (`m1`, `m2`; load 23 to 75, same driver) with 1 to 64
hosts and chains of one EQ, serial then batch, own clock: x real time 94 and
81 (1 host), 14 and 15 (4), 2.8 and 6.6 (16), 2.0 and 3.7 (64) in `m2`; 43.6,
4.4, 1.2, 0.5 (serial 1, 4, 16, 64) in `m1`, which ran at load 33 to 34 for
those cells.
8 hosts with 4 EQs each: 10.9x serial, 17.8x batch (`m2`). Different plug-ins
at n = 1, load about 23, 20000 blocks, serial, own clock: eg-amp 306x, EQ
199x, compressor 119x, reverb 68x, mastering 67x (round trip p50 5.6, 10.0,
18.7, 35.4, 34.0 us; host-reported worst DSP block 8.7, 25.5, 50.4, 83.6,
110.6 us).

Single-host sweep over all 28 native stereo bundles (`natives.csv`, 3 reps
each, load rising from 13 to about 30 during the sweep, so the alphabetically
later plug-ins are the more disturbed): x real time 20 to 115, wall per block
23 to 138 us. Not a plug-in cost ranking.

Correctness of the run itself: failures 0 in every cell (no block missing,
every host answered inside the 10 s bound), and the hosts stayed `Ready`.

## 2. Spawn and state load

`Host::start` to `HostState::Ready` plus the HostControl Hello/Loaded check,
measured from just before the fork. The host is `sonora-plugin-host` as the
engine starts it, `--control-fd`.

| case | result | load |
|---|---|---|
| 1 host, eg-amp / EQ / compressor / reverb / mastering | 18.5 / 20.0 / 23.6 / 24.3 / 20.3 ms | about 23 |
| 1 host, 21 native kinds, sweep `natives.csv`, median of 3 | 30 to 58 ms (cab 44, delay 58) | 13 rising |
| 1 host, the last 7 kinds of the same sweep | 90 to 240 ms | about 30 or more: disturbed |
| 4, 8, 16 hosts in parallel, all Ready | 66 to 142, 142 to 237, 114 to 211 ms | 20 to 30 |
| 64 hosts in parallel, all Ready | 327 to 450 ms; per host 98 to 360 ms | about 30 |
| 1 host with a 190-byte state blob (`urn:sonora:test#state`), 5 starts | 61.0, 45.7, 56.5, 56.0, 43.1 ms, state `Restored`; the first start of the same run took 122 ms | about 23 |

Spawning in parallel scales: 64 hosts took about 10 times one host, not 64
times. Larger states (sample libraries, neural models) were not measured: no
such plug-in is installed. The native bundles keep no state of their own
(`GetState` answered Empty or was refused for EQ, compressor, reverb, mastering, eg-amp; the driver does not tell which), so
the state path was exercised only with the test plug-in.

## 3. Per-block round trip between engine and N serialised hosts

See 1b for the table. Reading:

- Mechanism (spec, `protocol.h` lines 155 to 180 and `plugins/host/src/main.cpp`
  lines 960 to 990): in futex mode the host reads `tick`, then
  `submitted_block`, runs the block if new, else `FUTEX_WAIT` on `tick` (100 ms
  timeout). The engine publishes one tick per callback and `wake_all`s it. So a
  tick is shared by every host on that clock.
- Measured: a quiet round trip of one chain is about 5 to 10 us over the DSP
  time (eg-amp: p50 5.6 us with 8.7 us worst DSP); at 8 to 32 hosts and load
  20 the p50 of a serial chain is 20 to 40 us, mean wall 23 to 88 us per
  chain-block, p99 0.4 to 1.4 ms. The figure the plan assumed (< 50 us) is a
  median figure; plan the tail instead: a bounce of 80 000 blocks x 32 chains
  has 2.5 million waits, so the p99.9 (about 5 ms here) happens thousands of
  times, and it is why a mean of 60 to 90 us shows up against a p50 of 36.
- Shared against own clock: finding 3 in the summary. The cost is host CPU and
  wake storms, not DSP.
- Batching: see recommendations; the batch rows show it is a parallelism win
  (DSP of independent hosts overlapped on 16 cores) and a wake-latency loss
  for cheap chains, so its value grows with plug-in weight and chain count.
- Spin before sleeping, one run, 8 hosts serial, load 23, own clock:
  15.8 us per chain-block, p50 12.9 us, against 39 and 70 us (p50 21 and 36 us)
  for the same cell without spin in `m3` and `m4`; engine CPU 13.8 us against
  6.4 and 10.7. Batch with spin in the same run (57 us) was
  ruined by load and is not usable.

## 4. RAM of a second copy

`VmRSS`, `RssAnon`, `RssFile` of the host process from `/proc/<pid>/status`
(`smaps_rollup` is unreadable for the host: it is dumpable-off and sandboxed),
read when Ready and again after the run. Per host: eg-amp 7.5 MB (1.6 anon),
EQ 7.8, compressor 7.6, reverb 8.1 to 8.2 (2.1), mastering 8.4 to 8.5 (2.2),
cab 10.8 (4.8), delay 15.9 (9.9). With 8, 16, 32, 64 hosts: 63, 126, 251, 502
MB RSS in total, 14, 28, 55, 110 MB anonymous. The file-backed part (about 6
MB) is the host binary, lilv and the system libraries: shared with the live
session's hosts through the page cache, so the real added memory of the second
copy is the anonymous part, the plug-in's own buffers and the channel regions
(shared memory, not in `RssAnon`). Not measured: plug-ins with sample sets,
convolution reverb IRs, neural amp models, VST3 bundles.

## What is not determined (open)

1. The quiet-machine figures. Every number above is from a machine at load 13
   to 71. Re-run `obench` (appendix A) on an idle machine or the appliance
   before S3 fixes the spin budget; the batching verdict for cheap chains
   (8 hosts) and the spin gain rest on it.
2. Whole-bounce speed: the Sink (encode, write), disk reads, source decoding
   and resampling of `bounce_offline` were not in any bench; 1a is `process()`
   only. The first real number is S3's.
3. Third-party and VST3 plug-ins: none installed here. Their spawn (VST3
   bundle scan and load, big libraries), state load (sample sets) and RAM are
   unknown. A VST3 test plug-in exists in-tree (`sonora_test_vst3`) but was not
   run.
4. Whether `PluginClient`'s `process_chain` can be reused for render mode:
   it is depth 1 (the block returned is the previous callback's) and its wake
   is compile-time gated off, so the figures are for a purpose-built blocking
   submit and collect, as the plan's `RenderChainRunner` says.
5. Timer-paced hosts (the current default): not measured. By the code
   (`main.cpp` pacer, `protocol.h` Timer mode) such a host wakes on its guess
   of the next callback, so its speed is bound to the period, about 1x.
6. Realtime priority: the driver and hosts ran `SCHED_OTHER`. The plan wants
   render hosts at normal priority too, which is what was measured; with the
   live session playing at the same time (a case the plan allows) there is no
   measurement at all.
7. Whether the graph-level batching works with real PDC and sends/side-chain
   keys: the benches use independent chains with no edges.

## Reproduction

Commands (a scratch directory, not committed):

    # build (through tools/build-slot.sh --detach, collected with build-wait.sh)
    cmake -S . -B build-r0 -G Ninja -DCMAKE_BUILD_TYPE=Release
    ninja -C build-r0 sonora-plugin-host plugin_driver sonora_test_lv2 sonora_native_bundles sonora_core
    # appendix A: insert obench.inc before "int scenario_control(" in
    # plugins/host/tests/plugin_driver.cpp, add the dispatch line, compile with the
    # flags of `ninja -t commands plugin_driver` (-O2), link the same libraries
    OB_N=8 OB_MODE=batch OB_CLOCKS=own OB_BLOCKS=5000 ./driver_r0 --host build-r0/sonora-plugin-host \
      --bundle build-r0/native/lv2/sonora-eq.lv2 --scenario obench --chain urn:sonora:native:eq --channels 2
    # appendix B
    ./bench_engine TRACKS WITH_CHAIN BUSY_US BLOCKS

Environment knobs of `obench`: `OB_N` hosts, `OB_K` plug-ins per host, `OB_MODE`
serial or batch, `OB_CLOCKS` own or shared, `OB_BLOCKS`, `OB_CH`, `OB_SPIN`
(spin iterations before the futex wait), `OB_STATE=1` (save a state, then
start hosts with it), `OB_CONTROL`.
Raw output of the runs is not stored: the summary tables above are the record.

## Appendix A: scratch scenario `obench` (not production code)

```cpp
// ---- R0 bench (scratchpad only; not production). Parameters from the environment:
// OB_N hosts, OB_K plugins per host chain, OB_MODE serial|batch, OB_CLOCKS own|shared,
// OB_BLOCKS blocks, OB_CH channels, OB_SPIN spin iterations before futex sleep, OB_STATE=1 save+restore state.
long envl(const char* k, long d) { const char* v = std::getenv(k); return v ? std::atol(v) : d; }
std::string envs(const char* k, const char* d) { const char* v = std::getenv(k); return v ? v : d; }

struct Mem { long rss_kb = 0, pss_kb = 0, priv_kb = 0; };
Mem mem_of(pid_t pid) {
    // smaps_rollup is not readable for the host (dumpable=0 / sandbox); status is.
    Mem m;
    char p[64];
    std::snprintf(p, sizeof p, "/proc/%d/status", int(pid));
    if (std::FILE* f = std::fopen(p, "r")) {
        char line[256];
        while (std::fgets(line, sizeof line, f)) {
            long v;
            if (std::sscanf(line, "VmRSS: %ld kB", &v) == 1) m.rss_kb = v;
            else if (std::sscanf(line, "RssAnon: %ld kB", &v) == 1) m.pss_kb = v;   // anon (private)
            else if (std::sscanf(line, "RssFile: %ld kB", &v) == 1) m.priv_kb = v;  // file-backed (shared libs, plugin .so)
        }
        std::fclose(f);
    }
    return m;
}

double cpu_s_of(pid_t pid) {
    char p[64];
    std::snprintf(p, sizeof p, "/proc/%d/stat", int(pid));
    double r = 0;
    if (std::FILE* f = std::fopen(p, "r")) {
        char buf[2048];
        if (std::fgets(buf, sizeof buf, f)) {
            const char* c = std::strrchr(buf, ')');
            unsigned long ut = 0, st = 0;
            if (c) std::sscanf(c + 2, "%*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %lu %lu", &ut, &st);
            r = double(ut + st) / double(sysconf(_SC_CLK_TCK));
        }
        std::fclose(f);
    }
    return r;
}
double self_cpu_s() {
    timespec ts;
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts);
    return double(ts.tv_sec) + double(ts.tv_nsec) / 1e9;
}

bool wait_done(Host& h, uint64_t spin, uint64_t timeout_ns) {
    for (uint64_t i = 0; i < spin; ++i) if (h.idle()) return true;
    const uint64_t end = monotonic_ns() + timeout_ns;
    for (;;) {
        const uint32_t seen = h.h->done_word.load(std::memory_order_acquire);
        if (h.idle()) return true;
        const uint64_t now = monotonic_ns();
        if (now > end || !h.alive()) return false;
        wait_for_change(h.h->done_word, seen, std::min<uint64_t>(end - now, 100'000'000));
    }
}

int scenario_obench(const Args& a0) {
    Args a = a0;
    a.control = envl("OB_CONTROL", 1) != 0;
    const uint32_t n = uint32_t(envl("OB_N", 1)), k = uint32_t(envl("OB_K", 1));
    const uint64_t blocks = uint64_t(envl("OB_BLOCKS", 20000));
    const uint32_t ch = uint32_t(envl("OB_CH", 2));
    const uint64_t spin = uint64_t(envl("OB_SPIN", 0));
    const std::string mode = envs("OB_MODE", "serial"), clocks = envs("OB_CLOCKS", "own");
    const std::string plug = a.chain.empty() ? kEgAmp : a.chain[0];
    std::vector<std::string> chain(k, plug);
    std::vector<std::unique_ptr<Clock>> ck;
    std::vector<std::unique_ptr<Host>> hosts;
    const uint32_t nclk = clocks == "shared" ? 1 : n;
    for (uint32_t i = 0; i < nclk; ++i) {
        ck.push_back(std::make_unique<Clock>());
        if (!ck.back()->create(plugin::WakeMode::Futex, {}, a.rate)) return 1;
    }
    // spawn: all started, then all awaited (what RenderHosting would do)
    const uint64_t t0 = monotonic_ns();
    std::vector<uint64_t> started(n);
    for (uint32_t i = 0; i < n; ++i) {
        hosts.push_back(std::make_unique<Host>());
        Host::StartOptions o;
        o.channels = ch;
        started[i] = monotonic_ns();
        if (!hosts[i]->start(a, *ck[clocks == "shared" ? 0 : i], chain, o)) return 1;
    }
    std::vector<double> ready_ms(n);
    for (uint32_t i = 0; i < n; ++i) {
        const auto s = hosts[i]->wait_ready(30'000'000'000ull);
        if (s != plugin::HostState::Ready) { std::printf("host %u not ready\n", i); return 1; }
        if (hosts[i]->controlled()) hosts[i]->check_handshake(s);
        ready_ms[i] = (monotonic_ns() - started[i]) / 1e6;
    }
    const double all_ready_ms = (monotonic_ns() - t0) / 1e6;
    Mem sum_ready;
    for (auto& h : hosts) { Mem m = mem_of(h->pid()); sum_ready.rss_kb += m.rss_kb; sum_ready.pss_kb += m.pss_kb; sum_ready.priv_kb += m.priv_kb; }
    std::printf("OB n=%u k=%u plug=%s ch=%u mode=%s clocks=%s spin=%llu blocks=%llu\n", n, k, plug.c_str(), ch,
                mode.c_str(), clocks.c_str(), (unsigned long long)spin, (unsigned long long)blocks);
    std::printf("  spawn: all %u ready after %.1f ms; per host from its start: min %.1f p50 %.1f max %.1f ms\n", n, all_ready_ms,
                *std::min_element(ready_ms.begin(), ready_ms.end()), percentile(ready_ms, 50),
                *std::max_element(ready_ms.begin(), ready_ms.end()));
    std::printf("  mem at Ready (sum of %u hosts): RSS %ld kB (anon %ld kB, file %ld kB); per host RSS %ld kB anon %ld kB file %ld kB\n",
                n, sum_ready.rss_kb, sum_ready.pss_kb, sum_ready.priv_kb, sum_ready.rss_kb / n, sum_ready.pss_kb / n, sum_ready.priv_kb / n);

    Signal sig(ch);
    std::vector<Signal> outs;
    for (uint32_t i = 0; i < n; ++i) outs.emplace_back(ch);
    std::vector<double> rtt;
    rtt.reserve(blocks * (mode == "serial" ? n : 1));
    uint64_t fails = 0;
    std::vector<double> cpu0;
    for (auto& h : hosts) cpu0.push_back(cpu_s_of(h->pid()));
    const double self0 = self_cpu_s();
    const uint64_t w0 = monotonic_ns();
    for (uint64_t b = 0; b < blocks; ++b) {
        sig.sine(b, 997.0, 0.1f);
        if (mode == "serial") {
            for (uint32_t i = 0; i < n; ++i) {
                Host& h = *hosts[i];
                const uint64_t t = monotonic_ns();
                Clock& c = *ck[clocks == "shared" ? 0 : i];
                c.begin(t);
                if (!h.submit(sig.in.data(), kBlock, b)) { ++fails; continue; }
                c.end();
                if (!wait_done(h, spin, 10'000'000'000ull)) { ++fails; continue; }
                h.read_output(outs[i].out.data(), kBlock);
                rtt.push_back((monotonic_ns() - t) / 1e3);
            }
        } else {  // batch: every independent chain submitted, one tick, then all waited
            const uint64_t t = monotonic_ns();
            for (uint32_t i = 0; i < n; ++i) {
                Clock& c = *ck[clocks == "shared" ? 0 : i];
                c.begin(t);
                if (!hosts[i]->submit(sig.in.data(), kBlock, b)) { ++fails; continue; }
                if (clocks != "shared") c.end();
            }
            if (clocks == "shared") ck[0]->end();
            for (uint32_t i = 0; i < n; ++i) {
                if (!wait_done(*hosts[i], spin, 10'000'000'000ull)) { ++fails; continue; }
                hosts[i]->read_output(outs[i].out.data(), kBlock);
            }
            rtt.push_back((monotonic_ns() - t) / 1e3);
        }
    }
    const double wall_s = (monotonic_ns() - w0) / 1e9;
    const double self_cpu = self_cpu_s() - self0;
    double hosts_cpu = 0;
    for (std::size_t i = 0; i < hosts.size(); ++i) hosts_cpu += cpu_s_of(hosts[i]->pid()) - cpu0[i];
    const double audio_s = double(blocks) * kBlock / a.rate;
    std::printf("  run: %.3f s wall for %.2f s of audio per host (%u hosts x %u plugins): %.1fx real time; %.2f us per chain per block; failures %llu\n",
                wall_s, audio_s, n, k, audio_s / wall_s, wall_s * 1e6 / double(blocks) / n, (unsigned long long)fails);
    std::printf("  %s round trip us: p50 %.1f p90 %.1f p99 %.1f max %.1f (n=%zu)\n", mode == "serial" ? "per chain" : "per block (all chains)",
                percentile(rtt, 50), percentile(rtt, 90), percentile(rtt, 99), rtt.empty() ? 0.0 : *std::max_element(rtt.begin(), rtt.end()), rtt.size());
    std::printf("  CPU per chain per block (load-independent-ish): engine side %.2f us, hosts %.2f us (clock tick resolution 10 ms)\n", self_cpu * 1e6 / double(blocks) / n, hosts_cpu * 1e6 / double(blocks) / n);
    uint64_t worst_host = 0;
    for (auto& h : hosts) worst_host = std::max<uint64_t>(worst_host, h->h->worst_block_ns.load());
    std::printf("  host-reported worst block (DSP only) %.1f us\n", worst_host / 1e3);
    Mem sum_run;
    for (auto& h : hosts) { Mem m = mem_of(h->pid()); sum_run.rss_kb += m.rss_kb; sum_run.pss_kb += m.pss_kb; sum_run.priv_kb += m.priv_kb; }
    std::printf("  mem after run (sum): RSS %ld kB (anon %ld kB, file %ld kB); per host RSS %ld kB\n", sum_run.rss_kb, sum_run.pss_kb, sum_run.priv_kb, sum_run.rss_kb / n);

    if (envl("OB_STATE", 0) && n >= 1) {
        pc::State saved;
        Host& h0 = *hosts[0];
        if (request_state(h0, 1, 0, saved) && saved.status == pc::StateStatus::Ok) {
            std::printf("  state blob: %zu bytes\n", saved.bytes.size());
            Clock c2;
            c2.create(plugin::WakeMode::Futex, {}, a.rate);
            for (int rep = 0; rep < 5; ++rep) {
                Host h2;
                Host::StartOptions o;
                o.channels = ch;
                o.states = {saved.bytes};
                const uint64_t s = monotonic_ns();
                if (!h2.start(a, c2, chain, o)) break;
                const auto st = h2.wait_ready(30'000'000'000ull);
                if (h2.controlled()) h2.check_handshake(st);
                std::printf("  spawn+Load(with %zu-byte state)+Ready: %.1f ms (state %s)\n", saved.bytes.size(), (monotonic_ns() - s) / 1e6,
                            h2.loaded().instances.empty() ? "?" : (h2.loaded().instances[0].state == pc::StateResult::Restored ? "Restored" : "not restored"));
            }
        } else std::printf("  no state blob (Empty or refused)\n");
    }
    return 0;
}
```

## Appendix B: scratch bench `bench_engine` (not production code)

```cpp
// R0 scratch bench (not production): Session::process driven offline (as fast as it will go) with
// T tracks each carrying a bound InsertChain node, run by a fake runner that copies in -> out and
// optionally burns BUSY_US of CPU per node (stand-in for the DSP a host would do).
// Shape follows engine/core/tests/test_chain_end.cpp. Session's default graph scheduler (worker threads).
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "playback_test.h"
#include "sonora/insert_chain_runner.h"
#include "sonora/plan_graph.h"
#include "sonora/session.h"

using namespace sonora;

static double g_busy_us = 0;

class FakeRunner final : public InsertChainRunner {
public:
    void begin(uint64_t) noexcept SONORA_RT override {}
    void end() noexcept SONORA_RT override {}
    uint32_t block_frames() const noexcept SONORA_RT override { return 0; }
    void skip(const PlanNode&, float* const out[2], uint32_t frames) noexcept SONORA_RT override {
        for (uint32_t i = 0; i < frames; ++i) out[0][i] = out[1][i] = 0.0f;
    }
    void run(const PlanNode&, const float* const in[2], float* const out[2], uint32_t frames,
             const ChainParamEvent*, uint32_t) noexcept SONORA_RT override {
        for (uint32_t i = 0; i < frames; ++i) {
            out[0][i] = in[0][i];
            out[1][i] = in[1][i];
        }
        if (g_busy_us > 0) {
            const auto end = std::chrono::steady_clock::now() + std::chrono::nanoseconds(int64_t(g_busy_us * 1000));
            while (std::chrono::steady_clock::now() < end) {
            }
        }
    }
};

int main(int argc, char** argv) {
    const uint32_t tracks = argc > 1 ? uint32_t(std::atoi(argv[1])) : 8;
    const bool with_chain = argc > 2 ? std::atoi(argv[2]) != 0 : true;
    g_busy_us = argc > 3 ? std::atof(argv[3]) : 0;
    const uint32_t blocks = argc > 4 ? uint32_t(std::atoi(argv[4])) : 20000;
    const uint32_t frames = 128;
    SessionConfig cfg;
    cfg.dir = "bench_engine_unused";
    cfg.track_count = int(tracks);
    cfg.ring_seconds = 0.1;
    cfg.playback.chunk_frames = 256;
    cfg.playback.window_seconds = 0.02;
    cfg.playback.pool_chunks = 64;
    cfg.playback.max_block_frames = 256;
    cfg.playback.max_buses = 2;
    Session s(cfg);
    for (auto& t : s.tracks()) t->set_monitor(Track::Monitor::Input);
    FakeRunner runner;
    s.set_insert_chains(&runner);
    DelayLinePool pool(s.delay_lines());
    std::vector<ChainBinding> chains(tracks);
    for (uint32_t i = 0; i < tracks; ++i) {
        chains[i].active = with_chain;
        chains[i].chain_id = 900 + i;
        chains[i].channel_slot = i;
        chains[i].param_store = i;
        chains[i].node_state = i;
    }
    PlaybackPlan* p = playback_test::chain_plan(s, chains, pool, nullptr, nullptr, 2);
    if (!playback_test::publish_plan(s, p)) { std::printf("publish failed\n"); return 1; }
    std::vector<float> in[2], out[2];
    const float* ip[2];
    float* op[2];
    for (int c = 0; c < 2; ++c) { in[c].assign(frames, 0.25f); out[c].assign(frames, 0.f); ip[c] = in[c].data(); op[c] = out[c].data(); }
    backend::AudioBlock b{};
    b.inputs = ip; b.input_count = 2; b.outputs = op; b.output_count = 2; b.nframes = frames;
    backend::ProcessCallback& cb = s;
    uint64_t at = 1'000'000'000;
    for (int i = 0; i < 200; ++i) { b.callback_ns = at; at += 2'666'667; cb.process(b); }
    const auto t0 = std::chrono::steady_clock::now();
    for (uint32_t i = 0; i < blocks; ++i) { b.callback_ns = at; at += 2'666'667; cb.process(b); }
    const double wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    const double audio = double(blocks) * frames / 48000.0;
    std::printf("engine: tracks=%u chains=%d busy=%.1fus/node blocks=%u: %.3f s wall for %.1f s audio = %.0fx real time; %.2f us per block; %.3f us per track-block; unrun_chain_blocks=%llu out0=%.3f\n",
                tracks, with_chain ? 1 : 0, g_busy_us, blocks, wall, audio, audio / wall, wall * 1e6 / blocks, wall * 1e6 / blocks / tracks,
                (unsigned long long)s.unrun_chain_blocks(), double(out[0][0]));
    return 0;
}
```
