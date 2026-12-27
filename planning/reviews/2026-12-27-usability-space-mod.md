# Usability review: space, modulation, stereo and utility plugins, 2026-12-27

Study only: no source change, no build, no commit. Ten plugins, each judged as a studio engineer
trying to use it: AS Reverb, AS Echo, AS Chorus, AS Phaser, AS Tremolo, AS Imager, AS Stereo Lock,
AS Bass Mono, AS Utility, AS Tuner.

## What was checked, and how

- **Measured**: the installed LV2 bundles, package `sonora 0.0.1+20261224170130.g6482701d4`
  (built 2026-12-24, `/usr/lib/lv2/sonora-*.lv2`). **This is an older build than `origin/main`.**
  A throwaway ctypes LV2 host loaded each `.so`: 48 kHz, 256-frame blocks. No build was made and no
  newer binary of these ten exists on the machine, so nothing merged after 2026-12-24 was measured.
- Signals, synthetic, 3 to 12 s: pink noise (full band, and 60 Hz to 12 kHz), a stereo programme
  (centre plus independent sides, correlation +0.8), sines, impulses, saw-wave notes, bursts.
  Measures: level in/out, L/R correlation, mid and side level, mono-sum loss, band levels, impulse
  responses, transfer functions, largest sample step when a control moves.
- **Read, not measured** ("source"): the editors (`ui/qt/src/plugin_face_racks*.cpp`,
  `ui/qt/qml/Faceplate*.qml`, `InsertPanel.qml`) on `integration/2026-12-27`. Nothing was looked at
  on screen and the running application was not touched, so "fits 1280x720" is not verified here.
