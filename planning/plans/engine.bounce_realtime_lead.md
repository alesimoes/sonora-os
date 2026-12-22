# Plan: engine.bounce_realtime_lead - real-time bounce honours the PDC lead; `latency.report` read

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect, 2026-12-22

Two defects found by a PDC verification run. Feature A (engine) and feature B
(read API) touch disjoint files and ship as two PRs (section 11).

## 1. Goal and user experience  (architect)

A. A real-time bounce (`bounce.mix mode:realtime`) of `[start, end)` gives the
same file, sample for sample in position, as the offline bounce of the same
range: a click at timeline frame `c` lands at file frame `c - start` whatever
the plan's delay compensation (`lead`), and the file holds every frame up to
`end`, the last `lead` included.

B. An agent or script calls `latency.report` and reads, by numbers, the
delay compensation the playing plan applies: `compensation_frames`,
`compensation_shortfall_frames`, `master_latency_frames`, and per strip
(track, bus, master) the insert latencies and the strip's shortfall. Read
only; it changes nothing in the engine.

Out of scope: changing how PDC is computed; latency of hardware I/O
(round-trip calibration); any UI change (the UI already reads the state
block).

Acceptance: section 7 tests green; section 8 scenario numbers match.

### Root causes, read from the code (origin/main, 2026-12-22)

| Symptom | Cause in the code | Status |
|---|---|---|
| File starts `lead` late | `bounce_realtime.cpp:94` `tap_->start_at(start)`; `session.cpp:2261` `tap->push(L, R, n, from)` passes the playhead frame `from`, while the master at playhead `p` holds audio of `p - lead` (plan delays every path to the slowest chain). Offline subtracts it (`bounce_offline_loop.cpp:105`, ADR-0305); real time does not. | proven by reading |
| Last `lead` frames missing | `bounce_realtime.cpp:100` `set_roll_end(end)`: the roll stops at playhead `end`, so master audio of `[end-lead, end)` never leaves the chain; `work()` then fails or ends short. | proven by reading |
| +128/+256 jitter under load | Unproven. Hypotheses: (a) `compensation_frames` changes between the first plan and a re-plan published during the bounce (lead read nowhere, so any plan swap shifts audio); (b) a block whose `from` is not contiguous after a backend clock step (`clock_steps`). The fix below pins `lead` at start and fails loudly on change, which removes (a); (b) is measured (section 12, R1). | assumption |
| Silent/partial in ~7/30 runs on a loaded machine | `playback_.settle(30.0)` waits only for the start of the range; later chunks not resident play as silence (`session.cpp:2255` marks `kDropoutDisk`, ADR-0306 keeps the file). The engine does say so in `poll()`; whether the runs that went silent reported dropouts is unverified. | assumption, R2 |
| "stop the transport before bouncing in real time" after a bounce | `engine_control_server.cpp:405` refuses while `transport != Stopped || playback_busy()`. `release_tap()` stops playback, but a bounce that ends by roll end leaves the transport to the post-roll path (`session.cpp:1479`); whether `playback_busy()` clears before the next request is unverified. | assumption; test T5 settles it |
| ~3 dB peak difference realtime vs offline | Most likely a consequence of rows 1, 2 and 4 (a different window, or silence where a peak was). Re-measure after the fix (R3) before opening anything else. | assumption |

## 2. Design  (visual-designer)
N/A - no screen, faceplate or asset; an engine fix and a read-only API.

## 3. Contracts and integrations  (architect + owner engineer)

Feature A: no contract change. `MasterTap` (engine/core, not `contracts/`)
gains nothing public beyond what it has; the fix is in how `RealTimeBounce`
drives it (section 4).

Feature B: a new SSP read `latency.report`. It is additive (a new method, no
existing message changes), but it is a wire addition, so it bumps the
protocol version and ships as its own small contract PR first:

- `contracts/api/include/sonora/api/messages.h`: `kProtocolVersion` 128 -> 129;
  request/response structs `LatencyReportRequest` (no fields) and
  `LatencyReport` in a new header `contracts/api/include/sonora/api/latency_report.h`
  (do not grow `messages.h` beyond the version and the include).
