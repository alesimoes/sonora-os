# ADR-0390: AS De-esser compares the esses with the voice; AS Tube EQ is two racks in one

Status: Proposed, 2026-12-27 (Accepted when its PR merges). Travels with the code.
Plan: `planning/plans/native-dynamics-tube-eq-review.md`.

## Summary
The de-esser's fixed threshold worked at one track level only, and its narrow bell left most of an
"s" in. It gains a relative detector, a shelf cut, "listen removed" and a sibilance meter. The tube
EQ gains the mid rack its class is always used with, and its frequency selectors work while audio
runs. Ids, URIs and existing parameters are unchanged, and an old session sounds as it did.

## Decisions
- **Defaults stay the old sound.** A session stores only moved values, and a missing one opens at
  the port default (as in ADR-0356). So `detect` = absolute, `shape` = bell and the mid gains = 0
  are the defaults, and a new insert gets the better values written into it by the UI
  (`ui/qt/src/insert_start_values.*`): relative and shelf, and 60 Hz for the EQ's low selector.
  Inserts made by presets, the planner or the agent keep the port defaults.
- **`shape` is a parameter of its own**, not a third choice of `mode` as the plan had it: a VST3
  value is normalised, so a third choice would turn a saved `wide` into the new one.
- **Relative detection:** the mean square over 2 ms of a Butterworth high-pass at 0.8 x FREQUENCY,
  against the whole signal's over the same window. Nothing is read under -70 dBFS. `sensitivity` is
  the trigger, -30 to 0 dB, default -12 (the plan had -10).
- **Shelf:** matched high shelf at 0.8 x FREQUENCY, Q 0.9. No band split, so no latency.
- **`listen_removed`** plays input minus output; `listen` wins when both are on.
- **Meters:** gain reduction shows the channel cut most (it showed the left); `sibilance`, slot 3,
  is the detector's level over the trigger.
- **Mid rack:** three matched bells after the program section and before the iron: low peak 200 Hz
  to 1 kHz (Q 1), dip 200 Hz to 7 kHz (Q 0.8), high peak 1.5 to 5 kHz (Q 1), 0 to 10 dB each, and
  `mid_in`. A section at 0 dB is not run.
- **Selectors** no longer wait for a rebuild of the chain; the frequency glides over 20 ms on a log
  scale. `iron` still waits, as its core is built in `prepare`.
- **Panels:** the de-esser shows what is used and leaves width, ratio, knee, attack and link to the
  list beside it. The EQ is one sheet with the two units.

## Consequences
- State version 2 for both. A version 1 state loads as absolute, bell and a flat mid rack.
- Not built and not run when written: every bar in the two `quality.json` files, the CPU figures
  and the panels are unverified. The design figures come from a Python prototype of the same
  equations: a synthetic voice at -6 and -42 dBFS is cut alike (5.8 dB on the esses, 0.01 dB on the
  vowels); the mid bells are within 0.2 dB of their prototypes; a selector switched at once leaves
  -44 dBFS of residue over 5 kHz, and under -100 with the glide.
- No golden file for the new settings yet; the existing ones must pass unchanged.
- Unverified by ear.

## Alternatives rejected
- New defaults with an absent value for old states: covers the plug-in's own state, not a session,
  which has no key for a value nobody moved.
- A Linkwitz-Riley split: 3 to 5 samples of latency and an all-pass at rest.
- The mid rack as a second plug-in: the two are used together, and the owner asked for one unit.
