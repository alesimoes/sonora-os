# ADR-0388: AS Stereo Lock and AS Bass Mono v2, with old sessions unchanged

Status: Accepted (dsp-engineer for the architect, 2026-12-27; plan
`planning/plans/native-stereo-lock-bass-mono-v2.md`). Amends ADR-0382 and ADR-0383.

## Summary

- §1: A session stores only the parameter values that were moved, and the
  engine restores them by port. `native::load_state` is not on that path, so
  `ParamInfo::absent_value` protects nothing there. A parameter that would
  change an old session's sound has the old behaviour as its port default.
- §2: A new insert is written with the new behaviour by the DAW:
  `ui/qt/src/new_insert_params`. A copy keeps its source's values.
- §3: Stereo Lock `law`: 0 the old law, bit for bit (its goldens are not
  regenerated), 1 the proportional law. Strength, per-band depth, range and
  timing act under law 1; solo, monitor and compression under both.
- §4: Bass Mono `clean_law`: 0 the old Clean, 1 Clean with its -6 dB point on
  the dial. New inserts start on Clean, law 1: no slope of a new insert turns
  the side over. The copy at 100 % / 100 % is faded, not switched.
- §5: Telemetry stays at four curves; the Lock's hold several series each.

## 1. How a session comes back

Checked in the code for slice C0, which was to prove that every restore goes
through `load_state`. It does not. `PluginHosting` sends the document's
`InsertMix::params` (port keys, LV2 plain or VST3 normalised) to the host, and
a key it lacks is never sent. `load_state` runs in the harness, the tests and
the preset tools. The Finisher had met the same limit (`param_tables.cpp`,
`FIN_ENGINE_PARAM`). Routing every restore through `load_state` would change
the engine's hosting and could not tell an old insert with nothing moved from
a new one, so the plan's fallback is taken: missing means old.

Two consequences:
- No range of an existing parameter changes. A VST3 session stores normalised
  values, so growing `slope` from 0..4 to 0..5, as the plan had it, would have
  re-read a saved 18 dB/oct as 24. The new Clean is a separate parameter.
- An insert added by something other than the DAW's insert menu (an agent,
  a VST3 entry, another host) starts on the old law, and says so on the panel.

The Finisher builds both processors from defaults plus its profile's values,
so it runs the old laws and its goldens stand.

## 2. Stereo Lock, law 1

- Narrowing, dB: `max(strength * depth * 20 log10(k_need), -range)`, `k_need`
  as ADR-0383 step 4. The old AMOUNT was a floor on the side gain: all its
  effect was in the first 10 to 42 % of the travel.
- Centring: `strength * bal_depth` of half the dead-banded difference, the
  knee widened from T..2T to T..4T.
- Attack and release per band. The attack runs to the last 0.05 dB (it was
  0.25 dB, which left small moves to the release). The estimator's noise is
  kept out by not following a target within 0.25 dB of a settled one.
- Both laws move the same smoothed state, so converting while playing glides.
- Compression, after the correction: `dsp::compressor_curve_db`, 6 dB knee, on
  a peak held 12.5 to 25 ms, at the control rate, as a delta in phase with the
  band. Off adds exactly zero. Latency stays 0.
- Solo and Monitor: ten weights crossfaded over 10 ms; not computed when unused.

The old global attack and release do not reach a law 1 band. The panel's
convert button copies them, and AMOUNT as MAX NARROW, before it sets the law.

## 3. Bass Mono

- 12 and 24 dB/oct turn the side over at the dial: a hard-left 90 Hz tone
  comes out 9.5 dB louder on the right. Clean on the dial (pole at 3.7698 x
  the dial, from 3x^4 + 14x^2 - 1 = 0) leads by 68 degrees there and leaves it
  2.7 dB louder on the left. The price is a 6 dB/oct fold (-15 dB at a third of
  the dial, where 24 dB/oct is at -38) and up to 1.25 dB more side above it.
- The plan's default was 24 dB/oct. The task asked for new sessions without
  the inversion, and 24 dB/oct has it, so the default for a new insert is Clean.
- `ui/qt` may not depend on `common/dsp` (`tools/module-deps.allow`), so the
  curve window keeps its own formulas; both sides are tested against one table.

## Consequences

- Double-click on FOLD SLOPE returns the port default, 12 dB/oct.
- `state_version` is 2 for both. Version 1 states load; nothing is migrated.
- A transient hold for panned hits stays open.
