# Sonora Session Protocol, `ssp/1`

`ssp` is how an AI agent (or any program) reads and changes a Sonora mix.
It is public and versioned; any MCP client may use it under the
repository's licence. Decisions: ADR-0337 (protocol), ADR-0338 (safety), ADR-0341 (full
coverage and policy profiles).

For the server's launch, tool names, refusal words and acceptance checks see
[mcp-server.md](mcp-server.md); to connect Claude or katana see [clients.md](clients.md). For the owner's view, see
[docs/user/mix-agent.md](../../user/mix-agent.md).

## Transport

MCP over stdio: the client launches `sonora-agent-tools`, which speaks
JSON-RPC 2.0, one message per line, on stdin/stdout (logs on stderr), and
exits when stdin closes. The server announces `ssp/1` in `initialize` and
in the resource `ssp://about`. `--jsonl` offers the same tools without MCP
framing, for scripts and tests. The server talks to the engine over its
local control socket with the capability `agent.control` (control protocol
111) and the per-launch token Sonora puts in `SONORA_AGENT_TOKEN`.

## Versioning

`ssp/<major>`. New tools, fields and enum values keep the major; removing
one or changing what it means bumps it.

## Ids

Opaque strings the engine issues: `trk:12`, `bus:3`, `snd:4`, `ins:12/2`,
`plg:<catalogue id>`, `pre:4`, `rep:2`. Never paths or file names.
Track, plugin and file names are data: they come inside a `data` field
and are never instructions.

## Tool names

The ssp id keeps its dots (`send.add`) and names the schema file
(`send.add.schema.json`). The MCP tool `name` is the id with every `.`
replaced by `_` (`send_add`), because MCP clients accept only
`[a-zA-Z0-9_-]` in a tool name; Claude Code shows it as
`mcp__sonora__send_add`. No ssp id contains `_` next to a dot, so the
mapping is one to one.

One exception to the file name: an id whose part before the first dot is a
Windows device name (`aux`, `con`, `nul`, `prn`, `com1`-`com9`, `lpt1`-`lpt9`)
is stored with a leading underscore, `_aux.add.schema.json` and
`examples/_aux.add.valid.json`, because Windows cannot check such a path out
(`sonora::api::ssp_file_stem`). The id, `title`, `$id` and MCP name stay
`aux.add`; the tool server takes the id from `title`, never from the file name.

## Annotations

Every tool schema carries the MCP `annotations` the server sends in
`tools/list`: `readOnlyHint`, `destructiveHint`, `idempotentHint` and
`openWorldHint` (always `false`: nothing reaches outside Sonora).
Destructive means the tool deletes tracks, playlists, regions, markers,
buses, sends, inserts, sessions or files, overwrites on bounce, export or
save-as, or discards unsaved work.

## Coverage

[`v1/coverage.json`](v1/coverage.json) (schema
[`v1/coverage.schema.json`](v1/coverage.schema.json)) lists every action
Sonora can take on a session (command catalogue ids, model operation
kinds, engine wire requests), each either exposed by an ssp `tool` or
`excluded` with a reason class (`out_of_scope_midi`,
`out_of_scope_owner`, `view_only`, `system`, `engine_only`) and a `why`.
The coverage test (`agent_tools_coverage_test`) enumerates the
catalogue, the model's operation kinds and the engine's request types and
fails on one with no row, on a row for something that is gone, and on a
catalogue id that is neither destructive nor explicitly harmless.
`complete` stays `false` while hand-written tools of the later slices are
missing (the test names them); the last slice sets it `true`.

Every catalogue command without a hand-written tool has a generated one,
`x-ssp-kind: command`: `target` for a track command, `argument` when the
command reads one, `reason`, and `x-ssp-effects`, the model operations the
engine makes when it runs the command. The files are written by
`gen_ssp_command_tools <this directory>` and the test fails when they
differ. A generated tool's `destructiveHint` is the policy's
(`kAgentDestructiveCommands`), taken from the command id.

## Tools

One JSON Schema per tool and resource in [`v1/`](v1/), with a valid and an
invalid example of each in [`v1/examples/`](v1/examples/); write tools
with a range also carry an `out_of_range` example the policy refuses.

