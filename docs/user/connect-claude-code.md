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
    export SONORA_AGENT_GRANT=full    # leave out for the Careful profile
    cfg="$(sonora-agent-tools --print-mcp-config claude \
        --schemas /usr/share/sonora/ssp/v1 --profile full --mode review)"
    rm -f ~/sonora-mcp.json
    (umask 077; printf '%s\n' "${cfg/'<your-launch-token-here>'/$SONORA_AGENT_TOKEN}" \
        > ~/sonora-mcp.json)
    sonora

For Careful, use `--profile careful` and no `SONORA_AGENT_GRANT`. The Setup
menu shows **Mix Agent...** only when the engine accepted the token.

## 2. Start Claude Code

In another terminal:

    claude --strict-mcp-config --mcp-config ~/sonora-mcp.json

Or register the server, from a terminal that holds the token:

    claude mcp add -e SONORA_AGENT_TOKEN="$SONORA_AGENT_TOKEN" --transport stdio \
        sonora -- /usr/bin/sonora-agent-tools \
        --schemas /usr/share/sonora/ssp/v1 --profile full --mode review

The steps above make a new token at every start, so remove the entry
(`claude mcp remove sonora`) and add it again each time. Keep the default
scope: a project `.mcp.json` would put the token in a repository. Never share
the token or either file.

## What the agent may do

- **Careful** changes only the mix and runs no command: no transport, record,
  save, bounce or import. Most Careful mix tools are not built yet (below), so
  today it can do little more than read and measure.
- **Full** adds transport, region edits, automation, markers, new tracks,
  groups, VCAs, folders, save, import and bounce.
- In every profile and mode, destructive actions wait for you to press
  **Approve** in the Mix Agent window. That includes bounce, Save As, import,
  cut, clear, delete, and placing, moving or trimming regions.
- `--mode review` is only the default: the agent may ask for `auto` on a job,
  which applies its non-destructive changes without a review.

## What it cannot do yet

- **Mixer:** no faders or pan, no inserts or plug-in settings (master inserts
  included), no sends, buses, auxes, output routing, monitor or presets. These
  tools have schemas but the server does not offer them.
- **Commands on one track:** arm, disarm, mute, solo and input monitor do not
  work, since the server sends no track with the command. To record through the
  agent, arm the tracks yourself first.
- **Open a session** or discard an autosave: refused by the safety contract.
- **Reads:** no plug-in catalogue, meters, presets or stored analysis.
- Quit, change the sample rate or choose audio devices: never allowed.

This list comes from reading the code; no agent run against a live engine has
confirmed it. Rules: ADR-0338 and ADR-0341. Details:
[mix-agent.md](mix-agent.md), [the client reference](../protocol/ssp/clients.md).
