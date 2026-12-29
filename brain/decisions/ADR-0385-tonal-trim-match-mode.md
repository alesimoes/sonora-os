# ADR-0385: Tonal Trim "Match", a static point-by-point timbre match

Status: Proposed, 2026-12-24 (Accepted when its PR merges). Travels with the code.
Plan: `planning/plans/tonaltrim.match_mode.md`. Extends ADR-0333; the adaptive mode is untouched.

## Summary

Owner, 2026-12-24: use the plugin we already have; make it reach the resolution a guitar
timbre needs. AS Tonal Trim gains a `mode` parameter (Adaptive = today, Match). Match steers
the track's long-term spectrum to a target file point by point, at equal loudness, through ONE
fixed linear-phase FIR (8192 taps at 44.1/48 kHz, declared latency taps / 2 = 4096, exact),
so the timbre moves and the notes do not. It is a new engine (`match_engine.h`), not a new
quality of the adaptive core: no 24-band decider, no per-hop FIR, no change to any adaptive
output or golden.

## Decisions

- Resolution (measured design, the finisher point-resolution study): band 80 Hz - 6 kHz,
  smoothing max(1/48 octave, 10 Hz) (about 215 independent points), control grid 1/96 octave
  (598 points), STFT 16384 (2.9 Hz bins). The grid is a `MatchGridSpec`; `kMixMatchGrid`
  (20 Hz - 20 kHz, 5103 points) is declared for the mix finisher and exercised by a test.
- Per point: gain = clamp((target - measured) x weight x depth, +-range), after a long-term
  exponential mean of the bin powers (30 s default, a running mean at the start), a level
  match over the grid (equal mean power) and a short moving average; fading to 0 dB over about
  half an octave beyond the band; the average and the gains freeze on silence.
- Tonal guard (new, needed by the plan's "notes are not copied" test): a point more than a
  few dB off the mean level of the octave around it is a partial or a gap of a held note, not
  a resonance; its weight falls as 1 / (1 + (d / 2.5 dB)^6) and the octave mean is used.
  Without it a 65 Hz harmonic series against a flat target is boosted by the whole range in
  its gaps (offline model: +12 dB).
- The FIR is designed by frequency sampling, Hann windowed, run by the zero-delay partitioned
  convolver of `common/dsp` (two kernels, both always fed, crossfaded over 4096 samples), so
  latency = taps / 2 exactly. The work is spread over successive 256-sample chunks (analysis,
  gains, design, install), nothing allocates; the FIR changes at most every `update_seconds`.
- Target file: the same JSON plus an optional `weight` array (0..1), up to 16384 points,
  resampled onto the grid in log frequency; the one `target` slot feeds both modes
  (the adaptive reader still takes only <= 128 points and no weight).
- Parameters appended (ids never move): `mode` (reconfiguring: read at prepare, latency changes
  there), `match_range` (0.5 - 12 dB, default 6), `match_average` (1 - 600 s, default 30).

## Consequences

- Match costs two partitioned convolutions per channel plus one 16384-point FFT per 8192
  samples; the ADR-0011 3.5 figure is a measurement to take on the target machine
  (bench_tonaltrim does not cover Match yet), and the 4096-sample latency is not live-monitoring
  material: it is a mixing and mastering mode.
- `depth` is shared with the adaptive mode and defaults to 50 %: Match at the default applies
  half the correction. Changing the shared default would move the adaptive mode's default
  output and goldens, so it is not changed here; set Depth to 100 % for a full match (a
  Match-only default is a follow-up if the owner wants it).

## CPU class: measured, and the fix (2026-12-24)

`bench_native_tonaltrim_match` on an i7-11800H, 60 s, 22500 blocks of 128 at 48 kHz, first
version: mean 57.6 us, p99.9 261.2 us, max 458.2 us, against class C's 150 and 300 us
(quality.json). The mean was fine; the top 0.1% of blocks were the FIR redesign (30 in 60 s).
Fix, all inside the engine so the sound is unchanged:

- Every transform and long loop became a slice: `SlicedFft` (a pausable radix-2 FFT, tested
  against `dsp::Fft`), the real-FFT packing written out, the gains in pieces, the magnitude
  exponentials in pieces; one slice of at most `kMatchSliceUnits` (4096) work units per step.
- One step per 128 samples, on the half of the convolver's 256-sample block that its own block
  transforms do not use.
- The kernel is written a few partitions per step (`ConvolutionKernel::begin_set` /
  `set_partition`, `set()` is exactly the two) into the kernel whose crossfade weight is 0; the
  4096-sample crossfade and the exact latency taps / 2 are unchanged.
- A job takes about 55 steps (7000 samples) against 64 steps per analysis hop.

Expected, not measured: no block carries more than a slice (an estimated 15-25 us) over the
convolver's own cost, so p99.9 and max should fall to the mean's neighbourhood. If the re-run of
the bench still misses the class, Match has to be gated off (a compile-time switch hiding
`mode` = Match) until an eco setting meets it; none is added now.

## Amendment 1: learn, then hold; why the first Match did not converge (2026-12-24)

On the owner's session Match made a guitar bus worse against its target (mean point error
3.44 dB without the plugin, 3.72 dB with it, while the offline script predicted 2.7 dB). Read
back from the code, without measuring, in order of weight:

