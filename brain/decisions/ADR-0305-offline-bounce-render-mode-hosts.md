# ADR-0305: Offline bounce drives plug-in hosts in render mode

- Status: Accepted (contract). Host slice (S2) implemented in
  `plugins/host` (`src/render_setup.*`, `src/vst3_offline.*`, the LV2
  worker's synchronous mode; tests `plugin_host_render_mode_*`). The
  engine's render runner and loop (S3, 2026-11-21) implemented, see
  "S3 amendment". The interface (S4) amends the
  Status when they land.
- Date: 2026-11-20
- Plan: `planning/plans/engine.offline_bounce_with_inserts.md`
- Measurement: `brain/research/2026-11-20-offline-bounce-speed.md` (R0)
- Composes with: ADR-0012 (plug-in hosting, wire and region), ADR-0302
  (bounce range, warm-up), ADR-0017 Y2 (bridged plug-ins)

## Summary

The offline bounce runs plug-in inserts instead of refusing them. It never
reuses the live session's hosts: it spawns its own host per insert chain,
loaded from the snapshot's saved state, and tells each one
`SetRenderMode{render = true}` before Load (HostControl wire 5 -> 6). A
render host processes block N as soon as it is submitted, with no timer and
no deadline; the bounce thread waits for it (spin, then futex on
`done_word`, 10 s wall timeout per block) and aborts naming the plug-in on a
timeout or a host exit. A missed block is impossible in render mode. The
region layout (layout 1), the clock layout and the control protocol (107)
do not move. The interface learns that the engine can do it from the
capability `mix.bounce.offline_inserts` and which inserts can from the
catalog's existing `bridge` field (`api/bounce_offline.h`).

## Decision

1. **Own hosts.** One render host per chain (ADR-0012 §2), spawned by the
   bounce, killed at its end. Rejected: pausing and driving the live hosts
   (a hang or crash takes the live plug-ins with it, and their state after
   differs: reverb tails, LFO phase); a longer deadline in the live protocol
   (still a silent miss on a heavy plug-in); in-process hosting for offline
   (two hosting paths, a plug-in crash kills the engine). Cost accepted: one
   extra process per chain (R0: 30 to 45 ms each to Ready, 64 in parallel
   under 0.5 s) and about 8 MB RSS each, mostly shared libraries.
2. **Wire 6: `SetRenderMode`** (`contracts/plugin/.../render_mode.h`), type
   9, engine -> host, one bool. At most once, after EngineHello and before
   Load; anywhere else, or twice, is a protocol error (`RenderModeGate`).
   No reply: Loaded confirms the chain as before. A wire 5 host refuses the
   wire 6 EngineHello (exit kHostExitIncompatible) and the start-up
   `--version` check already disables hosting, so an old host can never
   render live by mistake; offline with inserts then falls back to the
   refusal at bounce check.
3. **Render mode semantics** (documented in `render_mode.h`): no timer
   pacing, no deadline, no heartbeat self-kill of a slow block. Each render
   host gets its own clock region in WakeMode::Futex, so a submit wakes
   that host alone: R0 measured one shared tick with `wake_all` at 2 to 6
   times the wall time for 8 to 32 hosts. Outcome Missed on a render channel
   is a contract violation. The engine side waits on the bounce thread,
   never an audio thread; the abort names the plug-in from
   `current_instance` / `refusal_instance`.
4. **Plug-in APIs.** VST3: `processMode = kOffline` in ProcessSetup and
   ProcessData; a plug-in that refuses `setupProcessing(kOffline)` is
   retried with kRealtime, still waited, and logged. LV2 has no offline
   flag and we invent no freewheel URID: the worker runs synchronously at
   the end of each run (a reply never a block late, which also makes LV2
   deterministic); an LV2 plug-in cannot tell.
5. **Which inserts can.** `plugin_offline_ok(PluginInfo)`: every native kind
   can; a Wine-bridged VST3 (`bridge != None`) is real time only, reason
   "'<name>' runs in real time only". Derived from a field the catalog has
   carried since protocol 3, so engine and interface read one rule and no
   protocol bump is needed. A per-insert field in a bounce-check reply (the
   plan's first sketch) was rejected: there is no such reply on the wire
   today, and adding one would bump the protocol for data the client
   already has.
6. **Capability `mix.bounce.offline_inserts`** in Hello::capabilities: an
   engine without it refuses mode=offline with an active insert, as today;
   the argument (`mode=offline`) does not change. Additive word, no protocol
   bump, like `mix.bounce.range` (ADR-0302).
7. **Defaults from R0** (not contract, recorded for S3): submit independent
   chains of one graph level as a wave, then wait for all (width capped at
   `hardware_concurrency()`); wait with a ~20 us spin then the futex; spawn
   all hosts first, then await Ready (30 s each); 10 s block timeout; block
   size equal to the live one; render hosts at normal priority (no
   SCHED_FIFO) so a bounce during playback never starves live audio.

## Consequences

- `kHostWireVersion` is 6; the hellos' golden bytes and the `--version` line
  ("... wire 6") moved with it. The engine and the host build from one tree,
  so they move together.
- Until S2 lands the host says wire 6 but has no render mode; the engine
  sends `SetRenderMode` only from S3's render hosting, which lands with S2
  in one feature PR, so no shipped engine sends it to a host that ignores it.
- `contracts/plugin/tests/fake_render_host.h` is the reference: a fake host
  honouring the mode, driven in `test_render_mode.cpp` by a waiting render
  loop (a slow plug-in never misses; a hang aborts on the budget with the
  instance named) and by a live loop (the same plug-in misses and faults).
- Not decided here: freeze/commit, AudioSuite-like clip processing,
  faster-than-real-time for real-time-only plug-ins.

## S3 amendment (engine, 2026-11-21)

- **The wave is the whole graph.** The render runner
  (`engine/control/include/sonora/render_chain_runner.h`) keeps the live
  client's depth-1 pipeline: a callback collects the block its node
  submitted in the previous callback and submits this one. That is what the
  host's `latency_frames` (chain + one IPC block) and the plan's PDC assume,
  so the file lines up as playback does. It also makes every chain of one
  callback independent of every other, so all hosts run in parallel between
  two `process()` calls and the bounce thread waits for all of them once,
  in `await_all()`. R0's per-level waves and their `hardware_concurrency()`
  cap are therefore not built: there is no level to wait between, and a cap
  would only serialise processes the scheduler already shares out.
- **No wait inside `Session::process()`.** `ChainRunner::run()` is
  `SONORA_RT` and must not block; the render runner honours that (it writes
  the region, collects, submits and wakes the host's own clock through
  `wake_all`, the audited call). The blocking wait (a ~20 us spin, then the
  futex on `done_word` in 50 ms slices that look at the process, 10 s per
  block) runs on the bounce thread between calls, so no RTSan scope or
  check is turned off for it.
- **Never a block twice.** The no-insert render re-seeks when the reader
  falls behind; with inserts that would feed a plug-in the same audio twice.
  The render instead asks the reader for the window at the playhead every
  half window and waits for it; a miss that still happens aborts.
- **PDC lead.** The render rolls `compensation_frames` earlier and maps the
  master's frame `p` to timeline `p - compensation`, so the file's first
  frame is compensated.
- **Mode.** `mix.bounce mode=offline` with an insert that runs in real time
  only becomes a real-time bounce, said as a notice
  ("bouncing in real time: '<name>' runs in real time only"); without
  hosting the offline request is refused with its reason, as before.
- **Seams.** `RenderHost`, `RenderHostFactory` and `RenderTiming`
  (`render_host.h`) are injected; the real ones spawn hosts through
  `HostSupervisor` with `SupervisorConfig::render_mode` (SetRenderMode
  between EngineHello and Load, one sealed clock per host in
  `WakeMode::Futex`, priority 0, Ready bound 30 s). Tests use in-process
  hosts on a fake clock.
