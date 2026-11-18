# ADR-0233: AutoMatch time on the wire (SetAutomatchMs, protocol 72)

Status: accepted (contract; hookup into wire.h follows ui.workflow.preferences.rest)

## Summary

The interface's Preferences page sets the AutoMatch time while the engine
runs with one message, `SetAutomatchMs { uint32 ms }`, wire type 13,
protocol 72. Range 10..5000 ms, default 250: the values of `--automatch-ms`
(ADR-0027). Out of range is refused by the encoder and the decoder, with the
reason, and the engine keeps the time it had.

## Context

ADR-0027 made the AutoMatch time an engine preference, not a session setting,
set at start-up by `--automatch-ms`, and left "a UI Preferences entry needs a
protocol message" as a later line (automation.write.r1114). Protocol 71 and
wire types 11/12 are taken by EngineSettingsSet/Report
(ui.workflow.preferences.rest), whose files `messages.h` and `wire.h` are
claimed while that feature is open.

## Decision

1. `contracts/api/include/sonora/api/automatch.h` declares `SetAutomatchMs`,
   `kAutomatchMinMs` 10, `kAutomatchMaxMs` 5000, `kAutomatchDefaultMs` 250,
   `kAutomatchProtocolVersion` 72 and the wire type 13.
2. The message is the type byte and `ms` as a little-endian u32, exactly
   5 bytes, like every other message in `wire.h`. A short or long message,
   the wrong type byte or a time out of range is an error with a reason and
   leaves the output untouched.
3. Its own message rather than a field of EngineSettingsSet: the time belongs
   to automation (ADR-0027), not to the audio device settings, and a message of
   its own lets either feature land without the other.
4. No reply message of its own: the engine answers as it answers commands
   today, and a refused value is a held notice in the interface, not the
   status line. The range is in the contract, so the interface refuses before
   it sends.
5. `fake_automatch.h`'s `FakeAutomatchStore` is the engine's half as a fake:
   it decodes the bytes, stores an accepted time and keeps the old one on a
   refusal.
6. The time is still not saved in the session: a session opened elsewhere
   plays with that engine's preference, as in Pro Tools.

## Consequences

- Follow-up (hookup, after ui.workflow.preferences.rest merges): add
  `SetAutomatchMs = 13` to `wire::Type`, the encode/decode overloads to
  `wire.h`, the message to `messages.h`, `kProtocolVersion` to 72, the
  INDEX line, `FakeEngine` and `InProcessEngine` handling, and the engine
  passing the time to the session off the audio thread.
- Tests: `contracts/api/tests/test_wire_automatch.cpp` (label `contracts`).
