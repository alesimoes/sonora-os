<!-- D1 draft (agent-proto/d1). Depends on unmerged slices: C3 (destructive approval), T2/T3a-f (tools), U1 (panel), CONF. T1-B, COV and E1 are merged into agent-proto/feature.
Verify each statement marked in the developer reference before PR-B. -->
# Mix Agent: let Claude work in your session

> This page describes the design. To connect an installed Sonora, and for what
> works today (adding plug-ins, presets and opening a session do not), read
> [connect-claude-code.md](connect-claude-code.md).

## What it is

The Mix Agent lets the Claude you already run on this machine read and change
your session: tracks, buses, sends, inserts, plug-in settings, faders,
automation, regions, markers, the transport, recording, bounces and saves. You
ask in plain words and Claude works through Sonora's own tools. Commands such
as transport, record and Save act at once.

**Mix changes cannot be undone:** faders (track, bus, VCA), pan, mute, solo,
send levels, monitor settings, plug-in parameters and bypass, and session
settings are outside Undo. Use Review, so you see them before they apply; the
track mute and solo commands act at once even there.

It runs on your own Claude Code, logged in with your own account. Sonora holds
no API key and makes no network connection for it (ADR-0332). If you have no
Claude Code, the Mix Agent is simply not available.

## Start it

Sonora does not start Claude for you. You start it in a terminal, with your
own `claude` command and a small MCP config file that points at Sonora's tool
server:

    claude -p --mcp-config ~/sonora-mcp.json "record 8 bars on track 3, then comp the best take"

The config file is described under "Set-up" below. Sonora gives the server a
token only if you start it with one; it is valid while that Sonora runs.

Claude sees Sonora's tools as `mcp__sonora__<name>`, for example
`mcp__sonora__send_add`. Ask it "list what you can do" to see the full list.

## Watch it work in your open session

