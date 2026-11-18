# Plan: harness.self_feedback - Measured context and a measured feedback loop

Status: draft
Written by: architect (drafted 2026-11-14 in an owner session)   Dispatched by: lead   Architect sign-off: pending

## 1. Goal and user experience  (architect)
Two loops the harness ran by guesswork:
1. **Context, per run.** "Near 150k, write the handoff" relied on each
   agent's estimate. Now the inbox hook reads the run's transcript (the API
   `usage` of the newest assistant turn), and when the run crosses 60% or
   80% of its window it adds one line to the agent's context:
   `[context: ~65% full, 130,000 of 200,000 tokens (measured), high] Close
   the current stage: commit ... update the handoff`. Each band speaks once
   per run; the last measurement is kept in `<run dir>/context.json`.
2. **Lessons, across runs.** The dated "owner, <day>" rules were found by
   hand. `tools/retro.py report` mines the event log, folds failures into
   signatures and ranks the recurring ones with where the preventing rule
   lives. `accept` stores the failure rate before a change; `verdict` after
   30 runs says keep / partial / rethink; `reject` keeps what did not work
   so it is not proposed again. Procedure: skill `retro`.
Also fixed: the launcher wired `recv --brief --hook`, which acked the run's
messages and printed plain text that PostToolUse does not give the model.
The hook is now `inbox --brief --hook` (additionalContext, under the
calling event's name).
Out of scope: a dashboard card for `context.json` and for the retro report
(follow-up); any automatic edit of rules or skills (changes stay PRs).
Acceptance: the commands in section 7 pass; a report over the live log
lists the architect's plan-file validation failures at the top (measured
2026-11-14: about 80 run_failed in a day across 7 signatures).

## 2. Design
N/A - no UI in this slice.

## 3. Contracts and integrations
No contract, protocol or format. Hook output follows Claude Code's
`hookSpecificOutput.additionalContext`. Reserved numbers: none.

## 4. DAW core
N/A.

## 5. Plugins, DSP, host
N/A.

## 6. UI
N/A (dashboard card is a follow-up).

## 7. Tests  (harness-engineer)
`tools/harness/tests/test_context_meter.py` (measure, bands once, compaction,
hook output under PostToolUse and UserPromptSubmit, broker down, launcher
wiring) and `tools/harness/tests/test_retro.py` (signatures, rotations and
window, recurrence bar, role hint, ledger baseline, verdicts, reject buffer,
CLI round trip). Whole suite:
`python -m unittest discover -s tools/harness/tests`.

## 8. QA
Run `tools/retro.py --events <daemon>/planning/orchestrator report` on the
live log (read-only). After merge and a daemon restart, check one run's
`context.json` and that a long run received a band line.

## 9. Quality checks
Files under 200 lines each. The hook must never fail a tool call: meter
errors are swallowed, the read is the transcript's last 256 KB.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`, `gates-and-checks.md`.

## 11. Dependencies and order
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| meter + hook fix + retro | harness-engineer | M | med | sonnet | harness/self-feedback-1114 | origin/main | tools/harness.py, tools/harness/{launcher,context_meter,retro,retro_ledger,retro_report}.py, tools/retro.py, tests, .claude/skills/retro, CLAUDE.md, .claude/context/harness-ci.md |
Integrator: none (single slice).
Single PR title: harness: measured context per run, and a measured feedback loop (retro)

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Runs on a 1M window | Set `SONORA_CONTEXT_WINDOW=1000000` in that run's env; default 200000. |
| Messages that were acked unseen by the old hook | None to recover; from now on they reach the model. |
| Who runs retro | The coordinator, once a day, via the `retro` skill. |

## 13. Done =
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA of section 8 done
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