- Since the installed build, for these ten: `origin/main` has #1389 (AS Reverb spread stage and
  early reflections) and #1390 (everything reachable at 1280x720). `integration/2026-12-27` adds
  live reconfigure (AS Tuner's `range`) and removes dead controls; it changes no DSP of these ten.
  All three are **unmeasured**.

## What holds for all ten (measured)

- Bypass nulls to -171 dB at the reported latency; latency is 0 except AS Tuner (1030 samples).
- No click when a control moves, except the two cases listed under AS Bass Mono.
- Stereo and mono bundles both load and run.

## Missing for all ten (source)

| Gap | Evidence | Size |
|---|---|---|
| No presets | `InsertPanel.qml:24-26, 461`: the preset row is an empty slot, "the engine's preset store has no interface message yet"; no `presets/` directory under any `plugins/native/<name>` | L, one piece of work for the whole suite |
| No level meters on seven of them | Only AS Reverb, AS Echo and AS Stereo Lock declare `in`/`out` meters; chorus, phaser and tremolo declare only the LFO phase; imager, bass mono, utility and tuner declare none | S each |
| The rack faceplate draws no meter of its own | `FaceplateRack.qml:30-45`: a needle only for `gain_reduction`, a readout if declared, and the AS Bass Mono curve | M |

A/B compare and Bypass exist in the panel header for every plugin (`InsertPanel.qml:365-385`).

## Per plugin

### AS Reverb: needs fix

Expected: a studio reverb with a choice of spaces (plate, chamber, room, hall), a tail that opens
across the stereo field, and presets. The panel is titled "PLATE & CHAMBER".

| Finding | Measured (installed build) | Fix | Size |
|---|---|---|---|
| One algorithm only | A single 16-line feedback delay network; no type control. The panel's "PLATE & CHAMBER" names two spaces it does not offer | Add a type switch with distinct voicings (plate, chamber, room, hall), or retitle | L |
| Wet does not follow the input's side | Hard-left impulse: wet L -70.2, R -70.1 dBFS, first 100 ms L -55.1, R -55.1 | **#1389 on main, unmeasured** | - |
| No early reflections, the tail starts at once | First arrival 0.0 ms at every Size; 0-20 ms is already at the tail's level | **#1389 adds seven taps a side, unmeasured** | - |
| Size barely changes the room | Size 0/30/70/100: decay 1.60/1.62/1.64/1.63 s, first arrival 0.0 ms in all four; only the first 50 ms get sparser | Make Size move the early pattern and the build-up time | M |
| Tail rings more than a dense room | Spectrum of the tail, 200 Hz to 4 kHz, peak over median 17.4 dB; decaying noise of the same length measures 10.9 dB. There is no modulation in the network | Slow modulation of the line lengths, with a depth control | M |
| Level drops on insert | Default Mix 25 %: -2.4 dB, dry at -2.5 dB (linear crossfade); Mix 50 %: dry -6.0 dB | Keep dry at unity up to 50 %, or separate Dry and Wet | S |
| Works | Decay 0.2/1/2/5 s measures 0.18/0.81/1.64/4.08 s broadband (1 kHz band 0.22/0.99/2.13/5.13); pre-delay exact (0, 10, 100, 250 ms); Width 0 is exactly mono, 100 gives late correlation 0.0 (wet mono-sum loss -2.3 dB); Freeze holds (-23.9 then -23.8 dBFS after 6 s); low/high cut and decay ratios act; no click | - | - |

Panel (source): 14 controls on a three-unit rack, in/out meters and a decay curve drawn by the
generic telemetry. No ducking, no early/late balance.

### AS Echo: needs fix (the sound is right for a clean delay, the panel promises another unit)

Expected: the panel reads "TAPE ECHO" with a deck, "ERASE RECORD PLAY". A tape echo darkens,
saturates and wobbles each repeat.

| Finding | Measured | Fix | Size |
|---|---|---|---|
| A clean digital delay under a tape panel | Fourth repeat against the first: -9.3 / -9.3 / -10.0 dB at 100 Hz / 1 kHz / 8 kHz, which is the feedback alone; no saturation, no wow | Add repeat saturation and wow from `common/dsp/tape`, with a Clean/Tape switch; or redraw the panel as a digital delay | M |
| Feedback can run away | Feedback 95 %, 100 ms, 1 s of pink noise at -6 dBFS: peak +10.9 dBFS | Soft limit in the loop | S |
| Level drops on insert | Default Mix 40 %: -3.2 dB, dry at -4.4 dB | Dry at unity up to 50 % | S |
| SYNC follows the panel's tempo, not the session's | The TEMPO parameter sets it (140 BPM, 1/4: 428.6 ms, exact). Source: nothing in `plugins/host/src` writes a time position, only the URIDs are mapped. Unverified in the running application | Host sends tempo; panel shows which tempo is in use | M (plugin-engineer) |
| Works | Times exact (500 and 375 ms at default, 4000 ms max); ping-pong alternates (hard-left: L 200 ms, R 400 ms); Link copies left to right; HPF/LPF act on the repeats (-27.7 dB at 100 Hz, -22.6 dB at 8 kHz); a time change does not click | - | - |

No ducking and no modulation; both are common on a mix delay (M).

### AS Chorus: needs fix

Expected: a string chorus that widens and thickens without thinning the low end.

| Finding | Measured | Fix | Size |
|---|---|---|---|
| Spread collapses to mono at ordinary settings | L/R correlation: 2 voices, spread 100 %: +1.00; 4 voices, spread 50 % (the default spread): +1.00, and 100 %: +1.00. Cause (source, `chorus.cpp:90,136`): the right channel's phase offset equals the spacing between voices, so both sides hold the same set of voices | Offset by half the voice spacing, or give each side its own voice phases | S |
| Thins the bass | Default, 60 Hz band: -8.2 dB (mono sum -9.2). A 62.5 Hz note comes out 14 to 27 dB down: the 8 ms delay at Mix 50 % puts a notch there | High-pass the wet path (about 150 Hz), or a Low Cut control | S |
| Level drops on insert | Default: -3.2 dB from 120 Hz up; mono sum a further -1.3 dB | Dry at unity, wet added | S |
| Feedback +70 % | +4.8 dB on full-band pink | Compensate | S |
| Works | Rate, depth, delay, shape, voices all act; changing voices does not click | - | - |

### AS Phaser: good

Stages 2/4/6/8/12 give 1/2/3/4/6 notches (measured at depth 0); flanger mode gives a 1.5 ms comb;
spread 0 is mono, 100 gives correlation +0.53; mode and stage changes do not click. Default level
-2.4 dB, which is what a notch sweep at 50 % does. Feedback 85 %: +5.2 dB at 5 kHz, peak +1.8 dB.
Follow-ups: DELAY is inert in phaser mode, CENTRE and STAGES in flanger mode (measured identical
output); check that the panel hides them in the wrong mode (S). No tempo sync (S).

### AS Tremolo: good

Rate exact (4.00 and 20.00 Hz); depth 100 % reaches silence; soft square does not click; auto-pan
keeps the summed power constant (ripple 0.0 dB); spread 100 % alternates the sides. Default depth
50 %: mean level -2.3 dB, the peak stays at unity. Follow-ups: no tempo sync, the first thing a
mixer reaches for on a tremolo (S); SPREAD is inert in PAN mode (S, hide it).

### AS Imager: needs fix

Expected: a band imager with a correlation meter, per-band listen, and a way to open a narrow
source.

| Finding | Measured | Fix | Size |
|---|---|---|---|
| No meter at all | No meter declared; nothing shows correlation or width | Correlation and per-band width meters | M |
| Nothing stops an out-of-phase result | Decorrelated input, all bands at 200 %: correlation -0.55, mono-sum loss -6.5 dB, level +3.8 dB | Correlation meter with a warning; optional mono-safe limit on the side | S-M |
| Not transparent when set to do nothing | All widths 100 %: level unchanged, but output minus input is as loud as the input (-25 against -25 dBFS): the crossover's phase rotation is always in (mid phase 175 degrees at 150 Hz) | Pass the input through while every width is 100 %, with a crossfade | S |
| Cannot widen a mono source | Mono input at 200 %: side -240 dBFS. It scales the side that is already there | A decorrelating "stereoize" amount per band | M |
| Works | Side gain per band exact (0 % removes, 200 % is +6.0 dB), crossovers at -6 dB, mid untouched (0.0 dB), no click | - | - |

### AS Stereo Lock: needs fix

Expected: a bus tool that fixes a drifting balance without touching deliberate panning.

| Finding | Measured (defaults) | Fix | Size |
|---|---|---|---|
| The image moves after every panned hit | Tom bursts alternating hard left and right every 0.5 s over a centred bed: the hits stay (12.6 in, 11.4 dB out), but the centred bed in 150-400 Hz is pushed 1.5 to 3.0 dB to the opposite side for 0.3 to 0.5 s after each hit | Much slower defaults (window and attack in seconds), or freeze on transients | S for defaults, M for the transient hold |
| A deliberate pan is undone | One hard-left instrument (150 Hz to 4 kHz) over a centred mix: band balance 6.8 / 7.1 / 4.9 dB in, 1.7 / 1.2 / 0.2 dB out | Default to measuring only (amounts 0), the operator raises what he wants; or a slower, gentler default | S |
| The help text is wrong | "With nothing to correct ... the output is the input": on a balanced mix, and at Mix 0 %, output minus input is +0.3 dB against the input. Level is unchanged; the six-band split rotates phase (-171 degrees at 100 Hz) | Correct the text, or pass through while no band corrects | S |
| Works as designed | Right +3 dB above 2 kHz: corrected to within 0.4 dB; left +2 dB everywhere: corrected above 150 Hz; decorrelated input narrowed to its targets (correlation 0.44 to 0.50); level unchanged (+0.01 dB); a 4 dB step is corrected in about 2 s | - | - |

Panel (source): 35 parameters on one 900-wide plate drawn from a 1200 x 400 design, with per-band
balance and correlation meters, before and after. It is the only one of the ten with meters that
show what it does. Too many controls for a first use; a single Amount macro would help (M).

### AS Bass Mono: needs fix

| Finding | Measured | Fix | Size |
|---|---|---|---|
| CLEAN does almost nothing at the frequency on the dial | Mono Below 90 Hz, Clean: side -0.2 dB at 60 Hz, -4.5 dB at 30 Hz, +1.2 dB at 150 Hz. At 200 Hz: -5.1 dB at 60 Hz. The 12 dB slope at 90 Hz gives -10.3 dB at 60 Hz. Source (`side_crossover.cpp:65-71`): high = input minus two one-poles, a 6 dB/oct cut whose corner sits near a third of the dial | Scale the corner so the side is -6 dB at the dial's frequency; show the true curve | S |
| Click when Width Low reaches 100 % | A 70 Hz tone, Width Low 0 to 100 %: a single-sample jump from 0.075 to 0.236 (signal peak 0.25) 20 ms after the move, where the plugin switches to straight-through | Crossfade into the pass-through | S |
| Default slope leaves a panned bass on the wrong side | Hard-left 60 Hz, default (90 Hz, 12 dB/oct): L -19.8, R -16.2 dB, where centred is -18 / -18. Mono sum unchanged (0.00 dB) | Default to 24 dB/oct (side -15.7 dB at 60 Hz) | S |
| Works | Mid untouched; Width High 200 % is +6.0 dB above the corner; 100 % / 100 % nulls (-152 dB); the panel draws the curve | - | - |

AS Imager's low band does the same job. Folding Bass Mono into the Imager as a mode would leave one
tool to learn (M); not a reason to remove it today.

### AS Utility: good

Gain exact (-72 to +24 dB), polarity, swap, balance (linear: the far side falls, the near side
stays at unity), width, mono (-6 dB sum) and DC block (0.1 DC to 3e-10, -0.3 dB at 20 Hz) all
measured correct; a gain move does not click. Follow-ups: the mono bundle still exposes INV R,
SWAP, BALANCE, WIDTH and MONO, which can do nothing on a mono track (S, hide them); no level or
correlation meter (S); no mute below -72 dB (S).

### AS Tuner: needs fix (the correction is good, the panel is blind)

| Finding | Measured | Fix | Size |
|---|---|---|---|
| No display | No meter declared: the panel shows neither the note heard nor the correction applied | Detected note, target note and cents, as meters | M |
| VOICE range needs a re-activation | E2 +30 cents with range set to LOW while running: 83.86 Hz out (uncorrected); after re-activation 82.40 Hz | **Live reconfigure on `integration/2026-12-27`, unmeasured** | - |
| One detector for both channels | Different notes left and right (A3 +30 c, E4 -30 c): right 330.0 Hz (correct), left 227.6 Hz (moved the wrong way) | Say "for a mono voice" on the panel, or detect per channel | S |
| Works | A3 +30 c and -45 c land 0.7 cents from the note, A4 and A2 within 0.7; Amount 50 % leaves +15.1 c; Amount 0 nulls (-147 dB); unpitched noise passes untouched (-149 dB); vibrato of 40 cents is flattened at Speed 0 and kept at 50 ms (31 c) and 400 ms (38 c); reference 432 Hz retargets; residue between harmonics -49 dB, level ripple 0.9 dB; latency 1030 samples, reported | - | - |

No formant control and no per-note editing; the second is what the best-known pitch tools are used
for and is a separate product (L).

## Verdicts

| Plugin | Verdict | First fix |
|---|---|---|
| AS Reverb | needs fix | Measure #1389, then space types and modulation |
| AS Echo | needs fix | Tape character or a panel that says digital; loop limit |
| AS Chorus | needs fix | Spread collapse, bass notch, level |
| AS Phaser | good | - |
| AS Tremolo | good | Tempo sync |
| AS Imager | needs fix | Correlation meter |
| AS Stereo Lock | needs fix | Defaults that do not move the image |
| AS Bass Mono | needs fix | Clean corner, click |
| AS Utility | good | - |
| AS Tuner | needs fix | Note and cents display |

None is unusable and none should be removed.

## Suggested order

1. Small DSP defects with a regression test each: chorus spread, chorus low cut, bass mono Clean
   corner and click, stereo lock defaults, echo loop limit, dry-at-unity mix law (all S).
2. Build `origin/main` and measure #1389 against the owner's complaint about the chamber's stereo.
3. Meters: imager correlation, tuner note display, level meters on the seven without them.
4. Presets for the whole suite.
5. Reverb space types and modulation; echo tape character.
