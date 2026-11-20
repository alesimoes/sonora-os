# Plan: engine.offline_bounce_with_inserts - offline bounce runs plug-in inserts

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect, 2026-11-20

Owner request (2026-11-20): "let's make the offline bounce work with
plug-ins". Today `bounce_check` and `bounce_offline` refuse any session with an
active insert (`engine/control/src/bounce.cpp`, `any_active_insert`, the
"offline bounce does not run plug-in inserts" error), so every real mix bounces
in real time. The owner's 213 s real-time bounce of 2026-11-20 has ~33 ms
digital-silence gaps (79.7, 80.2, 81.0, 81.9 s, more at 166-171 s) from blocks
the hosts missed under load (ADR-0012 §3: a miss plays silence).

How it fits the neighbours (no duplication):
- `ui.bounce_range` (ADR-0302, plan on main): owns range, tail and warm-up
  (pre-roll) and its S1 splits `bounce.cpp`. This plan builds on that split and
  on its `RangePlan`; the warm-up it renders and discards is what warms the
  plug-ins here. This plan adds no range, tail or pre-roll option.
- `ui.bounce_result` (PR in the queue): reports real-time dropouts. It stays
  the safety net of the Real time mode; offline makes a dropout impossible
  instead of reported.

## 1. Goal and user experience  (architect)
1. The user opens Bounce Mix on a session with plug-in inserts. Mode shows
   Offline selected (default when every active insert can render offline),
   Real time still offered.
2. Bounce: the progress bar moves faster than real time (see §12 speed);
   the file is written; no block can be missing.
3. A plug-in that stops answering (no output within the wall timeout,
   default 10 s for one block) aborts the bounce: "offline bounce stopped:
   plug-in '<name>' on track '<track>' did not answer for 10 s; nothing was
   kept". The partial `.render` is deleted, like any failed bounce.
4. A host that crashes mid-render: same abort, message names the plug-in.
5. An insert that cannot render offline (a real-time-only kind, §5) leaves
   Offline disabled with the reason shown under the Mode choice
   ("'<name>' runs in real time only"); Real time is selected.
6. Result equals a clean real-time bounce of the same session: same PDC
   alignment, same tails (ADR-0302 tail), same automation.
Out of scope: freeze/commit of tracks, offline processing of a single clip
(AudioSuite-like), parallel rendering of independent chains on several
cores beyond what the graph workers already do, faster-than-real-time for
real-time-only plug-ins.
Acceptance: QA scenarios of §8 pass; the refusal string is gone from
`bounce.cpp` except for the real-time-only case.

## 2. Design  (visual-designer)
N/A - no new screen. BounceWindow keeps its Mode choice; the only new element
is the one-line reason under it when Offline is disabled (existing caption
style). ui-engineer applies it.

