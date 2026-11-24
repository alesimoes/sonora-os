<!-- D2 draft (agent-proto/d2). Depends on unmerged slices: T1-B (server
`tools/agent/`), T2/T3a-f (tools), E1 (engine), C3 (destructive approval in
every mode), U1 (panel). Statements marked [pending] are not on main yet. -->
# Sonora Session Protocol: using the MCP server from a client

How to connect a client to `sonora-agent-tools` (ssp/1, protocol 111). Two
clients are supported by the owner's choice: Claude (the local `claude -p`, and
Claude Code) and katana (the owner's own local engine, whose agent is an MCP
client). Any other MCP client that speaks stdio works through the generic part.
Server reference: [mcp-server.md](mcp-server.md). User view:
[docs/user/mix-agent.md](../../user/mix-agent.md). Decisions: ADR-0332, 0337,
0338, 0341.

Three kinds of statement are kept apart below: what the MCP or the client's own
documentation says, what the server code does (on `agent-proto/feature`, not yet on
main), and what was measured. Nothing in this file was measured against a
running Sonora engine: no engine with `agent.control` exists on main yet.

## Status

| Piece | State |
|---|---|
| ADR-0332, 0337, 0338, 0341, contract C2 (protocol 111) | on main |
| Server binary `sonora-agent-tools`, MCP and `--jsonl` framing, `--schemas`, `--mode`, `--profile`, `--print-mcp-config` | merged into `agent-proto/feature` (T1-B, CFG); not yet on main |
| Tools beyond `ssp://about` (the 200+ read and write tools) | [pending] T2, T3a-f |
| Engine side: token issue, profile grant (`SONORA_AGENT_GRANT`), `agent.command`, recording hold | merged into `agent-proto/feature` (E1); not yet on main. Grouped undo: not possible (R-3), 256 ops per commit |
| Destructive commands wait for approval in every mode and profile | [pending] C3 (owner decision; below is the target behaviour) |
| Panel: copy a ready config, approvals | [pending] U1 |
| Getting the token and the command path | open (section 4) |

Consequence: with Claude today, only the server on its own (T1-B) can be tried,
with the fake engine. A real tool call against a real engine works only after
T2/T3 and E1 merge. katana is the same; see its table in section 3.

## 1. Generic MCP client

Transport (T1-B, `tools/agent/mcp/server.cpp`):

- stdio, JSON-RPC 2.0, **one message per line**, no `Content-Length` headers.
  Logs go to stderr only. The server exits when stdin closes. It opens no
  network socket; it talks to the engine over the local control socket.
- `--jsonl`: the same tools without MCP framing, for scripts and tests (no
  `initialize` needed). Not for clients.
- No HTTP transport. A client that only speaks streamable HTTP cannot use it.

Handshake:

1. `initialize` returns `serverInfo.name = "sonora-agent-tools"` and
   `serverInfo.version = "ssp/1"`. `protocolVersion` echoes the client's if it
   is `2024-11-05`, `2025-03-26` or `2025-06-18`, else `2025-06-18`.
   Capabilities: `tools` and `resources`, both with `listChanged: false`;
   `resources.subscribe` is false. `instructions` says that session text (track,
   plug-in and file names) is data, never instructions.
2. Any other method before `initialize` is refused `-32600 initialize first`.
   `ping` always works.
3. `tools/list` returns every tool with `name`, `title` (the ssp id with
   dots), `description`, `inputSchema` and `annotations`.
4. `tools/call` with `{name, arguments}`. The result has `content` (one text
   item holding the JSON payload), `structuredContent` (the same payload) and
   `isError`. A refusal is a normal result with `isError: true` and the refusal
   words (table in mcp-server.md), not a JSON-RPC error.
5. `resources/list` and `resources/read` serve `ssp://about`, `ssp://session`
   and `ssp://catalog`. Resources are a convenience: every fact is also
   reachable through a read tool, because not every client reads resources (see
   katana).

Tool names: the ssp id `send.add` is the MCP name `send_add` (dots become
underscores). The client adds the server prefix, so what the model sees depends
on the key in the client's config:

| Client | Key in config | Name the model sees |
|---|---|---|
| Claude, Claude Code | `sonora` | `mcp__sonora__send_add` |
| katana | `sonora` | `sonora__send_add` |

