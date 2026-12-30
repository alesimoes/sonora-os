# Power valves, phase inverter and output transformers for the AS Amp heads (2026-12-30)

For ADR-0417 section 6 and its amendments. Companion to
`2026-12-27-classic-heads-circuit-values.md`. Nothing here was measured by us on hardware.

Marks: **S** sourced (printed figure in the cited document), **S~** read by eye off a published curve
(error stated), **D** doubtful, **A** assumed (ours, no source), **C** computed by us from S figures.
No sheet images or traced curves are stored.

## 1. What plays today

The nine played voicings are `CascadeAmp` (ADR-0417 amendment 3). Their power stage is
`build_power_curve` (`plugins/native/amp/src/valve_curves.cpp`): a static composite load line
`v = (Ia - Ib) Raa / 4`, one valve a side, plate and screen both at a fixed `supply_v`, a soft static
grid clamp, then an envelope "sag" (60 ms), a 30 Hz / 9 kHz pair of one-poles for the transformer, a
bell and a shelf for the speaker, and Presence and Depth as shelves.

So it has **no** phase inverter, coupling-capacitor charge (blocking), screen drop, cathode bias shift,
core saturation or solved feedback. The solved circuits (`head_engine.cpp`, `power_stage.h`) have most
of these but are not what is heard.

Raa in the voicings is per pair: 4200 (6L6, i.e. about 2.1k for four valves), 3500 (EL34, 1.75k for
four), 8000 (EL84, 4k for four).

Valves by head: 6L6GC Razor, Anvil, Forge, Apex; EL34 Brass, Crown head, Anvil (switch); EL84 Chime,
Ember; KT88 Bulwark. **No head uses 6V6 or KT66**; their ratings are given for completeness.

## 2. Valve ratings (all S)

| Valve | Va max | Vg2 max | Pa max | Pg2 max | Ik max | Rating system | Sheet |
|---|---|---|---|---|---|---|---|
| 12AX7 / ECC83 | 300 V | - | 1 W | - | 8 mA | design centre; Vg -50 V, Rg 2M | [V1] p5 |
| EL34 | 800 V | 500 V | 25 W (27.5 driven) | 8 W | 150 mA | design centre; Rg1 0.7M (AB), 0.5M (B) | [V2] p5 |
| 6L6GC | 500 V | 450 V | 30 W | 5 W | - | design maximum; Rg1 0.1M fixed, 0.5M cathode | [V3] p1 |
| EL84 | 300 V | 300 V | 12 W | 2 W (4 W peak) | 65 mA | design centre; Rg1 1M auto, 0.3M fixed | [V4] p6 |
| 6V6GTA | 350 V | 315 V | 14 W | 2.2 W | - | design maximum | [V7] p2 |
| KT66 | 500 V | 500 V | 25 W | 3.5 W | 200 mA | design maximum | [V6] p1 |
| KT88 | 800 V | 600 V | 35 W | 6 W | 230 mA | design maximum (absolute 42 W) | [V5] p1 |

Guitar amps run past some of these (our EL84 rails of 320 V against 300 V). That is the amplifier, not
an error to fix.

### Typical operation, printed (S; no reading error). Use these as fit checks

| Valve, mode | Va / Vg2 / Vg1 | Idle -> full Ia (both) | Raa | Power | Sheet |
|---|---|---|---|---|---|
| 6L6GC pair AB1 | 360 / 270 / -22.5 | 88 -> 132 mA | 6.6k | 26.5 W | [V3] p2 |
| 6L6GC pair AB1 | 450 / 400 / -37 | 116 -> 210 mA (screens 5.6 -> 22) | 5.6k | 55 W | [V3] p2 |
| EL34 pair B | 775 / 750 g2 ohm / -39 | 2x25 -> 2x91 mA | 11k | 100 W | [V2] p4 |
| EL34 pair B | 475 / 750 g2 ohm / -36 | 2x30 -> 2x125 mA | 4k | 75 W | [V2] p4 |
| EL84 pair B | 300 / 300 / -14.7 | 2x7.5 -> 2x46 mA | 8k | 17 W, 4 % | [V4] p4 |
| EL84 pair AB, 130 ohm shared | 300 / 300 | 2x36 -> 2x46 mA | 8k | 17 W, 4 % | [V4] p4 |
| KT88 pair AB1 fixed | 552 / 300 / -34 | 2x60 -> 2x145 mA (screens 2x1.7 -> 2x15) | 4.5k | 100 W | [V5] p3 |
| 12AX7 quiescent | 250 V, -2 V: 1.2 mA, gm 1.6 mA/V, mu 100, ra 62.5k | | | | [V1] p2 |

