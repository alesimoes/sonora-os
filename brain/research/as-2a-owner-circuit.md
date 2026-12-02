# AS-2A, the owner's circuit (rev 2.2): from the drawing to DSP blocks

Status: research for ADR-0356. Written 2026-12-02 by the architect.
Source: the owner's schematic "AS tube devices / AS-2A, Rev 2.2, 11/05/2026"
and the owner's own ngspice study of its audio path (private working files,
not part of the repository; nothing here is copied from any other maker's
product or manual). Values below are what the drawing shows, read by the
owner and re-read by the architect against the image. Everything marked
**[?]** is read with doubt and goes to the owner list at the end.

## 1. The circuit as a block diagram

```
 in --T1 4000:2000--+--R 68k--+-- A --[10k || LIMIT sw]-- B --+-- grid V1
 (turns, 2:1 down)  |         |                       |       |   (12AX7)
                    |      R 68k shunt            T4B 7-8     |
                    |         |               photocell,      |
                    |        gnd              B to gnd        |
                    +------------------------------------------
 V1: 220k plate -> 180 V, cathode 1k || 330u            [side chain taps A or B, see 5]
 V1 plate --.033-- (1M leak to gnd) --> V2 grid (concertina)
 V2 concertina: 22k plate load (to 180 V), 22k cathode load (to gnd)
 plate  --.047-- (1M to gnd) --> V3A grid          cathode --.047-- (1M) --> V3B grid
 V3A, V3B: push-pull triodes, cathode 330R || 330u each
 plates --> T2 3200:600 (turns, 5.33:1), centre tap 220 V --> out, 600 ohm
```

Side chain (rev 2.2 drawing; the rev 2.2 note items 2, 3, 4 and 5 are drawn
in):

```
 PEAK REDUCTION pot 100k, wiper (470p to gnd) --4.7k--> grids of the pair
 pair (see 5.2): plates joined, 220k load to 180 V through 10k (47u/250 V),
 cathodes joined to 1k to gnd, grids joined through 2k
 pair plate --.022-- node H --[HP 150 Hz sw: .001 in series with 4.7k path]--
 node H: 1M to gnd, 4.7k stopper --> pentode grid (pin 7)
 pentode: plate 1 --10k to 220 V; screen 2 --220k to 220 V (this line
   crosses the plate wire, no junction), screen node --22k + 47u/450 V to
   gnd (a bypass, no DC path); cathode 3 --330R || 330u to gnd
 pentode plate --.022--> T4B pin 3 (the electroluminescent panel), shielded
 T4B 7-8: the photocell (shunt at node B).  T4B 5-6: the VU feed.
 VU: 10k trim, 100k to gnd, 180 V reference, 0 R to the "+" end.
```

Power: 190 V / 180 mA winding, bridge, choke, 680u, 4.7k, 680u/330u, 18k,
330u, zener at the 180 V node; 220 V is the first node after the choke and
the 4.7k. 6.3 V heaters for every tube.

## 2. Block map

| Circuit | DSP block (file proposed) | Model | Notes |
|---|---|---|---|
| T1 4000:2000 | `as2a_input` | ratio 0.5 (turns), leakage and winding resistance as a 1-pole/biquad, core saturation off in v1 | the drawing gives turns, no electrical data **[?]** |
| 68k, 68k, 10k, Limit | `as2a_input` | linear divider into the cell, exact | Limit closed shorts the 10k |
| T4B 7-8, EL panel | `OptoCell` of `common/dsp/opto.h`, reused | brightness law and the two-trap photoconductor of `native-opto-n2.md` | same part family as the reissue model; the constants stay the reissue's until a measurement of the owner's cell exists |
| V1 12AX7 | `as2a_stage` (V1) | Koren triode, plate 220k, cathode 1k \|\| 330u, grid at B, Miller cap | grid current on, so hot input blocks |
| .033 / 1M | in V1/V2 | exact RC, 4.8 Hz corner | |
| V2 concertina | `as2a_stage` (V2) | one triode solved with its two 22k loads (plate and cathode) | the phase-split imbalance is whatever the circuit gives |
| .047 / 1M x2 | in V3 | exact RC | 3.4 Hz |
| V3A, V3B, T2 | `OutputStage` of `common/dsp/transformer.h` (Jiles-Atherton core, sagging supply) fed by two Koren triodes | reused, driver law replaced by the two real triodes | needs the load-line currents, see 4 |
| side chain pot, 470p, 4.7k | `as2a_sidechain` | exact RC at base rate | |
| pair + 220k + decoupling | `as2a_sidechain` | one Koren triode pair as a single device with the 1k unbypassed cathode (a local feedback) | see 5.2 |
| .022, HP 150 Hz | `as2a_sidechain` | exact RC pair; switch adds the .001 branch | |
| pentode driver | `as2a_sidechain` | Koren pentode (see 4.3), screen fed by 220k, 22k + 47u bypass | |
| EL law | `OptoCell` | B = B0 exp(-b / sqrt(V)) on the plate swing | as the reissue model |
| VU | telemetry | meter reads the cell light (GR) or the output (OUT) | |
| supply | `supply.h` | 180 V and 220 V rails as reservoirs behind resistances (existing helper) | sag on loud programme; the choke is the series part |

