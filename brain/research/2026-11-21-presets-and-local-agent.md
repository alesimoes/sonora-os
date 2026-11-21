# Presets and a local Claude agent (2026-11-21)

For plan `planning/plans/ai.presets_agent.md`.

## Verified (sources below)
- Claude Code runs non-interactively with `claude -p`; `--allowedTools`
  pre-approves tools (MCP tools named `mcp__<server>__<tool>`);
  `--mcp-config` loads servers from JSON; `--strict-mcp-config` ignores every
  other MCP source; `--bare` skips auto-discovery of hooks, skills, plugins,
  MCP servers and CLAUDE.md, so runs are the same on every machine.
- Claude Code uses the user's own login on his machine; the network is made
  by the `claude` process, not by our code.

## Assumed (to measure, researcher)
- That built-in tools (Bash, Read, Write, WebFetch) can be fully denied in
  headless mode with the flags above (`--tools`/`--disallowedTools`): settle
  with a fake prompt asking for Bash in F3 tests on the owner's version.
- `--output-format stream-json` gives per-turn token usage usable for the
  cost display.
- A guitar preset job fits about 50k tokens and 20 CPU minutes.
- Guitar-TECHS and E-GMD are CC BY 4.0 (check the licence pages before
  shipping any derived preset).

## Legal stance (project rule, not legal advice)
No third-party audio and no artist/band/product names in the repo
(ADR-0004/0011). Presets derived from the owner's commercial records are made
on his machine from his files and stay in his library.

Sources:
- https://code.claude.com/docs/en/headless
- https://docs.anthropic.com/en/docs/claude-code/sdk/sdk-headless
- https://dev.to/rulestack/claude-p-what-headless-claude-code-actually-loads-and-when-bare-is-the-right-call-182c
