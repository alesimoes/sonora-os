# ADR-0270: The engine switches to a session's sample rate (protocol 92)

Status: Accepted (2026-11-16; owner bug, grade senior, coordinator-launched)

## Summary
Opening a session whose sample rate differs from the one the engine runs at
no longer refuses. As Pro Tools moves the audio interface to the session's
rate, Sonora asks the engine to switch: the engine moves the audio server to
the rate (PipeWire: `clock.force-rate` in the settings metadata), sees its own
stream stop for it, leaves its main loop and `execv`s itself with `--rate`
set to the new rate. The interface reconnects, and once the engine's document
is at the rate it runs the Open (or New, or New from Template) it was asked
for. Protocol 92 adds the command `engine.rate.switch` (argument: the rate in
Hz, one of 44100, 48000, 88200, 96000) and the capability `engine.rate`. The
image's PipeWire allows those four rates, 48000 by default.

## Context
The owner (2026-11-16): an imported Pro Tools session at 44100 Hz was refused
with "it cannot play here until sample-rate conversion exists". The engine is
sized for one rate when its session is constructed (ADR-0003): buffers, the
click, the plug-in hosts' `prepare`, latency, the backend's `required_rate`,
which `JackBackend::open()` refuses when the server runs at another. The
audio-device contract (ADR-0248) moves only the device at run time; "the
sample rate is the session's ... fixed for an activation". The image pinned
the graph at 48000 (`pipewire-sonora.conf`) so nothing could re-clock a take.

## Decision
1. **A switch is a restart, never a change under `Session::process()`.**
   The real-time path is untouched: no buffer is resized and no rate is read
   anywhere new. `main()` calls `run_engine()`; a switch makes it return
   with every object destroyed (folder lock, socket, backend, plug-in hosts)
   and `main()` replaces the process (`/proc/self/exe`, same pid, so systemd
   and `run-sonora.sh` see the same engine) with `--rate` replaced.
2. **The server is moved before the restart, and seen to move.** On the
   control thread, `RateSwitch::request()` writes `clock.force-rate R` and
   waits (bounded, 3 s) for the running stream to stop, which a JACK client
   does on any graph rate change. A server that does not move is put back
   (to the force the process started with, else 0) and the command is
   refused: "the audio server stayed at 48000 Hz ... its allowed rates
   (clock.allowed-rates) must include it". With no stream (no device open),
   the restart goes ahead and the engine that comes back says why it has no
   device if the server did not move. The ALSA and fake backends move
   nothing: the restart opens the card at the rate.
3. **Who undoes the force.** The restarted process carries
   `SONORA_FORCED_RATE`; when it quits (not to switch again) it writes
   `clock.force-rate 0`, so the unit's next start at its default rate finds
   the server there. A process killed outright leaves the force; the next
   engine at another rate then has no device and says why
   (follow-up: clear a stale force at start).
4. **Refusals.** A take recording, or one starting or closing, refuses
   (the restart would end it mid-file); a rate outside the four refuses;
   the rate already running is Ok and restarts nothing. The interface holds
   the engine's refusal (`heldNotice`), never the 2.5 s line alone.
5. **The interface waits on state, not time.** `SessionModel` keeps the
   asked open (`RateOpen`, with the operator's discard already given) and
   runs it from `documentUpdated()` once the document is at the rate:
   after the reconnect to the restarted engine, or at once from FakeEngine,
   which stands for the restarted engine (Hello and an empty document at the
   rate). New Session lights every rate when the engine announces
   `engine.rate`, and the template browser no longer marks a template at
   another rate unusable.
6. **The image allows the session rates.** `default.clock.allowed-rates =
   [ 44100 48000 88200 96000 ]`, `default.clock.rate = 48000`, the quantum
   pin unchanged, `node.rules` still deleting `node.force-rate` so no client
   node forces the graph. `settings.check-rate` now accepts a metadata force
   to one of the four; `tools/test-quantum-pin.sh` checks a force outside
   them (192000) is still refused. A development machine's PipeWire is the
   operator's: `audio-stack/README.md` gives the user drop-in that allows
   the rates; nothing writes it.

## Consequences
- A metadata force to a session rate mid-take now re-clocks the graph and
  ends the take, as any server change does (ADR-0007 M2). Only the engine
  writes it on the image, and it refuses over a take.
- Unsaved edits of the old session are dropped by the restart; the Open,
  New and New from Template paths ask for "Discard edits" before they ask
  for the switch, as before.
- The reply to the switch can be lost with the socket the restart closes;
  the interface keys on the document's rate, not on the reply.

## Verification
`api_engine_rate` (contract and FakeEngine), `rate_switch_commands`
(control server), `rate_switch` (decision and restart line),
`client_engine_rate_switch` (sonora-engine on drivers/fake switched twice
over its socket), `ui_session_rate_switch` (Open, New, refusal held, no
capability).