- Response shape (JSON, schema `docs/protocol/ssp/v1/latency.report.schema.json`):
  ```
  { "sample_rate": u32, "compensation_frames": u32,
    "compensation_shortfall_frames": u32, "master_latency_frames": u32,
    "strips": [ { "kind": "track"|"bus"|"master", "id": str, "name": str,
                  "shortfall_frames": u32,
                  "inserts": [ { "slot": u32, "plugin": str,
                                 "latency_frames": u32, "bypassed": bool } ] } ] }
  ```
  Values are what the playing plan published (the same atomics the UI
  reads from the state block, `state_block.h` ~278-299), read under the
  seqlock where those fields are; no new engine computation.
- Fake implementation + contract test: a fake state block filled with known
  numbers round-trips through encode/decode and the schema.

Reserved numbers (the coordinator reserves; this plan reserves nothing):
- ADR: one new ADR, the next free number after ADR-0383 at dispatch
  (expected ADR-0384), "Real-time bounce takes the PDC lead", travels with
  feature A's PR. Feature B needs no ADR of its own: it is a read of fields
  ADR-0012 §7.3 already defines; its section goes in `READS.md`.
- Protocol: version 129 (current `kProtocolVersion = 128`), for feature B.
- Format: none.

Acceptance: `ctest -L api` (contract test) green; schema validates the
fake's output; `tools/pre-pr.sh` reports the protocol version reserved.

## 4. DAW core  (rt-engineer)

Feature A fix (chosen: shift the tap's window by `lead` in playhead terms):

1. `RealTimeBounce::start` reads `lead = playing_report().compensation_frames`
   after `locate`/`settle` (the plan that will roll), stores it in `Run`.
2. `tap_->start_at(start + lead)`; `session_.set_roll_end(end + lead)`.
   The roll start `range.roll_from` stays (warm-up precedes `start`, and the
   gate is now later, so no extra pre-roll is needed). If `lead` exceeds the
   warm-up nothing changes either: the gate is a playhead frame.
3. Dropout marks: `MasterTap::mark(from, ...)` is gated by the same
   `start_at_`, so mark positions in the file are consistent with audio
   (both are `playhead - gate`). Check this in T3.
4. Plan swap during the bounce with a different `compensation_frames`: the
   audio thread already publishes it; the bounce worker compares it with
   the pinned `lead` each poll and fails loudly ("the delay compensation
   changed during the bounce; nothing was kept"). No in-flight re-gating.
5. `end + lead` must not be clamped by session length: the roll past the
   last region is silence plus tails, as offline renders it.

RT-safety: `MasterTap::push/mark` stay as they are (one atomic load, compare,
ring write; `SONORA_RT`). The fix only changes values stored from the
control thread before `set_master_tap()` publishes the tap. No allocation,
lock, log or throw added on the audio thread; nothing in `session.cpp`'s
audio path changes unless T5 proves the transport leak is there, and then
only atomics.

Rejected alternative: a compensated tap, i.e. pushing `from - lead` from
`session.cpp`. It moves a bounce concern into the audio callback, needs the
plan's lead inside `Session::process` at the tap site (it is there, but every
other tap user would then see shifted frames), and does not fix the missing
tail, which still needs `roll_end + lead`. Shifting the gate is two stores on
the control thread and mirrors offline's `from = to - lead`.

Rejected alternative: start the roll `lead` early and keep the gate at
`start`. Wrong: the gate compares playhead frames, so rolling earlier only
adds warm-up; the file would still be `lead` late.

Deliverables / paths: `engine/control/src/bounce_realtime.cpp` (+ header),
`brain/decisions/ADR-<reserved>-realtime-bounce-pdc-lead.md`, `brain/INDEX.md`.
Acceptance: T1-T5 green; RT audit clean.

Feature B engine side: `engine_control_server` serves `latency.report` from
the state block it already publishes (`engine_control_server_follow.cpp`
307-312); `tools/agent/ssp/read_views_mix.cpp` (or a new
`read_views_latency.cpp` if that file is near 500 lines) maps it to the agent
tool. No engine behaviour change.

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)
N/A - no processor changes; inserts' reported latency is read as is.

## 6. UI  (ui-engineer)
N/A - the UI already reads these fields from the state block.

## 7. Tests  (tester)

Written FIRST, red on main, then the fix. Fake backend and synthetic
sessions only; no wall-clock waits (the worker loop's idle timers are
driven by the fake backend's block count in tests, or the test waits on
`finished` with a progress-bounded wait).