1. The tonal guard threw away the timbre. Any point more than about 2.5 dB off the mean of
   its octave was replaced by that mean (4 dB off kept 5.6 %; at most 1.6 dB of any deviation
   survived), so nothing of the track narrower than an octave was ever corrected: a cabinet's
   notch reads exactly like a held note's partial in one spectrum.
2. It was a moving EQ. The average was exponential with the `match_average` time constant
   (1 s on that session), a FIR was redesigned from it every 2 s and applied to the next 2 s
   of different notes; every second was level matched by its own power; rests above -60 dBFS
   were measured as music; a bounce started from zero and its first FIR came from one 0.34 s
   frame. "ONE fixed FIR" in the Summary was not true: nothing was ever held.
3. The target file capped the result before the plugin ran: its weights averaged 0.35, and
   gain = difference x weight leaves 65 % of every difference in place.
4. The sign and the level match were right (target - measured, both at mean power 0 dB over
   the same 598 points), and so were the FIR and the latency.

Decisions (owner, 2026-12-24):

- **Learn, then hold.** The measurement is the running mean of every frame learned from.
  Under 8 s of signal (`kMatchLearnMinSeconds`) the FIR is flat, so a short clip or a bounce
  that starts mid-song is never worse than no plugin. From 8 s a FIR is designed every 2 s
  from the mean so far. At `match_average` of signal (default still 30 s; never under 8 s,
  so the 1 s .. 8 s end of the control all means 8 s) the measurement is held: the analysis
  stops and one FIR stays, redesigned only when the target, the depth or the range changes.
  Moving `match_average` learns again. `MatchEngine::reset()` keeps a held measurement.
- **What is not learned from.** Silence (`kSilencePower`, as before) and any frame 25 dB or
  more under the loudest frame learned so far (`kMatchGateRatio`: rests, hiss, tails). A
  frame 25 dB over everything before it means everything before it was such a rest: the
  learning starts again from that frame.
- **The guard is for a short measurement only**: whole up to 9 s of signal, off from 11 s.
  On a long one the notes have moved and what stands off the octave is the instrument. The
  plan's "notes are not copied" test now holds for a measurement held at 8 s.
- **The held measurement is state.** `sonora::native::StateData` (sdk `state_data.h`) carries
  it in the SDK state under `"data"` (598 integers, thousandths of a dB, locale-proof);
  `save_state` / `load_state` round-trip it and a loaded instance starts converged. OPEN: the
  DPF bundle saves parameters and file paths only, so in the plugin host a reload or a bounce
  still learns again (flat for 8 s, then held). Carrying `"data"` there needs
  `DISTRHO_PLUGIN_WANT_FULL_STATE` and a `getState` in `plugins/native/format`, and the
  engine has to flush the insert's state after the hold; both are separate tasks.
