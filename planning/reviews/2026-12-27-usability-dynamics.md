# Usability of the dynamics, AS Tube EQ and mastering plugins, measured (2026-12-27)

Study only: no source change, no build, no commit. Asked by the owner: "I should
not have to tell you why each plugin is unusable."

## How it was measured

- **Binaries**: the installed LV2 bundles, package `sonora 0.0.1+20261224170130.g6482701d4`
  (`/usr/lib/lv2/sonora-*.lv2`). This is an **older build** (2026-12-24); nothing from
  `origin/main` or the open branches was built or measured.
- **Host**: a throwaway ctypes LV2 host, 48 kHz, 256-frame blocks, stereo bundles. Parameters
  marked `reconfigures` were set, primed for one block and the plugin re-activated, so they were
  measured as they behave after a reload; "live" means changed while running.
- **Signals**: 6 to 10 s copies (never the originals) of the owner's `uofend` stems: kick (peak
  -0.2 dBFS), snare (-0.2), tom, hi-hat, overheads, bass (-7.1), the stereo mix (-21.5 LUFS, peak
  -2.9). Synthetic: pink noise -18 dBFS RMS, sines, tone steps, and a **synthetic** voice (vowels
  on 200 Hz harmonics, 110 ms "s" bursts of 4.5 to 11 kHz noise 3 dB under the vowels). There is no
  vocal stem in the copy, so every de-esser figure on "voice" is the synthetic one.
- **Definitions**: level jump = RMS out minus RMS in at the defaults. Attack/release = time to
  cover 63 % of the gain change in dB after a tone step (a one-pole in dB reads its time constant
  there). LUFS = BS.1770 gated, own implementation; true peak = 4x oversampled.
- **Not measured**: the editors on screen (panel statements are read from `ui/qt/src/plugin_face_racks*.cpp`,
  `plugin_faceplate.cpp` and `ui/qt/qml/Face*.qml` of this checkout and say "source"), the meters'
  values (they are not LV2 ports), CPU class, zipper noise, sample rates other than 48 kHz, the
  application's routing of a key input. Nothing in the running application or the owner's sessions
  was touched.

## Verdicts

| Plugin | Verdict | Main reason |
|---|---|---|
| AS De-esser | **unusable** | absolute threshold, narrow bell, set blind |
| AS Gate | **needs fix** | half the knobs dead per mode, closes at least 40 ms late, EXT KEY silences the track |
| AS Compressor | **needs fix** | -2 to -8 dB on insert, AUTO make-up adds 4 to 7 dB and clips, attack 1.5x the knob |
| AS-1176 | **needs fix** | release 10x slower than the knob, -7 to -10 dB on drums on insert |
| AS-2A | **good** | behaves like the class; small items only |
| AS-436 | **needs fix** | -5 to -11 dB on insert, reduces at every level |
| AS Bus Compressor | **good**, small fixes | attack 2.2x the knob, SAG does nothing |
| AS Tube EQ | **unusable as shipped** | three selectors dead live, and the default 20 Hz low boost is below the kick |
| AS Limiter | **needs fix** | default (no look-ahead) distorts bass 3 to 13 % and overshoots the ceiling |
| AS Multiband | **needs fix** | DSP works; no band meters on the panel, crossovers dead live, AUTO adds 4.4 LU |
| AS Mastering | **remove** (replace by `native-mastering-v2`) | no meter at all, auto level rides the song for 15 s, same limiter |

Level jump on insert at the defaults (RMS / peak, dB):

