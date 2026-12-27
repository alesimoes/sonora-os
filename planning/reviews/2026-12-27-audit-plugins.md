# Audit of the native plugins, 2026-12-27

Audit only: no source change, no build, no commit.

## What was checked, and how

- **Measured**: the installed LV2 bundles, package `sonora 0.0.1+20261224170130.g6482701d4`
  (`/usr/lib/lv2/sonora-*.lv2`, 37 plugins, stereo and mono = 74 bundles), plus the owner's dev
  build of AS Tonal Trim in `~/.lv2` (dated 2026-12-26; it is not in the package). A throwaway
  ctypes LV2 host loaded each `.so` directly: 48 kHz, 256-frame blocks, i7-11800H.
- Signals, 3 s each: pink noise at -18 dBFS RMS, 1 kHz sine at -12 dBFS, kick/snare bursts peaking
  at -3 dBFS, and a mix of the three. Per plugin: default settings, every parameter at min and max
  (every choice of a switch), all-min, all-max, input 18 dB hot, NaN/Inf in the input, silence,
  bypass null. A parameter that changed nothing was tried again in 10 other parameter contexts and,
  where needed, with a purpose-made signal (hum, long programme, file loaded).
- "diff" below is the RMS of (output - reference output) relative to the reference, last 2 s.
  Under -100 dB means bit-for-bit no effect.
- **Read, not measured** ("source"): file:line references. Nothing in the running application was
  touched, so every statement about what the application does comes from source, and says so.
- **Not checked**: `tonematch_drum` (no bundle exists, `plugins/native/tonematch_drum/CMakeLists.txt:57`),
  `ampcab` (a library, not a processor), VST3 bundles, CPU classes, aliasing, sample rates other
  than 48 kHz, the editors on screen. `origin/main` was not built, so "fixed on main" means the PR
  is merged there, not that the fix was measured.

## What is sound across all 76 bundles (measured)

- No NaN/Inf out, for any setting, hot input, or NaN/Inf in the input.
- Bypass nulls to under -217 dB at the reported latency in every bundle, including every
  latency-changing setting (0 to 4096 samples).
- `descriptor.json` and the `.ttl` agree on every parameter's range and default.
- Output is deterministic run to run, and silent on silent input, except AS Neural Tube (row 8).

## Findings, by severity