## 3. Constants (all from the drawing unless marked)

- Divider: R68s = 68k, R68p = 68k, R10 = 10k, cell Rc(t) from OptoCell.
  Gain of the passive front with the cell absent: 68k shunt against
  (68k + 10k) = 0.466 before the transformer ratio 0.5 (the owner's
  study: divider -1.3 dB with the cell at 50 %).
- V1: plate 220k to 180 V, Rk 1k, Ck 330u, coupling .033, leak 1M.
- V2: Rp 22k, Rk 22k, couplings .047, leaks 1M.
- V3A/V3B: Rk 330 each, Ck 330u, plate-to-plate load 3200:600 turns with
  600 ohm = 600 x (3200/600)^2 = 17.07k, centre tap 220 V (the owner's
  study: T1 reflects about 17k).
- Side chain: 100k pot, 470p, 4.7k, 2k, 1k, 220k, 10k + 47u, .022, HP
  .001 with 4.7k, 4.7k stopper, 1M, pentode 10k plate load, 220k screen feed, 22k + 47u screen bypass,
  330 || 330u, .022 to the EL.
- High-pass of the side chain: .022 into 1M is 7 Hz; the HP switch (.001
  with 4.7k, in the path) gives roughly 1 / (2 pi 4.7k .001u) = 34 kHz for
  its own corner, so the 150 Hz label cannot come from this part alone **[?]**:
  the dsp-engineer simulates the node and reports the real corner; the
  test asserts the circuit's, not the label's.

Operating points the owner's study found and the tests take as first
targets (all private-study numbers; the dsp-engineer re-derives them with
`asa.py`'s netlist and a reference script kept in the plugin's
`tests/spice/`): V2 (concertina) at 0.09 mA with 1.2 % THD at -21 dBu, 0.05 %
if its grid is biased to +14 V (a rev 2.2 idea, not modelled); gain 28.9 dB
at 1 kHz with the cell at 50 % (V1 37 dB, divider -1.3 dB; +0.5 dB with the
Limit switch closed); push-pull stage about 15 mA and 3 W per side with the
12AU7 stand-in; 6.5 V peak out at 0.3 V in, THD 0.15 %.

## 4. The nonlinear model

### 4.1 Which law
Koren (Glass Audio 8(5), 1996), already implemented as `TriodeLaw::Koren`
in `common/dsp/triode.h` and the one the owner's ngspice study used:

    E1 = (Vpk / kp) ln(1 + exp(kp (1/mu + Vgk / sqrt(kvb + Vpk^2))))
    Ip = (E1^ex / kg1) (1 + sgn E1),  Ig = max(Vgk, 0) / RGI

Parameter sets (study): 12AX7 mu 100, ex 1.4, kg1 1060, kp 600, kvb 300;
output stand-in (12AU7 class) mu 21.5, ex 1.3, kg1 1180, kp 84, kvb 300.
Justification: it is the law the reference netlist uses, so a model/ngspice
test measures the solver and the discretisation and not the device law; it is
smooth (C1), so no hard knee aliasing; the Dempwolf law is a refit of the
same physics and gains nothing here. The 12AX7 set is fitted to the 12AX7;
the output and driver tubes are not named in the drawing, so those sets are
stand-ins **[?]**.