Feature A (`engine/control/tests/test_bounce_realtime_lead.cpp`, label
`control`):
- T1 click alignment: synthetic session, one track with a single-sample
  click at frame `c`; a fake latency insert on another track (or the master)
  sets `lead` in {0, 37, block-1, block, 3*block+17} (block = the fake's
  period, more than one block covered). Real-time bounce of `[start, end)`
  with `start < c < end`: the file's only non-zero sample is at `c - start`.
- T2 tail: click at `end - 1`: present at file frame `end - start - 1`;
  file length exactly `end - start`.
- T3 equivalence: same session, offline and real-time bounce of the same
  range, each `lead`: files equal sample for sample (bit-exact; if a
  dithering or ramp stage makes that impossible, max abs diff <= 1e-6 with
  the reason in the test).
- T4 lead change: a plan swap with a different compensation mid-bounce
  fails with the named error and keeps no file.
- T5 transport after: after a finished real-time bounce, a second
  real-time bounce is accepted (no "stop the transport" refusal) and
  `transport().state() == Stopped`.

Feature B (`tools/agent/tests/test_read_tools.cpp` new section, and
`contracts/api/tests/` for the codec; labels `agent`, `api`):
- fake state block with known numbers -> `latency.report` JSON equals them,
  validates against the schema; shortfall non-zero reported as is.
- `sonora-ctl` maps the tool (one test of the CLI table, if one exists).

Deliverables: the files above. Acceptance: `ctest -L control -R lead`,
`ctest -L api`, `ctest -L agent` green under `tools/micro-build.sh`.

## 8. QA  (tester)
- Re-run the PDC verification (30-track and 39-track sessions with master
  inserts): real-time vs offline cross-correlation offset 0 samples in
  every run; last frame present; `latency.report.compensation_frames`
  equals the lag the old build showed.
- 30 real-time bounces on a loaded machine: count runs reporting dropouts
  vs runs with silent spans (R2).

## 9. Quality checks
RTSan on the bounce tests (RT path reached); TSan on T1/T4 (control/worker/
audio threads); rt-safety-auditor on the feature A diff; code-reviewer focus:
gate and roll-end arithmetic (overflow at `end + lead`), mark positions,
the lead pin. Files under ~500 lines (`bounce_realtime.cpp` is ~200).
Docs: ADR, `brain/INDEX.md`, `docs/protocol/ssp/v1/READS.md`, agent-tools
mapping doc.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`; CLAUDE.md "Rules for the real-time path".

## 11. Dependencies and order

Two features, disjoint files, run in parallel:

| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| A1 tests T1-T5 (red) | tester | M | high | opus | feat/bounce-rt-lead | origin/main | engine/control/tests/ |
| A2 fix + ADR | rt-engineer | M | high | opus | feat/bounce-rt-lead | A1 | bounce_realtime.*, brain/ |
| B1 contract: header, schema, v129, fake, test | api-engineer | S | high | opus | contract/latency-report | origin/main | contracts/api/, docs/protocol/ssp/v1/ |
| B2 server + agent tool + docs + tests | api-engineer | M | med | sonnet | feat/latency-report | B1 merged | engine/control/src/engine_control_server*, tools/agent/ssp/, docs |

A1 and A2 are one agent's two stages (tests committed first) on one branch.
Integrator: none needed (no shared files).
PRs, in order (B1 first since it is small; A in parallel):
1. `contract: latency.report read (SSP v129)` (B1)
2. `engine: real-time bounce takes the PDC lead (ADR-<reserved>)` (A1+A2)
3. `api: latency.report served and mapped as an agent tool` (B2)

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| R1 jitter cause beyond plan swaps (clock steps?) | researcher: log `clock_steps` and `compensation_frames` per run in the 30-run loaded test after the fix; if offset still varies, open a follow-up |
| R2 silent runs: did `poll()` report dropouts? | researcher measures with the fixed build; if silent spans go unreported, follow-up to make them fail loudly (losing a take-quality file silently is the worst case) |
| R3 the 3 dB difference | re-measure after the fix; follow-up only if it survives |
| `lead` exceeds the session's maximum compensation (shortfall > 0) | bounce still uses `compensation_frames` (what is applied); report shortfall in the bounce result warnings |
| latency.report: ids or indices for strips? | ids and names, as `mixer.read` uses |
| Feature B needs an ADR? | no; it reads ADR-0012 §7.3 fields; document in READS.md |

## 13. Done =
- [ ] contract PR merged (B1)
- [ ] feature A PR and B2 PR merged
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