| # | Plugin | Verdict | Evidence | Fix | Effort |
|---|---|---|---|---|---|
| 1 | **18 plugins** (list below) | **Controls do nothing live** | 31 parameters are `reconfigures`: read only at `prepare()`. Measured: set while running, diff under -180 dB for all of them; after deactivate/activate they work (the two of AS Cab were not re-tested after re-activation). Source: the engine re-activates only when a session loads or renders (`engine/control/src/plugin_hosting_show.cpp:52`, `render_hosting.cpp:79`); nothing in `engine/` or `ui/` sends `Reconfigure` or reads the flag; BACKLOG N1 (line 2824) is still open. So a bounce can also sound different from what was heard. | Implement N1: on a change of a reconfiguring parameter, park the host, re-activate, re-plan PDC. Until then the editor should say "applies on reload". | L |
| 2 | AS Amp | **Does nothing as shipped** | Measured: default output = input (null -222 dB); `input`, `mix`, `normalise` dead. The package installs no `.nam` (`dpkg -L sonora`); the repo's one capture, `plugins/native/ampcab/captures/sonora-tube-drive.nam`, is not packaged. With that capture loaded by hand it works (diff -2.9 dB, `input` +24 gives +12.1 dB). | Install the capture and load it by default; show "no capture" on the panel. | S-M |
| 3 | AS Cab | **Does nothing as shipped** | Measured: default output = input (null -222 dB); no impulse response is installed. With a synthetic IR it convolves (diff +12.5 dB). `trim` and `normalise` are also row 1 (`plugins/native/cab/src/cab.cpp:180`). | Ship at least one own IR, load it by default. | M (needs an IR of our own) |
| 4 | AS Tone Match | **Broken without a model** | Measured: with no model the output is exactly the mono sum of the input (residual -216 dB): a stereo track silently becomes mono, no harmonics (H2 -215 dBc). `model_variant` and `cab_ir` dead. No model ships. Loading a model was not verified (a `.nam` alone changed nothing; it needs its card beside it). | With no model: pass the input through unchanged and show the status. | S |
| 5 | AS De-Hum | **Broken at 60 Hz in Auto (the default)** | Measured, 30 s, 60 / 60.03 / 59.9 Hz hum at -30 dBFS, 9 or 48 harmonics: fundamental -30.0 in, -30.0 out, 12 of 12 cases. Same signals at 50 Hz: -30 to -60 dBFS. With `mains` = 60 it works (-30 to -60), except under a gated 220 Hz tone with hum at -40 dBFS (no removal). A single sine with no harmonics is never removed. The cause was not established; the Auto decision is `plugins/native/dehum/src/dehum_finder.cpp:113-128`. | Regression test first (60 Hz, Auto), then the finder. | M |
| 6 | AS Finisher | **Controls that do nothing** | Measured: `open` (-216 dB; -64 dB on a deliberately dull input), `ceiling` (-227 dB even 12 dB hot), `dynamics` (-70 dB), `ceiling_dbtp` (-216 dB; the header says "parameter only"), `target` = File with no file. Source: 20 parameters have no control on the faceplate table (`ui/qt/src/plugin_face_racks*.cpp`; a dedicated panel was not checked). Header says 712 samples latency, the plugin reports 736. | Remove or wire the dead ones; the owner already judges it unused. | M |
| 7 | AS Track Finisher | **Controls that do nothing** | Measured, Modern engine: `body` dead in all 5 roles tried; of those tried, `bite` and `space` are alive only for Snare, `smash` only for Vocal lead and Drum bus; with role None all four and `paths_on` are dead. `open` dead in Classic. | Show only the macros the role has; fix or drop `body`. | M |
| 8 | AS Neural Tube | **Defect** (works otherwise) | Measured: silence in gives a constant DC of -58.6 dBFS out (-0.001176) from the first sample, so it clicks on insert and offsets what follows. A stereo input comes out mono (L-R -240 dBFS). The saturation works (H2 -26 dBc at -12 dBFS). | DC blocker after the network; process L and R separately or declare it mono. | S |
| 9 | AS Tonal Trim (dev build) | **Works, with traps** | Measured: Match with a 1200-point file moves the bands by up to 12 dB. But (a) `mode` is row 1: switching to Match live does nothing; (b) a file loaded with `target` left on Neutral does nothing (0.0 dB); (c) the same 1200-point file in Adaptive does nothing (limit 128 points, `target.h:36`), 27 points work; (d) `match_average` 30 vs 600 identical on steady noise. Not installed by the package (`EXPERIMENTAL`, `tonaltrim/CMakeLists.txt:60`). | (b), (c): #1388 on main adds the loaded/in-use/refused state: **UI part fixed on main, unmeasured**. (a) is row 1. | S after row 1 |
| 10 | AS Tube | **Controls that do nothing** | Measured: `noise` at 100 % is -117.5 dBFS, `hum` at 100 % is -130.7 dBFS: inaudible. `sag` acts only with `transformer` above 0 (source `tube.cpp:288`), and then by -98 dB. | Rescale noise and hum to an audible range; grey out sag. | S |
| 11 | AS Limiter | **Control with no effect by default** | Measured: `true_peak` changes nothing (-229 dB) at look-ahead 0, the default; with look-ahead it works (-30 dB). Look-ahead itself is row 1. | Say so on the panel, or make true-peak detection independent. | S |
| 12 | AS Reverb | **Stereo defect** | Measured, installed build: a hard-left input gives wet L -32.6, R -34.3 dBFS: the wet does not follow the input's side. | **Fixed on main by #1389** (unmeasured). | - |
| 13 | AS EQ, AS Mastering | **UI defect** (DSP works) | Measured: every EQ and Mastering parameter has an effect once its band is on; `auto_level` needs 3 s (+6.0 dB after 12 s). EQ `mode` and Mastering `latency` are row 1. | Editors: **fixed on main by #1387** (unmeasured). | - |
| 14 | AS Multiband, AS Vocal Balance | **UI gap** (DSP works) | Source: 12 and 10 parameters have no control on the faceplate table (bands, phase, look-ahead, band bypasses; all band frequencies and cuts). Whether a graph panel reaches them was not checked. Six multiband parameters are row 1. | Check on screen; add the controls. | M |
| 15 | AS-436, AS Compressor, AS-1176 | Works; **level jump on insert** | Measured at default on -18 dBFS pink noise: -7.2, -5.1, -4.4 dB. | Gentler defaults or auto make-up. | S |

Works as measured, nothing to report beyond row 1: AS Bass Mono, AS Chorus, AS Clip, AS De-esser,
AS Echo, AS Gate, AS Imager, AS Bus Compressor, AS-2A, AS Tube EQ, AS Phaser, AS Saturator,
AS Stereo Lock, AS Sub, AS Tape, AS Transformer, AS Transient, AS Tremolo, AS Tuner, AS Utility.

## Row 1: the parameters that need a re-activation

| Plugin | Parameters |
|---|---|
| AS Cab | trim, normalise |
| AS Clip, AS Bus Compressor, AS Saturator, AS-1176, AS-2A, AS-436, AS Finisher | quality |
| AS EQ | mode |
| AS Limiter | lookahead |
| AS Mastering | latency |
| AS Multiband | bands, phase, x1, x2, x3, lookahead |
| AS Tube EQ | lf_freq, hf_freq, hf_atten_freq, iron (and so `drive`) |
| AS Tape | motion (and so `wow`, `flutter`), quality, voicing |
| AS Tonal Trim | mode, match_band |
| AS Transformer | core |
| AS Tube | quality, mains |
| AS Tuner | range |

On the faceplate table `quality` has no control at all for AS Bus Compressor, AS Saturator, AS Tube
and AS-436 (source).

## Suggested order

1. Row 1 (one fix in the host and engine repairs 31 controls in 18 plugins, and the 3 that depend on them).
2. Rows 2-4: ship the capture and an IR, stop Tone Match collapsing to mono.
3. Row 5 (De-Hum at 60 Hz) and row 8 (Neural Tube DC).
4. Rows 6, 7, 10, 11: remove or wire the dead controls.
