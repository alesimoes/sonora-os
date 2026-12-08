# ADR-0348: agent.command target, held region edits and a held import

- Status: Accepted (contract). The engine's AgentSession follows in the
  amendment's engine slice; the fake (`FakeAgentSession`) is the reference.
- Date: 2026-11-22
- Plan: `planning/plans/ai.agent_protocol.md` §14 (slices T3a, T3b, T3f)
- Amends: ADR-0341 (an amendment asked of its owner by the MCP slices;
  ADR-0341 carries the pointer)
- Protocol: 115 (112-114 are reserved for ADR-0343, ADR-0345 and ADR-0347)

## Summary

Three amendments the integration PR (#1208) found missing from ADR-0341:

1. `AgentCommand.target` (`int32_t`, default -1): the track index of a
   `CommandTarget::Track` catalogue id, as `CommandRequest::target`.
   Written on the wire as an optional `target` line only when >= 0, so an
   untargeted call is the protocol 111 text. `check_agent_command_target()`
   pairs it with the catalogue: a Track id needs one, any other id takes
   none, an unknown id is refused (`kAgentPolicy`).
2. `kAgentDestructiveOps` = `PlaceRegion`, `MoveRegion`, `TrimRegion`
   (`agent_op_destructive()`). A job that staged one commits only after
   the operator's `agent.approve`, in every mode: `agent.commit` answers
   `review: true` and the state is `AwaitingReview`, as a Review job's.
   `agent.reject` drops the job and the document is untouched.
3. `session.import_audio` joins `kAgentDestructiveCommands`, and
   `{"session.import", "session.import_audio"}` joins `kAgentCommandTools`.
   The import is held for the operator in every mode, as ADR-0341 §5.

## Why

1. T3a's per-track arm (`track.arm`) cannot name its track: the argument
   is the handler's text, and the engine's handlers read the target from
   `CommandRequest::target`. A new key keeps the argument free of a second
   grammar and lets the contract refuse a missing or stray target before
   the handler runs.
2. A region placed, moved or trimmed over another covers it on the
   playlist. Undo takes it back, but one undo step holds a whole job of up
   to 4096 ops, and an operator who listens to the result in Auto would
   find a take covered by an edit the agent never named. ADR-0341's
   C3 rule (destructive is held in every mode, owner 2026-11-21) is the
   one for anything that can lose material the operator recorded; these
   are the three edits that can. `SplitRegion` and `ShiftRegions` only cut
   or slide what is there and stay unheld. Holding at commit, not per op,
   keeps the staging path one call per tool.
3. The COV amendment called the import harmless because it writes a new
   file. It also reads any absolute path on the machine and writes into
   the session folder: an act on the operator's disk, outside the undo
   step, which the operator approves. The tool `session.import` was not
   mapped at all, so the T3f tool was closed by name; it now opens held.

## Wire

`target` is a new key in `agent.command`'s text. A 111 decoder refuses an
unknown key, and a 111 peer is refused at Hello, so 115 is needed.
The lists change the engine's answers, not a layout.

## Unverified

Not built in this PR (CI blocked until about 2026-11-30): the tests were
written against the fake and checked with `g++ -fsyntax-only` only. The
engine's `AgentSession` does not yet hold a job with region edits; until
its slice lands the engine commits them in Auto as before.

## Engine slice (2026-12-08)

The engine's `AgentSession` now does what the fake did: a job that staged
an op in `kAgentDestructiveOps` commits only on the operator's
`agent.approve`, in Auto as in Review (`test_agent_region_hold`), and
`agent.command` refuses a target that does not fit its id with
`check_agent_command_target()` before the policy, then hands the index to
the host as `CommandRequest::target`. `track.arm` and `track.disarm` run
the engine's `track.toggle_arm` on that track alone when it is not already
in the asked state; `track.toggle_mute`, `track.toggle_solo` and
`track.toggle_input_monitor`, which only the interface handles, become the
`SetMix` it would send. The tool server maps a tool's `"target": "trk:12"`
to the track's index in the staged copy. Removing a send, insert or bus the
agent did not add stays refused in Careful and admitted in Full without a
hold: `kAgentDestructiveOps` does not list `RemoveInsert`, `RemoveSend` or
`RemoveBus`, and adding them is an amendment of this contract, not done here.