| Plugin | pink -18 | kick | snare | bass | mix | voice |
|---|---|---|---|---|---|---|
| De-esser | -0.3 | 0.0 | -0.1 | 0.0 | 0.0 | -0.4 (overheads -2.4) |
| Gate | 0.0 | 0.0 | 0.0 | 0.0 | 0.0 | 0.0 |
| Compressor | -4.1 / -3.1 | -7.7 / -1.5 | -2.6 / -0.8 | -3.4 / -2.1 | -1.9 / -3.0 | -3.4 / -1.1 |
| AS-1176 | -4.2 / -3.7 | -10.3 / -8.2 | -7.0 / -5.6 | -3.3 / -2.9 | -2.5 / -4.8 | -3.2 / -0.7 |
| AS-2A | -1.5 / -0.9 | -5.4 / -0.5 | -3.3 / -0.2 | -1.6 / -0.6 | -0.7 / -1.2 | -2.5 / -0.9 |
| AS-436 | -7.4 / -7.4 | -11.4 / -10.6 | -9.2 / -6.6 | -4.7 / -5.6 | -5.0 / -7.5 | -4.8 / -3.8 |
| Bus Compressor | -0.4 | -3.3 / -0.5 | -0.6 | -0.2 | -0.2 | -0.2 |
| Tube EQ | 0.0 | 0.0 | 0.0 | 0.0 | 0.0 | 0.0 |
| Limiter | 0.0 | -0.5 / -0.8 | -0.3 / -0.8 | 0.0 | 0.0 | 0.0 |
| Multiband | -0.5 / -0.7 | -3.2 / +0.4 | -0.5 | -0.3 / +0.4 | -0.2 / -2.0 | -0.4 / +1.1 |
| Mastering | 0.0 | -0.6 / -0.8 | -0.4 / -0.8 | 0.0 | 0.0 | 0.0 |

## Shared findings (source unless marked)

- **No value on the panel.** A knob with a logarithmic taper is printed 0 to 10
  (`plugin_face_racks.cpp:12-14`); the value is in the tooltip and by double-click only
  (`FaceKnob.qml:7-8,176`). So every FREQUENCY, ATTACK, RELEASE and RATIO knob on these panels shows
  no Hz, ms or ratio. Fix: a value window under the knob being turned. Size M, one change for all racks.
- **The only meter is a gain-reduction needle** (`FaceplateRack.qml:237-248`), fed from channel 0
  (plan D7, not measurable here). Nothing shows the detector level against the threshold. `in` and
  `out` meters are declared by every plugin and not drawn on a rack panel.
- **Size**: a panel is drawn 900 wide and scaled, 166 / 249 / 332 px high for 2 / 3 / 4 units
  (`FaceplateView.qml:6`, `FaceplateRack.qml:79`), with the generic list of the remaining
  parameters under it. That fits 1280x720 on paper; it was not checked on screen.
- **EXT KEY with nothing on the key input** (measured, the host fed silence): the gate outputs
  silence (-107 dBFS), the compressor, AS-1176, AS-2A and AS-436 stop compressing (output = input
  within 0.03 dB). What the application feeds an unrouted key was not checked. Fix: fall back to the
  internal detector while the key is silent or unrouted, or do not draw the switch without a route. S-M.
- **Measured attack is longer than the knob** in every feed-forward design: AS Compressor,
  AS Multiband and AS Mastering's compressor 1.5x (10 -> 15 ms, 100 -> 152..158, 300 -> 451..461),
  AS Bus Compressor 2.2x (3 -> 6.3, 10 -> 21.9, 30 -> 68.8 ms). Release matches the knob within 2 %
  in all of them. Fix: rescale the coefficient, or state the definition in the help. S each.
- **AUTO make-up is a fixed gain, not level matching** (measured): AS Compressor +7.5 dB at the
  defaults, which is +4.1 to +5.6 dB RMS on bass, voice and mix and +6.7 dB of peak on the snare
  (to +6.5 dBFS). AS Multiband: the mix goes from -21.5 to -17.1 LUFS while no band is compressing.
  Fix: make-up from the measured reduction, slow. M.

## Per plugin

### AS De-esser: unusable

Measured, defaults:

- Same voice at -10 / -20 / -30 / -40 dBFS RMS: reduction on the "s" 7.2 / 5.0 / 0.7 / 0.0 dB.
  The setting depends on the track's level (plan D1: **confirmed**).
