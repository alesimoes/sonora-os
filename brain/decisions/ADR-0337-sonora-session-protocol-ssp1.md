# ADR-0337: Sonora Session Protocol `ssp/1` and the engine's agent session (protocol 110)

- Status: Accepted (contract). The engine session (E1), the tool server
  (T1-T4), the panel (U1) and the Claude job (A1) amend the Status when
  they land.
- Date: 2026-11-21
- Plan: `planning/plans/ai.agent_protocol.md` (§3.1, §3.2, §3.3)
- Research: `brain/research/2026-11-21-agent-protocol.md`
- Composes with: ADR-0009 (operations, History, one revision per apply),
  ADR-0038, ADR-0045 (planners, roles, diff), ADR-0307 (Mix Assistant
  wire), ADR-0332 (Claude only through the local CLI), ADR-0338 (safety
  policy, auto-apply)

## Summary

The local mix agent reads and writes the whole mix through one public,
versioned protocol of our own: the **Sonora Session Protocol**, `ssp/1`, a
set of MCP tools and resources served over stdio by `sonora-agent-tools`.
Each tool and resource has a JSON Schema (2020-12) in
`docs/protocol/ssp/v1/`, with valid and invalid examples, and a public
README. Every write tool stages one family of model `Operation`s,
encoded by `model/op_codec.h`, on a scratch copy the engine holds (the
**agent session**); `agent.commit` applies them as **one Compound**
labelled "Mix agent applied N changes" through the same `History::apply()`
the interface uses: no second write path. Engine wire: capability
`agent.control`, commands `agent.begin/read/apply/diff/measure/note/
commit/rollback` and the operator's `agent.approve/reject` (Review mode), events `AgentAudit` (17) and `AgentState` (18),
refusal words `kAgentStale`, `kAgentRecording`, `kAgentPolicy`,
`kAgentBudget` and four more, a per-launch token. Protocol 109 -> 110.
Contract: `contracts/api/include/sonora/api/agent_control.h`; fake
`contracts/api/testing/.../fake_agent_session.h`.

## Context

The owner asked (2026-11-21) that the agent create buses, insert plugins,
set every parameter and balance the mix itself, with nothing for the
operator to do but ask. ADR-0307 gives the Mix Assistant one plan at a
time, applied by the operator; ADR-0332 runs Claude through the local CLI
with no tools. A tool-using agent needs reads of the whole session,
typed writes, measurement, and an all-or-none apply that one Undo
reverses.

## Decision

1. **Name and versioning.** `ssp/<major>`. Adding a tool, a field or an
   enum value keeps the major; removing or changing a meaning bumps it.
   The server announces `ssp/1` in MCP `initialize` and in `ssp://about`.
2. **Ids.** Opaque strings the engine issues (`trk:12`, `bus:3`,
   `ins:12/2`, `plg:<catalogue id>`); never paths or file names.
3. **Tools.** Read (`session.read`, `catalog.list`, `meters.read`,
   `transport.read`, `presets.list/get`, `analysis.get`, mirrored as
   resources `ssp://session`, `ssp://catalog`, `ssp://about`); write
   (`bus.add`, `aux.add`, `bus.remove`, `send.add/set/remove`,
   `insert.add/move/bypass/set_params/remove`, `strip.set`, `bus.set`,
   `route.set_output`, `group.set`, `vca.set`, `folder.set`,
   `strip.rename`, `strip.colour`, `preset.apply`); action (`analyze.run`,
   `plan.propose`, `measure.render`); session (`agent.begin`, `agent.diff`,
   `agent.commit`, `agent.rollback`, `agent.note`). Each write schema
   names its operations (`x-ssp-op`) and its policy ranges
   (`x-ssp-limit`); both are checked against ADR-0338's tables by
   `api_ssp_schemas`. Values outside the policy are left to the policy,
   not the schema, so the refusal names the range.
4. **Engine wire.** `CommandRequest::argument` and the reply's message
   carry line text, `key\tvalue`, values escaped as ADR-0307 §2. `agent.
   apply` carries one tool call: its members as op_codec bytes, all staged
   or none. `agent.read` answers the staged copy's session-file bytes.
   `agent.measure` answers integrated LUFS, true peak and crest of an
   offline render of the copy (ADR-0306 types, slice E2).
5. **Commit.** Carries the base revision. If the operator edited since,
   the engine rebases once: the staged members as one Compound on the
   document as it is now; if every member still applies, it commits, else
   it refuses `kAgentStale` and the state is `Stale` (the agent reads
   again or rolls back). One History step; Undo restores the base.
6. **Events.** `AgentAudit` (not standing): session, sequence, verdict
   (Staged, Refused, Note, Committed, RolledBack), tool, reason, operation
   text. `AgentState` (standing): Idle, Running, HeldRecording, Stale,
   Done, RolledBack, AwaitingReview, with the staged count. Both enums
   are append-only; the events are new kinds a 109 decoder already
   refuses by range.
   **Review mode.** A job begun in Review mode does not apply on
   `agent.commit`: the reply says `review=1` and the state is
   `AwaitingReview`. The operator's commands `agent.approve` (apply as in
   Commit above) and `agent.reject` (discard, document untouched) end it;
   the engine refuses them from the client holding agent rights
   (`kAgentOperatorOnly`) and, while awaiting review, refuses the agent's
   apply, measure and commit (`kAgentAwaitingReview`). ADR-0338 §9.
7. **Token.** Sonora puts a per-launch token of at least 32 bytes in the
   server's environment (`SONORA_AGENT_TOKEN`); `agent.begin` without it
   is refused `kAgentToken`. One agent session per engine (`kAgentBusy`).
8. **Hello gate.** An engine without `agent.control` makes the server
   answer every tool "engine too old".
9. **Where it runs.** Never on the audio thread: the scratch copy, the
   staging and the measurement render live on a worker; the audio thread
   sees only the commit, as any edit.

## Rationale

MCP is what the installed Claude Code speaks, over stdio, with no network
(research note). One write path keeps undo, replication and recovery
exactly as for the operator's edits. Ops as opaque bytes keep
`contracts/api` free of model types (ADR-0007 §1), as ADR-0307 did.

## Consequences

- Protocol 110: a 109 decoder refuses event kinds 17 and 18 by range;
  every protocol-version assertion in `contracts/api/tests` moves to 110.
- New contract files: `api/agent_control.h`, `api/agent_policy.h`
  (ADR-0338), `src/agent_control_wire.cpp`, `src/agent_policy.cpp`.
- Test-only edge `contracts/api -> common/json` (the schema test).
- `FakeAgentSession` stands beside `FakeEngine`, not inside it, to keep
  the fake small; E1/T1 tests drive it.

## Alternatives rejected

- `sonora-ctl` CLI as the agent's interface: needs a shell, which Claude
  has none of by design, and holds no session.
- Our own JSON-lines protocol as primary: no client speaks it; kept as
  `--jsonl` for scripts and tests.
- Applying each tool call live: no single undo, and a half-done mix plays.

## Unverified

The MCP revision Claude Code negotiates and whether it reads
`structuredContent` (research note; FINAL-ACCEPTANCE AP-1).
