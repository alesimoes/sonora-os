# ADR-0338: Mix agent safety policy, auto-apply by default

- Status: Accepted (contract). Engine (E1) and server (T1) enforcement
  amend the Status when they land.
- Date: 2026-11-21
- Plan: `planning/plans/ai.agent_protocol.md` (§3.4, §12)
- Amends: ADR-0155 §5-6 (as already amended by ADR-0332), ADR-0307 §6,
  and the planned ADR-0331 (Preset Agent tool server)
- Composes with: ADR-0337 (ssp/1 and the agent session)

## Summary

What the mix agent may do is data: an operation allow-list, value ranges
and a job budget in `contracts/api/include/sonora/api/agent_policy.h`,
checked by pure functions (`check_agent_op`, `check_agent_value`,
`check_agent_budget`, `check_agent_commit`) in **both** the tool server
and the engine. A value outside its range is **refused, never clamped**,
and the refusal names the range. The agent creates buses, auxes and sends
itself; it never creates audio, MIDI or instrument tracks, never touches
media, regions, transport, recording or system settings, and removes only
what its own session added. Default: the job's changes are **applied
automatically** at the end as one undo step; "Review first" is a per-job
toggle.

## Decision

1. **Allow-list** (`kAgentAllowedOps`, op_codec kind -> tool):
   AddBus (bus.add, aux.add), AddSend, SetSendMix, AddInsert, MoveInsert,
   SetInsertBypass, SetInsertParams, SetMix, SetBusMix, SetOutput,
   SetGroup, SetVca, SetVcaMix, SetFolder on any strip; RemoveBus,
   RemoveSend, RemoveInsert, SetBusPath, SetTrackName, SetTrackColour only
   on what this agent session created. `preset.apply` and `plan.propose`
   steps expand to these. **Buses and auxes the agent creates are
   allowed** (owner, 2026-11-21: the operator creates none).
2. **Forbidden, named** (`kAgentForbiddenOps`): AddTrack, RemoveTrack,
   DuplicateTrack, ReorderTracks, every source, region, playlist, marker,
   MIDI and automation operation, RecordTake, SetSettings, SetMonitorBus,
   RouteToHardware, a nested Compound. Anything in neither list is refused.
3. **Ranges** (`kAgentRanges`): track/bus/VCA fader -60..+6 dB; Master
   fader -6..0 dB; send -60..0 dB; per-strip fader move in one session
   at most 12 dB; return wet <= 100 %, insert wet <= 30 %; high-pass >= 60 Hz
   forced on agent-created reverb returns; EQ band +-12 dB (+-6 dB on the
   Master); make-up <= 12 dB; limiter ceiling <= -0.5 dBTP. Bounds
   included; non-finite refused. Plug-in parameter ranges are mapped by
   the engine from the catalogue descriptor (unit, hints).
4. **Budget per job** (`AgentBudget`): 256 staged operations
   (model::kMaxCompoundMembers), 200 tool calls, 30 measure renders,
   20 minutes, 20 calls/s; `--max-budget-usd` and `--max-turns` come from
   settings. Past any: `kAgentBudget`, commit or roll back.
5. **Measure before commit.** A Mix or Master job must call
   `measure.render` after its last write: `kAgentUnmeasured` otherwise.
6. **Recording.** A job cannot begin while recording; a commit asked while
   recording is held (`AgentState::HeldRecording`) and applied when
   transport stops.
7. **Untrusted text.** Session strings (track, plugin, file names) reach
   the model only inside a `data` field; the system prompt says they are
   data. Only schema-valid tool calls do anything; no tool reaches files,
   network or audio.
8. **Audit.** Every staged operation, refusal and note is an `AgentAudit`
   event, kept with the History step's summary and in a rotating log
   under the user state directory.
9. **Auto-apply by default** (owner, 2026-11-21). One toast "Mix agent
   applied N changes - Undo". Review mode shows the ADR-0045 diff.
   On the wire (ADR-0337, protocol 110): `agent.commit` in a Review job
   applies nothing, answers `review=1` and puts the session in
   `AgentState::AwaitingReview`; the operator's `agent.approve` applies the
   one Compound (held while recording, like any commit), `agent.reject`
   discards it and leaves the document untouched. The engine refuses both
   from the client holding agent rights (`kAgentOperatorOnly`), and while
   awaiting review refuses the agent's apply, measure and commit
   (`kAgentAwaitingReview`). Auto commits at once.

## Amendments

- **ADR-0155 §5-6 / ADR-0332**: "the assistant never applies" holds for the
  one-shot Suggest (still bounded by `kReplyOps`); in agent mode it
  applies, one undo, automatically by default.
- **ADR-0307 §6**: the Mix Assistant's "Let the agent do it" opens the Mix
  Agent; Apply of a one-shot plan is unchanged.
- **ADR-0331 (planned, Preset Agent)**: its tool server *is*
  `sonora-agent-tools` speaking ssp/1; `analyze`, `evaluate`,
  `list_presets`, `propose_preset` become `analyze.run` and `presets.*`;
  saving to the library stays a UI action.

## Rationale

A clamped value hides the model's error and teaches it nothing; a refusal
with the range lets it correct. Enforcing twice means a server bug or a
third-party MCP client cannot bypass the engine. Nothing reaches the live
mix before commit, so a bad step costs nothing audible.

## Unverified

Whether the ranges suit every genre: revisited after AP-2..AP-4 on the
owner's sessions.
