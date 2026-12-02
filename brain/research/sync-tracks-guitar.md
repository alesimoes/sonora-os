# Sync Tracks: guitars

2026-12-01. Addendum to `brain/research/sync-tracks-algorithm.md` ("the
design"; numbers such as 6.6, 7.3 or I3 refer to it) and to
`brain/research/sync-tracks-validation.md` ("the validation"). For plan
`planning/plans/session-sync-tracks.md` and ADR-0353. Design only: no
production code is in this change, and nothing here was built or run.

The owner's requirement (2026-12-01): guitars matter, and the pass must look
at the **tone, the pitch and the note** of a guitar, not only at its energy:
note changes, chord ("grip") changes, entrances and exits, the session key
as a prior, all fused with the pick attack into one list of note heads.

How to read it: **section 00 is what v1.1 ships** (revision 3); it rules
over section 0, which it narrows.
Section 0 is the specification behind it (revision 2,
written after the implementer measured the first one and found it wrong in
seven places). Sections 1 to 10 are the first design: they stand where
section 0 does not say otherwise, and what section 0 withdraws is marked.

Every claim carries one of three marks:

- **[practice]** established: published method or common engineering
  practice, cited in section 11 from memory, not fetched again today;
- **[derived]** follows by arithmetic from the code or the signal model, not
  run;
- **[hypothesis]** my judgement, no measurement behind it. Each has an entry
  in section 10 with the measurement that settles it. Every numeric threshold
  in sections 2 to 6 is an initial value of this kind unless marked
  otherwise: the acceptance is the scenario in section 8, never the value.

## 00. Revision 3: the shippable v1.1, after revision 2 was measured (2026-12-01)

**This section rules over section 0**, which rules over sections 1 to 10.
Written after reading the implementer's run of revision 2 (worktree
`sync-guitar` at `21ab11875`: `test_analyze_synctracks_gtrsel`, `_gtrgen`,
`_guitar`, ADR-0353 guitar amendment A5, the real-session note). I ran
nothing; "measured" is the implementer's.

### 00.1 What v1.1 does to a guitar, in order of how well it is supported

| # | Behaviour | Evidence | Status |
|---|---|---|---|
| 1 | Tracks that share a source move together | real session: `tight` 0.74 to 0.81 on same-source pairs, 1.00 on copies, 0.02 to 0.04 on unrelated guitars | **ships** (00.5) |
| 2 | A compressed guitar follows the reference by **one constant shift per phrase**, never a cut | needs only a consensus of heads, not every head; the existing detector's heads are confirmed across the real pairs at 0.71 and 0.79 | **ships, and is the default result** for a compressed unit (00.4) |
| 3 | Note-by-note cuts on a compressed guitar, **only before a head that passes the cut-evidence rule**, and never in a beating zone | S12a: 9 joins, at most 0.25 dB, step and kink at most 1.00, every note within 8 ms | **ships, narrowed** (00.3, 00.4) |
| 4 | Heads the flux does not see (slurs, chord changes in a ringing riff), a strum's first string, re-picks | repair 2 raised riff recall 0.48 to 0.71 and cut precision 0.93 to 0.79; repairs 2 and 3 both lowered the real pairs' consistency | **v2**, off (00.6) |

Everything else about a compressed guitar is left alone with its reason.
A clean guitar is not a compressed unit and is treated as any v1 unit.

### 00.2 The selector stands; its bar was my arithmetic

`compressed_u` is unchanged: `s_u >= -6 dB` over **active** frames,
`low_u < 0.5`, at least 2 s.

Measured over active frames, 14 synthetic materials and 24 real tracks:
every compressed guitar reads -0.44 to -3.66 dB (real distorted guitars
-1.67 to -2.56), every other unit -8.92 dB or lower (clean strums -8.92,
real clean guitar -9.35, the real kit -10.06 to -25.8, solos -13.1 and
-13.9). The gap is 5.3 dB wide and the threshold sits in it, 2.3 dB and
2.9 dB from its edges.