- Where the cut lands on the "s" (voice at -14): -11.4 dB at 6 to 7 kHz, -7.2 at 4.5 to 5.5,
  -4.5 at 9.5 to 11 kHz (plan D2: **confirmed**). At range 40 / ratio 20: -27.9 against -12.6.
- Wide mode at the defaults: the "s" -11.6 dB at every band, and the vowels after it -6.6 dB (the
  whole voice ducks). At range 40: vowels -21.9 dB.
- Cymbals trigger it: overheads reduce 2.0 dB median, over 1 dB for 75 % of the time; hi-hat 56 %.
- Listen plays the band-pass (below 4 kHz -17 dB), not what is removed (D4: **confirmed**).
- Attack below 0.5 ms does nothing: 0.05 -> 0.48 ms, 0.5 -> 0.88 ms (the detector's RMS window).
  Release matches (60 -> 61, 300 -> 300, 1000 -> 995 ms). `knee` moves the output by -50 dB re
  signal: inaudible.
- Plan D6 (wide-mode distortion): **not supported**. A 500 Hz tone under "s" bursts gains products
  at -57 dB re the tone at the defaults and -49 dB at the fastest attack and release.

Panel (source): FREQUENCY is printed 0 to 10 with no Hz; the meter is the reduction needle only;
ten controls.

Fix list: the plan's redo (5.1), L. Measured additions: the relative threshold must hold the same
reduction over at least a 30 dB range of track level; the cut must be within 3 dB from 4.5 to
11 kHz; drop `knee`; floor the attack knob at 0.5 ms.

### AS Gate: needs fix

Measured:

- Gate mode: `ratio` and `knee` change the output by under -45 dB. Expander mode: `hold` and
  `hysteresis` change nothing (-213 dB). All four are drawn in both modes (plan: **confirmed**).
- The gate cannot close fast. Tone -10 dBFS switched off, hold 0: the gain starts to fall after
  39 ms at release 1 ms and 49 ms at release 100 ms. The detector's own release adds about 40 ms
  that no knob shows (**new**).
- Attack matches (0.5 -> 0.35 ms, 10 -> 9.8, 100 -> 99). Hold matches (500 -> +500 ms).
- No look-ahead: at the default 0.5 ms attack with the threshold at -30, the first millisecond of a
  hit loses up to 3.5 dB (snare) and 6.5 dB (tom), but the peak over the first 10 ms loses 0.0 dB
  median, 1.9 dB worst. The plan's look-ahead is a refinement, not the reason it is hard to use.
  Attack 5 ms removes 17 dB of the snare's peak.
- Without hold a decay chatters: snare 202 open/close transitions in 10 s at hold 0, 16 at the
  default 20 ms (9 hits). The default is right; the hold knob is essential and reads 0 to 10.
- EXT KEY with a silent key: track silent.

Panel (source): nothing shows open / hold / closed, or the key level against the threshold.

Fix list: draw `ratio`/`knee` only in EXP and `hold`/`hysteresis` only in GATE (S, the
`only_when` helper exists); detector release short enough that the hold and release knobs are the
whole closing time (S, test first); open/closed lamp and a key-level bar with the threshold mark
(M); EXT KEY fallback (S); look-ahead (M, optional).

### AS Compressor: needs fix

Measured: threshold -20, ratio 4, attack 10 ms on stems recorded near full scale gives -7.7 dB RMS
on the kick with only -1.5 dB of peak (the click passes, the body is pressed: over 6 dB of
reduction for 25 % of the time). Static curve as printed (-5.3 dB at -12, -14.0 at 0 dBFS). Release
exact. Attack 1.5x. AUTO make-up as above. EXT KEY as above. `knee` is subtle (-32 dB).

Panel (source): the plate reads "BUS COMPRESSOR" although AS Bus Compressor is another plugin;
ATTACK, RELEASE, RATIO are 0 to 10.

Fix list: plate text (S); defaults that reduce 2 to 3 dB on a hit near full scale, or AUTO on by
default once it level-matches (S + M); attack scale (S); EXT KEY fallback (S).

### AS-1176: needs fix

Measured:

- **Release**: after 7 to 12 dB of reduction, 63 % recovery takes 0.54 to 0.93 s at the fastest
  setting (59 ms on the knob), 1.3 s at the default (250 ms) and 3.3 s at the slowest; 90 % takes
  2.2 / 3.1 / 6.0 s. The plan quoted 0.36 s to half from the header; measured, it is about ten
  times the knob at every setting. A unit of this class that cannot let go between hits presses
  the drums flat, which is what the owner hears.
- **Attack**: 63 % in 0.5 to 0.7 ms at the fastest, but 90 % takes 20 to 580 ms: a slow second
  stage keeps adding reduction.
- Ratios measured between -12 and 0 dBFS: 3.1, 5.5, 8.6, 15 for 4, 8, 12, 20. All-buttons: about
  3:1 with the threshold 13 dB lower (-13.4 dB at -12 dBFS against -4.6): **confirms** the plan.
- On insert: kick -10.3 dB RMS / -8.2 peak, snare -7.0 / -5.6, reducing over 1 dB for 89 to 98 %
  of the time on every stem.
- `quality` after a reload: eco 0 samples, standard 45, high 47; aliasing on a 5 kHz tone in fast
  limiting -68 dBc eco, -94 dBc standard.

Fix list: release law so the knob's 50 ms to 1.1 s is what is measured, regression test first (M);
remove or bound the second attack stage (S-M); default input so a full-scale stem reduces 3 to
5 dB (S); all-buttons per the plan (M).

### AS-2A: good

Measured: attack 4.8 to 6.1 ms; release two-stage, 63 % in 73 to 84 ms and 90 % in 1.1 to 1.3 s,
as the class does. Peak reduction 70 (default) gives 4.2 dB on a -12 dBFS tone and 2.9 dB on the
voice. Peak reduction at 40 or less reduces nothing on any stem, even the kick at full scale: the
lower 40 % of the knob is empty. Limit against compress differs by 1.6 dB at 0 dBFS. `quality`
changes latency (0 / 45 / 47) and nothing audible (residue -132 dBc in every mode).

Fix list: rescale PEAK REDUCTION so the travel starts where reduction starts (S); drop `quality`
from the panel, it only adds latency (S); default 50 to 60 so insert is within 1 to 2 dB (S).

### AS-436: needs fix

Measured: at the defaults it reduces at every level (-0.7 dB at -30 dBFS, -2.5 at -18, -12.2 at 0),
so on insert the track simply drops 5 to 11 dB and stays there (kick median reduction 7.8 dB,
reducing 99 % of the time). Recovery positions measure 0.35, 0.93, 2.3, 4.0 s and the two programme
positions 3.1 and 4.4 s; attack 0.5 to 0.8 ms. `quality`: 0 / 39 / 45 samples, aliasing -81 / -93 /
-102 dBc with iron at 100; it has no control on the panel (source).

Fix list: default threshold near -8 (or output make-up that follows it) so insert is within 2 dB
(S); `quality` on the panel or fixed at eco (S); mid/side per the plan (M).

### AS Bus Compressor: good, small fixes

Measured: on the owner's unmastered mix (-21.5 LUFS) the default threshold -12 does nothing (0.08 dB
median), which is correct for insert; at -24 / 2:1 it holds 4.0 dB median. Ratios 1.5 / 2 / 4 / 10
as printed. Release exact, auto release 0.78 s. **Attack 2.2x the knob.** **`sag` does nothing in
any setting**: -212 dB with colour 0, -77 dB with colour 50, -102 dB with colour 50 and oversampling
(the plan said "only inside the colour stage"; measured it is inaudible there too). `quality` on
against off changes aliasing from -91.7 to -94 dBc: nothing to hear, 39 to 47 samples of latency.
`colour` 100 changes the mix by -13 dB re signal: audible.