- **Smoothing** is max(1/48 octave, 20 Hz), in the plugin and in `tools/timbre_match.py`
  (10 Hz before): still far under the 65 Hz harmonic spacing of a drop-C guitar.
- **`match_range`** spans 0.5 .. 18 dB, default 12 (was 0.5 .. 12, default 6); it is the only
  ceiling on a point's gain.
- **`match_depth`** (appended, 0 .. 100 %, default 100) is Match's own depth; `depth` stays
  the adaptive mode's with its 50 % default and goldens, and Match ignores it. This replaces
  the "Depth to 100 %" consequence above.
- **Weights**: the plugin's meaning is unchanged (0 leaves a point alone). The script now
  writes 1 where the references agree within 3 dB and 1 / (1 + ((spread - 3) / 2)^2) above;
  on the spreads of the first target file that is a mean of 0.86 (328 of 598 points at 1)
  against 0.35.
- **The bar** is the error to the target smoothed over 1/6 octave, mean under 1 dB, once
  held; the point-by-point error is a diagnostic (songs differ 2-3 dB between themselves).
  `native_tonaltrim_match_converge` scores it with the script's metric.

Not done here: a notice when Match has no usable target, or when the adaptive mode is handed
a file only Match can read (it then runs Neutral). A processor has no channel to say so
outside a failed file load, and refusing the load by mode would break a restore, where the
file arrives before the parameters. It needs a status the engine and the editor read.
Also not done: `mode` set on a running instance applies only at the next activation.

CPU: nothing is added per block (four integer compares in the processor). A design costs
what it did; once held there is no analysis at all, so the steady state is two partitioned
convolutions per channel. Not measured after this change.

## Amendment 2: it never stops learning (2026-12-24)

Amendment 1 passed every synthetic test and failed on the owner's session. Bounce from 110 s,
`match_average` 30 s, scored over 150-190 s: error to the target 2.39 dB smoothed in bypass,
3.70 dB with the plugin. The plugin moved 80-160 Hz by +0.3 dB and everything from 160 Hz to
6 kHz by -1.7 to -5.3 dB, where the track needed +0.6 / -1.0 / -0.8 / -1.4 / -1.2 / -0.5 / +2.8 dB.

Cause, read from the code and those figures (not measured again):

- There is no peak or unity normalisation of the FIR: the magnitudes are 10^(gain / 20) as
  designed, and the level match is the script's (mean power over the same 598 points). The
  range clamp and the weights cannot make that pattern either.
  `native_tonaltrim_match_profile` (1) pins this: a loud low band and the owner's seven-band
  profile come out band by band within 0.5 dB.
- The measurement was held after 30 s, so it was the balance of 110-140 s, kept for the rest
  of the song. Mean power over 80 Hz - 6 kHz is carried by the low band (about half of it sits
  in 80-160 Hz for a pink-like guitar). A section whose low band is 6 dB weaker than the
  long run therefore reads, once level matched, as "lows 2 dB short, everything else 4 dB
  over": exactly the shape seen. The same test file reproduces it: (2) fails on amendment 1
  with the two filters 4 dB apart.

Decision: the measurement is the mean of everything heard since the learning started, every
frame with the same weight, and it never stops. What stays from amendment 1: flat under 8 s,
the rest and hiss gate, the guard fading out between 9 and 11 s, `match_average` as the
control that forgets. What changes:

- `match_average` is now when the measurement counts as **settled**: from then on it is what
  the state keeps, and a new FIR is installed only when a gain has drifted 0.1 dB
  (`kMatchSettledStepDb`), which the mean of ever more signal does ever more rarely. Checks
  stay every 2 s; nothing is "held".
- The state carries the weight of the measurement (`match-learned 2 <points> <frames> ...`).
  A restored measurement is a prior of that many frames; what is heard next is averaged into
  it. `reset()` keeps the measurement.
- Consequence for a bounce that starts mid-song without a saved measurement: the first 8 s
  are flat, and the filter then follows the mean of what the bounce has played so far, so
  early sections still colour it until enough has been heard. Only a state saved after a
  full pass makes an offline render equal to playback, and the plugin host does not carry
  that state yet (amendment 1, OPEN).
