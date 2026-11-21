# The local Claude engine (developer note, ADR-0332 slice L2)

`ClaudeCodeCliEngine` (`assistant/include/sonora/assistant/claude_cli_engine.h`)
is the one real `ClaudeEngine`. It runs the operator's own, logged-in
`claude -p`; Sonora holds no key and this code opens no socket. Without the CLI,
a login or a plan that includes Claude Code, the feature reports why and the
rest of Sonora works as before.

## Pieces

| Piece | Where | Role |
|---|---|---|
| `build_claude_process` | `claude_command.h` (L1) | argv, scrubbed env, stdin body, caps |
| `ClaudeCodeCliEngine` | `assistant/src/cli/claude_cli_engine.cpp` | jobs, cancel, probe |
| `claude_result_from_outcome`, `claude_status_from_probe` | `assistant/src/cli/claude_cli_reply.cpp` | what the CLI printed -> state |
| `JobRunner` / `ThreadJobRunner` | `claude_cli_engine.h` | where the blocking launcher call runs |
| `PosixProcessLauncher`, `MonotonicClock` | `assistant/src/posix/` (UNIX edge) | fork/exec, pipes, caps, stop ladder |

Every dependency is injected: the launcher, the job runner, the inherited
environment and (for the launcher) the clock. Callers on the UI thread call
`start()` and `cancel()` only; both return at once. `probe()` blocks for two
short child runs (`claude --version`, `claude auth status --json`) and is
called from a worker. Nothing here is reachable from the audio thread.

## States

| What happened | `Unavailable` |
|---|---|
| `claude` not on PATH | `NotInstalled` |
| older than `kMinClaudeCodeVersion` | `NotInstalled` (version shown) |
| auth status says logged out, or the reply says "not logged in" / "/login" | `NotLoggedIn` |
| the reply says the plan does not include Claude Code | `NotEntitled` |
| past the time limit (stdin closed, SIGINT, SIGTERM, SIGKILL, reaped) | `TimedOut` |
| `cancel(job)` | `Cancelled` |
| output past 1 MiB, not JSON, no `result`, or refused by `accept` | `BadReply` |
| any other non-zero exit or `is_error` | `EngineError`, first stderr line in `detail` |
| `system/init` offers a tool outside `mcp__sonora__*`, or an `assistant` event calls one | `EngineError` |
| tools enabled (`mcp_config` set) and no `system/init`, or init without a `tools` array | `EngineError` (fails closed) |
| tools enabled with `stream == false` | `EngineError` before anything is spawned: only stream-json shows tool events |

The login and plan wording is matched on text; the exact strings are a RUN
item of `planning/FINAL-ACCEPTANCE.md` (needs the owner's account).

## Privacy

The prompt goes to the child's stdin only, never argv. Nothing writes the
prompt, the reply or the CLI's output to a log; they reach only the caller's
callbacks. The child runs in an empty temporary directory removed after it is
reaped, in its own process group (so its helpers are stopped with it). Every
descriptor of the host above stderr is closed in the child before exec.

## Tests

- `assistant_claude_cli_engine`: the engine on `FakeProcessLauncher` and a
  held job runner; every state above, progress, cancel queued and running.
- `assistant_posix_process_launcher`: stub `claude` shell scripts in a temp
  directory that is the child's whole PATH (the real CLI can never run):
  stdin/argv/cwd, not found, output cap, stdin closed early (no SIGPIPE death),
  timeout escalation to SIGKILL with the child reaped, cancel, and the engine
  end to end. Deadlines come from a scripted clock, not the wall clock.

## Known limits

- `ProcessLauncher::run` returns when the child ends, so stream-json progress
  events are reported after the run, not live. A streaming seam is a follow-up
  for the Preset Agent's long jobs.
