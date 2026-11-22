# ADR-0332: Claude runs only through the local Claude Code CLI (`ClaudeEngine`), no API key, no network code of ours

Status: Accepted (contract), 2026-11-21. Amends ADR-0155 §5 and §6 and
ADR-0307 §6 (TLS); takes the place of the reserved ADR-0329 (left unused).
Amendment 2026-11-21 (R1): the HTTPS transport, Messages API client,
`FileKeyStore`, the key UI, OpenSSL (CMake, Dockerfiles, ISO list) and the
network scan exception are removed; `tools/check-deps.sh` now bans TLS, curl
and DNS headers everywhere. The `KeyStore`/`HttpTransport` seams stay until
the runner moves to `ClaudeEngine` (L3).
Plans: `planning/plans/claude.assistant.md` §14,
`planning/plans/ai.presets_agent.md` §3.2.

## Summary

Owner, 2026-11-21: "não vamos usar o Claude API, vamos usar o próprio Claude
que já está instalado na máquina"; then "vamos usar o claude -p por enquanto;
depois pensamos no agent SDK". Every use of Claude in Sonora (Mix Assistant,
Preset Agent, any later one) goes through one interface, `ClaudeEngine`, whose
only implementation now is `ClaudeCodeCliEngine`: a child process
`claude -p` under the owner's own login, with restricted flags, no built-in
tools, an empty temporary working directory and no session saved to disk.
Sonora holds no API key and contains no network code at all: the HTTPS
transport, Messages API client, key store, key UI and OpenSSL dependency are
removed after the new engine works (separate refactor PR), and
`tools/check-deps.sh` then forbids any socket/TLS/HTTP code in the tree. The
Mix Assistant sends one JSON request (the `FeatureBundle`) and gets a reply
constrained to `kReplyOps`; no tool server. The Preset Agent uses the same
engine with our stdio MCP tool server (ADR-0331). Protocol unchanged (108).

## Context