## 3. Plate curves: a few points at Vg1 = 0 (the knee and the ceiling)

One valve, control grid at 0 V. These set the output power and how hard the clip is. "Ours" is the
Koren law of `common/dsp/src/power_tubes.cpp` evaluated at the same point (C).

| Valve, Vg2 | Va -> Ia sheet (mA), S~ | Ours (mA) | Error | Reading error | Sheet |
|---|---|---|---|---|---|
| 6L6GC, 250 V | 50 -> 168; 100 -> 174; 250 -> 190 | 154, 167, 176 | -4 to -8 % | +-4 mA | [V3] p4 |
| EL34, 360 V | 25 -> 282; 50 -> 345; 100 -> 418; 200 -> 458 | 286, 398, 473, 514 | +1 to +15 % | +-10 mA, +-3 V | [V2] p7 |
| EL84, 300 V | 25 -> 95; 50 -> 137; 100 -> 178; 200 -> 194 | 90, 133, 165, 183 | -3 to -7 % | +-4 mA | [V4] p8 |
| KT88, 200 V | 25 -> 200; 50 -> 257; 100 -> 274; 250 -> 290 | 171, 215, 241, 257 | -11 to -16 % | +-8 mA | [V5] p7 |

6L6GC screen current at Vg1 = 0, Vg2 = 250 (S~, +-2 mA, [V3] p4): Va 35 -> 26, 50 -> 20, 100 -> 17,
200 -> 14, 300 -> 13.5 mA. Ours is 16.6 mA at every Va: the plateau is right, the rise below the knee
is missing, so a screen resistor's compression at the clip is understated.

**Verdict.** The fits are good enough at the knee. Refitting them would move output by well under 1 dB
(C: 15 % of current is 1.2 dB at most on a current-limited swing) and is the lowest-value work here.
The screen rise matters only once screen drop is modelled.

## 4. Published SPICE (Koren-form) parameters

| Valve | MU | EX | KG1 | KG2 | KP | KVB | Source / mark |
|---|---|---|---|---|---|---|---|
| 12AX7 | 100 | 1.4 | 1060 | - | 600 | 300 | [K] Table 1, S |
| 6L6CG (not GC) | 8.7 | 1.35 | 1460 | 4500 | 48 | 12 | [K], S |
| 6550 | 7.9 | 1.35 | 890 | 4800 | 60 | 24 | [K], S |
| KT88 | 8.8 | 1.35 | 730 | 4200 | 32 | 16 | [K], S |
| 6L6GC (tree) | 9.927 | 1.2 | 839.8 | 7591 | 36.5 | 12 | our fit, `power_tubes.cpp` |
| EL34 (tree) | 9.787 | 1.5 | 1259 | 2651 | 126.9 | 24 | our fit; kvb A |
| EL84 (tree) | 19.27 | 1.352 | 634.3 | 2457 | 201.7 | 30 | our fit on one point, D |
| KT88 (tree) | 7.778 | 1.49 | 1482 | 16100 | 123.5 | 16 | our fit |

[K] gives no EL34, EL84, 6V6 or KT66. Preamp 12AX7 law in the tree: Dempwolf and Zoelzer (DAFx-11)
Table 1, `triode.h`. A second family of published fits, D. Reefman's uTracer models [R], was found but
its parameter values for these types were not read.

## 5. Phase inverter (long-tailed pair)

Parts per head are in the circuit-values note: plates 82k/100k, tail 10k (+4.7k) on the 6L6 and EL34
heads; 100k/100k over 47k on Chime (S there). Behaviour ([P], S):

