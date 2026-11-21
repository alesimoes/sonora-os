# 2026-11-21 Agent protocol: external facts for plan `ai.agent_protocol`

Short note behind `planning/plans/ai.agent_protocol.md`. Each line says
whether it was verified (read in a primary source today) or assumed.

## Model Context Protocol (MCP)

- Verified (spec index and changelog, revision 2025-06-18): a server offers
  three features, Tools, Resources and Prompts; two standard transports,
  stdio (the client launches the server as a subprocess) and Streamable
  HTTP. Messages are JSON-RPC 2.0.
- Verified (changelog 2025-06-18): tools may declare an optional
  `outputSchema`; when they do, the result carries `structuredContent`
  that must conform to it. Results may carry resource links.
- Verified (spec): a tool declares `inputSchema` (JSON Schema object); the
  client and model read it to build arguments.
- Seen, not adopted: newer revisions (2026-07-28 and a draft) exist. We pin
  the revision the installed `claude` negotiates at `initialize`; which
  revision Claude Code 2.1.x offers is **assumed** 2025-06-18 or later.
  Measurement: log the `protocolVersion` of `initialize` in the first real
  run (FINAL-ACCEPTANCE step AP-1).
- Assumed: Claude Code reads `structuredContent` and passes it to the
  model; if it only uses `content[].text`, the server also puts the same
  JSON as text (the plan does both, so nothing rests on it).
- Assumed: stdio framing is one JSON-RPC message per line, UTF-8, no
  embedded newlines, server logs on stderr only. Settled by the conformance
  test against a scripted client and by AP-1.

## Claude Code flags

Unchanged from `brain/research/2026-11-21-presets-and-local-agent.md`
(verified against docs and `--help` 2.1.328, not run against a model).
Unverified for this plan: that `--allowedTools "mcp__sonora__*"` admits
tools added later under the same server key without re-listing (assumed
yes, the glob is per prefix). AP-1 checks it from `system/init`.

## Throughput and timing (assumptions for the researcher)

- Offline render of a scratch session copy for closed-loop measurement:
  assumed at least 10x real time for a 40-track session with native
  plugins on the owner's machine. Measure: `sonora-analyze` on a scripted
  40-track session, wall time per minute of audio.
- An agent session of 256 operations plus 20 measurement renders is
  assumed to finish in under 10 minutes. Measure in AP-3.

## Sources

- https://modelcontextprotocol.io/specification/2025-06-18/index.md
- https://modelcontextprotocol.io/specification/2025-06-18/changelog.md
- https://modelcontextprotocol.io/specification/2025-06-18/basic/index.md
