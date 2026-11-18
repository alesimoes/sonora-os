# ADR-0288: Consolidate on several tracks as one engine job and one undo step

Status: accepted. Date: 2026-11-17. Amends ADR-0031 section 6.
Plan: `planning/plans/ui.editing.consolidate-multitrack.md`.

## Summary

`session.consolidate` takes several tracks over one range through a new key,
`tracks=<id>[:<playlist>],...` (protocol 100, capability
`session.consolidate_batch`). One engine job renders the tracks one after
another on its worker and, at the end, commits one flat `model::Compound`
labelled "Consolidate": one revision, one undo step. Anything that cannot be
done refuses or abandons the whole, names the track, and leaves no region,
pool entry or file behind. An engine without the capability refuses
`tracks=` whole with `kConsolidateOneTrackRefusal`; it never consolidates
only the first track.

## Context

Consolidate is one engine job at a time, and `follow_consolidate()` commits
each result as its own Compound, so the interface refuses a range over
several tracks ("Consolidate renders one track at a time"). Fades and Trim
already act on such a range (PR #957).

## Decision

1. Wire (`contracts/api/include/sonora/api/consolidate_argument.h`):
   `tracks=` is an alternative to `track=`/`playlist=` (both given is
   refused); 2 to `kConsolidateMaxTracks` (256, the model's
   `kMaxCompoundMembers`) ids, none twice, each with an optional
   `:<playlist>`. `start`, `end` and `name` are shared. The first track is
   parsed into `track`/`playlist` and the rest into
   `ConsolidateArgument::extra`, so every one-track caller is unchanged and
   `format_consolidate_argument` writes `track=` while `extra` is empty.
   An empty name gives each track "<track> Consolidated"; a given name is a
   prefix, "<name> <track>".
2. Events: no new kind or layout. For a batch, `EventKind::Consolidate`'s
   `frame` is the overall fraction in thousandths, `insert` the track being
   rendered (the first for Done), and Failed/Cancelled text names the track.
3. Engine (slice 2 of the plan): sequential render on the one worker; up
   front `consolidate_check_batch()` (every track, member count, disk
   space); cancel or a mid-render failure removes every file of the batch and
   commits nothing; the commit re-checks every track against the current
   document and is all-or-nothing in one `document.apply`. Starting a
   recording is refused while any consolidate job is active, so a long render
   never competes with a take's disk writes.
4. Until slice 2 lands, the engine parses `tracks=` (the header is shared)
   and refuses it with `kConsolidateOneTrackRefusal`, and does not announce
   the capability. The fake engine accepts it only when its config lists the
   capability, logs it as one request and answers Running then Done.
5. Protocol 100: a peer of 99 or lower is refused at Hello. No codec, window
   or session format change.

## Rationale

Landing everything at the end, inside the engine, is the only way N renders
are one undo step without the interface building a Compound over files and
pool entries the engine already placed. Sequential renders keep disk use
predictable beside a take.

## Consequences

- The interface sends `tracks=` only to an engine announcing
  `session.consolidate_batch` and keeps its one-track refusal text otherwise.
- `kConsolidateMaxTracks` bounds the argument; the engine still refuses a
  batch whose summed Compound members pass the model limit, naming the count.

## Alternatives rejected

- One `session.consolidate` per track queued by the interface: N undo steps,
  or a hand-built Compound over engine-side effects that a cancel or a later
  failure would leave half applied; also the one-job guard refuses the second.
- Parallel renders: disk throughput is shared with recording and unmeasured.
