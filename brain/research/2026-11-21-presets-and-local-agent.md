# Presets and a local Claude agent (2026-11-21)

For plan `planning/plans/ai.presets_agent.md`.

## Verified in the docs and in `claude --help` (installed 2.1.328; nothing was run against a model)
Status key: DOC = published documentation says so; HELP = `claude --help` on
2.1.328; RUN = executed here (none; the owner's account was not touched).

1. `--bare` is WRONG for our plan. DOC (headless, "Start faster with bare
   mode") and HELP: bare "never reads OAuth credentials or the system
   keychain"; Anthropic auth is only `ANTHROPIC_API_KEY` or `apiKeyHelper`;
   and "in bare mode Claude has access to the Bash, file read, and file edit
   tools". It skips hooks/CLAUDE.md/MCP discovery, nothing more. Using it
   would lose the owner's login and not block built-ins.
2. Blocking built-ins. DOC (cli-reference): `--tools ""` disables all
   built-in tools; it does not affect MCP tools (`--disallowedTools "mcp__*"`
   would). `--restricted` (needs >= 2.1.248) removes command-running tools and
   WebFetch, confines file tools to the working dirs, ignores user, project
   and local settings (only managed settings and `--settings` apply), refuses
   `bypassPermissions`; "add `--strict-mcp-config` to skip MCP servers too".
   `--disallowedTools` with a bare name removes the tool from the context;
   `"*"` removes every tool. `--allowedTools` only pre-approves ("to restrict
   which tools are available, use `--tools`"). So `--allowedTools` alone
   restricts nothing. Whether the combination really leaves only our tools is
   a RUN item (acceptance line); the engine also checks `system/init` `tools`.
3. Permissions. DOC: `claude -p` starts in Manual mode (>= 2.1.302) and denies
   what needs approval; `--permission-mode dontAsk` denies every call that
   would prompt; `--permission-prompts none` (>= 2.1.259) denies without
   waiting on a host. HELP lists modes acceptEdits, auto, bypassPermissions,
   manual, dontAsk, plan.
4. Leakage from the user's `~/.claude`. DOC: without `--bare`/`--restricted`
   `-p` loads user and project hooks, `.mcp.json`, CLAUDE.md, skills, plugins.
   `--restricted` ignores user/project/local settings; `--strict-mcp-config`
   ignores `~/.claude.json`, `.mcp.json` and plugin MCP servers;
   `--disable-slash-commands` drops skills and commands; `--safe-mode`
   disables all customisations but keeps auth and built-in tools (so it is the
   fallback if `--restricted` interferes with login, and it does not remove
   Bash on its own). Managed (admin) policy always applies. Empty cwd avoids
   project files. `--setting-sources` with an empty value is NOT documented.
5. Login and storage. DOC (authentication): Linux login is
   `~/.claude/.credentials.json` (0600); `CLAUDE_CONFIG_DIR` moves it, so an
   isolated config dir has no login. Precedence in `-p`: cloud-provider vars,
   `ANTHROPIC_AUTH_TOKEN`, `ANTHROPIC_API_KEY` ("always used when present" in
   `-p`), apiKeyHelper, `CLAUDE_CODE_OAUTH_TOKEN`, profiles, then the `/login`
   subscription. So the launcher must scrub those variables or the owner's
   login is silently not used. `claude auth status` exists (HELP) to show
   whether he is logged in.
6. Disk and privacy. DOC (sessions): transcripts are JSONL at
   `~/.claude/projects/<cwd with non-alphanumerics as ->/<session>.jsonl`, with
   messages, tool calls and results (so prompts and our numeric reports),
   30-day retention (`cleanupPeriodDays`). `--no-session-persistence` (print
   mode) suppresses them; `CLAUDE_CODE_SKIP_PROMPT_HISTORY=1` suppresses
   writes in all modes. `claude purge` deletes a project's data. Not
   documented: whether other files (telemetry dir, `history.jsonl`, session-env)
   are written under `-p`; seen on this host: `~/.claude/{telemetry,sessions,
   session-env,history.jsonl}` exist (interactive use), so RUN item.
7. Output. DOC (headless): `--output-format text|json|stream-json`;
   stream-json needs `--verbose` (optional `--include-partial-messages` for
   token deltas); NDJSON events: `system/init` (model, tools, `mcp_servers`
   with status, `mcp_server_errors`, session id, optional `capabilities`),
   `assistant`/`user` (tool_use, tool_result; `message.usage` per step, output
   tokens there are placeholders), `system/api_retry`, `permission_denied`,
   final `result` with `total_cost_usd`, `usage`, `modelUsage`, `num_turns`,
   `permission_denials`, and error subtypes such as `error_during_execution`
   and `error_max_budget_usd` (agent-sdk/cost-tracking). Cost is a
   client-side estimate, not billing. A skipped invalid `--mcp-config` entry
   does NOT fail the run; read `mcp_server_errors`. `-p` waits for pending MCP
   servers up to `MCP_TIMEOUT` (30 s).
8. Prompt and tool schema. DOC: prompt as argument or stdin (cap 10 MB);
   `--input-format stream-json` for several turns; `--system-prompt` replaces
   the default; `--json-schema` validates the final structured output. Tool
   schemas are not passed to `claude`: our MCP server returns them from
   `tools/list`. Tool names are `mcp__<key in mcpServers>__<tool>`, so the key
   must be `sonora` (the plan said the binary name `sonora-agent-tools`; the
   key decides the prefix).
9. Limits, exit, cancel. DOC: `--max-turns` and `--max-budget-usd` (print
   mode; spend can pass the cap). Exit 0 on success, non-zero on failure; an
   in-run failure such as missing auth is printed as the result on stdout.
   SIGTERM: exit 143, the turn in progress is left unfinished and no result is
   recorded; SIGINT ends the turn cleanly; SessionEnd hooks only still run.
   Not documented: whether `claude` kills its MCP child on SIGTERM; our MCP
   server must exit on stdin EOF.
10. Alternative, the Claude Agent SDK (Python/TypeScript). DOC (agent-sdk
    overview): a library that runs the same Claude Code binary, same
    built-in tools, hooks, permissions, MCP; for other languages "run the CLI
    as a subprocess with `-p`". For a C++ engine it only adds a Node or
    Python runtime and gives nothing the CLI flags do not. Another route is
    the plain Messages API with our own tool loop (our `ApiEngine`, which
    needs an API key and is billed per token, but has no third-party-login
    question).

## SDK: the Claude Agent SDK as engine (b2) (read-only check, 2026-11-21)
Sources: agent-sdk quickstart, overview, typescript reference, claude-code-features
(code.claude.com/docs/en/agent-sdk/...); npm and PyPI metadata read with curl.

1. Auth (DOC). Quickstart: prerequisites "an Anthropic account", step "Set your
   API key" (`ANTHROPIC_API_KEY`), plus Bedrock, Claude Platform on AWS, Vertex,
   Foundry variables. Both overview and quickstart: "Unless previously approved,
   Anthropic does not allow third party developers to offer claude.ai login or
   rate limits for their products, including agents built on the Claude Agent
   SDK. Use the API key authentication methods described in this document
   instead." The SDK runs the same Claude Code binary (overview), and the
   authentication page says `ANTHROPIC_API_KEY` etc. apply to "the Agent SDK"
   too; but no page I read says the SDK uses the stored subscription login, and
   the quickstart's error hint is "Not logged in or Invalid API key: set
   ANTHROPIC_API_KEY". So: the SDK is documented as API-key/cloud; whether it
   would work with the owner's login is NOT VERIFIED (technically the binary
   reads `~/.claude/.credentials.json`, but the documentation steers away and
   the terms above apply). If the owner's decision is "no API key", the SDK as
   documented conflicts with it; the plain `claude` CLI signed in by the owner
   is the path the terms explicitly mention ("an end user signing in to the
   unmodified Claude Code binary with their own subscription").
2. Terms for third parties using the user's subscription (DOC, legal-and-
   compliance): see "Terms to decide". Not found: any statement that spawning
   the user's own `claude -p` from a local app is allowed or forbidden
   (NOT VERIFIED; ask Anthropic sales/support if it ships publicly). The SDK
   is governed by the Commercial Terms (overview, "License and terms").
3. What the SDK adds over `claude -p` (DOC, typescript reference options):
   `tools` (list of built-ins; `[]` presumably none), `allowedTools` (auto-
   approve only, "does not restrict"), `disallowedTools` (bare name removes
   the tool), `canUseTool` callback (called only when the flow falls to a
   prompt), `permissionMode`, programmatic `hooks` callbacks (PreToolUse can
   deny), `settingSources: []` (disables user/project/local settings; managed
   policy and `~/.claude.json` still load), `persistSession: false`,
   `maxTurns`, `maxBudgetUsd`, `abortController` (cancel), `mcpServers`,
   `strictMcpConfig`, `includePartialMessages`, `env` (replaces the child
   environment), `cwd`, `pathToClaudeCodeExecutable`, `systemPrompt`;
   `createSdkMcpServer()` + `tool()` give in-process MCP tools (Python has the
   equivalent `@tool`; TypeScript names verified, Python names NOT read).
   Nothing here is a capability the CLI lacks except in-process tools, hook and
   permission callbacks and typed messages; the CLI has the flag equivalents
   (`--tools`, `--strict-mcp-config`, `--no-session-persistence`,
   `--max-turns`, `--max-budget-usd`, SIGINT/SIGTERM).
4. Packaging (DOC + registry). Node >= 18.14 (npm `engines`, quickstart) or
   Python >= 3.10 (PyPI `requires_python`); both packages bundle a native
   `claude` binary as optional dependency (npm `@anthropic-ai/claude-agent-
   sdk-linux-x64` etc.; Python platform wheels). Versions seen 2026-11-21: npm
   0.3.330, PyPI 0.2.187. This host has node 20.20.2 and python 3.14.4, but
   the ISO and the owner's machine are not guaranteed to. A sidecar
   `sonora-agent` (own process, JSON lines on stdin/stdout, our `ProcessLauncher`
   seam) fits the C++ architecture, but it adds a runtime, a package install and
   a second process hop over (b1).
5. Licence (registry/GitHub). Python SDK: PyPI metadata MIT and the repo
   LICENSE is MIT (Copyright 2025 Anthropic, PBC). npm package: "SEE LICENSE IN
   README.md" (the README points to the Commercial Terms; not read in full).
   The bundled `claude` binary is Anthropic's proprietary product governed by
   its own terms; redistribution inside the ISO is NOT VERIFIED and the
   compliance page says running Claude Code in your product requires accepting
   the Commercial Terms and not modifying the binary. Safe default: require the
   owner to install it himself, never bundle it.
6. Recommendation (conditional). (b1) `claude -p` + our stdio MCP server in C++
   is the default: no Node/Python, no bundled proprietary binary, the owner's
   own login, flags give the same limits. Take (b2) only if (i) a test with the
   owner's account shows the SDK runs on his login (acceptance line) and (ii)
   the in-process tools or the `canUseTool`/hook callbacks buy something the
   `system/init` check plus the MCP allow-list do not. If the owner insists
   on "no API key" and (i) fails, (b2) is out. Not verified for either: real
   behaviour, token cost, and the terms question for a public product.

## Terms to decide (DOC, owner decision, not legal advice)
- Legal and compliance page: OAuth login "is intended exclusively for
  purchasers" of the plans; developers building products, including with the
  Agent SDK, "should use API key authentication"; Anthropic "does not permit
  third-party developers to offer Claude.ai login into their own
  applications, or to route requests through ... plan credentials on behalf of
  their users", nor to "collect, store, or intermediate" credentials. The same
  page allows "an end user from signing in to the unmodified Claude Code
  binary with their own Claude subscription". Our design (the owner runs his
  own `claude`, signed in by him, Sonora never touches the credential) is
  closer to the second, but it is a reading of the text, not a ruling.
- Agent SDK overview: same rule; also "Claude Code" may not be used as the
  product or feature name, plain-text "runs Claude Code" is allowed.
- A web-search snippet (not read in full) says `claude -p` and Agent SDK use
  on subscription plans draws from a separate monthly Agent SDK credit from
  2026-06-15. UNVERIFIED: read the support article before promising "uses your
  plan".

## Still to measure (needs the owner's account: see FINAL-ACCEPTANCE)
- That `--restricted --tools "" --strict-mcp-config` really leaves only
  `mcp__sonora__*` in `system/init` and denies a Bash request, and that
  `--restricted` still uses the stored login (else `--safe-mode`).
- What `-p` writes under `~/.claude` with `--no-session-persistence`.
- Tokens and cost of a real guitar job (about 50k tokens, 20 CPU minutes is a
  guess).
- Guitar-TECHS and E-GMD are CC BY 4.0 (check the licence pages before
  shipping any derived preset).

## Legal stance (project rule, not legal advice)
No third-party audio and no artist/band/product names in the repo
(ADR-0004/0011). Presets derived from the owner's commercial records are made
on his machine from his files and stay in his library.

Sources:
- https://code.claude.com/docs/en/headless
- https://docs.anthropic.com/en/docs/claude-code/sdk/sdk-headless
- https://code.claude.com/docs/en/cli-reference
- https://code.claude.com/docs/en/sessions
- https://code.claude.com/docs/en/authentication
- https://code.claude.com/docs/en/legal-and-compliance
- https://code.claude.com/docs/en/agent-sdk/overview
- https://code.claude.com/docs/en/agent-sdk/cost-tracking
- https://code.claude.com/docs/en/agent-sdk/quickstart , /typescript , /claude-code-features ; npm registry and PyPI JSON for the SDK packages; raw LICENSE of anthropics/claude-agent-sdk-python
- `claude --help`, `claude auth --help` on 2.1.328 (read only)
