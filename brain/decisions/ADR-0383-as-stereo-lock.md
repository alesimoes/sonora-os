# ADR-0383: AS Stereo Lock, per-band balance and correlation correction on the bands' sum

Status: Accepted (dsp-engineer for the architect, 2026-12-19; plan
`planning/plans/as-stereo-lock.md`). Owner request: on the Main bus of a metal
mix, the top octaves lean right (+2.9 dB at 8-12 kHz, +5.8 dB at 12-16 kHz) and
the low-mid correlation is low (0.16-0.44 at 160-250 Hz).

## Summary

- §1: `stereo_lock` (AS Stereo Lock) measures, in six bands, the L/R level
  imbalance and the correlation, and corrects them slowly. It only evens out
  or narrows; it never widens, delays or phase-shifts anything.
- §2: Always, in stereo, `out = sum_b band_b + MIX * sum_b (corrected_b -
  band_b)` on a six-band `dsp::LrBank` (LR4, cascade, all-pass sum, zero
  latency). Neutral (no band correcting) and MIX 0 output the bands' sum: the
  splitter's all-pass phase, no level change. Bit-exact only in BYPASS and in
  the mono layout. `kMaxCrossoverBands` goes 4 -> 6; AS Multiband is unchanged
  (its golden is the proof). `LrBank::retune` moves the crossovers with the
  state kept; `LrBank::flush`/`finite` serve the per-block guard.
- §3: Balance: half the soft-dead-banded imbalance on each side, opposite
  signs, clamped to MAX, then a power renormalisation so P_L'+P_R' = P_L+P_R.
- §4: Correlation: feed-forward from the band's input powers, side gain
  `k = clamp(sqrt(E_M (1-t)/(1+t) / E_S), 1-AMOUNT, 1)`, M untouched. k <= 1 is
  structural; a second cap undoes any side energy the balance stage added.
- §5: Attack/release one-poles on the correction (dB) and on k, gains every
  32 samples, linear per-sample interpolation; crossovers retune every 32.
- §6: Per-band telemetry as four six-point curves (balance in/out,
  correlation in/out), not meters: the contract has eight meter slots.
- §7: Latency 0 reported; the all-pass's phase delay is not buffering (as the
  imager, AS Multiband and AS Bass Mono).

## Context

A bus whose image leans one way in one region, or whose low-mid is so
decorrelated that it collapses in mono, is fixed today by hand with a
multiband imager and an EQ per side. The owner asked for a processor that
does it by itself on the Main bus, with no pumping, and that leaves good
material alone. Out of scope by design: widening, Haas or phase tricks, a
linear-phase mode, and an external sidechain (plan section 1).

## Decision

### Algorithm

Two channels through one `LrBank` (the same coefficients by construction),
crossovers 150, 400, 2000, 8000, 12000 Hz by default, ordered by
`order_crossovers` (ratio 1.25, at most 0.45 fs). Per band, per sample, two
one-pole trackers of P_L, P_R and P_LR (WINDOW, 50-500 ms): one on the band
input (it drives the correction), one on the corrected band (the meters'
"out"). Below -90 dBFS on both sides there is no reading: targets hold, and
the meters publish the no-reading sentinel (Amendment 1).