- If the insert is not the last on its bus, Match matches its own input, not the bus output:
  anything after it moves the result away from the target by exactly its own response.

CPU: the analysis runs for good again (as before amendment 1, where the bench measured
p99.9 about 110 us); a restored prior costs 598 multiply-adds per design. Not measured.

## Amendment 3: level by design, coverage, roles (2026-12-27)

Plan native-finishers-v2 (sections 1.1 and 5.1); the usability review of 2026-12-27 heard the
level jump when the first filter came in, and 8 to 12 dB of broadband gain from a reference
that stopped at 1 kHz. **None of this has been built, run or measured yet**, the CPU class
included; the bars in `test_match_level.cpp` are targets.

- **Level.** The level match of the grid (equal mean power per point) is not equal loudness.
  Every design now carries one broadband gain that keeps the K-weighted power (BS.1770) of the
  measured signal, counting what lies outside the band. It replaces the 3 s running gain in
  Match, so nothing rides the programme. `match` (Level match) is on for a new insert.
  `match_level`, not a control, is 0 in a state from before it: that session keeps the running
  gain, or none, exactly as it was, and the engine's schedule is then unchanged.
- **Coverage.** Points a reference does not reach get weight 0 (fading in over 1/4 octave
  inside its edge) and both level matches are made on the covered points alone. Under one
  octave in common, Match stays flat. The file still loads (refusing it would refuse the whole
  saved state); two meters, `ref_low` and `ref_high`, let the editor say it for as long as it
  is so. This changes how an old session with such a file sounds: the broadband gain goes.
- **Roles.** `role` picks the grid (`match_roles.h`), 80 Hz - 6 kHz (None, Guitar) to
  20 Hz - 20 kHz (Mix, at 96 points per octave; `kMixMatchGrid` is still not wired). The FIR,
  and so the latency, is the same. The measurement's size names its grid: another role learns
  again. Recordings are measured over 20 Hz - 20 kHz; None and the adaptive mode get the same
  points as before.
- **State.** The measurement's text is `match-learned 3` (the four outside powers appended);
  2 is still read.

## Amendment 4: the lock (2026-12-28)

Owner: the guitar's timbre changes during the song. Amendment 2's mean never stops moving, and
while it is young it moves a lot. `match_lock` (off by default, appended) holds the correction.

- **What is held.** The filter in use and the measurement it was designed from, not the latest
  one: a settled measurement may be up to 0.1 dB ahead of the filter. Nothing is analysed; a
  change of target, depth, range or level match is designed from the held measurement.
- **Locked early.** Under 8 s of signal there is nothing to hold: Match learns until its first
  correction and holds that. The same after a change of `role` or `match_band`.
- **`match_average`** forgets nothing while locked.
- **State.** A locked measurement is saved even when it has not reached `match_average`, and
  prepare() designs its filter whole, so a locked session has it from the first sample. The
  text keeps 0.001 dB per point.
- **Not held.** The running gain of a session with `match_level` 0 (from before amendment 3)
  still follows the programme: a broadband level, not the timbre.

## Amendment 5: the Learn button, Low cut and High cut (2026-12-29)

The owner approved AS Tonal Trim with the essentials on the front: Learn,
Amount, Low cut, High cut, the applied curve and a level-matched before and
after. Everything else is behind Advanced.

- Learn sets Match, the File target (when a reference is loaded) and
  `match_lock`, and raises `match_take` (appended, not automatable, 0). A
  step up forgets the measurement and learns again; the lock takes the first
  correction, at 8 s of signal (amendment 4). A step down (an undo) keeps what
  is held. The first block after prepare() only reads the count.
- `match_low`, `match_high` (appended, 20 Hz and 20 kHz): Match's correction
  fades to 0 dB over half an octave outside them. At the defaults the design
  is unchanged.
- While the lock waits, the `trim_rms` meter reads -1 to -2 for the progress:
  the eight meter slots of the wire are the limit.