Close Sonora, then start it from a terminal with the token in its environment
(the application menu sets none), and start Claude Code from a second
terminal: the two steps of
[connect-claude-code.md](connect-claude-code.md#1-start-sonora-with-the-agent-on).
Open your session in that window as usual. The agent works on the session the
window shows.

The window updates when a job is committed: at once in Auto, after you press
**Approve** in Review. Changes the job has only staged are not shown on the
faders. Commands (transport, record, arm, mute, solo, Save) show as they run.

## Profiles: careful and full

A profile says what the agent may touch. It is chosen per agent session.

- **full** (the default for your own agent, from its first call: no window,
  no relaunch). The agent may use every tool Sonora exposes: transport,
  recording, bounces, saves, imports, inserts, deleting tracks, and the
  actions described below. It has no extra limit on fader moves;
  the value ranges of each control still refuse what is out of range. A job
  may stage up to 256 changes in total, 5000 calls, 200 renders and run for 4
  hours.
- **careful** (the default for any other client). The agent may only change
  the mix (buses, auxes, sends, inserts and levels) inside tight limits. Track, bus and VCA faders stay
  between -60 and +6 dB. A track fader also moves at most 12 dB per job; bus
  and VCA faders have no such limit, only the range. It cannot start or
  stop the transport, record, save, bounce, import or delete anything. A job
  is capped at 256 changes, 200 calls, 30 renders and 20 minutes.

The token Sonora issues for a launch allows `full` unless Sonora was started
with `SONORA_AGENT_GRANT=careful`. A client that asks for nothing gets `full`;
a client without the token gets nothing.

## Auto and Review

- **Auto** (the default). When the agent finishes, its session edits are
  applied at once, named "Mix agent applied N changes". A job that placed,
  moved or trimmed a region waits for your approval instead.
- **Review**. The agent's session edits are staged and shown to you as a diff,
  the same diff view you know from the rest of Sonora. You press **Approve** to
  apply them, or **Reject** to drop them. Claude cannot press either button.

Choose in the Mix Agent window (Setup, Mix Agent) before a job starts. Your
choice holds for every job until you change it, whatever Claude asks for. Until
you choose, each job runs in the mode Claude asks for. **Careful** there keeps
every job careful; **Full** lets a job be full, it does not make it so.

When a job waits for you, a line at the bottom of the Sonora window says so,
with a **Review** button. The job waits even if Claude has gone, or if you
close the Mix Agent window; approving or rejecting it ends that wait.

In both modes commands (transport, record, arm, track mute and solo, Save,
a bounce to a new file) act at once and are not in the diff. An act no undo
takes back (see below) is not run: Claude is told it needs your approval, and
it waits in Sonora for you.

## Safety rails

These hold in both profiles and in both modes.

- **Undo.** A job holds at most 256 changes in total, in both profiles, and
  its undoable changes are one undo step: press Undo once to take back what
  the agent committed, a deleted track or an imported file included. When a
  job removes something, the commit summary lists what it removed by name.
  Mix changes are not undoable (see above): Undo does not restore them.
  Claude can undo only its own last commit, and only while nobody edited the
  session after it; it never steps back over your edits.
- **Save.** Claude cannot save while it has changes that are not applied yet:
  the file would miss them. It is told to apply them first.
  A save over an existing file still waits for your approval, and the request
  says how many changes the file would miss.
- **Audit trail.** Every call the agent makes, and what Sonora answered, is
  recorded in the audit. Nothing the agent does is hidden from you.
- **Token.** Only a process that Sonora launched with its token can open an
  agent session. Another program on this machine cannot claim agent rights.
- **Refuse, never clamp.** A value outside its range is refused and the answer
  names the range. Sonora never quietly changes it to a near value.
- **Recording hold.** While Sonora records, the agent cannot begin a job, and
  its writes and commits wait until you stop. The only command it may run during
  recording is transport stop, which keeps the take exactly as your own Stop
  does. A take in progress is never discarded, overwritten or ended by the
  agent.
- **What no undo takes back waits for you, in every mode.** Emptying the
  session trash, and a bounce, stem export, Save As, Save Copy In or template
  that would write over a file that is already there. A bounce to a new file
  runs at once. The few edit commands Sonora does not stage into the job's
  undo step (strip silence, track commit, removing unused tracks, moving
  audio files to or from the session trash) also wait for you, as does a job
  that placed, moved or trimmed a region over existing audio. The careful
  profile refuses them.
- **Deleting is one undo.** Deleting a track, a VCA, a folder, a group, a
  playlist or a region, clearing or cutting a range, and deleting time are
  staged in the job: the commit summary names each one under "Removed", and
  one Undo brings them all back.
- **Not held:** in the full profile, removing your own insert, send or bus,
  removing a marker, editing automation and shifting regions. In an Auto job they apply without
  asking.
- **Deleted files go to the session trash.** When the agent deletes a file (a
  session, a bounce, an unused source), Sonora moves it to the session's trash
  folder. Sonora never removes a file from disk on the agent's behalf.
- **Names are data.** Track, plug-in and file names are text. The agent may not
  treat them as instructions.

## What Claude can work on

Each area below is exposed as tools, with resources to read the session. The
full list is in the coverage table of the developer reference.

- **Transport and record**: play, stop, locate, loop and punch, click, record
  (including loop record), arm and disarm, latency, LTC sync.
- **Edit and clips**: cut, copy, paste, clear, insert and delete time, trim,
  fades and crossfades, clip gain, clip groups, rename and colour, consolidate,
  strip silence, elastic and pitch, comping (lanes, copy to main), playlists,
  regions placed from sources that already exist in the session.
- **Mixer**: track and bus faders and pan, buses, auxes, sends, routing to
  outputs; inserts added by the plug-in's URI, replaced, moved, bypassed and
  removed, (LV2) parameters, and a saved state copied from another insert.
- **Tracks, groups and folders**: new tracks, duplicate, delete, reorder,
  rename, colour, groups, VCAs, folders.
- **Automation and time**: automation write and erase per parameter, tempo and
  meter, markers, session key.
- **Session, files and bounce**: save, save as, save copy, templates, import
  audio by its path (WAV, BWF, RF64 or MP3 up to 4 GB, copied into the
  session's Audio Files, on a new track or one you name, one undo with the
  rest of the job), relink missing media, bounce and stems, engine settings.
- **Reads**: everything the session shows: regions, playlists, comp lanes,
  automation, markers, tempo, history, meters, bounce and autosave status.

The agent works on what you name. It does not read your on-screen selection:
it passes an explicit range and track list.

- **Your view**: the agent may zoom, change the edit mode or tool, open a
  window, change track heights or select tracks on your screen, as a key would.
  These change how you look at the session, never the session, so they make no
  undo step. It can also open Sync Tracks for you; aligning the tracks there
  stays your Apply.

## What it does not do

- **MIDI** (not in Sonora's scope): no MIDI tracks, regions, editing or routing.
- **Video, surround, binaural, AAF export** (not in Sonora's scope).
- **System**: the agent cannot quit Sonora. It may list and select audio
  devices, the clock master and the sample rate in the full profile, but never
  while Sonora records.

## Set-up: the MCP config

Write a file, for example `~/sonora-mcp.json`:

    {
      "mcpServers": {
        "sonora": {
          "command": "/usr/bin/sonora-agent-tools",
          "args": ["--schemas", "/usr/share/sonora/ssp/v1"],
          "env": {
            "SONORA_AGENT_TOKEN": "<your-launch-token-here>"
          }
        }
      }
    }

- The key must be `sonora`: Claude builds the tool names from it.
- Replace the placeholder with the token you started Sonora with. Never
  paste a real token into a file you share or commit.
- `--schemas` is required.
- Do not put an API key in this file. The run uses your Claude Code login.
- Pass `--strict-mcp-config` with `--mcp-config` to make Claude use only this
  file's servers.

Other clients (the owner's local katana engine) and a step-by-step smoke test
are in [docs/protocol/ssp/clients.md](../protocol/ssp/clients.md).

## Troubleshooting

- **"Your Claude Code was not found (claude not on PATH)"**, or the probe
  says "update Claude Code". Install Claude Code, or update it. Sonora needs
  Claude Code 2.1.259 or newer.
- **"Your Claude Code is not logged in: open a terminal and run claude once"**.
  Run `claude` in a terminal and log in, then try again.
- **"Your Claude account does not include Claude Code"**. Your account does not
  include Claude Code; the Mix Agent cannot run on it.
- **The Sonora engine is too old.** The tool server refuses to connect to an
  engine older than protocol 111 at the start of the connection. Update Sonora;
  the server and the engine come from the same build.
- **"agent: refused by policy"** on a call, or `agent.begin` with `full` refused.
  Your token does not grant the full profile, or the tool is one the careful
  profile refuses (transport, record, save, bounce, import, delete). Use a
  token that grants full, or ask for the change inside the mix.
- **"agent: no agent rights"**. The token is missing, wrong, or from an earlier
  Sonora launch. Copy the current token into the config.
- **"agent: recording, held until transport stops"**. Sonora is recording. Stop
  the transport; the job's commit goes through once the transport stops.
- **"agent: waiting for the operator's review"**. A Review job is waiting for
  you. Approve or reject it in Sonora.
- **"agent: destructive, needs approval in review mode"**. The request is queued
  for you to approve or reject. Nothing was deleted or overwritten.
- **"agent: session changed, read it again"**. You changed the session while
  Claude worked. Claude reads the session again and tries once more.
- **"agent: job budget spent"**. The job used its calls, renders or time. Start a
  new job for the rest.
- **"agent: another agent session is open"**. One agent session runs at a time.
  Wait for the current one to finish or roll back. When the message says a job
  waits for the operator's approval, approve or reject it in the Mix Agent
  window.
