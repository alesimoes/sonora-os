# ADR-0419: AS Loudness reference curves and per-source spectrum shares

Status: Accepted (contract), 2026-12-31. Number and protocol 135 to be
confirmed by the coordinator. Amends ADR-0354. Plan:
`planning/plans/loudness-reference-curve.md` (definitions of the curves,
regions and sources are in its section 1).

## Summary

AS Loudness gains a Reference view: the average spectrum of up to 8 reference
files against the live mix, their level-matched difference, and which bus
occupies each excess or deficit. A second engine tap copies the Master and up
to 31 direct Master feeders into one aligned ring; a normal-priority control
thread turns it into cumulative stereo power on a 109-point grid, sent as
`BalanceSpectra` (protocol 135). References are analysed in the UI and stored
as curves in a session-folder sidecar. State layout and session format do not
change.

## Context

Owner, 2026-12-31: load reference music next to the loudness meter and see,
updating while playing, what is in excess or missing and which bus does it.
Today only the Master Assistant takes one reference, offline, with no buses.
ADR-0354's tap watches one strip and its ring is unfiltered decimation, so it
cannot carry spectra.

## Decision

1. **Tap.** `BalanceTap`, preallocated, 32 slots. The audio thread copies
   post-fader stereo into staging and pushes one all-or-nothing chunk per
   callback into a single ring. No FFT, lock or allocation. Off unless the
   view is visible; off while a take is open.
2. **Analysis** on its own engine control-side thread; cumulative mean power
   `|L|^2 + |R|^2` per source and for the Master. Frames are gated on the
   pre-master sum, the same frames for all.
3. **Taps.** The mix curve is after the Master chain; shares are the direct
   feeders of the Master sum, before it.
4. **Maths** (grid, level match, difference, regions, naming) is one neutral
   module in `common/spectral_match`, used by engine, UI and tests.
5. **References** are decoded and measured off the interface thread; the
   session folder keeps `reference_curves.json` (curves and paths, no audio),
   written by the UI.

## Rationale

- Copying samples is the only work the audio thread can afford to own; the
  spectrum can be late or dropped without touching sound or takes.
- One chunk for all slots keeps sources aligned and the ring single-producer
  with parallel graph workers.
- A sidecar avoids a session format bump for data that is view state and can
  be rebuilt from the files.

## Consequences

- A second tap to keep in step with strip removal and routing changes.
- Up to 6 MB (48 kHz) of ring and staging per session, allocated always.
- Shares ignore phase interaction between sources and Master processing; they
  say who occupies a band, not who caused the difference.
- The Master Assistant's 27-band reference maths stays separate, so the two
  can report slightly different figures for the same file.

## Alternatives rejected

- **Offline bounce of each bus** (as computed by hand): no live update, one
  render per source, and it reuses nothing while playing.
- **ADR-0354's "one switchable tap", cycled over buses**: sources would be
  measured on different passages, so shares would be meaningless.
- **Audio rings in the state block, FFT in the UI**: several MB of shared
  memory and a layout bump; a busy UI would lose sources unevenly.
- **Curves in the session model**: format bump and undo ops for view data.
- **Mono sum per source**: cheaper, and gave a wrong answer on hard-panned
  guitars.

## Unverified

- Analyser cost (about 750 FFTs of 16384 points per second at 32 slots) is
  assumed affordable. Researcher: CPU at 2/8/32 slots, 48 and 96 kHz, and
  xruns with the view open at 64 frames.
- Save As and unused-media cleanup are assumed not to lose the sidecar.
