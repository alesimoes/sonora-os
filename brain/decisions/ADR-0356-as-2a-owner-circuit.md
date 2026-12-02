# ADR-0356: AS-2A, a native plugin that follows the owner's circuit

- Status: Proposed (plan: `planning/plans/plugins.as-2a-owner.md`)
- Date: 2026-12-02
- Amends: ADR-0011 section 3.3 (adds a circuit-level opto model); no other ADR
- Protocol / session / state layout: none. A new processor id, no change to
  any contract (see "Contract question").

## Summary

The owner's own hardware is called AS-2A and its schematic (rev 2.2) is not
the circuit of the reissue manual that the existing `opto` plugin follows: it
has an input transformer, a 68k/68k pad with a Limit switch, the optical cell
as a shunt, a 12AX7 gain stage, a concertina phase splitter, a push-pull
triode pair into a 3200:600 transformer, and a tube side chain that drives
the electroluminescent panel. The existing model has no tube audio path.

Decision: a new native processor `org.sonora.as2a` (directory
`plugins/native/as2a`, display name "AS-2A") models that circuit, signal path
and side chain, as a solved circuit; the existing processor
`org.sonora.opto` stays exactly as it is, as a second, selectable plugin
renamed on screen to "AS-2R" (reissue); its id, parameters, presets, states
and golden files do not change. Reused: `OptoCell` (the T4B cell and EL
panel), `TriodeStage`'s Koren law, `OutputStage` with the Jiles-Atherton
core. New in `common/dsp`: the input pad, the concertina, the side-chain
amplifier and the pentode driver. The audio path runs at 4x oversampling in
standard and high, at 1x with table-evaluated tubes in eco (the default, 0
samples of latency, ADR-0011 amendment 3). CPU class B (the Tube class).
The tests hold the model to ngspice netlists of the owner's circuit and to
the measurement bars in section 6. GAIN is an output make-up after the
output transformer (the drawing has none); the rev 2.2 "proposed changes"
are not modelled.

## Context

The owner asked for the AS-2A "exactly this circuit", with the faceplate of
his hardware (left GAIN, right PEAK REDUCTION, centre VU with a warm
backlight, LIMIT/COMPRESS and METER toggles, a red pilot, a power switch, a
round badge). The repository already ships `opto`, shown as "AS-2A": a
model of a reissue manual's cell, attenuator and side chain, held to ngspice
on its own equations (`brain/research/native-opto-n2.md`). The owner's
circuit differs where it matters to the sound: tube stages and transformers
in the audio path (the colour), a tube side chain (the control law), the
rectifier and supply (sag). His private ngspice study of the audio path
found the first numbers: gain 28.9 dB with the cell at 50 %, the
concertina at only 0.09 mA with 1.2 % THD at -21 dBu, the push-pull pair at
about 15 mA and 3 W per side with a 12AU7 stand-in, a 3200:600 transformer
reflecting 17k plate to plate. The drawing does not name the output tubes
or the pentode, and the Peak Reduction pot's signal source is not drawn
(research note, section 5).

## Decision

1. **A second processor, not a mode of `opto`.** `org.sonora.as2a`, native
   id `as2a`, LV2/VST3 uid `SNa2` (mono `SMa2`) (the implementer confirms
   they are unused). The reissue processor keeps its id and behaviour; its
   display name and the catalog and help entries change to "AS-2R" so two
   plugins never carry one name. Saved sessions refer to ids, so none is
   touched.
2. **Circuit blocks** (map and values in `brain/research/as-2a-owner-circuit.md`):
   input transformer (turns ratio 0.5, leakage as a filter, linear in v1);
   68k series, 68k shunt, 10k with the Limit switch; `OptoCell` as the shunt
   at the V1 grid; V1 12AX7 with its 1k || 330u cathode and the .033/1M
   coupling; V2 concertina (22k/22k) with .047/1M couplings; V3A/V3B
   push-pull triodes with 330 || 330u cathodes into `OutputStage` with the
   3200:600 turns (17.07k reflected for 600 ohm), the JA core and the
   sagging 220 V rail; the side chain: pot, 470p, 4.7k, the paralleled
   double triode with its 1k unbypassed cathode, .022, the HP switch, the
   4.7k stopper, the pentode driver, .022 into the EL law.