### 4.2 RT-safe evaluation
The exp/log/pow per sample and a Newton per stage are the cost. Two
evaluation modes, one law:
- standard and high: the Koren expressions solved per sample with Newton
  seeded from the previous sample (what `TriodeStage` does, about 60
  multiply-adds and 1-2 iterations), at the oversampled rate.
- eco: Ip(Vgk, Vpk) and its two partial derivatives in a precomputed
  grid (about 256 x 256 floats per tube type, built in `prepare()`, never
  on the audio thread), bicubic interpolation, one Newton iteration. The
  table is the same law sampled; the eco-vs-standard THD difference is a
  test bar (ADR-0356 section 6). A pure waveshaper on the stage output is
  rejected: the grid and cathode feedbacks, the 1k unbypassed cathode of
  the side-chain pair and the blocking after grid current are properties of
  the circuit and a static curve loses them.

### 4.3 Pentode
Koren's pentode form (same article, section on the screen-grid tubes):
plate current from the screen and the grid voltage, the screen current as
a fraction of the cathode current. **Type known (owner, 2026-12-02):** the
6P1P-EV = EL90 = 6AQ5, a beam power pentode. The circuit has one pentode
(the driver); the "4x" in section 6 is the oversampling, not a tube count.

6AQ5 set (`k6aq5` in `as2a_sidechain_tubes.h`), fitted by calculation to the
published nominal point Va = Vg2 = 250 V, Vg1 = -12.5 V: Ip 45 mA, Ig2
4.5 mA, gm 4.5 mS, rp 52 k. Form: E1 = Vg2/kp ln(1+exp(kp(1/mu + Vg1/Vg2))),
Ip = 2 E1^ex / kg1 atan(Vp/kvb), Ig2 = (Vg2/mu + Vg1)^ex / kg2. mu 9.5
(cutoff -26 V), kp 100, ex 1.35, kvb 39 (from rp: slope/Ip = 1/(52k x 45mA)
solved for kvb), kg1 2180, kg2 7700. Calculated reproduction: Ip 45.04 mA,
Ig2 4.50 mA, gm 4.38 mS, rp 51.6 k (not a measurement of a tube; the test
`test_6aq5_nominal` checks the set against these numbers).

**Network (corrected 2026-12-02, read from the schematic image):** 220 V
-- 10k -- plate (pin 1), the plate also feeds the EL panel through .022;
220 V -- 220k -- screen (pin 2), the 220k crossing the plate wire with no
junction; the screen node has 22k in series with 47u/450 V to ground (an AC
bypass, no DC path), so Vg2 = 220 V - 220k x Ig2; cathode 330R || 330u;
grid 4.7k series, 1M leak. An earlier version of this note and of the first
commit read a 230k plate load and a 22k screen feed: both wrong, and the
"bottoms at the knee" finding drawn from them was wrong with them.

