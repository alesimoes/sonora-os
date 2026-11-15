# ADR-0244 - Insert chains on aux returns and the Master, and aux meters in the state block

- Status: Accepted
- Date: 2026-11-15
- Item: `ui.mixer.io` (the open parts "Aux and Master inserts" and "Aux and
  Master meters in the state block", ADR-0024 section 5)
- Versions: protocol **74** (reserved by the coordinator; 70 to 73 belong to
  other open work), state layout **10** (9 is #822's touch counts), session format **27**, window
  format **22**
- Amends: ADR-0012 section 2 ("one chain per track"), ADR-0024 section 5
  (two of its later slices), ADR-0007 section 4.1 (the state block's layout)
- Relates to: ADR-0022 (aux buses), ADR-0027 section 9 (the Master's lanes),
  ADR-0058 (side-chain keys), ADR-0148 section 2 (silent edges), ADR-0063
  (graph levels)

## Summary

An aux bus's return and the Master each carry an insert chain of
`kInsertSlots` (A to J) stereo inserts, between their sum and their fader,
as Pro Tools' aux input and master fader do. The document holds them
(`Bus::inserts`, `EditState::master_inserts`), the operations that edit a
track's inserts edit them (the Master named `kMasterOutput`, as
`EditAutomation` names it), the engine plays them through the same plug-in
host and PDC, and the state block shows each return's post-fader meter, its
insert slots and its chain latency, and the Master's slots.

## Context

ADR-0024 left two slices of `ui.mixer.io` open: `PluginHosting` resolved
chains by `TrackEdit`, so a strip that is not a track could not host one;
and the state block had no per-bus fields, so an aux strip had no meter.
The Mix window drew aux strips with empty slots and a dead meter.

## Decision

### 1. The document

- `Bus::inserts` and `EditState::master_inserts`: sorted by slot, slots
  unique, stereo; structure, so undoable, as a track's (owner decision O1's
  default, ADR-0012). Their values are `MixState::inserts`, as every
  insert's, kept for undo and pruned with the history.
- `AddInsert::track`, `MoveInsert::to_track` name a strip: a track's id, an
  aux bus's id, or `kMasterOutput` (0) for the Master. Every other insert
  operation names the insert alone and works on any strip.
- Refused, each with its reason: a keyed insert on a bus or the Master (only
  a track's chain hears a key; a key on a bus's own chain could close a
  loop the key edges do not see), a move off a track of an insert with
  plugin lanes (a bus or Master chain plays no plugin lane yet), a mono
  insert onto a stereo strip.
- Session format 27: an aux bus and `monitor_bus` carry `inserts` only when
  they hold one; a version 26 file opens with none and one holding them is
  refused. The plugin-state and plugin-file reference scans walk these
  lists too, so Save As copies their states. Window format 22: the window's
  aux bus carries `inserts`, its edit state `master_inserts`.
- `model/insert_strips.h` finds an insert on any strip and gives the engine
  a bus's or the Master's chain as a `TrackEdit` (stereo, its inserts, no
  playlist), so the host and the planner take the chain they already take.
  The engine names the Master's chain `kMasterChain` (the largest id), since
  its maps keep 0 for "none".

### 2. The plan

- An aux bus with an active insert is `AuxSum -> InsertChain -> AuxFader`;
  its sends leave from the chain, post-insert and pre-fader, as a track's
  do. The Master with an active insert is `BusSum -> InsertChain ->
  HardwareOut`. `MixLayout` carries a `ChainBinding` per engine bus and one
  for the Master; `mix_graph_size()` counts one node and one edge more per
  chain.
- `PlanNode::strip` says whose chain an `InsertChain` is: a track's
  (`node.track` a plan track), a bus's (`node.track` an engine bus) or the
  Master's. Every audio-thread path that read `plan.tracks[node.track]` for
  an `InsertChain` (the track tap, solo propagation, the plugin-lane
  gather, the plan check) reads it for a track's chain only, and the plan
  check refuses a bus chain whose bus is out of range or a non-track chain
  with plugin lanes.
- Stable ids: `kAuxChainIdTag | bus key` and `kMasterChainStableId`.
- PDC: an `InsertChain` never carries silence forward (ADR-0148 section 2),
  so a return whose last send went keeps its delay line while its insert's
  tail plays; this closes ADR-0024 section 5's note on `compensate()`.
- The session sizes for the largest graph at construction: one chain node
  per bus and one for the Master beside one per track (`scratch_buffers_`,
  the store-to-node order tables). Nothing is sized on the audio thread.

### 3. The state block, layout 10

- After the tracks, `capacity_buses` `BusState` entries, one cache line
  aligned each: the return's post-fader peak rings (left, right), its chain
  latency, and `kInsertSlots` `InsertState` slots, with the same seqlock
  rules as a track's (flags and latency under it, counters not).
- The header gains `capacity_buses` (written once), `bus_count` and the
  Master's chain latency (under the seqlock) and the Master's insert slots.
- `StateWriter::publish()` takes an optional `MixBusFields`; `StateView`
  reads `bus()`, `master()`, `take_aux_peak()`, and `frame()` fills
  `buses` and `master` from the same section as the tracks.
- The aux meters are `dsp::TrackMeter`s, peak only, one per engine bus,
  prepared at session construction and run on the `AuxFader`'s output; the
  publisher is their one taker, as for the track meters.

## Consequences

- The Mix window's aux strips meter and host plug-ins; the Master strip
  hosts plug-ins. A version 73 peer, a layout 9 reader or a version 26
  reader refuses the new data rather than misread it.
- Plugin lanes on a bus or Master insert, a keyed bus insert, and render in
  place of a bus are refused for now: each is a BACKLOG line.

## Alternatives rejected

- **A second chain resolver for buses.** The host's chain is a list of
  inserts at a channel count; a synthetic `TrackEdit` gives it exactly that
  without a second code path through `PluginHosting`.
- **Aux meters through a new ring.** The state block already carries every
  meter the interface draws, with per-reader cursors; a ring would need a
  second reader protocol.
- **The Master's chain on `MonitorBus` (mix state).** Insert structure is
  undoable (O1); the Master's lanes already live in `EditState`.

## Open questions

None; defaults taken by the coordinator (owner delegated, 2026-11-14).
