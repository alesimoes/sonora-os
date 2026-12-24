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
