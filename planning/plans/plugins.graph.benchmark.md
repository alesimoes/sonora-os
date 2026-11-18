# Plan: plugins.graph.benchmark - 18 tracks x 4 plugins at q128, 2048-sample track aligned

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-11-18
Grouped items: only `plugins.graph.benchmark` (progress state `doing`); the bench follow-ups below ship with it as one PR because they are one tool chain (bench + its hardware script).

## 0. What is done on main (checked 2026-11-18, origin/main)
- Bench: `sonora-graph-bench` in `engine/core/bench/` (ADR-0218, PR #761): fake clock, real-host paced path (`--host --bundle --chain --aligned`), `--strict-time`, `--inject-overrun`. Ctest `plugin_client_bench_smoke`, `_strict_overrun`, `_overrun_reported` (label `core`), `plugin_client_bench_real` (label `timing`, serial). The 2048 alignment half is also in `test_plan_pdc`.
- Run sheet `brain/research/graph-bench-run-sheet.md` and ADR-0293 (status "proposed", not in `brain/INDEX.md`) from the engineer's docs-only closure.
- `tools/plugin-bench-hw.sh` with `--self-test` (fake backend). Its hardware branch is broken (ADR-0293 context): it passes `--backend alsa --alsa-period --device`, which the bench rejects, and never passes `--host/--bundle/--chain/--aligned`; it cites ADR-0135, absent from main.
- Not done: no measurement exists (laptop or UMC1820). The 18 x 4 fit at 2.667 ms is an assumption.

## 1. Goal and user experience  (architect)
The owner runs one command on the laptop, then one on the installed UMC1820 RT system, and gets a PASS/FAIL table with p50/p99/max, misses, drops, xruns and the 2048 alignment numbers. A refusal (not RT, governor, limits, channels) is never recorded as a result. Out of scope: any engine or plugin change to make the numbers fit (a miss opens its own item, ADR-0218 decision 4); an ALSA backend in the bench (rejected in ADR-0293).
Acceptance: `tools/plugin-bench-hw.sh --self-test` passes and a real-CLI hardware branch reaches the bench (proved with a stub bench that rejects unknown options); owner steps in section 8 produce the two recorded results.

## 2. Design  (visual-designer)
N/A - no screen.

## 3. Contracts and integrations  (architect + owner engineer)
ADR-0293 is accepted by this plan (architect sign-off): slice A flips its Status to accepted and adds its INDEX line. Its decision 5 "no code changes here" is superseded by slice A's PR, stated in its Consequences; the ADR travels with the code it decides. No new ADR number, no protocol, no wire, no format.
Additive contract in the bench RESULT line (slice B): trailing `xruns=<n|na> overruns=<n|na>`. The bench's real-host path has no card, so it prints `na`; a value is only ever read from the script's hook command. B appends after `reasons=` so the regexes in `bench.cmake` stay valid.
Reserved numbers (ADR, protocol, format): ADR none new (0293 reused), protocol none, format none.
Acceptance: `ctest -L core -R plugin_client_bench` passes.

## 4. DAW core  (rt-engineer)
N/A - the bench only drives `Session::process()`; no audio-thread code changes.

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)
N/A - no plugin change. Four chain ids and the 2048-frame look-ahead id are chosen at run time from the host probe (ADR-0293 consequences); the in-tree default mix is eq, compressor, delay, reverb (ADR-0218).

## 6. UI  (ui-engineer)
N/A - tool only.

## 7. Tests  (tester) and slices
Slice A - hardware script fix (`tools/plugin-bench-hw.sh`, `brain/decisions/ADR-0293-*.md`, `brain/INDEX.md`, run sheet sections 3b and 7):
- hardware branch builds the real command: `--host/--bundle/--chain x4/--aligned/--quantum/--rate/--callbacks/--strict-time` from new script options `--host`, `--bundle`, `--chain`, `--aligned` (required on hardware; exit 2 if missing); drop `--backend/--alsa-period/--device` from the bench call (`--device` stays for the preflight card lookup only);
- parse and check the whole RESULT line: `verdict=PASS`, `lag=0`, `comp` non-zero, `align_err` OK, `allocs=0`, `host_miss=0`; report the aligned numbers in the table; the criterion is ADR-0293 decision 4, not only misses/drops;
- replace the ADR-0135 citation with ADR-0218/0293;
- keep every refusal (RT kernel, governor, memlock, rtprio >= 50, 18 channels); never weaken one.
Slice B - xrun/overrun column honest (`engine/core/bench/bench_report.{h,cpp}`, `check_run.cmake` expectations, script): RESULT gains trailing `xruns=na overruns=na`; the script fills the column from `SONORA_XRUN_CMD` and records `na`, never `0`, when unset. If B grows past a report field, stop and re-plan: no card-reading code in the bench.
Slice C - tests: extend `--self-test` with (1) a stub bench that exits 2 on any of `--backend/--alsa-period/--device` (proves the fixed CLI), (2) a RESULT with `lag=5` must FAIL, (3) a missing `--chain` on the hardware branch exits 2, (4) the xrun column prints `na` with no hook. `--self-test` already runs in CI; keep it there. Ctest label `core` for bench tests; no wall-clock assertion, no new `timing` test.
Local-ci: `tools/micro-build.sh` for the diff; paste `tools/local-ci.sh --dry-run` in the PR.
Acceptance: `tools/plugin-bench-hw.sh --self-test` prints `self-test: ok`; `tools/build-slot.sh ctest -L core -R plugin_client_bench` passes; shellcheck clean as CI runs it.

