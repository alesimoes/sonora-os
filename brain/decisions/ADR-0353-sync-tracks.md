# ADR-0353: Sync Tracks, offline multitrack time alignment

- Status: Accepted
- Date: 2026-12-01
- Protocol: 118 (117 is ADR-0352's): the new operation `SetPlaylistRegions`.
  No message layout, state layout, session or window format change.
- Plan: `planning/plans/session-sync-tracks.md`

## Summary

"Sync Tracks" analyses every audio track of a session offline, finds where
each track's notes drift from a reference (the tightest rhythmic track, or the
beat grid), and proposes cuts, moves and crossfades that put every note head
back on the reference. The operator sees a preview (measured song tempo and
key, and for each track its confidence, its number of cuts and each piece's
offset in ms) and accepts or cancels. Accepting is one undo step, one redo.

Cuts are many when a take wanders (hundreds per track are fine; precision
beats a low cut count), so the edit cannot be a Compound of Split, Move,
Trim and SetCrossfade members: `kMaxCompoundMembers` is 256. One new
operation, `SetPlaylistRegions`, replaces an audio playlist's regions and
crossfades as a whole, checked as strictly as every other edit. The edit is
one Compound of one member per track. That holds up to 256 tracks with any
number of cuts, as long as each playlist stays under the region cap in
Decision 2.

## Decision

1. **Analysis** is `sonora-analyze sync-tracks --session S [--reference
   auto|grid|TRACK] [--tracks ID,...] [--out report.json]`. It reads the
   session (it never writes it) and renders each *unit* in mono at the
   session rate, through the Vocal Glue bed renderer. A unit is one track, or
   the members of an active group with the Edit attribute, or the two sides of
   a stereo pair (`stereo_names_pair`). Each unit gets:
   - onsets from a full-rate spectral flux (hop 64 frames, about 1.3 ms at
     48 kHz) with an adaptive threshold. Spectral, not energy, so a chord
     change on a sustained guitar is an onset too.
   - the song tempo and beats from the existing beat pass (ADR-0114,
     `ClassicalBeatDetector`), and the key from the existing key pass, run on
     the reference unit. The tempo is reported next to the session's. Setting
     it is the existing beat-to-tempo path (`tempo_from_beats`). That path is
     not part of the sync's undo step, because `SetSettings` is not undoable.
   - a per-onset delta against the reference's onsets: the nearest one within
     the search span (default 60 ms). Only deltas whose two onsets are both
     strong count. The deltas are cut into the fewest constant-offset
     segments: a new segment starts only when the offset really changes (two
     consecutive deltas more than 1.5 ms and 3 x MAD from the running
     median), and every segment is at least one beat long. Each segment's
     offset is the median of its deltas.
   - a confidence for each segment and for the unit, from the matched share
     of onsets and their spread. A unit under 0.5 is listed and left alone,
     never guessed. A segment with too few matches takes its neighbour's
     offset and adds no cut.
   The matched share is counted against the sparser of the unit and the
   reference, so a busy part over a sparse reference is not doubted.
   Auto chooses as reference the unit with the best beat-pass confidence,
   weighted by its number of strong onsets and by how many of them rise
   from near quiet (percussive). That is the drums when there are drums. It is not moved
   unless `--reference grid` is given; then the reference too is moved to
   the detected beats, subdivided to sixteenths.

