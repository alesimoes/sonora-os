# Usability review: amp and colour plugins, 2026-12-27

Study only: no source change, no build, no commit. Eleven items: amp, cab, ampcab, tonematch,
tonematch_drum, tubeneural, tube, transformer, saturator, tape, clip.

## How it was checked

- **Measured**: the installed LV2 bundles of package `sonora 0.0.1+20261224170130.g6482701d4`
  (`/usr/lib/lv2`, built 2026-12-24: **older than main and than today's branches**). A throwaway
  ctypes LV2 host, 48 kHz, 256-frame blocks, stereo bundles. Settings that are read at activation
  (quality, core, motion) were set, then the plugin was re-activated.
- Signals (synthetic, 2-3 s): pink noise -18 dBFS RMS (decorrelated L/R), sines at 30 Hz to 5 kHz
  from -36 to 0 dBFS, a kick/snare pattern peaking at -3 dBFS (crest 18.9 dB), silence, an impulse
  for latency. "Aliasing" is the strongest component below 20 kHz that is not a harmonic of a
  5 kHz sine at -6 dBFS, relative to the fundamental.
- **Read, not measured** ("source"): the editor tables (`ui/qt/src/plugin_face_racks*.cpp`,
  `plugin_faceplate.cpp`, `ui/qt/qml/InsertPanel.qml`). The application was not run, so nothing
  here was seen on screen; whether a panel fits 1280x720 rests on #1390 (merged, unmeasured).
- **Not measured**: CPU (the machine was building), sample rates other than 48 kHz, VST3, real
  stems, `tonematch_drum` (no bundle), `ampcab` (a library).

## What today's work already addresses (none of it is in the measured build)

| Change | State | Addresses |
|---|---|---|
| #1400 `fix/audit-amp-cab-neural-defaults` | open, in `integration/2026-12-27`, never compiled by its author | AS Amp built-in capture; AS Cab built-in response; Tone Match stereo without a model; Neural Tube DC and mono; AS Tube noise and hum audible |
| #1395 `feat/live-reconfigure` | open, in integration | quality, core, motion, voicing, mains, cab trim/normalise apply while playing |
| `fix/dead-controls-removed` | in integration | AS Tube SAG drawn only with IRON above 0 |
| #1255 colour plugins open at 4x | draft since 2026-12-07, "do not merge" | Quality default for tube, saturator, tape |
| #1390 | merged | every editor reachable at 1280x720 |

Not addressed by anything open: every row marked **open** below.

## Common to all of them

- No presets anywhere: the insert panel reserves the row and nothing fills it (source,
  `InsertPanel.qml:24`). A/B compare and bypass exist in the panel frame; input/output meters come
  from the frame for the plugins that publish them (tube, transformer, saturator, tape, clip,
  neural tube). Amp, cab and tone match publish no meter.
- No delta or gain-matched listen on any of them, so loud always sounds better.
- Reported latency equals measured latency in every quality setting: 0 / 39 / 45 / 47 samples
  (off / 2x / 4x / 8x) for tube, saturator, tape, clip; mix at 50 % with oversampling is flat (no
  comb). No NaN, no noise on silence except the neural network's DC.
- Quality is `off` by default on tube, saturator and clip, and has **no control on the panel** for
  tube and saturator (source). Measured aliasing at off against 4x:
  tube drive 24: -20 against -65 dBc; saturator default: -41 against below -140 dBc; saturator
  drive 24: -19 against -68 dBc; clip input +12: -33 against -98 dBc; tape drive 18: -36 against -97 dBc.

## Per plugin

### AS Saturator: unusable

Expected: a drive knob that thickens a track or bus at about the same loudness.

- The compensation is `f(drive * x) / drive` (`saturator.cpp:132,161`), so the output can never
  exceed minus the drive setting. Measured: drums peaking at -3 dBFS leave at **-12.1 dBFS at the
  default drive 12** (crest 18.9 to 11.5 dB, RMS -1.7 dB), at -23.3 with drive 24, at -34.7 with
  drive 36. Pink noise: -1.6 / -8.0 / -18.5 dB. Turning Drive up turns the track down and flattens
  it; on insert it already removes 9 dB of every drum hit.
- EXC mode does nothing at the default: content generated above 5 kHz from a 3 kHz band-limited
  input is -85 dB (drive 12), -62 dB (24), -45 dB (36); output otherwise equals input.
- FOCUS does nothing in SAT mode and stays on the panel.
- SOFT and HARD give odd harmonics only (H2 below -200 dB); WARM adds H2 (-25 dB at drive 12).
  The panel reads "VALVE SATURATOR".
- Aliasing -41 dBc at the default, no Quality control on the panel.

Fix list: level-matched compensation measured on programme (RMS/loudness, not `1/drive`) with a
ceiling that stays at 0 dBFS (M); exciter drive law and default so EXC is audible at 12 (S);
FOCUS drawn only in EXC (S); Quality on the panel, default 4x (S, with #1255); default drive
near 6 (S).

### AS Tube: needs fix

Expected: a tube line stage; more drive, more harmonics, same loudness with AUTO LEVEL.

- Good: insert at default changes level by -0.3 dB; H2-dominant (THD 1.2 % at -18 dBFS, 2.4 % at
  -12); 0.1 % at drive -12.
- AUTO LEVEL divides by the small-signal gain (`tube.cpp:241`), so it over-corrects once the
  stage saturates: pink -0.7 dB at drive 12, **-7.7 dB at 24, -19.7 dB at 36**; drums peak -3 to
  -8.7 / -17.3 / -25.7 dBFS. Half of the DRIVE knob's travel is a volume-down.
- Quality off by default, not on the panel: aliasing -20 dBc at drive 24 (4x: -65, 8x: -87). At
  off the top also rolls off: -1.1 dB at 15 kHz, -3.3 dB at 19 kHz (-0.5 / -1.3 with 2x).
- SAG changes nothing measurable with IRON at 100 (60 Hz gain and THD equal to 0.01).
  IRON itself works: -1.9 dB at 50 Hz, -3.5 dB at 25 Hz, 60 Hz THD 2.4 to 3.4 %.
- NOISE -117.5 dBFS and HUM -130.7 dBFS at 100 %: inaudible (fixed by #1400).

Fix list: auto level that follows the measured output level (M); Quality on the panel and 4x
default (S); SAG: make it act or remove it (S/M); the off-mode top-end loss (S).

### AS Transformer: needs fix

Expected: iron that adds weight and density to kick, bass and toms; the low-end tool the owner
is asking for.

- At the default (line core, drive 6) it is close to inert: output differs from input by -22 dB
  on drums, -25 dB on pink; 1 kHz THD 0.05 % at any level and any drive.
- The onset is a cliff, and it thins the bass instead of thickening it. Line core, 60 Hz at
  -6 dBFS: THD 0.6 % at drive 6, 0.7 % at 9, 2.4 % at 12, **25 % at 15, 47 % at 18, 79 % at 24**,
  with the fundamental down 1.0 / 3.3 / 8.5 dB. Three dB of knob separate "nothing" from
  "broken". Small core: 13 % already at drive 6. Large core: nothing until drive 24.
- Odd harmonics only (H2 below -155 dB). No mix, no low-frequency resonance, no level meter on
  the face. CORE applies only on reload (#1395).

Fix list: a gradual saturation law (THD rising about 0.1 to 3 % over 20 dB, as published
transformer curves do) validated against the SPICE reference, keeping the fundamental (M);
a little even-order from a DC bias term (S); MIX knob (S); default that is audible (S).

### AS Tape: good, with fixes

Expected: a two-track machine: glue, head bump, soft top.

- Good: own faceplate with VU; insert at default +0.1 dB on pink; 3 % THD at -12 dBFS (a sane
  0 VU = -18 dBFS line-up); head bump +2.0 dB at 100 Hz (15 in/s), moves with speed, 0 to
  +3.2 dB with the knob; top -2.1 dB at 19 kHz (15 in/s), -4.0 dB (7.5); wow and flutter work;
  silent on silence; aliasing below -90 dBc at the default 4x.
- EQ STANDARD (NAB/IEC) is inaudible: the two settings differ by -32 dB on drums, -34 dB on pink,
  0.2 dB in response.
- On hot material it squashes: drums peaking at -3 dBFS leave at -8.9 (crest 18.9 to 12.7 dB).
  Correct for the line-up, but there is no calibration control to move it, and DRIVE is not
  level-linked (+6 dB of drive is +4 to +6 dB of output), so comparing settings is by ear against
  louder.
- MOTION changes latency 45 to 88 samples and applies only on reload (#1395).

Fix list: EQ STANDARD given a real effect (pre-emphasis into the saturation) or removed (S/M);
a line-up (0 VU) switch and a drive/output link (S); MOTION latency constant (S).

### AS Clip: good

Expected: a peak clipper for drums and buses with the reduction on a meter.

- Good: transparent on insert (nothing below the -1 dBFS ceiling changes); ceiling exact (sample
  peak -1.00 dBFS); GR meter on the face; LINK works; input 12 on drums: crest 18.9 to 9.7 dB.
- Quality off by default: true peak +0.16 dBFS over a -1 dBFS ceiling and aliasing -33 dBc at
  input +12. At 4x: true peak -0.92 dBFS, aliasing -98 dBc.
- SOFTNESS is hard to hear: 0 against 100 % changes RMS by 0.1 to 0.2 dB and crest by 0.2 dB.
- INPUT +12 is +11 dB louder; no gain-matched listen, no delta.

Fix list: default Quality 4x (S); wider SOFTNESS law (S); a "match" switch that takes the input
gain back out, and a delta listen (S).

### AS Neural Tube: remove (merge into AS Amp)

- It plays the same network as AS Amp with the repo capture: the two outputs are identical in
  every measurement here. After #1400 AS Amp plays that capture by default, so this is a second
  name for the same sound with fewer controls.
- Measured: -3.3 dB on insert; -5 dB at 25 Hz and -5 dB at 19 kHz; stereo collapsed to mono
  (decorrelated input leaves with L = R); -58.6 dBFS DC on silence; aliasing -51 dBc at input 0,
  -28 dBc at +12, no oversampling. #1400 fixes DC and mono only.

If kept: unity level at default (S), oversampling (M), a reason to exist beside AS Amp.

### AS Amp: unusable as installed; needs fix after #1400

Expected: a guitar amp: pick a sound, gain, tone, level.

- Installed build: output equals input (null -240 dB); no capture ships. #1400 compiles one in.
- With the repo capture loaded by hand: works; INPUT -24 to +24 takes THD from 0.2 to 43 %;
  NORMALISE changes nothing (-3.32 dB either way); stereo in leaves as mono; -3.3 dB; DC; aliasing
  as above.
- The panel is INPUT, OUTPUT, MIX, NORMALISE: no capture list on the face, no tone stack, no gate,
  one sound. An engineer expects several amps (clean, crunch, high gain) and bass/mid/treble.

Fix list: #1400 (in progress); a set of our own captures with a picker on the face (L, needs
captures recorded under ADR-0011 4.6); tone stack and gate, or host the cab inside (M);
NORMALISE made to act or removed (S); oversampling (M).

### AS Cab: unusable as installed; needs fix after #1400

- Installed build: output equals input; no impulse response ships. #1400 adds one synthesised
  response.
- With a test impulse loaded by hand: convolution exact (correlation 1.000), stereo kept, zero
  latency. An un-normalised file gave **+9.9 dB**; NORMALISE (off by default) brought it to
  +1.7 dB. TRIM showed no effect on a file without leading silence, as expected.
- Panel: OUTPUT, MIX, TRIM, NORMALISE. No list of cabinets, no high and low cut, no microphone
  position: the three things a cabinet section is used for.

Fix list: NORMALISE on by default (S); a small set of our own responses with a picker (M); high
and low cut (S).

### ampcab: not a plugin

A library (capture loader, `.nam` reader, cards) used by amp, tone match and neural tube; no
bundle, no panel. Nothing for the operator to use or to fix. Product note: operators expect one
amp-and-cabinet unit; AS Amp + AS Cab + AS Neural Tube are three thin panels for it.

### AS Tone Match (the insert): needs fix

- It is the player for a model made in the Tone Match window. Inserted by hand with no model it
  drops 3.0 dB and sums stereo to mono; CAB IR and MODEL do nothing; INPUT, the four trim bands,
  GATE and MIX work. #1400 fixes the mono sum.
- Nothing on the panel says "no model": it looks like a working unit.

Fix list: a "no model, open Tone Match" state on the face and unity gain without one (S); hide it
from the insert list unless a model exists (S).

### AS Drum Match (`tonematch_drum`): not shipped

- No bundle is built or installed (`plugins/native/tonematch_drum/CMakeLists.txt:57`), so it
  cannot be inserted. The editor table already carries a 20-control faceplate for it and the help
  file is 303 lines: documentation and a panel for a plugin that does not exist in the product.
- Not measured.

Decision needed: finish the bundle (state scenario for `.nam` in the bundle driver, then the
harness run; M/L) or take the panel and help out until it does.

## Verdicts

| Plugin | Verdict | First fix |
|---|---|---|
| AS Saturator | unusable | compensation that does not cap the output at minus Drive |
| AS Tube | needs fix | auto level at high drive; Quality on the panel |
| AS Transformer | needs fix | gradual saturation that keeps the fundamental |
| AS Tape | good, with fixes | EQ STANDARD inert; line-up control |
| AS Clip | good | 4x by default |
| AS Neural Tube | remove / merge into AS Amp | same network as AS Amp |
| AS Amp | unusable installed; needs fix after #1400 | captures and a picker |
| AS Cab | unusable installed; needs fix after #1400 | responses, normalise on, cuts |
| ampcab | not a plugin | - |
| AS Tone Match | needs fix | "no model" state, unity |
| AS Drum Match | not shipped | finish or withdraw the panel |

Suggested order: Saturator compensation and Tube auto level (the two that turn a track down and
flatten it), Quality default and control (#1255, #1395), Transformer law, then the amp family.