Fix list: attack scale and the classic positions marked (S); remove `sag` from the panel (S);
keep `quality` off the panel (it is, source) and drop the plan's item to expose it.

### AS Tube EQ: unusable as shipped

Measured:

- `lf_freq`, `hf_freq`, `hf_atten_freq`, `iron` changed live: -217 dB, nothing (**confirms** the
  plan). After a reload all work.
- **New**: the default low frequency is 20 Hz, and there the shelf sits under the instrument. LOW
  BOOST at its maximum (14) gives +7.0 dB at 20 Hz, +0.8 dB at 60 Hz, +0.3 dB at 100 Hz. So with
  the selector dead and at its default, the low boost knob does nothing audible on a kick or bass.
  At 60 Hz the same knob gives +13.2 / +7.0 / +3.0 dB at 20 / 60 / 100 Hz.
- Boost and cut together at 60 Hz give the known curve (10 and 10: +2.5 dB at 20 Hz, -3.7 at
  100 Hz); at 20 Hz they give only a cut (-1.9 at 20, -3.2 at 30 Hz).
- LOW ATTEN at its maximum (printed 16) cuts 11.2 dB. HIGH BOOST and HIGH ATTEN give their printed
  dB. `iron`: third harmonic -50 dBc at 60 Hz -12 dBFS, -40 dBc at drive 24; `drive` does nothing
  with iron off.

