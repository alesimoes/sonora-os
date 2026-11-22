# ADR-0341: ssp full coverage and policy profiles

- Status: Accepted (contract). The engine (E1), the tool server (T1-B,
  COV, T3) and the panel (U1) amend the Status when they land.
- Date: 2026-11-21
- Plan: `planning/plans/ai.agent_protocol.md` §14
- Amends: ADR-0338 (the allow-list, the mix ranges, the budget and "never
  transport, recording or deletion" become the Careful profile) and
  ADR-0337 (the tool surface is generated from the command catalogue and
  checked by a coverage table; new command `agent.command`)
- Protocol: 111

## Summary

The mix agent may do everything the operator can do to a session, not
only the mix. What it may do is a **policy profile** chosen per agent
session: `Careful` is ADR-0338 byte for byte; `Full` (the panel's default
for the owner's own agent) admits every model operation except
`kAgentNeverOps`, applies no mix ranges, and has a larger budget (4096
ops, 5000 calls, 200 renders, 4 h). Actions that are not document edits
(transport, record, locate, save, bounce, import) go through a new wire
command `agent.command`, run at once outside the undo step and audited
`AgentVerdict::Ran`. In every profile the token, the audit, one undo per
job, refuse-never-clamp and the **recording hold** stay: while recording
only `transport.stop` runs and writes and commits wait. A destructive
command (`kAgentDestructiveCommands`) is **held for the operator's
approval in every mode and profile, Full + Auto included** (owner,
2026-11-21): the reply is `kAgentDestructive`, the session goes
`AwaitingReview`, and the operator's `agent.approve` runs it once or
`agent.reject` discards it; non-destructive commands run at once in Auto.
The public surface is checked against
`docs/protocol/ssp/v1/coverage.json`: every catalogue id, op kind and wire
request is exposed by a tool or excluded with a reason class.

## Decision

1. **Profiles** (`api/agent_control.h`, `AgentProfile { Careful = 0,
   Full = 1 }`). `AgentBegin.profile` defaults to Careful and is written
   on the wire only when Full (`profile\tfull`), so a Careful begin is a
   protocol-110 begin byte for byte. The engine admits Full only when the
   per-launch token it issued grants it; the panel's token does, a
   third-party client's does not. **Where the grant lives**: in the
   engine's launch configuration, the same place that issues the
   per-launch token (`SONORA_AGENT_TOKEN`) to the tool server it starts;
   the engine records, beside the token, whether it grants Full. The wire
   carries no grant: `AgentBegin.profile` is only a request, which the
   engine refuses `kAgentPolicy` when its own record does not grant Full.
   E1 and T1-B use this record and invent no other. The fake's
   `Config::full_allowed` stands for it and defaults to false.
2. **Policy functions take the profile** (`api/agent_policy.h`):
   `check_agent_op(profile, op, tool)`, `check_agent_value(profile, limit,
   value)`, `check_agent_budget(profile, usage, ...)` beside the
   explicit-budget overload, `agent_budget(profile)`. Careful keeps every
   ADR-0338 table unchanged (`kAgentAllowedOps`, `kAgentForbiddenOps` now
   meaning "refused in Careful", `kAgentRanges`, 256/200/30/1200 s). Full
   refuses only `kAgentNeverOps` (MIDI kinds, `Compound`, `RecordTake`,
   `RecordLoopTake`, `AddSource`) and non-finite values; the model's own
   validation still refuses at apply.
3. **`agent.command`** {session, tool, command, argument, reason}, reply
   {seq, message}: the engine runs the key router's handler for the
   catalogue id. `check_agent_command(profile, mode, tool, command,
   recording)` refuses, in order: everything in Careful (`kAgentPolicy`);
   `kAgentNeverCommands` (app.quit, rate switch, device select/list, clock
   master) in any profile; a tool/command pair that is not mapped
   (`kAgentPolicy`: a generated tool is the catalogue id itself, any other
   pair must be a row of `kAgentCommandTools`); anything but
   `transport.stop` while recording (`kAgentRecording`); a destructive
   command in **any** mode (`kAgentDestructive`, "agent: destructive, held
   for the operator's approval"). Amended 2026-11-21 (owner, "always ask
   for approval"): that refusal is a hold, not a drop. The engine keeps the
   one command, audits it `AgentVerdict::Staged` (op = the catalogue id),
   and sets `AgentState::AwaitingReview`, the same state and operator-only
   `agent.approve` / `agent.reject` (#1152) a Review commit uses; no new
   wire value, so protocol 111 is unchanged. While it waits the agent's
   `agent.command`, `agent.apply`, `agent.measure` and `agent.commit` are
   refused `kAgentAwaitingReview`. Approve runs the handler once (audit
   `Ran`, reply = `AgentCommandReply`, state back to `Running`); reject
   discards it (audit `Refused`, tool `agent.reject`, state `Running`); the
   job and its staged edits stay open either way. At most one item awaits
   at a time, so approve/reject never needs an id.
   Approve is a second check, not a pass: the engine runs
   `check_agent_command()` and `check_agent_budget()` again first. While
   recording the approve is refused `kAgentRecording` and the command
   stays held (the operator approves again after the take); any other
   refusal, or a live document whose revision moved since the hold
   (`kAgentStale`), discards it (state `Running`, the agent re-reads). Each
   refused approve is audited `Refused`, tool `agent.approve`. The C2 re-review's open
   ids (2026-11-21): `edit.strip_silence` removes region stretches, so it
   is destructive; `clip.gain_render`, `edit.consolidate`,
   `session.consolidate`, `session.import_audio` and the `sample.*` edits
   write a new file (an open that refuses an existing name,
   `sample_edit.cpp`, `consolidate.cpp`; `clip.gain_render` is Consolidate
   of the region) and keep the old one in the pool, so they are not (the
   owner may overrule by appending). Destructiveness is the **command id's**
   (`kAgentDestructiveCommands`, `agent_command_destructive()`), never a
   flag the caller or the tool's hint supplies, so a tool that claims to be
   harmless cannot carry a destructive command past Review.
4. **Coverage table** `docs/protocol/ssp/v1/coverage.json` (schema
   `coverage.schema.json`), sorted by id, each row `tool` or `excluded`
   (`out_of_scope_midi`, `out_of_scope_owner`, `view_only`, `system`,
   `engine_only`) with `why`. This PR seeds it with the ssp/1 mix tools
   and every exclusion the policy names, `complete: false`; the COV slice
   enumerates the catalogue against it at run time and sets it true.
5. **MCP annotations** in every tool schema (`readOnlyHint`,
   `destructiveHint`, `idempotentHint`, `openWorldHint: false`); removals
   are destructive. **MCP tool names** replace `.` by `_` (`send_add`);
   schema files keep the dotted id.
6. **Files are never unlinked by the agent.** A file the agent deletes
   (a session, a bounce, an unused source) moves to the session's trash
   folder and is never removed from disk; and no file command (save-as
   over, consolidate, relink, bounce, delete) may touch a source a take in
   progress is writing. Engine behaviour, pinned by E1's tests (follow-up
   of this contract).
7. `ssp/1` keeps its major: all of this is additive.

## Rationale

The owner asked for an agent that can run the whole session; a hand-kept
tool list drifted from the catalogue the day it was written, so the list
is generated and a test fails when an action is neither exposed nor
excluded. The rails that cost nothing (audit, undo, token, kill switch)
stay in every profile; the rails that made the agent useless outside the
mix (allow-list, ranges, no transport) become a profile a third-party
client still gets by default. Losing a take is the worst outcome, so the
recording hold is not a profile setting.

## Unverified

R-1 (dotted MCP names refused by the client) and R-2 (200+ tools crowd
the context) are measured by the researcher before T1-B binds the names;
R-3 (History grouping several Compounds as one undo step) is E1's, with
256-op commits as the recorded fallback.

## Amendment, coverage machinery (slice COV)

`edit.strip_silence` joins `kAgentDestructiveCommands`: it removes stretches
of regions from the timeline, as `edit.clear` does. `clip.gain_render`,
`edit.consolidate`, `session.consolidate`, `session.import_audio` and the
`sample.*` edits write a new file and leave the old one in the pool, so they
are harmless (undoable like the rest). The coverage test requires every
catalogue id to be destructive or in its explicit harmless table, so a new
command cannot default to unreviewed in Review mode. Review reads `sample.*`
as harmless because it never overwrites a file (section 5's wording "rewrite
audio" is met by the new file); the owner may overrule by appending them.

## Amendment, ADR-0347 (T3a, T3b, T3f; protocol 114)

Asked by the MCP slices of the owner of this contract: `AgentCommand`
gains an optional `target` (a track index for a `CommandTarget::Track`
id; T3a's per-track arm had no way to name its track);
`kAgentDestructiveOps` (`PlaceRegion`, `MoveRegion`, `TrimRegion`) hold
the commit of a job that staged one for the operator in every mode, as
section 5 holds a destructive command, because each can cover a recorded
region next to it; and `session.import_audio` leaves the harmless table
for `kAgentDestructiveCommands` (it reaches the operator's disk outside
the undo step), with `session.import` mapped to it. Details and reasons in
ADR-0347.