ADR-0155 gave the assistant an operator API key and one HTTPS implementation;
ADR-0307 fixed the TLS policy. On main: `assistant/src/net`
(`SocketTransport`, `messages_api`, `http_wire`, `FileKeyStore`,
`default_key_path()`), Settings > Assistant with a masked key,
`Unavailable::{NoKey, BadKey, NoTls, ApiError}`, OpenSSL in the build, ISO and
Dockerfiles, and a SIGPIPE fix in flight (security review #1119). The owner
already runs Claude Code logged in on the machine and will not hold an API
key. The CLI's behaviour was read from `claude --help` of version 2.1.328 on
the dev machine (no tokens spent):

- `-p/--print`, `--output-format text|json|stream-json`, `--json-schema`
  (structured output validation), `--tools ""` (no built-in tools),
  `--disallowedTools`, `--allowedTools`, `--strict-mcp-config` +
  `--mcp-config`, `--setting-sources <user,project,local>`, `--settings`,
  `--disable-slash-commands`, `--system-prompt`, `--no-session-persistence`
  ("Don't save sessions to disk", print only), `--max-budget-usd`, `--model`.
- `--bare` **cannot be used** (also found by the research note, #1130): under
  `--bare` "Anthropic auth is strictly ANTHROPIC_API_KEY or apiKeyHelper
  (OAuth and keychain are never read)", i.e. it needs an API key. The
  isolation `--bare` gave is rebuilt from the individual flags below.
- `claude --version` prints the version; `claude auth status --json` reports
  the login state; both are local and spend no tokens (assumption for
  `auth status`: that it makes no network call; see Unverified).

## Decision

1. **One interface.** `assistant/include/sonora/assistant/claude_engine.h`:
   `ClaudeEngine` with `probe() -> EngineStatus {installed, version,
   logged_in, reason}`, `start(ClaudeRequest) -> job`, progress callback
   (text + tokens when known), `cancel(job)`, and a hard time limit per
   request; result = `ClaudeResult {status, json}` where `json` has already
   passed `--json-schema` in the CLI **and** our own parser (`parse_reply`
   for the Mix Assistant, `propose_preset` validation for presets). Never
   called from the audio thread; runs on the interface's worker thread.
   Implementations: `ClaudeCodeCliEngine` (now), `FakeClaudeEngine`
   (scripted, tests). Future: `ClaudeAgentSdkEngine` may plug in behind the
   same interface (see the research note); no slice is planned for it.
2. **The child process.** Spawned through a `ProcessLauncher` seam in an
   edge module (ADR-0008 §1; neutral code takes no `posix_spawn` header), argv
   built by a pure function, no shell. The argv is the one verified in
   `brain/research/2026-11-21-presets-and-local-agent.md` (from #1130):
   `claude -p --restricted --tools "" --strict-mcp-config --mcp-config <ours,
   or '{"mcpServers":{}}'> [--allowedTools "mcp__sonora__*" only with a tool
   server] --permission-mode dontAsk --permission-prompts none
   --disable-slash-commands --no-session-persistence --output-format
   json|stream-json [--verbose with stream-json] [--json-schema <schema>]
   --max-turns N --system-prompt <ours> [--model <setting>]`; the prompt on
   stdin, never on argv. Needs `claude` >= 2.1.259, checked by `probe()`
   (else "update Claude Code"). cwd = a fresh `mkdtemp` directory, removed
   after the job. Environment: inherited minus `ANTHROPIC_API_KEY`,
   `ANTHROPIC_AUTH_TOKEN`, `CLAUDE_CODE_USE_*`, `ANTHROPIC_PROFILE`, plus
   `CLAUDE_CODE_SKIP_PROMPT_HISTORY=1`; `CLAUDE_CONFIG_DIR` is never set by
   us (the login lives under it). The engine reads `system/init` (stream-json)
   and aborts if any tool outside `mcp__sonora__*` is offered. stdout/stderr
   read with a byte cap (1 MiB); time limit default 120 s (Mix Assistant) /
   job budget (presets); cancel = close stdin, SIGINT, 5 s, SIGTERM, 5 s,
   SIGKILL,
   reaped; SIGPIPE ignored on the pipe writes.
3. **Mix Assistant: one request, no tools.** The request body is exactly what
   `build_request` produces today (the `FeatureBundle` JSON + instructions,
   64 KiB cap) and the JSON schema is the `kReplyOps` reply. Chosen over a
   tool server: the bundle is small and closed, the reply set is closed, one
   round trip is cheap, deterministic to test with a fake, and Claude has
   nothing to call.
4. **States.** `Unavailable` becomes: `None`, `SwitchedOff`, `NotInstalled`
   ("Claude Code is not installed (claude not found)"), `NotLoggedIn` ("Claude
   Code is not logged in: run `claude` once in a terminal"), `Offline`,
   `TimedOut`, `Cancelled`, `TooLarge`, `BadReply`, `EngineError` (non-zero
   exit, stderr first line shown). `NoKey`, `BadKey`, `NoTls`, `ApiError` are
   removed with the network code. Every state is shown; none is silent.
5. **UI.** Settings > Assistant: the key field and TLS text go; it shows
   "Claude Code installed: yes/no (version)", "Logged in: yes/no", a
   "Check again" button (probe only, no tokens), the opt-in switch (off by
   default), and "What is sent" with the exact stdin body. Window > Mix
   Assistant and the Preset Agent show the state's text.
6. **Privacy.** `--no-session-persistence` keeps the CLI from writing the
   session (prompts) to `~/.claude/projects`, `CLAUDE_CODE_SKIP_PROMPT_HISTORY=1`
   keeps them out of the prompt history; the empty temp cwd keeps any project
   file out; `--restricted`, `--strict-mcp-config` and
   `--disable-slash-commands` keep the user's hooks, MCP servers, skills and
   settings out of our runs (a user hook could otherwise see our prompt). No
   audio and no file names, as ADR-0155 says.
7. **No network code.** After the engine and UI ship, a refactor PR removes
   `assistant/src/net/*`, `HttpTransport`, `FakeTransport`, `KeyStore`,
   `MemoryKeyStore`, `FileKeyStore`, `default_key_path`, `mask_key`,
   OpenSSL from CMake/ISO/Dockerfiles (`libssl3t64`, `ca-certificates`
   only if nothing else needs them), and turns the `check-deps.sh` network
   scan into a ban on any socket/TLS/HTTP include or library in the tree.
   The in-flight SIGPIPE fix stays valid until then.

## Rationale

The owner will not keep an API key; the CLI already holds his login and
makes the network call itself, so our attack surface (TLS, certificate
policy, key at rest, HTTP framing: every finding of #1119) disappears instead
of being maintained. One interface keeps the Mix Assistant and the Preset
Agent on one tested spawn path and lets the SDK come later without touching
callers. Failing loudly (`NotInstalled`, `NotLoggedIn`) matches the rule that
nothing degrades silently.

## Consequences

- New dependency at run time, not build time: the `claude` binary on `PATH`
  (not shipped in the ISO; the image works fully without it, native plans
  only).
- The CLI's flags are an external contract that can change: the argv
  builder is pinned by a test, and `probe()` records the version; an unknown
  flag error becomes `EngineError` with the CLI's text.
- Token cost goes to the owner's Claude plan; `--max-budget-usd` is not used
  (subscription logins), the time limit and request cap bound a run.
- Protocol, session format and the engine process are unchanged.

## Alternatives rejected

- **Keep the API key engine as a fallback** (presets plan, option a): keeps
  all network, TLS and key code alive for a path the owner refused.
- **`--bare` for isolation**: requires `ANTHROPIC_API_KEY`; incompatible
  with the owner's login.
- **Tool server for the Mix Assistant too**: more moving parts (a server
  process, allow-list, multi-turn) for a closed one-shot question.
- **Claude Agent SDK sidecar now**: owner chose `claude -p` for now; adds a
  Python/Node runtime; revisit after the research lands.

## Unverified (researcher)

- That `--restricted` keeps the login working and loads no user hooks or
  `~/.claude/CLAUDE.md` (fallback `--safe-mode`); settle: the FINAL-ACCEPTANCE
  headless line, plus a user hook writing a marker file.
- That `--tools ""` denies Bash/Read/WebFetch in print mode; settle: same
  line, prompt asking to run `id`, `system/init` lists no built-in tool.
- That `--no-session-persistence` leaves nothing under `~/.claude/projects`
  for the temp cwd; settle: diff the directory before/after one run.
- That `claude auth status --json` is offline and cheap, and its field
  names; settle: run it with the network down and record the JSON.
- That `--json-schema` works with a login (not only API keys) and how a
  schema failure is reported in `--output-format json`.