2. **Cut points come from the music, not from silence** (owner,
   2026-12-01): guitars and bass have no quiet frames.
   - A join between segments A (offset dA) and B (offset dB) sits just
     before an onset, 2 to 30 ms ahead of it, so the incoming attack masks
     the join. The onset is the strongest one between the last onset of A
     and the first of B whose delta agrees with dB. An onset on a beat
     scores higher, and one on a downbeat higher still.
   - The exact join frame J (final timeline) maximises the normalised
     cross-correlation of the outgoing audio x(t - dA) and the incoming
     audio x(t - dB) over a 10 ms window centred on J. A matching
     zero-crossing direction earns a small bonus. Low bass cycles then meet
     in phase and neither cancel nor click.
   - The crossfade is centred on J. It is 3 to 10 ms (equal power) when a
     strong transient follows. On sustained material whose two sides are in
     phase over 10 ms (NCC >= 0.7) it is 20 to 80 ms and linear, because
     equal power would add 3 dB to in-phase signals. It never runs past the
     next attack and is never longer than the handles allow. On sustained
     material whose sides are out of phase (a steady bass note shifted
     against itself, which no choice of J can fix), the join is a 4 ms
     splice. Its J is the frame where the two waveforms agree best over
     1.5 ms in value and slope, the classic zero-crossing splice. A long
     crossfade there would dip as the copies cancel.
   - The analyser renders every join as it will play and measures it: the
     level change across the join (RMS of 20 ms windows; shorter ones read
     a bass cycle's phase as level) and the largest sample step relative
     to the material's own steps. The worst figures are in the report and
     the preview. Tests hold them under 1.5 dB and 2x on sustained signals
     that have no silence at all.
   - A region whose neighbouring segments agree within 1.5 ms is not cut,
     only shifted. A piece shorter than one beat at a region's edge is not
     cut off: it keeps its neighbour's offset.

3. **The report** (`pass: "sync-tracks"`, schema 1, strict reader in
   `sonora/analyze/sync_tracks_report.h`) carries the tempo, the key, the
   reference, and for each unit: its track ids, its confidence, whether it
   is applied, its segments (start frame, offset, confidence) and its joins
   (J, dA, dB, crossfade length, measured dip). Positions are session
   frames, written as integers.

4. **The planner** (`ui/sync_tracks`, pure, no Qt) turns a report and the
   *current* snapshot into one Compound labelled "Sync Tracks": one
   `SetPlaylistRegions` per member track of each applied unit. Every member
   of a unit gets the same joins and the same offsets, so drum mics, stereo
   pairs and edit-group members keep their phase. A region R gives, for
   each segment k, the part of R shifted by d_k and clipped to
   [J_(k-1), J_k). The first piece keeps R's id, name, fade in and clip
   group. Later pieces get fresh ids and the names "R.2", "R.3", and so on.
   Butting pieces get the crossfade from the report. Crossfades that already
   join two regions are kept while those regions still butt. A track over
   the region cap, a missing track, or a playlist that changed since the
   analysis (another region count or other positions) is refused by name,
   and nothing is applied.

5. **`SetPlaylistRegions { playlist, regions, crossfades }`** joins the
   PlaylistOp family (`sonora/model/playlist_regions.h`, so operations.h
   only gains an include and one variant entry). It is undoable: History
   restores the state itself (ADR-0009). Audio playlists only. It is checked
   as a new region and a new crossfade are checked. Regions are sorted,
   positive in length, never overlapping, within their sources, and carry
   the track's channel count. An id is either one the playlist already has
   or a fresh one at or above `next_id`; `next_id` moves past the largest.
   Crossfades join butting regions that have the handles for them. At most
   `kMaxPlaylistRegions` (65,536) regions per operation. The decoder refuses
   more, and so does apply(). The encoded Compound is bounded by the wire's
   `kMaxMessageBytes`, and the planner refuses an edit that would not fit.

6. **Interface.** The command is "Sync Tracks..." in the Edit menu's AI
   group and in the keymaps (`edit.sync_tracks`). It opens a window
   modelled on Mix Assistant: Analyse (progress from the analyser's stderr),
   the preview table, the measured tempo with "Set session tempo", then
   Apply or Cancel. The analysis runs in the `sonora-analyze` child process.
   The plan is built off the UI thread and submitted once.

## Budget (owner, 2026-12-01)

The analysis of 40 tracks of 5 minutes at 48 kHz takes at most 3 minutes on
4 cores, with under 1 GB of memory. Within that, precision comes first:
fine flux, per-band onsets, full correlation windows. A performance test
asserts it on synthetic material (labels slow and timing). The window shows
the scan's progress, with a Cancel that stops it cleanly and changes nothing.

## Consequences

- One operation per track keeps the undo step whole at any cut count, and
  the history charges only the playlists it copied.
- Out of scope: time-stretching inside a note (Elastic Audio does that),
  tempo maps that change within the song (only the global tempo is
  reported), and MIDI tracks (skipped).
- Unverified until a person listens to real multitrack recordings: the
  thresholds above are tuned on synthetic material (clicks, drum-like
  bursts, sustained bass and distorted-guitar-like tones).

## Amendments (2026-12-01)

From `brain/research/sync-tracks-algorithm.md` section 15, adopted with the
v1 analysis. Section numbers refer to that design.

1. Decision 1, segmentation: "the fewest constant-offset segments, a new
   one when two consecutive deltas leave 1.5 ms and 3 x MAD" becomes the
   penalised fit of 6.6 (dynamic programming over the shifts each note
   wants, a price per cut). The 1.5 ms threshold stays as the merge and gate
   tolerance.
2. Decision 1, "every segment is at least one beat" reads "about one beat"
   (`min_piece_beats`, default 0.75): a piece from one played beat head to
   the next is shorter than a beat half the time.
3. Decision 1, "a segment with too few matches takes its neighbour's
   offset": too few is "under a quarter of a typical match's weight", so one
   clear head can move its piece.
4. Decision 1, Auto reference: the score adds tightness and coverage
   (5.4), and the pass stops with "no track is steady enough to follow"
   when the best unit has tightness or coverage under 0.5.
5. Decision 1, grid: the fitted grid, click class only (5.3, 5.4); the key
   from the pitched units (5.5); the tempo fused from the mix and the top
   units (5.2).
6. Decision 2: join bounds from the attack's start and end, not the flux
   peak (7.2); the correlation over the fade span (7.3); every join
   measured and gated, with the new `kink` figure (7.6); a join before a
   transient placed late.
7. Decision 3: report schema 2 (design 11) is v1.1; v1 keeps schema 1, and
   the figures schema 2 adds stay in the analysis for now.
8. New: settings `strength`, `tolerance_ms`, `keep_feel`,
   `min_piece_beats`, on the command line (`--strength`, `--tolerance`,
   `--keep-feel`, `--min-piece-beats`) and in the window.

### Integration deviations (2026-12-01; validated by the designer in 54fa0e7e2)

Measured on the synthetic suites (SONORA_DSP_QUICK=1); none loosens a threshold.

- Onset timing (4.2b): the timing band uses a window a quarter as long,
  refined at a quarter hop. The 5.8 ms S7 bias was not low-bin drag: the
  control table now spreads 0.62 ms click to hat.
- S7/S7b control: the S7 notes' jitter is centred on its own median
  (seed 71 had a +5.8 ms sample median, which looked like detector bias). The
  bias is checked against the matched notes' true deviations, weighted as the
  report weights them (6.3).
- Fit (6.6): a piece holding a match with confidence >= 0.5 stands even
  under 0.25 w_typ. Before this, a clear note with a slow attack took its
  neighbour's opposite shift (S17: +34.6 ms residual). The clean-up refuses a
  merge that would leave a clear note more than the tolerance from the
  merged shift.
- Grid (5.4): click-class targets come from a trimmed least-squares line
  through (sixteenth index, reference onset), not t0 plus a median offset.
- Auto reference (5.4): tightness is measured against tracked beats
  smoothed by a 9-beat local line. Raw tracked beats follow a loose part's
  own onsets.
- I2 (validation 4), as the designer restated it, is now checked: exact
  wherever no fade touches [t - delay, t], and bounded inside a fade.

The designer validated the fit, merge, grid-line and tightness deviations
above (54fa0e7e2): clear match c >= 0.5 stands under 0.25 w_typ; no merge
leaves a clear note beyond the tolerance; grid targets from a trimmed
least-squares line; tightness against a 9-beat local line.

### Rulings implemented (54fa0e7e2) and new deviations (pending the designer)

- S8: strength scales each piece after the fit, d_k = round(strength * D_k);
  u_i has no strength term and every fit and clean-up decision is taken on
  D_k. Measured: same 25 cuts at 0.5 and 1.0, every piece within 0 frames
  of round(D/2).
- S19: the 6.3 rhythm test (R_m against min(0.8, max(0.35, sqrt(10/n))))
  replaces the spread veto. Poisson refused on 20 of 20 seeds; pad R_m 0.17,
  poisson 0.25; S6 R_m 0.79.
- S29: a reference qualifies by spread_ms <= 15 and cover >= 0.5; with
  none, the pass stops and, in the click class, suggests the Grid reference
  (no automatic switch). Loose units refused at 120 and 80 bpm.
- S9 (b): a piece holding a clear note more than the tolerance from its
  shift is split at the candidate inside it that leaves both halves longest
  (both >= L_min). Without it, a clear note with a large sigma (2.4 ms early)
  rode a -5.4 ms piece and ended 7.8 ms off. Measured after: worst 3.11 ms
  (bound 5.25), share 0.91.
- Deviation, matching (6.3): a soft onset under half the strength of the
  onset just before it and within 50 ms of it is that note's decay bump and
  is neither matched nor counted in the share's base. A burst's 0.31 bump
  37 ms after a note 9.1 ms early took its target at +28.4 ms (the S8 4.56 ms
  and the S9 14.54 ms both came from it).
- S21 (4.2b): the fine position is now taken on linear timing-band
  magnitudes, and satellites (linear peak under 0.1 of the largest within
  +-40 ms) are demoted below strong. **Not enough, evidence for the
  designer:** the bleed matched as notes is the kit's off-beat hats (x.25 s),
  230 ms from any bass note, so no louder onset lies within 40 ms of them.
  Five such matches at delta -0.03 ms cut the unit into nine pieces; slack
  on case-S joins (+1.5, +1.67, +6.0 ms) then puts the middle note at
  -18.08 ms (bound -20 +- 1.5). Without the bleed: -19.44 ms (passes).
  A broadband 2 ms RMS rise was tried as the satellite measure and failed
  too (a 41-60 Hz bass ripples 2 ms RMS by more than the hat's rise). Asked:
  a rule for bleed far from the unit's notes.
- S6b and S27: with the generators as written, no note is free (S6b's dense
  part; S27's swung eighths sit 0.31 and 0.19 beat apart, under L_min = 0.75
  beat), so the free-note bounds have nothing to measure. The tests fail on
  "no free note" rather than pass vacuously. Measured otherwise: S6b all
  notes dev 9.06 -> 0.01 ms; S27 grid keeps the swing (off-beat median
  0.620, bound 0.62 +- 0.01). Asked: which notes the bound is meant for.
- S26/S26b (accumulation class test, `human` generator, phase bound) are
  not implemented yet.

### Default feel: Natural (owner, 2026-12-01)

The default correction is **Natural** (tolerance 5 ms, strength 80 %), not
Tight. Presets: Tight 1.5 ms / 100 %, Natural 5 ms / 80 %, Loose 10 ms /
50 %. `SyncSettings` and the CLI default to Natural; the window offers the
three presets next to Follow, with an Advanced fold for the two numbers
(any other pair reads "Custom"), always passes `--tolerance` and
`--strength` explicitly, and keeps the last choice in the app settings
(`syncTracks/toleranceMs`, `syncTracks/strength`). The scenario tests keep
asserting Tight's numbers by asking for it (`tight()` in
`plugins/analyze/tests/sync_harness.h`). A per-track "Keep feel" toggle in
the window is not built yet (the request carries `keep_feel`; the CLI
takes `--keep-feel`).

### Rulings implemented (822db682f) and evidence for the designer

Implemented: design 4.2c (foreign and tail onsets ignored entirely, in
`plugins/analyze/src/synctracks/foreign.cpp`; the +-40 ms satellite rule is
gone; the pass marks again over +-2 bars once the tempo is known; reference
targets skip foreign onsets; `UnitDiagnostics::foreign` counts them, the
schema-2 report field is not added yet); 6.6 split at the clear note's onset
(or the first candidate after it) only when both parts keep `L_min`;
validation section 1 dense scenarios with `human(sd_beat, sd_note)` shared
per beat (S6b, S26, S27), S6c, S21b, S21c. Measured (QUICK=1, this machine,
Tight):

- S26: 90 of 90 positions matched, median |r| 1.27 ms (3), 98 % within
  7.2 ms, dev ratio 0.00 (0.45); passes. S27 track: 58 used, 0 excluded,
  median 0.36 ms (2), 91 % within 4.8 ms, off-beat 0.620; grid: on-beats
  100 % within 4.8 ms, off-beat 0.618; passes. S6b: median 1.03 ms (3), 95 %
  within 7.2 ms, ratio 0.00, share 1.00, cuts 93 % of the stepping beats;
  **fails only on exclusions**: 5 of 85 notes (5.9 %, bound 5 %), 4 of them
  unmatched in the control as well. S6c: applied, dev ratio 0.00 at 0.75
  and 0.25 beat (the dev is the weighted median, design 6.3, which piece
  heads dominate; the ratio does not show the limit the scenario states).
  S9 (b) max 3.11 ms (5.25). S21c: no ghost foreign, 17 of 17 found ghosts
  matched (own 1.00); the detector finds 17 of 31 ghosts (printed).

Deviations taken (each measured) and the open question:

- `A_i` is the amplitude of the onset's power rise, `sqrt(sum_b p_i(b))`,
  not the timing band's flux peak: in a 2.7 ms window a bass fundamental
  sits in the excluded DC bin, so a -25 dB hat read A/A_top 0.50 against
  the bass notes (S21) and neither clause could hold it.
- Clause (2) applies only to a unit of one timbre (median `own` of its
  strong onsets >= 0.5). As written it marked 45 of 90 onsets of a kit
  foreign (its hats: A/A_top 0.34, own 0.18), failing S26 and, through the
  reference's targets, S27.
- The rise is measured over at least 20 ms after the peak. Over `[peak,
  end]` (5 ms for a soft onset) S21 passed (bleed 5 of 5 foreign, one piece,
  recovered -19.58 ms) but 4 of 29 bass notes were foreign and S6 bass lost
  7 of 22 free notes (their rise over the previous note's ringing read as the
  -20 dB pluck: A/A_top 0.30, own 0.27). Over 20 ms S6 bass passes again, but
  the hats' rise is swamped by the bass's own change (own 0.84): **S21 stays
  red** (no off-beat hat foreign, 9 pieces, -18.08 ms, as before). Asked: a
  timbre measure that separates a hat in a bass from a bass note over its
  predecessor's ringing.
- **S21b stays red** for a reason outside 4.2c: with the kit at -12 dB the
  bass notes, 20 ms after each kit hit, are never detected (the 30 ms
  peak-picking window gives the hit the peak), so the unit is matched on the
  bleed at lag 0.

### Rulings implemented (e696d33d3) and evidence for the designer

Implemented: 4.2c's spectral clause (`own_i`) and its median-own guard are
removed (the faint rule stays, `A_i = sqrt(sum_b p_i(b))` over at least
20 ms after the peak); rule 2, the acoustic copy
(`plugins/analyze/src/synctracks/copy_rule.cpp`: one sort of the deltas,
`n(d)` over +-0.5 ms in 0.25 ms steps, quieter / interleaved for a spike
under 80 %, the second pick for one of 80 % or more, no new peak window);
6.3's `dev` as the weighted RMS (`unit_stats` and `dev_after`); S6b's
eligibility (matched in the control, >= 90 % of the notes; excluded <= 5 %
of the eligible); every `dev_after <= x * dev_before` bound in the tests on
the test's own unweighted RMS over eligible, non-excluded notes (S6 all
notes, S6b, S7 about the feel, S26 against the grid); S6c's limit asserted.
The S21 family moved to `test_synctracks_foreign.cpp` (S21, S21a, S21b,
S21c, S21d). The schema-2 `foreign_onsets` field is still not added (it
needs the strict reader and the UI planner changed together).

Measured (QUICK=1, this machine, Tight):

- S21: spike at -0.25 ms, n_c 5 of 29, rate 0.00/ms, quieter; 5 of 5 bleed
  onsets foreign, 0 of 29 bass notes, one piece; recovered -19.58 ms
  (-19.44 without bleed). Histogram: all 5 in one 0.5 ms bin (the bleed is
  timed within +-0.5 ms, as assumed).
- S21b: spike of 54 at -0.25 ms (all one bin); the second pick finds 26
  bass matches at median +19.74 ms, A 1.92 times the spike's; recovered
  -19.83 ms; no segment under 15 ms, no cut at a hit.
- S21d: spike 58 of 58 at +6.75 ms; second pick 0 matches; one piece,
  shift -6.98 ms, nothing foreign.
- S6b: 85 notes, 80 eligible, 0 excluded; truth RMS 13.79 -> 2.89 ms
  (0.21, bound 0.45); report dev 13.68 -> 2.32. S6c: truth ratio 0.84 at
  0.75 beat (asserted >= 0.6), 0.45 at 0.25 beat (printed: a piece may
  hold one note there, `sqrt(1 - 1/k)` is 0 for k = 1, so (a) is asserted
  at the default only); report dev ratio 0.75 and 0.24, applied, I10 holds.
- S26: RMS against the grid 9.22 -> 3.22 ms (0.35, bound 0.45).

Deviations taken (each measured):

- `d_c` is searched over +-12 ms (the acoustic path 4.2c states), not
  +-max_lag: S21's bass, offset +20 ms with no scatter, was the larger spike
  (29 at +19.5 ms), took the second pick, which masked every bass note and
  kept the bleed (29 bass notes foreign).
- The second pick keeps a pick only where the unmasked function has a
  local maximum of its own outside the mask within 3 frames, drops picks
  within 6 + 8 ms (the timing band's reach) of a masked onset, and accepts
  its population only when its median A is at least the spike's (4.2c does
  not attempt bleed louder than the unit). Without these every zero-scatter
  control (S1 click, S6 controls) took the second pick and was replaced by
  the mask's edge or the hit's tail at a fixed delay: S1 erred by 29.6 ms,
  S6 burst kept 15 of 22 eligible notes; S21b had two bass notes timed at
  +13.7 and +16.0 ms that wanted pieces of their own (shift under 15 ms).
- The second pick recomputes the flux (pass 1 does not keep it: about
  1.8 MB per 5-min unit for a rare case).

**Evidence that rule 2's threshold does not hold (S21a red):** over seeds
1..5 the spike test fires on 2 of 5 S6 burst, 2 of 5 S6 bass and 1 of 5
S6b draws (n_c 5 at rate 0.75-0.80/ms; S6b n_c 9 at 2.2/ms, at +7 ms), and
each is interleaved (4-6 runs), so 5 to 9 real notes become foreign. The
0.002 in 4.2c is the chance for one window; about 100 independent windows
are searched, and `human()`'s shared beat deviation clusters a dense beat's
notes inside 1 ms by construction. S3's spikes (48 at -8 ms, one run, not
quieter) are correctly not foreign. Asked: a threshold with the search's
multiplicity in it, or a narrower spike (bleed measured inside one 0.5 ms
bin in S21, S21b, S21d).

### Corrected spike statistic (8507ece2d), written without a build

The designer replaced rule 2's threshold after the S21a evidence above and
validated deviations (a) d_c over +-12 ms, (b) the second pick's
conditions, (c) the recomputed flux. Implemented in `copy_rule.cpp`:
`n(d)` counts distinct beats (not notes) with a match within +-0.5 ms;
`W` = the steps searched (97 at 48 kHz); `lambda = max(rate, n / (2 *
max_lag_ms))` per 1 ms window; a spike when `P(Poisson(lambda) >= n_c) <=
0.001 / W` (`poisson_tail`, the upper series, stable for small lambda).
The quieter/interleaved guard and the 80 % second pick are unchanged. Tests:
the tail against the designer's table (least n_c 5, 7, 9, 11, 13, 16 for
lambda 0.25 to 4.0), S21a over 60 played units with n_c, lambda, Q and
0.001/W printed, and S21e (S21 over seeds 1..10 and at 100 and 140 bpm).
Not yet built or run: the figures above predate this change.