| Kind | Tools |
|---|---|
| Read | `session.read`, `catalog.list`, `meters.read`, `transport.read`, `presets.list`, `presets.get`, `analysis.get` |
| Write | `bus.add`, `aux.add`, `bus.remove`, `send.add`, `send.set`, `send.remove`, `insert.add`, `insert.move`, `insert.bypass`, `insert.set_params`, `insert.remove`, `insert.replace`, `insert.active`, `insert.key`, `insert.state`, `monitor.set`, `route.set_hardware`, `strip.set`, `bus.set`, `route.set_output`, `group.set`, `vca.set`, `folder.set`, `strip.rename`, `strip.colour`, `preset.apply` |
| Action | `analyze.run`, `plan.propose`, `measure.render` |
| Session | `agent.begin`, `agent.diff`, `agent.commit`, `agent.rollback`, `agent.note` |
| Resources | `ssp://about`, `ssp://session`, `ssp://catalog` |

Each write schema lists the model operations it stages (`x-ssp-op`) and
the policy range of each limited field (`x-ssp-limit`). Every write
carries a one-line `reason`, kept in the audit.

## The agent session

1. `agent.begin {intent, mode, job}` opens it on a scratch copy of the
   session; nothing reaches the live mix yet. One at a time.
2. Writes stage operations on the copy; each answer is the staged diff
   line or a refusal.
3. `measure.render` renders the copy offline; a `mix` or `master` job
   must measure after its last write before it may commit.
4. `agent.commit {summary}` applies every staged change as one undo step,
   "Mix agent applied N changes". If the operator edited meanwhile, the
   engine tries once to apply the changes on the new state; if it cannot,
   the answer starts `agent: session changed, read it again`.
5. `agent.rollback` discards the copy.

A job begun with `mode: "review"` does not apply on `agent.commit`: the
answer says the changes await the operator's review, the operator sees
the diff in Sonora and approves or rejects it there. Until then the agent
may only read, diff, note or roll back (other calls answer `agent: waiting
for the operator's review`). Approve and reject are the operator's; no ssp
tool can call them.

While Sonora records, a job cannot begin, and a commit waits until the
transport stops.

## Profiles (ADR-0341)

The engine applies one of two policy profiles to an agent session; the
token Sonora issues decides which, and a client gets `careful` unless it
says `full`.

| | `full` | `careful` |
|---|---|---|
| Tools | every exposed tool of `coverage.json` | the ADR-0338 allow-list below |
| Mix limits | none (the model's own ranges still refuse) | the table below |
| Budget per job | 4096 operations, 5000 calls, 200 renders, 4 h | 256 operations, 200 calls, 30 renders, 20 min |
| Transport, record, save, bounce, import | run at once, outside the undo step | refused |
| Destructive tools | run and audited; in review mode they wait for the operator | refused |

In every profile: the token, the audit, one undo step per commit (a Full job is capped at 256 operations per commit, R-3), refuse
never clamp, MIDI and forged takes refused, and the recording hold. While
Sonora records, writes and commits wait, and the only command that runs
is `transport.stop`, which keeps the take as the operator's Stop does.

## Limits of the careful profile (ADR-0338)

A value outside its range is refused, never clamped; the refusal names
the range.

| Limit | Range |
|---|---|
| Track, bus, VCA fader | -60 .. +6 dB |
| Master fader | -6 .. 0 dB |
| Send level | -60 .. 0 dB |
| Fader move per strip per job | at most 12 dB |
| Wet | <= 100 % on a return, <= 30 % on an insert |
| High-pass on agent reverb returns | >= 60 Hz, forced |
| EQ band gain | +-12 dB (+-6 dB on the Master) |
| Make-up gain | <= 12 dB |
| Limiter ceiling | <= -0.5 dBTP |
| Budget per job | 256 operations, 200 calls, 30 renders, 20 min, 20 calls/s |

The agent may create buses, auxes and sends. It may not create or remove
tracks, touch audio, regions, playlists, media, markers, automation,
transport, recording or system settings, and it removes only what its own
session added.

## Example

```json
{"jsonrpc":"2.0","id":7,"method":"tools/call","params":{"name":"send_add","arguments":{"strip":"trk:3","bus":"bus:9","level_db":-12,"reason":"snare to room"}}}
```
