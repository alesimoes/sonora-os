# AS-2A: published timings and curves of the electro-optical cell (reference table)

- Date: 2026-12-09
- Author: researcher
- Scope: public documentation of the 1960s tube optical levelling amplifier
  and its T4/T4B cell, to compare with `plugins/native/opto` (AS-2A, id
  `org.sonora.opto`) and `common/dsp/include/sonora/dsp/opto.h`. Numbers
  only; no drawing or long text is copied (ADR-0004, ADR-0011 §3.3).
- Naming: this is a research note, so it cites the reissue manuals by their
  maker's title (as `native-fet-n2.md` does). Nothing in the product does.
- Tags on every line: **P** published (manual, paper or vendor page, read
  here); **P2** published but read only through a search summary or a
  secondhand quote (the page refused the fetch or was not read); **M**
  measured by someone, with the method; **U** unverified. **Nothing here was
  measured by us on hardware.** No real audio was used.

## Sources

| Ref | Source | How read |
|---|---|---|
| [M1] | Universal Audio, *Model LA-2A Leveling Amplifier* (reissue manual, rev. 1.3, 2000), https://media.uaudio.com/assetlibrary/l/a/la-2a_manual.pdf | Full text (pdftotext): specification page, p. 3, "Theory of Operation" T4 section pp. 9-10 |
| [M2] | Universal Audio, *Model 2-LA-2 Twin T4 Leveling Amplifier* (part 65-00035), http://media.uaudio.com/assetlibrary/2/-/2-la-2-manual.pdf | Full text: controls section; "Attack and Release" (printed p. 16); "Electro-Optical Compression/Limiting" (p. 18); "The Technical Stuff" (p. 19) |
| [W] | Wikipedia, "LA-2A Leveling Amplifier" | Fetched; cites [S03] and a Mixdown article |
| [S03] | W. Shanks, "Compression Obsession: The Amazing Release Character of the LA-2A", UA WebZine vol. 1 no. 3, June 2003, uaudio.com/webzine/2003/june/text/content4.html | **P2**: the page returned 404 to the fetcher; content only through [W] and search summaries |
| [T] | UA blog, "LA-2A Collection tips and tricks", https://www.uaudio.com/blogs/ua/la-2a-collection-tips-tricks | Fetched; it is about the plug-in, not the hardware |
| [A] | Access Analog, "The LA-2A: How an Optical Gain Cell ...", https://accessanalog.com/la-2a-optical-compressor-explained/ | Fetched; a secondary article quoting [M1] |
| [I] | IGS T4Bx replacement-cell listing (awave.com.au, economik.com) | **P2**: refused fetches; search summaries only; specs of a *replacement* part |
| [E] | F. Eichas, U. Zolzer, "Modeling of an Optocoupler-Based Audio Dynamic Range Control Circuit", Proc. SPIE 9948 (2016) 99480W | Read; it measures a VTL5C2 LED vactrol in a guitar compressor, **not** a T4 |
| [D23] | DAFx-23 paper 50 (port-Hamiltonian vactrol model), dafx.de/paper-archive/2023/DAFx23_paper_50.pdf | **P2**: search summary only; a vactrol again, not a T4 |
| [G] | Gearspace thread "LA2A limit mode attack time?" (gearspace.com/threads/la2a-limit-mode-attack-time.367872/) | **P2**: refused; search summary only; forum opinion |
| [K] | GroupDIY thread "New Kenetek T4B Opto-Attenuators ..." (groupdiy.com/threads/...72265/) | **P2**: refused; search summary only; forum |

No bench measurement of an original T4 or T4B with a stated method (step
size, endpoint definition, level) was found in public. Everything
quantitative about the original is a manufacturer statement. The nearest
thing to a measurement is [G]'s forum poster, and it is **U**.

## The table: what is published