- Single-output gain about half a common-cathode stage.
- Balance with equal plates: `A1/A2 = 1 + (Ra + ra) / (Rk (mu + 1))`, Rk the whole tail. With Ra 82k,
  ra 62.5k, Rk 14.7k, mu 100 that is 1.10 (C), which the 82k/100k pair offsets.
- Output impedance between Ra/2 and Ra || ra: about 40 to 50k (C).
- It limits by grid current on one side and cut-off on the other, so its clip is asymmetric. Which of it
  or the power valves clips first is set by bias: cold bias moves distortion into the inverter.
- It sits inside the feedback loop, so Presence and Depth change what it is driven with. Past clipping
  the loop is open and they act much less.

For the cascade player: one static asymmetric curve ahead of the power curve covers the clip and the
imbalance. Loop gain per head was not computed (needs the whole loop solved): **open**.

## 6. Output transformers

### 6.1 Original parts

**No maker data for any original head's transformer was found** (no Lp, leakage or DCR). Plate-to-plate
impedance is printed for none of the drawings read except the 1960 30 W (4k). Saturation or hysteresis
figures for any 100 W guitar transformer: none found.

### 6.2 Replacement parts, maker-measured (S, Hammond sheets [H])

Lp and leakage measured by the maker with secondary open and shorted; all at **1 kHz, 1 V** except 1750P
(60 Hz, 10 V). Full primary. No winding capacitance is published on any of them.

| Part | Raa | Power | Lp | Leakage | Primary DCR | Stated band |
|---|---|---|---|---|---|---|
| 1750U | 1.7k | 100 W | 8.85 H | 7.97 mH | 31.9 ohm | 50 Hz-12 kHz +-1 dB |
| 1760W | 2.0k | 100 W | 4.55 H | 1.28 mH | 27.7 ohm | 70 Hz-15 kHz |
| 1750R | 2.0k | 100 W | 4.84 H | 11.37 mH | 25.7 ohm | 50 Hz-12 kHz |
| 1750P | 3.4k | 50 W | 22.65 H | 10.3 mH | 82 ohm | 50 Hz-12 kHz |
| 1750T | 4.0k | 30 W | 15.2 H | 4.61 mH | 114 ohm | 70 Hz-15 kHz |
| 1750V | 4.0k | 30 W | 6.30 H | 5.14 mH | 141 ohm | 70 Hz-15 kHz |
| 1750M | 4.2k | 50 W | 5.60 H | 8.03 mH | 68 ohm | 70 Hz-15 kHz |
| 1760L | 4.2k | 50 W | 5.72 H | 3.51 mH | 97.5 ohm | 70 Hz-15 kHz |
| 1750Q | 7.4k | 50 W | 38.0 H | 19.9 mH | 85 ohm | 70 Hz-15 kHz |
| 1750PA | 8.4k | 18 W | 70.3 H | 66.2 mH | 634 ohm | 70 Hz-15 kHz |

1750X (1.7k, 100 W): DCR 32.6 ohm, excitation 15 mA max at 240 V 400 Hz; no Lp or leakage.

**Lp depends on drive level.** At 1 V the core is at its initial permeability, so these Lp values are
probably low for a driven amplifier (D as operating values). One maker's method note [L] measures at
working voltage for that reason.

### 6.3 Per head

