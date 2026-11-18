# ADR-0294: The tuner follows the session key in VST3 and on insert

Status: Accepted (2026-11-18; plan planning/plans/native.tuner.md, merged in #988)

Amends ADR-0247's Consequences (its section 3 stands): the two follow-ups it
named, the VST3 tuner and a new tuner seeded from the key, are decided here.
No protocol (77), session format or window format change.

## Summary
`tuner_key_params(PluginRef, SessionKey)` in
`common/model/include/sonora/model/key_follow.h` is the one source of the
Sonora Tuner's Key and Scale values for a session key, in the plugin's
format-native form (ADR-0012 §5.2). LV2: `"key"`, `"scale"`, plain values,
exactly as ADR-0247 shipped them. VST3: the ParamIDs in decimal, normalised
values. `session_key_operation` calls it, so the VST3 tuner classes (stereo
and mono) now follow the key. A new insert is seeded from the same function
through the existing `AddInsert.params` (slice B of the plan, a later PR).

## Context
ADR-0247 followed only the LV2 tuner: a VST3 plugin's parameters are keyed
by ParamID and carried normalised, and the model had no table for them.
The plan assumed Key = ParamID 1, Scale = 2 and plain / max normalisation,
none of it measured.

## Decision
1. The VST3 tuner is recognised by its class id (`PluginRef::id`, 32
   upper-case hex digits), never by its display name. The class ids,
   ParamIDs and plain maxima are constants in the internal header
   `common/model/src/tuner_vst3.h`.
2. The constants are the measurement, not the plan's guess. Measured
   2026-11-18 with `sonora-plugin-host --probe` on the bundles built from
   main 673e7ae6c (Linux x86_64):

   | | stereo | mono |
   |---|---|---|
   | class id | `2046504473616C6375744E5361726E53` | `2046504473616C6375744D5361726E53` |
   | ParamID 1 | Bypass (DPF's) | Bypass |
   | ParamID 2 | Key, 12 steps | Key, 12 steps |
   | ParamID 3 | Scale, 6 steps | Scale, 6 steps |

   The plan's ParamIDs were off by one: DPF puts its bypass first, so the
   ParamID is the parameter table index plus one. The controller labels
   normalised k / max with choice k (Key 9/11 is "A", Scale 2/5 is "minor"),
   which confirms normalised = plain / max.
3. A ctest, `native_tuner_vst3_key_table_{tuner,tuner-mono}`
   (`plugins/host/tests/check_tuner_vst3.cmake`), probes both built bundles
   and checks the header's class ids, ParamIDs, step counts and the labels
   at the values the key sends. It is registered where the host is built
   with VST3, so a moved id fails CI rather than a recording.
4. Nothing changes on the audio thread or the wire: values reach the plugin
   through `PluginHosting::post_values` like any parameter move.

## Consequences
- The tuner's parameter table stays append-only (ADR-0011 §2.4): inserting
  a parameter before Key or Scale would move their ParamIDs and fail the
  table test, as it should.
- A VST3 tuner from a different build of the same class id with other
  ParamIDs is not a case: the class id is ours and fixed (format/CMakeLists).
- Clearing the key still leaves every tuner where it is (ADR-0247 §3).

## Alternatives
- Read the ParamIDs from the plugin at run time: rejected. The model is
  neutral and loads no plugin; constants plus a test against the built
  bundle fail loudly in CI, not silently while recording.
- Match the VST3 tuner by name: rejected, the name is display text.
- Use the plan's assumed ParamIDs 1 and 2: rejected by the measurement.
