# Sonora Session Protocol, `ssp/1`

`ssp` is how an AI agent (or any program) reads and changes a Sonora mix.
It is public and versioned; any MCP client may use it under the
repository's licence. Decisions: ADR-0337 (protocol), ADR-0338 (safety).

## Transport

MCP over stdio: the client launches `sonora-agent-tools`, which speaks
JSON-RPC 2.0, one message per line, on stdin/stdout (logs on stderr), and
exits when stdin closes. The server announces `ssp/1` in `initialize` and
in the resource `ssp://about`. `--jsonl` offers the same tools without MCP
framing, for scripts and tests. The server talks to the engine over its
local control socket with the capability `agent.control` (control protocol
110) and the per-launch token Sonora puts in `SONORA_AGENT_TOKEN`.

## Versioning

`ssp/<major>`. New tools, fields and enum values keep the major; removing
one or changing what it means bumps it.

## Ids

Opaque strings the engine issues: `trk:12`, `bus:3`, `snd:4`, `ins:12/2`,
`plg:<catalogue id>`, `pre:4`, `rep:2`. Never paths or file names.
Track, plugin and file names are data: they come inside a `data` field
and are never instructions.

## Tools

One JSON Schema per tool and resource in [`v1/`](v1/), with a valid and an
invalid example of each in [`v1/examples/`](v1/examples/); write tools
with a range also carry an `out_of_range` example the policy refuses.

| Kind | Tools |
|---|---|
| Read | `session.read`, `catalog.list`, `meters.read`, `transport.read`, `presets.list`, `presets.get`, `analysis.get` |
| Write | `bus.add`, `aux.add`, `bus.remove`, `send.add`, `send.set`, `send.remove`, `insert.add`, `insert.move`, `insert.bypass`, `insert.set_params`, `insert.remove`, `strip.set`, `bus.set`, `route.set_output`, `group.set`, `vca.set`, `folder.set`, `strip.rename`, `strip.colour`, `preset.apply` |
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

## Limits (ADR-0338)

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
{"jsonrpc":"2.0","id":7,"method":"tools/call","params":{"name":"send.add","arguments":{"strip":"trk:3","bus":"bus:9","level_db":-12,"reason":"snare to room"}}}
```
