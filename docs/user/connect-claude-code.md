# Connect Claude Code to a running Sonora

The `.deb` installs `sonora-agent-tools` (an MCP server on stdin/stdout) in
`/usr/bin`, its schemas in `/usr/share/sonora/ssp/v1` and, beside it,
`sonora-analyze`. With `install.sh --prefix P` replace `/usr` by `P` below.
It talks only to the local engine socket. You need your own Claude Code.

**The agent is off in a normally started Sonora.** The engine accepts it only
when it is started with a token of 32 bytes or more in `SONORA_AGENT_TOKEN`.
The application menu sets none, and nothing in the interface can turn it on.

## 1. Start Sonora with the agent on

Close any running Sonora. In a bash terminal:

    export SONORA_AGENT_TOKEN="$(openssl rand -hex 32)"
    # export SONORA_AGENT_GRANT=careful    # only to limit this launch to Careful
    cfg="$(sonora-agent-tools --print-mcp-config claude \
        --schemas /usr/share/sonora/ssp/v1 --profile full --mode review)"
    rm -f ~/sonora-mcp.json
    (umask 077; printf '%s\n' "${cfg/'<your-launch-token-here>'/$SONORA_AGENT_TOKEN}" \
        > ~/sonora-mcp.json)
    sonora

The token grants Full by default. For Careful, use `--profile careful`, or
start Sonora with `SONORA_AGENT_GRANT=careful`. The Setup
menu shows **Mix Agent...** only when the engine accepted the token.

## 2. Start Claude Code

In another terminal:

    claude --strict-mcp-config --mcp-config ~/sonora-mcp.json

Prefer that file (mode 0600). `claude mcp add` also works, from a terminal
that holds the token:

    claude mcp add -e SONORA_AGENT_TOKEN="$SONORA_AGENT_TOKEN" --transport stdio \
        sonora -- /usr/bin/sonora-agent-tools \
        --schemas /usr/share/sonora/ssp/v1 --profile full --mode review

**Warning:** this puts the token on the command line, where the process list
shows it to other users of the machine while the command runs, and Claude Code
then keeps it in its own settings file. The steps above make a new token at
every start, so you would also have to `claude mcp remove sonora` and add it
again each time. Keep the default scope: a project `.mcp.json` would put the
token in a repository. Never share the token or either file.

## What the agent may do

- **Careful** mixes inside limits: track and bus faders, pan, mute and solo,
  new buses and auxes, sends, outputs, and the order, bypass and parameters of
  inserts already there, groups, VCAs and folders. It removes only what it
  added and runs no command: no transport, record, save, bounce or import.
- **Full** has no mix limits and adds transport, record arm, track mute, solo
  and input monitor, region edits, automation, markers, new tracks, monitor and
  hardware routing, insert active and sidechain key, save, import and bounce.

## What waits for you, and what does not

**Mix changes cannot be undone:** faders (track, bus, VCA), pan, mute, solo,
send levels, monitor settings, plug-in parameters and bypass, and session
settings are outside Undo. Use Review, so you see them before they apply; the
track mute and solo commands act at once even there.

You approve in the Mix Agent window.

- These wait in every mode: bounce, stem export, Save As, Save Copy In, templates, import,
  cut, clear, delete time, strip silence, deleting a track or VCA, track
  commit, removing unused tracks, playlists or files, and any job that placed,
  moved or trimmed a region.
- **In Full, removing your own insert, send or bus is NOT held.** In an Auto
  job it is applied without asking. Removing a marker and editing automation
  are not held either, nor is shifting regions. Undo takes these back.
- `--mode review` is only the default: the agent may ask for `auto` on a job.
- In Review too, commands act at once and are not part of the job's diff:
  transport, record, arm, track mute, solo and input monitor, Save.

## What it cannot do yet

- **Add or replace a plug-in**, or load its saved state: no `insert.add`,
  `insert.replace` or `insert.state`, on any strip, the master included.
- **Presets:** cannot list, read or apply them.
- **Master fader and pan.** Inserts already on the master can be moved,
  bypassed, removed and (LV2) set.
- **VST3 parameters:** `insert.set_params` takes LV2 inserts only.
- **Open a session** or discard an autosave: refused by the safety contract.
- **Measure a large session:** a measure render has 120 s. A `mix` or `master`
  job must measure before it commits, so on a session that takes longer to
  render, ask Claude to work in a `general` job.
- **Reads:** no plug-in catalogue, meters or stored analysis.
- Quit, change the sample rate or choose audio devices: never allowed.

These lists come from reading the code; no agent run against a live engine has
confirmed them. Rules: ADR-0338, ADR-0341 and ADR-0348. Details:
[mix-agent.md](mix-agent.md), [the client reference](../protocol/ssp/clients.md).