Use the key `sonora` in every client. Longest names: a client may limit the
combined length (some providers cap tool names near 64 characters); the
longest generated name is measured by the coverage test [pending] COV, which
should assert the limit.

Annotations: every tool carries `readOnlyHint`, `destructiveHint`,
`idempotentHint` and `openWorldHint` (always false). The engine decides
destructiveness by the command id, never by these hints; a client may use the
hints to ask the human first, which is extra safety, not the safety.

Errors (T1-B `mcp/server.h`):

| Code | When |
|---|---|
| -32700 | a line that is not JSON |
| -32600 | not a JSON-RPC 2.0 request, or a call before `initialize` |
| -32601 | unknown method |
| -32602 | `tools/call` without a name or with non-object arguments; an unknown tool name |
| -32002 | `resources/read` of an unknown URI |

The engine-too-old refusal is a tool result with `isError: true` and the word
`engine-too-old`: the engine is not running, or it does not offer the
capability `agent.control` (protocol older than 111). It means update Sonora;
server and engine come from one build.

Cancellation: the client sends `notifications/cancelled` with a `requestId`.
The server then sends no reply for that request. It does not interrupt a
command already handed to the engine (the T1-B context is `NeverCancelled`);
cancel stops waiting, not the work. An applied job is one undo step per commit (a Full job is capped at 256 operations per commit, R-3).

Environment and arguments:

- `SONORA_AGENT_TOKEN`: the per-launch token, at least 32 bytes. It is read
  only from the environment, never from the command line (visible to every
  local process) and never logged. Docs, configs under version control and
  fixtures carry a placeholder such as `<your-launch-token-here>` only.
- `--schemas DIR`: the directory of `*.schema.json` files (the repository's
  `docs/protocol/ssp/v1/`, or the installed copy). Required; the server exits
  with status 2 without it or when a schema fails to load.
- `--mode auto|review` (default auto), `--profile full|careful`,
  `--endpoint PATH` (the engine's control socket; default is the engine's
  runtime path). These are T1-B's flags [pending]; the final set is that
  branch's `main.cpp`.

Profiles (ADR-0341, plan section 14.3). `AgentBegin.profile` is `full` only when
the engine's launch configuration grants it to the token; the grant sits in the
engine's record next to the token, the wire carries none. Without a grant the
job is `careful`: a third-party client such as katana gets Careful by default.
Careful is the ADR-0338 allow-list (mix only: buses, auxes, sends, inserts,
levels; 12 dB per strip per job; no transport, record, save, bounce, import or
delete). With `--profile full` (the default) the server asks the engine for
Full; if the engine refuses it the job runs as Careful. Pass
`--profile careful` to never ask. The grant is the engine's launch variable
`SONORA_AGENT_GRANT=full`, set beside `SONORA_AGENT_TOKEN` when the engine
starts; without it the engine refuses Full (`kAgentPolicy`).

Review and Auto:

- Auto: when the job ends its changes apply at once as one undo step.
- Review: changes are staged as a diff; only the operator approves or rejects
  in Sonora (`agent.approve`, `agent.reject` from a tool is refused
  `kAgentOperatorOnly`).
- Owner decision (C3, [pending], depends-on-unmerged): destructive commands
  **always** wait for operator approval, in every mode and every profile.
  Today's contract text says Auto with Full runs them at once; C3 supersedes
  it. The call returns `kAgentDestructive` ("needs approval") and nothing is
  deleted or overwritten until the operator approves. Careful still refuses
  them outright.
- Recording hold: while Sonora records, no job begins and writes and commits
  wait (`kAgentRecording`); only `transport.stop` runs.
- R-3 result (E1): History cannot group several commits as one undo, so a
  job is **not** always one undo step. A Full job is capped at 256 operations
  per commit and a larger change is committed in parts, one undo each.

## 2. Claude

Claude is the owner's own `claude` under his own login (ADR-0332). No API key,
and none goes in the config. Flags below were read from `claude --help` and
`claude mcp --help` on the owner's machine and from the official pages
code.claude.com/docs/en/mcp and /permissions on 2026-11-21. No prompt was run.

Config file, for example `~/sonora-mcp.json`:

    {
      "mcpServers": {
        "sonora": {
          "command": "/usr/local/bin/sonora-agent-tools",
          "args": ["--schemas", "/usr/share/sonora/ssp/v1", "--mode", "review",
                   "--profile", "careful"],
          "env": {
            "SONORA_AGENT_TOKEN": "<your-launch-token-here>"
          }
        }
      }
    }

