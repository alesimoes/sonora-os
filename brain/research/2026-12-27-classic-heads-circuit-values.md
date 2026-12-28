# Classic heads: circuit values and cabinet figures (slice R, 2026-12-27)

Companion to `2026-12-27-classic-guitar-heads-and-cabinets.md` and plan `native-classic-heads` (both on
branch `plan/classic-heads`). Real names are provenance only (ADR-0011 section 5). The owner lifted the
five-head cap, so VHT, Rivera, Orange small head and EVH 5150 III are included.

Nothing here was measured by us. Values were read **by eye from scanned or vector drawings**; no drawing
or text of theirs is stored in the tree.

- **C** = confirmed: read on the cited drawing. "C?" = read, but the print is poor or two readings fit.
- **S** = secondary: maker page, shop or magazine, several only via a search-result summary.
- **A** = assumed: not found, our choice.

Units: R in ohm, C in farad. "1.8k // 1u" = resistor with bypass capacitor. All triodes 12AX7/ECC83.

## Tone stacks in our `ToneStackCircuit` order

`{treble pot, bass pot, mid pot, slope, C treble, C bass, C mid}`

| Stack | Values | Driven by | Mark |
|---|---|---|---|
| 120 W 6L6 high gain (5150) | 250k, 1M, 50k, 47k, 570p (470p // 100p), 22n, 22n | plate through 470k, with 33k to ground and 10n + 47k to ground at the stack input (source about 31k, about -24 dB) | C |
| Rectifier, red channel | 250k, 1M, 25k, 47k, 680p, 20n, 20n | cathode follower, 100k | C |
| Rectifier, orange channel | 250k, 1M, 25k, 47k, 600p, 20n, 20n | same | C? (600p or 500p) |
| 2203 | 250k, 1M, 25k, 33k, 500p, 22n, 22n | cathode follower, 100k | C |
| 1959 (1970 drawing) | 250k, 1M, 25k, 33k, 500p, 22n, 22n | cathode follower, 100k | C (equals 2203) |
| Top boost 30 W | 1M log, 1M log, fixed 10k, 100k, 50p, 22n, 22n | cathode follower, 56k | C |
| Rivera-type ch 1 | 250k, 250k, 50k, 33k, 270p, 100n, 47n | cathode follower | C |
| Rivera-type ch 2 | 250k, 250k, 25k, 33k or 33k + 68k (notch switch, see below), 270p, 100n, 47n | first stage plate | C? |
| EVH III ch 3 (50 W) | 250k, 1M, 25k, 47k, 470p, 22n, 22n | follower (100k) through 43k, 33k + 10n to ground | C |
| EVH III ch 1 | 250k, 250k, 25k, 100k, 250p, 100n, 22n | follower through 43k, 43k + 10n to ground | C |
| EVH III ch 2 | 250k, 250k, 25k, 47k, 470p, 100n, 22n | same | C |

- Top boost: the 10k is not a mid pot. Bass pot wiper goes to the mid capacitor, 10k from that wiper to
  the pot's bottom end; output from the treble wiper. Check our solver's topology before reuse.
- Rivera ch 2: 33k and 68k (the print may say 66k) are in series in the slope; a "notch" switch shorts
  one of them. Which position is which was not determined.
- Our present `kStackCrown` has 220k/22k/470p; the 2203 drawing says 250k/25k/500p. Keep the old set for
  old sessions; `crown_rev` takes the drawing's.

## 1. 120 W 6L6 high-gain head (original 5150)

Source [D1], Peavey drawing redrawn in sections. The 5150 II and 6505+ drawings differ and were not read.

| Stage (in order) | Plate R | Cathode | Coupling to next | Mark |
|---|---|---|---|---|
| input | two 22k jacks, 100n, 1M, 68k stopper, 39p | | | C |
| V1A | 220k | 1.82k // 1u | 22n, then network into the pre pot | C |
| pre pot | lead: 470k // 2.2n, 1n, 1M log; rhythm: 470k // 270p, 1M log; then 470k series to grid | | | C |
| V1B | 100k | 1.82k // 1u (+ 22u to 47k switched) | 22n; 470k series, 1M to ground | C |
| V2A, cold clipper | 100k | **39k, unbypassed** | 22n; 330k // 1n to ground; 220k series | C |
| V2B | 220k | 1.82k // 1u | 1M series, 22n; 100k to ground | C |
| V5B | 220k | 2.2k unbypassed | 1M series, 22n | C |
| V5A | 100k | 2.2k unbypassed | 22n; 1M feedback to own grid, 1M grid leak; 470k to stack | C |

- Rhythm/lead relays change the networks around the pre pots and add 220k to ground at V2A's grid. The
  full rhythm-channel routing was not traced.
- Post pots 1M (one per channel) after the stack. Phase inverter driver V3A: 68k plate, 3.3k // 4.7n.

| Power section | Value | Mark |
|---|---|---|
| Long-tailed pair | plates 82k / 100k, 1M grid leaks, 100k stopper, cathode 470, tail 10k, 4.7k below | C |
| Power tubes | 4 x 6L6GC, coupling 47n, grid leak 220k, stopper 2.2k, screen 100 (5 W), 100p per grid to ground, screen node fed through 400 (10 W), fixed bias | C |
| Feedback | 39k from the secondary's top lead (FDBK) | C (which impedance tap: A) |
| Resonance | 1M audio-taper pot // 6.8n, in series in the feedback path, shorted at 0 | C |
| Feedback node | 22u to the bottom of the 10k (no DC from the tail into the loop); 47n from there to the second grid; 22n at the input (re-read 2026-12-28) | C |
| Presence | 100n // 33n (33n is C?) from the feedback node to a **variable resistor** to ground: 10k audio (taper letter C?), wiper tied to the top, shorted at 10. No part of the 10k is across the tail (re-read 2026-12-28) | C |
| Supply voltages | not on the drawing | A |

## 2. 1959 100 W (July 1970 drawing [D2]) and the cascade modification

| Part | Value | Mark |
|---|---|---|
| Inputs | 68k + 68k per channel, 1M | C |
| V1 normal | 100k, 820 // **250u** (an analysis page says 330u), 22n, 1M volume, 470k mixer | C |
| V1 bright | 100k, 2.7k // 0.68u, 2.2n, 1M volume with 5n bright cap, 470k // 500p mixer | C |
| V2A | 100k, 820 // 0.68u (1k noted as variant) | C |
| V2B follower | 100k | C |
| Inverter | 22n in, plates 82k / 100k, 1M leaks, 470, 10k tail, 100n to the second grid, 47p across plates, outputs 22n | C |
| Power | 4 x EL34, grid leaks 220k (print could read 120k), stoppers 5.6k, screens 1k | C / C? |
| Feedback | 47k (100k noted as variant) from the 8 ohm tap | C |
| Presence | 5k pot + 100n | C |
| Supply | 50u nodes, dropping 10k, 10k, 20k (C?); no voltages printed | C / A |
| Cascade mod | the two channels in series; **no values published** | A |

Cascade, our choice (label it so): V1A (2.7k // 0.68u) -> 22n -> 1M "volume 1" -> 470k // 470p -> V1B grid
(820 // 0.68u) -> 22n -> 1M "volume 2" -> 470k // 500p -> V2A.

## 3. 2203 100 W master volume (drawing dated 1970s, [D3])

The drawing is the US export with **6550** power tubes; European amps use EL34.

| Part | Value | Mark |
|---|---|---|
| Input | 68k, 1M | C |
| V1A | 100k, 2.7k // 0.68u, 22n; plate 250 V, cathode 2 V | C |
| Pre network | 470k // 470p, 1M preamp pot with 1n bright cap | C |
| V1B, cold | 100k, **10k unbypassed**, 22n; plate 220 V, cathode 3 V | C |
| Inter-stage | 470k // 470p series, 470k to ground | C |
| V2A | 100k, 820 unbypassed | C |
| V2B follower | 100k; plate 300 V, cathode about 170 V | C? |
| Master | 1M, after the stack | C |
| Inverter | plates 82k / 100k, 1M leaks, 470, 10k tail, couplings 22n | C |
| Power | grid leaks 150k (C?), stoppers 1.5k, screens 1k (5 W); plate 482 V, screen 478 V | C? |
| Feedback | 100k from the 8 ohm tap; 4.7k, then 5k presence pot + 100n | C |

## 4. Two-channel rectifier head (preamp drawing RP-1F dated 1993, [D4])

This is the early two-channel circuit, not the three-channel or Multi-Watt ones.

| Stage | Plate / supply | Cathode | Coupling and grid network | Volts plate / cathode | Mark |
|---|---|---|---|---|---|
| V1A | 220k, 402 V | 1.8k // 1u (+47k in series with the cap, shorted by a switch) | 1M leak; out 20n, then 680k // 2n (switched out), 2.2M // 82p, 2.2M to ground, 1M gain pot with 1n bright | 200 / 1.6 | C |
| V2A | 100k, 406 V (5n on the node) | 1.8k // 1u (+47k as V1A) | 470k series, 20p to ground | 280 / 2 | C |
| V2B, cold | 100k // 1n, 406 V | **39k** | 470k series, 1M leak, out 20n | 384 / 6 | C |
| V3A | 220k, 422 V | 1.8k // 1u (+47k switched) | 220k series, 330k to ground | 213 / 1.6 | C |
| V3B follower | 422 V | 100k | direct | 415 / 216 | C |

- Masters 1M. Effects loop (V4) omitted here.
- Red presence: 25k pot + 3n + 22k from the treble wiper to ground. Orange presence: 25k pot + 100n at the
  feedback node (power amp).

| Power section | Value | Mark |
|---|---|---|
| Inverter | 1M leaks, 470, 10k, 4.7k; plates 82k / 90k (C?, perhaps 100k) each // 120p; 75p between plates | C |
| Power tubes | 4 x 6L6 (EL34 switch), 47n, 220k, 1.5k stopper, 1k (2 W) screen; bias -51 V / -39 V | C |
| Feedback | from the 8-16 ohm tap, 100n, 47k (a second 47k switched in parallel), a switch opens the loop (modern) | C |
| Supply | 350-0-350 V AC; silicon (4 x 1N4007) or 2 x 5U4; 460 / 454 / 422 / 406 / 402 V, choke, 2.7k, 22k, 15k; 30u nodes, 220u + 220u input pair | C |

## 5. 30 W EL84 top boost (top-boost drawing AC30/TB, anniversary issue, in [D5]; 1960 normal drawing [D6])

| Part | Value | Mark |
|---|---|---|
| Brilliant input stage | 220k plate, shared cathode 1.5k // 25u, 500p coupling, 500k log volume with 100p bright | C |
| Gain stage | 100k, 1.5k unbypassed, direct to the follower | C |
| Follower | cathode 56k | C |
| Inverter | plates 100k / 100k, 1.2k, 47k tail, 1M leaks, couplings 100n (top boost) | C |
| Cut | 250k log + 4.7n between the two inverter outputs | C |
| Power | 4 x EL84, grid leaks 220k, stoppers 1.5k, screens 100, **shared cathode 47 (10 W) // 250u** (top boost); no feedback | C |
| 1960 normal drawing | cathode 50 // 250u (noted as formerly 80), couplings 150n, cut 250k + 4.7n, GZ34, 4k anode to anode, inverter cathode 1.2k / 47k | C |
| Supply | 320 V at power node, 275 V preamp/inverter (22k), inverter plates 140 V | C |

The cathode-resistor disagreement of the first note is by issue: 80, then 50, then 47.

## 6. Rivera-type head (Knucklehead, rev 3, 1993, [D7])

Two channels. The signature KR-7 (three channels, 4 x EL34, 120 W, Focus and Presence, no resonance
[S1]) has no published drawing; this is its relative, not it. The scan carries handwritten changes
(marked "hw").

| Stage | Plate | Cathode | Coupling | Mark |
|---|---|---|---|---|
| V1A+B parallel | 47k | 1.37k (hw 560) // 47u | 1n to ch 1 volume; ch 2 through its stack; 1M volumes | C |
| V2A / V2B (one per channel) | 100k | 1.5k // 22u / 1.5k // 1u | ch 2: 4.7n; ch 1: 47n | C |
| V3B, V3A | 100k | 1.5k // 22u | 22n; boost switching, 100k/221k/2.2M networks, 1n on V3A plate | C? |
| V4A follower | 100k (hw) | 100k (hw 1.5k) | to ch 1 stack | C? |
| V4B recovery | 100k | 1.5k // 22u | 330k series, 22k to ground; 22n (hw 10n) | C |

Power: V5 inverter, plates 82.5k / 100k, 470k leaks, 680 cathode, 6.8k + 6.8k, inputs 10n and 100n,
outputs 22n; 4 tubes (EL34 bias -37 V, 6L6GC -47 V, 6550 -52 V), grid 2.7k, leak 150k, screens 1k;
presence 25k + 100n; Focus 250k + 33k + 22u in the feedback path. All C. Stage-to-stage routing under
channel switching was not fully traced.

## 7. EVH 5150 III, **50 W 6L6 combo** (Fender service diagram 7712822000 rev B, 2018, [D8])

Not the 100 W head, Stealth or EL34: those drawings were not obtained (listed on the maker's support page
[S2]). The sheet carries a proprietary/confidential notice.
**Decision (owner, 2026-12-27, told of the notice and its risk):** its component values are used as facts
about a circuit. The drawing, its text and its layout are not copied, stored or committed, and no brand
goes into the product. The 100 W head's own power section was not read: its tube count, supply and
transformer stay **A**.

Channel 3 (lead):

| Stage | Plate | Cathode | Coupling to next | Volts plate / cathode | Mark |
|---|---|---|---|---|---|
| V1B | 220k (68k + 470p // 560p // 270p at the node) | 1.8k // 1u | coupling cap (value not read), 1M gain (1M leak), 1n bright | 142 / 1.11 | C |
| V2B | 100k | 1.8k // 1u | 1n; 470k series, 820k to ground | 190 / 1.45 | C |
| V2A | 100k // 1n | 5.1k unbypassed | 22n; 330k to ground; 220k series | 230 / 3.15 (cathode: see below) | C |
| V3B | 220k | 1.8k // 1u | 22n; 1M series, 150k to ground | 175 / 1.30 | C |
| V3A | 220k | 2.2k | 22n; 1M series | 185 / 1.38 | C |
| V4B | 100k | 2.2k | 22n + 1M feedback to grid, 1M leak; 560k to follower, 220k + 330k (// 220n) | 205 / 1.77 | C |
| V4A follower | | 100k | stack | / 105 | C |

Channels 1/2: V1A 100k, 1.5k // 1u, 4.7n, 220p + 220k // 330k with 27k to ground, 250k gain pots with 4.7n;
V5B 100k, 1.5k // 22u, 4.7n; V5A 100k // 270p, 1.5k, 3.3n, 390k, 180k; V6B 100k, 1.5k // 22u, 430k into
150k + 430k (// 220n); V6A follower 100k. (C)

Supplies printed on the drawing (second reading, 2026-12-27): TP29 **270 V** (node W: V1, V2, V5), TP28 **315 V**
(node X: V3, V4, V6), TP27 **420 V** (node Y: inverter), screens 480, plates 485; inverter plates 273 (82k) and
263 (100k). Bias -59 V, "set to 60 mV at TP45". (C) Before this reading `apex.cpp` used rails worked back from the
cathode voltages (271 to 334 V).

**V2A's printed cathode does not fit its own drawing.** The figures were read right (text layer of the PDF:
+230 VDC, 5.1k, 820k, +3.15 VDC). But 270 V through 100k to a 230 V plate is 0.40 mA, which is 2.04 V across the
5.1k, not 3.15 V (0.62 mA, plate at 208 V). A 12AX7 with 227 V on the plate and -3.15 V on the grid is also past
cutoff (0.01 mA by the law we use). With the 270 V rail the model gives 230 / 2.05, by hand. So the plate is held
to the print and the cathode to the 2.04 V that rail, plate and resistors give; 3.15 V is recorded, not used.

Power: inverter 82k / 100k, 1M, 470, 10k, 4.7k, input 22n and 47n, 47p across plates; 2 x 6L6GC, 47n,
220k, 1.5k stopper, 470 screen; presence 10k + 68n // 68n; resonance 1M + 6.8n; feedback 39k; plates
485 V. (C)

## 8. VHT Ultra Lead type: **no public schematic found**

The maker is reported not to release them (forum, S). All component values are **A**.

| Fact | Source |
|---|---|
| 120 W, 4 x KT88 (6550 allowed), half power on 2 tubes; 12AT7 driver | manual [S3], magazine [S4] |
| 3 channels; rhythm and lead 4 gain stages each, clean 2; rhythm and lead share bass/mid/treble | [S4] |
| Presence is "active"; Depth is "variable damping" (acts on the loop); gain-stacking switch | [S3] |

## 9. Orange small head (Jim Root signature, 15 W): **no schematic found**

| Fact | Source |
|---|---|
| 15/7 W, 2 x EL84, 3 x ECC83, 1 x ECC81 (loop); gain, bass, middle, treble, volume | retailers (S) |
| Preamp is the dirty channel of the 100 W two-channel head he uses, 4 gain stages | retailers (S) |
| Preamp and stack values (both heads) | **A** |

A freely circulating, unsigned redraw of the **earlier single-tone-knob 15 W head** [D9] gives, for the
power end only: EL84 pair, shared cathode 120 // 220u, screens 470, grid 1.5k, 220k, inverter plates 100k,
1.2k + 47k tail, 1M leaks, couplings 100n, cut 500k + 2.2n, master 500k dual. Its preamp is a different
amplifier; do not use it for this head. Mark for reuse: A.

## Speakers and cabinets (additions)

| Speaker | W | Ohm | Sens. | Magnet | Fs | Range | Mark |
|---|---|---|---|---|---|---|---|
| G12 EVH | 20 | 8 or **15** (not 16) | 96 dB | ceramic 35 oz | 75 Hz | 75 Hz - 5 kHz | maker sheet [K1] |
| G12K-100 | 100 | 8 | 99 dB | ceramic 50 oz | 85 Hz | 80 Hz - 5.5 kHz | maker page [K2] |

| Cabinet | W x H x D mm, kg | Speakers | Mark |
|---|---|---|---|
| 1960AX / BX | 770 x 755 x 365; 35.4 / 37 | 4 x G12M-25, 100 W, 16 ohm | S, maker page [K3] |
| PPC412 straight | about 780 x 740 x 380; about 50 (46.5 on one listing) | 4 x Vintage 30, 240 W, 16 ohm, closed, 18 mm birch | S, retailers [K4] |
| Current 30 W 2x12 combo | 702 x 556 x 265 (W x H x D) | 2 x 12 in | S, retailer [K5]; vintage cabinet size still unknown |
| VHT/Fryette, Rivera 4x12 | not researched | | A |

No cabinet frequency response is published; unchanged from the first note.

## Who used what (additions)

| Player | Gear | Strength |
|---|---|---|
| Thomson, Iowa and Vol. 3 | VHT/Fryette Ultra Lead | magazine article [S4]; settles the first note's VHT claim for him, not Root's Iowa amp |
| Thomson, live 2016 | Rivera KR-7 heads, isolated 4x12; a stock 1985/86 Marshall 800 in the studio | rig tour [S5] |
| Root, live 2016 | Orange Rockerverb MkIII; signature small head is its dirty channel | [S5], retailers |
| Gojira, EVH III | as in the first note; which III variant per album is still unconfirmed | interviews |

## Open

- 5150 supply voltages and rhythm-channel routing; 5150 II / 6505+ not compared.
- EVH III 100 W / Stealth / EL34, KR-7, VHT, Rockerverb and signature-head preamps: no drawing read.
- Cascade-mod values: none published.
- Pot tapers beyond those stated, output-transformer impedances (except the 1960 AC30, 4k) and supply
  impedances: not found.

## Sources

Drawings (read 2026-12-27; `B` = https://el34world.com/charts/Schematics/files):
[D1] B/Peavey/Peavey_evh5150.pdf ·
[D2] https://www.drtube.com/schematics/marshall/1959u.gif ·
[D3] https://www.drtube.com/schematics/marshall/2203u.gif ·
[D4] B/Mesa_boogie/Boogie_dualrectifier.pdf ·
[D5] B/Vox/Vox_ac30.pdf (page 2) ·
[D6] B/Vox/Vox_ac301960.pdf ·
[D7] B/Rivera/Rivera_knucklehead.pdf ·
[D8] https://music-electronics-forum.com/filedata/fetch?id=983274 ·
[D9] B/Orange/Orange_tiny_terror.pdf

[S1] https://www.thomannmusic.com/rivera_kr7_mick_thomson_sign._head.htm
[S2] https://www.evhgear.com/support/
[S3] https://images.equipboard.com/uploads/item/manual/63982/vht-pittbull-ultra-lead-manual.pdf
[S4] https://www.guitarworld.com/gear/guitar-amp-heads/why-the-fryette-vht-pittbull-ultra-lead-was-the-greatest-high-gain-amp-of-the-90s
[S5] https://www.musicradar.com/news/guitars/rig-tour-slipknot-638502
[K1] https://celestion.com/productpdf.php?id=332
[K2] https://celestion.com/product/g12k-100/
[K3] https://www.marshall.com/us/en/product/1960ax-4x12-angled-cabinet?pid=1007278
[K4] https://www.zzounds.com/item--ORAPPC412C
[K5] https://www.thomann.co.uk/vox_ac30_c2_gitarrencombo.htm

## Speaker coils (slice L1, 2026-12-27)

The load of ADR-0417 section 9. **No maker's impedance curve was found for any of the six speakers**: the
Celestion pages [K6] show sound pressure only (some graphs carry an impedance axis but no impedance
trace), and state no Q, peak or inductance.

| Speaker (our name) | Nominal | Re | Mark |
|---|---|---|---|
| broad 75 (G12T-75) | 16 | 12.9 | maker [K6] |
| warm 25 (G12M) | 16 | 13.1 | maker [K6] |
| forward 60 (Vintage 30) | 16 | 12.9 | maker [K6] |
| tight 20 (G12 EVH) | 15 | 12.13 | maker sheet [K1] |
| bell 15 (Blue) | 15 | 11.8 | maker [K6] |
| solid 100 (G12K-100) | 8 | 7.0 | maker [K2] |

**Rise (A, from like speakers).** Jensen publishes free-air impedance curves for its C12Q (ceramic) and
P12Q (alnico) 12 in guitar speakers [K7]. The impedance has no scale of its own on the graph; we took 24
graph units a decade, which the sheets' own Re and RES figures bracket (20 to 26). Mean |Z| / Re of the two
8 ohm traces, read from the rendered page: 500 Hz 1.12, 1 k 1.41, 2 k 1.93, 3 k 2.26, 5 k 2.98, 6 k 3.40.
The scale's error is about +/-5 % at 1 kHz and +/-10 % at 5 kHz. Nothing of the sheets is stored.

**Fit (per ohm of Re):** L1 74.0 uH, L2 80.5 uH, R2 0.716 ohm. Worst point against the rise above, with
each speaker's resonance in parallel: 1.6 % (our fit script; the test allows 3 %).

**Peak (A):** 10 x Re. The Jensen sheets give 5.2 to 8.8 (their own table and curves disagree); an
Eminence 12 in guitar speaker's Thiele-Small figures (Qms 11.4, Qes 0.59) give about 20 [K8].

[K6] https://celestion.com/product/g12t-75/ (and g12m-greenback, vintage-30, celestion-blue) ·
[K7] https://cdn.shopify.com/s/files/1/0543/2003/8061/files/Specification_Sheet_-_C12Q___Jensen_Loudspeakers.pdf
(and ..._-_P12Q___...) · [K8] https://eminence.com/products/the_governor (read as a search summary, S)
