# Plan: tonaltrim.match_mode - AS Tonal Trim "Match" mode: a high-resolution static timbre match

Status: approved (owner, 2026-12-24: "usar o plugin que ja temos; o que precisamos e que atinja o nivel ideal")
Written by: coordinator on the owner's instruction   Dispatched by: coordinator   Architect sign-off: owner 2026-12-24

## 1. Goal and user experience
On a guitar track the owner inserts AS Tonal Trim, picks `mode = Match`, loads a target file (JSON) made from reference guitars,
and the track's long-term spectrum is steered to it point by point at the same loudness: a fixed (not time-adaptive)
linear-phase correction, so the timbre moves and the notes do not.
Owner's numbers: more than 1000 comparison points is the reference for a guitar track; a mix finisher later needs >= 5000.
Decision on resolution (measured design, `project-finisher-point-resolution` memory): match band 80 Hz-6 kHz; effective
smoothing = max(1/48 octave, 10 Hz) (about 215 independent points); dense control grid at 1/96 octave (about 600 points);
FIR >= 8192 taps (about 85 ms linear-phase delay, declared exactly for PDC). The mix-level variant needs a grid of >= 5000
points over 20 Hz-20 kHz: the grid size is a constant, not a literal.
Out of scope: UI beyond the existing parameter table, live analysis of the reference, the mix finisher itself.
Acceptance: section 5 and 7 commands.

## 2. Design
N/A - uses the existing parameter table; one new choice parameter `mode`.

## 3. Contracts and integrations
Parameter ids are append-only (tonaltrim.h): append `mode` (0 Adaptive = today, 1 Match) and, if needed, `match_range_db`.
Target file: the existing JSON loader accepts any number of (hz, db) points (log interpolation); extend with an optional
`weight` array (0..1 per point, same length) written by `tools/timbre_match.py`; a file without it means weight 1.
No protocol or session-format change beyond the new parameter ids. Reserved ADR: take the next free number from main.

## 4. DAW core
N/A.

## 5. Plugins, DSP, host  (dsp-engineer)
Files: plugins/native/tonaltrim (config.h, bands, decider, fir_applier, processor, target), tests, docs.
- Match mode: a second geometry (`Quality::Match`) with analysis_n >= 16384 (<= 3 Hz bins), fir_taps >= 8192, conv_n sized for
  overlap-save, latency = hop + taps/2 + lookahead declared exactly. Adaptive mode and its goldens must not change bit for bit.
- Per point gain = clamp((target - measured) * weight * depth, +-range) after: long-term average of the measured power
  (slow, minutes-scale time constant; seconds to settle is fine), level match over the active band (same mean power),
  smoothing max(1/48 oct, 10 Hz). Outside the band the gain fades to 0 dB (no cliff). Gains are frozen when the input is silent.
- RT rules: no allocation, lock, file or log in process(); all buffers sized at prepare(); the FIR is rebuilt on the control/analysis
  hop, never on the audio callback.
- CPU class (ADR-0011): an 8192-tap partitioned convolution must fit the plugin's class; if it does not, ship Match behind the
  eco mode or gate it off and say so in the report.
Acceptance: `ctest -R tonaltrim` passes; `SONORA_DSP_QUICK=1` suite < 60 s.

## 6. UI
N/A - generic parameter table; the faceplate gets the `mode` choice only if the existing editor lists parameters automatically.

## 7. Tests  (tester/dsp-engineer)
- Static: pink noise through a known 600-point target (synthetic +-5 dB ripple in 80 Hz-6 kHz): after settling the per-point
  error is below 1 dB RMS over the band and below 0.2 dB outside it.
- Notes not copied: a harmonic series with 65 Hz spacing and flat timbre must come out within 1 dB of flat (the filter must not
  chase single notes); weights 0 leave the point untouched.
- Latency: the declared latency equals the measured impulse delay (+-0 samples).
- Determinism and silence: same as the existing suites; silence keeps the gains.
- Adaptive mode golden files unchanged.
Labels: native_/dsp_ names reachable from `sonora_portable`.

## 8. QA
Offline: `tools/timbre_match.py` output (target_slipknot.json) loaded on the two guitar renders of the owner's session;
the residual to the target drops as in `ir_base.wav` simulations (base 3.4 -> 2.7 dB mean, riff 4.5 -> 3.2 dB).

## 9. Quality checks
rt-safety-auditor on the process path, ASan on the new tests, RTSan on tonaltrim targets (micro-build does it).