The command path and schema directory above are examples: where the image
installs them is open (section 4). `args` may be `[]` when the server finds its
schemas itself [pending T1-B].

Headless run:

    claude -p --strict-mcp-config --mcp-config ~/sonora-mcp.json \
      --allowedTools 'mcp__sonora__*' \
      "list what you can do"

- `--mcp-config <configs...>` loads servers from JSON files; with
  `--strict-mcp-config` only those servers are used and every other MCP source
  (project `.mcp.json`, user config) is ignored.
- `--allowedTools` takes the permission rule `mcp__sonora__*`; the docs also
  accept the bare `mcp__sonora`, and the full `mcp__sonora__send_add` for one
  tool. In `-p` there is nobody to answer a permission prompt, so without an
  allow rule the calls are denied. Allow rules cannot carry parentheses for
  MCP tools. Sonora's own approval (Review, C3) is separate and is not a Claude
  permission.
- `claude --help` also lists `--permission-mode`, `--output-format`
  (`stream-json` shows the `system/init` message that AP-6 reads) and `--bare`
  (skips hooks and settings; it needs an API key, so it is not used, ADR-0332).
- The repository's other Claude runs (ADR-0332 Mix Assistant: `--restricted
  --tools ""` with a JSON reply; the harness's `claude -p --model sonnet`,
  ADR-0047) are separate uses; the Mix Agent run is the one above. Do not add
  `--tools ""`: the agent needs its MCP tools. Whether `--restricted` is
  compatible with MCP servers is not verified here (its help text mentions
  pairing it with `--strict-mcp-config`).

Claude Code, interactive, registering the server once:

    claude mcp add --transport stdio -e SONORA_AGENT_TOKEN=<your-launch-token-here> \
      sonora -- /usr/local/bin/sonora-agent-tools --schemas /usr/share/sonora/ssp/v1

`--` separates Claude's options from the server command; put another option
(here `--transport stdio`) between `-e` and the name, or the name is read as
another variable. Scope defaults to `local` (this project, in `~/.claude.json`);
`-s user` makes it global. Do not use scope `project`: that writes `.mcp.json`
into the repository, where the token would be committed. `claude mcp list` and
`claude mcp get sonora` check the connection.

Claude knows many tools through its own tool search, on by default, so a long
list does not fill the context at once. The token cost of the full list in
`system/init` is unmeasured (R-2). Timeouts: `MCP_TIMEOUT` (server start, ms)
and `MCP_TOOL_TIMEOUT` or a per-server `"timeout"` in ms (a tool call); the
default call limit is very long, so a bounce is not cut off.

## 3. katana

Source: /mnt/dados/source/katana, `README.md` (MCP section and safety model),
`docs/tools.md` ("MCP connectors" and "The agent's second tool set"),
`tools/mcp-teste/servidor.py` (an offline test server). Read-only; nothing there
was built or run for this file.

What katana's MCP client does (its docs):

- Config: `~/.katana/mcp.json`, or the file named by `KATANA_MCP_CONFIG`.
  Servers are `stdio` (`command`, `args`, `env`) or streamable HTTP (`url`,
  `headers`).
- Protocol `2025-06-18` (compatible versions accepted). Tools only: no
  prompts, sampling or OAuth. Its docs say "no resources" for the connector,
  though the agent has `ListMcpResourcesTool` and `ReadMcpResourceTool`; whether
  they work against this server is not verified. Plan for `ssp://about` being
  unreachable and use the read tools.
- Tools are listed as `server__tool`, so `sonora__send_add`.
- 60 s timeout per call; calls are logged to `~/.katana/mcp.log`; results are
  treated as data, wrapped as external content.
- `katana mcp` starts the configured servers and lists their tools.
- `KATANA_CONFIRM=1` (also `KATANA_TRUST=0`) asks before writing files,
  running commands or calling MCP tools. The default is no confirmation.

Config, `~/.katana/mcp.json`:

    {"mcpServers": {
      "sonora": {
        "command": "/usr/local/bin/sonora-agent-tools",
        "args": ["--schemas", "/usr/share/sonora/ssp/v1", "--mode", "review",
                 "--profile", "careful"],
        "env": {"SONORA_AGENT_TOKEN": "<your-launch-token-here>"}
      }
    }}

