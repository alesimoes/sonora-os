# Sync Tracks: algorithm design

2026-12-01. For plan `planning/plans/session-sync-tracks.md` and ADR-0353.
Revised the same day after the implementer's first measured run: 4.2b,
5.3 (rounding), 5.5, 6.2 (coarse lag), 6.3 and 6.4 (already in time), I2,
I10; and after the join implementer's run on low bass: 7.3 (every join an
S-curve), 7.4 (slack rules), 7.6 (the kink measure and its gate); and after
the integrator's run (branch `sync-final`): 4.2b, 5.3 (class by wander),
5.4 (tightness in ms, grid line), 6.3 (the rhythm test), 6.4 (strength
applied last), 6.6 (clear notes, split), 4.2c (tail and foreign onsets;
rewritten once: the spectral clause withdrawn for the acoustic-copy spike).
Section 6.8 (the +-50 ms scan around each reference head) is the owner's
last addition of that day. Section 17 parks ideas that are not
to be built. Section 18 is the design of Phase 2 (aligning the drums on a
windowed tempo), for after v1. Each revised passage says so.
Design only: no production code is in this change. Written for the engineer
who implements `plugins/analyze/src/synctracks/` and `ui/sync_tracks/`.
Guitars and every other sustained, distorted or slurred source have an
addendum that extends sections 4, 6.2, 7, 8.6 and 10:
`brain/research/sync-tracks-guitar.md` ("the guitar addendum").
The validation method, the synthetic generators and the thresholds the tests
must assert are in `brain/research/sync-tracks-validation.md`.

How to read it: section 2 is the list of what to build now and in which
order. Sections 3 to 12 are the specification. Section 13 gives the open questions
with their defaults, section 14 what is not measured, and section 15 the
changes this design asks of ADR-0353 (they are proposals: the ADR binds
until it is amended).

Sources of the claims here:

- "the tree": read in the working tree on 2026-12-01, including the analysis
  as first written that day (`synctracks/onsets.cpp`, `offsets.cpp`,
  `joins.cpp`, `sync_pipeline.cpp`, called "the first analysis" below).
  Nothing was built or run for this document.
- "literature": cited from the published papers named in section 16, not
  fetched again today.
- "assumed": a judgement with no measurement behind it; each one is in
  section 14 with the measurement that settles it.

## 1. The problem, stated precisely