3. **Physical versus approximated.** Physical (solved from the circuit per
   sample): every drawn R and C, the Koren triodes and pentode with grid
   current, Miller capacitance, cathode bypass, the supplies' sag (series R
   and reservoir C), the cell's two-trap photoconductor and the EL law, the
   transformer's hysteretic core. Approximated: transformer T1 (linear),
   T2's core data (not in the drawing; the existing parameter set), the tube
   parameter sets for V3A/V3B and the pentode (stand-ins), the choke (a
   series resistance), the heater and ground noise (not modelled), the cell
   constants (the reissue model's, until a cell measurement exists), the VU
   (a scaling of the cell's light or of the output, not a circuit).
4. **Tube law.** Koren, the law the owner's study and `TriodeLaw::Koren`
   use. Evaluation: Newton per sample at the oversampled rate in standard
   and high; a precomputed table (built in `prepare()`, never on the audio
   thread) with bicubic interpolation in eco. A static waveshaper is
   rejected (research 4.2).
5. **Parameters** (ids new, but the same names where the control is the same,
   so the editor and the mix assistant reuse their lists): `peak_reduction`
   0..100 % (the pot), `gain` -12..+24 dB (an output make-up after the
   output transformer; the drawing has no gain control; the compression is
   not affected, as in the reissue model), `mode` compress/limit (the Limit
   switch: closed = compress, bypassing the 10k), `hp_sidechain` off/on (the
   HP 150 Hz switch, label "HP SC"), `meter` GR/OUT, `link` (default on: the
   two channels' EL drives joined, two units linked), `mix` 0..100 %
   (default 100), `external_sc` (the key feeds the side chain instead of
   the tap), `quality` eco/standard/high, and the bypass. `mix` and
   `external_sc` are outside the hardware and go under an "extras" fold on
   the faceplate. The reissue's `emphasis` is not in this circuit and is not
   carried.
6. **Calibration.** 0 dBFS at the input maps to +12 dBu at the transformer
   primary (fixed constant, one header); the hardware's gain is normalised so
   that at minimum reduction, GAIN 0 dB and a small signal the plug-in's
   1 kHz gain is 0 dB (a neutral insert, like the rest of the suite).
   Hot input, the circuit clips the way it does: that is the colour.
7. **Oversampling and latency.** Audio path at 4x (standard) or 8x (high)
   using `dsp::Oversampler`, side chain and cell at the base rate (they are
   control signals with millisecond dynamics; the side chain's tap is
   decimated). Eco: no oversampling, 0 latency, the default (ADR-0011
   amendment 3). Standard and high report the oversampler's latency and
   delay the dry signal for `mix`, as `opto` does.
8. **CPU class B** (tube stages, oversampled; ADR-0011 3.5: p99.9 60 µs,
   max 150 µs per block). Eco must meet the class too. This is an
   assumption until measured (research section 6); if the standard mode
   misses, high is allowed to be dearer only by what the Tube plugin's is,
   and the slice that cannot fit ships eco only and gates standard.

## Measurement bars the tests assert (`native_as2a`, `dsp_as2a_*`)

All with the stand-in constants named in the header; "ngspice" means the
netlist kept in `plugins/native/as2a/tests/spice/` and regenerated by the
suite's tool like `opto`'s.

- Neutrality: peak reduction 0, GAIN 0 dB, 1 kHz at -40 dBFS: 0 dB +-0.3.
  Response, minimum reduction, -30 dBFS: +-0.5 dB 30 Hz to 15 kHz (the
  transformers and the couplings decide the ends; the bar is set from the
  ngspice curve plus its tolerance).
- Gain range: at the cell's 50 % operating point the circuit gain at 1 kHz
  within 0.5 dB of ngspice (the study: 28.9 dB before normalisation); the
  Limit switch closed adds 0.5 dB +-0.2.
- Distortion against level (THD 1 kHz, the stand-in sets): at the study's
  levels (0.3 V in: 0.15 %; concertina -21 dBu: 1.2 %) within +-25 % of the
  ngspice figure; monotone rise with level; second-harmonic dominated below
  clipping; the hot square (+12 dB above nominal) finite and inside the
  period.
- Operating points: V2 0.09 mA +-30 %, V3 about 15 mA +-20 %, the
  transformer's reflected load 17.07k +-1 %.
- Cell dynamics: attack, release (50 % in 40 to 80 ms, 90 % in 0.5 to 5 s,
  the memory with hold and depth) the same bars as `quality.json` of
  `opto` (`native-opto-n2.md`), measured through the whole loop, so they
  also hold the side chain's and driver's contribution.
- Program dependence: the release after a 5 s burst at 10 dB reduction is
  longer than after a 0.5 s one, and the reduction at the same peak level is
  deeper for sustained than for a single transient; held as inequalities
  with the margins of the reissue tests.
- Side chain: the HP corner and the pot law match ngspice within 1 dB at the
  corner decade; the limit setting's ratio exceeds compress's.
- ngspice agreement of gain reduction through six tone bursts: 0.1 dB
  (the reissue's is 0.05; the nonlinear audio path costs margin).
- Aliasing at -18 dBFS nominal (peak reduction 85): -90 dBc standard and
  high, -70 dBc eco (ADR-0011 3.2). Eco against standard THD within 1 dB.
- Zipper (-60 dBFS), denormals (ratio 1.2), no allocation or lock in
  `process()` under RTSan.

## Rationale

A circuit with tubes and transformers in the audio path cannot be a
parameter of the reissue model, because the two share a cell and nothing
else: separate processors keep `opto`'s golden files, its ngspice cases and
its saved sessions untouched. Solving the circuit (not fitting a curve)
is the suite's rule (ADR-0011 3.3) and the one the owner asks for: a
sound that follows his drawing, with the drawing's doubts listed rather
than hidden. Sharing `OptoCell`, `TriodeStage`'s law and `OutputStage`
saves the largest and best-tested parts. Class B and an eco table keep the
plugin affordable as a track insert.

## Consequences

- Two compressors in the catalog share the optical cell; fixes to
  `OptoCell` change both and are held by both suites.
- The reissue plugin's on-screen name changes ("AS-2R"): help page, catalog
  entry and UI scene tests that spell "AS-2A" change in the same PR.
- A new ngspice netlist and measurement tool set for the audio path, kept in
  the plugin's tests.
- The model carries stand-ins (output tubes, pentode, T2 core, cell
  constants); the owner can replace them in one header when he knows them.
- Cost: four nonlinear stages plus a JA core at 4x on every instance; a
  session with many instances needs the eco default (kept).

## Alternatives rejected

1. **Add a `circuit` parameter to `opto`.** A saved state lacking the id
   takes the descriptor default (`state.h`), so either old sessions silently
   change to the new circuit or the new plugin defaults to the old one;
   fixing that needs a state-version migration hook, which is a contract
   change. Two processors cost a directory and avoid all of it.
2. **Replace the reissue model.** Breaks saved sessions and the golden
   files, and the reissue is the verified behaviour of a published design.
3. **Tube stages as a static waveshaper after the existing opto.** Loses the
   loading, grid-current blocking, unbypassed-cathode feedback, the
   transformer's interaction with the load and the sag, which are the point
   of the owner's circuit; rejected also by ADR-0011 3.3 (no recipe curves).
4. **Dempwolf triodes instead of Koren.** Same physics; the reference
   netlist is Koren, so a model/ngspice test would be measuring two
   laws. Reconsider if the owner's measurements fit Dempwolf better.
5. **Model the rev 2.2 "proposed changes"** (concertina bias, grounding
   and the shielded EL cable): they are untested ideas and mostly not in
   the audio path; adding them would make the model not the circuit.

## Contract question

No. A new `Descriptor`, new ids, new files; the host, state and protocol are
unchanged. If implementation finds it needs a state or SDK change (for
example a new meter telemetry shape beyond the existing one), it stops and
proposes a contracts-first PR; none is known.

## Unverified

- The wiring of the Peak Reduction pot's signal source, the side-chain pair
  as a paralleled pair, the HP switch's corner, the Limit switch polarity,
  the tube types (research, section 5): the owner confirms or corrects; the
  defaults are stated and each is one constant.
- CPU class B at standard: assumption; the researcher measures the Tube
  plugin's per-sample cost first (research, section 6).
- That the T4B cell of the owner's hardware behaves like the reissue
  model's constants: assumption; a step/release capture would settle it.
- The study's figures are private and were made with stand-in tubes; they
  are first targets, not proof of the hardware.
