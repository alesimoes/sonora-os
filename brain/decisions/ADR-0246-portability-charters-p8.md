# ADR-0246 — Portability rule in the charters and OPERATIONS (ADR-0008 P8)

Status: proposed. Charter edits landed with this ADR. The CLAUDE.md wording below is the owner's to adopt; this
ADR does not edit CLAUDE.md.

## Summary

ADR-0008 §1 sets the portability rule: platform-neutral modules take no
platform header, no platform macro and no OS path; platform code lives in edge
modules behind a neutral seam. This ADR records how that rule reaches the
agents: the §1 table is copied into `.claude/OPERATIONS.md`, and the one-line
rule goes into the charters that did not carry it (`architect`,
`principal-engineer`, `rt-safety-auditor`, `tester`). It proposes one line for
`CLAUDE.md`, to be adopted by the owner.

## Context

ADR-0008 P8 asks that the rule be visible where agents work. `rt-engineer`,
`dsp-engineer`, `ui-engineer`, `code-reviewer` and the other engineers already
carry the line. The four charters above review, plan or audit code, and a
reviewer or auditor that does not know the rule cannot flag a platform header
in a neutral module. `CLAUDE.md` does not mention portability at all, so the
rule lives only in the ADR and in agent files.

## Decision

1. `.claude/OPERATIONS.md` holds the ADR-0008 §1 table (neutral versus edge),
   with the source link, as the operational copy. The ADR wins on any
   difference.
2. The charters `architect`, `principal-engineer`, `rt-safety-auditor` and
   `tester` each carry the one-line rule, citing ADR-0008 section 1, in the same
   wording as `rt-engineer`.
3. The owner is asked to adopt the proposed `CLAUDE.md` text below. Until then
   the rule is enforced through the agents and the nightly `portable` job.

### Proposed CLAUDE.md text (owner's edit, not made here)

Add under "Rules for the real-time path", or as its own short section:

> ## Portability
>
> Platform-neutral modules (see ADR-0008 §1) use standard C++17 only: no
> POSIX, Linux, JACK, PipeWire, ALSA, Win32 or macOS headers, no `#if` on a
> platform macro, no OS paths in string literals. Platform code lives in edge
> modules, reached through a neutral seam. Compiler feature tests are allowed.

## Rationale

- The rule is cheap to state and expensive to discover late: a platform header
  in `engine/core` fails only when the Windows build is attempted.
- Putting it in the charters that review and audit code makes the check part
  of their work, not a separate pass.
- `CLAUDE.md` is the one file every agent reads first; the proposed line gives
  the rule the same weight as the real-time rules.

## Consequences

- Agents that review or plan code now reject platform leakage in neutral
  modules, as `rt-engineer` already does.
- `CLAUDE.md` is unchanged until the owner adopts the proposed text. Until then
  the charters and `OPERATIONS.md` are the only written home of the rule.
- No source changes. Enforcement stays where it was: `tools/check-deps.sh`,
  and the nightly `portable` job that builds `sonora_portable`.

## Alternatives rejected

- **Edit `CLAUDE.md` in this change.** The owner owns that file; the task
  asks for the proposed text only.
- **A lint for platform headers now.** Useful, but a separate tool with its
  own gate. It is a follow-up, not part of P8.
- **Copy the whole ADR into every charter.** Too much context for each agent;
  one line plus a citation is what the engineers already use.

## Unverified

- That the four charters are read by their agents as written. Checked only
  that the lines are present in the files, once the edits land.