| Quantity | Value | Tag | Source and wording |
|---|---|---|---|
| Attack | "very fast", no number | P | [M1] spec page |
| Attack, average | 10 ms ("the average Attack time is 10 milliseconds") | P | [T] (plug-in blog); [W] cites [S03] |
| Attack, 2-LA-2 | "approximately 10 milliseconds (though, like ratio, ... somewhat program dependent)"; "can be as low as 10 milliseconds, depending on the frequency of the incoming signal" | P | [M2] pp. 16, 19 |
| Attack, definition | not given anywhere; 63 %, 90 % and "time to react" are all used | U | [G] summary |
| Attack, forum measurement | about 50 ms to 63 % of 6 dB of reduction, one poster, method unknown | U (P2) | [G] summary |
| "10 microseconds" in some copies | a typo for milliseconds, per posters | U (P2) | Wikipedia talk page via search |
| Why the attack is fast | EL panel, not neon or incandescent lamps | P | [M1] p. 9 |
| Release, first stage | "approximately 0.06 seconds for 50% release" | P | [M1] spec page; [T]; [A] |
| Release, first stage, cell | "releases quickly (40-80 milliseconds) to approximately half of its off resistance" | P | [M1] p. 10; [M2] p. 19 |
| Release, full | "0.5 to 5 seconds for complete release depending upon the amount of previous reduction" | P | [M1] spec page |
| Release, tail, other wording | "the remainder ... 1 second to 15 seconds ... depending upon its frequency content" | P | [M2] p. 16 (the twin-T4 reissue) |
| Release, tail, other wording | "1 to 15 seconds for full release"; "between 1 and 15 seconds" | P | [W] (cites UA history article and Mixdown); [T] |
| The two tails disagree | 0.5-5 s [M1] against 1-15 s [M2, W, T]; none defines "complete" | P | the sources themselves |
| "The remainder ... as much as several seconds" | | P | [M1] p. 10; [M2] p. 19 |
| Memory | recovery "depends on how long light had been shining on it and how bright"; slower "if the unit has either been in compression for a while, or the amount of compression is large" | P | [M1] p. 10; [M2] p. 19 |
| Memory, time scale | "pre-rolling material for a minute or two, essentially saturating the photo-cell" trains the cell | P | [M2] p. 19 |
| Memory, time scale | the cell "seems to have a time constant of several minutes" | U (P2, one author's remark via a summary) | [S03] via search |
| Panel aging | the more aged the EL panel, the more reduction is needed; threshold shifts, attack and release "to a lesser degree" | P | [M2] p. 19 |
| Unit-to-unit spread | T4 modules "vary slightly between units in their release times" | P | [M2] (stereo remarks) |
| Replacement cell T4Bx | 10 ms attack, 60 ms to 50 % release; Kenetek sells five speeds | U (P2, vendor, a different part) | [I], [K] |
| Slower-release cells are slower on attack too | one poster | U (P2) | [K] |
| Gain reduction, max | up to 40 dB | P | [M1] spec page |
| Peak Reduction | sets the side chain's gain: "the greater the gain of this circuit, the lower the threshold and the greater the amount of compression"; the threshold is fixed; the output Gain control is after the cell and does not change compression | P | [M1] p. 10 |
| Peak Reduction, dial | 0-100, no dB mapping; the pot's taper is not published | P (dial), U (taper) | [A]; no source for the law |
| Compress | "low compression ratio"; 2-LA-2: "approximately 4:1, program-dependent" | P | [M1] p. 3; [M2] controls section |
| Limit | "higher compression ratio"; 2-LA-2: "up to Infinity:1, again, program-dependent" | P | [M1] p. 3; [M2] controls section |
| Average ratio | "roughly 3:1" (plug-in blog) | P (plug-in) | [T] |
| Ratio is program dependent | "both the degree of gain reduction and the compression ratio vary continuously with the incoming signal" | P | [M2] p. 18 |
| Compress/Limit circuit | compress shorts a series resistor so the side chain is pure feedback; limit opens it | U (P2, builders) | already U in `native-opto-n2.md` [S] |
| THD | < 0.35 % at +10 dBm, < 0.75 % at +16 dBm | P | [M1] spec page |
| Response | +-0.1 dB, 30 Hz to 15 kHz | P | [M1] spec page |
| Noise | 75 dB below +10 dBm | P | [M1] spec page |
| Gain, levels | 40 +-1 dB; +10 dBm nominal output, +16 dBm peaks; 600 ohm balanced | P | [M1] spec page |
| Vactrol analogue (not a T4) | VTL5C2 at 10 mA: below 1 kohm by 5 ms; after turn-off above 1 Mohm at 500 ms; the circuit's own attack settles after 100 ms because of C3 across the LED | M (a different cell) | [E] section 2 |

### What the published figures do not give

- No T4 or T4B resistance range, EL panel persistence, panel voltage or
  light-against-voltage law. [M1] gives only the circuit around the cell.
- No attack at several step sizes, and no release curve at a defined depth
  and hold time. The "1 to 15 s" and "0.5 to 5 s" ranges are the only
  published statements of the tail.
- No published THD or ratio curve against level or against Peak Reduction.
- The owner's schematic V2.2 (private; not read for this note): see "Open".

## What our model does today

Read from the code, not run. Numbers are from `brain/research/native-opto-n2.md`,
measured there on the owner's laptop (Release build, `native_opto`).

Cell: `OptoCell` in `common/dsp/include/sonora/dsp/opto.h`. One free-carrier
variable with linear (47 ms) and bimolecular (5/s) recombination and two
trap levels: trap 1 (capture 4/s, density 0.3, emission 1 s), trap 2 (1/s,
1.0, 8 s). EL law exp(-55/sqrt(v)) on the instantaneous drive, panel
persistence not modelled, drive limit 142 V, side-chain gain 310 at full
Peak Reduction, Peak Reduction a 100^p audio taper (`peak_reduction_share`).
Every cell constant is fitted to the ranges of [M1] (the file says so).

| Quantity | Published | Model (as measured in the note) | Verdict |
|---|---|---|---|
| Attack, 63 % | ~10 ms, undefined | 10.8, 4.8, 2.2, 1.7 ms for 3, 6, 10, 20 dB steps | Equal at 3 dB, faster above; slower than the forum's 50 ms (U) |
| Attack, 90 % | n/a | 31, 17, 11, 7 ms | n/a |
| Release 50 % | 60 ms (40-80) | 47, 53, 56 ms (10 dB held 1, 5, 20 s); 44 ms at 5 dB; 75 ms at 20 dB | Inside |
| Release 90 % | 0.5-5 s [M1]; 1-15 s [M2, W] | 0.68, 1.36, 1.80 s (10 dB held 1, 5, 20 s); 1.08 s at 5 dB; 1.85 s at 20 dB | Inside [M1]; at or under the low end of [M2], far from 15 s |
| Memory span | slower after a long hold; "a minute or two" to saturate [M2]; "minutes" (U) | 90 % time grows 2.6x from 1 s to 20 s; trap 2 emission 8 s | Probably short |
| Max reduction | 40 dB | 39.97 dB | Matches |
| Compress ratio | ~4:1 [M2], ~3:1 average [T] | 2.4:1 at 3 dB to 4.0:1 at 15 dB | Plausible |
| Limit ratio | up to infinity:1 [M2] | 2.6:1 at 3 dB, 18.6:1 at 15 dB, negative slope beyond | Plausible; the shape comes from builders (U) |
| THD +10 dBm | < 0.35 % [M1] | 0.113 % max at 1 kHz, gain movement only | Under; no tubes in this model |
| Response | +-0.1 dB | 0.0002 dB | Matches (the tap is taken as buffered, U) |

## Where the model probably diverges

Hypotheses; none checked against hardware.

1. **Memory is too short.** [M2] says a minute or two of pre-roll saturates
   the cell, and [S03] (via summary, U) says minutes. Trap 2's 8 s emission
   time, and a suite that holds 20 s at most, flatten the 90 % time near
   1.8 s. A longer trap (tens of seconds) and a hold test of 60-120 s would
   decide this, and whether 1-15 s is reachable.
2. **The tail's end is undefined.** The suite's "complete release" is 90 %
   in 0.5-5 s ([M1] only). If the product should reach [M2]'s 1-15 s, that
   may be a different endpoint (95-99 %) and not a different cell. The bar
   should say which published figure it follows.
3. **EL panel persistence is left out.** Attacks of 1.7-2.2 ms at 10-20 dB
   are faster than any quoted "10 ms average". A panel lag of a few ms would
   move the 63 % attack toward the published figure and low-pass the ripple
   that sets aliasing. No public figure exists; the owner's hardware or
   the 2-LA-2/T4Bx specs would settle it.
4. **Attack against step size and frequency.** Published attack is "somewhat
   program dependent" and frequency dependent [M2]. The model's dependence
   comes from the C6 high-pass and the half-cycle light; it is plausible
   and unchecked.
5. **Release depends on "frequency content"** [M2 p. 16] with no mechanism
   given. The model's recombination depends on level, not explicitly on
   frequency.
6. **Topology differs from the owner's circuit.** The model follows the
   reissue manual (R6/R7 divider, cell shunt, buffered tap). The project
   memory says the owner's V2.2 uses the T4B as the shunt at V1's grid
   behind a 2:1 input transformer, with a 6AQ5 pentode driver. The divider,
   the tap and `amp_gain` 310 are then stand-ins, and the ratio and THD rows
   above belong to that topology, not to the owner's.
7. **Peak Reduction taper** 100^p is ours; no source gives the pot's law.
8. **Panel aging and unit spread** [M2] are real variation (threshold shifts,
   release times that differ between modules). Do not tune to one unit.
9. **Tubes and transformers** are not in `opto.h`; THD and the behaviour near
   +16 dBm come from the output stage of the owner's circuit.

## Open

- The owner's V2.2 schematic and `planning/plans/plugins.as-2a-owner.md` are
  not on `main` (local branches `as2a-plan`, `as2a-s1`... exist); not read.
  ADR-0356 on `main` is "Finisher profiles"
  (`brain/decisions/ADR-0356-finisher-profiles-pro.md`), not the AS-2A ADR the
  task names; whoever reserves the number should recheck it.
- [S03], [G], [K], [I], [D23] were not read in full (refused or 404): their
  lines are P2/U. Fetch from an allowed network or ask the owner for copies if
  one matters.
- The SignalTrain LA-2A recordings (CC BY 4.0, Zenodo 3824876) are the one
  public hardware reference for release behaviour; not used here. The refit is
  already a follow-up in `native-opto-n2.md`.
- The owner can measure his own T4B: step a 1 kHz tone by 6, 10 and 20 dB
  with holds of 1 s, 10 s and 120 s, and record the cell's resistance or the
  gain-reduction meter. That would give this table an **M** column.
