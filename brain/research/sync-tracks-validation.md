# Sync Tracks: validation

2026-12-01. Companion of `brain/research/sync-tracks-algorithm.md` ("the
design"; section numbers such as 6.6 or I3 refer to it). For plan
`planning/plans/session-sync-tracks.md` section 7 and ADR-0353.

What this gives the implementer and the tester: synthetic generators with
known truth (section 2), the metrics (3), a test for each invariant (4),
the scenarios with the thresholds the tests assert (5), and a protocol for
real recordings and listening, to run later (6).

(Revised twice on 2026-12-01 after measured runs: the guitar addendum's
section 00 says which G scenarios v1.1 asserts, 00.7; section 0.8 how they
are scored.)
Guitars have their own generator (`gtr`), scenarios G0 to G11 and a
real-recording request in `brain/research/sync-tracks-guitar.md` ("the
guitar addendum"), section 8; the changes it makes to this document are
marked here with its name.

Nothing here was run. The thresholds are design targets derived from the
method's resolution (hop 1.33 ms, parabola, whole-frame shifts). If the
implementation cannot meet one, that is a finding to report with the
measured figure; a threshold is not loosened to get green
(`.claude/rules/gates-and-checks.md`).

## 1. Principles

- **Known truth.** Every generated note has a nominal time and a deviation
  that the test put there. The test asserts what the pass recovered against
  that, never against a stored output of an earlier run.
- **No wall clock in an assertion** (`.claude/rules/testing-and-flakes.md`).
  Times are printed for the performance cases, never compared.
- **The same on every platform.** The nightly's MSVC job runs these. Use one
  integer generator (SplitMix64) and derive uniform and normal values from
  it by hand (Box-Muller); `std::normal_distribution` and friends give
  different sequences on different standard libraries. Every scenario names
  its seed.
- **Short.** 16 to 24 s of audio per scenario at 48 kHz (the beat pass needs
  4 s; 8 bars at 120 bpm is 16 s, 12 bars 24 s: the first draft's "32 bars"
  was an arithmetic slip, and S3 was redesigned to fit). The whole `analyze_synctracks_*` set
  stays under 60 s in Release with `SONORA_DSP_QUICK=1`; split the suites by
  behaviour (offsets, fit, joins, groups, tempo, invariants), one file each.
- **Residuals come from the truth.** A note's residual is arithmetic on
  what the test put in, never the analyser's own reading:
  `r_i = dev_i + d_piece(i) + c_i`. `dev_i` is the note's true deviation,
  `d_piece(i)` the applied shift of the piece holding it, and `c_i` the
  control term: the delta the pass reports for the same note in the
  control run (same signals, same seed, every deviation 0). `c_i` is how
  the detector reads that note against its target when nothing is wrong,
  so the pass leaves `-c_i` behind by design. Two different losses, two bounds
  (separated 2026-12-01; the first wording lumped them under 5 %):
  - *eligible* notes are those matched in the control. A note the pass
    cannot find or pair when nothing is wrong is a detection matter, not
    an effect of the correction: eligible notes must be at least 90 % of
    all notes (the same 0.9 the matched share must reach);
  - *excluded* notes are eligible notes unmatched in the run. They are the
    ones a test could hide behind: at most 5 % **of the eligible notes**.
  Both shares are printed with the notes' times. The bounds are the ones
  in the tables: a control never has bounds of its own.
- **Ratios come from the truth too.** Wherever a scenario asserts
  `dev_after <= x * dev_before`, both are the test's own figures: the
  unweighted root mean square over the eligible, not excluded notes of
  `r_i` (after) and of `dev_i + c_i` (before). Not the report's `dev`:
  that is the pass's opinion, weighted its own way, and is checked
  separately against these (within 25 %, I10's test).
- **Free notes, and dense material.** A piece cannot be shorter than
  `L_min` (0.75 beat), so two notes closer than that share one shift and
  cannot both be put right. A note is *free* when it is at least `L_min`
  from both neighbours (by the truth's nominal times). Two kinds of
  scenario follow, and a scenario is one or the other, never "free notes
  if there are any":
  - *sparse* (S6, S7 to S10): per-note bounds on free notes; the generator
    must give at least 60 % free notes (asserted), and all notes together
    satisfy `dev_after <= 0.6 * dev_before`.
  - *dense* (S6b, S26, S27): no note is free, so the deviations come from
    `human(sd_beat, sd_note)` and the bounds are on **all matched notes**,
    derived from the mechanics. A piece of about a beat removes the shared
    part; what is left of a note is its own `sd_note` part against its
    piece's weighted median, at worst against one other note:
    sd `sqrt(2) * sd_note`. Hence

        median |r| <= sd_note            (0.674 * sqrt(2) = 0.95)
        90 % of |r| <= 2.4 * sd_note     (1.645 * sqrt(2) = 2.33)
        dev_after <= 0.45 * dev_before   (expected sqrt(2) * sd_note / sqrt(sd_beat^2 + sd_note^2), 0.33 to 0.34 for the defaults; the rest is room for a skipped join)

    Independent per-note jitter on dense notes is a different question (can
    one shift fix notes that err independently: no), asked once, in S6c.
- **Truth on whole frames.** Offsets and deviations are whole frames (one
  frame is 0.02 ms), so a generator never has to interpolate.
- **Like with like.** The detector times a click and a bass note differently
  (design 3.1). A scenario that mixes materials first runs its *control*
  (same signals, no deviation) and measures recovery relative to the
  control, **note by note**: against a kit the difference is not one
  constant, since a note matched to the kick and one matched to the hat
  differ (5.8 ms in the first measured run). Design 4.2b (M12) removes
  that difference at its cause; the control table below is its acceptance,
  and once it passes the per-note control should change no result by more
  than 1.5 ms.

## 2. Generators

All take `fs`, a seed, and a list of notes `{time, deviation, level, pitch}`
and return mono float. Levels peak near -6 dBFS.

| Name | Signal | Properties used |
|---|---|---|
| `click` | one cycle of a 2 kHz sine under a 0.5 ms raised-cosine rise and a 5 ms exponential decay | the sharpest attack; resolution tests |
| `burst` | drum-like: white noise through a decay of 30 to 120 ms (`tau` per note), rise 1 ms; optional 60 Hz sine with a pitch drop for a kick; level varied +-6 dB by the seed | percussive, realistic strength spread |
| `bass` | harmonics 1 to 8 of f0 (41 to 110 Hz, from a scale), amplitudes 1/h, harmonic h detuned by `0.0003 * h^2`; rise 8 ms raised cosine, decay `tau` 1.2 s; each note rings until 30 ms after the next one starts; a 4 ms high-passed noise pluck at -20 dB (switchable) | **no quiet frame**: the level never falls 20 dB below the peak; note changes are spectral |
| `guitar` | three-note power chord (f0 82 to 196 Hz, harmonics to 5 kHz) through `tanh(8x)`, plus pink noise at -40 dB; chords crossfade into each other over 3 ms at **constant level**; a 2 ms pick click (switchable) | sustained and saturated: an energy detector sees nothing; the join must cope with dense harmonics. **Not a guitar** (2026-12-01): no instrument changes chord at constant level with no attack; it is kept as the adversarial "organ" of G10, G11 and S28 |
| `gtr`, `gtr_di`, `amp` | the guitar (guitar addendum 8.1): six Karplus-Strong strings with pick damping and pick noise, strums with a spread, hammer-ons, slides, bends, vibrato, mutes and rests; hum and hiss before the amplifier; an amplifier of two saturating stages and a cabinet, at three gains, with optional latency and gate; second takes by seed. Its own properties are asserted (GG1 to GG6). Corrected after the first measured run (guitar addendum 0.7): the pick stops the string, idle noise is 25 to 40 dB under the playing, the gate sits before the amplifier, compression is asserted instead of the crest factor | attacks under compression, ringing chords, slurred notes, entrances and exits, doubles, DI with amplifier |
| `pad` | six slowly detuning sines with a 2 s swell | must be left alone |
| `poisson` | bursts at random times, mean 3 per second | must be left alone |

Modifiers, applied to a note list or a signal:

| Name | Effect |
|---|---|
| `offset(d)` | every note late by `d` frames |
| `piecewise(d1@t1, d2@t2, ...)` | the offset changes at given notes |
| `jitter(sd, max)` | each note's deviation drawn from N(0, sd), cut at +-max |
| `bias(b)` | every deviation plus `b` |
| `drift(a, b)` | tempo ramps linearly from `a` to `b` bpm |
| `walk(pct)` | tempo random walk, per-beat step sd `pct` |
| `step(bpm@bar)` | tempo changes at a bar |
| `swing(r)` | off-beat eighths at fraction `r` of the beat |
| `human(sd_beat, sd_note)` | how a part is really late or early: every note inside one beat (the on-beat note and all that follow it before the next beat, on every instrument of the unit) shares one deviation N(0, sd_beat), independent from beat to beat (no accumulation), and each note adds its own N(0, sd_note). Default 8 ms and 3 ms. Limbs flam by a few ms, never by 30 |
| `noise(snr)` | white noise added at the given SNR |
| `bleed(other, db, delay)` | another signal mixed in at `db`, delayed |
| `mic(delay, gain, invert)` | a member of a group: the same source delayed, scaled, optionally inverted |
| `regions(...)` | splits a signal into regions with gaps, butt joins or crossfades, for the planner tests |

Rhythm patterns for the note lists: `eighths`, `sixteenths`, `kit` (kick on
1 and 3, snare on 2 and 4, hat on eighths, as three bursts with different
`tau`), `bassline` (one or two notes per beat with some syncopated
sixteenths), `chords` (one per bar or per half bar).

**Virtual apply.** A test helper renders what a report will play: given the
unit's member signals and its segments and joins, it returns each member's
output (`x(t - d_k)` on each piece, the reported crossfade at each join).
It is ten lines, independent of the analyser's own join renderer, and it is
what I1, I3 and I11 are checked on. Being independent is the point: it
tests the report's meaning, not the analyser's opinion of itself.

## 3. Metrics

| Metric | Definition |
|---|---|
| Shift error | for a piece, `applied shift - (-true deviation of its head note)`, in ms, relative to the control when materials differ |
| Recovery distribution | median, 95th percentile and maximum of `|shift error|` over the pieces of a scenario |
| Residual deviation | per note, `true deviation + applied shift of its piece`; median `|.|` and the share within 3 ms |
| Cut precision / recall | a true change point is found when a join's onset is the note where the truth changes; precision = found / joins made, recall = found / true changes |
| False-correction rate | applied units over units, on material whose true deviations are all under the tolerance; and cuts made over notes |
| Join level, jump, kink | design 7.6, measured by the test's own virtual apply, not read from the report; the report's figures must agree within 0.2 dB and 10 % |
| Attack count | onsets with strength >= 0.5 found in the output over those in the source (I3) |
| Tempo error | `|bpm - truth|`, and whether the class is right |

## 4. One test per invariant

| Invariant | Test |
|---|---|
| I1 exactness | virtual apply; for every frame outside all crossfades, `y[t] == x[t - d_k]` exactly (integer compare of the float bits) |
| I2 group coherence | every member's segments and joins are the same list (exact). For two members that are `mic` copies with delay `tau` and gain `g`: outside every fade widened by `tau` on both sides, `y_2[t] == g * y_1[t - tau]` to 1e-6; inside, `|y_2[t] - g * y_1[t - tau]| <= min(1, c * tau / L) * g * (|a_1(t - tau)| + |b_1(t - tau)|) + 1e-6`, `a_1`, `b_1` the first member's two sides, `c = 1` linear, `pi/2` equal power. The bound is the gain curve's largest change over `tau`; it is exact arithmetic, not a tolerance chosen to pass |
| I3 attacks | counted on the unit's own onsets (tails and foreign onsets, design 4.2c, are not attacks of the unit): attack count is exactly 1.0 on S6, S10, S11, S12a (a strum is one onset); no source onset's `[start, end]` intersects a fade |
| I4 gate | every join's measured level, jump and kink are under the gate; on synthetic signals under 1.5 dB, 2x and kink 2.2 (kink as redefined in design 7.6: `K_y / max(K_sides, K_fade)`; 2 is its bound for an S-curve, so 2.2 is tighter in meaning than the old 3x, which a clean join on low bass could not meet); every join's shape is `s_curve` |
| I5 regions | the planner's output through the operation's own validation: sorted, no overlap, in source bounds |
| I6 untouched | units not applied and the reference: no operation emitted for their tracks |
| I7 piece length | no piece shorter than `L_min` except at a span's edge |
| I8 span | no `|d_k|` over `max_lag` |
| I9 determinism | the report as JSON, run twice and with 1 and 4 workers: identical strings (same platform) |
| I10 improvement | `dev_after <= 0.8 * dev_before` (weighted root mean square, design 6.3) for every applied unit; a unit is "already in time" exactly when its plan has no non-zero shift: S4 and S5 are, S10 is not |
| I11 idempotence | virtual apply, analyse the result against the same reference: at most 2 % of the first run's cuts, no proposed shift over 2 ms (click, burst) or 6 ms (bass, guitar) |
| I12 undo | the planner test: apply, undo, compare with the snapshot (plan section 7) |

## 5. Scenarios and thresholds

Unless said otherwise: 120 bpm, 4/4, 48 kHz, reference = `kit` with no
deviation, settings at their defaults (Tight), reference mode "track".

### Offsets that hold

| # | Scenario | Assert |
|---|---|---|
| S1 | `click` eighths, `offset` of each of -55, -40, -12, -2, +3, +25, +55 ms (whole frames near these) against a click reference | shift error <= 0.5 ms (aim 0.25); one piece, no cut; confidence >= 0.9 |
| S2 | `burst` sixteenths, same offsets, `noise(30 dB)`, levels varied | shift error <= 1.0 ms (aim 0.5); no cut. At +-55 ms the alias 70 ms the other way is outside the span and no stronger, so the offset is applied (design 6.2, rules 2 and 3), not refused as a whole-track offset |
| S3 | `burst`, 12 bars (24 s), `piecewise(+12 ms @ note 1, -8 ms @ bar 4, +20 ms @ bar 7, 0 @ bar 10)`: three bars per offset | cut precision and recall 1.0; shift error <= 1.0 ms per piece |
| S4 | `burst`, `jitter(0.4 ms, 1 ms)`: already tight | not applied, reason "already in time"; over seeds 1 to 20, false-correction rate 0 |
| S5 | S1 with offsets +1 ms and -1 ms (inside the tolerance) | not applied |

### Performance timing (the owner's case)

| # | Scenario | Assert |
|---|---|---|
| S6 | `burst` in quarter notes with a syncopated sixteenth every second bar (so over 80 % of notes are free) with `jitter(12 ms, 40 ms)`; the same with `bass`; the same with `gtr` high-gain strummed chords at two per bar over 24 s (was the `guitar` generator; guitar addendum 8.3; 24 s since 00.7: at 16 s the rhythm test of design 6.3 needs its 14 notes to scatter under 12 ms, the very jitter put in) | **applied**. Free notes, `r_i` as defined in section 1: median `|r|` <= 1.5 ms and 90 % within 3 ms (burst); median <= 4 ms and 85 % within 8 ms (bass, guitar). These bounds stand as first written; an earlier test compared against a control with 4 ms and 85 %, which is not a control (section 1). All notes: `dev_after <= 0.6 * dev_before`. Cuts: at least 0.6 of the free notes whose deviation exceeds the tolerance; I3, I4, I7 hold |
| S6b | dense: the `bassline` (two to four notes a beat, no free note), `burst`, with `human(12 ms, 3 ms)` | applied; all matched notes (section 1, dense): median `|r|` <= 3 ms, 90 % within 7.2 ms, `dev_after <= 0.45 * dev_before`; matched share >= 0.9; cuts: at least 0.6 of the beats whose shared deviation differs from the previous beat's by more than the tolerance |
| S6c | the same `bassline` with independent `jitter(12 ms)` per note | the limit of cut-and-slide, stated: one shift for k notes that err independently leaves `sqrt(1 - 1/k)` of the scatter at best (0.71 for k = 2, 0.87 for k = 4). Asserted, with the ratio from the truth (section 1): (a) the ratio is at least 0.6: nothing can do better here, so a smaller figure means the measure is wrong (the first run printed 0.00 from a weighted median that only saw the piece heads); (b) the ratio is at most 1.0: never worse than before; (c) the outcome follows I10 on the report's own `dev`: applied only if that is at most 0.8 of before, else "no clean improvement". Printed: the ratio at `min_piece_beats` 0.75 and 0.25 |
| S7 | S6 burst with `bias(+15 ms)` and `jitter(8 ms)`, `keep_feel` on | relative to the per-note control: median deviation after within 15 +- 1.5 ms; `dev` about the bias reduced by >= 60 % |
| S7b | the same, `keep_feel` off | relative to the per-note control: median deviation after within 1.5 ms of 0; the report's `bias` less the control's `bias` is 15 +- 1.5 ms. (The first run read 20.8: 15 plus the kick's 5.8 ms of detector error, design 4.2b. After M12 the control's `bias` must itself be under 1.5 ms, asserted by the control table) |
| S8 | S6 burst, `strength` 0.5, against the same run at 1.0 | the same joins (same onsets) at the fit's output; every piece's shift is 0.5 of its shift at 1.0, within one frame (`d_k = round(strength * D_k)`, design 6.4); so each note's residual is `dev_i + 0.5 * D_piece(i)`, not `0.5 * dev_i`: the two differ whenever a piece holds notes of different deviations, which is what the first wording missed (and why 4.56 ms was read as an error). After joins: a piece may differ only where a join skipped at 1.0 is feasible at 0.5 |
| S9 | S6 burst, `tolerance_ms` 5 | (a) every piece whose notes all deviate by less than 5 ms has shift 0, and every piece with a non-zero shift holds at least one note over 5 ms; (b) every clear matched free note ends with `|r_i| <= 5.25 ms`: the tolerance itself plus rounding, because pieces within the tolerance of each other are merged (design 6.6). The first wording, 1.5 ms, contradicted that merge: 1.5 ms is the bound only at the default tolerance; (c) matched share >= 0.9, so that (b) cannot pass by notes going unmatched; an unmatched note is not asserted (it rides with its piece) |
| S10 | one note 35 ms late among notes within 1 ms (`burst`, then `bass`) | that note is corrected (a cut before it and after it): to within 1.5 ms when both its joins are case T (burst; bass with the pluck), to within 1.5 ms plus the reported `|eps|` (at most the slack cap) when a join is case S. Every other piece has shift exactly 0: slack never moves a piece whose wanted shift is 0 (design 7.4, rule 2). The "outlier" is the job, not noise (design 6.2) |
| S10b | kink measure: a 5 ms join on a 41 Hz and a 60 Hz `bass` note with `rho` near 0.5, rendered as S-curve and as linear by the test's virtual apply | S-curve: kink <= 2.0 on both; linear: kink over 2.5 (the gate must still see the corner it was made for) |

### Control table (acceptance of design 4.2b)

`click`, `burst`, kick (`burst` with the 60 Hz body), snare and hat
(`burst` with `tau` 120 and 30 ms) and `bass` with the pluck, each as
eighths with the same true start times, no deviation. Printed: each
material's median onset position less the click's. Asserted: click, burst,
kick, snare and hat within 1.5 ms of each other. The bass is printed, not
asserted: its 8 ms rise is real attack time (design 3.1). Guitar rows (G0
of the guitar addendum): `gtr_di` single notes, clean single notes and
high-gain palm-muted chugs are asserted within the same 1.5 ms of the
click; strums are printed.

### Sustained material and joins

| # | Scenario | Assert |
|---|---|---|
| S11 | `bass` with `piecewise` offsets of +-5, +-12, +-25 ms at four note changes, pluck on | synced (shift error <= 2 ms relative to control); every join: level <= 1.5 dB, jump <= 2x, kink <= 2.2; the minimum level of the output in any 20 ms window is within 1.5 dB of the source's minimum (no hole was opened) |
| S12a (restated 2026-12-01, guitar addendum 00.7) | as below, with the bars of the addendum's 00.7: pieces offset by at least 12 ms within 2 ms; every note within 7.5 ms and none made worse by more than 2 ms; joins unchanged; per-piece print. Reason: design 6.4 forbids correcting +-5 ms on heads known to 3 ms, which the first bar asked | see 00.7 |
| S12a | `gtr`, high gain, ringing chords at two per bar, picked (strum 20 ms), same offsets | the same thresholds as S11, unchanged (shift error <= 2 ms relative to control on the first string; joins level <= 1.5 dB, jump <= 2x, kink <= 2.2; no hole): onsets are found although the level barely moves |
| S12b (restated, 00.7) | as below, without "changes are found" (that detector is v2): never a wrong correction; left alone or moved as a whole within 2 ms | see 00.7 |
| S12b | the old S12: `guitar` chords at constant level, pick off, same offsets. It is scenario G11 of the guitar addendum | chord changes are found (recall >= 0.9 within 25 ms); **never a wrong correction**: every applied piece within 6 ms of the truth, or the unit is left alone or moved as a whole; joins pass the gate. The 2 ms first asserted here was a design error, not a measured bound: the signal has no event to time to 2 ms (its only cue is a spectral change seen through a 93 ms window, and design 6.4 forbids correcting inside `2 * sigma`). On what a guitar produces, S12a, the 2 ms stands |
| S13 | join types: a `burst` unit (every join before a transient), S11 (sustained) | transient joins: crossfade 3 to 10 ms, ending before the attack's `start`; sustained in-phase joins: 20 to 80 ms; splice joins: 4 ms; every one an S-curve. No join without a crossfade |
| S14 | no room: two `burst` notes 9 ms apart with an offset change of 6 ms between them; an offset change of 40 ms before a note 45 ms after the previous one | no join there: the pieces are merged, `skipped_joins` counts it, I3 holds (no flam) |
| S15 | replay guard: `burst` with `tau` 120 ms, offset change of +30 ms (later) at every bar | I3 exactly; the repeated stretch never includes a frame within the previous attack's `[start, end]` |

### Groups

| # | Scenario | Assert |
|---|---|---|
| S16 | a unit of four `mic` copies of a `kit` with `jitter(10 ms)`: delays 0, 0.4, 2.9, 7.1 ms, gains 0, -6, -12, -3 dB, the third inverted | I2; the inter-member lag (argmax of the cross-correlation of each pair) is the same before and after, exactly |
| S17 | a pair of two tracks, the second the first inverted (their sum is silence) | analysed and synced as S6 burst: onsets must not vanish with the sum |
| S18 | two *ungrouped* units that are `mic` copies of one source | v1: the report carries the same-source warning naming both; v1.1: they are linked and get identical edits |

### Left alone

| # | Scenario | Assert |
|---|---|---|
| S19 | `pad`; `poisson`; a track of three notes; silence; white noise | not applied, each with its own reason (design section 10); no operation for them. `poisson` and `pad` are refused by the rhythm test of design 6.3 (`R_m` under `min(0.8, max(0.35, sqrt(10 / n)))`), printed with `R_m` and `n`; over seeds 1 to 20 `poisson` is refused every time. The same test on S6 (all three materials) passes with `R_m >= 0.6` |
| S20a | unaccented: `burst` sixteenths, equal levels, `offset(+85 ms)` | applied with a shift of +40 ms (the part is read as 40 ms early: the same signal as 85 ms late except at its first and last note), error <= 1.0 ms. With the lag span at 120 ms (design 6.8) both +85 and -40 are inside it with equal evidence: rule 4 takes the smaller, confidence factor 0.75 (it was 1 at a span of 60, when +85 lay outside) |
| S20b | accented: `burst` `bassline` (syncopated, levels +-6 dB, not periodic within a bar) with `offset(+85 ms)` | restated for the 120 ms span: the accents make +85 the one strong peak, and it is inside the span: applied as a constant lag, shift -85 ms within 1.0 ms, one piece; never the alias's +40. (At a span of 60 this was a refusal) |
| S20b2 | the same with `offset(+130 ms)` | not applied; the reason names a whole-track offset of 130 +- 3 ms (rule 2) |
| S20c | two-sided alias: unaccented thirty-second notes (62.5 ms apart) with `offset(+31 ms)` | ambiguous (+31 and -31.5 about equally far, rule 5): not applied or applied with no shift; never a shift of either sign over 5 ms |
| S20d | broad peak: S6 burst (`jitter(12 ms)`) | one peak, not ambiguous: the ripples of a jittered part's peak have no dip of 0.7 between them |
| S21 | `bass` playing against the `kit` reference with `bleed(reference, -25 dB, 0)` and `offset(+20 ms)` | recovered +20 ms within 1.5 ms relative to control (the bound stands; measured 18.08 with bleed and 9 pieces, 19.44 without). The off-beat hats are an acoustic-copy spike (design 4.2c, rule 2): asserted that the spike is found at a delay within 0.5 ms of 0, that every onset of the unit within 3 ms of a kit hit and more than 100 ms from any bass note is foreign, that no bass note is, and that the unit is one piece. Printed: the matched deltas' histogram around the spike, `n_c`, `rate` |
| S21a | no false call: S6 burst, S6 bass and S6b over seeds 1 to 20 (60 units); and S3 (stretches with no scatter: spikes that are the unit's own, one run each, same level) | the spike test is `Q(n_c, lambda) <= 0.001 / W` on distinct beats (design 4.2c), so a played unit spikes at most once in a thousand: asserted that none of the 60 does (the first threshold fired in 5 of 15). Printed per unit: `n_c`, `lambda`, `Q`, `0.001 / W`. S3: spikes may be found, none is foreign (neither quieter nor interleaved); S3's own assertions unchanged. S21 itself must print `Q` near 5.7e-6 against 1.03e-5: it passes by a factor of two, and S21e guards that margin |
| S21e | S21 over seeds 1 to 10 and at 100 and 140 bpm | the spike is found in every one (the detected hats vary by seed; fewer than 5 in distinct beats is no spike, and then the scenario fails and prints how many were detected: the fix is to detect more of the hats, not a lower threshold) |
| S21b | the same as S21 with the bleed at -12 dB: the bass notes, 20 ms after each kit hit, lose the 30 ms peak window to the hit, so every onset first found is bleed | the spike holds 80 % or more of the matches; picked again without it (design 4.2c), the bass notes are found: recovered +20 ms within 1.5 ms relative to control. If the second pick does not find them the scenario fails, and what is reported is how many bass notes it found and their deltas. In no case is the unit applied with cuts at kit hits or with a shift under 15 ms |
| S21d | locked part: the unit is the kit's own hits re-rendered as `burst` at a fixed +7 ms (a triggered sample) | spike holding nearly all matches; the second pick finds no other population; the unit is used as it is: one piece, shift -7 ms within 0.5 ms, nothing foreign |
| S21c | a `burst` part with ghost notes 14 dB under its accents, no bleed | no ghost note is foreign (level over 0.1 of `A_top`; no spike): they are matched and corrected as S6 |

### The scan window and the constant lag (design 6.8)

Reference: `kit` with a head every eighth at 110 bpm; `strength` 1.0 so
that "aligned" is exact; `tolerance_ms` 5, `scan_ms` 50, `max_lag_ms` 120.

| # | Scenario | Assert |
|---|---|---|
| S36 | `burst` quarter notes, all in time except, each surrounded by in-time notes: one at +35 ms, one at -48 ms, one at +3 ms, one at +55 ms, one at -70 ms | the +35 and -48 notes are aligned: `|r|` <= 1.5 ms, a cut before each and after each; the +3 note is untouched (its piece's shift is 0); the +55 and -70 notes are not paired, their pieces' shifts are exactly 0 and no cut is made at them; every other note has shift 0; the unit's diagnostics print 2 heads with no note within 50 ms; nothing in the report calls any note a fault |
| S37 | an off-beat note: reference kick and snare on the beats only; the unit plays the beats and one note half a beat after a beat that is 20 ms late | the off-beat note is not paired (no head within 50 ms of it) and has exactly its beat's piece's shift: its distance to that piece's head is unchanged to the frame |
| S38 | latency: `burst` with `offset(+100 ms)` and `jitter(8 ms, 20 ms)` | constant lag 100 +- 1.5 ms reported; then per note as S6 (free notes, `r_i` from the truth: median <= 1.5 ms, 90 % within 3 ms); I8: every `|d_k + l0| <= 50 ms` |
| S39 | whole-unit offsets of 20, 60, 90 and 120 ms (accented `bassline`), and 130 ms | 20 to 120: applied as one piece, shift error <= 1.0 ms; 130: refused, "about 130 ms off as a whole" |
| S40 | the window follows the heads' spacing: reference sixteenths at 150 bpm (100 ms apart), a note 48 ms off its head | the window there is 45 ms (0.45 of the spacing): the note is not paired and not moved; at 110 bpm the same note is aligned |
| S41 | nothing else moved: S6 burst, S6 bass, S10, S11 run with `scan_ms` 50 and `max_lag_ms` 120 | their own assertions unchanged (their deviations are all under 50 ms); printed: any note that was paired at a window of 60 and is not at 50 |

Existing scenarios whose expected result changes with these two settings:
S20a (confidence factor) and S20b (now a constant lag), restated above.
No other S or G scenario has a deviation beyond 50 ms or a whole offset
between 60 and 120 ms.

### Tempo, grid, key

| # | Scenario | Assert |
|---|---|---|
| S22 | `kit` at 63, 97.3, 120, 141.5, 174 bpm, session tempo unset | tempo error <= 0.05 bpm; class click; confidence >= 0.7. 97.3 is reported as 97.3, not 97.5: a round value is taken only within `3 * sigma_bpm` (design 5.3); 120 and 141.5 may be reported exactly |
| S22b | `kit` at 120 with `jitter(3 ms)`, session tempo 120 | reported exactly 120, "recorded to a click"; with the session tempo at 120.2 the measured value is reported, not 120.2 |
| S23 | octave: `kit` at 87 bpm with busy sixteenth hats; session tempo set to 87, then to 174, then unset | reports 87, then 174, then either with the other in the report's candidates; never 130.5 or 58 |
| S24 | ensemble: `kit` at 120, a `bass` in half notes (reads as 60), a `gtr` (clean strums) in dotted quarters | fused tempo 120; `agree` under 1 and over 0.5 |
| S25 | `drift(120, 123)` over 24 s; `walk(0.4 %)`; `step(120 -> 140 @ bar 5)` | class steady or variable, never click; grid mode refused by name; reference mode "track" still syncs a `bass` unit generated on the same drifting timeline (residual as S6) |
| S26 | grid mode: `kit` at 120 with `human(8 ms, 3 ms)`, 12 bars, the only unit (dense: hats on eighths, no free note) | class **click** (design 5.3: scatter of 8 ms per beat does not accumulate); the unit is moved; all matched notes against the *fitted* grid (section 1, dense): median `|r|` <= 3 ms, 90 % within 7.2 ms, `dev_after <= 0.45 * dev_before`; the fitted grid against the true click: within `3 * sd_beat / sqrt(M)` at the middle of the song and twice that at its ends, `M` the number of beats (3.5 ms and 7 ms here). That is three standard errors of a line through `M` scattered beats: no estimator can place a click more closely from the playing alone, which is why the first bound, 1.5 ms, was not meetable and why the session's own grid is used when it agrees |
| S26b | the same with `human(15 ms, 3 ms)`; and `walk(0.4 %)` with no other scatter | click; not click |
| S27 | `swing(0.62)` on reference and unit; the unit's deviations are `human(8 ms, 2 ms)` (dense: swung eighths are 0.62 and 0.38 beat apart, no free note) | reference mode "track": all matched notes against the swung truth (section 1, dense): median `|r|` <= 2 ms, 90 % within 4.8 ms, `dev_after <= 0.45 * dev_before`; nothing is straightened: the output's median off-beat position within 0.01 of 0.62. Grid mode: the swing warning; on-beat notes 90 % within 4.8 ms of the grid; the swing kept, same 0.01 (off-beat positions are not targets, design 5.4). A share of all notes within 3 ms of a straight grid is not asserted: on swung material it would be a measure of damage |
| S28 | key: a `guitar` unit playing A minor chords and a `kit` reference | key "A minor" (or its relative, C major, accepted) from the pitched unit; with only the `kit` (no unit with `perc < 0.5`), the key is empty with confidence 0, not read from the mix (design 5.5) |
| S29 | reference choice: `kit` tight, `bass` with `jitter(12 ms)`, `gtr` (clean strums) with `jitter(6 ms)`, a `poisson` shaker with twice the kit's onsets | Auto picks the kit; printed: each unit's `spread_ms`. With every unit loose (`jitter(25 ms)`) no unit has `spread_ms <= 15 ms` (design 5.4; the bass reads about 22) and the pass stops with "no track is steady enough to follow"; it does not switch to the grid by itself. At 80 bpm the same loose units are still refused (the limit is a time, not a phase) |

### Planner and regions (`ui_sync_tracks_*`)

| # | Scenario | Assert |
|---|---|---|
| S30 | a span of two butting regions with an operator's crossfade, an offset change wanted on either side | the crossfade's position relative to both regions is unchanged; the two sides share one shift |
| S31 | two regions 10 ms apart, the first shifted +20 ms, the second -5 ms | the first is trimmed to the second's start with a fade-out; no overlap; the second's first frame is intact |
| S32 | a region starting at frame 100 with a wanted shift of -500 | clamped; the unit says so |
| S33 | a region trimmed so that a loud click lies 5 ms outside its end in the source | no piece, fade or crossfade ever plays that click (I5: inside the parent's source span) |
| S34 | region fade-in, fade-out, clip gain and a gain line across a cut | each piece carries its part; the rendered gain at every frame equals the original's at the corresponding source frame |
| S35 | limits and size: 40 tracks by 300 regions planned, applied, undone | passes; the times printed, not asserted |

### Printed, not asserted

The analysis of 40 synthetic tracks of 5 minutes (a manual target, not in
the PR gate): wall time by stage, peak memory, FFT count. The design's
budget (section 12) is judged on this print-out.

### Phase 2: drum alignment on a windowed tempo (design section 18; not v1)

These are for Phase 2 and are not part of the v1 suites. None of the S or
G scenarios changes: with "Align drums" off the pipeline is v1's.

Generator `drummer(tempo curve, s, pattern)`: a kit as separate tracks
(kick, snare, hat, two toms, a stereo overhead that hears all of them
1.5 to 4 ms late with cymbal `burst`s of `tau` 600 ms), 110 bpm unless
said, `human(s, 2 ms)` scatter with `s` = 8 ms, backbeat pattern (kick on
1 and 3, snare on 2 and 4, hats on eighths), 32 bars (70 s; these
scenarios are allowed that length and are outside the 60 s suite budget:
they run in their own target). The truth is the tempo curve's beat times
and every hit's deviation from them. `fill(bar)` replaces a bar's last
two beats by snare and tom sixteenths with ghost notes 14 dB down;
`double(bars)` puts kicks on every sixteenth; `runover(bar, beat, ms)`
moves one kick early by `ms`.

| # | Scenario | Assert |
|---|---|---|
| D1 | steady: constant 110.00, `s` 8 ms; and the same with `s` 15 ms | **one window** over seeds 1 to 20 (no over-splitting); its bpm within 0.05; the grid within `3 * s / sqrt(M)` of the true beats mid-song |
| D2 | speeds up 3 % linearly over bars 9 to 24, steady before and after | 3 to 6 windows over the ramp, one before, one after; every true beat within 15 ms of the grid; the grid has no jump: consecutive grid beats differ by a window's period to the frame at every knot |
| D3 | slows 2 % linearly over 8 bars | 2 to 4 windows over the ramp; true beats within 15 ms of the grid |
| D4 | abrupt: 110 to 116 bpm at bar 17 | exactly two windows, the knot at bar 17 (within one bar); bpm of each within 0.1 |
| D5 | a change too small to matter: 110 to 110.4 at bar 17 | one window, or two: either is accepted; asserted only that true beats stay within 10 ms of the grid (the price hides what the scatter hides) |
| D6 | fills with ghost notes at bars 8, 16, 24; `double` in bars 20 to 23 | the window count equals D1's (one); no ghost note and no between-beat kick is used as a beat (printed: the `y_k` sources); bpm within 0.05 |
| D7 | a break: the kit silent in bars 13 to 16 | the beat count across the break is whole (bar 17's downbeat is on a grid beat within 10 ms); the break's window has confidence under 0.5 and no hit in it is moved |
| D8 | run-over: `runover(12, 3, 45 ms)` (a rushed kick 45 ms early, landing on the previous kick's ring), and a split unison (kick 20 ms before the snare on beat 2 of bar 20) | both reported with bar and beat, the first with `on_body`; at Minimal both are resolved: after apply the interval is within 5.5 ms of the grid's, no kick attack is doubled or cut (I3 on the kit), and no pair of kicks is closer than before unless within tolerance of the grid |
| D9 | too close to separate: a kick 12 ms after another | reported "too close to separate", not moved, no cut made between them |
| D10 | Minimal moves little: D1 with three hits displaced by 30 ms | exactly those three (and any run-over) are moved, each to within 5.5 ms of the grid and no nearer than 4.5 (the edge, not the centre); every other hit's shift is exactly 0; hits moved under 5 % of all |
| D11 | Natural and Tight on D1 | Natural: every hit beyond 5 ms ends at 20 % of its deviation, within 1 ms; Tight: within 0.5 ms of the grid; hits within 5 ms untouched in both |
| D12 | mic-group coherence: any of D8, D10, D11 | I2 on all kit tracks (identical segments and joins; the overheads' lag to the kick unchanged outside fades, bounded inside); every join passes the gate on every mic, the overheads included; kink <= 2.2 |
| D13 | a kit track left out: the kick's duplicate not in the kit | the plan is not offered: the duplicate is linked by the same-source test and shown in the kit list; with linking forced off, the window refuses to apply to the kit until the list is confirmed |
| D14 | the others follow: D10's kit with a `bass` whose notes sit on the kit's original hits | the bass notes that sat on the three moved hits are moved with them (within 1.5 ms of the kick's new position, relative to control); every other bass note's shift is 0; one Compound, one undo step restores kit and bass |
| D15 | tempo map write-back on D2 and D4 | the written entries, read back through `musical_map`, give beat positions equal to the alignment targets to the frame; bar 1 is a bar line; "Restore the previous tempo" restores the old map exactly; the audio edits' undo does not touch the map |
| D16 | Phase 2 off | every S and G scenario's report is unchanged, byte for byte |

## 6. Real recordings

No recording is in the tree and none is to be committed. Candidate public
multitracks and annotated sets exist; their licences must be checked
against `brain/research/open-data-and-dsp-sources.md` before anyone
downloads them for this, and that check is the researcher's.

### Part A: automated, no ears

Run by a script over each session; results in a table in
`docs/` or `planning/`, never asserted in CI.

1. **Null test** (I1 on real audio). Bounce each applied track before and
   after; outside the reported crossfades the difference of the after
   bounce and the before bounce shifted by `d_k` is digital silence.
2. **Perturb and recover.** Take a real multitrack that is already tight.
   Cut one track at 20 to 40 known onsets and shift the pieces by known
   amounts (uniform in +-30 ms), with the product's own edit operations.
   Run Sync Tracks with the unperturbed drums as the reference. Recovery
   distribution and cut precision and recall as in section 3: real audio,
   exact truth, no annotation needed. Repeat on drums, bass (DI and amp),
   rhythm guitar, acoustic guitar, keys.
3. **Idempotence** (I11) on the applied result.
4. **Join census.** Over every join made: the share by case (transient, in
   phase, splice), the distributions of level, jump and kink, the share
   that failed the gate and was skipped. A splice share over 30 % on bass
   says phase slack (design 7.4) is needed.
5. **Left-alone census.** Which tracks were left alone and why, checked by
   a person against what the tracks are (a pad left alone is right; a
   tight bass left alone is a finding).
6. **Tempo.** The reported tempo and class against the session's known
   click tempo.

### Part B: listening

Guitars: what to ask the owner for (eight kinds of stem, every take with a
DI beside the amplifier, so that the DI's attacks are the truth for the
amplifier track), the figures to print and the joins to ABX by case are in
the guitar addendum, 8.5.

Material: at least eight sessions: rock, metal with palm-muted guitars and
double kick, funk with a busy bass, a ballad with long bass notes, acoustic
with no drums, something swung, something live without a click, one with
multi-miked drums in an edit group and a DI plus amp bass.

Listeners: the owner and at least one more person; closed headphones and
monitors; levels matched.

1. **Joins, blind.** For each of bass, distorted guitar, clean guitar and
   drums: 12 excerpts of 2 s around a join, soloed, each as the edited
   audio and as the unedited source time-aligned to it, in ABX. Pass: a
   listener identifies the edit in no more than 8 of 12 for each material
   (not distinguishable from chance at 12 trials). A failed material names
   its join case, from the census.
2. **Joins, in the mix.** The same joins with all tracks playing: any click,
   dip, flam or chorus-like colouring is written down with track, time and
   join case.
3. **The result, blind.** Thirty seconds before and after, full mix, level
   matched, AB with the order hidden: which is tighter, which is preferred.
   Tighter is expected; "preferred" may differ, and that is what the
   Natural and Loose presets are for: repeat with each preset.
4. **Feel.** For a bass and a rhythm guitar the players or the owner say
   whether the part still feels like the take, with `keep_feel` off and on.
5. **Same source.** A DI and its amp, ungrouped then grouped: the ungrouped
   run is expected to colour (comb); record whether the warning (v1) was
   shown and whether linking (v1.1) removes it.
6. **Bleed.** Solo the drum overheads after the bass was moved: is the
   bass's bleed heard as an echo?

Every finding becomes a threshold change with its measurement, or a
BACKLOG line; the thresholds listed as tuned on synthetic material only
(design section 14, M-H) are reviewed against this.
