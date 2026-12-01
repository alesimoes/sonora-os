# Sync Tracks on real stems: session "uofend" (first look)

2026-12-01. Owner-authorised read-only copy of a real session (12 guitar
tracks, kit, bass), kept outside the repository; no audio here. Window
analysed: timeline 30 to 90 s (30 bars at 120 bpm), each track rendered
from the manifest's regions (position, source offset, gain, mute), 48 kHz.
Tool: a scratch program linking `sonora_analyze` (branch `sync-guitar`),
printing `kappa` and `rho` (ADR-0353 A3), the guitar detector's heads
(`guitar_heads`, conf >= 0.3) and the clean detector's onsets.

| track | kappa | rho | guitar heads (per bar) | clean onsets (per bar) |
|---|---|---|---|---|
| Guit L | 6.72 | 0.18 | 102 (3.4) | 55 (1.8) |
| Guit L 2 | 6.72 | 0.18 | 131 (4.4) | 59 (2.0) |
| Guit R | 7.15 | 0.19 | 112 (3.7) | 85 (2.8) |
| Guit R 2 | 7.16 | 0.18 | 107 (3.6) | 83 (2.8) |
| BMB (kick) | 29.3 | 0.28 | 177 | 180 (6.0) |
| CX (snare) | 23.0 | 0.48 | 122 | 104 (3.5) |

Head pairing (nearest head within 30 ms, |difference|):

- Guit L vs Guit L 2: 67 of 102 paired, median 0.16 ms, p90 4.4 ms: the
  two tracks share their source (same performance, likely a re-amp or a
  copy), the `same_source` case of the addendum 6.2.
- Guit L vs Guit R 2 and Guit L 2 vs Guit R: only a quarter to a third
  paired, median 12 to 17 ms, p90 about 28 ms (uniform within the window):
  no evidence they are doubles of the same part in this window.
- Guit L heads against the kick: a quarter paired, median 16 ms: the
  guitar does not follow the kick in this passage (or plays across it).

Findings:

1. Real distorted guitars read kappa 6.7 to 7.2: on the clean side of the
   addendum's 4, like every synthetic guitar. The switch as specified
   selects no real guitar either. A selector is a designer decision.
2. The guitar detector finds about twice the clean detector's heads on
   these tracks; without truth it is unknown which are right. Listening
   to a few bars against the head list is the next check (M-G list).
3. Not done (unverified): the full `sonora-analyze sync-tracks` run on a
   fixture built from the manifest, idempotence, rendered join figures,
   and the analysis time on the real stems.