Notation. `fs` is the session rate. Positions are frames on the session
timeline, as real numbers during analysis and integers in the report. A
*shift* `d` moves audio later when positive (the report's `offset`). A unit
`u` (ADR-0353: a track, an edit group, or a stereo pair) has onsets `t_i`
with strength `s_i`. Each matched onset has a target `r_i` and a *deviation*

    delta_i = t_i - r_i          (positive: the note is late)

The result for a unit is a piecewise-constant shift function `d(t)`: `K`
pieces with shifts `d_1..d_K`, changing only at join frames `J_1..J_(K-1)`.
Every member track of the unit plays `y(t) = x(t - d_k)` on piece `k`. We
want `delta_i + d(t_i)` close to 0 for the note heads that matter, under:

- `d` changes only just before an attack, never inside a note;
- each piece lasts about one beat or more;
- every join passes a measured quality gate, or is not made;
- nothing is resampled or stretched: outside the crossfades every output
  sample is a source sample, so the edit is exact, cheap and undoable.

Two different causes produce deviations, and the design must handle both:

1. **Offsets that hold for a stretch**: an overdub recorded with
   uncompensated latency, a punch-in placed a little off, a region nudged by
   hand. The deviation is constant to within a millisecond over many bars.
2. **Performance timing**: a player's note-to-note scatter, typically 5 to
   25 ms standard deviation, plus a bias (behind or ahead of the beat).
   This is what engineers tighten by hand today, slice by slice, and it is
   what the owner asked for ("at least the beat heads are aligned").

The first analysis handles cause 1 well and, as read, does not handle
cause 2 (section 6.1). That is the largest gap between the code and the
owner's request.

## 2. Staged plan

### v1: what to build now

Constant tempo is reported; alignment is onset-anchored, cut and slide only.

| # | Item | Section | State in the first analysis |
|---|---|---|---|
| M13 | Scan +-50 ms around each reference head (`scan_ms`), separate from the whole-unit lag span (`max_lag_ms`, default now 120) | 6.8 | added 2026-12-01 (owner); one new setting, one line in `match_unit`, the piece clamp |
| M1 | Shift fit by dynamic programming over desired shifts, so note-to-note scatter is corrected, not only constant offsets | 6 | missing: greedy running median |
| M2 | Onsets carry `start`, `peak`, `end`; join guards use them (no replayed or clipped attack) | 4.3, 7.2 | guards are 1 to 2.5 ms from the flux peak |
| M3 | Every join is measured and gated; a join that fails is not made | 7.6 | measured, not gated |
| M4 | Group units: detection on the sum of the members' flux curves; join search and measurement pooled over the members | 4.5, 7.5 | both on the mono sum |
| M5 | Key from the pitched material, never from the reference when it is percussive | 5.5 | key from the reference (the drums) |
| M6 | Tempo fused from the mix and the units, octave resolved, with a class (click, steady, variable) and an error figure | 5 | reference unit only |
| M7 | No downbeat bonus from the beat index; grid mode only for the click class | 5.4, 7.1 | beat 0 assumed a downbeat |
| M8 | Coarse lag before matching; ambiguity-based rejection of matches | 6.2 | nearest within 60 ms |
| M9 | Strength, tolerance and keep-feel settings | 6.4 | none |
| M10 | Confidence and vetoes as defined, with the reason shown | 10 | matched share times consistency |
| M11 | The invariants of section 9 as tests | 9 | part |
| M12 | Onset position from the high-band flux, so materials with the same attack are timed alike | 4.2b | full band: kick 5.8 ms late (measured by the implementer) |

Order: M1 with its test first (it changes what the feature does), then M2
and M3 (they protect the audio), then M4 and M5 (wrong results on drums and
on the key), then the rest.

### v1.1: hardening, same feature, follow-up PR

Same-source linking of ungrouped tracks (8.6), phase slack at sustained
joins (7.4), a low-band pitch-aware onset supplement for bass (4.4),
virtual targets between sparse reference onsets (6.2), the coarse-then-fine
flux if the budget is missed (12), report schema 2 (11).

### v1.1-guitar (added 2026-12-01, revised twice the same day on measurements)

The guitar addendum, its section 00 (revision 3). A unit whose level does
not fall between notes and that is not a bass (`compressed_u`, measured
with a 5.3 dB gap on synthetic and real tracks) keeps the existing
detector, loses onsets in idle noise and in beating zones, and then: it
moves by one constant per phrase, found by consensus, as the default
result (ADR-0353 guitar amendment A1); it is cut note by note only before
a strong, timing-band onset outside any beating zone, confirmed on a
second member when the unit is a same-source group, and only for errors
over `2 * sigma` (6 ms); otherwise it is left alone with its reason.
Tracks that share a source (the share of heads within 1 ms: 0.74 to 0.81
on real pairs, 0.02 to 0.04 otherwise) are one unit. Every other unit is
untouched by construction. Chroma heads, the strum's first string, the
pitch track, excess flux and follower targets for doubles are v2.

### v2

Tempo map (piecewise tempo, section 5.6), per-position feel profile and
swing-aware grid (6.5), monotonic sequence matching or DTW for re-performed
parts with large offsets (3.3), syncing alternate playlists, downbeats.

### v3

Elastic stretch between anchors for what cut-and-slide cannot do (8.8).

## 3. State of the art and what we use

### 3.1 Onset detection

| Method | Idea | Strength | Weakness | Use |
|---|---|---|---|---|
| Energy / envelope rise | level rises by N dB | cheap, sample-accurate on drums | blind to a chord change at constant level | `elastic::PeakOnsetSource` only; not here |
| Log spectral flux (Bello 2005) | sum of positive per-bin log-magnitude rise | robust on drums and plucked notes; sees chord changes | soft and legato onsets weak; resolution set by the hop | **v1 detector** |
| Complex domain (Duxbury 2003) | deviation of magnitude and phase from a steady prediction | sees soft pitched onsets | noisy on distorted guitar (phase is chaotic); costlier | not used |
| SuperFlux (Bock and Widmer 2013) | flux against a max-filtered earlier frame | suppresses vibrato false positives | matters with long windows (2048+) | not needed at 512: bins of 94 Hz already swallow vibrato |
| Pitch-change (f0 track, YIN / pYIN) | new note when f0 jumps | finds legato bass notes with no attack | timing only to about one period (10 to 25 ms on bass) | v1.1: detects a note, flux times it (4.4) |
| Learned (CNN / RNN, madmom) | trained activation | best published F-measure | needs a model, weights and their licence; not explainable | not used |

Realistic accuracy (literature, and assumed for our detector until
measured): flux detectors reach F of 0.85 to 0.95 on percussive material
and 0.6 to 0.8 on soft pitched material within a 25 to 50 ms scoring
window. The scoring window says little about precision: for alignment we
need the *repeatability* of the timing of detected onsets, which is about
0.3 to 1 ms on drums and 2 to 5 ms on a fingered bass (assumed, M-A).

What an onset time means. The flux peak is the instant of fastest spectral
rise. For a percussive sound that is within a millisecond or two of the
physical start; for a slow attack it lies well after the start and close to
the *perceptual attack time* (Gordon 1987). We align flux peaks. That is
the right quantity for "beat heads together", and it is the same quantity
for every unit, so the detector's fixed latency cancels. It does not cancel
between a 1 ms kick attack and a 20 ms bass attack: that difference is real
perceptual timing, not error, and section 6.4's keep-feel setting is how
the operator keeps it.

### 3.2 Tempo and beats

| Method | Use |
|---|---|
| Autocorrelation of the onset envelope (in the tree, `beat/tempo_track.cpp`) | **v1**, per source |
| Comb filter bank (Scheirer 1998; Klapuri 2006) | not needed: same information as autocorrelation at our scale |
| Tempogram, Fourier or autocorrelation, with PLP (Grosche and Muller 2011) | v2, for the tempo map: local tempo over time |
| Dynamic programming beat tracking (Ellis 2007; in the tree) | **v1**, on the mix and on reference candidates |
| RNN beat and downbeat tracking with a DBN (Bock, Krebs, Widmer 2016) | state of the art for downbeats; needs models; not used |

Realistic: on music with drums, classical trackers find the tempo up to an
octave in 80 to 90 % of cases and the correct octave in 60 to 80 %
(literature, MIREX-era figures). We have what a single-file tracker lacks:
many separate tracks and the session's own tempo. Fusing them (5.2) is what
makes the reported BPM trustworthy. Downbeats by classical means are not
reliable; v1 does not claim them.

### 3.3 Multitrack alignment

| Method | For | Use |
|---|---|---|
| GCC-PHAT (Knapp and Carter 1976) | the delay between two recordings of the *same* acoustic event (two drum mics, DI and amp): sub-sample, sharp peak | v1.1, to *detect* same-source tracks so they move together (8.6). Not for alignment: Sync Tracks never changes the delay between two mics of one source |
| Waveform cross-correlation | same, less sharp | inside one track only: the join search (7.3) |
| Onset-envelope cross-correlation | the gross lag between two *different* instruments playing the same rhythm | **v1**, coarse lag (6.2) |
| Onset-to-onset matching | per-note deviations between instruments | **v1** (6.2) |
| DTW on chroma or flux features (Muller 2015) | re-performed parts whose timing differs by more than a note spacing (vocal doubles) | v2; within the 60 ms span, matching after a coarse lag is enough and exact |
| Coarse to fine | lag, then match, then fit, then join | **v1**, this document's pipeline |

### 3.4 What the tree already has

| Code | Reuse |
|---|---|
| `plugins/analyze/src/beat/` (`onset_envelope`, `tempo_track`, `classical_beat_detector`) | tempo and beats per source, `fitted_period`, `tempo_is_stable`; unchanged |
| `plugins/analyze/src/beat_tempo/` (`tempo_from_beats`) | the "Set session tempo" button; unchanged |
| `plugins/analyze/src/key/` (`ClassicalKeyDetector`, `Decimator`) | key on the pitched mix (5.5); the decimator for the coarse data |
| `plugins/analyze/src/vocalglue/bed_render.*` | renders a track's active playlist; `render_track(from, to)` gives the excerpts section 12 needs |
| `plugins/analyze/src/vocalglue/pyin_track.*` | v1.1 candidate for the bass f0 track; built for voice, its range and cost on 30 to 400 Hz are unmeasured (M-F) |
| `plugins/analyze/src/vocalglue/seat_*` | spectral seating of a vocal, not time alignment: nothing to reuse |
| `engine/elastic/` (`PeakOnsetSource`, the stretch job) | the energy picker is too coarse here; the stretch job is v3's renderer |
| `common/dsp/fft.h` (`RealFft`) | the STFT; `resample.h` is not needed (the key decimator serves) |

## 4. Per-unit features

### 4.1 Detection function

As in the first analysis: Hann window `N`, hop `H`, log flux

    LF(n) = (1/K) * sum_k max(0, L_k(n) - L_k(n-1)),   L_k = log(1 + 1000*|X_k| / sum(w))

over bins 1..N/2, frames whose RMS is under 3e-5 counted as silent.

Change: `N` and `H` follow the rate, so the window stays near 10.7 ms and
the hop near 1.33 ms: `N = 512, H = 64` up to 50 kHz, `1024, 128` up to
100 kHz, `2048, 256` above. Fixed 512 at 96 kHz halves the frequency
resolution and doubles the cost.

### 4.2 Peak picking

As in the first analysis: local mean removed over +-150 ms, scaled by the
strong peaks, a peak is the maximum within +-30 ms, above `max(0.2,
median + 8 MAD)`, placed between hops by the parabola through the raw flux:

    p = 0.5 * (a - c) / (a - 2b + c),   |p| <= 0.5,   peak = (n + p) * H

`a, b, c` being the flux at `n-1, n, n+1`. The +-30 ms exclusion means two
attacks closer than 30 ms give one onset. That is wanted: a flam is one
event.

### 4.2b Timing band (M12; corrected 2026-12-01 after integration)

An earlier revision of this section blamed a 5.8 ms kick-against-burst
bias on the low bins and prescribed a high-band flux. The integrator
found the 5.8 ms was not the detector at all: the test's jitter sample for
that seed had a median of +5.8 ms. That hypothesis (M-I) is withdrawn.

What is built and validated here: detection stays on the full band (4.1,
4.2); the **position** of each onset comes from a timing band computed
with a window a quarter as long (`N/4`), refined at a quarter hop (`H/4`,
0.33 ms). A shorter window cannot be dragged by slow low-frequency
build-up and resolves the attack four times finer.

Position from linear magnitudes (for bleed, validation S21): the parabola
for the position is taken on the timing band's flux of **linear**
magnitudes, not log magnitudes. The log is right for detection (it finds
quiet notes) and wrong for position: it lifts a -25 dB event to nearly the
height of the main one, so a quiet neighbour pulls the peak.

Acceptance: validation section 5, control table: click, burst, kick, snare
and hat with one true start time are placed within 1.5 ms of each other
(measured by the integrator: 0.62 ms).

### 4.2c Whose onset is it (added 2026-12-01 after integration)

Not every onset in a unit's audio is one of the unit's notes. Two kinds
are not, and both are **ignored**: not matched, not counted in the matched
share's base, not cut candidates, not join guards, not counted by I3.

**Tail** (the implementer's rule, validated): a non-transient onset under
half the strength of the onset just before it and within 50 ms of it is
that note's own decay ringing. Left in, it stole its note's target (the
S8 and S9 outliers). A real soft note that close to a louder one could not
have a piece of its own anyway.

**Foreign** (bleed; rewritten 2026-12-01 after the implementer's
measurements on `sync-final`). Two rules; the second replaces the spectral
clause (`own_i`) of the previous revision, which is **withdrawn**.

*Why the spectral clause goes.* It asked whether an onset's rise has the
unit's spectrum. Measured, the answer depends on the window, with no
window right for both errors: over `[peak, end]` (5 ms) a real bass note
riding its predecessor's ringing read `own` 0.27 (4 of 29 bass notes lost);
over 20 ms a bleeding hat read `own` 0.84, because the sustained bass's own
fluctuation in those 20 ms is larger than a -25 dB hat. And it needed a
guard to spare a kit's own hats. A power difference of two short windows
on a sustained signal measures that signal's fluctuation, not the event.
A classifier that fails in both directions is not kept behind guards.

*(1) Faint* (kept, with the implementer's two deviations validated):

    p_i(b) = rise in linear power at the onset in 8 octave bands from 50 Hz to 12.8 kHz:
             power over the 20 ms (at least) after the peak, less power over the 10 ms before start, negatives as 0
    A_i    = sqrt( sum_b p_i(b) )                                  the amplitude of the onset's power rise
    A_top  = the 90th percentile of A over the unit's onsets within +-2 bars of i
             (the whole unit when fewer than 8 onsets lie there; +-4 s when no tempo)
    foreign when A_i < 0.1 * A_top                                 20 dB under the unit's own notes

`A` from the power rise, not from the timing band's flux peak as first
written: in the timing band's 2.7 ms window a bass fundamental falls in
the excluded DC bin, so that measure read a -25 dB hat at half a bass
note. The 20 ms window is right for a *level*: it holds a cycle of the
lowest notes.

*(2) Acoustic copy.* Bleed of the reference is the same acoustic event as
the reference's onset: it sits at one fixed delay (the path between the
two mics, under 12 ms for 4 m) with only the detector's scatter, a few
tenths of a millisecond. Nobody plays with that scatter. So bleed shows as
a **spike** in the histogram of the unit's matched deltas, and a played
part cannot make one. After the first matching (6.2), over all matches:

    n(d)   = number of DISTINCT BEATS holding a match with delta in [d - 0.5 ms, d + 0.5 ms]
    d_c    = argmax n(d), searched in steps of 0.25 ms over +-12 ms
    n_c    = n(d_c)
    W      = the number of steps searched (97)
    lambda = max( rate, n / (2 * max_lag_ms) ) * 1 ms
             rate = (matches with 0.5 ms < |delta - d_c| <= 10.5 ms) / 20      per ms, around the spike
             n    = all the unit's matches

    spike  when  Q(n_c, lambda) <= alpha / W,     alpha = 0.001
           Q(k, lambda) = P(Poisson(lambda) >= k) = 1 - sum_{j<k} exp(-lambda) * lambda^j / j!

(Threshold corrected 2026-12-01. The first form, `n_c >= 5 and n_c >= 4 *
rate`, was sized for one window; `d_c` is the best of about a hundred, and
on played parts it fired in 5 of 15 draws, costing 5 to 9 real notes each.)

Why this form, term by term:

- *Poisson.* If the unit is a played part, its deltas have a smooth
  density, and the count in a 1 ms window is Poisson with mean `lambda`,
  the local density. `rate` estimates it from the 20 ms around the window;
  the floor `n / (2 * max_lag)` is the density if the matches were spread
  over the whole span, so an empty neighbourhood cannot claim `lambda = 0`.
- *`alpha / W`.* The spike is the largest of `W` windows, so each must be
  that much rarer (Bonferroni; the windows overlap, which makes it
  conservative). The chance that a played unit shows any spike is then at
  most `alpha`, one unit in a thousand, whatever its size and scatter.
- *Distinct beats.* Notes inside one beat are not independent: a beat
  played late is late together (validation's `human` generator, and real
  playing), so two or three of them fall in one millisecond far more often
  than Poisson allows. Counting beats, not notes, removes that: beats err
  independently. It is also the answer to "is the spike spread over the
  song": `n_c` beats are `n_c` separate places. A further demand on bars or
  on the share of the duration would add nothing against the null: a
  chance cluster of independent notes is scattered over the song as evenly
  as bleed is. Since the expected number of beats in a window is at most
  the expected number of notes, using the notes' `lambda` stays
  conservative.
- *+-12 ms* (the implementer's deviation, validated): a copy's delay is a
  physical path, at most about 4 m between two mics of one room, either
  sign. Searching the whole +-max_lag found the unit's own tight notes
  instead (S21's bass at +20 ms) and quadruples `W`.

Check values of the smallest `n_c` that is a spike, for `W` = 97
(computed by hand; the code evaluates `Q`):

| `lambda` | 0.25 | 0.5 | 1.0 | 1.7 | 2.5 | 4.0 |
|---|---|---|---|---|---|---|
| least `n_c` | 5 | 7 | 9 | 11 | 13 | 16 |

Against the measured cases: S21, 29 matches, 5 hats (in 5 beats, assumed:
print it), nothing around: `lambda` = 29/120 = 0.24, `Q(5, 0.24)` = 5.7e-6
against 1.03e-5: a spike, by a factor of two; a sixth hat would make it
about 2e-7. S21b, 54: a spike at any plausible `lambda`. S21d, 58 of 58:
`lambda` 0.48, least 7. A played part of 50 notes scattered by 12 ms
(`lambda` 1.7) needs 11 beats in one millisecond. Cost: a sort of the
deltas and a short sum per step.

What a spike means depends on what else the unit has:

- **The spike is part of the matches** (fewer than 80 % of them). A spike
  can also be honest: a region nudged by a fixed amount, or a synthetic
  test, has stretches with no scatter (validation S3). Bleed differs from
  those in two ways, and either is enough:

      quieter:      median A of the spike's onsets <= 0.5 * median A of the other matched onsets
      interleaved:  in time order, the spike's onsets form at least n_c / 2 separate runs
                    (bleed falls between the unit's notes all along; a nudged region is one run)

  Then the spike's onsets are foreign. This is S21: off-beat hats at delay
  0 between bass notes 20 ms late. Otherwise the spike is the unit's own
  and nothing is marked.
- **The spike is nearly all of them** (80 % or more): either the unit's
  own notes were never detected, hidden behind the bleed (S21b: a bass
  note 20 ms after a louder kit hit lies inside the 30 ms peak window of
  4.2 and loses it), or the unit really is locked to the reference (a
  triggered sample, a printed copy). To tell: **pick again without the
  spike**. Set the detection function to 0 within +-6 ms of each spike
  onset, run the peak picking of 4.2 again (no new transform), build the
  onset records and match again. If the new onsets give at least 6 matches
  that pass the rhythm test (6.3) and whose median is more than 3 ms from
  `d_c` or whose spread exceeds 3 ms, they are the unit's notes and the
  spike is foreign. Three conditions on the second pick (the
  implementer's, validated): a peak the mask itself created (its maximum
  at the mask's edge) or one timed on the masked hit's decay is dropped;
  the new notes count only if their median `A` is at least the spike's
  (bleed is, within this rule's scope, quieter than the unit: a quieter
  second population is residue, and the spike is the unit); and the flux
  may be recomputed for the second pick instead of kept from pass 1 (one
  more transform pass, only for the rare unit whose spike holds 80 %; the
  result is the same). If not, the spike is the unit: it is used as it is
  (one constant offset, or "already in time").

This is the general answer to "a note swallowed by a louder foreign event
close by": the peak window is not made adaptive (that would split flams
everywhere); the foreign event is removed once it is known to be foreign,
and what it hid is picked. v1 tests copies of the reference only. v1.1
tests against every other unit's onsets too (a guitar bleeding into the
drum mics), the same statistic.

Not attempted: bleed louder than the unit's own notes, or bleed with no
onset-level timing of its own. Then the unit is, measurably, mostly
another instrument, and 8.6's same-source warning is the right outcome.

What a wrong call costs: a real note marked foreign is not corrected on
its own and rides with its piece. Bleed taken for notes pins the unit to
the reference at zero between its real notes and cuts it there (9 pieces
and 1.9 ms of error in S21).

The report counts `foreign_onsets` per unit (schema 2); the window can say
"bleed from other instruments ignored".

### 4.3 The onset record (M2)

    struct Onset {
        double peak;      // flux peak: the timing anchor
        double start;     // where the attack begins: the latest a join may end
        double end;       // where the attack is over: the earliest a join may start after it
        float  strength;  // 0..1, as today
        float  sigma;     // timing uncertainty, frames
        bool   transient; // a sharp rise in level follows
    };

From a short energy envelope `e` (RMS over 2 ms, hop 16 frames, computed
only on `[peak - 30 ms, peak + 50 ms]`, per onset, so it costs nothing):

- `e_pre` = median of `e` on `[peak - 30 ms, peak - 10 ms]`, `e_max` =
  maximum on `[peak - 5 ms, peak + 30 ms]`, at `t_max`.
- `transient` = `e_max >= 2.8 * e_pre` (9 dB, the first analysis's 0.35
  ratio).
- `start` = the last frame before `t_max` where `e < e_pre + 0.1 * (e_max -
  e_pre)`, not earlier than `peak - 15 ms`. Not transient: `peak - 5 ms`.
- `end` = `t_max`, at least `peak + 3 ms`, at most `peak + 30 ms`. Not
  transient: `peak + 5 ms`.
- `sigma` = `max(0.3 ms, (t_max - start) / 6)`, in frames: about 0.5 ms for
  a 3 ms kick attack and 3 ms for a 20 ms bass attack. A heuristic until
  M-A calibrates it.

Group units compute `start` as the earliest and `end` as the latest over
the members that show the onset (4.5), because an overhead hears the snare
3 ms after the close mic.

### 4.4 Bass and other soft onsets (v1.1)

Assumption A1: the full-band flux finds a bass note change through its
harmonics and finger noise. It will miss a legato change (hammer-on, slide)
and time a soft one loosely. v1 accepts that: a missed onset costs only a
missed correction, never a wrong one.

(2026-12-01: the pitch track is now specified once, for bass and guitar,
in the guitar addendum 3.3, with the octave rules a distorted signal needs;
its `note_change` head replaces the "soft onset" below. What follows is
the first wording, kept for the bass's range.)

v1.1 supplement for units whose energy is mostly under 300 Hz: an f0 track
on audio decimated to 4 kHz (difference function over a 50 ms window, hop
5 ms, 30 to 400 Hz); a change of more than 0.7 semitone held for 30 ms
declares a note. If a flux peak lies within +-25 ms it is that onset;
otherwise a soft onset is created at the change, `transient = false`,
`sigma = T0 / 2`, which may serve as a cut point but carries almost no
weight in the fit.

### 4.5 Units of several tracks (M4)

The first analysis sums a unit's members to mono and analyses the sum. Two
faults: a snare-bottom or an inverted pair member cancels in the sum, and
the sum smears an attack over the mics' delays. Nobody ever hears that sum.

- Detection: `LF_u(n) = sum_m LF_m(n)`, the members' flux curves added
  (each from its own track; log flux is already level-compressed, so no
  weighting). Polarity cannot cancel a magnitude.
- Joins: the correlation and the measurement are pooled over members
  (7.5).
- A stereo track is two members.

Cost: one STFT per track instead of one per unit (section 12 counts it).

### 4.6 Unit descriptors

For reference choice and for the report:

- `N_u`: onsets with strength >= 0.3 ("strong").
- `perc_u`: share of strong onsets that are `transient`.
- `low_u`: share of energy under 300 Hz (from the decimated signal).
- `tight_u`: tightness against its own beats (5.3).

## 5. Tempo, grid and reference

### 5.1 Sources

Run the existing beat pass on:

1. the **mix**: every unit summed at the beat pass's 11025 Hz (accumulate
   the decimated signals during pass 1: 3.3 M samples for 5 minutes);
2. each of the **top 4 units** by `N_u * (0.25 + perc_u)`.

Not on all forty: the beat pass per unit is the second largest cost and
the weak units add nothing.

Each source `s` gives `T_s` (bpm), `c_s` (the pass's confidence), beats.
Weight `w_s = c_s * log(1 + N_s)`, the mix counted with `N` = the largest
unit's.

### 5.2 Fusion and the octave (M6)

Tempo estimates disagree mostly by a small ratio. Let
`F = {1/3, 1/2, 2/3, 1, 3/2, 2, 3}` with gains `g = 1` for 1, `0.5` for 2
and 1/2, `0.25` for the rest. For each candidate `T_c` among the `T_s`:

    score(T_c) = sum_s w_s * max over f in F of g_f * [ |log2(f * T_s / T_c)| < log2(1.02) ]

The winner is the highest score. Then the octave:

- if the session tempo is not the untouched default and `f * T_session`
  matches the winner within 2 % for `f` in {1/2, 1, 2}, take the session's
  octave: the operator's number settles what a tracker cannot;
- else keep the winner; on a tie within 5 % prefer the candidate in 70 to
  140 bpm. A prior only breaks ties, as `tempo_track.h` already holds.

`agree = sum of w_s that matched with f = 1, over sum of w_s`.

### 5.3 Refinement, error and class

Take the beats `b_k` of the best matching source. Index them, counting a
missed beat: `n_0 = 0`, `n_k = n_(k-1) + max(1, round((b_k - b_(k-1)) / P0))`.
Fit `b_k = t0 + P * n_k` robustly (Theil-Sen slope: the median of pairwise
slopes over pairs at least 8 beats apart, sampled to at most 20,000 pairs
with a fixed stride; `t0` = median residual). `bpm = 60 * fs / P`.

Residuals `e_k = b_k - (t0 + P * n_k)`, `sd_e = 1.4826 * MAD(e)`. The
period's standard error, for `M` beats:

    sigma_P = sd_e * sqrt(12 / (M * (M^2 - 1)))        sigma_bpm = bpm * sigma_P / P

With 600 beats and 5 ms scatter that is about 0.0003 bpm, so two decimals
are honest for a click-recorded song.

Class (rule revised 2026-12-01 after integration). The first rule, `max
|e_k| <= 20 ms` and `sd_e <= 8 ms`, judged the *size* of the scatter, and
a person playing to a click scatters by 10 to 15 ms per beat: a
click-recorded song was classed "steady". What separates a click from a
free pulse is not how far single beats stray but whether the error
*accumulates*. Around a click the residuals stay near zero for the whole
song (white); a free pulse wanders (its period errors add up).

    s1     = 1.4826 * MAD of (e_k - e_(k-1)) / sqrt(2)      beat-to-beat scatter
    m_k    = median of e over the 8 beats centred on k
    wander = max |m_k|, after dropping the largest 2 %

For white scatter of sd `s`, the median of 8 has sd about `0.44 * s` and
its maximum over a song is about `1.1 * s`; `s1` equals `s`.

| Class | Condition | Meaning |
|---|---|---|
| click | `wander <= max(10 ms, 1.5 * s1)` and `s1 <= 20 ms` | recorded to a click: one tempo fits the whole song, however loosely each beat was hit |
| steady | not click, local period (median of 8 intervals) within 2 % of its median | live, steady: a mean tempo, but a constant grid drifts |
| variable | otherwise | a tempo map is needed (v2) |

A ramp from 120 to 123 bpm over 24 s leaves a wander of about 75 ms with
`s1` near zero: not click. A per-beat period walk of 0.4 % wanders by
hundreds of milliseconds: not click.

Why the split is strict: a tempo wrong by 0.1 % is 300 ms out after five
minutes. A constant grid is a valid target only for the click class.

Rounding (revised 2026-12-01 after the first measured run reported 97.3
as 97.500). A measured tempo is replaced by a round one only when the round
one lies inside the estimate's own uncertainty; otherwise rounding is an
error we add, and at 0.2 % it is 40 ms of drift in 20 s. Click class only.
Let `B` be the session tempo if it was set, else `bpm` rounded to the
nearest 0.5. Report `B`, with "recorded to a click at B", only when both
hold:

    |bpm - B| <= 3 * sigma_bpm            sigma_bpm from the fit, with sd_e floored at 0.25 ms
    wander_B <= wander + 2 ms             wander_B: the wander of the fit with P fixed to B's period

Otherwise report the measured `bpm`. The floor is the detector's
resolution, so a noiseless test signal cannot claim zero uncertainty. For
48 beats with 1 ms scatter `3 * sigma_bpm` is about 0.005 bpm at 97 bpm:
97.3 stays 97.3; a song truly at 120 measured as 120.003 becomes 120.
The report carries `bpm` unrounded and `sigma_bpm`; the window shows two
decimals when `sigma_bpm <= 0.01`, one when `<= 0.1`, else none.

Tempo confidence:

    C_tempo = min(1, strength / 0.4) * agree * R_beat

`strength` is the autocorrelation at the period (the beat pass's own
figure, saturating at 0.4 as it does today); `R_beat` is the concentration
of the reference's strong onsets on its sixteenth grid, below.

**Tightness** (the measurable form of "how tight is this track"). For a
unit with beats `b_k` (its own, or the fused ones), each strong onset at
`t` between beats `k` and `k+1` has phase
`phi = 2*pi * frac(4 * (t - b_k) / (b_(k+1) - b_k))` on the sixteenth grid.

    R = | sum_i s_i * exp(j * phi_i) | / sum_i s_i          0..1
    spread_ms = (P_16 / (2*pi)) * sqrt(-2 * ln R)           circular sd, in ms

Evaluate for 4 and for 3 subdivisions per beat (sixteenths, triplets) and
keep the larger `R`. `tight_u = R`. Since the beats come from the tracker
and follow the player, `R` measures scatter around a locally steady pulse,
which is what "tight" means; it does not need a constant tempo.

### 5.4 Reference (ADR-0353: Auto is the tightest unit)

    score_u = c_u * log(1 + N_u) * (0.25 + perc_u) * tight_u^2 * cover_u

over units with a beat. `cover_u` is the share of fused beats with a strong
onset of `u` within 30 ms: a unit that plays only the chorus cannot be the
reference for the verses. The first analysis's product is the first three
factors with `N_u` linear; the log stops a busy shaker from beating the kit.
The reference is not moved.

Qualifying as a reference (revised 2026-12-01). The first rule, `tight_u
>= 0.5`, was a phase on the sixteenth and so meant 23 ms at 120 bpm and
47 ms at 60: a loose bass (25 ms of scatter, measured `R` 0.54) passed.
The limit is a time:

    spread_ms(u) = (P_16 / (2*pi)) * sqrt(-2 * ln R_u)  <=  15 ms,    and  cover_u >= 0.5

15 ms because a reference must be clearly tighter than what it corrects: a
part scattered by more than that is itself material for the pass. `R_u` is
measured against

- the fitted constant grid, in the click class;
- otherwise the tracked beats smoothed by a local line over 9 beats (the
  integrator's measure, validated: raw tracked beats sit on the unit's own
  onsets and read every unit as tight; a 9-point line follows white
  scatter by only `1/9` of its variance, so the measure reads 0.94 of the
  true scatter; measured 22 ms for a true 25).

`score_u` keeps `tight_u^2 = R_u^2` as its factor.

When no unit qualifies the pass does not pick the least bad one and does
not switch to the grid on its own (that would move every track, the drums
included, without being asked). It ends with "no track is steady enough to
follow", adding "the song was played to a click: choose Grid" when the
class is click.

Grid mode (M7). The first analysis subdivides the *tracked* beats, which
sit on the reference's own onsets: moving the reference "to the grid" is
then nearly a no-op on the beats and straightens only the notes between
them. A grid must come from the fit, not from the tracker:

- click class: targets are the sixteenth positions of a line fitted
  through the reference's own strong onsets (the integrator's method,
  validated 2026-12-01; it replaces "the beat fit plus a median detector
  offset", using four times the points and needing no offset since it is
  fitted on onset peaks). Each strong onset within a quarter sixteenth of
  position `j` of the beat fit gives a point `(j, t)`; least squares,
  twice dropping the 10 % largest residuals. Its slope must agree with the
  Theil-Sen period within `3 * sigma_P`; if not, use the beat fit and the
  median offset. With swing detected (6.5), only the on-beat positions
  give points and only they are targets: nothing is pulled straight. If
  the session tempo matched in 5.3 and the line lies within 15 ms of a
  session beat, use the session's own beat positions instead: then the
  result is on the ruler the operator sees, and bars are the session's.
- steady and variable: grid mode is refused by name ("the song was not
  played to a click; use a reference track"), until v2's tempo map.

Downbeats: beat index 0 is not bar 1. The join bonus for a downbeat applies
only when the session grid was adopted above; otherwise only the beat
bonus.

### 5.5 Key (M5)

The key pass runs on the sum of the units with `perc_u < 0.5` (decimated,
accumulated in pass 1 like the mix). If there is no such unit the key is
empty with confidence 0 (decided 2026-12-01; an earlier draft said "on the
mix"): when every unit is percussive the mix is a drum kit, and a key read
from drums is noise with a confidence attached. The same reason is why the
first analysis's choice, the reference unit, was wrong. A key whose
confidence is under the key pass's own floor is also reported empty.

### 5.6 The grid model by stage

- v1: one tempo (class click), or no grid (reference track only).
- v2: piecewise-linear beat positions, one tempo per bar, smoothed over 4
  bars (a cubic smoothing spline through the bar lines, or a tempogram ridge
  by Viterbi with a transition penalty). `tempo_from_beats(..., follow)`
  already turns that into a map.

## 6. From onsets to shifts

### 6.1 Why the fit must change (M1)

The first analysis keeps a running stretch and admits a delta when it is
within `max(1.5 ms, 3 * MAD)` of the stretch's median; anything else is
dropped as an outlier unless the next delta confirms a new level.

On cause 1 (offsets that hold) this is right. On cause 2 it is not: with
note-to-note scatter of 10 ms, a new delta is within 1.5 ms of the running
median about one time in ten, the rest are dropped, the matched share falls
to 0.1 or 0.2, and the unit is reported "low confidence: left alone". A
live bass or guitar, the very tracks the feature is for, would mostly be
listed and not touched. This is read from the code, not run; test S6 of the
validation document settles it and must be written first.

### 6.2 Matching (M8)

**Coarse lag** (rule revised 2026-12-01 after the first measured run).
Before any note is paired, find the gross lag of the unit against the
target, from the two onset envelopes at the flux hop, over twice the span:

    C(l) = sum_n O_u(n) * O_ref(n - l) / sqrt(sum O_u^2 * sum O_ref^2),   |l| <= 2 * max_lag

Per region, when the region is at least 4 beats long and has 8 strong
onsets (each take or punch may carry its own latency); otherwise the
unit's.

*Peaks.* `C` is first smoothed with a triangular kernel of 5 hops (6.7 ms):
a part with note-to-note scatter has one broad, rippled peak, and its
ripples are not rival lags. A *peak* is a local maximum of the smoothed
`C`; two maxima are distinct peaks only when they are at least 10 ms apart
**and** the smoothed `C` between them falls under 0.7 of the lower one (a
dip). Without a dip they are one peak, at the higher maximum. A peak's
position is refined by the parabola.

*Which peak.* A rhythm that repeats every `S` (unaccented sixteenths:
125 ms at 120 bpm) is the same signal at lag `l` and at `l + S`, apart
from its first and last note: the lag is knowable only modulo `S`, and no
analysis can do better. Accents break the tie, and they are already in
`C`: the envelopes carry onset strength, so a pattern with accents (a kick
on the beat, a syncopation, a downbeat) correlates higher at the true lag
than at its aliases. So: evidence first, then the smallest move.

1. `best_in` = the highest peak with `|l| <= max_lag`; `best_out` = the
   highest with `|l| > max_lag`.
2. No peak inside the span, or `best_in < 0.85 * best_out`: the evidence
   says the true lag is outside the span. The unit is left alone, "about N
   ms off as a whole: move it by hand, then run again", `N` from
   `best_out`.
3. Else the candidates are the peaks inside the span with
   `C >= 0.85 * best_in`. One candidate: it is `l0`.
4. Several (aliases of equal evidence inside the span): `l0` is the one of
   smallest `|l|`, when the next smallest `|l|` is at least 1.25 times
   larger; the unit's confidence takes a factor 0.75. The smallest move
   that explains the data is the least harmful when wrong, and on a truly
   unaccented pattern it is not wrong: the notes land on the reference's
   notes either way.
5. Otherwise (two candidates about equally far, one early, one late): the
   unit is *ambiguous*, `l0 = 0`, confidence factor 0.5.

Consequences, which the scenarios assert: unaccented sixteenths 55 ms late
are synced as +55 (the alias at -70 is outside the span and no better);
the same 85 ms late are synced as 40 ms early, which is the same audio
except at the edges and a correct result; an *accented* part 85 ms late is
refused by rule 2. There is no veto for a lag merely near the edge of the
span.

**Pairs.** For each strong onset `t_i`, the candidates are the target's
strong onsets within `W_i` of `t_i - l0`:

    W_i = min(max_lag, 0.45 * local target spacing)

(local spacing: the median of the 4 target intervals around). The pair is
the nearest candidate, kept when the choice is mutual, as today.

**Rejecting on ambiguity, not on size.** A note 40 ms late among notes
within 5 ms is not an outlier to discard: it is the note the operator
wants fixed. What must be discarded is a *wrong pairing*. So each pair gets
a match confidence

    c_i = min(s_i, s_ref) * amb_i
    amb_i = clamp((dist to 2nd nearest candidate / dist to nearest) - 1, 0, 1)   (1 when there is no 2nd)

and counts in the fit with weight `c_i / sigma_i^2` (4.3). A pair with
`c_i < 0.15` is unmatched.

**Sparse targets (v1.1).** Where the target has no onset within `W` but the
fused beats give a sixteenth position within `W`, the note is paired with
that position at half weight. v1 leaves it unmatched: unmatched notes are
not moved on their own, they ride with their piece.

### 6.3 Unit statistics

- `bias_u` = weighted median of the deltas: how far the unit sits behind
  (positive) or ahead.
- `spread_u = 1.4826 *` weighted MAD of the deltas.
- (`dev_u` is a root mean square. The code on `sync-final` still computed
  the weighted median of `|e_i|` when measured on 2026-12-01, which piece
  heads dominate: it read 0.00 where the truth was about 0.3. I10 and the
  preview's before and after need the definition below.)
- `dev_u` = the weighted root mean square of `e_i = delta_i - (keep_feel ?
  bias_u : 0)`, weights `w_i` of 6.6. This, not the spread, is what the pass
  must reduce: removing a constant 12 ms offset leaves the spread unchanged
  and is still the whole job. Root mean square, not a median (revised
  2026-12-01): it is the quantity the fit minimises, and one late note
  moves it where it cannot move a median.
- `share_u` = matched strong onsets over `min(N_u, N_target in the unit's span)`
  (the sparser side, as the ADR says).

**Does the unit follow the reference at all?** (rule replaced 2026-12-01
after integration.) The first rule, `spread_u > 0.35 *` sixteenth, could
never trip: a note is only ever paired inside its window `W_i`, so the
deltas of a completely unrelated part are uniform on `[-W, W]`, with
spread `W / sqrt(3)`: 32 ms for the 56 ms window at 120 bpm, under the
43.75 ms limit. (The random-onset track of S19 measured 30 to 34 ms and
was applied.) The matched share cannot tell either: a random note nearly
always has some target in its window.

The test is against that null distribution. Map each matched delta onto a
circle by its own window and take the weighted resultant:

    z_i = pi * (delta_i - l0) / W_i                       in [-pi, pi]
    R_m = | sum_i c_i * exp(j * z_i) | / sum_i c_i
    n   = (sum_i c_i)^2 / sum_i c_i^2                     effective count

Unrelated (uniform): `R_m` is Rayleigh, `P(R_m > r) = exp(-n * r^2)`,
typically `0.9 / sqrt(n)`. Related with scatter `s`:
`R_m = exp(-(pi * s / W)^2 / 2)`: 0.80 for 12 ms, 0.37 for 25 ms (W = 56).
The unit follows the reference when

    R_m >= min(0.8, max(0.35, sqrt(10 / n)))

`sqrt(10 / n)` is a chance of `exp(-10)`, 5e-5, under the null: 1e-3 after
allowing for the 30 or so independent lags the coarse search tried. 0.35
is the floor in scatter terms (`s = 0.46 * W`, 26 ms at 120 bpm): beyond
it the part is too loose for pairings to be trusted even when not random.
The cap 0.8 lets a short part of eight or nine clean notes pass. Below:
left alone, "does not follow the reference's rhythm". No shuffled
reference is needed: the null is known in closed form, and a closed form
is deterministic (I9).

### 6.4 Desired shift per note (M9)

Settings:

| Setting | Default | Range | Meaning |
|---|---|---|---|
| `strength` | 1.0 | 0 to 1 | share of the deviation removed |
| `tolerance_ms` | 1.5 | 0 to 30 | deviations inside it are not corrected |
| `keep_feel` | off | per unit | correct the scatter, keep the unit's bias |
| `max_lag_ms` | 120 | 20 to 120 | the largest constant lag of a whole unit (6.8; was 60, and was also the pairing window's cap) |
| `scan_ms` | 50 | 10 to 60 | how far from a reference head, after the unit's constant lag, a note is looked for and aligned (6.8) |
| `min_piece_beats` | 0.75 | 0.25 to 4 | shortest piece |

    e_i = delta_i - (keep_feel ? bias_u : 0)
    u_i = (|e_i| > max(tolerance, 2 * sigma_i)) ? -e_i : 0

`strength` is not in `u_i` (corrected 2026-12-01). The fit decides *where*
to cut from what is wrong, at full size; the strength then scales what is
done about it, once, at the end of 6.6: `d_k = round(strength * D_k)`,
`D_k` the piece's full shift after the clean-up. Scaling `u_i` instead
made the cuts depend on the strength (a halved step falls under the cut
price) and left no exact statement of what 50 % means. Now it is exact:
the same pieces at any strength, each moved by that share.

`u_i` is the shift this note wants. The gate is hard, not a soft
threshold: a soft one leaves every corrected note `tolerance` away.
`2 * sigma_i` (added 2026-12-01) keeps the pass from cutting on its own
measurement noise: a bass note timed to +-3 ms is not known to be 2 ms
late. On drums `sigma` is under 0.75 ms and the tolerance rules.

**Already in time** is defined by the plan, not by a statistic: a unit is
"already in time" exactly when, after the fit and the clean-up of 6.6,
every piece's shift is 0. One note 35 ms late among sixty tight ones makes
a non-zero piece, so the unit is applied; a median would not notice that
note, which is why the median is not the test (the first draft of I10 used
it and contradicted scenario S10).

Default `tolerance_ms` is the ADR's 1.5 ms change threshold. It is below
what a listener hears as timing (asynchronies under about 5 to 10 ms are
not heard as such; ensemble playing shows 30 to 50 ms, Rasch 1979), so the
window should offer three presets over these settings: **Tight** (1.5 ms,
100 %), **Natural** (5 ms, 80 %), **Loose** (10 ms, 50 %). Default Tight,
by the owner's "precision over fewer cuts".

When *not* to move: `keep_feel` for a bass meant to sit back; `tolerance`
for the scatter that is the feel; and a unit whose bias is reported lets
the operator decide before Apply. The pass cannot tell latency from
intent, so it shows the number.

### 6.5 Swing and subdivisions

With a reference *track*, swing needs no model: the targets are the
reference's own notes, swung as played. With the *grid* (click class), v1
places sixteenths straight and reports, per unit, the weighted circular
median of the off-beat eighths' position in the beat (0.5 straight, 0.67
triplet swing; Friberg and Sundstrom 2002 give 0.5 to 0.75 by tempo). If
that median exceeds 0.54 with concentration `R > 0.6`, grid mode warns
"swing detected: the grid is straight, use a reference track". From then on
only the on-beat positions are targets (5.4, revised 2026-12-01): the
beats are aligned and the swung notes keep their place in the beat, since
a straight target 60 ms from a swung eighth would flatten the feel. v2 puts the
measured ratio into the grid and learns a per-position feel profile (the
median deviation at each of the 16 positions of the bar, kept when
consistent).

### 6.6 The fit: pieces and their shifts (M1)

Input: the unit's onsets in time order, each a possible cut point, the
matched ones with `u_i` and weight `w_i = h_i * c_i / sigma_i^2`. `h_i` is
the head emphasis: 2 when the target lies within 20 ms of a fused beat,
else 1 (3 on a session-grid downbeat).

**Spans.** The fit runs per *span*: a maximal chain of regions that butt
(no gap). Inside a span an existing region boundary is not a cut candidate
and both sides take the same shift, so an existing crossfade or comp edit
stays exactly as the operator made it. Between spans the shifts are
independent and no join is needed.

**Cut candidates** inside a span: onsets `c_0 < c_1 < ...` with strength
>= 0.3 and room for a join (7.2 with the two shifts equal: at least 6 ms
between the previous onset's `end` and this one's `start`). The span's
start is `c_0` by convention.

**Cost.** A piece from candidate `a` to candidate `b` holds the matched
notes between them. With one shift `m` for the piece:

    cost(a, b) = min over m of sum_i w_i * (u_i - m)^2
               = S2 - S1^2 / S0        (S0 = sum w, S1 = sum w*u, S2 = sum w*u^2, by prefix sums)

A piece with no matched note costs 0. Each cut costs

    gamma_c = gamma * beat_factor * material_factor
    gamma = 0.5 * w_typ * tolerance_eff^2
    tolerance_eff = max(tolerance, 1.5 ms)
    beat_factor = 0.7 on a beat, 0.5 on a session-grid downbeat, else 1
    material_factor = 1 before a transient onset, 2 before a soft one

`w_typ` is the median weight of the unit's matched notes. With that
`gamma`, a step between two single-note pieces is cut exactly when the two
wanted shifts differ by more than `tolerance_eff`; with more notes on each
side, smaller steps qualify, as more evidence should allow.

**Recurrence**, over candidates, `F(0) = 0`:

    F(b) = min over a < b with c_b - c_a >= L_min of  F(a) + cost(a, b) + gamma_(c_a) * [a > 0]

`L_min = min_piece_beats * beat period` (0.5 s when no tempo was found).
The last piece may end at the span's end whatever its length; a first or
last piece shorter than `L_min` is allowed only as the span's edge.
Complexity `O(m^2)` with `O(1)` costs: 2,400 candidates give 5.8 million
steps, a few milliseconds. No heuristic is needed.

**Shifts.** The squared cost chooses the boundaries; the value of each
piece is then the robust one:

    D_k = weighted median of u_i in the piece, weights w_i

A piece takes the shift of the neighbour with the larger matched weight,
and its cut is removed, when it has no evidence of its own: no matched
note, or matched weight under `0.25 * w_typ` **and** no *clear* match. A
match is clear when `c_i >= 0.5`. (The integrator's amendment, validated
2026-12-01: weight is `c / sigma^2`, so a slow attack is light however
certain the pairing. Lightness is imprecision, not absence; such a note
was taking its neighbour's opposite shift, 34.6 ms off in S17.)

**Clean-up**, repeated until nothing changes: merge adjacent pieces when
`|D_k - D_(k+1)| <= tolerance_eff` **and** every clear match of the union
would lie within `tolerance_eff` of the merged shift (the weighted median
of the union); clamp `|D_k| <= max_lag`. The second condition (the
integrator's, validated) is what makes the tolerance a promise:

    a clear matched note that has a piece ends within tolerance_eff of its target

Split (the implementer's addition, validated 2026-12-01 with one
condition): after the clean-up, a piece in which a clear match would end
beyond `tolerance_eff` of the piece's shift is split at that note's onset,
**when both parts are at least `L_min` long** and the join is feasible
(7.2). The squared cost undervalues a light note (6.6 above), so the fit
can leave one in a neighbour's piece; the split restores the promise. It
never overrides the minimum piece: a clear note closer than `L_min` to its
neighbours shares their piece, and that limit is what the validation's
bounds for dense material are derived from.

Then `d_k = round(strength * D_k)` (6.4).

**Why this never moves a note mid-way**: `d` changes only at cut
candidates, and every candidate is an onset. A long held note has no
candidate inside it, so it is one piece or part of one. Slow drift inside a
held note is not correctable without stretch (v3).

**Smoothing** is the cut cost: it is a piecewise-constant fit with a price
per change (a Potts functional; Friedrich 2008), which is smoothing that
keeps edges. A moving average or a spline would bend shifts across
attacks, which cut-and-slide cannot realise.

### 6.8 The scan window: +-50 ms around each reference head (owner, 2026-12-01)

The owner's rule, in its final form: the reference is the kick and
snare's beat heads, as the pipeline already takes them. Around each head,
scan 50 ms before and 50 ms after for the unit's note. A note found there
more than 5 ms off the head is aligned to it (cut just before it, shift,
S-curve join, all as built); within 5 ms it is in time and left. A note
further than 50 ms from every head is simply not looked at: not an error,
not flagged, not moved for its own sake.

5 ms is the tolerance (already the default). 50 ms is the reach of the
scan. Nothing else is new: no new stage, no new mode, no flag.

**What is already there** (read on `sync-final`, not run for this):
`tolerance_ms` defaults to 5 and `strength` to 0.8 (the Natural preset).
`max_lag_ms` defaults to 60, range 20 to 120, and does two jobs: the span
of the whole-unit coarse lag (`coarse_lag`), and the cap of each note's
pairing window, `w = min(max_lag, 0.45 * local target spacing)`, centred
on the head plus the unit's constant lag (`match_unit`, two places). The
targets are the reference's own strong onsets: its heads. So the pipeline
already scans a window around each reference head; the window's cap is
tied to the lag span, at 60.

**The change: give the two jobs their own numbers.**

    max_lag_ms   the whole-unit constant lag (recording latency), searched first:  default 120, range 20 to 120
    scan_ms      the reach of the scan around each head, after that lag:           default 50,  range 10 to 60   (--scan)

    match_unit:  w = min(scan_ms, 0.45 * local target spacing)        was min(max_lag, ...); the only code change in the analysis
    I8:          |l0| <= max_lag_ms  and  |d_k + l0| <= scan_ms        the piece clamp, was |d_k| <= max_lag

`MatchSettings` gains `scan`; the window's Advanced fold shows "Max
offset: 20-120 ms" and "Scan: 50 ms". `wanted_shifts`, the fit, the
joins, the foreign and tail rules and the planner are untouched.

What a note does, against a reference with a head every eighth at 110 bpm:

| The note is off its head by | Today (window 60) | With 6.8 (scan 50) |
|---|---|---|
| 3 ms | in time, left | the same |
| 35 ms, 48 ms | paired, aligned | the same |
| 55 ms | paired, aligned | outside the scan: not paired, not aligned |
| 70 ms | outside the window: not paired | the same |

A note that is not paired has no shift of its own: it keeps the shift of
the piece it lies in, which is what every onset between heads has always
done (an off-beat note far from any head moves with its beat's piece and
keeps its distance from that piece's head). It is not reported as a fault.
A neutral count, "heads with no note within +-50 ms", is printed with the
unit's diagnostics; it becomes a report field only when the report's
schema next changes for another reason.

`0.45` of the spacing still limits the window where the reference's heads
are closer than 111 ms (sixteenths above 135 bpm): two heads' windows
must not overlap, or a note could be given to the wrong head.

**The constant lag stays first**, and its default span becomes 120 ms
(the owner's decision of the same day: a whole track late by a constant
is recording latency, corrected rigidly; beyond 120 ms the unit is
refused, "about 130 ms off as a whole", 6.2 rule 2). The scan is centred
on each head plus that lag, so a track 100 ms late whose notes scatter by
8 ms is scanned exactly as a track that is not late. Consequences of the
wider span, checked:

- Aliases: a sixteenth at 110 bpm is 136 ms, so a part of even sixteenths
  85 ms late also fits at 51 ms early, both now inside the span. 6.2's
  rules decide as before, evidence first: the correlation is on
  strength-valued envelopes and the kick and snare mark the beat, so an
  accent, a rest or a syncopation in the unit scores the true lag above
  its sixteenth aliases; the reference's own beat aliases are 545 ms
  away. Only a part with no accent at all leaves the two equal, and then
  rule 4 takes the smaller move at confidence 0.75: for such a part the
  two are the same audio. Validation S20a and S20b are restated for it.
- Cost: the coarse search covers +-240 ms instead of +-120: about 360
  lags of the onset envelopes a unit, a second or two in all for 40
  tracks of five minutes (estimated, not timed).
- The acoustic-copy search of 4.2c stays at +-12 ms on the raw deltas.
- 8.6 kept the span at 60 ms because a moved track leaves its bleed in
  other mics behind. A track with a constant latency was overdubbed and
  has no bleed elsewhere, and the per-note reach, 50 ms, is under the old
  60.

**Reading only the windows, for speed: not now.** The scan is a rule
about which notes are *paired*; the onset detection still reads the whole
track, and should in v1:

- the reference must be read whole to find its heads, and with Follow:
  Automatic every unit is a candidate reference in pass 1;
- the constant lag is found from the unit's onsets over +-240 ms round
  the heads, before any window can be placed;
- a join needs the note before the head (its `end` bounds the cut, 7.2),
  up to 130 ms earlier, and the foreign and tail rules need the onsets
  between heads.

So the audio that could be skipped is what lies outside about
`[head - 300 ms, head + 130 ms]`. With heads every beat at 110 bpm that is
a fifth of a non-reference track, and nothing once the reference plays
eighths; and only when the reference is named. Against a measured 37 to
64 s for 40 tracks of five minutes and a budget of three minutes, a
saving of at most a fifth of one stage does not pay for a second code path
through a validated detector. If the budget is ever missed, section 12's
coarse-then-fine flux saves three quarters and comes first.

The measured tempo in the report and the "Set session tempo" button stay
exactly as they are.

### 6.7 Sub-sample precision

Onset peaks are real-valued (the parabola); deltas, medians and the fit
stay in real frames. Only `d_k` is rounded, once, at the end: the rounding
error is at most half a frame (10 microseconds). Shifts are whole frames
by design: a fractional shift would need resampling, which would end the
"every output sample is a source sample" property and, on a group, the
members' exact phase.

v1.1 refinement for a matched pair: instead of the difference of two
peaks, the lag that maximises the cross-correlation of the two flux curves
over +-40 ms around the pair, parabola-interpolated. It uses the whole
attack shape and should halve the scatter on soft attacks (assumed, M-A).

## 7. Joins

### 7.1 Where

Each boundary the fit left is a join before the onset `o` that starts
piece B; A is the piece before, with shifts `dA`, `dB`, `D = dB - dA`.
The fit already preferred beats; nothing else is chosen here.

### 7.2 Geometry (M2)

Let `p` be the onset before `o` in the source. On the final timeline, A
plays `a(t) = x(t - dA)` and B plays `b(t) = x(t - dB)`. With a crossfade
of length `L` centred on `J`:

    J + L/2 <= o.start + min(dA, dB) - g_pre      neither side sounds the new attack inside the fade
    J - L/2 >= p.end   + max(dA, dB) + g_post     neither side replays the previous attack

`g_pre = 1 ms`, `g_post = 2 ms`. Feasible when

    (o.start - p.end) - |D| - g_pre - g_post >= L_min_fade     (3 ms)

What the listener gets: when B moves earlier relative to A (`D < 0`), `|D|`
of the previous note's tail is skipped; when later (`D > 0`), `|D|` of that
tail is heard twice. Both happen in the part of the note just before the
next attack, which is its quietest and steadiest part, and the total length
never changes.

The first analysis uses the flux *peak* for both bounds with 1 to 2.5 ms
of guard. The peak of a kick is inside its attack: the crossfade can then
reach into the attack (a softened hit), and with `D > 0` the repeated tail
can begin 2.5 ms after the previous peak, inside the previous hit's body (a
flam). `start` and `end` exist to prevent exactly these two.

Prefer late: within the feasible range, `J` is searched in
`[o.start + min(dA, dB) - 30 ms, ...]` only, as the ADR says.

If the range is infeasible: the two pieces merge (shift: the weighted
median of the union), and the unit's `skipped_joins` counts it.

### 7.3 Which fade: the correlation decides

Let `rho` be the normalised correlation of `a` and `b` over the fade span
`[J - L/2, J + L/2]` (not a fixed 10 ms: a 60 ms fade must be in phase
over 60 ms; and never less than 10 ms).

At the middle of a fade with gains `g, g`, the power relative to the two
sides is `2 * g^2 * (1 + rho)`:

    equal gain (g = 0.5):    level = 10*log10((1 + rho) / 2)    0 dB at rho = 1, -3 dB at rho = 0
    equal power (g = 0.707): level = 10*log10(1 + rho)          0 dB at rho = 0, +3 dB at rho = 1

So an equal-gain fade is within 1 dB for `rho >= 0.59`, equal power for
`-0.21 <= rho <= 0.26`, and between 0.26 and 0.59 neither holds 1 dB over
a long fade (they cross at `rho = 0.41`, both 1.5 dB out). That is why the
ADR's rule has three cases, and it fixes their thresholds.

**Shape: every join is an S-curve** (ruling of 2026-12-01, after the join
implementer's measurements on low bass). The S-curve is the raised cosine
the engine already plays (`FadeCurve::SCurve`, `model::FadeShape::SCurve`,
`common/base/include/sonora/fade_curve.h`):

    g_in(x) = 0.5 - 0.5 * cos(pi * x),   g_out(x) = 1 - g_in(x),   x = (t - (J - L/2)) / L

It is an equal-gain fade like the linear one (the two gains sum to 1, the
middle is 0.5 and 0.5, so the level figures above are unchanged), but its
slope is zero at both ends. Why it replaces linear and equal power:

- A linear fade's gain has a corner at each end: the slope jumps by `1/L`.
  The output's second difference there is `|b - a| / L`: a slope break,
  whose spectrum falls only as `1/f^2`. On a low bass, which has almost no
  high-frequency content of its own to cover it, that is a real, if small,
  click: measured as kink 4.1 on otherwise clean joins (dip 0.08 dB, step
  0.93x). The S-curve's ends break only the second derivative, by
  `pi^2 / (2 * L^2)`: smaller than the linear corner by `2 * L / pi^2`,
  which is 49 times at 5 ms and 48 kHz, and the spectrum falls as `1/f^3`.
  The cause is removed, not the measurement.
- Equal power (`sin`, `cos`) has the same corners (`pi / (2 * L)` on each
  side) and cannot be made smooth: the square root of the S-curve *is* the
  sine. It would matter only for a long fade between uncorrelated signals,
  and the design makes none: a long fade needs `rho >= 0.7`. On a fade of
  3 to 5 ms the instantaneous level at the middle lasts about 2 ms, far
  under the ear's level integration (the reason 7.6 measures level over
  20 ms), so power compensation buys nothing there and smoothness does.

No contract changes: the operation, the model, the session format and the
engine already carry the S-curve. Only the report's shape gains the value
`"s_curve"`; `linear` and `equal_power` stay readable and are no longer
written.

| Case | Condition | Fade | `J` |
|---|---|---|---|
| T: transient follows | `o.transient` | `L = min(room, 5 ms)`, at least 3 | as late as the geometry allows, then the best value-and-slope match within the last 1 ms |
| P: in phase | not T, best `rho >= 0.7` over the search | the longest of 80, 60, 40, 20 ms that fits and passes 7.6 | `argmax rho(J)` |
| S: splice | not T, `rho < 0.7` | 4 ms | the frame where `a` and `b` agree best over 1.5 ms in value and slope |

Case T needs no phase agreement: a 5 ms fade ending 1 ms before a strong
attack sits inside the attack's backward masking (a few milliseconds are
dependable; assumed, M-D). Its `J` is therefore late, not wherever the
correlation happens to peak 25 ms earlier.

Case S on a steady tone: `a` and `b` are the same note `D` apart, so their
phase difference is `2*pi*D/T0` wherever `J` is (as the first analysis
notes). A value match then has opposite slopes: a kink, not a step. A 4 ms
S-curve rounds it. This is the weakest join the design makes, and 7.4 is how
v1.1 avoids most of them.

Search cost: `rho(J)` for all `J` in a 30 ms range with a 10 to 80 ms
window is done with running sums (three prefix arrays of `a*b`, `a^2`,
`b^2` over the excerpt): `O(range)`, not `O(range * window)`.

### 7.4 Phase slack (v1.1)


The owner's "phase-coherent join search" is, in the literature, WSOLA's
tolerance search (Verhelst and Roelands 1993): let the incoming piece move
by a small `eps` so that it meets the outgoing audio in phase.

Rules (made exact 2026-12-01):

1. Slack is for **case-S joins only**. A case-T join is masked by its
   attack and a case-P join is already in phase: neither takes slack.
2. Slack never accumulates and never moves an anchored piece. Each piece
   `k` has a wanted shift `want_k` from the fit and a final shift
   `d_k = want_k + eps_k`. `eps_k = 0` whenever `want_k = 0`: a piece the
   fit left in place stays exactly in place. (The implementer's run with a
   6 ms cap moved the piece after a corrected note; that piece had
   `want = 0` and must not take slack.)
3. For a piece with `want_k != 0`:

       cap_k = min(phase_slack_ms, T0 / 2 + 1 frame)        phase_slack_ms: default 6, range 0 to 12

   `T0` from the autocorrelation of the 30 ms before `o.start`. The cap may
   exceed the tolerance: on a sustained note the onset is only known to
   `sigma` (3 to 5 ms on bass), and half a period is the least that can
   turn the phase of a low note; a cap under the tolerance (1.25 ms) is
   21 degrees at 41 Hz and cannot.
4. `eps_k` is one number serving the piece's two joins. Over the joins of
   piece `k` that are case S (its left one, its right one, or both), with
   the neighbours' final shifts where already known and their wanted
   shifts otherwise:

       maximise over |eps| <= cap_k:   min over those joins of rho(J; eps)  -  0.15 * |eps| / cap_k

   If a join's `rho` reaches 0.7 it becomes case P. Pieces are taken left
   to right.
5. The report keeps `wanted_offset` and the applied offset; the timing
   error given up is `|eps_k| <= cap_k`, on the corrected piece only.

### 7.5 Group units (M4)

One `J`, `L` and shape for all members. The correlation is pooled:

    rho = sum_m <a_m, b_m> / sqrt( sum_m |a_m|^2 * sum_m |b_m|^2 )

and the value-and-slope match sums the members' squared differences. The
measurement of 7.6 is taken per member and the report carries the worst.
The audio needed is each member's excerpt around the join
(`[p.end - 10 ms, o.start + 50 ms]` in the source), not the whole track.

### 7.6 Measurement and gate (M3)

Each planned join is rendered as it will play, per member:

- `level_db`: the largest deviation, over 20 ms RMS windows stepped by 5 ms
  across the fade and 20 ms either side, of the rendered level from the
  level interpolated between the two sides (as today).
- `jump`: the largest sample step in the fade +-1 ms, over the largest step
  of either side there (as today).
- `kink` (redefined 2026-12-01): the largest second difference
  `|y[t] - 2*y[t-1] + y[t-2]|` in the fade +-1 ms, `K_y`, over the larger
  of what the material has and what a smooth fade of this length must
  have:

      kink = K_y / max(K_sides, K_fade)
      K_sides = the largest second difference of either side there (as before)
      K_fade  = pi * D1 / L + pi^2 * D0 / (2 * L^2)
      D0 = max |b(t) - a(t)|,   D1 = max |(b(t) - b(t-1)) - (a(t) - a(t-1))|   over the fade, L in frames

  Why `K_fade`: any transition of length `L` between two signals that
  differ by `D0` has curvature of order `D0 / L^2`; that is the bandwidth
  of a fade, not a click. Dividing by the sides' own curvature alone asks a
  fade on a 41 Hz note to be as slow as the note, which no 5 ms fade can
  be: the old ratio exploded on low material however clean the join.
  `K_fade` is the exact bound for the S-curve (`max |g'| = pi / (2L)`,
  `max |g''| = pi^2 / (2L^2)`, and the discrete product rule), so

      K_y <= K_sides + K_fade,   hence kink <= 2 for a correctly rendered S-curve join

  The measure therefore no longer judges the material. It catches what
  should never happen: a fade of another shape (a linear one of 5 ms reads
  up to `2L/pi^2`, about 49), a fade cut short by a region edge, a step at
  a piece boundary.

The level's expectation uses the fade's own gain: `(1 - g_in) * A^2 +
g_in * B^2`.

Gate: `level_db <= 3.0`, `jump <= 3.0`, `kink <= 2.5` (was 4.0 on the old
ratio; 2 is the bound, 0.5 is room for rounding at the fade's ends). A
join over the gate is retried once with the next option (P with a shorter
fade, then S, then T's rule if a transient follows); if nothing passes,
the join is not made: the pieces merge and `skipped_joins` counts it.
Synthetic tests assert the tighter 1.5 dB, 2x and kink 2.2; the level and
step gates are looser because real material is rougher than a test tone,
and they exist so that a bad join is never shipped, only a correction
skipped.

What the gate does not prove: that a 4 ms phase turn on a low note with no
attack after it (case S) is inaudible. Level and step bound it, slack
(7.4) avoids most of them, and the listening protocol decides (M-D).

## 8. The edit plan

### 8.1 From the report to regions (planner, ADR-0353 Decision 4)

For each member track and each region `R = [P, P + len)` with source start
`S` (so `x_R(t)` plays source frame `S + t - P`), and the unit's pieces
with joins `J_k` on the final timeline: piece `k` of `R` is

    timeline  [ max(P + d_k, J_(k-1)),  min(P + len + d_k, J_k) )
    source     S + (timeline start) - (P + d_k)

dropped when empty. The crossfade at `J_k` needs `L/2` of source beyond
each piece's edge; by 7.2 that material is inside `R`'s own source span.

### 8.2 Overlaps and gaps

- **Inside a region**: by construction none. A join is a butt edit with a
  crossfade; skipping or repeating `|D|` of tail is how the difference is
  absorbed (7.2).
- **Between spans** (regions with a gap `G > 0`), shifts `d1` then `d2`:
  the new gap is `G + d2 - d1`. Positive: nothing to do, the regions keep
  their fades. Negative (overlap): the earlier region's end is trimmed to
  the later region's start, since the later one begins with an attack; its
  fade-out keeps its length, clipped to the piece, and is at least 5 ms.
- **Inside a span** (regions that butt): one shift across the boundary
  (6.6), so the existing crossfade is kept unchanged.

### 8.3 Bounds

- A piece never plays source audio outside the span its parent region
  played. Handles beyond a region's edges are never exposed: the operator
  may have trimmed a noise away.
- Timeline start: a shift that would put a region before frame 0 is
  reduced to `-P` for that span and the unit is marked "clamped at the
  session start".
- Region fades: the fade-in stays on the first piece, the fade-out on the
  last, each clipped to its piece's length. Clip gain and the region's gain
  line are in region time, so each piece carries its part, as Split does.
  The planner must build pieces through the same code path Split uses for
  these, not by hand.
- Track automation stays on the timeline. With shifts under 60 ms that is
  inaudible for level rides; it is listed in the user doc as a known limit.

### 8.4 Playlists and comps

Only the active playlist of each track is analysed and edited. A track
with other playlists is flagged in the report ("N alternate playlists not
synced"): switching to one after Apply plays unsynced audio. Other takes
have other timing, so applying the same cuts to them would be wrong; v2 may
analyse them one by one.

### 8.5 Stereo and multichannel

A stereo or multichannel track is one track with one region list: its
channels cannot come apart. A stereo pair of two mono tracks is a unit.
Detection and joins treat every channel as a member (4.5, 7.5).

### 8.6 Same-source tracks that are not grouped (v1.1)

A DI and its amp, or two kick mics, left ungrouped would be cut
independently and comb against each other. This is the one way Sync Tracks
can make a mix worse, so v1.1 links them:

- for each pair of units, the onset envelopes' correlation at lags within
  20 ms; above 0.8, test the waveforms: GCC-PHAT on three 2 s excerpts at
  the unit's loudest onsets, decimated to 8 kHz;
- a peak above 0.5 at a lag within 20 ms in at least two excerpts, of
  either sign (an inverted mic is still the same source), links the units:
  they are fitted as one unit and the report says "moves with X (same
  source)".

Refined 2026-12-01 by the guitar addendum 6.1 and 6.2: the decision is
taken on the paired heads' scatter (two performances are never within
0.7 ms of each other note after note; one performance through two paths
always is), the waveform test only refines the lag; the search is +-40 ms
(a re-amped copy can be 30 ms behind its DI); the members' flux is aligned
by that lag before it is summed; times are read on the member that is
heard; the lag is reported and never changed. Two *performances* of one
part (doubles) are the opposite case and must not be linked this way:
addendum 6.3.

Until then (v1): the window says, for every pair of units whose onset
envelopes correlate above 0.9 within 20 ms, "X and Y look like the same
source: group them before applying". The cheap half of the test, as a
warning.

Bleed is different: bass heard at -30 dB in the drum mics stays where it
was when the bass track moves, a pre- or post-echo of at most `max_lag`.
Every edit-based tightening has this; it is masked at these levels and
delays, and it is the reason `max_lag` should stay at 60 ms or less.

### 8.7 Polarity

The analysis is blind to polarity by construction (magnitudes), and no
step ever inverts a signal. A negative correlation at a join means "out of
phase here", never "flip it".

### 8.8 Stretch: why not in v1

Cut-and-slide leaves every sample as recorded, is exact on a group's
phase, costs no rendering, and undoes to the identical session. A
stretcher (the tree has Rubber Band behind `engine/elastic`) smears
transients, alters bass phase, cannot keep twelve drum mics phase-locked
unless they are stretched as one multichannel stream, and writes new
files. It is needed only where sliding fails: drift inside a held note, a
gap larger than the tail can cover, a tempo-map conform. v3 uses it only
between two anchors of a piece that failed its joins, never across an
attack.

## 9. Invariants

Each is a test (validation document, section 4).

| # | Invariant |
|---|---|
| I1 | Exactness: outside the crossfades, each member's output equals its source shifted by the piece's `d_k`, sample for sample |
| I2 | Group coherence: all members of a unit have identical `J_k`, `d_k`, `L_k` and shape. Outside the fades the delay between any two members is unchanged, exactly. Inside a fade each member's two sides keep that delay exactly, but the fade's gain is one curve on the timeline, so a member that hears the source `tau` later is faded `tau` earlier in its own waveform; the difference from a perfectly delayed copy is bounded by `min(1, c * tau / L)` of the two sides' sum, `c = 1` linear, `pi/2` equal power (restated 2026-12-01: the first wording, "inside the fades too", cannot hold and no group edit in any editor has it) |
| I3 | Every source onset with strength >= 0.5 is played exactly once: none doubled, none lost, none inside a fade |
| I4 | Every join passes the gate of 7.6 |
| I5 | Regions sorted, not overlapping, inside their parents' source spans, positive length; a unit's extent changes by at most `max_lag` at each end |
| I6 | Units not applied, and the reference in track mode, have byte-identical playlists |
| I7 | Pieces last at least `L_min`, except at a span's edge |
| I8 | `|l0| <= max_lag_ms` for a unit's constant lag, and `|d_k + l0| <= scan_ms` for every piece (6.8) |
| I9 | Determinism: the same session and settings give the same report byte for byte, on any number of worker threads |
| I10 | Improvement: `dev_u` predicted after (the deltas plus the applied shifts) is at most 0.8 of `dev_u` before for every applied unit. A unit whose plan has no non-zero shift is "already in time" (6.4); one with non-zero shifts that misses 0.8 (joins skipped) is not applied, "no clean improvement" |
| I11 | Idempotence: analysing the applied result proposes no shift above `max(tolerance_eff, 2 * sigma median, phase slack)` and at most 2 % of the first run's cuts |
| I12 | One undo step restores the snapshot exactly (the planner's test) |

## 10. Confidence and what the operator sees

**Tempo**: `C_tempo` of 5.3, the class, `sigma_bpm`. Shown as "120.00 bpm,
recorded to a click" or "118.4 bpm, live, drifts +-1.6 %" or "varies 96 to
104 bpm". "Set session tempo" is offered for click (constant) and for
steady and variable with `follow` (the existing path). Under 0.5 the tempo
is shown as "not sure" and the button asks to confirm.

**Piece**:

    C_piece = (1 - exp(-2 * W / w_typ)) * clamp(1 - rs / max(4 ms, 2 * tolerance_eff), 0, 1)

`W` is the piece's matched weight, `rs` the weighted MAD of the residuals
`u_i - d_k` inside it. One well-matched note gives 0.86 by the first
factor: a single clear head is enough to move a one-beat piece, which the
first analysis's "three matches" rule forbade.

**Sustained units** (guitars; added 2026-12-01): an onset's `strength` is
its head confidence, and three more reasons and an offset-only level exist
between "applied" and "left alone": the guitar addendum, sections 4 and 7.
The offset-only level is a proposed amendment of ADR-0353 and is off until
the ADR says otherwise.

**Unit**:

    C_unit = share_u * mean of C_piece weighted by W * lag_factor     (6.2: 1, 0.75 by rule 4, 0.5 ambiguous)

Applied when `C_unit >= 0.5` (ADR-0353), and none of the vetoes holds:

| Veto | Reason shown |
|---|---|
| fewer than 8 strong onsets, or under 1 per 4 beats | "too few clear notes" |
| `R_m` under its limit (6.3) | "does not follow the reference's rhythm" |
| the coarse lag's evidence lies outside the span (6.2, rule 2) | "about N ms off as a whole: move it by hand, then run again" |
| every piece's shift is 0 (6.4) | "already in time" |
| I10 fails | "no clean improvement" |
| every join skipped | "no clean place to cut" |

**Per unit in the preview** (beyond today's columns): the bias in ms
("11 ms behind"), the typical deviation before and predicted after, the matched
share, heads aligned over heads found, skipped joins, same-source
warnings, alternate playlists.

## 11. Data structures and report

The analysis keeps, per unit: `std::vector<Onset>` (4.3), the flux curve
(for the coarse lag; 0.9 MB for five minutes), descriptors (4.6), and after
matching a `std::vector<Match>`:

    struct Match { std::uint32_t onset; double target; double delta; float conf; float weight; bool head; };

and after the fit a `std::vector<Piece>`:

    struct Piece { std::uint32_t first_onset; double want; std::int64_t shift; double weight; double resid_mad; float conf; };

Report schema 2 (v1.1; additive, the reader is strict so the schema number
must change): tempo `class`, `bpm_sigma`, `agree`; unit `bias`, `spread`, `dev_before`,
`dev_after`, `matched_share`, `heads`, `heads_aligned`, `skipped_joins`,
`linked_to`, `alt_playlists`; segment `wanted_offset`; join `onset`, `rho`,
`kink`, `case` (`transient`, `in_phase`, `splice`). Frames as integers,
ratios as numbers, as schema 1.

## 12. Complexity and budget

Target: **40 tracks, 5 minutes, 48 kHz: 3 minutes (180 s) wall on 4 cores,
under 1 GB of memory** (owner, 2026-12-01; it replaces 60 s on 4 cores, 30 s
on 8). The extra time goes to precision: the fine flux resolution, per-band
onsets and the full correlation search windows, never a coarse-only shortcut
that costs accuracy. A performance test asserts the 180 s on a synthetic
40-track session (labels slow and timing, run serially in the nightly). Files
are in the page cache; from a cold USB 3 stick
the reads dominate (1.7 GB of 24-bit audio; at 100 MB/s, 17 s per pass).
These are budgets, not measurements (M-B, M-C). By the estimate below the
4-core figure is borderline with threads alone: expect to need lever 2.

| Stage | Work | Estimate (one core) |
|---|---|---|
| Render and decimate | 576 M frames read once | disk bound |
| Flux | 225,000 FFTs of 512 per track, 40 tracks: 9 M FFTs with 256 logs each | 90 to 180 s at 10 to 20 microseconds a frame |
| Beat pass | mix and 4 units at 11 kHz | under 5 s |
| Key | one pass at 11 kHz | under 2 s |
| Coarse lag, matching, fit | per unit: 180 lags by 225,000, then `O(m^2)` | under 1 s in all |
| Joins | 40 units by up to 600 joins, 30 ms search with running sums, a 200 ms excerpt per member | under 5 s plus the excerpt reads |

The flux is the cost. Levers, in order: (1) threads; (2) if still over,
coarse-then-fine: flux at hop 256 for peak picking, then hop 16 over +-2
coarse hops around each peak for the position: a quarter of the FFTs and
finer timing (0.33 ms); (3) `log1p` through a table.

**Structure.** All of it runs in the `sonora-analyze` child process, never
in the engine and never on the audio thread.

- Pass 1, parallel over tracks (a pool of `min(cores - 1, 8)` workers,
  each with its own FFT and buffers): read the track in blocks of 1 s with
  a window of overlap, decimate into the worker's share of the mix and
  pitched-mix accumulators, compute the flux. Per worker: a few megabytes.
  Nothing holds a whole track.
- Single thread: sum the members' flux per unit, onsets, descriptors, beat
  passes, fusion, reference, key.
- Pass 2, parallel over units: coarse lag, matching, fit; then joins,
  reading member excerpts through `render_track(from, to)`. Each unit
  writes only its own result slot.
- Determinism (I9): results are stored by unit index, and every reduction
  over units (the fusion, the reference choice) runs in index order after
  the workers have joined. The two mix accumulators are the one shared sum:
  floating-point addition depends on order, so workers do not add into them.
  Each worker decimates its track into its own buffer (13 MB for five
  minutes) and one consumer adds finished buffers in track order, holding
  back any that arrive early (at most one per worker).
- If `render_track(from, to)` proves slow per block (it may reopen files;
  unmeasured), a worker holds its whole track instead: 58 MB per worker.
- Cancel: polled per block in pass 1 and per unit in pass 2.
- Progress: tracks done in pass 1, units done in pass 2.

**While recording.** Reading 1.7 GB from the stick the take is being
written to competes with the disk thread. The window's Analyse is disabled
while the transport records; that is a UI rule, not an I/O priority call,
which would be platform code (ADR-0008).

## 13. Risks and open questions, each with a default

| # | Question | Default taken |
|---|---|---|
| R1 | Is 1.5 ms tolerance too eager on real players (many cuts, each a small risk)? | Keep 1.5 ms as "Tight" and the default, per the owner; ship the three presets so one click relaxes it. Revisit after the listening protocol |
| R2 | Latency or feel: should a unit's bias be removed? | Removed by default; shown in the preview; `keep_feel` per unit |
| R3 | A pushed or swung note within the span is "corrected" to the reference | Accepted in v1 with a reference track only where the reference lacks that swing; warned in grid mode (6.5); v2 feel profile |
| R4 | Vocals | Not excluded by type. They pass or fail the same confidence and rhythm vetoes; most will be left alone. The user doc says so |
| R5 | Attack shapes differ between instruments (kick 1 ms, bass 20 ms): is the flux peak the right anchor? | Yes (perceptual attack time proxy); the residual bias is the unit's `bias`, visible and keepable |
| R6 | Bleed echoes after moving a close-miked instrument | Accepted, bounded by `max_lag`; documented |
| R7 | The reference is itself loose | The reference needs `tight >= 0.5` and `cover >= 0.5`, else the pass stops with a reason; the operator may name a track |
| R8 | Phase slack trades timing for a clean join | Off in v1 (case S splice), on at 6 ms in v1.1 after the validation's join figures exist |
| R9 | Group members with very different content (a room mic in the drum group) weaken the pooled correlation | Pooled by energy, so loud close mics dominate; the per-member measurement still gates |
| R10 | Sessions over 256 tracks, playlists over the region cap | Refused by name (ADR-0353) |
| R11 | Sources at another rate than the session | Refused by the renderer today; unchanged |
| R12 | Triple metre or 6/8 | Tightness tries 3 and 4 subdivisions; the beat pass's octave may pick the dotted pulse. The grid's subdivision follows the better `R`. Unverified (M-E) |

## 14. Unverified, and the measurement that settles each

Handed to the researcher; none blocks v1.

| # | Assumption | Measurement |
|---|---|---|
| M-I | Withdrawn: the 5.8 ms kick-against-burst bias was the test seed's sample median, not the detector (4.2b) | none |
| M-A | Onset timing repeatability: 0.3 to 1 ms on drums, 2 to 5 ms on bass; `sigma = rise / 6` | The generators of the validation document, 1,000 onsets per class with known times: the sd of the error by class and by rise time; then 20 hand-marked onsets on a real bass DI |
| M-B | An FFT-512 frame with its logs costs 10 to 20 microseconds | Time `detect_onsets` on 300 s of noise at 48 kHz, Release, one core |
| M-C | A USB 3 stick reads 100 MB/s while the engine is idle | `dd` read of a 1 GB session file from the shipped stick, cache dropped |
| M-D | A 5 ms fade ending 1 ms before a transient is inaudible whatever the phase | Listening protocol, part B (validation document, section 6) |
| M-E | The beat pass's behaviour on 3/4 and 6/8 | Synthetic 3/4 and 6/8 click-plus-burst tracks through `ClassicalBeatDetector` |
| M-G0 to M-G20 | Guitars: the flicker's cause, the pick's high-band rise under high gain, the contrast switch, the pitch tracker on distortion, the strum's head, the cut prices, doubles | The guitar addendum, section 10 |
| M-F | `pyin_track` works on 30 to 400 Hz at an acceptable cost | Run it on the synthetic bass at 4 kHz; time and f0 error |
| M-G | The first analysis leaves a jittered live track alone (6.1) | Test S6, written first |
| M-H | Thresholds (0.7, the gate of 3 dB / 3x / 4x, 0.35 of a sixteenth, 0.85 ambiguity) | Tuned on synthetic material only; the real-recording protocol |

## 15. Changes asked of ADR-0353

Proposals; the ADR binds until its owner amends it.

1. Decision 1, segmentation: "the fewest constant-offset segments, a new
   one when two consecutive deltas leave 1.5 ms and 3 x MAD" becomes the
   penalised fit of 6.6. The 1.5 ms threshold stays as the merge and gate
   tolerance.
2. Decision 1, "every segment is at least one beat": read as "about one
   beat" (`min_piece_beats` 0.75), since a piece from one played beat head
   to the next is shorter than a beat half the time.
3. Decision 1, "a segment with too few matches takes its neighbour's
   offset": too few becomes "under a quarter of a typical match's weight",
   so one clear head can move its piece.
4. Decision 1, Auto reference: add the tightness and coverage factors, and
   the stop when no unit qualifies.
5. Decision 1, grid: the fitted grid, click class only; key from pitched
   material; tempo fused.
6. Decision 2: bounds from the attack's start and end, not the flux peak;
   the correlation over the fade span; the gate; the `kink` measure; every
   join an S-curve where the ADR says linear or equal power (7.3); the
   transient join placed late.
7. Decision 3: schema 2 (section 11).
8. New: settings `strength`, `tolerance_ms`, `keep_feel`, `min_piece_beats`
   on the command line and in the window.
9. Guitars (2026-12-01; the guitar addendum, section 10, A1 to A4): a unit
   under 0.5 may be moved as a whole by its coarse lag, never cut (off
   until decided); same-source linking by head statistics over +-40 ms;
   doubles as a linked kind of their own; the report fields for these.

## 16. Literature

Cited from the published record; not fetched again for this document.

- J. P. Bello et al., "A tutorial on onset detection in music signals",
  IEEE Trans. Speech Audio Process. 13(5), 2005.
- C. Duxbury et al., "Complex domain onset detection for musical signals",
  DAFx 2003.
- S. Dixon, "Onset detection revisited", DAFx 2006.
- S. Bock, G. Widmer, "Maximum filter vibrato suppression for onset
  detection", DAFx 2013 (SuperFlux).
- J. W. Gordon, "The perceptual attack time of musical tones", JASA 82(1),
  1987.
- E. D. Scheirer, "Tempo and beat analysis of acoustic musical signals",
  JASA 103(1), 1998.
- A. Klapuri, A. Eronen, J. Astola, "Analysis of the meter of acoustic
  musical signals", IEEE Trans. Audio Speech Lang. Process. 14(1), 2006.
- D. P. W. Ellis, "Beat tracking by dynamic programming", J. New Music
  Research 36(1), 2007.
- P. Grosche, M. Muller, "Extracting predominant local pulse information
  from music recordings", IEEE Trans. Audio Speech Lang. Process. 19(6),
  2011.
- S. Bock, F. Krebs, G. Widmer, "Joint beat and downbeat tracking with
  recurrent neural networks", ISMIR 2016.
- C. Knapp, G. Carter, "The generalized correlation method for estimation
  of time delay", IEEE Trans. Acoust. Speech Signal Process. 24(4), 1976.
- W. Verhelst, M. Roelands, "An overlap-add technique based on waveform
  similarity (WSOLA)", ICASSP 1993.
- M. Muller, "Fundamentals of Music Processing", Springer, 2015 (DTW,
  tempograms).
- A. de Cheveigne, H. Kawahara, "YIN, a fundamental frequency estimator
  for speech and music", JASA 111(4), 2002.
- F. Friedrich et al., "Complexity penalized M-estimation: fast
  computation", J. Comput. Graph. Stat. 17(1), 2008 (the Potts fit).
- R. A. Rasch, "Synchronization in performed ensemble music", Acustica 43,
  1979.
- A. Friberg, A. Sundstrom, "Swing ratios and ensemble timing in jazz
  performance", Music Perception 19(3), 2002.

## 17. Ideas parked (not v1, not requested now)

**Nothing in this section is to be built.** It was written on 2026-12-01
while the owner was shaping the feature, and the owner's final word that
day set it aside: no tempo-first stage, no first-entry stage, no operator
BPM, tap or count, no BPM rounding rule, no guide-exclusion toggle, no
Tick grid mode, no per-note "re-record" flag, chip or report line (5A.10
below: the owner's 50 ms is the reach of the scan, not a fault limit), no
T-series scenarios. The reference stays the kick and
snare's beat heads as the existing pipeline finds them, and the only
change asked for is section 6.8. The text is kept so the thinking is not
lost if any of it is asked for later. Where it says "v1", "default" or
"must", read "if this is ever taken up". Its numbering (5A.x) is as
written.

Three of these ideas are taken up by Phase 2 (section 18), which is also
not v1: the drum roles (5A.1), the grid fitted to the drum hits (5A.3) and
the tempo map write-back (5A.7). They are used there by reference; the
rest stays parked.

One fact from it that is evidence and not an idea: on the owner's real
session the guide track read 159.7 bpm against the kit's 108 to 112. That
is a case for the tempo-outlier handling the pipeline already has (5.2),
nothing more.


Added 2026-12-01 on the owner's requirements of that day.

**Scope (owner's correction, same day): this is a helper layered on what
is built, not a replacement.** The reference-following pipeline of
sections 4 to 8 (onsets, matching, the fit, joins, foreign and
acoustic-copy rules, the guitar rules, the planner, the window) is not
redone and none of its algorithms or thresholds changes. Its modes,
"Follow: Automatic / Session grid / A track", and their default preset
stay the default behaviour. What 5A adds:

- **M0, "Tempo and first entry"**: a stage that runs before the pipeline
  and reports the song's tempo (from the kick and snare, or given by the
  operator), the first entry, and a proposed tempo map; and tells the
  pipeline which tracks not to use (a guide at another tempo).
- **The Tick grid**: one more choice in the Follow list, selected by the
  operator, never chosen for him.
- report fields and window rows for both.

Which mode is for what:

| Mode | Best when |
|---|---|
| Follow: Automatic (the tightest track, usually the drums) or A track | the drummer, or one player, is the reference: a band that played together, a live take, anything with feel. Nothing is forced onto a ruler |
| Follow: Session grid | as built (5.4) |
| Follow: Tick grid (new, optional) | the tempo is known (a click, or the operator says it) and everything should sit on the grid: programmed or click-recorded productions, overdubs to tighten against the click |

Implementation constraints, binding on whoever builds 5A:

- New code in new files (for instance `synctracks/drum_roles.*`,
  `song_tempo.*`, `song_entry.*`, `tick_grid.*`, and their tests); the
  existing files get call sites only.
- Three hooks, no more: (1) the pipeline calls M0 first when asked
  (`--tempo-first`; the window always asks) and removes from its unit list
  the tracks M0 rejected or the operator excluded, exactly as `--tracks`
  already narrows it; with nothing rejected the pipeline's input, and so
  its output, is unchanged; (2) the mode switch that hands a unit to
  `tick_grid` instead of matching and fit; (3) the report writer appends
  5A.8's block when M0 ran.
- The Tick grid **calls** the existing detectors (4.1 to 4.3, 4.2c), the
  join planner and gate (7), the S-curve, the unit and group handling and
  the planner. It has its own piece rule (5A.6) and nothing else of its
  own.
- Every existing scenario (the S series and the guitar G series of the
  validation documents) must give the same report, byte for byte, with M0
  not asked for. The new scenarios are the T series.
- Order of work: A1 (M0 and the set-tempo action), then A2 (the Tick
  grid).

The owner's rules, which this section turns into numbers:

1. The first thing is the song's first entry on the tick.
2. The tempo is measured and set before anything is aligned.
3. The BPM is rhythm: it comes from the drums, kick and snare first.
4. The operator can say the BPM (type it, tap it, or count it).
5. A track with a wrong tempo (the guide track) is rejected, listed, never
   followed.
6. With the BPM set, every beat head within +-50 ms of its tick, early or
   late, is moved onto the tick; one already within 5 ms is not touched;
   one further out than 50 ms is not moved and is flagged as a re-record.

Real evidence behind 2, 3 and 5 (the owner's session, session tempo at the
untouched 120.0, the existing single-pass `sonora-analyze beat` per file):
guide track 159.67 bpm (confidence 0.53, 557 beats); mix 107.93 (0.30);
overheads 112.05 (0.31); kick 109.08 (0.12); snare 109.48 (0.19). The
drums agree on 109 to 112 and each alone is weak; the guide is confident
and wrong, at 1.43 times the kit, which is no musical ratio. A fusion that
weights by confidence and matches within 2 % (5.2) is led by the guide
here: 107.93 and 112.05 are 3.8 % apart and do not match each other. M0
does not alter 5.2; it measures the tempo its own way and keeps the guide
out of the pipeline's input.

Nothing in 5A was run. What is assumed is listed in 5A.9.

### 5A.1 Who may speak about the tempo

- **Excluded tracks.** The operator can exclude any track ("Exclude from
  analysis" per row; `--exclude ID,...`). An excluded track is not a tempo
  source, not a reference, not in the mix sums, not moved.
- **Guide and click tracks** are excluded by default when the name says so
  (a hint list, case-insensitive, whole words: `click`, `clique`, `guide`,
  `guia`, `metronome`, `metronomo`, `tick`) or when the track is
  *click-like*: its strong onsets are evenly spaced (interval MAD under
  0.5 % of the median) and alike (`A` within 3 dB). The row shows why and
  the operator may include it. A click-like track that is included is
  never a reference (following a click is the Tick grid, 5A.6); it may
  confirm the tempo (5A.3).
- **Drums.** A unit is a drum unit when `perc_u >= 0.6`. Each of its own
  strong onsets gets a role from the power rise per band it already has
  (4.2c's `p_i(b)`, 8 octave bands from 50 Hz):

      kick   when at least 60 % of the rise lies under 200 Hz
      snare  when transient, at least 60 % in 200 Hz to 6.4 kHz, with at least 15 % in each of 200-800 Hz and 1.6-6.4 kHz
      hat    when at least 60 % lies above 3.2 kHz
      tom    otherwise, when transient

  Roles are per onset, so one overhead track yields kicks, snares and
  hats. A track is "a kick track" when 60 % of its onsets are kicks; the
  names (`kick`, `bd`, `bmb`, `bumbo`; `snare`, `sn`, `cx`, `caixa`; `hh`,
  `hat`, `ch`; `tom`, `t1`..; `oh`, `over`) only break a tie between two
  roles within 10 points. Names are a hint, never the evidence.

### 5A.2 The drum rhythm and the nominal tempo

**One onset train.** All drum units' own onsets, merged: onsets of the
same role within 8 ms across tracks are one hit, at the earliest time (the
close mic) with the largest strength. The **backbone** is the kicks and
snares, weight 1 each. Hats and toms are **secondary**, weight 0.25: they
refine, and they stand in only when the backbone is missing (fewer than 16
kick-or-snare hits or fewer than 8 bars of them). With no drum unit at
all, the train is the own onsets of the four strongest rhythmic units
(5.1's ranking), and every confidence below takes a factor 0.6.

**Operator tempo, when given**, is the nominal tempo and detection is
skipped (5A.5). Otherwise:

**Coarse tempo from intervals**, not from a whole-spectrum flux. With the
trains as impulse trains smoothed by a 10 ms Gaussian, `a_X(tau)` the
normalised autocorrelation of train X and `x_KS(tau)` the normalised
correlation of kicks against snares `tau` later:

    score(P) = a_B(P) + a_B(2P) + 0.5 * a_B(P/2)                          B: backbone plus 0.25 * secondary
             + 0.5 * [ x_KS(P) + a_K(2P) + a_S(2P) ]                      when kicks and snares both exist

over beat periods `P` for 40 to 300 bpm, in 1 ms steps. The second line is
the backbeat: kick on 1 and 3, snare on 2 and 4 means a snare one beat
after a kick, and each of them every two beats. It is what tells the beat
from its half and its double when hats play sixteenths: the hats raise
`a_B` at every multiple alike, the backbeat only at the beat. The nominal
tempo is the best `P`. Between `P`, `2P` and `P/2` scoring within 10 %: the
session tempo if it was set and matches one; else the one with the largest
`x_KS(P)`; else the one in 70 to 140 bpm (a prior breaks ties only).

**Consensus, and who is rejected.** Every other source (each non-drum unit
among the eight strongest, and an included click-like track) is tested
against the nominal tempo `T*`, by its onsets, not by a tracker's number:

    R_u(T) = the concentration (5.3's R, sixteenths or triplets) of the unit's own strong onsets
             on the grid of tempo T with the unit's own best phase,
             taken as the median over windows of 8 bars (so slow drift does not blur it)
    T_u    = the unit's own best tempo: the coarse score above on its own onsets

    agrees     when  R_u(T*) >= 0.3
    disagrees  when  R_u(T*) < 0.3  and  R_u(T_u) >= 0.5  and  T_u is not T* times 1/2 or 2 within 3 %
    no rhythm  otherwise

A unit that **disagrees** follows another pulse. It is left alone, never a
reference, never a tempo source, and listed: "tempo disagrees with the
drums: 159.7 against 111.2". When `T_u / T*` is within 3 % of 2/3, 3/2,
3/4 or 4/3 the line adds the ratio (a part in another metre is not a
mistake, but it is still not followed). This is rule 5: the guide at 1.43
times fails `R_u(T*)` by construction, since its notes slide across the
kit's grid, and its confidence never enters.

With drums, the drums decide and the others only confirm: M0's `agree`
is the share of the tested units that agree. Without
drums the nominal tempo needs two units that agree with each other within
3 %, or it is reported as "not sure".

A unit that disagrees is removed from the pipeline's unit list (hook 1),
so the automatic reference of 5.4 can never pick it and nothing is aligned
to it; 5.4 itself is not touched.

### 5A.3 The exact tempo and the phase: the fine grid

The nominal tempo is rough (a tracker's median is good to a percent). The
exact one is the tempo whose grid the drum hits actually sit on. For a
period `P` and the hits `t_i` with weights `w_i` (backbone 1, secondary
0.25):

    R_m(P) = | sum_i w_i * exp(j * 2*pi * m * t_i / P) | / sum_i w_i       m = 1 beat, 2 eighth, 4 sixteenth
    S(P)   = ( R_1 + R_2 + 0.5 * R_4 ) / 2.5
    P^     = argmax S(P)  over +-4 % of the nominal (operator-given: +-2 %; tapped: +-3 %)
             in steps of min(0.01 bpm, 1.9 / D bpm), D the drums' span in seconds, then a parabola through the top three
    phase  = the angle of the beat-level sum at P^: beats at t0 + k * P^

This is a search for the frequency at which the hits line up, and its
sharpness grows with the length of the song: the peak is `60 / D` bpm
wide (0.33 at three minutes), and its top is found to

    sigma_bpm = bpm * sigma_t * sqrt(12 / N) / D

for `N` hits scattered by `sigma_t`: 0.001 bpm for 600 hits at 10 ms over
180 s; 0.014 bpm for 80 hits at 8 ms over 24 s. The owner's 0.05 bpm over
three minutes is met with a factor of fifty, on a click-recorded song.
A line fit like 5.3's is run on the beats of this grid as the cross-check: the
two must agree within three of their standard errors, or the confidence is
halved and both are reported. An included click-like track that agrees is the best witness there is: its
own fitted tempo replaces `P^` when the two are within 0.1 %.

**Rounding** (owner, 2026-12-01: the BPM can be rounded; M0's own rule,
beside 5.3's, which is left as built). Songs are recorded to clicks at round tempos,
so a round number is preferred, but only when it is true: a tempo wrong by
`e` bpm moves the last tick by `D * e / bpm` seconds, and the ticks must
stay where the playing is for the whole song. The candidates, in
order: the session tempo if the operator set it, the nearest integer, the
nearest half. For a candidate `B`, with its grid's phase fitted on the
first 8 bars from the downbeat (so the entry is on the tick, 5A.4):

    dev_B = the largest distance, over the song, between B's ticks and the fitted grid's beats
            (2 % trimmed; for one tempo against another this is D * |B - bpm| / bpm, reached at the end)

    take B  when  dev_B <= tolerance_ms          5 ms: a rounded grid must not by itself push a head out of "untouched"

The first candidate that passes is the tempo ("Tempo 110 bpm (rounded from
109.998)"). If none passes the fitted value stands, to two decimals, and
the window says what rounding would cost: "Tempo 109.97 bpm: a round 110
would be 49 ms out by the end". Over three minutes at 110 bpm the integer
passes only within 0.003 bpm of it: in practice, only a song that really
was recorded to that click. A typed operator tempo is used as typed and is
not rounded. Worked cases over 180 s: true 110.00 gives 110; true 109.97
gives 109.97 (110 drifts 49 ms); true 111.40 gives 111.40 (111 drifts
649 ms, 111.5 drifts 162 ms).

**Is one tempo true for the whole song?** `S(P^)` over the whole song,
against the same fit made in windows of 8 bars stepping 2 bars, each
searched within +-1.5 % of the window before it (`S_w`, `P_w`, phase kept
continuous: a whole number of beats between neighbouring windows):

    click     when 5.3's wander test passes on the windows' beats            one tempo; the grid is t0 + k * P^
    steady / variable otherwise (5.3)                                        no single tempo is true

A live drummer drifting by +-3 % has no single `P^`; the windows follow
him. A window with `S_w < 0.3` (a fill, a break) takes its beats from its
neighbours' line. **v1 still reports and sets one tempo** for such a song:
the median `P_w`, to one decimal, with its range and the drift ("about
110.4 bpm, live: 108.9 to 112.6; one tempo is up to 1.9 s out"). Its grid
is honest only near the entry, the Tick grid's fit test (5A.6) fails and
says so; the existing Follow: Automatic is the mode for such a song. A tempo map that follows
the windows (piecewise, re-anchored every 2 bars: the windows' beats
through `tempo_from_beats(..., follow)`, which exists) and the Tick grid
on it are v2; the windows are computed in v1 because the class and the
range need them.

**Beat 1.** The backbone gives the parity (which beats carry kicks, which
snares): the bar starts on a kick beat. Which of the kick beats is beat 1
comes from the entry (5A.4). If the entry's downbeat falls on a snare
beat, the downbeat confidence is halved and the report says "the entry
looks like a backbeat".

### 5A.4 The song's entry

**Per unit**, over its own onsets (not tails, not foreign, not excluded):
the unit's entry is its first strong onset `t` after which the unit stays:

    at least 4 own strong onsets in [t, t + 4 beats] (3 s when no tempo yet),
    or the unit's 50 ms RMS stays within 30 dB of its own 90th percentile for 60 % of [t, t + 4 s]

A stray hit, a cough, a cable click fail both and are reported as
"ignored before the entry". Hum or hiss has no onset.

**Count-in.** If a unit's first `k` onsets (`k` from 2 to 8) are evenly
spaced at the beat or two beats (within 6 %), each dying back to the floor
before the next, and are followed within two beats of the last by a jump
(twice the onsets per beat, or 6 dB of level), they are a count-in: sticks
or a click. They are reported ("count-in: 4 at 00:02.1"), they are not the
entry, and the first beat after them is beat 1 with full confidence.

**The song's entry** `T_e` is the earliest unit entry among units that
agree with the tempo (5A.2) or have no rhythm of their own but stay (a
pad, a vocal: an intro may be one instrument, and a solo guitar for eight
bars is the song's entry). The drums' entry is reported beside it when it
is later.

**Downbeat** `T_d`, in order:

1. after a count-in: the first beat after it;
2. an *arrival* within one bar after `T_e`: at least two more units enter
   within 60 ms of one grid beat, or the summed level jumps 6 dB there.
   Then `T_e` is a pickup of `round((T_d - T_e) / sixteenth)` sixteenths
   and `T_d` is beat 1;
3. otherwise `T_d` is the grid beat nearest `T_e`: the entry is beat 1.

A free intro: when the grid does not fit between `T_e` and the first
window with `S_w >= 0.3` and that is more than a bar, the intro is
reported as free ("free intro 00:04.5 to 00:21.0") and `T_d` is the first
kick beat of the pulse. The operator can move beat 1 by whole beats in the
window, and can set the entry at the playhead; both override.

    C_entry = min(1, m / 8) for a rhythmic entry, m = own strong onsets in the two bars after T_e within 30 ms of a grid sixteenth
            = 0.5 for an entry by staying only
    under 0.5: the window asks; nothing about the entry is applied until confirmed

**Where the tick goes.** `entry_anchor`:

- `fit` (default): the grid's phase is the fit's (5A.3; in a follow grid,
  the first windows'). The entry is then on the tick to within its own
  playing: the report says by how much ("the entry is 3.1 ms after the
  tick"), and the Tick grid (5A.6) moves it on.
- `exact`: the grid is shifted so the tick is on the entry's onset. One
  hit then sets the phase of the whole song; right when the entry is a
  count-in click or a programmed part.

### 5A.5 The operator's tempo

    window:  Tempo: ( Auto | BPM [ 110.00 ] | Tap | Count )          BPM 40.00 to 300.00, two decimals
    CLI:     --bpm N
             --tap f1,f2,...,fN                 session frames of the taps, at least 8
             --count-span START:END --count-beats N        frames; bpm = 60 * N * fs / (END - START)

- **BPM typed** is the nominal tempo.
- **Tap**: the intervals between consecutive taps; drop those beyond 25 %
  of their median; the tempo is 60 over the mean of the rest. At least 7
  intervals must remain, or the window says "tap again". A person taps to
  20 or 30 ms, so eight taps give about 1 %: the fine search is +-3 %.
- **Count**: exact arithmetic on the selection; the operator marks two
  points and says how many beats lie between (bars times the meter in the
  window).

With an operator tempo there is no detection: the fine grid (5A.3) runs in
its narrow range to find the phase, the drift and the class. Auto
detection still runs beside it, as a check only. The report and the window
say both:

    Tempo: 110.00 bpm (given by the operator); the drum rhythm fits 109.82

The grid uses **the operator's number**, with the fit's phase, unless the
operator ticks "use 109.82". It is never replaced silently. Warnings, each
with its suggestion:

    fit and given differ by more than max(3 * sigma_bpm, 0.05 bpm):   "the drums fit 109.82: use it?"
    no fit in the range (S under 0.3) and auto finds T_d:              "the drums play 109.8; you gave 120.0"
    T_d within 3 % of given times 1/2, 2, 2/3, 3/2, 3/4, 4/3:          "... did you mean 55.0 (half)?"

and the safety net is 5A.6's grid-fit test: on a wrong tempo the heads do
not gather round their ticks, and then nothing is applied.

### 5A.6 Follow: the Tick grid

The window's Follow list gains one entry: **Automatic | Session grid | A
track | Tick grid**. The first three are sections 5.4 and 6 as they stand,
with their presets, and Automatic stays the default. The Tick grid is the
owner's rule 6: an assistive mode the operator selects when the tempo is
known and everything should sit on the grid. It is never selected for him;
when the BPM was given or confirmed and the class is click, the window
only says that it is available. It needs M0's grid.

**Ticks.** The grid of 5A.3 with the phase of 5A.4, on the detector's time
base (it was fitted on onset peaks, so no offset is needed). `ticks`:
`beat` (default), `8`, `16`.

**Defaults** (owner, 2026-12-01; they replace an earlier 10 ms capture and
its optional wider pass): **capture 50 ms, tolerance 5 ms, snap 100 %.**
Everything within 50 ms of its tick, early or late, is put on the tick; a
head already within 5 ms is not touched; beyond 50 ms is a re-record
(5A.10: `capture_ms` and `rerecord_ms` are the same 50 here).

**Capture.** For each unit and each tick `g`, with `t` the onset's time
less the unit's constant lag (5A.10):

    w_g   = min( capture_ms, 0.45 * distance from g to the nearer neighbouring tick )
    candidates = the unit's own strong onsets with |t - g| <= w_g, each usable for one tick only
                 (an onset inside two windows belongs to the nearer tick)
    weight of a candidate = its strength, times 4 for a kick or a snare in a drum unit

    one candidate                        -> the head
    several: C the closest, S the heaviest
        C is S                           -> the head
        weight(S) >= 2 * weight(C)       -> S     (an accent with a grace or ghost note before it)
        |t_C - g| <= 0.5 * |t_S - g|     -> C     (two like notes, one clearly nearer)
        otherwise                        -> ambiguous: no head; nothing at this tick is moved
    none inside w_g, one within min(max_lag_ms, 0.45 * tick spacing)   -> a re-record head (5A.10)
    none at all                          -> no note at this tick

`0.45` of the tick spacing keeps two neighbouring windows apart, so a note
can never be pulled to the wrong tick. On beat ticks the limit never binds
under 270 bpm (0.45 of a beat is 100 ms at 270); on sixteenths it binds
above 135 bpm (at 140 bpm a sixteenth is 107 ms and the window is 48 ms).
Ticks whose window was reduced, and ambiguous ticks, are counted in the
report.

**Snap.** With `e = t - g`:

    |e| <= tolerance_ms (5)     within: wants 0, untouched
    otherwise (captured)        wants u = -e, all of it, as a real number; applied rounded to a frame,
                                so the head lands within half a frame of its tick

A within head, an ambiguous tick's notes and a re-record head each **start
their own piece with shift 0** (plus the constant lag): they stay exactly
where they are and are not dragged by the note before them. Onsets
between ticks are not targets: ghost notes and off-beat notes ride with
the piece they are in, keeping their distance from its head.

**Pieces.** No fit is needed. A cut is made before every head whose wanted
shift differs from the running piece's by more than 0.5 ms; each piece's
shift is its head's `u` (here the head alone decides: that is the owner's
rule). The shortest piece is half the tick spacing: two neighbouring beat
heads moved 50 ms towards each other are still 445 ms apart at 110 bpm.
`strength` scales the shifts at the end as in 6.4; its default here is
100 %. `keep_feel` moves the unit's ticks by its bias (the median `e` of
its heads) before the capture: heads snap to the unit's own pocket, and a
part played deliberately behind, a flam or a push is protected by it.

**Joins at these sizes.** Two neighbours can now differ by up to 100 ms
(one 50 ms early, the next 50 ms late). Section 7.2 holds as written: the
join needs `(o.start - p.end) - |D| - 3 ms >= 3 ms`, where `p` is the note
before the head. After a note a beat earlier there is room at any `D`.
After a sixteenth 136 ms earlier with a 20 ms attack there are about
110 ms: enough for `D` up to 100. At 140 bpm with sixteenths (107 ms)
there is not: the join is not made, the two pieces merge at the earlier
head's shift, and the later head is counted "not snapped: no room to cut"
(a kind of skipped join). When `D > 0`, up to 100 ms of the previous
note's tail is heard twice: on a sustained note that is a longer note, and
it is exactly what the gate of 7.6 measures; a fade is never longer than
7.3 allows (80 ms) nor than the room. Between regions, 8.2 is unchanged:
a gap that opens stays silent, an overlap trims the earlier region.

**Groups.** A drum group captures on its summed onsets with kicks and
snares preferred, and every mic moves with them (7.5, I2).

**Swing.** Beat ticks leave swing untouched. With `8` or `16` and swing
detected (6.5), the off-beat ticks are dropped with the warning.

**Never shred on a wrong grid.** With a 50 ms window, a wrong tempo still
finds some note near most ticks, so a count of captures proves nothing.
What a fitting grid has and a wrong one has not is that the heads' `e`
gather round one value. The rhythm test of 6.3, on the heads' `e` with
`W_i = w_g`:

    R_m >= min(0.8, max(0.35, sqrt(10 / n)))       else the unit is not applied:
                                                   "the grid does not fit this track"

and when the drums themselves fail it the whole pass says "the grid does
not fit the drums: check the tempo" and applies nothing. A tempo 0.5 % out
slides the heads through the whole window within twenty seconds: `R_m`
falls to that of chance. I10 in this mode is computed on the heads.

**The window** in this mode shows Tolerance 5 ms, Capture 50 ms, Snap
100 %, with all three in the Advanced fold beside "Max offset". The
presets Tight, Natural and Loose belong to the three existing modes,
where they set the tolerance and the strength against a played reference
exactly as today; they are not shown for the Tick grid.

    Beat heads: 312 ticks, 241 snapped, 52 within 5 ms (untouched), 12 ambiguous, 7 beyond 50 ms (re-record)

### 5A.7 The action, and the order of Apply

Apply does, in this order, from one click:

    step 0   the tempo map (when its box is ticked)
    step 1   the Compound "Sync Tracks" (the per-track edits)

**Step 0 keeps the audio where it is and brings the grid to it** (the
lead's option b, the default and the only one in v1): the session tempo
becomes the measured or given BPM, and the map is placed so that `T_d` is
a bar line. That is `tempo_from_beats` as it exists, fed the grid's beats
from `T_d` on: `constant` for the click class, `follow` otherwise; its
lead-in entry at frame 0 makes `T_d` start a bar. No region, marker,
automation point or selection moves: they are all in frames
(`model::Marker::position` is frames). Moving every track rigidly instead
(option a) would have to move markers, automation, loop and punch points
and MIDI with it in one step, to change nothing audible; it is v2, as
"Move the song to bar N".

The box is ticked by default when the session tempo is the untouched
default or already agrees; when the operator had set another tempo it is
offered unticked ("the session says 96.0, measured 110.2"). When the
session has MIDI or other content placed in musical time, the box is
unticked with "changing the tempo moves the MIDI against the audio"
(what exactly is anchored in ticks is not verified here, 5A.9).

**Undo.** `SetSettings` is not undoable (operations.h), and ADR-0353 kept
the tempo out of the undo step for that reason. v1: step 0 is applied
first and is not in the undo step; the window keeps the map it replaced,
says "Tempo set to 110.2 (was 120.0). Undo restores the edits, not the
tempo", and offers "Restore the previous tempo". v1.1, asked of the
contract's owner: an undoable `SetTempoMap` operation as member 0 of the
same Compound, so that one Undo restores both. That is a protocol change
and is not this document's to make.

### 5A.10 How far a correction may go (owner, 2026-12-01)

Two different faults, two limits.

Scope: these limits are the Tick grid's. The three existing modes keep
`max_lag_ms` at the 60 they were built and validated with, and their
scenarios run at 60; the window's Advanced fold shows "Max offset: 20-120
ms" for whichever mode is selected. (The owner asked for 120 as the
default and, later the same day, for no change to what already passes.
Taken here: 120 in the new mode, 60 where it was. Raising the existing
modes to 120 is one setting, and waits on the owner's word because S20b's
expected result changes with it.) Re-record flags likewise: in the
existing modes nothing changes in v1.

**A whole track late by a constant** is recording latency, not playing. It
is corrected rigidly, as one shift of the whole unit, up to `max_lag_ms`,
**120** in this mode (range 20 to 120; `--max-lag`). The constant lag `l0` is 6.2's
coarse lag. Beyond the span the unit is refused: "about 130 ms off as a
whole: move it by hand, then run again" (6.2, rule 2). Reported: "constant
lag -83 ms (latency), then per-note within 50 ms".

**A note off by itself** is playing. The pass works on errors up to
`rerecord_ms`, default **50** (the owner: 30 to 50 ms is what Sync Tracks
is for; more is a re-record). With `e_i` the note's deviation after the
constant lag is removed:

    |e_i| <= rerecord_ms    corrected as the mode and preset say
    |e_i| >  rerecord_ms    not moved; wants 0; starts its own piece so no neighbour's shift drags it;
                            does not enter any piece's shift; listed as a re-record candidate with its bar|beat and time

    unit: more than half of its matched notes (Tick grid: of its heads) beyond rerecord_ms
          ->  "too loose: re-record", left alone entirely, the constant lag included

So a piece's shift is `-l0 + (its own correction)`, and in this mode I8
reads `|d_k + l0| <= rerecord_ms` with `|l0| <= max_lag_ms`. The presets
of the existing modes are unchanged.

Consequences of the wider span, checked:

- **Aliases.** At 110 bpm a sixteenth is 136 ms, so a unit of sixteenths
  85 ms late also fits at 51 ms early, and both are now inside the span.
  In the Tick grid the constant lag is found against the **beat ticks**
  (6.2's correlation and rules, called as they are, with the tick train as
  the target and the unit's onsets weighted by strength, kicks and snares
  times 4). Beat ticks repeat every 545 ms: no alias of the grid lies
  inside +-120 ms at any tempo under 250 bpm, and what marks the beat in
  the unit (an accent, a rest, a syncopation) scores the true lag above
  the unit's own sixteenth aliases. Only a part with no accent at all
  leaves 85 late and 51 early equal; then 6.2's rule 4 takes the smaller
  move at confidence 0.75 and the report names the other ("could also be
  85 ms late"): for such a part the two are the same audio. Should the
  existing modes be raised to 120, the same holds there against a
  reference whose kicks and snares mark the beat; S20a to S20c would have
  to be re-derived first.
- **Cost.** The coarse search covers +-2 * max_lag: 360 lags of the onset
  envelopes (225,000 values for five minutes), 81 million multiply-adds a
  unit, about 3 billion for 40: a second or two against a budget of three
  minutes (estimated, not timed).
- **Order of the windows.** The song's tempo and entry first (5A.2 to
  5A.4); then the constant lag (up to 120 ms, one number per unit or per
  region, rigid); then the per-note work on what is left: the capture
  window of +-50 ms around each tick, or the pairing of 6.2. The acoustic-copy
  search of 4.2c stays at +-12 ms on the raw deltas, before the lag is
  removed: a bleed's delay is a path in the room, not a latency.
- **Bleed.** Section 8.6 kept the span at 60 ms because moving a track
  leaves its bleed in other mics behind. A track with a constant latency
  was overdubbed, so it has no bleed elsewhere; and the per-note limit, 50
  ms, is under the old 60. The concern is met, not dropped.

The run's summary line:

    Tracks: 9 fixed, 2 left alone, 1 re-record (Guit R: 61 % of notes beyond 50 ms after a -83 ms latency)

and the preview shows a "Re-record" status on the track's row, the count
of re-record notes on rows that are otherwise fixed, and their list.

### 5A.8 What the report and the window carry

    tempo:      bpm, sigma_bpm, class, source ("drums", "units", "operator: typed | tap | count"), fit_bpm,
                session_bpm, session_set, range (follow grid), agree
    sources[]:  unit, role, bpm, verdict (agrees | disagrees | no rhythm | excluded | click-like), ratio, reason
    drums:      tracks with their roles, kicks, snares, secondary hits used
    entry:      frame, unit, tracks, confidence, kind (downbeat | pickup), pickup_sixteenths,
                count_in {clicks, first, period}, downbeat, downbeat_from (count-in | arrival | entry | operator),
                free_intro {from, to}, ignored_before[], offset_to_tick
    map:        the entries step 0 would write, and whether its box is ticked
    per unit:   constant_lag, status (fixed | left alone | re-record), rerecord[] {frame, bar, beat, off_ms},
                rerecord_share; Tick grid: ticks, snapped, within, ambiguous, rerecord, none, reduced_windows, skipped_joins
    run:        fixed, left_alone, rerecord (counts), and the summary line of 5A.10

    Song entry: 00:04.5 on Kick; tempo 110.2 bpm (set from 120.0)
    Tempo: 110.00 bpm (given by the operator); the drum rhythm fits 109.82
    Guia: left alone: tempo disagrees with the drums: 159.7 against 111.2      [ ] Exclude from analysis
    Beat heads: 312 ticks, 241 snapped, 52 within 5 ms (untouched), 12 ambiguous, 7 beyond 50 ms (re-record)

These are a new block of the report, written only when M0 ran, under the
next schema number; a report without it is unchanged.

### 5A.9 Stage, and what is assumed

v1: 5A.1 (exclusion, guide and click-like, roles), 5A.2, 5A.3 with the
windows and the rounding rule, one tempo even for a live song, 5A.4 (rules
1 to 3; the free intro reported, not acted on), 5A.5, 5A.6 with beat ticks
(8 and 16 offered), capture 50 and tolerance 5, 5A.7 step 0 by the existing tempo path, 5A.8, 5A.10.
v1.1: undoable tempo; the lead-in written as a
partial bar so a pickup sits on the song's own grid. v2: the tempo map
that follows a live drummer and the Tick grid on it; moving the song
rigidly; beat 1 from more than parity; swung off-beat ticks.

Assumed, with what settles each:

| # | Assumption | Measurement |
|---|---|---|
| M-J | The band rule separates kick, snare and hat on real close mics and on overheads | the owner's session: roles per track against the names (BMB, CX, T1.., CH, OVERS) |
| M-K | The fused drum train resolves the owner's song where single passes gave 109 to 112 at confidence under 0.31 | run 5A.2 and 5A.3 on that session; `S(P^)`, the windows' range, the class |
| M-L | Windows of 8 bars follow a +-3 % drift without losing the beat count | validation E13; then the owner's session by ear against the follow grid's click |
| M-M | What moves when the tempo map changes (MIDI, tick-anchored items) | read `musical_map.h` and the MIDI spec; a test that changes the map with a MIDI region present |
| M-N | Snapping heads by up to 50 ms gives joins that pass the gate on real bass and guitar | the join census of validation section 6 on the owner's session, by size of `D` |

## 18. Phase 2: drum alignment on a windowed tempo

Design only, written 2026-12-01 on the owner's request. **Not v1.** It
comes after the v1 package and the real-session guitar test, and nothing
here changes v1: in v1 the reference (the kick and snare) is never moved.
Phase 2 adds one thing the owner asked for: align the drums themselves to
their measured tempo, "even if the BPM is cut into windows in case the
drummer speeds up or slows down", and at the least so that no kick is run
over (*bumbo atropelado*).

Nothing here was run. What it rests on is listed in 18.9, with the
measurements to take on the owner's session first.

From the parked ideas (section 17) Phase 2 takes three and leaves the
rest parked: the drum roles per onset (5A.1), the fit of a grid to the
drum hits (5A.3), and writing the tempo map through the existing path
(5A.7 step 0). It does not take the operator's BPM, tap or count, the
rounding rule, the first-entry stage as such, or the Tick grid for other
tracks.

### 18.1 The kit

The kit is one unit for everything below: its tracks get the same cuts
and shifts, so the mics keep their phase (7.5, I2).

- Members: the tracks whose onsets are drums by role (5A.1: kick, snare,
  tom, hat, by the band of the rise; names such as BMB, CX, T1, CH, OVERS
  only break ties), plus every track that is the same source as one of
  them (8.6's test: duplicates and parallel copies), plus what the
  operator adds. A printed effect of a drum (a snare reverb return) has
  no attacks to be recognised by: the window lists the kit and the
  operator ticks it in. A track left out of the kit by mistake would be
  cut differently from its drum, which is the one way this phase can
  damage a mix, so the kit list is shown before anything is planned and
  nothing is applied to the kit until it is confirmed.
- The **backbone**: kicks and snares, merged across mics (hits of one
  role within 8 ms are one hit, at the earliest time). Hits under a
  quarter of the local top level (`A_i < 0.25 * A_top`, 4.2c) are ghost
  notes: they are kept as onsets and never used as beat evidence. Toms
  and hats are secondary (weight 0.25) and stand in only where the
  backbone is silent for more than two bars.

### 18.2 The beats the drummer played

1. A rough local pulse: 5A.3's fit `S(P)` on the backbone in windows of 8
   bars stepping 2 bars, each searched within +-3 % of the one before, the
   beat count kept whole between windows. This only has to be good enough
   to say which hit belongs to which beat.
2. For each beat `k`: `y_k` = the weighted median time of the backbone
   hits within `min(50 ms, 0.2 beat)` of the rough beat, weight the hit's
   strength; no hit, no `y_k` (weight 0). A fill's extra hits fall on
   other sixteenths and are simply not near the beat; in a double-kick
   passage the kicks on the beats are used and the ones between are not.
3. The beat scatter, free of any tempo model:
   `s = 1.4826 * MAD(y_(k+1) - 2*y_k + y_(k-1)) / sqrt(6)` over
   consecutive triples (a second difference removes any locally constant
   tempo; its variance is six times one beat's).

### 18.3 Windows: a piecewise-constant tempo

One tempo per window, as few windows as the playing allows.

    a window = a run of whole bars, at least 2 bars; knots only on bar lines
    cost of a window = the weighted residual sum of squares of the best straight line through its (k, y_k),
                       with Huber's loss at 2.5 * s     (prefix sums: O(1) a window)
    total = sum of the windows' costs + gamma * (number of windows - 1)
    gamma = 4 * s^2 * ln(M)                             M = number of beats with a y_k

minimised exactly by dynamic programming over the bar lines (as 6.6:
`O(bars^2)`, a few thousand steps). `gamma` is the usual price of two more
parameters (a slope and an offset) at `2 ln M` each: a second window must
explain more than chance does.

What that does, for scatter `s` = 10 ms at 110 bpm:

- a steady drummer: splitting gains about `2 * s^2`, far under `gamma`
  (2,560 ms^2 for 600 beats): **one window**, however loose each hit;
- a change of 1 % between two stretches of 4 bars each bends the path by
  about 21 ms at the knot and gains roughly 2,900 ms^2: just found. Smaller or
  shorter changes are left in one window: they are inside what the
  scatter can hide;
- a drummer who speeds up 3 % over 16 bars is a curve; constant windows
  approximate it, and the price settles on about four windows of four
  bars (the residual of the curve against `K` windows falls as `1/K^2`:
  131 ms for one, 8 ms for four).
  *Corrected 2026-12-07:* measured, the price settles on 3-4 windows and a
  worst grid error of 15-18 ms; inside a 4-bar ramp window the leftover
  curve is under the scatter. ADR-0353 "Window price" adds a second pass:
  runs of >= 3 monotone windows are re-cut at a quarter of the price.

Then the **grid**, continuous: with the knots fixed, fit one continuous
piecewise-linear function `g(k)` (unknowns: its value at each knot;
weighted least squares with the same Huber loss; a tridiagonal system).
So each window's phase is fitted to its own hits and the grid has no jump
where windows meet: the last beat of one window is the first of the next.
Sixteenths are interpolated inside each beat.

    window j:  bars a_j to b_j,  P_j = slope of g,  bpm_j = 60 * fs / P_j
               confidence_j = min(1, hits_j / 16) * R_j      R_j: the concentration (5.3) of its backbone hits on g
    report:    "bars 1-24: 109.8 bpm, bars 25-40: 111.6 bpm"

Windows with `confidence < 0.5` (a break, a drum solo out of time) are
reported and not used: no hit inside them is moved.

Bar 1: the first backbone hit after which the kit keeps playing (5A.4's
"stays" rule; a count-in of sticks before it is not it). The operator can
move it by whole beats. It only decides where bars, and so knots, fall.

### 18.3b The live path's drum scan and level 2 (owner, lvl2)

On the live path (no click, live_tempo.h) the same window programme runs
on the kit's beat heads before anything else, with the kit list, the
windowed tempo and each drum's distance from the fitted line (median, MAD,
hits beyond 5 / 15 / 30 ms). The other units then align to the heads and
to the kit's real hits at the eighths and sixteenths, each window centred
by a local lag (4 bars, hop 2). Rules and constants: ADR-0353, amendment
"Live path level 2"; code `live_kit.cpp`, `live_level2.cpp`.

### 18.4 The tempo map (opt-in)

The windows can be written to the session's tempo map, so that the click
and the ruler follow the performance: one entry `{at, bpm, meter}` per
window at its first bar line, and the existing lead-in entry at frame 0
so that bar 1 is a bar line (`tempo_from_beats` already builds exactly
this from beats; it is fed `g`'s beats and merges equal neighbours).

- It is a checkbox, off by default: "Write the tempo map (4 windows)".
- When it is on, the targets of 18.5 are the beat positions **of the map
  that will be written**, computed by `musical_map` from the entries, not
  `g` itself: an entry's `bpm` is a 32-bit float and its `at` a whole
  frame, and the ruler and the audio must agree to the frame.
- `SetSettings` is not undoable. As in v1's "Set session tempo", the map
  is its own step, before the audio edits, outside their undo step; the
  window keeps the map it replaced and offers "Restore the previous
  tempo". An undoable tempo operation would put it in the same step; that
  is a protocol change for the contract's owner, not part of this design.
- Content placed in musical time (MIDI) moves against the audio when the
  map changes: the box warns when the session has any (unverified what
  exactly is anchored, 18.9).

### 18.5 Aligning the kit: as little as needed

For every backbone hit, against the grid position it belongs to (the
nearest beat; the nearest sixteenth for a hit between beats), after the
kit's constant lag is removed (none is expected: the kit defined the
grid):

    e = hit - g            scanned within min(scan_ms 50, 0.45 * spacing of the positions) as 6.8

The owner's principle is that the drums are **minimally** aligned: take
out what is audibly wrong and leave the drummer's feel. Three presets for
the kit; the default is the first:

| Kit preset | Which hits move | To where |
|---|---|---|
| **Minimal** (default) | a hit in a run-over (18.6), and a hit that is far outside the drummer's own scatter: `|e| > max(15 ms, 2.5 * s_j)`, `s_j` the scatter in its window | to the edge of "in time": `e' = sign(e) * tolerance` (5 ms). The smallest move that makes the hit right, by the owner's own definition of right |
| Natural | every hit with `|e| > tolerance` | 80 % of the way to the grid |
| Tight | every hit with `|e| > tolerance` | onto the grid |

With scatter of 10 ms, Minimal moves about one hit in eighty (2.5 sigma)
and the run-overs; Natural and
Tight move most of them, which is straightening the feel and is therefore
never the default.

Everything else is the pipeline as built: the kit's pieces are cut before
the moved heads and before the next unmoved head (so a moved hit does not
drag its neighbours), hats, ghost notes and cymbals between heads ride
with their piece, joins are section 7 pooled over every kit mic, gated,
S-curve. `strength` and the split and merge rules of 6.6 apply as they
are; the fit's input is each backbone hit's wanted shift from the table.

A plan is checked before it is offered: with the planned shifts, no pair
of kick hits may be closer than before unless both end within the
tolerance of the grid, and no new run-over (18.6) may appear. A move that
would cause one is dropped and reported.

### 18.6 The run-over kick

Measured on the merged kick hits, with `I` the time between two
consecutive kicks and `G` the time between the grid positions they belong
to (a sixteenth apart in a double-kick passage, a beat or more otherwise):

    rushed pair      I < G - max(15 ms, 0.12 * G)          the second kick comes much too soon
    on the body      the second kick is not `transient` on the kick's close mic (4.3):
                     the level in the 20 ms before it is over 0.35 of the level after, i.e. it lands on the first kick's ring
    on the snare     a kick and a snare that belong to different grid positions less than 30 ms apart,
                     or to the same position more than 15 ms apart (a split unison)

    run-over = rushed pair, or on the snare;   "on the body" is reported with it as the severity

A fast double-kick roll is not a run-over: its `G` is a sixteenth and its
kicks are that far apart.

**Resolving it.** The hit further from its grid position is moved by the
Minimal rule (both, if both are out), which restores the interval to
within the tolerance of `G`. How the audio copes is section 7.2 as it
stands, and it is why nothing can clip or double:

- the kit's tracks are one timeline each: pieces never overlap, so two
  kick bodies are never summed;
- moving the second kick later (`D > 0`) repeats up to `D` of the first
  kick's tail before it: the join lies after the first kick's `end` and
  before the second's `start`, so no attack is heard twice and none is
  cut;
- moving a kick earlier truncates the tail before it with the S-curve.

When there is no room (the second attack begins within 6 ms of the first
one's `end`, so no join fits), sliding cannot separate them: the pair is
reported, "run-over at bar 12, beat 3: too close to separate", with its
time, and left. That is a re-take or a sample, and the pass says so
rather than produce a flam.

### 18.7 Then the others follow the new heads

In v1 the reference's heads do not move. With "Align drums" on, the order
is: (1) the kit: windows, grid, plan (18.1 to 18.6); (2) the kit's heads
at their **new** positions, by arithmetic on the onsets
(`t' = t + d(t)` with the kit's planned shifts; nothing is rendered or
detected again); (3) the existing pipeline, unchanged, for every other
unit against those moved heads. The hook is one transform of the target
list.

Apply is one Compound, "Sync Tracks", holding the kit's
`SetPlaylistRegions` members and the others': **one undo step for all the
audio**, as now. The tempo map, when asked for, is its separate step
before it (18.4). I6 changes accordingly: with "Align drums" on the kit
is edited; with it off, v1's rule holds.

### 18.8 Window and report

Window, all off or empty until Phase 2 is switched on:

- "Align drums" (off by default), with the kit preset beside it (Minimal,
  Natural, Tight);
- the kit list (tracks and their roles, ticked or not), to confirm;
- the windows table: bars, bpm, confidence, hits; and the line "one tempo
  fits: 110.2 bpm" when there is one window;
- "Write the tempo map (N windows)" (off by default);
- run-overs: bar, beat, kind, "fixed" or "too close", each a jump to the
  place.

Report (a new block, written only when Phase 2 ran):

    drums:    tracks[] {id, role, in_kit, linked_to}, backbone_hits, ghost_hits, scatter_ms
    windows[] {from_bar, to_bar, from_frame, to_frame, bpm, confidence, hits}
    beats[]   the grid's beat frames (the map's own when the map is written)
    kit:      preset, hits_moved, hits_total, largest_shift_ms, skipped_joins, worst join figures
    runovers[] {frame, bar, beat, kind, on_body, interval_ms, grid_ms, outcome}
    tempo_map: the entries proposed, and whether written

### 18.9 Stages, risks, and what to measure first

| Stage | Deliverable |
|---|---|
| P2-a (first) | **measurement only**: roles, backbone, beats, windows, the run-over list, in the report and the window. No edit, no map. It is what shows on the owner's session whether the rest is worth building, and it cannot harm anything |
| P2-b | the tempo map write-back (opt-in) |
| P2-c | kit alignment, Minimal only, with the others following the moved heads |
| P2-d | Natural and Tight for the kit |

Risks, each with the default taken:

| Risk | Default |
|---|---|
| A kit track left out of the kit (a duplicate, a reverb return) is cut differently and combs | the kit list is confirmed by the operator; same-source tracks are linked automatically; nothing applied before confirmation |
| Cymbals ring through every cut in the overheads; repeating or dropping up to 50 ms of wash may be heard as a chop | Minimal moves few hits; every join is gated on every mic (7.6); the listening protocol decides whether Natural and Tight ship for kits with open cymbals |
| The windows over-split on a fill or a sloppy bar | Huber loss, ghost notes excluded, at least 2 bars, the price `gamma`; D1 and D6 assert it |
| A slow curve is cut into steps, and a step is a small tempo jump at a knot | the grid is continuous in position; the jump is in tempo only (about 0.75 % a window for 3 % over 16 bars). A ramp per window is the later refinement if it is heard in the click |
| Bleed: the bass or guitars in the kit mics move with the kit | bounded by 50 ms, usually far less in Minimal; the others then follow the same heads, so the bleed and its source move nearly together |
| Bar 1 or the meter is wrong, so knots fall mid-bar | knots are then a beat or two off a bar line, which costs fit quality only slightly; the operator can shift bar 1 |

To measure on the owner's session before P2-a is trusted. The stems are in
`/mnt/dados/sonora-test-stems/uofend` (its `manifest.json`, read for
this: 48 kHz; kit tracks BMB with two duplicates, CX with one duplicate
and CXVerb, T1 to T3, CH, OVERS in stereo; the manifest's own group
`kit_bass_guide` also holds the basses, the guide and the mix, so it
cannot serve as the kit). The earlier single-pass beat runs gave 109 to
112 bpm at confidence 0.12 to 0.31.

| # | Measure | Why |
|---|---|---|
| P-1 | roles per track against the names; onset similarity of BMB and CX with their duplicates; what the test says of CXVerb | 18.1: is the kit found without help, and which tracks need the operator |
| P-2 | the backbone: hits, ghost share, the histogram of intervals between consecutive beats' `y_k`, the scatter `s` | is the kick and snare evidence as strong as assumed where single passes were weak |
| P-3 | the local tempo per 4 bars over the song; the windows at the stated `gamma`, and at half and double it | how much this drummer drifts, and whether the window count is stable against the price |
| P-4 | the residuals of the backbone against the windowed grid: the shares beyond 5, 15 and 50 ms | how many hits each preset would move |
| P-5 | the run-over candidates by kind, with times; ten of them listened to by the owner | whether the definition matches what he calls a run-over kick |
| P-6 | a dry-run plan at Minimal: the joins' gate figures per mic, OVERS above all | whether cuts through cymbal wash pass |
