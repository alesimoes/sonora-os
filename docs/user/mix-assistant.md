# Mix Assistant and the Claude option

## What it is

Setup > Mix Assistant... suggests mix changes as a list of steps. Each step
shows its reason and a row for every value it changes, before and after. The
native planners run on this machine. An optional layer can also ask Claude for
a plan (ADR-0307, ADR-0155).

## How to use it

1. Open Setup > Mix Assistant... Type what you want (for example "vocal
   forward, less mud") and pick a scope: All, Gain, Buses, Parallel or Space.
2. Press **Suggest**. The NATIVE group lists steps. If Claude is on, a CLAUDE
   group follows. Press Cancel to stop waiting for Claude.
3. Tick the steps you want and press **Apply (N)**. All ticked steps become one
   undo step, "Mix Assistant". Edit values in the mixer afterwards; the cards
   are read only.
4. If the session changed after the suggestion, Apply is refused ("session
   changed, suggest again"). Suggest again.

The engine must offer the Mix Assistant, or the window says it does not. A gain
step needs the session's audio measured first. If it is still being measured,
the window asks you to suggest again in a moment.

## The Claude layer

- **Off by default.** Turn it on in Settings > Assistant, "Use Claude". While
  off, nothing is sent and no connection is made.
- **Your own key.** Paste an API key with Replace. Remove deletes it. The key
  is stored on this machine in `$XDG_CONFIG_HOME/sonora/assistant.key`, owner
  only, shown masked and never logged. It is never part of the request body.
  Without a key the window says "Claude: no API key stored".
- **What is sent.** Track, bus and insert names, ids, channel counts, gain,
  pan, mute, send levels, and measurements (loudness, true peak, crest, band
  levels, correlation), plus the text you typed. Press **What is sent** to see
  the exact request body before anything leaves. It travels inside a fixed
  instruction that names the model.
- **What is never sent.** Audio, plug-in parameter values and file paths.
- **TLS only.** The request goes to `https://api.anthropic.com/v1/messages`.
  The certificate and host name are always verified, with no switch to turn
  that off. A build without TLS says "this build has no TLS" and sends
  nothing. Nothing is ever sent in clear text.
- **One call per click**, 30 s timeout, no retry, nothing in the background.
  The request is capped at 64 KiB. If the session is too big it drops spectra,
  then insert names; if still too big Claude is not asked.
- **The reply is untrusted.** It may only set track gain, track pan, send level
  or bus gain, on ids that exist, with values in range. Anything else refuses
  the whole reply. You still review and tick each step.
- If Claude fails (offline, bad key, API error, bad reply), the window says so
  and the native steps stay.

## Limits

- The model name is editable (1 to 64 characters). Default `claude-sonnet-4-5`.
- Faders, send levels and aux gains are not restored by a plain edit undo. The
  engine puts them back on the next Undo while the session is still at the
  revision of the Apply. Redo restores the structure, not those values.

## What it does not do

- It never sends audio.
- It does nothing in the background and never applies a step you did not tick.
