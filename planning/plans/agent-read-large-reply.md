# Plan: agent-read-large-reply - agent.read answers on a large session

Status: approved (owner request, 2026-12-15, given to one agent directly)
Written by: rt-engineer   Dispatched by: coordinator   Architect sign-off: N/A - bug fix
Grade: S, high risk (a contract decoder) -> opus.

## 1. Goal and user experience
`session_info`, `mixer_read` and every other tool that reads the staged
session answer on a session of any size the engine can load.
Out of scope: the 64 KiB cap on `CommandRequest.argument` (a very large
`agent.apply`), and how the interface shows the agent's job.
Acceptance: `ctest -R 'api_wire|agent_socket_link'` passes.

## Cause
`wire::decode(CommandReply)` caps `message` at `kMaxText` (64 KiB).
`agent.read` answers with the whole session file in `message`, and the engine
encodes it without a cap. `SocketEngineLink` skipped a reply it could not
decode, so the size refusal showed as a 120 s timeout.

Second fault, same symptom: the tool server waited exactly the engine's 120 s
measure limit and gave up first, ending the job. It now waits 150 s.
Out of scope: the render taking over 120 s on a large session.

## 2. Design
N/A - no UI change.

## 3. Contracts and integrations
`CommandReply.message` is decoded with `kMaxModelBytes`, the cap a session
snapshot already has. Encoded bytes are unchanged: no protocol bump, no
header change, and a fixed tool server works with the engine already
installed. No ADR: it applies the existing snapshot cap to a snapshot reply.

## 4. DAW core
N/A - no engine code; nothing on the audio thread.

## 5. Plugins, DSP, host
N/A - none.

## 6. UI
N/A - none. The interface's decoder is the same function and gains the fix.

## 7. Tests
- `contracts/api/tests/test_wire.cpp`: a session-sized reply round-trips; a
  length over `kMaxModelBytes` is refused.
- `tools/agent/tests/test_socket_link.cpp`: a 2 MiB synthetic reply arrives;
  a reply that does not decode fails at once with the reason.

## 8. QA
A private fake-backend engine with the interface open on a copy of a large
session: `agent_begin`, `session_info`, `mixer_read`, one mix change,
`agent_commit`, and the change read back.

## 9. Quality checks
`tools/pre-pr.sh`; the two tests above. No RT path touched.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`.

## 11. Dependencies and order
One slice, one PR: "agent: read a session larger than 64 KiB".

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| A peer may now send a 64 MiB reply | Already bounded by `kMaxMessageBytes`; a reply comes only from the engine |

## 13. Done =
- [ ] tests of section 7 fail before and pass after
- [ ] QA scenario of section 8 done
- [ ] `tools/pre-pr.sh` clean
