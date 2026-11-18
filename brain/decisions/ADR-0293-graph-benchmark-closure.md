# ADR-0293: Graph benchmark closure is a measurement, not a code change

Status: accepted (architect, 2026-11-18; plan planning/plans/plugins.graph.benchmark.md).

## Context

ADR-0218 built `sonora-graph-bench` and decided that the 18 x 4 quantum-128
claim is closed by a measured run on a laptop, pasted into the PR, with the
UMC1820 rerun on the installed RT system left to OS packaging. The bench and
`tools/plugin-bench-hw.sh` are on main. What remains is the measurement
itself, and nobody has written down the exact commands, what to record and
what counts as a pass.

Writing the sheet exposed a defect. The hardware branch of
`tools/plugin-bench-hw.sh` passes `--backend alsa`, `--alsa-period` and
`--device` to the bench. The bench accepts none of them, and the script never
passes the `--host`, `--bundle` and `--chain` the real-host path needs. A
hardware run therefore cannot measure anything as the script stands. The
script also cites ADR-0135, which is not on main.

Nothing about the laptop is measured. The 2.667 ms budget for 18 x 4 is a
hypothesis until a run exists.

## Decision

1. The item is not closed by this change. This ADR and the run sheet
   (`brain/research/graph-bench-run-sheet.md`) define how it closes. The
   progress item stays open until its measurements are recorded.
2. The laptop run uses the bench's real-host paced path (`--host`, `--bundle`,
   `--chain` x4, `--aligned`), not the ALSA script. It needs no capture card,
   so a laptop without an 18-channel interface can run it. Its result is
   recorded as "laptop, not hardware evidence" until the UMC1820 rerun.
3. The UMC1820 rerun is `tools/plugin-bench-hw.sh`, once its hardware branch
   is fixed to the bench's real CLI. The script's refusals stay: an RT
   kernel, the performance governor, the memlock and rtprio limits, and 18
   capture channels are required, and a refusal is never recorded as a
   result.
4. Pass is the absence of every failure, on every run, the worst run being
   the result: zero drops, allocations and host misses; zero callbacks over
   2.667 ms; a 2048-frame aligned track reported at 2048 with `lag=0`,
   `align_err` within tolerance and `comp` non-zero. Xruns and overruns on the
   card count only when read from the control state; the bench's RESULT line
   does not carry them, and an unread counter is recorded as `na`, never `0`.
5. The defect in the hardware branch, the missing xrun counter and the ADR-0135
   citation were follow-up lines of the docs-only change. The code PR that
   accepts this ADR fixes them (see Consequences); decision 5's "no code
   changes here" is superseded by that PR.

## Rationale

- ADR-0218 already puts the timing verdict outside CI (no wall-clock
  assertions, flakes 2026-11-04/06). A measured run on named hardware is the
  only evidence that can say "fits"; a document cannot.
- The bench's real-host path is the one that runs the plugin chains the
  project ships. Using the ALSA script's path for the laptop would need a
  backend that does not exist.
- Keeping the refusals is the gate, not an obstacle (`gates-and-checks`): a
  run on a machine that is not RT or not governed would produce a number that
  looks like evidence and is not.
- Stating the laptop result as an assumption keeps the 18 x 4 claim honest
  until the installed-system rerun exists.

## Consequences

- Superseding decision 5: `tools/plugin-bench-hw.sh` now builds the bench's
  real CLI (`--host/--bundle/--chain x4/--aligned/--quantum/--rate/--callbacks/
  --strict-time`; `--device` only selects the preflight card), judges the whole
  RESULT line by decision 4 and keeps every refusal. The RESULT line gains a
  trailing `xruns=na overruns=na`; the script fills the report's xruns column
  from `SONORA_XRUN_CMD` and writes `na` when it is unset. The ADR-0135
  citation became ADR-0218/0293.

- The item stays open after this PR. Its closure needs: a laptop run recorded
  in a PR body, the `tools/plugin-bench-hw.sh` hardware-branch fix merged, and
  a UMC1820 rerun on the installed system recorded in
  `brain/research/plugin-benchmark-umc1820.md`.
- Anyone running the laptop command must pick four native processor ids and a
  2048-frame look-ahead id from the host probe; the sheet names no ids because
  the probe output is the source of truth.
- Until the script is fixed, its output is not hardware evidence, and the sheet
  says so.
- ADR-0218 decision 5 (ticking the item on a laptop PASS) stands; this ADR adds
  the UMC1820 requirement that ADR-0218 left as a note.

## Alternatives rejected

- **Fix the script in this PR.** Rejected: the owner asked for a docs-only
  change, and the fix changes a tool that CI runs (`--self-test`). It is a
  BACKLOG follow-up with its own PR.
- **Pass `--backend alsa` to the bench by adding the option.** Rejected: the
  bench is a paced driver; adding an ALSA backend is a new engine surface, not
  a flag, and would be a design decision of its own.
- **Let the laptop run use `--strict-time` off and tick on "no drops".**
  Rejected: ADR-0218 makes the time budget the verdict; dropping it would close
  the item on the counts alone, which proves less than the claim.
- **Record an xrun count of 0 when the hook is unset.** Rejected: an unread
  counter is not a zero; the sheet records `na`.
- **Treat a laptop PASS as closing the item.** Rejected: the claim is about the
  installed RT system for OS packaging; the laptop run is a first measurement.


