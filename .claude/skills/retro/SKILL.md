---
name: retro
description: Turn the daemon's recurring failures into rule changes that are measured, kept or rethought. Use once a day (or after a bad night), when the same failure keeps showing on the dashboard, and before writing a new "owner, <date>" rule.
---

# Retro: learn from the runs, prove it worked

Every dated rule in CLAUDE.md and `.claude/rules/` came from someone noticing
the same failure many times. `tools/retro.py` does the noticing from the
event log, and keeps a ledger so a change is judged by the failure rate
after it landed, not by how convincing the fix sounded.

## The loop

1. **Report.** In the daemon's checkout log (read-only):

       python tools/retro.py --events <daemon>/planning/orchestrator report --days 7

   It ranks failure signatures by tasks touched; each says where the rule
   that would prevent it likely lives.
2. **Pick one or two.** The top ones, not all. A one-off is noise.
3. **Smallest change at the cause.** One rule line, one schema hint in an
   agent file or skill, one check in `tools/pre-pr.sh` or the harness, by
   the owner of that file (`.claude/routing.toml`). Never rewrite a whole
   agent file or skill from the report; never loosen a check to make a
   failure vanish (`gates-and-checks.md`).
4. **Accept when merged**, not before:

       python tools/retro.py --events ... accept <ID> --note "PR #812: ..."

   The ledger stores the rate per launched run over the week before.
5. **Verdict** after at least 30 runs: `retro.py ... verdict`.
   - `keep`: the rate at least halved. The rule stays.
   - `partial`: it fell, not enough. Look at what still gets through.
   - `rethink`: it did not fall. Revert or replace the change; do not stack
     a second rule on top of one that did not work.
6. **Reject** proposals that are wrong (a daemon bug, not a rule) or that did
   not help: `reject <ID> --why "..."`. They stay in the ledger, and the
   report flags them if the failure keeps coming back.

## Rules

- The ledger is local (`.harness/retro/ledger.json`, ignored); the rule
  changes go through PRs like any other change.
- A verdict needs runs, not time: `measuring` means wait.
- Report in the handoff which IDs were accepted or rejected this session.