Every 32 samples, per band:
1. `d = 10 log10(P_R / P_L)` (positive: right louder, `StereoImage`'s sign).
   Soft dead band: 0 up to THRESHOLD T, `|d| s(u)` with the smoothstep
   `s(u) = u^2 (3 - 2u)`, `u = (|d| - T) / T` on [T, 2T], `d` above 2T: no kink in
   value or slope, and a large imbalance is corrected fully (a `d - T` ramp
   would leave T behind, beyond the plan's +-0.7 dB).
2. Target `c = soft_deadband(d) / 2`, clamped to +-MAX, through the attack
   (|c| growing) or release one-pole. Gains `a = 10^(c/20)` on L, `1/a` on R,
   times `n = sqrt((P_L+P_R) / (P_L a^2 + P_R / a^2))`. c within 1e-4 dB of a
   zero target snaps to exactly 0 and the gains are exactly 1.
3. With the balanced powers E_L, E_R, E_LR: if their correlation is below the
   target t, `k* = sqrt(E_M (1-t)/(1+t) / E_S)` clamped to [1-AMOUNT, 1], else 1;
   attack when k falls, release when it rises; within 1e-6 of a target of 1 it
   snaps to 1. The estimate uses the input's powers only, so the stage has no
   feedback loop and cannot pump.
4. Cap: when the balance gains are not 1, `k <= sqrt(E_S,in / E_S,balanced)`.
   Anti-correlated, unbalanced material (L = x, R = -x/2) has its side energy
   raised by the balance stage (g_L g_R = 1.25 there); the cap takes it back, so
   the band's side is never wider than it came in.

Per sample the three gains are interpolated linearly across the block and
`dL = (g_L - 1) L + (k - 1) S1`, `dR = (g_R - 1) R - (k - 1) S1` with
`S1 = (g_L L - g_R R) / 2`: exactly 0 when the gains are exactly 1, and
`dL + dR = (g_L - 1) L + (g_R - 1) R`, so the correlation stage never moves
L + R. A band whose gains were and are exactly 1 is skipped. OUTPUT is
exactly 1.0 at 0 dB; BYPASS is the base's latency-compensated crossfade.

Mono layout: a copy of the input (bundle `PASSTHROUGH_MONO`, as AS Bass Mono).

### Why not a delta form

The plan first asked for `out = in + MIX * sum_b (corrected_b - band_b)`, for a
bit-exact idle with no all-pass phase. Measured, it corrects the wrong way:
a band's signal is not in phase with the same region of the dry input (the
cascade's band b is LP_b times the earlier HPs and the later all-passes;
around 12 kHz its phase is near 180 degrees), so `in + (g - 1) band` has the
gain `1 + (g - 1) H_b(f)`, which lowers what g raises: the +5.8 dB test band
read +9.15 dB out. Adding the corrections to the bands' sum puts each in phase
with its band. A hybrid (wire when idle, sum when engaged, crossfaded) was
built and dropped (coordinator, 2026-12-19): halfway through the fade the
two cancel at the crossovers, and the phase switching in and out is worse
than a constant all-pass, which no one hears as a level change.

### Real time

All state is fixed arrays sized at compile time (6 bands, 2 channels);
`prepare` only computes coefficients. `process` allocates nothing, locks
nothing, logs nothing (the suite counts heap calls in `process`; RTSan runs it
in the micro build). Trackers flush values below 1e-30 to 0 once per block,
on top of the base's flush-to-zero. Divisions are guarded with `!(x > lim)`
forms so a NaN takes the safe branch. A crossover change is a coefficient
change on running trapezoidal SVFs (`LrBank::retune`), never a reset, so a
live sweep neither clicks nor restarts the filters.

### Tests

`dsp_stereo_lock` (stand-alone, the SDK and the plugin only) and
`native_stereo_lock` (the harness: non-finite input, reset, denormals,
zipper on a centred and on an engaged skewed tone, goldens at 44.1/48/96 kHz,
CPU, latency 0). The behaviour suite holds plan section 7: bit-exact bypass
and mono layout; neutral and MIX 0 the bands' sum with no level change; mono passthrough; the +5.8 dB band
corrected to +-0.7 dB at 44.1 and 48 kHz with band power held to 0.1 dB and
MAX respected; correlation raised toward but never past the target, bounded
by AMOUNT, mono sum unchanged; k <= 1 and the side never wider on five
adversarial and random materials; gain ripple under 0.1 dB on steady noise;
attack and release within 20 %; already-good material within 0.05 dB per
band; the six-band sum flat; a live crossover sweep finite and with no heap
call; silence and tails finite, telemetry frozen and within 0.2 dB / 0.02 of
a direct measurement.

## Consequences

- The balance stage changes L+R by exactly what evening out the imbalance
  requires; the power renormalisation keeps each band's weight. Users who want
  the mono fold untouched turn BAL off per band (the correlation stage alone
  never moves it).
- The stereo output always carries the bank's all-pass phase (no magnitude
  change, no latency), neutral included. An engaged band's correction is
  shaped by its band filter: it acts in its own region and fades across the
  crossovers.
- `kMaxCrossoverBands` = 6 grows `LrBank`'s state arrays for every user;
  AS Multiband's output is bit-identical (its golden).
- Telemetry carries per-band readings as curves; the editor (plan slice B)
  reads `balance_in`, `balance_out`, `corr_in`, `corr_out`, six points each,
  low band first.

## Amendment 1 (2026-12-19): the meters' no reading

The panel's spec shows `--` for a band with no signal, and the DSP froze its
readings below -90 dBFS. A NaN cannot carry "no reading": the telemetry block
(`contracts/plugin` `set_curve`) writes a non-finite point as 0 and counts it
in `rejected`, and 0 reads as a balanced band. So a point with no reading is
the finite sentinel `kNoReading` = -1000 (`stereo_lock.h`), far outside every
curve's range, also before the first audio. The editor treats any point at or
under -500 (and NaN) as no reading (`stereo_lock_layout.h`
`kStereoLockNoReading`). The correction targets still hold under the floor;
only the meters changed. Test: `test_silence_and_telemetry` (sentinel under
the floor, no point rejected).

## Amendment (2026-12-27): v2

`law` 0 is the algorithm above, kept bit for bit for saved sessions. New inserts run `law` 1
(proportional narrowing, per-band timing, mid/side compression, solo and monitor), and the telemetry
curves are regrouped by unit: `balance`, `correlation`, `width`, `reduction`. See ADR-0388.