## 8. QA  (tester) and owner steps
CI/fake part (agents): section 7 commands; `sonora-graph-bench --fake --quantum 128 --rate 48000 --callbacks 2000 --strict-time` prints `verdict=PASS`, and with `--inject-overrun 100` prints `verdict=FAIL`.

Hardware part (OWNER, not an agent; needs the laptop and the UMC1820 install). After the PR merges: `git pull`, rebuild (`tools/build-engine.sh` or the native build), then:
1. Laptop, no card needed, everything else closed, not the live stick. For each of the four ids and the 2048-frame look-ahead id:
   `sonora-plugin-host --probe urn:sonora:native:<id>`
   then, three times (outputs -1, -2, -3):
   `sonora-graph-bench --host <path/to/sonora-plugin-host> --bundle <native-bundle-dir> --chain urn:sonora:native:<id1> --chain urn:sonora:native:<id2> --chain urn:sonora:native:<id3> --chain urn:sonora:native:<id4> --aligned urn:sonora:native:<lookahead-id> --quantum 128 --rate 48000 --callbacks 247500 --strict-time | tee /tmp/graph-bench-laptop-1.out`
   Record `uname -a`, `cat /sys/devices/system/cpu/cpu*/cpufreq/scaling_governor | sort -u`, `ulimit -l; ulimit -r`. Paste the three RESULT lines and the header line (aligned latency must read 2048) into the ticking PR; xruns recorded `na`. Pass = run sheet section 6; the worst run is the result.
2. UMC1820 on the installed RT system (never the live stick):
   `tools/plugin-bench-hw.sh --buffer 128 --seconds 600 --warmup 60 --runs 3 --device UMC --host <host> --bundle <dir> --chain <u1> --chain <u2> --chain <u3> --chain <u4> --aligned <u5> --out brain/research`
   A `REFUSED:` line (exit 2) is not a result; fix the precondition. Commit `brain/research/plugin-benchmark-umc1820.md` in the rerun PR (OS packaging).
3. A FAIL is recorded as is, never retried until green; it opens a perf item, not a change here.

## 9. Quality checks
No sanitizer or RT-audit change (no audio-thread code). Performance: the measurement itself is the check. File size: `plugin-bench-hw.sh` is about 200 lines. Docs: update the run sheet (script flags; defect section closed). Reviewer focus: the criterion is not looser than ADR-0293 decision 4; no refusal removed.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`, `gates-and-checks.md` (never loosen a check; an unread counter is `na`, not 0).

## 11. Dependencies and order
One PR, one engineer, slices in order A -> B -> C (the files overlap in the script).
| Slice | Agent | Difficulty (S/M/L) | Risk (low/med/high) | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| A script fix + ADR accept | plugin-engineer | M | med (one tool; CI runs its self-test) | sonnet | feat/plugins.graph.benchmark | origin/main | tools/plugin-bench-hw.sh, ADR-0293, brain/INDEX.md, run sheet |
| B RESULT xrun fields | rt-engineer | S | med (bench output; regexes in bench.cmake) | sonnet | same branch | after A | engine/core/bench/bench_report.*, bench.cmake |
| C self-test cases | tester | S | low | haiku | same branch | after B | tools/plugin-bench-hw.sh (--self-test) |
| D measurements | OWNER | - | - | - | - | after merge | section 8 |
Integrator: none.
Single PR title: plugins.graph.benchmark: fix the hardware script, honest xrun column (partial: laptop and UMC1820 measurements are owner steps)

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Does 18 x 4 fit in 2.667 ms on the laptop and on the UMC1820? Unverified assumption | Owner runs section 8; the measured result decides |
| Which four plugins and which 2048-frame look-ahead id? | eq-mono, compressor-mono, delay-mono, reverb-mono; look-ahead id from the host probe |
| Where does the hardware xrun count come from? | `SONORA_XRUN_CMD` reading the engine control state; unset means `na` |
| Does a laptop PASS close the item? | Per ADR-0218 decision 5 yes; the UMC1820 rerun stays an OS-packaging note (ADR-0293) |

## 13. Done =
- [ ] slices A-C merged into the one branch
- [ ] section 7 commands pass (output in the PR)
- [ ] owner laptop run recorded in the PR (or the PR title says partial)
- [ ] UMC1820 rerun recorded in `brain/research/plugin-benchmark-umc1820.md` (OS packaging)
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
