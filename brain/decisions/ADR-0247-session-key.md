# ADR-0247: The session key, which the tuner follows (protocol 77, session format 29, window format 24)

Status: Accepted (2026-11-15; architect decisions delegated by the owner 2026-11-14)

## Summary
A session may have a key: a tonic and a mode (major or minor), or none, the
default. It is `SessionSettings::key`, written in the session file as
`"key": "A minor"` only when set, carried by `SetSettings` and outside edit
undo like every setting. The interface command `session.key` ("A minor",
"Bb major", "none"; Edit > Session Key... without one) sets it and, in the same
operation, moves every Sonora Tuner insert's Key and Scale to it. The tuner
reads those as the parameters they already are, so nothing new runs on the
audio thread. This closes ADR-0066 §6 and ADR-0192's second deferred part.

## Context
The Sonora Tuner (ADR-0011 N2) snaps to a Key and a Scale it holds as
parameters; its header already says the session's key reaches them as ordinary
parameter values, never as hidden processing. The key analysis (ADR-0066 §4)
reports a tonic 0..11 and a mode. There was nowhere to keep the key between
the two: no key field in the session format (ADR-0066 §6, ADR-0192).

## Decision
1. **The field.** `SessionKey{set, tonic 0..11, mode Major|Minor}` in its own
   header (`common/model/.../session_key.h`), a member of `SessionSettings`.
   An unset key is tonic 0, major, so "none" has one value. `settings_problem`
   refuses anything else. One text form serves the file, the wire and the
   interface: the tonic in sharps (as the analysis' `tonic_name`) and the mode,
   `"C# minor"`. The reader takes only that canonical spelling; the command
   also takes flats, short modes and "none" (`parse_session_key`).
2. **Format and wire.** Session format 29: a top-level `"key"` after
   `left_takes`, only when set. The step v28->v29 fills nothing in; a file at
   28 or lower that holds the key is refused. On the wire `SetSettings` and the
   snapshot's settings carry `"key"` the same way, so the window format goes to
   24 and the protocol to 77; a peer of 76 is refused at Hello.
3. **Following.** `session_key_operation()` (`key_follow.h`) builds one
   Compound "Session Key": the `SetSettings`, then for every insert of the
   Sonora Tuner (LV2 `urn:sonora:native:tuner` and `-mono`) on any strip a
   `SetInsertParams` with `key` = tonic and `scale` = 1 (major) or 2 (minor),
   the tuner's plain values, its other values left as they are. The engine
   posts changed parameter values to the running plugin as it posts any
   (PluginHosting::post_values, the parameter ring): no new code on the audio
   thread. Clearing the key leaves every tuner where it is. A tuner set by hand
   afterwards keeps its own until the key is set again.
4. **Undo.** Settings and parameter values are both outside edit undo
   (History), so the key is not an undo step, as the tempo map is not; going
   back is setting the previous key.
5. **Interface.** `session.key` is an interface command (as `tempo.edit`): with
   no text it opens the Session Key dialog offering the key in force; with one
   it sends the operation; a refusal stays in the dialog.

## Consequences
- The analysis' result maps onto a key with `key_from_analysis(tonic, minor)`
  and its text (`tonic_name` + mode) is what the dialog takes, so a suggestion
  can be typed or, later, offered.
- The VST3 build of the tuner is not followed: its parameters are keyed by id
  and normalised, and the appliance loads the LV2 bundles. A follow-up.
- A tuner inserted after the key is set starts at its own defaults until the
  key is set again. A follow-up seeds a new tuner from the session key.
- Amended by ADR-0294: the VST3 tuner follows the key (measured ParamIDs),
  and a new tuner is seeded from it through `tuner_key_params`.

## Alternatives
- A "follow" parameter in the tuner, or the host overriding Key and Scale at
  post time: the first adds a parameter the DSP never reads, the second plays
  values the document does not hold (hidden processing, ADR-0011 §4).
- A key per tempo-map entry (key changes over time): no consumer needs it yet;
  the field can become a map in a later version.
- Running the key analysis from the engine and offering the result: the
  analysis is `sonora-analyze`'s (ADR-0011 §3.4), invoked by nothing in the
  engine today. A follow-up, not this field.
