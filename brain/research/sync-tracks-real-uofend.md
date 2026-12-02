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

## Revision 2 measurements (2026-12-01)

Tool: `test_analyze_synctracks_gtrsel` with `SONORA_GTR_REAL` naming a
scratch directory of tracks rendered from the manifest (whole timeline,
213 s; nothing in the tree). Figures in ADR-0353 A5.

- `s_u` separates the session as 0.3 expects: distorted guitars -1.7 to
  -2.6 dB (all `compressed_u`), clean guitar -9.4, solo -13.1 to -13.9,
  kit -10.2 to -26.2, bass -7.4 with `low_u` 0.92 (kept out).
- The existing detector on `Guit L` / `Guit L 2` (30-90 s): 55 and 59
  strong onsets, 42 within 1 ms of the pair's median: consistency 0.71,
  `tight` 0.76 (the guitar path of the first look: 0.51).
- `Guit L` / `Guit R 2`: `tight` 0.04, median +10 ms: not the same source.
- Not done (unverified): the full `sonora-analyze sync-tracks` run on a
  session assembled from the manifest, idempotence, join figures on real
  audio and its analysis time.

## Revision 3 (2026-12-01): to be measured

Written on branch `sync-guitar` (research note section 00); nothing below
has been run yet: the owner holds builds until one build of everything.

To fill in, from a full `sonora-analyze sync-tracks` run on a session
assembled from the manifest in a scratch directory outside the repository
(kit as the reference group; no audio in the tree):

| Unit | Compressed | Beating zones / ignored | Phrases: c (ms), known | Result | Cuts | Same source |
|---|---|---|---|---|---|---|
| (per guitar track) | | | | moves / offset only / left alone: reason | | link, tight, lag |

Also to record: idempotence (the run on the output moves nothing), join
figures on the real audio (level, step, kink), analysis time, M-G17 (zones
on all twelve guitar tracks, three checked by ear) and M-G20 (distribution
of the unconfirmed pairs' differences on both real pairs).

Not yet written: the manifest-to-session converter for the scratch run
(the manifest lists tracks, groups and regions; the session is a
`model::Snapshot`).
