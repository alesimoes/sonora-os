# ADR-0359: Track and bus capacity grows at run time

Status: Accepted for step S0 (2026-12-08; owner decision 2026-12-07, plan
`planning/plans/unlimited-tracks.md`). Steps A-D are decided in the plan and
land with their own PRs, each amending this ADR.

## Summary
Owner, 2026-12-07: there must be no track limit. ADR-0271 sized the engine
for a capacity fixed for its life (`--max-tracks`, default 128, at most
1024). The end state is a capacity that grows in chunks on the control
thread while the engine runs, bounded only by memory, with a refusal that
names the memory it would need. This ADR records the first step, S0, which
changes no real-time code: a larger default, a higher ceiling, and the
document check following the engine's capacity instead of a constant of
its own. It supersedes ADR-0271 only in its numbers; ADR-0271's
capacity-not-inputs rule stays.

## Context: what one engine track costs
Read from the code (main, 2026-12-08), 48 kHz, mono capture, the engine's
defaults. `ProcessSetup` calls `mlockall(MCL_CURRENT | MCL_FUTURE)`, so every
pre-sized byte below is resident and locked, used or not.

| Per engine track | Where | 48 kHz | 96 kHz |
|---|---|---|---|
| Playback chunk pool: 3 windows x (12+1) chunks x 16 k frames x 4 B | `reader_pool_chunks()`, `ReaderConfig` | 2.44 MiB | 4.69 MiB |
| Capture ring: 4 s rounded up to a power of two (262,144 floats) | `Track`, `RingBuffer` | 1.00 MiB | 2.00 MiB |
| Track meter with loudness on: two 10,001-bin histograms of u64 + double | `LoudnessMeter::Hist`, `cfg.track_loudness = true` | 0.31 MiB | 0.31 MiB |
| Mix scratch: 3 graph nodes x 2 ch x 1024 frames x 4 B | `scratch_` | 24 KiB | 24 KiB |
| State block `TrackState` (3 peak rings of 64 x u64, 10 inserts, meter) | `state_block.h` | ~2 KiB | ~2 KiB |
| Total | | ~3.8 MiB | ~7.0 MiB |

ADR-0271 §5 gave 3.2 MiB: it counted the ring at 750 KiB, before the
power-of-two rounding, and left out the meter. Fixed costs that do not grow
with tracks (the 128 delay lines, 16.8 MiB) are not counted.

So 128 tracks lock about 0.48 GiB, 256 about 0.95 GiB, 512 about 1.9 GiB
(3.6 GiB at 96 kHz). CPU: an idle engine track costs the callback its
scalar per-track loops and the graph walk (ADR-0271 §3; not measured past
128), and the state publisher reads every capacity track's meter each tick.
The state block is shared memory sized by capacity (~1 MiB at 512), not a
socket frame, so the wire does not grow.

## Decision (S0)
1. **Default `--max-tracks` 256, not 512.** The plan asked for 512 with 256
   as the fallback if the memory figure said so. It does: 512 would lock
   ~1.9 GiB of a 4 GB live machine before the UI, plug-ins or any audio.
   256 locks ~0.95 GiB and doubles what a session can hold without a
   restart; growth (steps A-D) removes the need to pre-size at all.
2. **Ceiling 4096.** Not a product limit: a guard against a typo that would
   pre-size gigabytes (4096 tracks lock ~15 GiB at 48 kHz). The refusal and
   `--help` name the per-track RAM cost.
3. **The document check follows the engine's capacity.** The Mix
   Assistant's feature extraction refused past its own `kMaxTracks = 1024`.
   It now refuses a document with more tracks than the engine's capacity
   (`Session::tracks().size()`, MIDI tracks included: each sits on the
   engine track at its position), naming the capacity and `--max-tracks`.
   The 1024-track and 256-bus figures stay only as guards on the wire to
   the assistant (`feature_bundle_json.h`, owned by the assistant module).

## Consequences
- Every engine start locks about twice the memory it did (0.95 GiB against
  0.48 GiB at 48 kHz). A 4 GB machine keeps ~3 GB for the rest.
- A session past 256 tracks still needs a restart with a larger
  `--max-tracks` until run-time growth lands.

## Verification
- `engine/control/tests/test_feature_extract.cpp`
  (`more_tracks_than_the_engine_refused_naming_it`): a session of n tracks
  is described at capacity n and refused at n-1, the error naming the
  capacity and `--max-tracks`.
- Unverified until CI: nothing was built or run locally for this step (the
  owner was using the machine).