## 3. Contracts and integrations  (architect + owner engineer)
Key decision (ADR-0305, "Offline bounce drives plug-in hosts in render
mode"): the offline render does NOT reuse the live session's hosts. It spawns
its own host processes, one per insert chain as in ADR-0012 §2, loaded from
the snapshot's saved insert state (the same path a session open uses), and
puts them in a new **render mode**:
- Logical clock: the host is not timer-paced and does not read the clock fd
  deadline; it processes block N as soon as `submitted_block` reaches N (the
  existing futex wake on the region), however long that takes.
- The engine side waits: the render loop's chain runner submits block N and
  waits on `completed_block >= N` (futex wait with a wall timeout, the
  bounce thread's, never the audio thread's). A Missed outcome cannot happen
  in render mode; a timeout or a host exit is an abort with the plug-in's
  name (from `current_instance` / `refusal_instance` and the chain).
- The plug-in is told: VST3 `ProcessSetup.processMode = kOffline` and
  `ProcessData.processMode = kOffline` (vst3_host.cpp lines ~1170/1185 today
  hard-code `kRealtime`). LV2 has no offline mode: we pass the
  `lv2:isLive`-free path we already have, set the host's Worker to run
  synchronously at the end of each run (so a worker reply is never one block
  late, which also makes LV2 deterministic), and document that an LV2 plug-in
  cannot tell. No freewheel URID is invented.
- Live hosts are untouched: the live session keeps playing (or stays
  stopped) while the bounce renders; the render hosts are killed at the end.

Rejected: (a) pausing the live hosts and driving them offline - a crash or a
hang in the bounce would take the live session's plug-ins with it, and their
state after the render differs from before (reverb tails, LFO phase); a lost
take risk if the user records after. (b) A longer deadline in the existing
real-time protocol - still a deadline, still a silent miss on a heavy plug-in;
violates "a dropped block must be impossible". (c) In-process hosting for
offline - two hosting code paths, and a plug-in crash kills the engine.
Cost we accept: N extra processes and their state load time at bounce start
(measured by R0), and RAM for a second copy of every plug-in during the bounce.

Contract changes (all additive):
- `contracts/plugin/include/sonora/plugin/host_control.h`: a `SetRenderMode`
  control message (engine -> host, before Ready only) with `render = 1`;
  `kHostWireVersion` 5 -> 6. A host on 5 refuses at handshake: offline with
  inserts then falls back to the refusal (fail loud at start).
- `contracts/plugin/include/sonora/plugin/protocol.h`: no layout change; the
  render-mode wait/abort semantics are documented in its comment block
  (Outcome Missed is a contract violation in render mode). `kLayoutVersion`
  stays 1.
- `contracts/api` bounce: capability bit `kCapabilityOfflineInserts` and a
  per-insert `offline_ok` reason in the bounce-check reply so the UI can show
  §1.5. Protocol version: ask the coordinator to reserve the next one; none
  needed if the coordinator rules the capability bit alone is additive.
- Engine-internal (not contracts, but the seam): `ChainRunner` interface
  injected into `Session` at construction. `PluginChainRunner` (live, RT,
  unchanged) and `RenderChainRunner` (bounce thread, blocking with timeout,
  not `SONORA_RT`). The live session never constructs the render one.
Deliverables / paths: host_control.h, protocol.h (comments), contracts/api
bounce header, ADR-0305 + `brain/INDEX.md` line, fake host honouring
SetRenderMode, wire test.
Reserved numbers: ADR-0305 (0298-0303 taken, 0304 reserved by
ui.insert_panel_layout; coordinator confirms), host wire 6, api protocol: ask
coordinator.
Acceptance: `ctest -L contracts` and the plugin wire tests pass; an old-wire
host refuses SetRenderMode cleanly in a test.

## 4. DAW core  (rt-engineer)
- `Session` takes its chain runner through an interface (refactor PR first,
  no behaviour change - code-structure rule: refactor and feature never share
  a PR). Functions shared by both paths: `Session::process`, the plan builder
  and its PDC (`delay_frames` from each chain's `latency_frames`), the graph
  schedule, `InsertChain`/`TrackFader` nodes, sends, buses and side-chain keys.
  Only the runner differs. Nothing new runs in the live `Session::process()`
  call graph; the live runner keeps its deadline.
- Offline loop (`bounce_offline`, after ui.bounce_range S1's split):
  1. Build `SessionConfig` with the snapshot rate and the live block size
     (block size equal to the live one so PDC and pipeline latency match
     playback; changing it is not offered).
  2. Start a `RenderHosting` (control-side helper next to
     `plugin_hosting.*`): spawns one host per chain, sends SetRenderMode,
     loads state, waits Ready (wall timeout 30 s per host, abort naming it),
     reads `latency_frames` through `checked_latency`, feeds the plan builder.
  3. Warm-up: the ADR-0302 pre-roll is rendered and discarded, which primes
     plug-in state; additionally the PDC lead (max chain latency) is rendered
     before the range start so the first kept sample is compensated.
  4. Render range, then the ADR-0302 tail, block by block on the logical
     clock; each block waits for every chain (graph order) before advancing.
  5. Aux sends, buses, side-chain keys through plug-ins: the whole graph is
     rendered, not only track inserts, because the same plan runs.
  6. A host with sample-rate mismatch or latency change during the render:
     latency change -> abort ("plug-in '<n>' changed its latency during the
     bounce"), since compensating mid-file would shift audio.
- Abort releases everything: kill render hosts, unmap regions, delete
  `.render`. Fail at start (spawn/Ready) rather than mid-file.
Deliverables / paths: engine/core (chain_runner.h interface, session ctor),
engine/control/src/bounce_offline*.cpp, render_hosting.{h,cpp},
engine/plugin_client (blocking collect for render).
Acceptance: §7 tests pass; RTSan on the live path unchanged.

## 5. Plugins, DSP, host  (plugin-engineer)
- `plugins/host`: honour SetRenderMode: no timer pacing, no deadline, no
  heartbeat-based self-kill of a slow block; VST3 `kOffline` in ProcessSetup
  and ProcessData (re-run setupProcessing); LV2 worker synchronous in render
  mode. Report the instance index in `current_instance` while processing so
  the abort names the plug-in.
- Real-time-only inserts: a host bridged to Windows plug-ins (Wine) or any
  hardware insert, if present in the catalog, is marked `offline_ok = false`
  in the scan record; reason: their timing is tied to an external clock or a
  bridge we cannot drive by blocks reliably. Default: none of today's native
  kinds (VST3, LV2, our native plugins) is real-time-only. A VST3 that
  refuses `setupProcessing(kOffline)` is retried with kRealtime in render
  mode (still waited, still no misses) and noted in the bounce log.
- CPU class (ADR-0011): unchanged; render mode has no class.
Deliverables / paths: plugins/host/src/{control.cpp,vst3_host.cpp,lv2_worker.cpp,main.cpp}.
Acceptance: host tests with a fake plug-in in render mode; a VST3 test
plug-in sees kOffline.

## 6. UI  (ui-engineer)
- BounceWindow.qml: Offline enabled when the bounce-check reply says every
  active insert is `offline_ok`; default Offline then; else disabled with the
  reason line, Real time selected. Real time always available.
- Progress: offline shows x-real-time speed next to the bar.
- Abort message from the engine shown as the bounce error (existing path).
Bound to: the api capability and the per-insert reason of §3.
Deliverables / paths: ui/qt BounceWindow.qml, bounce_model.*, ui tests.
Acceptance: QML scene test for both states.

## 7. Tests  (tester)
- Fake plug-in in the fake host with a declared latency (e.g. 512 frames)
  and a tail (decaying echo, 1 s): offline bounce vs a real-time bounce of
  the same session through the fake backend: sample-equal within 1e-6
  (float tolerance from conversion), and alignment exact (PDC).
- Determinism: two offline renders of the same session with native
  plug-ins: bit-identical `.render` files.
- No-miss: a fake plug-in that sleeps 3x the block period per block: offline
  output complete and equal to a non-sleeping run; real-time would miss.
- Abort: a fake plug-in that hangs -> bounce fails within timeout + slack
  with its name, no file kept; host crash -> same. Timeouts in tests are
  injected (fake clock for the wall timeout), no wall-clock waits.
- Graph: a send to an aux bus with an insert, and a side-chain key, rendered
  offline equal to real time.
- Old-wire host: SetRenderMode refused -> offline refused at check.
- Labels: control, plugin, contracts, ui. Context file `.claude/context/`
  for engine and plugins.
Acceptance: `ctest -L control` and `-L plugin` green, outputs in the PR.

## 8. QA  (tester)
- Owner's session (uofend-sonora-os) bounced offline: no silence gaps (scan
  for >= 5 ms of digital zero inside material), compare by ear with a
  quiet-machine real-time bounce.
- Bounce while the live session plays: live audio keeps no new misses.
- Kill a render host by hand mid-bounce: readable abort, nothing kept.
- Session with a real-time-only insert (if any exists): Offline disabled
  with reason.

## 9. Quality checks
ASan/TSan on control + plugin_client tests (the render runner waits across
threads); RTSan proves the live `Session::process` graph unchanged;
rt-safety-auditor reviews the `ChainRunner` seam (virtual call per chain
per block on the RT path: one indirect call, no alloc - accepted) and that
`RenderChainRunner` is never reachable from the live session. Files under
500 lines: bounce split comes from ui.bounce_range S1. Docs: ADR-0305,
INDEX, Bounce help text.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`; RT rules in CLAUDE.md; ADR-0008 §1 (render hosting
spawn code is Linux edge code behind the existing host-supervisor seam).

## 11. Dependencies and order
Order: R0 measurement first (informs §12 defaults, does not block S0).
S0 contract PR (small, own PR). S1 refactor PR (runner seam, no behaviour).
Then one feature PR (S2-S5) after ui.bounce_range's engine PR (its S1 split
of bounce.cpp) is on main; this plan never edits bounce.cpp before that.
ui.bounce_result is independent (real-time path only); whoever lands second
rebases.
| Slice | Agent | Difficulty (S/M/L) | Risk (low/med/high) | Tier (haiku/sonnet/opus) | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| R0 measurement: x-real-time of the fake-host/native insert path, host spawn+state load time | researcher | M | low | sonnet | research/offline-bounce-speed | main | brain/research/offline-bounce-speed.md only |
| S0 contract: SetRenderMode, wire 6, api capability + offline_ok, ADR-0305, fake host, wire test | rt-engineer | M | high | opus | feat/offline-inserts-contract | main | contracts/plugin, contracts/api, ADR, INDEX |
| S1 refactor: ChainRunner interface injected into Session (no behaviour change) | refactor-engineer | M | high | opus | refactor/chain-runner-seam | main | engine/core session, plugin_chain_runner |
| S2 host render mode: no pacing, kOffline, LV2 sync worker, instance report | plugin-engineer | M | high | opus | feat/offline-inserts-host | S0 | plugins/host/src |
| S3 engine: RenderHosting, RenderChainRunner, offline loop, PDC lead, aborts | rt-engineer | L | high | opus | feat/offline-inserts-engine | S0+S1, after bounce_range S1 | engine/control/src/bounce_offline*, render_hosting.*, engine/plugin_client |
| S4 UI: Mode enable/default/reason, speed | ui-engineer | S | med | sonnet | feat/offline-inserts-ui | S0 | BounceWindow.qml, bounce_model.* |
| S5 tests of §7 and QA §8 | tester | M | med | sonnet | feat/offline-inserts-tests | S3 | engine/control/tests/test_bounce_offline_inserts*.cpp, plugins/host/tests |
Integrator: the lead names one; S2-S5 merge into feat/offline-inserts.
Single PR title: "engine+host+ui: offline bounce runs plug-in inserts (render mode, no dropped blocks)"

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Speed: is offline faster than real time on the owner's session? UNVERIFIED - R0 measures x-real-time and spawn time | Offline default regardless: correctness beats speed; even 1x is gap-free |
| Per-block futex round trip cost across N hosts serialised by the graph (ASSUMPTION: < 50 us per chain per block) | R0 measures; if too slow, S3 submits independent chains of one graph level together before waiting |
| RAM for a second copy of every plug-in | Accept; R0 records RSS; abort at start with a readable error if spawn fails |
| Wall timeout per block | 10 s, per-plug-in, not configurable in UI |
| Block size offline | same as live |
| LV2 cannot be told offline | Document; synchronous worker gives determinism |
| VST3 refusing kOffline | retry kRealtime in render mode, log it |
| Wine-bridged / hardware inserts | real time only, reason shown (none exist today: default list empty) |
| Latency change mid-render | abort with message |
| Determinism of third-party plug-ins (random seeds, threads) | only native plug-ins are tested bit-identical; others best effort, documented |
| Live session playing during an offline bounce | allowed; render hosts are separate processes at normal priority (no SCHED_FIFO) so they never starve the live audio |

## 13. Done =
- [ ] R0 note merged (or attached) before S3 picks its batching
- [ ] contract PR merged
- [ ] refactor PR merged
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
