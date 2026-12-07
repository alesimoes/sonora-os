# ADR-0357: Valve stage: one shared triode/pentode gain stage for the colour processors

- Status: Accepted (contract, plan `plugins.valve_drive` PR-4). The
  processors that adopt it (PR-5 to PR-9) fill in their measured numbers.
- Date: 2026-12-07
- Plan: `planning/plans/plugins.valve_drive.md`
- Amends: none. Builds on ADR-0011 §2.1 (triode and pentode models), §3.3
  (harmonics from the modelled device), §3.5 (CPU classes).
- Protocol, session format, plugin state: none. No processor's sound
  changes with this ADR.

## Summary

The colour processors (tube, saturator, vari-mu, the opto unit's output
stage, the tube EQ's makeup, the tape electronics) each grew their own
gain stage, and an audit found them aliasing, carrying DC to the output
through large makeup, and changing level with drive. This ADR fixes one
shared stage in `common/dsp`, `ValveStage`, which every one of them will
compose, and the contract test that holds it to the real-time rules.

## Decision

1. **Header and place.** `common/dsp/include/sonora/dsp/valve_stage.h`,
   with `pentode.h` and `adaa.h` beside it; each file under 500 lines. It
   stays in `common/dsp` and adds no module edge (ADR-0007), no platform
   header (ADR-0008 §1).
2. **Facade.** `ValveStage` (behind `ValveStageApi`):
   `prepare(sample_rate, max_block, oversample_factor)` sizes everything;
   `process(float* io, n) noexcept SONORA_RT`, one channel in place;
   `set_drive_db`, `set_bias`, `set_reference_level_dbfs`,
   `set_auto_level(bool)`, all real-time safe and smoothed;
   `latency_samples()`, exact, in base-rate samples.
3. **Composition**, per channel: drive and reference scaling, the
   `Oversampler`, the valve, a one-pole DC blocker at 5 Hz **inside the
   oversampled domain**, optional supply sag (first-order, from the
   `SupplyCircuit` values), decimation, makeup.
4. **The valve**, chosen at prepare by `ValveStageConfig`:
   - triode circuit: the existing `TriodeStage` (Dempwolf or Koren law);
   - pentode circuit: new `PentodeStage`, Koren 1996's pentode equation on
     the output transformer's reflected load line;
   - curve (either device): the device's static load-line curve,
     tabulated in prepare from its operating point and played back with
     first-order antiderivative anti-aliasing (Parker et al., DAFx-16;
     Bilbao et al., IEEE SPL 2017). The eco path, and the vari-mu stage's.
5. **Levels.** A sine whose peak is the reference level (default
   -18 dBFS) drives the grid with 0.25 V peak at 0 dB drive. With auto
   level, makeup is the static curve's RMS gain at the drive in use, so the
   reference sine comes back at its own level; without, it is the inverse
   small-signal gain, so the clean level is unity.
6. **Bias** shifts the static paths' operating point (asymmetry, even
   harmonics); the output is referenced to the curve at that bias, so a bias
   move does not step the DC. The triode circuit sets its bias with its
   cathode resistor; `set_bias` does not change it, and its makeup is
   read at bias 0 so a bias move cannot change its level (review B1).
   Because makeup compensates the bias shift, ValveStage is not the
   vari-mu seam: the push-pull pair and the remote-cutoff law are the
   vari-mu slice's (PR-6), built over `ValveCurve`.
7. **Latency** is the oversampler's round trip. The curve path adds ADAA's
   half sample at the top rate (0.5 / factor of a base sample), not a whole
   sample at any factor; it is documented, not reported to PDC.
8. **Real time.** Everything is sized in `prepare`; `process` and the
   setters do not allocate, lock, log or throw. `process`, `reset` and the
   setters belong to the audio thread (one owning thread); `process`
   before a successful `prepare` leaves the buffer untouched. The pentode
   solver stops at 1 µV of load-line residual; its worst case over the
   whole input range is 9 iterations per top-rate sample (measured, held
   by a test that counts iterations, never time). A non-finite input sample
   resets the stage and silences its block. Denormals are flushed through
   `DenormalGuard` (`src/arch/`).
9. **Parameters.** Only published equations. The default pentode values
   are nominal and labelled so; a processor that voices a pentode replaces
   them with a fit to published datasheet curves, provenance in
   `brain/research`. No maker or valve-brand names in code or shipped
   strings.
10. **Fake.** `FakeValveStage` for host and processor tests: fixed
    latency and the real stage's level semantics (unity with auto level
    on, the drive's gain with it off); it refuses factors outside
    {1, 2, 4, 8} as the real stage does.

## Acceptance

`ctest -L dsp -R valve_stage`: pentode law against Koren's equation,
the stage on its load line, ADAA alias reduction against naive and
against the exact solve on the plan's tone (5 kHz, -6 dBFS, 48 kHz),
the DC blocker, sample-rate independence (44.1, 48, 96 kHz),
block-size independence (bit-identical), latency measured equal to
reported at 1x/2x/4x/8x, non-finite recovery, the fake. RTSan clean on
`process` (micro build with `--rtsan`).

## Consequences

- The colour processors migrate one by one (plan PR-5 to PR-9), each
  holding its own sound to its golden numbers.
- A full supply-coupled solve, the output transformer's reactance and the
  pentode's datasheet fit stay with the processors that need them.