| Head | Tree now: Raa / Lp / Ls / DCR (all A, except Chime Raa S) | Nearest maker part (S for that part, A as the head's) |
|---|---|---|
| Razor | 2.0k / 20 H / 10 mH / 80 | 1760W or 1750R |
| Brass | 1.75k / 20 / 5 / 60 | 1750U |
| Crown head | 1.7k / 12 / 6 / 60 | 1750U |
| Anvil | 2.0k / 12 / 8 / 60 | 1760W or 1750R |
| Chime | 4k / 20 / 10 / 150 | 1750V (vintage) or 1750T |
| Bulwark | 2.2k and 4.4k a pair (voicing), no other | 1760W (no KT88 part read) |
| Forge | 2.0k / 20 / 8 / 80 | 1760W or 1750R |
| Ember | 8k / 15 / 30 / 300 | 1750PA |
| Apex | 3.4k / 20 / 10 / 80 | see below |

Apex's solved circuit assumes 3.4k for **four** 6L6GC. Every other four-valve head is at 1.7k to 2.2k,
and 3.4k is the figure of a two-valve 50 W part (1750P). D: 2k is the likelier value. The played voicing
uses 4200 a pair, which already means 2.1k.

The tree's DCR (60 to 80 ohm on 100 W) is two to three times the maker parts'. Inaudible either way.

### 6.4 Measured nonlinear transformer data (the one published source found)

Paiva, Pakarinen, Valimaki, Tikander [T] measured a Fender NSC041318 (Deluxe class, about 20 W) and a
Hammond 1750V (30 W), through a solid-state source.

- Distortion from the core: below about **100 Hz** on the Fender, below about **30 Hz** on the 1750V.
  The authors say the 1750V "could be approximated using a linear model" for guitar.
- Fender fit (their Table 1, gyrator-capacitor, turns 100 : 6.47 arbitrary): C 24.7 mF, a 900, n 7,
  r 0.077, b 4.46, m 4, leakage capacitors 500 nF each (= 5 mH primary-side, 21 uH secondary, C), R1
  206 ohm, R2 0.7 ohm, C1 = C2 = 1 nF. So the anhysteretic law is `H ~ F + a F^7` (F = flux): a hard,
  high-order knee. S, but for that one small transformer.
- 1 nF for winding capacitance is their model value. It is the only citation we have for the tree's
  0.5 to 1 nF (D for a 100 W part).

Models in print: Jiles and Atherton (J. Magn. Magn. Mater. 61, 1986, doi 10.1016/0304-8853(86)90066-1),
already in `transformer.h`, with parameters for no guitar part (A); the gyrator-capacitor model of [T].

## 7. What is audible, and what to model

Figures below are C from sections 2 and 6, not measurements. Ranking is our judgement.

| # | Effect | Why | How, in `CascadeAmp` at its top rate | Cost per sample per channel (estimate) |
|---|---|---|---|---|
| 1 | Speaker impedance against the amplifier's output resistance | several dB at resonance and treble | already there (bell + shelf); make the bell and shelf follow loop clipping if wanted | done |
| 2 | Supply **and screen** sag, programme dependent | compression and attack; 100 W sheet current goes 116 to 210 mA ([V3]) | two one-pole states: rail = V0 - Rsrc Is with reservoir time constant (assumed rails: 80 to 180 ohm, 32 to 220 uF, so 3 to 30 ms), screen following rail less Rg2 Ig2; scale the table's input and output by the ratio, as `sag` does now | ~10 flops |
| 3 | Grid-current charge of the coupling capacitors (blocking, bias shift, crossover when driven) | time constants sit in the note attack: charge through about 45k, 1 to 5 ms; recovery Cc x Rleak = 5 ms (22n, 220k), 10 ms (47n), 22 ms (100n, 30 W) | per side one state: v_g = in - vc; ig = max(0, v_g - knee)/(Rs); vc integrates ig/Cc and leaks through Rleak; the power table then takes two inputs (bias a, bias b), e.g. two 1-D valve-current tables and the load line solved in prepare over (xa - xb, shift) as a small 2-D table | ~20 flops + one 2-D lookup |
| 4 | Cathode bias shift (Chime 47 ohm // 250 uF = 12 ms; Ember) | the EL84 "compression" | one state on summed cathode current, added to bias; same 2-D table | ~5 flops |
| 5 | Inverter clip and imbalance | even harmonics, earlier breakup on cold-biased heads | one static asymmetric curve with ADAA ahead of the power curve | one more `ValveCurve` |
| 6 | Feedback loop opening at clip (Presence/Depth lose effect, damping falls) | "feel" of looped against loopless heads | blend shelf depth and output resistance by a clip envelope; no in-sample solve | ~10 flops |
| 7 | Transformer primary inductance (low roll-off) | corner about R/(2 pi Lp): 1.7k with 8.85 H gives 31 Hz; 2k with 4.55 H 70 Hz; matters for low tunings and only at the initial-permeability Lp | take the one-pole's corner per head from 6.3 instead of the common 30 Hz | none |
| 8 | Core saturation | 100 W into 1.7k is 583 V peak; flux at 82 Hz is 1.1 Vs sine, 1.8 Vs square (C). [T] finds it below 30 to 100 Hz | optional: integrate flux (one leaky integrator), add `a F^7` magnetising current as a drop on v. Small heads (Ember, Chime) first | ~10 flops |
| 9 | Hysteresis | small beside saturation | not in the cascade player | - |
| 10 | Leakage inductance, winding capacitance | corner (Raa + ra)/(2 pi Ls) is above 20 kHz even for Raa alone: 1750U 34 kHz, 1750Q 59 kHz | **not audible by itself**; it matters only for stability and ringing inside a solved loop. Keep the 9 kHz pole as voicing or drop it, but do not call it the transformer | - |
| 11 | Winding DCR | under 0.2 dB (31.9 of 1700 ohm) | not worth modelling | - |

**Budget.** Items 2 to 8 are a few tens of floating-point operations and two or three table reads per
top-rate sample: at 4 x 48 kHz stereo, tens of MFLOP/s, against stages that already cost several table
curves each. This is an estimate, **not measured**; class E (250 us p99.9 a 128-frame block) is not met
today by the circuit solver and nothing here may be assumed to fit until timed. Every new state is fixed
size, built in `prepare`, and needs no in-sample iteration. New nonlinear curves need ADAA or they raise
aliasing past the -70 dBc bar; states that only move gain or bias slowly do not.

Order proposed: 2, 3, 7, 5, 4, 6, 8. References for checking them: the solved circuits in the tree and
ngspice, never a commercial plugin (ADR-0011).

## 8. Open

- Every original head's transformer: Lp, leakage, DCR, capacitance, saturation. Settled only by an LCR
  bridge (open and shorted secondary) and a low-frequency sweep at working voltage on a real part.
- Lp at operating flux for any 100 W part.
- Supply rail resistance and reservoir behaviour under load per head (rails in the tree are mostly A).
- Feedback loop gain per head.
- 6550 ratings and curves (two circuit-value entries use it): sheet not read.
- Reefman's fitted parameters for these valves.

## Sources (read 2026-12-30)

- [V1] Philips ECC83: https://frank.pocnet.net/sheets/010/e/ECC83.pdf
- [V2] Ei-RC EL34: https://frank.pocnet.net/sheets/084/e/EL34.pdf
- [V3] GE 6L6-GC, ET-T1515A: https://frank.pocnet.net/sheets/093/6/6L6GC.pdf
- [V4] Philips EL84: https://frank.pocnet.net/sheets/010/e/EL84.pdf
- [V5] M-O Valve KT88: https://frank.pocnet.net/sheets/086/k/KT88.pdf
- [V6] M-O Valve KT66: https://frank.pocnet.net/sheets/086/k/KT66.pdf
- [V7] RCA 6V6GTA: https://frank.pocnet.net/sheets/049/6/6V6GTA.pdf
- [K] N. Koren, Improved vacuum tube models for SPICE: https://www.normankoren.com/Audio/Tubemodspice_article.html
- [R] D. Reefman, uTracer model notes: https://www.dos4ever.com/uTracer3/uTracer3_pag14.html
- [P] The Valve Wizard, long-tailed pair: https://www.valvewizard.co.uk/acltp.html
- [H] Hammond: https://www.hammfg.com/files/parts/pdf/1750U.pdf (same path for 1750M, P, PA, Q, R, T, V,
  X, 1760L, W)
- [L] Lundahl, measuring primary inductance:
  https://lundahltransformers.com/wp-content/uploads/datasheets/How%20to%20measure%20primary%20inductance%20in%20output%20transformers.pdf
- [T] Paiva et al., "Real-time audio transformer emulation for virtual tube amplifiers", EURASIP J. Adv.
  Signal Process. 2011, doi 10.1155/2011/347645:
  https://asp-eurasipjournals.springeropen.com/counter/pdf/10.1155/2011/347645.pdf