Fix list: selectors live (the `pick()` fix in the plan, S, or `feat/live-reconfigure`); default
low frequency 60 Hz (S); at each position, check the shelf against the published curves of the
class and move the corner up if they say so (M); `drive` drawn only with iron on (S); the second
rack per the plan (L).

### AS Limiter: needs fix

Measured on the mix pushed +12 dB (ceiling -1):

- Default (look-ahead 0): sample peak -1.00, true peak -0.79 dBTP; with release 5 ms, -0.57 dBTP.
  A 100 Hz tone 5 dB into limiting has 3 % distortion (-30.5 dBc) at the default release and 13 %
  (-17.5 dBc) at 5 ms. With look-ahead 5 ms: -137 dBc; with look-ahead and TRUE PEAK: -1.05 dBTP.
- The kick pushed +12: the crest of its low band falls from 16.1 to 12.5 dB at the default, 13.5
  with look-ahead, 14.6 with release 300 ms.
- So the default limiter is an instant clipper-like stage that distorts the low end, and the clean
  mode is behind `lookahead`, which needs a reload (the audit's row 1) and defaults to 0.
- Release measures 0.76x the knob (50 -> 38, 300 -> 229, 1000 -> 756 ms). TRUE PEAK does nothing at
  look-ahead 0 (**confirms** the audit). Link works (0.8 dB).

Fix list: default look-ahead 1.5 to 5 ms with TRUE PEAK on (S once reconfigure is live); a
program-dependent release so a short release does not distort bass (M); output true-peak and
reduction read-out in dB (S-M).

### AS Multiband: needs fix

Measured:

- Sum with every ratio at 1: flat to 0.01 dB; minimum phase is all-pass (the mix's peak changes
  -2.4 dB on insert), linear phase nulls to -159 dB at 1024 samples.
- Defaults on the -21.5 LUFS mix: no band reduces (under 0.5 dB); on the kick -4.6 LU.
- It can do the low-end job the owner describes: band 1 at -30 / 4:1 narrows the range of the level
  below 150 Hz from 16.7 to 14.6 dB, at -36 / 10:1 / 5 ms / 80 ms to 11.3 dB, with the rest of the
  spectrum unchanged (under 0.15 dB).
- Attack 1.5x the knob, release exact. `bands`, `phase`, `x1..x3`, `lookahead` live: nothing
  (audit row 1 **confirmed**). In 3-band mode the seven band-4 controls do nothing and are drawn.
- AUTO make-up: +4.4 LU with no compression.

Panel (source): `meter` is off in the table, so the four `b*_gr` meters the plugin publishes are
not drawn: four compressors with no reduction display. `bands`, `phase`, `lookahead`, `knee`,
side-chain filter, AUTO, link and the band bypasses are not on the panel. Crossovers are 0 to 10.

Fix list: four reduction bars and the crossovers in Hz on the panel (M); band-4 column drawn only
with 4 bands (S); crossovers live (`feat/live-reconfigure`); AUTO make-up (M, shared); attack
scale (S).

### AS Mastering: remove, replace by `native-mastering-v2`

Measured:

- It declares **no meters and no curves** (`descriptor.json`): no reduction, no level, no loudness
  on any panel. A mastering unit set blind.
- AUTO LEVEL waits about 3 s and then moves about 0.6 LU per second: on the mix, 5-second windows
  read -21.6, -17.4, -15.0, -13.4, -14.3, -13.6 LUFS for a target of -14. A bounce starts from
  scratch, so the first 15 s of a song are quieter than the rest; on a loud input the first 10 s
  are louder (-8.9, -11.0, then -14.9). Target -9 stalls at -11.3 against the ceiling and nothing
  says so.
- The limiter is the AS Limiter's: at gain +12, zero latency, 100 Hz distortion -35.6 dBc, -20.7 dBc
  with limiter release 10 ms, true peak -0.80 / -0.56 dBTP for a -1 ceiling. `latency` = true peak
  fixes the overshoot (-1.05 dBTP) and needs a reload.
- SATURATION at 100 % with DRIVE 24: the mix falls from -21.5 to -25.9 LUFS and every peak is
  flattened at -22.7 dBFS: more drive is quieter and crushed.
- At the defaults 9 of 20 controls do nothing until another is turned (compressor at ratio 1, the
  mid sweeps at gain 0, drive at saturation 0). Compressor attack 1.5x the knob.
- It has no multiband or dynamic low-end stage, so it cannot do what the owner heard from the
  online service (weight in kick and toms without touching the rest).

Fix list: none here. Hide it from the browser when `native-mastering-v2` ships (S); until then the
only cheap repair is measuring AUTO LEVEL offline over the whole file and applying one static gain (M).

## What the open branches already address (not built, not measured)

| Branch / PR | Addresses here |
|---|---|
| `origin/main` #1387 | AS Mastering panel: tone bands in named columns, mid sweeps under their gain. |
| `origin/feat/live-reconfigure` | Parameters read at activation apply while playing: AS Tube EQ's three selectors and iron, `quality` (AS-1176, AS-2A, AS-436, Bus Compressor), limiter look-ahead, multiband bands / phase / crossovers / look-ahead, mastering latency. |
| `origin/fix/audit-dehum-finisher-limiter-tonaltrim`, `origin/fix/dead-controls-removed` (both in `integration/2026-12-27`) | AS Limiter: TRUE PEAK drawn only with look-ahead of 0.5 ms or more. |

Nothing open addresses: the de-esser, the gate's per-mode controls and late closing, the 1176
release, the insert jumps, AUTO make-up, the attack scales, EXT KEY, Bus Compressor `sag`, the
Tube EQ's 20 Hz default, the limiter's default distortion, the multiband meters, AS Mastering's
auto level and missing meters, the knob read-outs.

## Suggested order

1. Knob value read-out on every rack panel (M) and EXT KEY fallback (S-M): they affect all eleven.
2. AS-1176 release (M), AS Limiter default look-ahead (S), AS Tube EQ default and live selectors (S).
3. Insert defaults: AS-436, AS Compressor, AS-1176, AS-2A (S each); gate per-mode controls and closing time (S).
4. AUTO make-up (M), attack scales (S each), multiband meters (M).
5. De-esser redo (L), Tube EQ second rack (L), mastering v2 (its own plan).