The -9 dB bar that clean strums missed by 0.08 dB was not a requirement of
the design: it was my *prediction* of where clean strums would read ("near
-9 dB", 0.3), written down as a bar. The requirement is a margin around
the threshold. **G12 asserts: every non-compressed unit at most -8 dB,
every compressed unit at least -4 dB, over active frames** (2 dB each side
of -6). Non-silent frames are not used: they measured worse on both sides.

The old `guitar` generator (`low_u` 0.56) and the real bass (0.92) are
kept out by `low_u`, as intended: the first is the organ case and gets no
guitar treatment, the second has its own passing path.

### 00.3 Detection in a compressed unit: beating zones

The existing detector, repair 1 (no onset in idle noise) and the support
rule as built (an onset under strength 0.5 needs a pitch-class change
within 40 ms or a 3 dB rise of the 20 ms level). Repairs 2 and 3 are off.

M-G13's answer: on the corrected generator a held high-gain chord still
gives onsets 20 to 40 dB above the floor: beating read as attacks. Repair
1 and support take 255 to 84 to 41. No function I can name has been shown
to tell one beating burst from one attack under high gain: the level does
not step for an attack either (GG2: 14 dB of velocity is 0.24 dB of
level), the beating has no period on detuned strings (0.2), and a clipper
spreads a narrow-band fluctuation over the whole spectrum, so counting
bands is a guess too. I will not specify a fourth unmeasured detector.

What *is* measured is that the support rule rejects **nothing** on regular
material (chugs 58 of 58 kept, riff 30 of 30, strums 21 of 21, and the
real pairs' counts unchanged) and **half** the onsets of the held chord
(43 of 84). A rejection is therefore itself the sign of beating, and the
onsets that survive beside rejected ones are not to be trusted:

    zone = a maximal run of support-rejected onsets, each within 500 ms of the next, widened by 150 ms at both ends
    an onset inside a zone is **ignored** exactly as a foreign or tail onset is (4.2c):
        not matched, not a cut candidate, not a join guard, not counted
    except an onset of strength >= 0.5 lying in the 150 ms widening, which is kept (the next real attack)

Honest limits: a real pick inside a zone is lost (a missed correction);
the first beating burst before the first rejection, if it has support, is
kept. **G1f keeps its bar** (at most one head beyond the strum in 16 s);
if zones do not reach it, that is a finding with the count, and the
behaviour is still safe through 00.4's rule 3. Asserted beside it: zero
zones in G1a, G1b, G1c and on the real pairs (M-G17).

The report counts `beating_ignored` per unit; the window can say "held
chords: beating ignored".

### 00.4 What moves: the decision rules

Per compressed unit (a same-source group is one unit, 00.5), per phrase
(0.4: activity separated by at least 400 ms; a unit with an untrusted
floor is one phrase).

**Rule 1: the phrase's constant, by consensus.**

    l0      = the coarse lag of design 6.2 on the detector's flux, accepted only by its rule 3 (one candidate)
    inliers = matched heads with |delta_i - l0| <= 5 ms
    c       = weighted median of the inliers' deltas
    se      = 1.25 * (1.4826 * MAD of the inliers' deltas) / sqrt(n_inliers)

The constant `c` is *known* when: `n_inliers >= 8`; inliers are at least
half of the matched heads; the rhythm test of 6.3 passes for the phrase;
and `|c| >= max(3 ms, tolerance_eff, 3 * se)`. The correlation peak is the
consensus (heads that pair at random, beating survivors included, spread
over the whole window and do not move it); the median over the inliers
only refines it. A phrase too short or too loose for these is left alone:
"too short to be sure" or the rhythm test's own reason, with `l0` shown.

**Rule 2: offset only is the default.** If `c` is known and rule 3 admits
no cut in the phrase, every region of the phrase moves by `-c`, rounded:
no cut, no join. `keep_feel`: nothing moves. This is ADR-0353's guitar
amendment A1, on.

**Rule 3: a cut needs evidence at that cut.** The fit of 6.6 runs as for
any unit, with one change for a compressed unit: an onset is a **cut
candidate** only if all hold:

- strength >= 0.5;
- its position came from the timing band (4.2b: the band had its own peak);
- it is not in a beating zone and no zone lies within 300 ms before it;
- in a same-source group of two or more audible members: it is
  *confirmed*, an onset of at least one other member lies within 1 ms of it
  after the members' lag (00.5).

Onsets that fail are still matched and still weigh in their piece's shift;
they cannot start a piece. And the design's gate applies as written
(6.4): a head is corrected only beyond `max(tolerance, 2 * sigma)`, which
for these heads (`sigma` 3 ms) is **6 ms**. That is the promise for a
compressed guitar in v1.1, and the user page says it in these words:
"distorted guitars: timing errors over about 6 ms are corrected note by
note where the pick is clear; smaller ones are left; where the picks are
not clear the phrase is moved as a whole".

**Rule 4: nothing else.** A compressed unit with neither a known constant
nor an admitted cut is left alone, byte-identical (I6), with the first
reason that applies: "sustained: no clear note starts", "too short to be
sure", "does not follow the reference's rhythm", "already in time".

Why not "cut only on palm mutes, by a palm-mute test": the `muted` flag
fired on 4 of 59 generated chugs, so a criterion built on it would be
tuned to nothing. Rule 3 admits chugs by what was measured on them
(strength, timing band, no rejection: recall and precision 1.00) and
refuses held and ringing passages by what was measured on those (zones).

### 00.5 Same source, and the heads that agree

`tight` as 0.6 defined it, with 0.6's thresholds: measured 0.74 to 0.81 on
the real same-source pairs and 0.02 to 0.04 between unrelated guitars, so
0.5 and 0.25 both sit far inside the gap. Linked units are one unit with
identical edits (I2), the lag reported and unchanged, the anchor the
audible member (6.2).

The pair is also the only per-head evidence the real session offers:
about nine heads in ten have a partner within 30 ms and seven to eight in
ten within 1 ms. So in a linked unit only a confirmed head may start a
piece (rule 3). A track with no partner has rule 3's other three
conditions only.

Doubles (0.6, steps 1 to 5): detected and reported with `lag_LR` and
`gap_LR`; no real double was found in the measured window, so nothing
about them is asserted on real audio. No follower targets.

### 00.6 Rulings on the repairs and on the consistency measure

The implementer is right about the measure: consistency at 1 ms counts a
head timed to 6 or 12 ms as an error by construction. Ruled:

    consistency_attack  = detector onsets (not added heads) with a partner within 1 ms / max(n_A, n_B)
    consistency_added   = added heads with any partner within 2 * sigma / max(added_A, added_B)
    existence           = onsets with a partner within 30 ms / max(n_A, n_B)

A change to the detector is kept when `consistency_attack` and `existence`
do not fall and the **count of confirmed heads** does not fall.

- **Repair 3 (first string): not kept.** Confirmed heads fell on both real
  pairs (42 to 39, 67 to 59) and on the synthetic strums it changed no
  head (the per-strum print shows the same values before and after). v2.
- **Repair 2 (chroma heads): not kept in v1.1**, on the new measure too:
  it adds 3 to 7 heads per track in 60 s, which cannot start a piece, and
  on the riff it trades recall 0.48 to 0.71 for precision 0.93 to 0.79.
  Nothing that ships in 00.1 needs it: the phrase constant comes from a
  consensus. v2, with the pitch track.

### 00.7 Scenarios: what is asserted in v1.1

A bar is restated only where the behaviour it measured is no longer
promised, and each says so.

| Scenario | v1.1 | Why |
|---|---|---|
| GG1 to GG6 | asserted (all pass) | |
| G12 selector | asserted at -8 and -4 dB over active frames; non-compressed units byte-identical | 00.2: the -9 was a prediction, not a margin |
| G1a chugs, high gain | asserted, 0.97 both (measured 1.00 / 1.00) | |
| G1c strums, high gain, 24 s | **precision >= 0.95 asserted** (measured 1.00); recall printed (0.91: two strums of 23 missed) | a missed strum is a missed correction; finding every strum needs repair 3 or better, v2 |
| G1c strums, clean | printed (1.00 / 0.88) | a clean guitar is not repaired in v1.1 (0.3); the three extra heads are later strings, and 4.2c's tail rule is the place to look first |
| G1b riff | **generator corrected**: each chord is picked two to four times before it changes (as written, every pick changed the chord, so the re-pick row was empty). All rows printed | picks in a ringing high-gain riff are found at 0.48 to 0.67: per-pick detection there is not promised. What is promised is G14 |
| G1f held chord | asserted, at most one head beyond the strum, with zones | 00.3 |
| G1d, G1e, G1g, G1h, G5, G5b, G11 detection | v2 with their detectors (G1g's entrances and exits: asserted as phrases only, through G14c) | |
| **S12a** | restated: (a) every piece whose true offset is at least 12 ms: shift error <= 2 ms; (b) every note ends within 7.5 ms of its target (`2 * sigma` plus the tolerance) and no note ends more than 2 ms further from its target than it began; (c) joins as before (level <= 1.5 dB, jump <= 2x, kink <= 2.2); the median is printed (2.27 ms) with, per piece: true offset, `sigma`, wanted and applied shift | the first bar, 2 ms on every piece, asked the pass to correct +-5 ms on heads it knows to 3 ms, which design 6.4 forbids. The print is required because I have not seen why 9 cuts were wanted for 4 changes: if a piece was cut on a head's own error, that is a finding against rule 3, not a tolerance |
| **S12b** (G11) | never a wrong correction: left alone, or moved as a whole within 2 ms of the truth | "changes are found" needed repair 2 |
| **S6, `gtr` leg** | 24 s (23 chords); bounds unchanged: applied, free notes median <= 4 ms, 85 % within 8 ms | at 16 s the rhythm test (6.3) needs 14 notes to scatter under 12 ms, which is the jitter the scenario puts in: the scene was too short for its own test, the same slip as G1c's 15 strums. If it is still refused at 24 s, print `R_m`, `n` and the two missed strums' matches |
| **G14, new: the default result** | (a) the corrected G1b riff, high gain, `offset(+14 ms)` plus `jitter(4 ms)`: the unit's median deviation ends within 2 ms of 0; no note ends more than 2 ms further from its target than it began; (b) held chords, one per two bars, `offset(+14 ms)`: moved as a whole within 2 ms, or left alone with the figure shown within 2 ms; no cut; (c) two phrases two beats apart, `+14 ms` and `-9 ms`: each phrase within 2 ms; the cut between them is in the gap; (d) each of (a) to (c) in time, seeds 1 to 10: nothing moves | this is behaviour 2 of 00.1, the one every compressed guitar gets |
| G2 chugs, `jitter(20 ms)` | as written (rule 3 admits chugs), with the 6 ms gate stated: at `min_piece_beats` 0.5, notes whose deviation exceeds 6 ms end within 2 ms; the others are not moved | 6.4 |
| G3, G4 | G3 high gain as S12a's restated bounds; clean legs and G4 are clean units: as any v1 unit, printed in v1.1 | |
| G7 DI and amplifier | asserted, `tight` as the statistic | |
| G6 | reduced to detection and report (0.6) | |
| G8, G9, G10 | asserted as written; G9 adds "no cut in or within 300 ms after a beating zone" | |
| Real session (by hand, no audio in the tree) | `Guit L` / `Guit L 2` and `Guit R` / `Guit R 2` link as same source; `Guit L` / `Guit R 2` does not; zero beating zones is **printed**, not assumed | |

### 00.8 Build order and what is still unmeasured

1. G12 at -8 / -4. 2. Zones (00.3); G1f, and the zero-zone assertion.
3. Rules 1 to 4 (00.4) with the confirmed-head condition; G14, G10, S12a
with its per-piece print, S6 at 24 s. 4. G1b generator; prints. 5. Same
source as one unit (00.5); G7; the real rows. Repairs 2 and 3 stay in the
tree, off.

| # | Assumption | Measurement |
|---|---|---|
| M-G17 | The support rule rejects nothing on real regular playing, so zones mark only beating | zones and `beating_ignored` on all twelve real guitar tracks, whole timeline; a person checks three zones by ear |
| M-G18 | The consensus constant (rule 1) is within 2 ms on a riff whose picks are half found | G14a |
| M-G19 | S12a's extra cuts are corrections of real offsets, not of head errors | the per-piece print |
| M-G20 | On real compressed guitars, heads timed over 1 ms apart between the two paths differ by a few ms, not tens | the distribution of the unconfirmed pairs' differences on both real pairs |
| M-G1 | still open: the real pick's trace (0.9, step 2) | not yet run |

Still not done by anyone, and listed so it is not mistaken for passing:
the full `sonora-analyze sync-tracks` run on the real session, idempotence
and join figures on real audio, the runtime on real stems, any listening.

## 0. Revision 2: after the implementer's step 0 (2026-12-01)

*Superseded in part by section 00: the -9 dB bar (0.3), repairs 2 and 3
(0.4), what is cut (0.5) and the scenario list (0.8, 0.10).*

**This section rules.** Where it and sections 1 to 10 disagree, this
section is the specification; the passages it withdraws carry a line saying
so. It was written after reading the implementer's measurements (branch
`sync-guitar` at `7eabd1cf3`: `test_analyze_synctracks_gtrgen`,
`test_analyze_synctracks_guitar`, ADR-0353 guitar amendments A3 and A4,
`brain/research/sync-tracks-real-uofend.md`) and its code (`sustained.*`,
`guitar_curves.*`, `guitar_heads.*`, `tests/sync_gtr.h`). I ran nothing
myself; "measured" below means measured by the implementer.

### 0.1 What the measurements say, and what I had wrong

| # | Section 1 to 10 said | Measured | Ruling |
|---|---|---|---|
| E1 | `kappa < 4` selects the units whose flux flickers (3.1) | nothing reads under 4: synthetic guitars 5.1 to 28, real distorted guitars 6.7 to 7.2, pad and soft bass 8.5, kit 18.4, the held high-gain chord 20. No gap; `rho` separates nothing either | **`kappa` is withdrawn**, with the idea behind it. Flux contrast does not tell a guitar from a kit: a distorted guitar's flux is bursty, not a ripple. The selector is 0.3 |
| E2 | the flicker has the chord's `f/2` period: 24.3 ms for E (section 1) | old generator, exactly tuned: 12.0 ms (E5) and 9.3 ms (A5), the **root's** period (12.1, 9.1). `gtr`, strings a few cents apart: no period at all (`rho` 0) | section 1's mechanism is restated in 0.2 |
| E3 | a pick rises 6 dB in 2 to 8 kHz over its 40 ms maximum (3.2) | GG3: median **3.3 dB**, minimum -0.8 dB | **`PT` no longer decides anything.** It was the only source of attacks in the guitar path, so that path found fewer than half the picks by construction: this, not the fusion, is why it lost recall on riffs and strums (0.4) |
| E4 | the existing detector is unusable on distorted guitar | it is not: recall / precision 1.00 / 0.97 on high-gain chugs, 0.93 / 1.00 on high-gain strums, 1.00 / 0.88 on clean strums. It fails in three places: 249 false onsets on a held chord, recall 0.31 on the ringing power riff, 0 of 15 on slurred changes | **the existing detector stays the detector**, for guitars too; three repairs, one per failure (0.4) |
| E5 | chroma finds harmonic changes (3.4) | confirmed where it was the only cue: G11, 15 of 15 found, precision 1.00, against 0 for the flux | kept, as the only new detector in v1.1 |
| E6 | same source: paired share >= 0.8 (6.1) | a real same-source pair (`Guit L`, `Guit L 2`): 67 of 102 heads paired, median difference 0.16 ms, p90 4.4 ms | the share was the wrong statistic: detector noise differs between the two paths. 0.6 |
| E7 | crest factor <= 6 dB, idle -45 to -30 dBFS, gate at -45 dB (8.1) | crest 8.3 dB; idle -25.4 dBFS, 10 dB under the playing; the gate never closes | my specification was wrong three times. 0.7 |

What the measurements do not show, and I do not claim: that excess flux
helps (it was never measured as a detector by itself; its one use, "a 3 dB
pick counts when an `XF` peak is near", cost G11 its precision, 1.00 to
0.44), that the pitch track works on guitar (not built), that the key prior
helps (not built). All three leave v1.1.

### 0.2 The mechanism, restated

A flux window of 10.7 ms has a main lobe 375 Hz wide (Hann: four bins of
94 Hz). Every pair of strong partials closer than that falls in one
analysis band and beats at their difference.

- **Exactly tuned** (the old generator): the strong partials of a power
  chord on `f` are at `f, 1.5f, 2f, 3f, 4f, 4.5f, 6f`. They beat at `f` and
  at `f/2`; the `f` beat dominates because the pairs `f, 2f`, `2f, 3f`,
  `3f, 4f` are the strongest partials. The flux repeats at the **root's
  period**, 12.1 ms for E, as measured. The `f/2` products I named exist
  (third order: `1.5f - 2f + f`) but are weak. I predicted the wrong one of
  the two. [derived, now agreeing with the measurement]
- **Strings a few cents apart** (`gtr`, and every real guitar): the fifth
  is not `1.5f`, so the combination tones do not land on a common grid.
  The beating has no period: it drifts, and under high gain the drift is
  turned into bursts. That is the kit-like `kappa` of 20 with `rho` 0.

What this does to excess flux: its exact guarantee ("a periodic input of
period up to the memory gives no excess", which the implementer's unit
test confirms) covers only the first case, and the first case is the one
no guitar produces. On real, aperiodic beating it can only help
statistically, by an amount nobody has measured. It is **withdrawn from
v1.1** and stays a v2 candidate with a measurement attached (M-G12).

One more reading of the same numbers [hypothesis, M-G13, an hour to
check]: the 249 false onsets on the held chord are mostly **not**
flicker. The chord was played at -15.4 dBFS, the amplifier idles at
-25.4 dBFS, and a string decays 60 dB in 3.35 s: within a second or two the
chord has sunk into the amplified hum and hiss, and for the remaining
fourteen seconds the detector is reading saturated noise. The check: print
each false onset's time against the level. If they start where the level
reaches the idle level, the failure is "no activity gate" (0.4, repair 1)
and the generator's idle noise (0.7), not the flux.

### 0.3 The selector: compression, not flux contrast

What sets a distorted guitar apart from a kit is not how its flux looks
but that **its level does not fall between notes**. That is a property of
the signal's envelope, it is what "high gain" means, and it is measured in
one line:

    L(n)  = RMS level over 10 ms, hop 10 ms, in dB
    s_u   = P50(L) - P95(L)       over the unit's non-silent frames (the design's silence rule; active frames once 0.4's floor is trusted)

    compressed_u  :=  s_u >= -6 dB   and   low_u < 0.5   and   at least 2 s of non-silent audio

`low_u` (4.6) keeps the bass out: a bass also holds its level, its
scenarios pass on the existing path today, and they are not to move.

Expected, from the generators' own definitions [derived; **not measured**,
M-G14 is the first thing to print]: kit, click, burst under -20 dB (they
decay to nothing between hits); DI and clean palm mutes under -12 dB;
clean ringing strums near -9 dB (a 4 s decay loses 9 dB over a half bar);
every high-gain guitar between -1 and -4 dB; pad about -1 dB.

The acceptance of the selector, stated so that it can fail: print `s_u`
and `low_u` for every synthetic material and for every track of the real
session. Every kit-like and every clean guitar unit must read at most
**-9 dB** and every high-gain guitar at least **-4 dB**; if any unit falls
between, or on the wrong side, that is a finding to send back, and the
threshold is not moved to accommodate it.

**Clean units are untouched by construction**, not by measurement: a unit
that is not `compressed_u` never enters any code of this document. Its
onsets are today's, byte for byte, and the implementer's existing equality
test (`detect_onsets` against `detect_onsets_clean`) asserts it for click,
burst, kit, both basses, DI chugs, clean chugs and clean strums.

Clean guitars are therefore v1 units in v1.1: they are detected as today
(1.00 / 0.88 on strums). Their one known weakness, the strum, is repair 3,
which is safe to give them later and is not given now, to keep the
guarantee simple.

A pad is `compressed_u`. It must still end "does not follow the reference's
rhythm" (S19, unchanged, asserted).

### 0.4 Detection in a compressed unit: the existing detector and three repairs

The head list starts as the existing detector's onsets, unchanged
(4.1, 4.2, 4.2b, 4.2c). Then, in this order:

**Repair 1: no onset in idle noise** (for the held chord's 249).

    F      = P5(L) over the unit           the floor; trusted only when F <= P90(L) - 20 dB
    active = L >= max(F + 12 dB, P90(L) - 30 dB), entered at once; left when L < F + 6 dB for 150 ms

An onset is dropped when no frame in the 60 ms after its peak is active.
With an untrusted floor nothing is dropped. Activity stretches give the
entrances, exits and phrases of 3.5; the spectral measure `A_spec` of 3.5
is not needed for this and leaves v1.1. Flux is not zeroed anywhere: the
detector's input is unchanged, only its output is filtered, so the scale
and the gate of 4.2 are what they are today.

If M-G13 shows false onsets while the chord is still well above the floor,
that is a second, real problem (beating read as attacks), and the remedy
is specified here so that nobody has to guess it: in a compressed unit an
onset under strength 0.5 is kept only with support, a chroma change within
40 ms (repair 2's function) or a rise of the 20 ms level of at least 3 dB
across it. It is **not built** unless M-G13 calls for it: on regular
material the detector's precision is already 0.95 to 1.00 and this rule
can only cost recall there.

**Repair 2: harmonic changes the flux does not see** (for the slurred
changes, 0 of 15, and for the chord changes of the power riff).

The chroma change of 3.4 as the implementer built it (`guitar_curves`: the
pitch-class profile's `1 - cos` across the change, peaks of at least 0.2,
one per 150 ms), which measured 15 of 15 on G11. For each peak:

- an existing onset within 40 ms takes the `chord_change` flag and keeps
  its own time: nothing else changes for it;
- otherwise a head is **added**. Its time: the largest local maximum of
  the detector's own mean-removed flux (4.2's residual, before any
  threshold) within +-40 ms of the chroma peak, if it is at least twice
  the median of that residual over the same 80 ms; then `sigma` = 6 ms
  (the implementer's figure for a full-band position). If there is no such
  maximum: the chroma peak's centre, `sigma` = 12 ms.
- strength of an added head: `0.3 + 0.7 * clamp((change - 0.2) / 0.4, 0,
  1)`; `transient` false.

Why the guitar path scored 0.49 precision on the power riff with 33
chord heads found: they were timed by the 93 ms chroma window (or by an
`XF` peak, where one stood within 30 ms) and scored against a 10 ms
window, so a found change counted as one miss and one false head. The
score in 0.8 uses the window the event's own uncertainty warrants.

`note_change` and `chord_change` are one detector in v1.1: a change of the
pitch-class profile. The kind is by the profile after the head: one class
above 0.3 of the largest is `note_change`, more is `chord_change`. A slur
that keeps the pitch class (an octave) is not found; that is the pitch
track's job, v2.

**Repair 3: a strum's head is its first string** (for S12a's 4.08 ms and
S6's 4.58 ms).

The existing picker keeps the largest peak within +-30 ms, which on a
20 ms strum is whichever string was loudest, a different one from strum to
strum: a scatter of the size measured. The first string cannot be found in
the timing band (the same 3.3 dB: the band's pitch pulses before the pick
are nearly as high as the pick). It is found on the function that
demonstrably sees strums, the full-band residual `r` of 4.2:

    for an onset whose peak is at frame t with value r(t):
    cluster = the run of frames around t with r >= 0.15 * r(t), bridging gaps up to 8 ms, at most 60 ms before t and 45 ms after
    first   = the earliest local maximum of r in the cluster with r >= 0.35 * r(t)
    last    = the latest such maximum

- the onset's position is taken at `first` exactly as 4.2b takes it at a
  peak (timing band within +-8 ms when it has its own peak there, else
  the full band);
- `spread = last - first`; `sigma = max(today's, spread / 8)`; `end` is at
  least `last + 5 ms`, so no join starts inside the strum;
- two onsets whose clusters overlap are one onset.

0.35 and 0.15 are safe against the beating by an argument from the
measurement: where notes are regular the detector's precision is 0.95 to
1.00 with a threshold at 6 % of the local maximum (0.2 of 0.3), so the
beating there is under 6 % of a strum's flux. [derived from E4; the
acceptance is S12a and G1h]

**What is not repaired in v1.1: a re-picked chord that is still ringing,
under high gain** (the rest of the power riff's 0.31). The pick left a
median of 3.3 dB in the high band and too little in the flux to pass the
detector, and the harmony does not change. No measured function sees it.
Whether that is the generator (its pick neither stops the string nor is
followed by a gap: 0.7) or the truth about high-gain guitars is M-G1, and
the real session can now answer it without a DI (0.9, step 2). Until then
those picks are missed: a missed correction, never a wrong one.

`PT` survives as a printed figure and as the `muted` flag (3.2), at its
6 dB. It adds no head, drops none and does not set `transient`.

### 0.5 Fit, cuts, joins and the offset-only level

- Heads from the existing detector are matched, fitted and cut exactly as
  today: S12a's joins measured level 0.05 to 0.58 dB, step and kink at or
  under 1.00.
- **Added heads (repair 2) are matched and weighted, never cut
  candidates** in v1.1. Their join would be the splice of case S in
  sustained sound, which nothing has measured on a guitar. With `sigma`
  6 or 12 ms they carry a quarter or a sixteenth of the weight of an onset
  timed to 3 ms and are corrected only beyond `2 * sigma` (6.4): they
  steady a piece's shift and the coarse lag, they do not create pieces.
- **Gaps are free cuts.** A head whose preceding 20 ms are inactive (repair
  1's activity) has `material_factor` 0.25, and its join is 5.2's case Q
  (10 ms at the quietest 20 ms of the gap). Each phrase (3.5: activity
  separated by 400 ms or more) of at least 4 beats and 8 strong heads has
  its own coarse lag.
- 5.3's other prices, `ring`, the high-band `transient` and slack bounded
  by `sigma` (5.1, 5.2) leave v1.1: they refine joins that are measured
  clean already, on evidence that does not exist yet.
- **Offset only** (section 7, level B) is accepted by the owner (ADR-0353
  guitar amendment A1) and is **on by default**. For guitars it is the
  main result whenever the heads are too few to cut by: a ringing riff
  with a third of its picks found still has a sharp correlation peak. Its
  conditions are section 7's, computed on the detector's flux, per phrase.

### 0.6 Two guitars, on the real pair's evidence

**Same source.** The statistic is the *core* of the difference
distribution, not the paired share. After the coarse lag (6.1, step 2),
with `d_i` the differences of mutually nearest heads within 30 ms and `m`
their median:

    tight = (number of pairs with |d_i - m| <= 1 ms) / min(n_A, n_B)

| `tight` | Verdict |
|---|---|
| >= 0.5 | **same source**. Two performances cannot have half their notes within a millisecond |
| 0.25 to 0.5 | same source if GCC-PHAT (8.6: three 2 s excerpts at 8 kHz) peaks at least 0.2 within 1 ms of `m` in two excerpts; otherwise same source, marked "unsure" (the harmless side) |
| under 0.25 | not the same source |

Chance level: unrelated heads paired within +-30 ms are spread over 60 ms,
so about 3 % fall within 1 ms of their median; a double with 5 ms of
scatter gives about 15 %. The real pair, with a median of 0.16 ms over 67
pairs of 102, should read well above 0.25 [the implementer did not print
this figure; it is the first line of 0.9, step 1].

**Doubles.** "They pair often" proves nothing: the real `Guit L` against
`Guit R 2` paired a quarter to a third of the heads at 12 to 17 ms, which
is what any two parts on one grid do. A double must pass a test against
that chance, and must be the same part:

1. the rhythm test of design 6.3 between the two units (one as the other's
   reference, after their coarse lag): `R_m >= max(0.6, sqrt(10 / n))`;
2. mutual pairing against the **denser** side: paired heads over
   `max(n_A, n_B)` at least 0.6 (the same notes, not a subset);
3. the same harmony: the median over common active frames of the cosine
   between the two units' chroma is at least 0.8;
4. the same instrument: 6.1's long-term spectrum within 6 dB RMS;
5. not the same source.

Judged in blocks of 8 bars of common activity; the units are doubles in
the blocks that pass, and are called doubles in the report when at least
half of the common blocks pass. On the real window `Guit L` and
`Guit R 2` fail 1 and 2: not doubles there, which is what the data says.

In v1.1 a double is **detected, reported and levelled**: `lag_LR` and
`gap_LR` (6.3) are shown; under `keep_feel` the bias kept is the group's;
the one-side-only warning stands. The leader-and-follower targets of 6.3
are v2: they need trusted heads on the very notes the kit does not play,
which is where a ringing riff's heads are weakest.

### 0.7 The generator, corrected

What a high-gain amplifier and cabinet must do *for this purpose*, and
nothing more: (a) compress: a large change of input level leaves the
output level nearly unchanged and changes its brightness instead; (b) a
high-pass before the clipping and a low-pass near 5 kHz after it; (c) idle
noise far enough under the playing that a rest is a rest; (d) the
non-linearity oversampled. Sag, speaker break-up and a measured impulse
response change the tone, not the timing cues.

| Was | Fault | Now |
|---|---|---|
| GG2: crest factor <= 6 dB | wrong measure: a cabinet filter after a clipper restores the crest (measured 8.3 dB, which is ordinary for a recorded distorted guitar) [practice] | compression itself: with every pick's velocity cut from 1.0 to 0.2 (14 dB) the held chord's 50 ms level changes by at most 3 dB; the level range across a re-pick stays <= 3 dB (measured 1.58). Crest printed |
| GG4: flux period 24.3 +- 1.4 ms on `gtr` | wrong mechanism (0.2), and `gtr` is detuned by design | on the *old* generator, exactly tuned: the root's period within one hop (12.1 for E5, 9.1 for A5; measured 12.0, 9.3). On `gtr`: `rho` printed, no assertion |
| GG5: idle -45 to -30 dBFS with hum at -55 and hiss at -75 dBFS at the DI | 50 dB of small-signal gain puts that hum 10 dB under the playing: an amplifier nobody would record | hum -85 dBFS and hiss -100 dBFS at the DI for the high setting (-55 and -75 stay for clean and crunch). Asserted on the result, not the input: idle is 25 to 40 dB under the played level |
| gate: -45 dB after the amplifier | above the idle level it was meant to cut: self-contradictory | the gate sits **before** the amplifier, keyed on the DI: open above the DI's idle RMS + 12 dB (2 ms), closed 80 ms after falling under + 6 dB. Asserted: gated idle under -80 dBFS; no note's first 5 ms attenuated by more than 1 dB |
| pick: loop gain 0.6 per pass for 6 ms | on the low E that is half a pass: a dip of 2 dB; and the refill replaces the string at the same level, so under high gain nothing marks the pick | the pick **stops the string**: the string's output is ramped to -20 dB over the 3 ms before the pick (raised cosine), whatever its pitch, then the line is refilled as now. New option `release_ms` (default 30 in `power` parts, 0 otherwise): strings of the old grip that the new grip does not play are stopped that long before the new chord, as a hand moving position does |
| GG3 (printed) | 3.3 dB with the old pick | printed again with the new pick, beside the real figure from 0.9 step 2. The generator's pick is then set to the real stems' median, and only then is G1b's re-pick row asserted |

GG1 and GG6 stand (measured: passing).

### 0.8 Scenarios: what changes, and why no bound is bought

No bound is loosened to fit a result. Three are restated because they
asserted something the scenario could not express or the event does not
support; each says why.

- **Scoring windows follow the head's own uncertainty.** A head is found
  when it lies within `max(10 ms, 2 * sigma)` of the truth: 10 ms for an
  attack as before, 12 ms for a flux-timed change, 24 ms for a
  chroma-timed one (8.2 already gave changes without attack 25 ms; this
  makes the rule one rule).
- **Scenes are 24 s when they have fewer than 30 events.** G1c has 15
  strums in 16 s; "precision >= 0.95" there is zero tolerance in disguise
  (one false head reads 0.94, the measured clean result). At 24 s, 23
  strums, one false head reads 0.958. The bar stays 0.95.
- **G1b is two rows**, because the riff holds two different events:
  - *G1b-change*: picks where the chord differs from the one before:
    recall >= 0.95, precision >= 0.95, `chord_change` on >= 90 %. Asserted.
  - *G1b-repick*: the same chord picked again while it rings, high gain:
    **printed**, with GG3 beside it, until M-G1 is answered (0.4). The
    original single bar assumed a 6 dB pick trace; the trace measured
    3.3 dB with a minimum under 0, and a bar on an event with no measured
    trace would only be met by tuning to the generator.
  - the same riff with `release_ms` 30 (a hand that moves): all picks,
    recall and precision >= 0.95. Asserted: a gap before the chord is the
    cue real riffs have.
- **G1f** (held chord): at most one head beyond the strum in 16 s, on the
  corrected generator. Before the correction it is printed with the false
  onsets' times against the level (M-G13).
- **G1d, G1e, G5, G5b** (pitch-track heads, slack joins) are v2 with their
  detector. G11 stands as the slurred case of v1.1 (measured 15 of 15).
- **G2, G2b, G3, G4, G8, G9, G10, S12a, S6**: bounds unchanged. S12a (2 ms)
  and S6 (4 ms, 85 %) fail today at 4.08 and 4.58 ms; repair 3 is the
  intended cure, and its test prints, per strum, which string's maximum
  was taken before and after. S6's largest residual, 54 ms, is one note:
  print which, with its match, before anything is concluded from it.
- **G6**: detection, `lag_LR` and the report only (no follower targets);
  a real-data row is added: the session's `Guit L` / `Guit L 2` must link
  as same source, `Guit L` / `Guit R 2` must not link (run by hand from
  the scratch tool; no audio in the tree).
- **G7** (DI and amplifier): unchanged, with `tight` as the statistic.
- New, **G12, the selector**: the table of 0.3 printed and asserted at -9
  and -4 dB; every non-compressed unit's onsets identical to
  `detect_onsets_clean`.

### 0.9 Ground truth from the real session, cheapest first

1. **The same-source pair is a free label** (today, no listening). A head
   on `Guit L` that is real is on `Guit L 2` as well, at the pair's lag.
   So for any detector:

       consistency = pairs within 1 ms of the pair's median / max(n_A, n_B)

   A head without a partner is false on one track or missed on the other;
   either way the detector erred. This bounds precision times recall from
   above without any annotation. The guitar path measured 67 of 131: at
   most 0.51. Print it for the existing detector (55 and 59 onsets) and
   after each repair. **A repair that lowers consistency is not kept.**
   Also print `tight` (0.6) for all pairs of the 12 guitar tracks.
2. **Consistent heads are near-truth for the pick's shape.** Over the
   heads confirmed on both tracks: the high-band rise (GG3's figure), the
   level 20 ms before against after, the gap before. That is M-G1 on real
   distorted guitar, and the calibration of 0.7's pick.
3. **Perturb and recover** (8.5), with the cut points chosen in gaps and
   at confirmed heads only, so the truth does not depend on the detector
   under test: exact truth for the whole pipeline on real audio.
4. **Markers for count, not for time.** One person marks the note starts
   of 8 bars on four tracks in the editor, by eye on the waveform beside
   the kit: about 15 minutes a track. Good to perhaps 5 ms: enough for
   recall and precision at 25 ms (which of the "twice as many heads" are
   notes), not for timing. Tapping along by ear is good to 30 ms and is
   not worth doing.
5. **The kit is not truth** for these guitars: in this passage a quarter
   of the heads pair with the kick at 16 ms, chance level.
6. For future sessions the request of 8.5 stands: every take with a DI.

### 0.10 v1.1-guitar, as it now stands

One PR for 1 to 6, a second for 7 (the first is complete without it).

0. **Measure, an hour each, before building**: M-G13 (where the 249 lie),
   M-G14 (`s_u` and `low_u` for every material and every real track),
   `consistency` and `tight` on the real pair (0.9, step 1).
1. Generator corrections and GG tests (0.7).
2. Selector `compressed_u` replacing the `kappa` switch; G12.
3. Repair 1 (activity, phrases); repair 3 (first string); repair 2
   (chroma heads). In that order: each is measured alone on G1 and on the
   real pair's consistency before the next goes in.
4. Added heads matched but never cut; gaps as free cuts; phrase lags.
5. Offset only, on by default; G10.
6. S12a, S6, G1 to G4, G8, G9 on the corrected generator; the user page.
7. Same source by `tight`, with 6.2's anchor and aligned flux; doubles
   detected, reported and levelled (0.6); G6 (reduced), G7.

Removed from the code already on the branch: the `kappa` switch
(`sustained.*` as a selector), `XF` as a source of candidates, `PT` as
the source of attacks. `guitar_curves`' chroma change and level curves
stay; the high band stays for `muted` and for the prints.

**v2**, each with the measurement that admits it: excess flux (M-G12);
the pick as evidence (M-G1); re-picks on ringing chords; the pitch track
and octave-keeping slurs (M-G3); the key prior (M-G4); cuts at soft heads
with slack (the ABX of 8.5); 5.3's graded prices and `ring`; the first
string for clean guitars; leader and follower for doubles; one detector
path for every unit.

New entries for section 10:

| # | Assumption | Measurement |
|---|---|---|
| M-G12 | Excess flux lowers false onsets on aperiodic beating without costing recall | On the corrected generator and the real pair: the existing detector's picking on `XF` against on `LF`, by G1 and by consistency |
| M-G13 | The held chord's 249 false onsets lie in the idle noise, not in the sounding chord | Print each one's time against the 10 ms level |
| M-G14 | `s_u` separates high-gain guitars (>= -4 dB) from kit-like and clean units (<= -9 dB) | The table of 0.3 on every synthetic material and every real track |
| M-G15 | The first string is the earliest maximum over 0.35 of the cluster's largest in the full-band residual | S12a and G1h, with the per-strum print |
| M-G16 | `tight` >= 0.5 on real same-source pairs and under 0.25 on real doubles | 0.9, step 1, on all pairs of the session |

Runtime: less than 8.4 estimated. No pitch track and no excess flux; the
chroma runs on compressed units only (four to twelve tracks of a typical
forty). Expected under 5 s of wall time added to today's 37 to 105 s
[derived; the stage print decides].

## 1. Diagnosis of the measured failure

*Revised by 0.2: the flicker's period is the root's, not `f/2`, and a real
(detuned) chord has none. The rest of this section is the first wording.*

The implementer measured, on the validation's `guitar` generator: 133
onsets for 15 notes in one setting, 0 onsets for 15 chord changes in
another, and a flux of 0.064 at a chord change against a 95th percentile of
0.062.

**The detector flickers because the chord is periodic and the window is
shorter than its period.** [derived] The generator plays a power chord:
root `f`, fifth `1.5 f`, octave `2 f`, through `tanh`. A memoryless
non-linearity fed with `f` and `1.5 f` puts out every combination
`m*f + n*1.5f`: all multiples of `f/2`. For the low E (82.4 Hz) the output
repeats every **24.3 ms**. The flux window is 10.7 ms and its bins are
94 Hz wide: each bin holds two or more partials 41 Hz apart that it cannot
separate, so each bin's magnitude swings with a 24.3 ms period, and the
log (`log(1 + 1000 |X|)`) turns small swings in many weak bins into as much
flux as a real attack in a few strong ones. The detector then picks one
peak per 30 ms exclusion window wherever the swing crosses the threshold
(133 onsets), or, with the threshold above the swing, none (the chord
change is no higher than the swing: 0.064 against 0.062).

This is not an artefact of the generator. A real distorted power chord has
the same `f/2` periodicity [practice: the difference tone that makes a
power chord sound an octave below its root], and a third or a full chord
has a longer period still. The same mechanism makes the short timing band
(4.2b, a 2.7 ms window) pulse once per pitch period on any distorted
guitar. Real guitars add slow beats (strings a few cents apart) that the
generator lacks.

Settled in an hour, before anything is built (M-G0): the autocorrelation of
the flux over one held chord of the current generator has its first peak at
24.3 ms (root 82.4 Hz), 18.2 ms (110 Hz), and so on.

**The generator is unrealistic in the other direction.** It changes chord
by a 3 ms crossfade at constant level with no attack. No guitar does that:
a new chord is picked (a transient, and the pick or the fretting hand damps
the strings a few milliseconds before it), or it is slurred (a pitch change
with no attack, on one or two strings). Constant level with nothing at the
change is an organ. It stays as an adversarial case (scenario G11) and
stops being "the guitar". Section 8.1 specifies the replacement.

## 2. What a note head is on a guitar

A **head** is a musically meaningful boundary: where a note or a chord
begins, or where the instrument enters or leaves. The pass aligns heads and
cuts only at heads. Five kinds:

| Kind | What happened | Found by | Time precision |
|---|---|---|---|
| `attack` | a string was picked (single note, palm-muted chug, first string of a strum) | excess flux (3.1) with high-band evidence (3.2) | sub-hop: 0.3 to 1 ms |
| `note_change` | the sounding pitch changed with no pick: hammer-on, pull-off, slide, tapped note | pitch track (3.3) | 3 to 10 ms, its own figure per event |
| `chord_change` | the pitch-class set changed: a new grip or position, with or without a pick | chroma and tonal-centroid change (3.4) | 3 ms when an excess-flux peak fixes it, else 10 to 15 ms |
| `entrance` | the guitar starts sounding after silence | activity (3.5) | the first attack's, when there is one within 50 ms; else 10 ms |
| `exit` | the guitar stops sounding | activity (3.5) | 20 to 50 ms (a decay has no instant) |

An event may be several at once (a picked new chord after a rest is
`entrance`, `attack` and `chord_change`). It is one head with a primary
kind and a set of flags; section 4 says how.

Not heads, and never cut points: the later strings of a strum (3.6),
vibrato and bends inside a held note, the pitch-synchronous flicker of
section 1, hum, amplifier noise, a noise gate opening on nothing.

## 3. Detection functions

All run in `sonora-analyze`, per track, in pass 1 (design section 12).
None runs on the audio thread.

### 3.1 Excess flux `XF`: flux with the periodic part removed

*Withdrawn from v1.1 by 0.1 (E1) and 0.2: the `kappa` switch selects
nothing and `XF`'s benefit on real beating is unmeasured. v2, M-G12.*

The log flux of design 4.1 compares each bin with the frame before. `XF`
compares it with the largest value the bin, or a neighbouring bin, had in
the recent past:

    R_k(n) = max over j = 1..J, i = -1..+1 of L_(k+i)(n - j)
    XF(n)  = (1/K) * sum_k max(0, L_k(n) - R_k(n))

`L_k` the log magnitudes of 4.1, the same frames. `J` = 40 ms (30 hops at
48 kHz).

- Anything periodic with a period up to 40 ms never exceeds its own recent
  maximum: the flicker of section 1 is removed at its cause, for every
  chord whose combined period is 40 ms or less (a 25 Hz common fundamental;
  the low E power chord needs 24.3 ms, a drop-B one 32.4 ms). [derived]
- A pick attack and a newly sounding partial exceed it and are counted, at
  the hop's resolution.
- The neighbour bins (`i = -1..+1`) keep a partial that wobbles across a
  bin edge (vibrato, a slow bend) from counting as new. [practice: this is
  the maximum filter of SuperFlux, Boeck and Widmer 2013, taken along time
  as well as frequency; referring each bin to its own recent peak is the
  idea of adaptive whitening, Stowell and Plumbley 2007]
- `XF(n) <= LF(n)` always (the reference includes `j = 1`, `i = 0`).
- Cost: a running maximum per bin (van Herk and Gil-Werman: about three
  comparisons per bin and frame), then a three-bin maximum. No extra FFT.

The same is computed on the timing band (4.2b) as `XF_t`, with linear
magnitudes as 4.2b rules for position.

A price to know: an attack within 40 ms of a louder one in the same bins is
partly hidden. The peak picker already merges events within 30 ms, and a
strum is one head (3.6), so this costs nothing the design wanted.

**Which units use it.** The flux of drums, clicks and plucked bass has no
flicker, their scenarios pass today, and the integrator is stabilising
them. So `XF` replaces `LF` for peak picking only where `LF` is measured
untrustworthy, by the curve's own contrast, not by the instrument's name:

    kappa_u = P99.5(LF+) / P75(LF+)      LF+ = the mean-removed, rectified flux of 4.2, active frames (3.5) only

A unit with `kappa_u < 4` is **sustained**: its onsets come from this
document's detectors. A unit with `kappa_u >= 4` is **clean** and is
detected exactly as today, byte for byte. [hypothesis: 4. The measured
guitar reads about 1 (0.064 / 0.062 is a ratio of the same kind); drums
should read above 10. The implementer prints `kappa` for every synthetic
material first; the threshold must sit in a gap of at least a factor 2 on
each side, and "there is no gap" is a finding to report, not a number to
tune.] One path for every unit is the aim once `XF` has been measured on the
whole suite (section 9, later).

Picking on `XF` is 4.2 unchanged (local mean over +-150 ms, threshold
`max(0.2, median + 8 MAD)`) with one difference: candidates are taken down
to `median + 4 MAD`, because a candidate here is not yet an onset. It
becomes one only with evidence (section 4).

### 3.2 Pick evidence `PT`: the high band against its own recent peak

*Demoted by 0.1 (E3): measured 3.3 dB, not 6. `PT` decides nothing in
v1.1; it is printed and it sets `muted`.*

High gain compresses the level: a picked note on a ringing chord may not be
louder at all. What the pick still does: for a few milliseconds the pick
(or the palm) stops the string, then the release puts a broadband pulse
into the amplifier. In the 2 to 8 kHz band that is a burst above anything
the sustained chord put there in the last pitch periods. [practice for the
mechanism; hypothesis for its size after a high-gain amplifier and a
cabinet that rolls off near 5 kHz: M-G1]

    B(n)  = 10 * log10(eps + sum over 2..8 kHz of |X_t,k(n)|^2)       timing-band frames (4.2b)
    PT(n) = max(0, B(n) - max over 2 ms..40 ms before n of B)          dB above the recent peak

The reference is a maximum, not a mean or a median: the timing band pulses
once per pitch period (section 1), and a hum's buzz pulses 100 or 120 times
a second; a maximum over 40 ms rides over both.

A candidate has pick evidence when `PT` reaches **6 dB** within +-4 ms of
it. `q_pick = clamp((PT - 3) / 9, 0, 1)`.

A pick is also what makes a guitar onset `transient` for the joins (5.1):
the full-band rule of 4.3 (a 9 dB rise in level) fails on exactly the
material that most needs it.

**Palm mutes** need no detector of their own. A chug is an `attack` with
strong pick evidence; what marks it is what follows: the high band dies
within tens of milliseconds while the low band stays. Per attack:

    muted = B at +40..80 ms is at least 10 dB under B at 0..10 ms, and the full-band level is within 6 dB

The flag is used twice: the head's weight in the fit is multiplied by 1.5
(chugs are the rhythmic spine and the sharpest anchors a guitar gives), and
the report counts them. [hypothesis, both figures: M-G1]

### 3.3 Pitch track: note changes

*v2 (0.10): not built, not measured. In v1.1 a note change is a change of
the pitch-class profile (0.4, repair 2).*

For riffs and leads the note is the event. The tree has the tracker:
`plugins/analyze/src/vocalglue/pyin_track.*` [practice: YIN, de Cheveigne
and Kawahara 2002; pYIN, Mauch and Dixon 2014]. It was built for voice; its
cost and behaviour on guitar are unmeasured (M-G3, which is the design's
M-F widened). The specification, whichever code serves it:

- audio decimated to about 11 kHz (the key pass's decimator), range 55 to
  1400 Hz (a drop-tuned low string to the top frets), integration window
  25 ms, hop about 5.3 ms;
- the difference function through an FFT (one transform of 512 per hop),
  not the direct double loop: 50 times cheaper; [practice]
- per frame up to three candidate periods (the dips of the normalised
  difference under 0.3) and a Viterbi path over them: staying costs
  nothing, a move costs by its size in semitones, an octave or a fifth
  move with no other evidence costs most;
- `voiced` = the chosen dip is under 0.15.

**Care with distortion.** [derived, then to be measured] Distortion does
not move the period of a single note: it changes the harmonics' levels,
which a time-domain periodicity measure ignores. The traps are elsewhere:

1. *Octave and fifth slips.* A frame that jumps by exactly 12 or 7
   semitones (+-0.3) and returns within 60 ms is a tracker error: bridged,
   not an event. A jump of 12 or 7 that stays is a `note_change` only with
   support: an `XF` peak within +-20 ms, or a chroma change (3.4), or pick
   evidence. Without support it is dropped and counted (`octave_dropped`).
2. *Two notes at once.* A double stop or a power chord is periodic at the
   common fundamental: a power chord reads as one steady "note" an octave
   below its root, when that is in range. That is wanted here: the change of
   a power chord then appears as a change of that pitch, at this tracker's
   resolution. The *label* comes from the chroma (3.4): two or more pitch
   classes above 0.3 of the largest make it a `chord_change`.
3. *Vibrato and bends.* A change is declared only when the pitch settles:
   the median over 30 ms before and after differ by at least 0.7 semitone
   and each side stays within 0.4 semitone of its median for 30 ms. Vibrato
   (+-0.3 semitone) never settles elsewhere; a bend is one event at most,
   where it arrives, with a large uncertainty.

The event: `t` = the middle of the transition (last settled frame of the
old pitch, first of the new); `sigma = max(3 ms, half the transition's
length)`: a hammer-on gives 3 to 6 ms, a slide 30 ms or more, and with
`sigma` that large the head weighs almost nothing in the fit (weight is
`c / sigma^2`) and still marks a boundary. If an `XF` or `XF_t` peak lies
inside the transition, `t` is that peak and `sigma = 3 ms`.

`q_note = clamp((|step| - 0.5) / 0.5, 0, 1) * clamp((0.3 - d') / 0.15, 0, 1)`,
`step` in semitones, `d'` the larger of the two sides' dips.

This is also the design's bass supplement (4.4): one component, two ranges.
Section 4.4 of the design now points here.

### 3.4 Chroma: chord and grip changes

A new grip changes which pitch classes sound. [practice: chroma features;
the harmonic change detection function of Harte, Sandler and Gasser 2006;
chord templates, Fujishima 1999]

- The same decimated audio; Hann window 1024 (93 ms, bins 10.8 Hz: semitones
  resolve from about 185 Hz up, and below that through the harmonics), hop
  about 5.8 ms.
- Chroma `c(n)`: bins from 80 Hz to 2 kHz, log-compressed (`log(1 + 100
  |X|)`), mapped to 12 classes with the tuning offset the key pass
  estimates, the noise floor of 3.5 subtracted per bin first, unit sum.
- Tonal centroid `z(n)`: the six-dimensional projection of Harte et al.
  (circles of fifths, minor thirds and major thirds), smoothed over 40 ms.
- `HC(n) = | z(n + h) - z(n - h) |`, `h` = 50 ms: the windows before and
  after barely overlap, so `HC` peaks where the harmony changes and is near
  zero while a chord rings, however it flickers or beats.
- Templates: 12 single notes, 12 fifths (power chords), 24 major and minor
  triads: 48, as unit vectors. `T(n)` = the best by cosine, `m(n)` its
  margin over the second.

A `chord_change` is a peak of `HC` above `max(0.15, median + 6 MAD)` (over
+-2 s) **and** a different best template on the two sides, each held for
100 ms with `m >= 0.05`. The second condition is what refuses a chord
whose balance drifts as its high strings die.
`q_chord = clamp(HC / (2 * threshold), 0, 1) * clamp(m / 0.1, 0, 1)`.

Time: the centroid of `HC` over the part above 70 % of its peak,
`sigma = 12 ms`; if an `XF` candidate lies within +-25 ms, the time is that
candidate's and `sigma` its own (3 ms without pick evidence, the attack's
with). A long window cannot place an event to a millisecond and does not
have to: it says *that* the harmony changed and roughly when; the fine
functions say exactly when.

The same change with no pick and no `XF` candidate (a slid barre chord, a
volume swell) is a head with `sigma = 12 ms`: almost no weight in the fit,
a legitimate boundary.

### 3.5 Activity: entrances, exits and phrases

The design's silence rule (frame RMS under 3e-5) never trips on an
amplifier track: its idle noise sits 35 to 50 dB under the playing, not 90.

- **Floor.** Per track and per bin, `F_k` = the 5th percentile of `L_k`
  over the track [practice: minimum statistics, Martin 2001], and `F` the
  same for the 10 ms RMS level. The floor is trusted only when the level's
  5th percentile lies at least 20 dB under its 90th: a track played without
  a rest has no idle frames, and its quiet notes are not noise.
- **Activity measure.** Level alone cannot tell a quiet note from hum, so
  two measures, both relative to the floor:

      A_lvl(n)  = level(n) - F                                   dB
      A_spec(n) = (1/K) * sum_k max(0, L_k(n) - F_k - 0.7)       spectrum above the floor's own shape (0.7 = 6 dB in L)

  Hum, buzz and hiss are the floor's shape: `A_spec` is zero on them
  however loud the amplifier idles.
- **Bleed.** Whatever is more than 30 dB under the track's own loud level
  (its 90th percentile) is not this instrument: the active threshold is
  never lower than that. [hypothesis: 30 dB; M-G6]
- **Hysteresis.** Active from the first frame with `A_lvl >= max(12 dB,
  P90 - 30 dB - F)` and `A_spec` above its own `median + 6 MAD` of the idle
  frames; inactive again when `A_lvl < 6 dB` (or under the bleed line) for
  150 ms. Stretches of activity shorter than 60 ms are dropped (a gate
  opening on a cable noise).
- **Events.** `entrance` at the first attack within 50 ms after activity
  begins (its time and `sigma`), else at the crossing with `sigma = 10 ms`.
  `exit` at the crossing into inactivity, less the hold, `sigma` = a quarter
  of the time the level took from 12 dB to 6 dB above the floor, at least
  20 ms: an abrupt stop is sharp, a ring-out is not.
- **Phrases.** A *phrase* is a stretch of activity; two are separate when
  the gap between them is at least 400 ms. Three consequences:
  1. flux of every kind is zero on inactive frames (noise is not flux);
  2. a phrase of at least 4 beats and 8 strong heads gets **its own coarse
     lag** (6.2's per-region rule, applied to phrases as well: a part
     punched in later, or a guitar that plays only the choruses, carries
     its own offset);
  3. the gap is the cheapest and safest cut there is (5.2).

`q_entrance` and `q_exit` = `clamp((A_lvl at +100 ms, or -100 ms for an
exit, - 12) / 12, 0, 1)`.

### 3.6 Strums

A strum is one musical event whose strings sound 10 to 40 ms apart (a slow
rake, more). 4.2 keeps "the largest peak within +-30 ms", which on a strum
is the loudest string, anywhere in the spread. For a sustained unit:

- candidates chain into a **cluster** while each follows the one before by
  25 ms or less, up to 80 ms in all;
- the head is the **first** candidate of the cluster whose `XF` is at
  least 0.5 of the cluster's largest (a faint scrape or a finger noise
  before the strum is not the head);
- `start` comes from the first string, `end` from the last, and
  `spread = last - first` is recorded;
- `sigma_head = max(sigma of the first attack, spread / 8)`.

Why the first string: it is where an editor cuts (cutting any later is
cutting inside the chord) [practice], and it is measured the same way on
both guitars of a double. Whether the *heard* beat of a slow strum is its
first string, its last or between is not settled by anything I can cite
[hypothesis: M-G5]; `spread / 8` is the honest consequence: a 40 ms strum
is not known to be late by less than about 10 ms (`2 * sigma`, the gate of
6.4), so only its gross errors are corrected.

### 3.7 The key as a prior

*v2 (0.10): not built, not measured.*

The session key comes from the pitched units (5.5). It needs their chroma,
which 3.4 now computes per unit: compute it once, sum it for the key, then
use the key back on the labels.

- Templates: the seven diatonic triads, the power chords and the single
  notes on the scale's degrees score `* (1 + 0.15 * C_key)`.
- Pitch path: a frame candidate on a scale degree costs `0.1 * C_key` less.
- Only when `C_key >= 0.6`. It tilts a close call; it forbids nothing: a
  chromatic riff or a borrowed chord is still found, because the evidence
  term dominates.
- Validation: per unit, `in_key` = the share of note and chord heads on
  scale degrees. With `C_key >= 0.6` and `in_key < 0.5`, either the key or
  this unit's tracking is wrong: its `note_change` and `chord_change`
  heads take `q * 0.7`, and the report says "pitch reading unsure".

What the prior does not do: it does not move any head's time. Its effect on
timing is through which changes are believed. [hypothesis that it helps at
all on guitars: M-G4 compares head precision and recall with the prior on
and off; if it changes neither by 2 points, drop it.]

### 3.8 Hum and noise, in one place

| Disturbance | What handles it |
|---|---|
| Hiss and hum between phrases | inactive frames give no flux (3.5); no head is created under `A_lvl` 10 dB |
| Hum and buzz under the playing | steady bins give no flux; the floor is subtracted from the chroma; `PT`'s reference is a 40 ms maximum, above the buzz's 8 to 10 ms pulses |
| A hum's pitch (50 or 60 Hz) read as a note | the pitch range starts at 55 Hz, and a frame whose pitch is within 0.3 semitone of the idle frames' pitch and whose `A_spec` is under threshold is unvoiced |
| Noise gate opening and closing | an opening with no head within 50 ms and under 60 ms of activity is dropped; a closing is an `exit` |
| Fret squeaks and pick scrapes | a candidate with pick evidence but with `A_lvl` in the 100 ms after it under that of the 100 ms before is not an attack [hypothesis: real squeaks under high gain are loud; M-G1] |
| Bleed of another instrument | the 30 dB line (3.5); satellites (4.2b) |

## 4. Fusion: one list of heads

*Replaced for v1.1 by 0.4: the list is the existing detector's onsets,
filtered by activity, re-timed to the first string, plus chroma heads.
Rule 2 below (dropping candidates without evidence) is not built.*

Per sustained unit. Candidates: `XF` peaks (3.1), pitch transitions (3.3),
`HC` peaks (3.4), activity crossings (3.5).

1. **Merge.** Candidates within 30 ms of each other (40 ms when one of
   them is an `HC` peak) are one head; strum clusters first (3.6).
2. **Evidence.** An `XF` candidate with no pick evidence, no pitch
   transition and no chroma change within reach is **dropped** and counted
   (`dropped_candidates`). That is the flicker's last line: a flicker
   peak that survives 3.1 has nothing behind it.
3. **Time and uncertainty** from the most precise source present:

   | Source present | `time` | `sigma` |
   |---|---|---|
   | pick evidence | the timing band's peak of 4.2b near the `PT` rise (within +-4 ms) | as 4.3, from the high-band envelope (5.1); a strum's by 3.6 |
   | `XF` peak, no pick | the `XF_t` peak, else the `XF` peak | 3 ms |
   | pitch transition only | its middle | half its length, at least 3 ms |
   | `HC` peak only | its centroid | 12 ms |
   | activity crossing only | the crossing | 10 ms (entrance), 20 ms or more (exit) |

   "Sub-sample" is not claimed anywhere: the best position is a parabola
   through values 0.33 ms apart (4.2b), good to about a third of that on a
   clean attack (design 6.7). For a pitch or chroma change the time is the
   change's own, with its own, larger `sigma`.
4. **Kind.** Primary kind by precedence `entrance`, `chord_change`,
   `note_change`, `attack`, `exit`; the others as flags. So "a picked new
   chord" is `chord_change` with the `attack` flag, and its time is the
   pick's.
5. **Confidence.** `conf = 1 - (1 - q_pick)(1 - q_note)(1 - q_chord)(1 -
   q_entrance)`, the `q` of sections 3.2 to 3.5 (0 when absent), times the
   key factor of 3.7. Two independent kinds of evidence agreeing raise it;
   one weak kind alone stays weak.
6. **Strength.** For a sustained unit `strength = conf`. The flux height
   says little about a compressed signal; what the rest of the design asks
   of `strength` (0.3 to be matched and to be a cut candidate, 0.5 to be
   protected by I3) is how sure the event is, and that is `conf`.

The record extends the design's (4.3; additive, clean units fill the new
fields with their defaults):

    enum class HeadKind : std::uint8_t { attack, note_change, chord_change, entrance, exit };
    struct Onset {
        double peak, start, end;  float strength, sigma;  bool transient;   // as 4.3
        HeadKind kind;            // primary
        std::uint8_t flags;       // bit per kind also present; bit 5 muted; bit 6 strum
        float conf;               // 0..1, rule 5
        float spread;             // frames, 0 unless a strum
        float ring;               // level before over level after the head, 0..1 (5.1)
        float pitch;              // MIDI note after the head, 0 if unvoiced or a chord
        std::int8_t chord;        // template index after the head, -1 if none
    };

An `exit` is a boundary and never a timing anchor: it is not matched (6.2)
and has no target.

**Matching and weights** (6.2, 6.6) are unchanged in form. Weight
`w_i = h_i * c_i / sigma_i^2 * (muted ? 1.5 : 1)`: an attack at 0.7 ms
outweighs a slurred change at 6 ms by 70 to 1, which is the right ratio:
the slur is a place, the attack is a time. The reference's kit has no
kinds; a guitar head pairs with a kit onset as any onset does.

## 5. Cuts and joins

### 5.1 Geometry on a guitar

The join stays what 7.2 defines: before the head `o`, inside the tail of
what came before, both sides being the same audio `D` apart. Four things
change for a sustained unit.

- **`transient` from the high band.** `o.transient` when the full-band rule
  of 4.3 holds **or** the high-band (2 to 8 kHz) 2 ms envelope rises by
  9 dB over its *maximum* on `[peak - 30 ms, peak - 10 ms]` (a maximum, for
  the pulses of section 1). `start` and `end` then come from the band that
  declared it. Without this a picked note on a ringing distorted chord is
  "soft" and gets the weakest join the design has.
- **`ring`.** `ring = e_pre / e_max` of 4.3 (full band), 0 to 1: how loud
  the old sound still is under the new head. A chug after a muted gap reads
  near 0, an arpeggio note over ringing strings 0.5 or more.
- **Strums.** `start` is the first string's and `end` the last string's, so
  7.2's two inequalities keep every join out of the whole strum, and a
  replayed tail (`D > 0`) can never begin inside the previous strum.
- **Guards** `g_pre`, `g_post`, the 3 ms minimum fade and "prefer late" are
  unchanged.

### 5.2 Which join, by the kind of head

*v1.1 keeps only case Q and the existing cases as they are (0.5). The
slack rows are v2.*

Every join is an S-curve; the gate of 7.6 (`level_db <= 3.0`, `jump <= 3.0`,
`kink <= 2.5`) is unchanged and no threshold here is looser than the
design's.

| Head `o` | Case | Fade and `J` | Slack |
|---|---|---|---|
| after a gap (`entrance`, or any head whose previous 20 ms are inactive) | **Q: quiet** (new) | `J` at the quietest 20 ms of the gap within 7.2's range; 10 ms; when the gap is only hum, 20 ms if `rho >= 0.7` at some `J` (case P's rule) | none needed |
| `attack` flag and `transient` | T, as 7.3 | `min(room, 5 ms)`, as late as the geometry allows | none (7.4 rule 1) |
| `note_change`, no attack, the tail voiced (one pitch) | P through slack | as case P: the longest of 80, 60, 40, 20 ms that fits with `rho >= 0.7` | `cap = min(phase_slack_ms, T0 / 2 + 1 frame, sigma_o)` |
| `chord_change`, no attack | S, as 7.3 | 4 ms at the best value-and-slope match | `cap = min(phase_slack_ms, sigma_o)`, used only if it brings `rho >= 0.7` |

**Why not long fades on ringing chords.** The two sides of a join are the
same chord `D` apart. Their sum is a comb filter with notches every `1/D`
(every 100 Hz for 10 ms) for as long as the fade lasts: an 80 ms fade is
80 ms of flanging. A long fade is right only when the sides are in phase,
which the design already demands (`rho >= 0.7`, 7.3). A single note can be
brought into phase by slack: its period is short (2.5 ms at 200 Hz, 6 ms at
the low E), so `T0 / 2` of slack is always enough and always small. A
chord cannot: several strings, each with its own period and slightly out of
tune, have no common period short enough to slide by. So on chords the join
is **short and hidden**: 5 ms ending 1 ms before the pick, inside the
disturbance the pick itself makes. This is how guitars are edited by hand
[practice: cut just before the transient, a crossfade of a few
milliseconds]; that it is inaudible on a *clean* ringing chord with a soft
pick is the design's open M-D, and part B of the listening protocol decides
it per material (8.5).

**Slack and uncertainty.** The slack a join may take is bounded by the
head's own `sigma`: moving a piece by less than the uncertainty of where
its head is gives up no accuracy that was there. For an attack `sigma` is
under 1 ms, so the rule gives no slack, which agrees with 7.4's rule 1;
for a hammer-on at 4 ms it gives up to 4 ms, more than the half period a
lead note needs. 7.4's other rules stand: no slack on a piece whose wanted
shift is 0, never accumulated, one `eps` per piece.

### 5.3 What a cut costs

*v1.1 keeps only the first row (0.25 after a gap) and "an added head is
not a cut candidate" (0.5). The other prices are v2.*

The fit (6.6) is unchanged; only the factor that multiplies `gamma` is
finer. `beat_factor` still applies on top.

| Cut before | `material_factor` | Why |
|---|---|---|
| a head after a gap (case Q) | 0.25 | nothing sounding is touched: the safest cut, and a phrase should be free to take its own shift |
| an `attack` with the `chord_change` flag | 0.7 | the harmony changes there anyway: the ear is given a new event, not a disturbed old one |
| an `attack`, `ring <= 0.25` (chugs, staccato) | 1 | as a drum hit |
| an `attack`, `ring` 0.25 to 0.5 | 2 | part of the old sound continues through the join |
| an `attack`, `ring > 0.5` (let-ring arpeggio) | 3, and its join must pass `level_db <= 1.5` | strings ring through the join with a phase step; only a real error is worth it |
| a `note_change`, no attack | 1.5 | clean when slack finds the phase |
| a `chord_change`, no attack | 2 | the design's "soft" factor: a splice, masked only by the change |
| an `exit` | not a candidate | the cut belongs in the gap after it, which the next head's case Q provides |

Since a cut is made when the two sides' wanted shifts differ by more than
`tolerance_eff * sqrt(factor)` (single notes; 6.6), factor 0.25 cuts at
half the tolerance and factor 3 at 1.7 times it. [hypothesis: the factors'
values; M-G7. Their order is the claim; the listening protocol tunes the
sizes.]

"A join at an entrance, an exit or a chord change is the safest place" is
therefore built in as price, not as a rule that overrides the evidence: the
fit still cuts only where the timing says something is wrong.

### 5.4 Ringing through a cut

When a new note is picked while other strings ring on (arpeggios, open
chords), moving the new note moves the ringing strings' continuation with
it. Cut-and-slide cannot avoid that; a stretcher could, at the price of
8.8. What bounds the damage: the join sits under the new attack, the gate
measures it, `ring > 0.5` makes it expensive and holds it to 1.5 dB, and a
join that fails is not made (the pieces merge). What is lost when it is not
made is one note's correction, never the audio.

## 6. Two guitars: same source, and doubles

Two relations that look alike in a session and must be treated oppositely.

| | Same source | Double |
|---|---|---|
| What | one performance through two paths: DI and amplifier, two microphones on one cabinet, a re-amped copy | two performances of one part, usually panned left and right |
| Note-to-note timing between them | identical to a fraction of a millisecond; one constant lag | scattered by 5 to 30 ms [practice] |
| Waveforms | related (correlated, perhaps through a non-linearity) | unrelated: never in phase, never combing |
| Must | get **identical** edits (they comb otherwise) | be edited **separately**, each to its own heads |

### 6.1 Telling them apart

*The statistics are replaced by 0.6 (`tight` for same source; a rhythm
test, the denser side's share and chroma agreement for doubles). The
prefilter, the coarse lag and the spectrum test below stand.*

Cheap first, over the units' head lists, not their audio:

1. Prefilter: both units have at least 8 strong heads, counts within 30 %
   of each other over their common active time.
2. Coarse lag between the two units' `XF` curves, as 6.2 (correlation of
   detection functions, never of waveforms, between different takes)
   [practice: audio-to-audio alignment works on features; Mueller 2015],
   searched over +-40 ms.
3. Pair the heads mutually at that lag (6.2's pairing). `share` = paired
   over the sparser side's count in common active time; `s_pair` = 1.4826 *
   MAD of the paired differences.

| `share` | `s_pair` | Verdict |
|---|---|---|
| >= 0.8 | <= 0.7 ms | **same source**: no two performances are that alike |
| >= 0.8 | 0.7 to 2 ms | same source if the waveform test below passes, else treated as same source and marked "unsure": the harmless side (identical edits to two doubles only forgo corrections; separate edits to a DI and its amplifier comb) |
| >= 0.7 | > 2 ms | candidate **double**: confirmed by tone, below |
| otherwise | | unrelated |

Waveform test (the design's 8.6, kept): GCC-PHAT on three 2 s excerpts at
8 kHz. For a DI against its distorted amplifier the peak is lower than
between two microphones: a non-linearity keeps the correlation with its
input but scales it down [practice: Bussgang's theorem, exact for Gaussian
input, approximate here], so the 0.5 of 8.6 may fail on a true pair
[hypothesis: M-G8]. Hence the head statistics decide and the waveform only
refines: `tau` (the constant lag) from the heads' median, then from the
PHAT peak within +-1 ms of it when that peak is at least 0.2.

The design's 8.6 searches +-20 ms; a re-amped or modelled track can be 25
to 40 ms behind its DI when the round trip was not compensated. The search
is +-40 ms here; the `s_pair` condition is strict enough to carry the wider
span.

A double must also be the same instrument: the two units' long-term spectra
(third-octave levels over active frames, each normalised to its mean)
within 6 dB RMS of each other, and `low_u` within 0.15. A bass playing the
guitar's rhythm is not its double.

Names and pan positions are not used: they are hints that are wrong often
enough, and the measurements are available.

### 6.2 Same source: one unit, one anchor

Linked units are fitted as one unit (8.6). Two additions.

- **Members are aligned before their flux is summed** (refines 4.5):
  `XF_u(n) = sum_m XF_m(n + tau_m)`. A DI 7 ms ahead of its amplifier
  otherwise gives every head two bumps. `start` is still the earliest and
  `end` the latest over the members, in real time, so the joins protect
  every member's attack.
- **The anchor.** Head times are read on one member, the *anchor*: the
  member that is heard. That is the unmuted member with the highest
  playback level (fader gain times its measured level, read from the
  session as the analysis already reads the tracks); a muted DI is never
  the anchor. If the amplifier is what plays, its attacks are what is put
  on the beat, not the DI's 7 ms before them.

The lag itself is **reported and never changed**: "plays 7.3 ms after
`DI`". Closing it changes the tone of the blend (the two paths' phase), and
it may be intended. Offering "align the amplifier to its DI" as its own
confirmed action is later scope.

I2 holds over the linked unit: identical `J_k`, `d_k`, `L_k`.

### 6.3 Doubles: leader and follower

*`lag_LR`, `gap_LR`, the `keep_feel` rule, exits and the one-side warning
are v1.1. Leader and follower targets are v2 (0.6).*

What "tight" means between two doubles is two numbers, both over the
paired heads:

    lag_LR  = median of (t_L - t_R)                    a constant: one side leads
    gap_LR  = root mean square of (t_L - t_R - lag_LR)  the looseness

- `lag_LR` is not feel. A side that is constantly 5 to 30 ms early pulls
  the stereo image to its speaker [practice: the precedence effect, Haas
  1951]. It is corrected whenever it exceeds the tolerance.
- `gap_LR` is the character of a double. Different takes are never in
  phase, so tightening them does not collapse the width (that comes from
  the waveforms being different, not from the timing). What looseness
  adds is size; what it costs, on chugs, is a flam, from about 15 to 20 ms.
  [practice for the direction: heavy styles are edited to a few
  milliseconds, others are left loose; hypothesis for the figures]

No new setting is needed for the looseness: it is the tolerance. Both
doubles are aligned to the same targets, each note within `tolerance_eff`,
so after the pass `gap_LR <= 2 * tolerance_eff` on corrected notes: 3 ms in
Tight, 10 ms in Natural, 20 ms in Loose. Tight is right for palm-muted
metal; Natural is the recommendation for anything else double-tracked, and
the user page should say so. [hypothesis: M-G9]

What a double adds is a **target where the reference has none**. A riff's
syncopations often fall where the kit plays nothing; in v1 those notes are
unmatched and ride with their piece, each guitar on its own, and the two
drift apart exactly there.

- The **leader** of a double group is its unit with the lowest `dev_u`
  against the reference (ties: the lower track index, for I9). It is
  fitted first, against the reference only, as any unit.
- A **follower's** head that has no reference target within `W_i` is
  paired with the leader's paired head, and its target is the leader's
  head *where the leader's plan puts it*: `t_leader + d_piece`. Weight
  0.7 of a reference pairing. Where the reference has a target, the
  follower uses the reference, like the leader.
- This takes precedence over the virtual grid targets of 6.2 (v1.1).
- More than two takes (quad tracking): one leader, every other unit
  follows it.
- Where the leader is inactive (3.5) the follower has the reference only.
  A double that enters two bars after the other, or leaves earlier, is
  handled by that alone; its entrance is a head and pairs like any other.

Why leader and follower rather than meeting in the middle: the midpoint
cuts both takes where one cut on the looser take does it, it moves the
better take toward the worse, and it needs the pair's common error against
the reference interpolated between sparse notes. Rejected.

**`keep_feel` on doubles.** Each unit keeps its bias against the reference
by definition (6.4), which would also keep `lag_LR`. For a double group
the bias kept is the group's (the weighted mean of its units' biases):
the part sits where the players put it, and the two sides are level with
each other. The report shows what was removed: "`Gtr R` was 8 ms behind
`Gtr L`".

**Exits** of doubles are reported, not aligned: "`Gtr L` stops 180 ms
before `Gtr R` at bar 17". Moving an exit by sliding would move the notes
before it; matching releases is a trim with a fade, a different edit and
later scope.

**One side only.** If one unit of a double group is applied and another is
left alone for a confidence reason, the group carries a warning: "`Gtr L`
was aligned, its double `Gtr R` was not: check the stereo image". The
applied one is not withdrawn: against the reference the pair is tighter
than it was.

## 7. When the detector is not sure

Three levels, decided per unit and, for the coarse lag, per phrase.

**A. Note by note.** As the design: `C_unit >= 0.5`, no veto.

**B. Offset only.** The heads are not clear enough to trust one by one, but
the unit's lag against the reference is. All of:

- the coarse lag of 6.2 computed on `XF` has exactly one candidate (rule
  3; never rules 4 or 5), with `C(l0) >= 0.3`;
- the unit cut into 2 to 4 blocks of at least 8 bars (or its phrases):
  every block's own lag is within 3 ms of `l0`. If they disagree it is not
  a constant: level C, with the blocks' lags in the report;
- `|l0| > max(tolerance_eff, 3 ms)`: a correlation lag is known to 1 or
  2 ms and the pass does not nudge by its own noise;
- `keep_feel` is off (with it on, the bias is what is kept: nothing to do).

Then every region of the unit (or of the phrase) moves by `-l0`, rounded.
No cut, no join, no crossfade: the audio is slid, I1 holds trivially, and
the worst outcome is a constant error, which is what there was before.
Shown as "moved as a whole by 11.5 ms: notes not clear enough to align one
by one".

*Decided since: the owner accepted this level, on by default (ADR-0353
guitar amendment A1; 0.5).* This contradicted ADR-0353 as written ("a unit under 0.5 is listed and left
alone"), so it is a **proposed amendment** (section 10, A1). Until the ADR
is amended the level is built behind the setting `offset_only`, default
**off**, and the report always carries the figure, so the operator can do
by hand what the pass would have done: "about 11.5 ms behind as a whole".

**C. Left alone.** Byte-identical playlists (I6), with the reason. New
reasons for sustained units, beside the design's:

| Condition | Reason shown |
|---|---|
| fewer than 8 heads with `conf >= 0.3`, or under 1 per 4 beats, in a unit that is active | "sustained: no clear note starts" |
| heads found, more than half of them without pick evidence and with `sigma > 6 ms` | "note changes found, too soft to time" |
| blocks' lags disagree by more than 3 ms and level A failed | "timing varies and the notes are not clear: left alone" |
| `kappa_u < 4` and more than half the candidates were dropped (section 4, rule 2) | counted in the report (`dropped_candidates`), not a veto by itself |

Per unit the report gains (schema 2, additive, with the design's section
11): `detector` (`flux` or `excess`), `contrast` (`kappa_u`), head counts
by kind, `dropped_candidates`, `octave_dropped`, `in_key`, `phrases` (start,
end, lag), `link_kind` (`same_source`, `double`), `leader`, `lag_to_link`,
`gap_to_link` before and predicted after, `offset_only`. Join `case` gains
`quiet`.

## 8. Validation

Additions to the validation document; its principles hold (known truth on
whole frames, SplitMix64, no wall clock, residuals from the truth with the
per-note control, free notes).

### 8.1 Generator `gtr`

*Corrected by 0.7: the pick, the idle noise, the gate, GG2, GG4, GG5.*

Replaces `guitar` for everything except G11 and S28. Deterministic, cheap
(a delay line per string, not a sum of sines), and physical enough that the
events of section 2 arise from the model instead of being painted on.

**Strings.** Six, E2 A2 D3 G3 B3 E4 (82.41, 110, 146.83, 196, 246.94,
329.63 Hz), option drop D. Each is an extended Karplus-Strong loop
[practice: Karplus and Strong 1983; Jaffe and Smith 1983]: a delay of
`round(fs / f)` frames (whole frames: no interpolation, and the rounding
detunes each string by a few cents, which is what makes real chords beat),
a one-pole low-pass in the loop (highs die first) and a loss per pass set
for a decay to -60 dB in 4 s open, 0.25 s palm-muted (with the loop
low-pass lowered to 1.2 kHz when muted).

**Events**, each with a time in whole frames that is the truth:

| Event | Model | Truth |
|---|---|---|
| pick | for 6 ms before `t` the string's loop gain is 0.6 per pass (the pick rests on it: the level dips); at `t` the delay line is refilled with seeded noise low-passed by the velocity (soft 1.5 kHz, hard 5 kHz), comb-filtered for a pick position at 1/7 of the string; plus 2 ms of noise high-passed at 2 kHz, 20 dB under the string's peak | `t`, kind `attack` |
| strum | picks on the listed strings at `t + spread * i / (n - 1)`, each +-15 % by the seed, in whole frames; down or up | `t` of the first string, `spread` |
| hammer-on, pull-off | the delay length changes at `t` with no refill; a hammer adds a 1 ms low-passed tap 25 dB down | `t`, kind `note_change` |
| slide | the delay length steps one fret every `dur / frets` | the end of the slide, a wide truth window (its whole length) |
| bend, vibrato | the delay length modulated (linear interpolation of the read position): bend to a whole tone over 120 ms, vibrato 5.5 Hz +-30 cents | **no event** |
| mute, stop | loop gain 0.5 per pass from `t` | `t`, kind `exit` when nothing sounds afterwards |
| rest | nothing | activity truth from the events |

**Pickup and DI.** The strings' sum, plus hum (50 Hz and harmonics 2 to 40
at `h^-0.7`, option 60 Hz) and white hiss, both *before* the amplifier:
-55 and -75 dBFS at the DI. `gtr_di` returns this.

**Amplifier** `amp(x, gain)`: high-pass 100 Hz; gain (clean 2, crunch 12,
high 80); `tanh(x + 0.1) - tanh(0.1)` (asymmetric: even harmonics); a
second stage `tanh(4 y)` for the high setting (cascaded stages compress as
an amplifier does); cabinet: high-pass 80 Hz, +4 dB peak at 2.5 kHz,
second-order low-pass at 5 kHz; output peak at -6 dBFS; optional latency in
whole frames; optional gate (-45 dB, 2 ms open, 80 ms close). The two
non-linear stages run at four times the rate, with one fixed FIR table in
the test header for up and down (60 dB stop band), so every platform gets
the same aliasing: almost none. Biquads by the usual cookbook formulas.

**Takes.** A second take of the same part is another seed for the pick
noise, the velocities (+-3 dB) and the per-string strum offsets, plus the
deviations the scenario asks for: unrelated waveforms, the same notes.

**The generator is tested too** (`gtr` self-tests, printed and asserted),
so that it cannot become unrealistic unnoticed:

| # | Property | Assert |
|---|---|---|
| GG1 | clean single note | level rises at least 20 dB within 5 ms of `t`; decays to -60 dB in 2 to 6 s open and 0.15 to 0.5 s muted |
| GG2 | high-gain held chord | crest factor at most 6 dB; over 20 ms windows the level moves by at most 3 dB across a re-picked chord, outside the 6 ms pick dip |
| GG3 | pick under high gain | the 2 to 8 kHz band at the pick over its 40 ms maximum before: **printed**, not asserted. It is the quantity M-G1 compares with real stems |
| GG4 | flicker | the `LF` autocorrelation of a held E power chord has its first peak at 24.3 +- 1.4 ms: the diagnosis of section 1, reproduced on the new generator |
| GG5 | idle | high-gain idle noise between -45 and -30 dBFS; the same through the gate under -70 |
| GG6 | double | two takes of one part: the waveform correlation at any lag within 40 ms is under 0.2; a DI and its `amp`: head differences within one frame |

When real stems arrive (8.5), the same six figures are printed for them and
the generator's parameters are moved until each synthetic figure lies
inside the real stems' middle half. Until then GG3 is a guess with a
number.

### 8.2 Scenarios

*Restated in part by 0.8 (scoring windows, 24 s scenes, G1b in rows, G1f,
what is v2).*

120 bpm, 4/4, 48 kHz, 16 s, reference = `kit` with no deviation, defaults
(Tight), unless said. "High gain" is `amp(gtr_di, 80)`, "clean" `amp(.., 2)`.
Residuals `r_i` and free notes as the validation's section 1. Detection is
scored against the truth list: a head is *found* when a head of
`conf >= 0.3` lies within 10 ms of it (25 ms for a `note_change` or
`chord_change` with no attack; the slide's own window), *false* when it
matches no truth event.

**Detection, one scenario per kind** (written first, shown failing on the
current detector, which reads 133 for 15 and 0 for 15):

| # | Scene | Assert |
|---|---|---|
| G1a | attacks: palm-muted eighths on the low E, high gain, 8 bars | recall >= 0.97, precision >= 0.97; every head `attack`, `transient`, at least 90 % `muted`; `kappa` printed |
| G1b | power-chord riff: two-string fifths E5 G5 A5 C5 D5, eighths and quarters, high gain, chords ringing into each other | recall >= 0.95, precision >= 0.95; at least 90 % of the heads where the chord differs from the one before carry `chord_change`; a re-picked identical chord carries `attack` only |
| G1c | chord changes on ringing open chords: Em G D A C, one per half bar, strum of 20 ms, let ring; clean, then high gain | one head per strum (recall >= 0.95, precision >= 0.95, counted on strums, not strings); `chord_change` on >= 90 %; template after the head equals the truth on >= 80 % (printed per chord) |
| G1d | legato lead, **no attacks**: hammer-ons and pull-offs on one string, eighths, high gain; one picked note per bar | `note_change` recall >= 0.9 and precision >= 0.9; the pitch after each head within 0.5 semitone of the truth on >= 90 %; `octave_dropped` printed; time error median <= 6 ms, 90 % within 12 ms |
| G1e | held notes: four whole notes with vibrato, one with a whole-tone bend, high gain | the four picks found; **no** head of `conf >= 0.3` inside any held note (the bend may give one, where it arrives, with `sigma >= 20 ms`, never matched as strong) |
| G1f | held chord: one E major chord for 8 bars, high gain, hum, then the same clean | exactly one head with `conf >= 0.3` (the strum). This is the measured failure: 133 |
| G1g | entrances and exits: three phrases of 2 bars separated by rests of 2 beats, a stop (`mute`) ending the first, a ring-out ending the second; high gain, hum, gate off, then on | 3 entrances and 3 exits, no other activity; entrance time within 1.5 ms of the first pick; exit within 30 ms (stop) and within 150 ms (ring-out, printed); 3 phrases; no head in any rest |
| G1h | strum spread: G1c with each strum's spread drawn from 10 to 40 ms, down and up | the head is the first string within 2 ms on >= 90 % of the strums; `spread` within 5 ms of the truth on >= 80 %; one head per strum |
| G0 | control: eighths with no deviation, as `click`, `gtr_di` single notes, clean single notes, high-gain chugs, high-gain strums (spread 0, then 20 ms) | printed: each material's median head position less the click's. Asserted: DI, clean and chugs within 1.5 ms of the click (the validation's control bound); strums printed |

**Alignment:**

| # | Scene | Assert |
|---|---|---|
| G2 | palm-muted eighths, high gain, `jitter(20 ms, 40 ms)` | applied. At the default `min_piece_beats` 0.75 an eighth is not free (250 ms against 375 ms): all notes `dev_after <= 0.75 * dev_before`, as S6b. With `min_piece_beats` 0.5 every note is free: median `abs(r)` <= 2 ms, 90 % within 4 ms; cuts at >= 0.6 of the notes over the tolerance; every join case T or Q; I3, I4, I7 |
| G2b | power-chord riff of G1b in quarters with a syncopated eighth every second bar (over 80 % free), `jitter(15 ms)` | applied; free notes: median <= 2 ms, 90 % within 4 ms; at least 70 % of the cuts are before a head with the `chord_change` flag when the truth allows either |
| G3 | open chords of G1c (clean, then high gain), strum 25 ms, `piecewise` offsets of +-8, +-15, +-25 ms at four chords plus `jitter(6 ms)` | applied; on the first string's truth: median `abs(r)` <= 3 ms, 90 % within 6 ms; no join inside any strum's `[start, end]`; every join `level_db <= 1.5` when `ring > 0.5`; the output's minimum level over any 20 ms within 1.5 dB of the source's (no hole) |
| G4 | clean arpeggio: eighths across the strings of Em and C, let ring, `jitter(12 ms)`, `min_piece_beats` 0.5 | applied; median <= 2.5 ms, 85 % within 5 ms; joins as G3; `skipped_joins` printed. If over a third of the joins are skipped, that is the finding of 5.4 with a number |
| G5 | lead line, high gain: per bar two picked notes, two hammer-ons, a held note with vibrato; `jitter(15 ms)` on every note start | applied; picked free notes: median <= 3 ms; slurred notes: median <= 6 ms; **every join's head is a true note start** (cut precision >= 0.95, none inside a held note); joins before a `note_change` are in phase (`rho >= 0.7`) with `abs(eps) <= sigma` of that head; I11 with the 6 ms bound |
| G5b | the legato line of G1d, each slurred note's time `jitter(15 ms)`, no picked note at all | applied or left alone with "note changes found, too soft to time"; if applied: median <= 6 ms and I10; never a join with `rho < 0.7` and no gate failure |
| G6 | doubles with different feel: the G2b riff twice (two takes), L `jitter(8 ms)` and `bias(+6 ms)`, R `jitter(14 ms)` and `bias(-4 ms)` | linked as `double`, never `same_source`; leader L; after: `abs(lag_LR) <= 1.5 ms`, `gap_LR <= 3 ms` over free notes; each against the kit as G2b; on the syncopations the kit does not play, R's residual against L's *final* position: median <= 3 ms, and L is not moved there |
| G6b | G6 with the Natural preset | no piece is cut for a note within 5 ms of its target; `gap_LR` after is under 10 ms and **over 2 ms** (the looseness is kept, not flattened); `abs(lag_LR) <= 5 ms` |
| G6c | G6 with `keep_feel` | the group's bias (+1 ms here, by the weights) is kept within 1.5 ms on both; `abs(lag_LR) <= 1.5 ms` |
| G6d | a double entering and leaving: R plays bars 3 to 6 only, L all 8; R stops with a `mute`, L rings on | R has one entrance and one exit, each within the bounds of G1g; R follows L only in bars 3 to 6; R's first note is corrected like any free note; the report carries the exit difference; nothing of L's plan differs from L analysed alone |
| G6e | not doubles: a `bass` playing the G2b rhythm beside the guitar; and two guitars playing different riffs | not linked |
| G6f | one side unclear: R replaced by `pad` over the same bars | L applied, R left alone, the group warning shown |
| G7 | DI and amplifier, ungrouped: `gtr_di` and `amp(gtr_di, 80)` with latency 0.5, 2.9, 7.31, 12 and 30 ms (whole frames), the performance with `jitter(12 ms)` | linked `same_source` at every latency; `tau` within 0.25 ms of the truth (0.7 ms if only the heads could measure it: printed which); identical edits (I2 over the pair); the lag between the two tracks, by cross-correlation, the same before and after, exactly; with the DI muted the *amplifier's* heads end on the kit (free notes as G2b); with the amplifier muted, the DI's |
| G8 | hum and noise: G2 and G3 with hum raised 15 dB, 50 then 60 Hz, gate off then on, and 4 bars of rest in the middle | no head in the rest; the bounds of G2 and G3 unchanged; the rest is its own gap: any cut there is case Q |
| G9 | false corrections: (a) G1f in time; (b) G2 with `jitter(0.4 ms, 1 ms)`, seeds 1 to 20; (c) G1c in time, seeds 1 to 20; (d) one note held 16 s with vibrato; (e) idle amplifier noise only; (f) tremolo-picked thirty-seconds (62.5 ms apart) in time | (a) (b) (c): not applied, "already in time", false-correction rate 0 over the seeds; (d): "sustained: no clear note starts" or "too few clear notes"; (e): no head, left alone; (f): not applied, or no shift over the tolerance |
| G10 | offset only: the old `guitar` (constant level, no pick) in chords of two bars, `offset(+14 ms)`, `offset_only` on | level A fails (too few heads); moved as a whole by -14 +- 2 ms, no cut, no join; with `offset_only` off: left alone and the report says "about 14 ms behind as a whole" (+- 2); with `keep_feel`: untouched. G10b: the first half +14 ms, the second -6 ms: never one constant shift |
| G11 | the organ case (was S12): the old `guitar`, chords at constant level, pick off, `piecewise` offsets | heads found as `chord_change` (recall >= 0.9, G1's 25 ms window); **never a wrong correction**: every applied piece's shift within 6 ms of the truth, or the unit is left alone or moved by level B; joins pass the gate. See 8.3 for why this is no longer 2 ms |

Invariants on every applied G scenario: I1, I3 (a strum is one onset; a
head of `conf >= 0.5` is played exactly once), I4, I6, I7, I8, I9, I10; I11
with the validation's 6 ms for guitar.

### 8.3 What changes in the existing validation, and why no bound is loosened

- **Generators.** `gtr`, `gtr_di`, `amp` are added. `guitar` stays under
  its name for S28 (the key) and for G10 and G11.
- **S6, guitar leg.** Was the `guitar` chords at two per bar; becomes `gtr`
  high-gain strummed chords at two per bar. Its bound is unchanged (median
  <= 4 ms, 85 % within 8 ms).
- **S12** ("`guitar` chords at constant level, pick off: the same
  thresholds as S11", 2 ms relative to the control). Split:
  - **S12a**: `gtr` high gain, ringing chords, picked, the same offsets:
    S11's thresholds unchanged (2 ms; every join level <= 1.5 dB, jump <=
    2x, kink <= 2.2; no hole).
  - **S12b** = G11: the constant-level, no-pick signal.

  The 2 ms of S12 was asserted on a signal that has no event to time to
  2 ms: its only cue is a spectral change spread over a 93 ms analysis
  window, and the design's own rule (6.4) forbids correcting inside
  `2 * sigma`. The bound was mine and was a design error, like the "32
  bars" of the validation's first draft; nothing measured motivated it and
  nothing measured is being excused. On the signal a guitar actually
  produces (S12a) the 2 ms stands. On the artificial one the assertion
  becomes the one that matters there: detected, and never wrongly moved.
- **S24, S29** use `gtr` (clean strums). Bounds unchanged.
- **I11**: unchanged (6 ms for bass and guitar).
- **Control table**: gains the rows of G0.

### 8.4 Runtime

The owner's budget stands: 40 tracks of 5 minutes within 180 s on 4 cores.
Measured today by the implementer: 37 to 105 s. Estimates [derived from
operation counts, to be replaced by the printed stage times]:

| Addition | Work | Estimate |
|---|---|---|
| `XF`, `XF_t`, `PT` | a running maximum per bin on frames already computed | 5 to 10 % of the flux stage |
| Activity and floor | percentiles of values already computed | under 1 s in all |
| Pitch track | one FFT of 512 per 5.3 ms at 11 kHz: 56,000 per track | 0.3 to 0.5 s per track on one core |
| Chroma, centroid, templates | one FFT of 1024 per 5.8 ms: 52,000 per track | 0.5 to 0.8 s per track on one core |
| Fusion, strums | linear in the candidates | negligible |
| Linking | head lists, not curves: `O(heads)` per pair after the prefilter; PHAT on the few pairs that pass | under 2 s in all |

Pitch and chroma run only on sustained units and on units with `low_u`
over 0.5 (the bass): typically 8 to 12 of 40, about 3 s of wall time on 4
cores. Worst case, all 40 sustained: about 50 s of one core, 13 s of wall
time. Total projected: **at most 125 s** from the 105 s end of today's
range. Memory: three more curves per track (under 3 MB each for five
minutes); the chroma is 12 floats per 5.8 ms (2.5 MB); nothing holds a
track.

The pairwise linking must not correlate the 780 pairs' full curves (about
10 s of one core): the prefilter and the head lists are the point.

Printed by the existing 40-track run, not asserted in a PR: the new stages
as lines of their own, and a variant of the session with 16 `gtr` tracks
(8 doubles, 4 with a DI). If the total passes 150 s, the lever is the
pitch hop (10.7 ms halves it; a slur's `sigma` floor is 3 ms either way),
never dropping a detector silently.

### 8.5 Real recordings: what to ask the owner for

Synthetic material proves the logic; only real stems can prove the
thresholds marked hypothesis. Nothing is committed to the repository.

**To collect** (24-bit WAV at the session rate, 60 to 120 s each, raw: not
edited, not quantised, not time-aligned by hand; with the same session's
drums or click):

1. high-gain palm-muted rhythm, **double-tracked** (two takes, separate
   files);
2. the same take as **DI and microphone** recorded together, plus one
   re-amped or modelled copy with its latency left uncompensated;
3. crunch open-chord strumming, let ring;
4. clean arpeggios, let ring;
5. a high-gain lead with bends, vibrato, hammer-ons and slides;
6. a single-coil guitar with audible hum, with and without a noise gate,
   including the rests;
7. one deliberately loose take and one tight take of the same part;
8. a drop-tuned or seven-string rhythm part.

**The request that matters most: record every take with a DI beside the
amplifier.** The DI's pick attacks are unambiguous, so the DI's heads are
the truth for the amplifier track: detection precision and recall and the
timing-error distribution of every detector on real distorted audio, with
no person annotating anything.

**Known truth without annotation**, per stem:

- *perturb and recover* (the validation's part A, step 2): cut a tight
  stem at 20 to 40 known heads with the product's own edit operations,
  shift the pieces by known amounts within +-30 ms, run the pass against
  the untouched drums: recovery, cut precision and recall, exactly;
- *known latency*: nudge a copy by a known number of frames; and for item 2,
  the interface's or the modeller's stated latency, or a click looped
  through the same path on a spare channel;
- *known drift* (a copy resampled by a few tens of parts per million):
  cut-and-slide cannot correct drift inside a note; the test is that the
  pass *reports* it (blocks' lags disagree, section 7) and never applies one
  constant.

**Printed per stem**: GG1 to GG6 (to calibrate the generator), `kappa`, the
flux's flicker period, the pick's high-band rise (M-G1), head counts by
kind against the DI truth, `dropped_candidates`, `octave_dropped`, `in_key`,
the join census by case with `ring`, the share of joins skipped.

**Listening** (the validation's part B, with guitars named): ABX of joins,
12 excerpts each, for: case T on high-gain chugs; case T with `ring > 0.5`
on clean arpeggios; slack joins on a lead; case S at an unpicked chord
change; case Q in hum. Then doubles before and after in Tight and Natural,
blind: which is wider, which is tighter, which is preferred.

## 9. Scope

### v1.1-guitar: build now, in this order

*Replaced by 0.10.*

Two PRs, both in `plugins/analyze` (one context, one gate each), the first
complete without the second.

**PR 1: guitar units are detected and aligned.**

0. Measure first (no code kept): `kappa` and the flux autocorrelation for
   every existing synthetic material (M-G0, and the gap 3.1 needs).
1. `gtr`, `gtr_di`, `amp` and the GG self-tests (8.1).
2. G1a to G1h and G0 written and shown failing.
3. Activity, floor and phrases (3.5); `XF`, `XF_t`, the `kappa` switch
   (3.1); `PT` and `muted` (3.2); strums (3.6).
4. Pitch track (3.3) and chroma (3.4), the key prior (3.7); fusion and the
   extended record (4).
5. Joins: high-band `transient`, `ring`, case Q, the cost table, slack
   bounded by `sigma` (5).
6. G2 to G5, G8, G9, G11, S12a; S6, S24, S29 on `gtr`; the user page.

**PR 2: two guitars.**

7. Linking by head statistics, same source with `tau` and the anchor
   (6.1, 6.2); doubles with leader and follower (6.3); G6, G7.
8. Level B behind `offset_only` (7); G10. On by default only after ADR-0353
   is amended (A1).

Risk grade for the plan: steps 3 to 5 touch the shared onset path of every
unit through the `kappa` switch: **high** (a mistake there breaks the
scenarios that pass today), senior tier; the generator and its tests are
medium.

### Later

- `XF` for every unit and `LF` retired, once the whole suite is measured on
  it (one path).
- Cutting inside sustained sound where no head exists; drift inside a held
  note (the design's v3, stretch).
- The strum's heard beat (M-G5) instead of its first string.
- "Align the amplifier to its DI" and "match releases" of doubles, as
  actions of their own.
- Acoustic guitar (body resonance, no compression: probably a clean unit
  already; unmeasured), twelve-string, tremolo picking, slide guitar.
- Sequence alignment (DTW on chroma and `XF`) for a double played with a
  different rhythm (the design's v2).

## 10. Not known, and what settles each

| # | Assumption | Measurement |
|---|---|---|
| M-G0 | The flicker is the chord's `f/2` period under a short window (section 1) | Autocorrelation of the flux over a held chord of the current generator: first peak at 24.3 ms for E. One hour, before building |
| M-G1 | A pick shows 6 dB or more in 2 to 8 kHz over the 40 ms maximum, after a high-gain amplifier; `muted` separates at 10 dB; squeaks are told apart | GG3 on real stems, against the DI's heads as truth (8.5). The largest unknown in this document |
| M-G2 | `kappa` separates clean from sustained with a gap; threshold 4 | Print for every synthetic material now, for real stems later |
| M-G3 | The tree's pitch tracker serves 55 to 1400 Hz on distorted guitar at 0.3 to 0.5 s per track; octave slips are bridged by the rules of 3.3 | G1d and G1e; time it on 300 s. Supersedes the design's M-F |
| M-G4 | The key prior improves labels without costing recall on chromatic material | G1b to G1d with the prior on and off; a chromatic variant of G1b; drop the prior if neither precision nor recall moves by 2 points |
| M-G5 | The first string is the right head of a strum; `spread / 8` is the right uncertainty | Listening: strums aligned by first string, by last, by the level's centre, against a click, blind |
| M-G6 | 30 dB under the track's loud level separates bleed from playing; 12 and 6 dB hysteresis | Real stems recorded in a room with drums; G1g on them |
| M-G7 | The cost factors of 5.3 (0.25, 0.7, 1, 1.5, 2, 3) | The ABX of 8.5 by case; a case that is heard gets a higher factor or loses its cut |
| M-G8 | A DI and its distorted amplifier correlate enough for PHAT to refine `tau` | G7, then item 2 of 8.5; the head statistics carry the decision either way |
| M-G9 | `gap_LR` of 3 ms (Tight) is wanted on chugs and 10 ms (Natural) elsewhere; removing `lag_LR` is always wanted | The blind doubles comparison of 8.5 |
| M-G10 | Slow beats between slightly detuned strings (a few Hz) do not read as chord changes | G1f passes on the detuned generator; real held chords from 8.5 item 3 |
| M-G11 | The runtime estimates of 8.4 | The printed stage times |

Proposed amendments to ADR-0353 (proposals: the ADR binds until amended):

- **A1.** A unit under 0.5 may be moved as a whole by its coarse lag when
  the conditions of section 7 (level B) hold; never cut. Default until
  decided: off, the figure reported.
- **A2.** Same-source linking decided by head statistics, search +-40 ms,
  the lag reported and unchanged (6.1, 6.2): refines the design's 8.6.
- **A3.** Doubles: a linked kind of its own, leader and follower (6.3).
- **A4.** Report schema 2 gains the fields of section 7.

## 11. Literature

Cited from memory, not fetched today.

- Bello, Daudet, Abdallah, Duxbury, Davies, Sandler. A tutorial on onset
  detection in music signals. IEEE TSAP, 2005.
- Boeck, Widmer. Maximum filter vibrato suppression for onset detection.
  DAFx, 2013 (SuperFlux).
- Stowell, Plumbley. Adaptive whitening for improved real-time audio onset
  detection. ICMC, 2007.
- de Cheveigne, Kawahara. YIN, a fundamental frequency estimator for speech
  and music. JASA, 2002.
- Mauch, Dixon. pYIN: a fundamental frequency estimator using probabilistic
  threshold distributions. ICASSP, 2014.
- Harte, Sandler, Gasser. Detecting harmonic change in musical audio. ACM
  Multimedia workshop, 2006.
- Fujishima. Realtime chord recognition of musical sound. ICMC, 1999.
- Martin. Noise power spectral density estimation based on optimal
  smoothing and minimum statistics. IEEE TSAP, 2001.
- Karplus, Strong. Digital synthesis of plucked-string and drum timbres.
  CMJ, 1983. Jaffe, Smith. Extensions of the Karplus-Strong plucked-string
  algorithm. CMJ, 1983.
- Bussgang. Crosscorrelation functions of amplitude-distorted Gaussian
  signals. MIT RLE report 216, 1952.
- Knapp, Carter. The generalized correlation method for estimation of time
  delay. IEEE TASSP, 1976 (GCC-PHAT).
- Haas. The influence of a single echo on the audibility of speech. 1951
  (the precedence effect).
- Mueller. Fundamentals of Music Processing. Springer, 2015 (chroma,
  feature-based alignment).
- Verhelst, Roelands. An overlap-add technique based on waveform
  similarity (WSOLA). ICASSP, 1993.