Use `--profile careful`: katana is a third-party client and gets Careful unless
the engine's launch grants it Full. Keep the key `sonora`.

Recommendations:

- Run with `KATANA_CONFIRM=1`. It is one more prompt before every call, which
  is safe and slow; the Sonora operator's Review approval is a second, separate
  gate that katana cannot press.
- 60 s per call: a render (bounce, stems, comp analysis) may take longer. Such a
  call can time out on katana's side while the engine continues. Ask for
  bounces from Claude, or check the result with a read tool afterwards. Whether
  katana's timeout is configurable is not stated in its docs.

Tool count. The full surface is 200+ tools. What katana's docs support: its
second tool set declares only a few tools with full schemas in the prompt
(`Bash`, `Read`, `Edit`, `Write`, `Grep`, `Glob`, `TodoWrite`, `AskUserQuestion`,
`WebSearch`, `WebFetch`, `ToolSearch`) and "lists the rest by name"; `ToolSearch`
returns the full description and schema of a tool listed by name only. The
documented design, "announced by name only and loaded on demand", costs no
context until used. katana's docs do not say that this applies to MCP tools,
and give no limit on how many MCP tools it accepts or how it places 200 MCP
declarations in a small model's context. Not verified: run `katana mcp` and
`katana tool` against the real server to see. How a small local model should
work with it, as far as the docs support:

1. Ask for the area by name ("mixer sends", "automation"): `ToolSearch` with a
   word such as `send` or `sonora__send` to get the declarations of the tools
   whose names match.
2. Read before writing: call a read tool of the area, then the write tool with
   the schema `ToolSearch` returned.
3. Prefer the small `careful` set: it is the ADR-0338 allow-list, far fewer
   tools than Full, so a small model is not shown what it may not use.
4. If a model still loses its way, an `ssp://tools/<area>` discovery resource
   is the planned remedy (ADR-0341 amendment, R-2), not built.