**Rest point of k6aq5 on this network (calculation, not measurement):**
Vg2 58.1 V, Vk 2.51 V, Vp 151.4 V, Ik 7.59 mA (Ip 6.86, Ig2 0.74). The
screen is starved by the 220k, which is what holds a power pentode to 7 mA
on a 330R cathode. Small-signal gain with the panel behind its .022 (the
panel's load is high and capacitive, neglected): about -23.6. Plate swing
for a grid step: -3 V gives 210.8 V, -1 V 174.5 V, +0.3 V (the grid clamp)
144.3 V; cutoff gives 220 V. So +69 V / -7 V about rest.

**Expected reduction (calculation of limits only):** the stand-in had gain
about 90 and swung 0 to 220 V (about +-110) and reached about 19 dB at full
peak reduction. The 6AQ5 has about a quarter of that gain and about +69/-7 V
of swing, so the plate drive into the EL law (B = B0 exp(-b/sqrt(V))) is
smaller: I expect the reduction at full peak reduction to be at or below the
stand-in's 19 dB (10 to 19 dB), not 40 dB, unless the panel's constants
(not published; the owner's hardware) or the amplifier ahead differ. That is
an estimate; the first harness run gives the figure. If it is short of 40 dB
the lever is the EL law's b and the panel's block, not the tube.

### 4.4 Transformers
`OutputStage` (`transformer.h`) already holds the Jiles-Atherton core, the
leakage and the sagging supply. T2: 3200:600 turns, centre tap 220 V; the
core data (area, length, Bsat) are not in the drawing, so the existing
class-AB parameter set is the default and is tuned only so that at the
nominal level the core adds no more than the owner's study measures (0.15 %
THD at 0.3 V in); hysteresis grows with level and low frequency as in
`transformer.h`. T1: linear in v1.

## 5. Readings made, with doubt

1. **Where the Peak Reduction pot gets its signal.** In the drawing the
   pot's two ends both go to ground; the source is not drawn. Default:
   the tap at node A (junction of the 68k series resistor and the 10k /
   Limit switch), the same place the reissue model takes it. Alternatives:
   node B, or the output (feedback). The choice changes the ratio and the
   Limit behaviour.
2. **The side-chain "long-tailed pair"** looks, in the image, like one
   double triode used as a single stage: the left triode's plate wire goes
   to the right triode's plate node; the 2k joins the two grids; both
   cathodes meet at the unbypassed 1k. Default: model it that way (grids
   joined, plates joined, one 1k common cathode: a stage with about 6 dB
   less gain than a bypassed one). The owner's reading (a long-tailed
   pair) is kept as a second wiring in the model, off, switchable by one
   constant in the tests, so the result of either reading is measured.
3. **The wiper arrow on T4B 7-8.** A photocell has two terminals; the
   drawing uses the potentiometer symbol. Default: the cell is the shunt
   from node B to ground and the V1 grid is node B.
4. **GAIN knob.** Not in the drawing, so it is outside the circuit (ADR-0356 section 5).
5. **HP 150 Hz switch.** The .001 / 4.7k values alone do not give 150 Hz
   (section 3); the switch may also change the 1M leak or sit in a
   different place. Default: model the drawn parts and report the corner.
6. **Limit switch polarity.** Closed bypasses the 10k (compress, as the
   reissue model); open puts the 10k in (limit).
7. **The 4.7k stopper values, 470p and the 10k + 47u decoupling** are
   drawn into the schematic although the rev 2.2 note lists them as
   proposals. Default: they are in the model as drawn (they are a handful
   of passives that change the corner by a few hundred Hz and the PSRR).
   The note's other items (shielded EL cable, star ground, filament
   supply, plus the idea of biasing the concertina grid) are not audio
   path and are not modelled.
8. **Tube types** of V3A/V3B (power triode stand-in): unnamed; the
   pentode is the 6AQ5 (4.3). The study's 15 mA and 3 W per side exceed a 12AU7 section's
   rating (about 2.75 W); a larger low-mu triode is likely. Default:
   stand-in sets, a table in one header, one place to change.
9. **Supply values** (680u, 330u, 4.7k, 18k, choke inductance, zener 180 V)
   are drawn; the choke's inductance, winding resistance and the load
   currents are not. Default: reservoirs as in `supply.h`, the sag time
   constants from the drawn R and C, the choke as a series 100 ohm.
10. **VU network** (10k trim, 100k, 0 R, 180 V) is read as a bridge
    meter; the model only needs the meter's reading, so it is a scaling
    constant to the cell's light, not a circuit.

## 6. What to measure (handed to the researcher)

- Per-sample cost of `TriodeStage` and `OutputStage` as in the Tube plugin
  at 48 kHz, eco and 4x, on the build container: the basis of the class B
  budget (60 µs p99.9 per block). Assumption, not measured: four triode
  stages, one pentode and the JA core fit class B at 4x.
- The T4B cell of the owner's hardware: the reissue model's constants are
  stand-ins; a step and release capture of the real cell (light on/off,
  drive in volts, resistance over time) would replace them.
- The owner's measured gain and the THD of the real unit at a few levels
  would settle the readings 5.1 and 5.2.
