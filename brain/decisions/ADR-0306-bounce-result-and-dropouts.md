# ADR-0306: A bounce result you can open, and real-time dropouts reported

- Status: Accepted (contract). The engine slice (dropout record, collector,
  policy) and the interface slice (result panel, Open folder) amend the
  Status when they land.
- Date: 2026-11-21
- Plan: `planning/plans/ui.bounce_result.md`
- Composes with: ADR-0012 (plug-in hosting: "any miss fails a bounce"),
  ADR-0263 (bounce words), ADR-0302 (bounce range), ADR-0305 (offline inserts)

## Summary

A finished bounce tells the interface the file's absolute path and every
dropout a real-time bounce met (disk miss, backend xrun, late or refused
plug-in block, tap overrun, late callback where the backend reports one),
with the exact count and the first 256 positions as frames in the file.
A file with dropouts is kept and is never Done: `BounceState::FinishedWithDropouts`
(4). `stop_on_dropout=1` abandons it at the first dropout instead (Failed).
Protocol 108 -> 109, because a 108 decoder refuses state 4 by range.
Capability `mix.bounce.dropouts`. Contract: `contracts/api/include/sonora/api/bounce_report.h`.

## Decision

1. **Where the report travels.** The Bounce event keeps its fields; its
   `text` keeps the first line (relative path, or the reason) and may add a
   second line of words `dropouts=<n> [dropout_at=<f,...> dropout_kind=<k,...>]
   [path=<absolute>]`, path last (it may hold spaces). A one-line text reads
   as no dropouts and no path. Rejected: new EngineEvent fields (a message
   layout change for one event); a new event kind (two events for one end).
2. **Policy.** Default keeps the file and flags it; never shown as OK. The
   option `stop_on_dropout` (default off, real time only; refused offline)
   discards at the first dropout. Today's discard on a disk miss or tap loss
   joins this policy: with the option off the file is kept and flagged. A
   flagged file the owner can judge beats a silent loss of a long render.
3. **Position model** (engine slice). The audio thread pushes (roll frame of
   the block start, kind) into a preallocated SPSC ring of 256 entries when a
   counter moved; no clock, lock, log or allocation in `process()`. A full
   ring drops the entry; the total is exact. The worker drains it and writes
   one log line per bounce end (count, positions, kinds, memlock, RT
   scheduling, load average).
4. **Kinds** are append-only: 0 disk, 1 audio device, 2 plug-in, 3 tap,
   4 late callback. A decoder refuses one past `kLastBounceDropoutKind`.
5. **Version.** BounceState is append-only; `kLastBounceState` bounds the
   decoder. 109: a peer of another version is refused at Hello, so no client
   meets state 4 unprepared. No message layout, state layout, session or
   window format change.
6. **Fake.** `FakeEngine::set_bounce_dropouts()` with the capability makes
   the fake's next mix.bounce end as `bounce_finish()` says;
   `FakeDeviceSet::inject_xrun()` (contracts/backend) already injects a
   backend xrun for the engine tests.

7. **Measure** (2026-12-27, protocol 132, unreleased). The second line may add
   `lufs= true_peak= gain= [short_by=]` before `path=`, whole hundredths of a
   dB: integrated loudness, true peak, the Normalise gain, and how far under
   its target the peak ceiling left the file. The ceiling, -1, is now of the
   true peak, not the sample peak. Measured on the mix before any rate change
   or encoder. Absent for stems and for a mix that cannot be measured.

## Unverified

- Whether the owner's stall was a backend xrun or a late plug-in block
  (inference only; plan section 12).
- Whether the PipeWire/ALSA backends report a late callback apart from an
  xrun; kind 4 is used only where they do.