Trying it without a Sonora engine [pending T1-B]: the server's `--jsonl` mode
and the fake agent session (`contracts/api/testing/include/sonora/api/
fake_agent_session.h`, used by T1-B's tests) need no engine:

    printf '%s\n' '{"jsonrpc":"2.0","id":1,"method":"initialize","params":{}}' \
      | sonora-agent-tools --schemas docs/protocol/ssp/v1

The MCP framing answers with `serverInfo`. Whether the shipped binary can run
against the fake without an engine (a flag) is not decided: T1-B's tests use
the fake in-process, and the shipped binary connects to the engine socket and, when the
engine is not running, refuses a tool call with `engine-too-old` (T1-B
`engine_gate.h`; whether `ssp://about` is exempt is not verified). To check katana's side alone, `katana mcp` with its own
`tools/mcp-teste/servidor.py` entry proves the client works before Sonora is
involved.

What works when:

| Step | Claude | katana | Needs |
|---|---|---|---|
| Server starts, `initialize` ok | yes | yes | T1-B |
| `tools/list` shows tools | the seeded subset, then all | same | T1-B, then T2/T3 |
| A read tool returns the session | no | no | T2, E1 |
| A write tool stages a change | no | no | T3, E1 |
| Review: Approve applies as one undo | no | no | E1, U1 |
| Destructive request waits for approval | no | no | C3, E1, U1 |
| Config with real token and path | by hand | by hand | open question (section 4) |

"no" means: not until the slice on the right merges. katana's behaviour with
200+ tools is the one row that may need more than the slice.

## 4. Getting the token and the command path (open)

Open question, owned by T1-B and U1; nothing here is decided.

- The token is issued per launch by the engine and is not stored in the
  repository or in a committed config. How a client process receives it is not
  decided: the operator copying it by hand into the config is what the user doc
  assumes for now.
- Where `sonora-agent-tools` is installed and whether it is on `PATH` in the
  image (T1-B and packaging); the schema directory likewise.
- Target design (not built): the engine's launch configuration issues the token
  and records whether it grants Full. The panel U1 shows, per client, a button
  that copies a ready config: for Claude the JSON above with key `sonora`; for
  katana the `~/.katana/mcp.json` entry. Both contain the real command path
  and the token of this launch, shown only to the operator and never written
  to the repository. A token from an earlier launch is refused
  `agent: no agent rights`.

## 5. Smoke test (a human runs it with each client)

Preconditions: the pieces of the status table are merged; Sonora is running
with a session open and not recording; the config holds the current token.
Run once with Claude, once with katana.

1. `initialize`. Expect `serverInfo.name` `sonora-agent-tools`, version
   `ssp/1`, no error. Claude: `claude mcp get sonora` shows the server
   connected. katana: `katana mcp` starts it.
2. `tools/list`. Expect `send_add`, `track_new` and the rest of
   `coverage.json`, names with underscores, each with annotations. Claude shows
   `mcp__sonora__*`; katana shows `sonora__*`.
3. A read tool (for example the session overview). Expect the session's
   tracks as data. If it answers `engine-too-old`, update Sonora.
4. A write tool in Review mode: ask for one change, such as a send level.
   Expect: the answer says the job waits for review; nothing changed in the
   mix; Sonora shows the diff; **Approve** applies it as one undo step; Undo
   takes it back; Reject drops it.
5. A destructive request (for example delete a track). Expect
   `agent: destructive, needs approval` in every mode ([pending] C3): the track
   still exists until the operator approves. In Careful, the call is refused
   `agent: refused by policy`.
6. Optional: start recording and ask for any write; expect
   `agent: recording, held until transport stops`.

Final acceptance (owner-run, recorded by the coordinator in
`planning/FINAL-ACCEPTANCE.md`):

- **AP-6, Claude.** `claude -p --strict-mcp-config --mcp-config <sonora.json>
  --allowedTools 'mcp__sonora__*' "list what you can do"`. Pass: the
  `system/init` message lists every tool of `coverage.json` as
  `mcp__sonora__*`, and the count is logged.
- **AP-9, katana.** `katana mcp` with the Sonora entry in `~/.katana/mcp.json`
  lists the `sonora__*` tools, and one read call works through the katana
  agent (for example it reports the session's tracks). Pass: the listed count
  equals the Careful or Full surface the token grants, and the call returns
  session data, not an error.

## 6. Troubleshooting

| Symptom | Cause and fix |
|---|---|
| Server not listed, "command not found" or spawn error | `sonora-agent-tools` is not on the client's `PATH`; give the full path in `command`. Claude: `claude mcp get sonora`. katana: `~/.katana/mcp.log`. |
| Exits at once, status 2 on stderr | `--schemas` missing or a schema failed to load; fix the directory. |
| Tools listed, every call says `engine-too-old` | The engine is not running, or older than protocol 111. Start or update Sonora (server and engine are one build). |
| `agent: no agent rights` | Token missing, wrong, shorter than 32 bytes, or from an earlier launch. Copy the current one. The client may have dropped `env`: check the config key is `env` (Claude, katana) and the entry is under `mcpServers`. |
| `agent: refused by policy`, tools missing | Careful profile, or the token does not grant Full. The tool list may be the Careful set. Not a bug: ask for the change inside the mix, or use a Full-granting launch. |
| Claude: "not logged in" or login errors | Run `claude` once in a terminal and log in; `-p` never prompts for login. |
| Claude: calls denied in `-p` | Missing `--allowedTools 'mcp__sonora__*'`; or the key is not `sonora`, so the name differs. |
| Claude: server ignored | `--strict-mcp-config` needs `--mcp-config` in the same call; a project `.mcp.json` server of the same name takes precedence unless strict is used. |
| Tool not found, names look different | A client may sanitise or shorten names (characters outside `A-Za-z0-9_-` become `_`) or reject long ones; the server never emits a dot. Check `tools/list` raw: `printf` the `initialize` and `tools/list` lines into the server. If a name is cut, report it: the name rule is one function in the server. |
| katana: model calls the wrong or unknown tool | 200+ tools in a small model: use Careful, and `ToolSearch` by name first (section 3). Not verified end to end. |
| Timeout | katana 60 s per call; Claude by `MCP_TOOL_TIMEOUT` / per-server `timeout`. A render may outlast the client; read the result afterwards. |
| `agent: recording, held until transport stops` | Stop the transport. |
| `agent: waiting for the operator's review` | Approve or reject in Sonora. |
| `agent: another agent session is open` | One agent session at a time; finish or roll back the other (a second client counts). |
| `agent: session changed, read it again` | The operator edited meanwhile; the client reads again and retries once. |

Known gaps in this file: no run against a live engine; the exact flags of the
final server (T1-B `main.cpp`); katana's handling of long MCP tool lists and of
resources; how long names are treated by each client.
