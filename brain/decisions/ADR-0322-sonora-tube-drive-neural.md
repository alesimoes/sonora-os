# ADR-0322: "Sonora Tube Drive (neural)" - the first model we trained, a self-capture of our own tube stage

Status: Accepted (dsp-engineer, 2026-11-20, from the approved plan
`planning/plans/ai.neural_models.md`, group G1, PR-B).

Builds on: ADR-0321 (neural model lifecycle: `training/`, the card's
`training` block, gates), ADR-0011 §3.3 and §4.3 (neural captures for the
amp/drive family, fixed kernels), ADR-0111 (the LSTM kernel), ADR-0152 and
ADR-0011 §3.5 (class E), ADR-0069 (capture cards), ADR-0004 (no black-box
cloning: the truth here is our own processor).

## Summary

The first network Sonora trained itself: "Sonora Tube Drive (neural)", a
one-layer, 32-unit LSTM (4 449 weights, a 50 649-byte `.nam`) that learned
our own triode stage (`plugins/native/tube`) at drive +12 dB from 7.6 minutes
of generated signals rendered through it. Run through the C++ kernel on a
held-out set it reaches an error-to-signal ratio of 0.0032 (gate 0.01), its
third-octave levels stay within 0.27 dB (gate 1 dB), its THD at -12, -6 and 0
dBFS within 0.89, 0.02 and 0.35 dB (gate 1 dB), and its output equals PyTorch's
to 9.5e-7 (gate 1e-5). It costs 72 us per 128-frame block at the median and
146 us at p99.9 on a loaded host, kernel only. It is the capture, the
`training/` pipeline and the `neural-render` generator of plan
`ai.neural_models`, end to end; the width (32, not the plan's first-choice
16) is a measured decision, below.

## Context

ADR-0321 fixed how a network is trained and recorded; nothing had yet gone
through it. The owner asked to hear a network we trained ourselves, end to
end, in the product (2026-11-20). The cheapest honest first model is one whose
truth we own: our triode stage (`plugins/native/tube`, ADR-0011 §3.3). The error
is then exact (a rendered signal against a rendered signal, no ear, no
microphone), the data costs nothing and carries no third-party material, and
the whole path (generator, trainer, export, C++ kernel, card, tests) is
exercised before hardware captures (plan G4) depend on it.

## Decision

1. **The model.** An LSTM with one layer of 32 units and a linear
   head, the NAM trainer's "LSTM" architecture as `common/dsp/neural/lstm.h`
   runs it, exported as `.nam` format 0.5.4, 4 449 weights, 50 649 bytes, 48 kHz.
   The plan named WaveNet feather or LSTM 1x16 first; LSTM 1x16 missed the gate
   (Results), so the width went to 32, the next size the kernel and class E
   carry with room to spare. The WaveNet was not needed.
2. **The truth and its settings.** `tube` at drive +12 dB, output 0 dB,
   mix 100 %, auto level on, quality 4x (the oversampler's latency, 45
   samples, is removed by `neural-render`), noise, hum and transformer off, at
   48 kHz, mono. One drive setting: the network does not follow the Drive knob.
3. **The data** is generated, never recorded: `training/signals/tube_drive.json`
   lists seeded sweeps, pink noise with a walking level, level ramps and
   plucked strings (Karplus-Strong, our own synthesis), in three sets: train
   (7.6 min), validation (1.2 min), test (1.7 min), with disjoint seeds.
   Card datasets: source `generated`, licence `own`.
4. **The trainer** is `tools/train.sh fit configs/tube_drive.json`
   (`training/`, PyTorch in a hash-pinned virtualenv; not in CMake or CI).
   Truncated back-propagation over 2048-sample windows with a 512-sample
   warm-up left out of the loss, Adam with an exponential schedule, the loss
   the plain ESR plus the ESR of the pre-emphasised signal (0.85), the best
   validation epoch kept. The `.nam` (format 0.5.4, LSTM) is written by
   `training/sonora_train/nam_io.py`; our reader accepts it unchanged.
5. **Gates** (plan §7, ADR-0321 §7), all in `native_neural_selfcapture`
   (`plugins/native/tools/neural-render/tests`) and `training/tests`:
   
   - export parity: PyTorch against the C++ kernel, max abs difference <= 1e-5
     (`training/tests/test_export.py`, `tools/train.sh test`; random networks of
     three shapes and the shipped file, generic and SIMD tables);
   - error-to-signal ratio over the held-out set <= 0.01 (target; 0.02 would be
     a hard fail), computed on the kernel's output;
   - third-octave levels 80 Hz - 8 kHz within 1 dB on the held-out noise;
   - THD of a 1 kHz sine at -12, -6 and 0 dBFS within 1 dB of the truth's;
   - golden regression: 0.5 s of the capture's output against a committed file
     (`plugins/native/ampcab/tests/data/sonora-tube-drive.golden.f32`, 96 000
     bytes) to 1e-6;
   - class E: p50 of the 128-frame block <= 250 us (a load-independent bound
     under the class's p99.9 figure), the real percentiles printed;
   - card: `ampcab-card-check` (policy of ADR-0321, sha256 and size of the file).
6. **Where it lives.** `plugins/native/ampcab/captures/sonora-tube-drive.nam`
   (50 649 bytes, under the 2 MB rule), its card `brain/models/sonora-tube-drive.md`
   with the `training` block, an entry in `captures/manifest.json`.
   Retraining is deliberate: the card pins the file by sha256.

## Results

Machine: Intel i7-11800H (16 threads, 8 used), 61 GB RAM, Ubuntu 26.04,
PyTorch 2.15.0+cu132 on Python 3.14 in `training/.venv`. **No GPU was used**:
the host has an RTX 3050 Laptop (4 GB, driver 595.99) but `torch.cuda` fails
at `cuInit` (CUDA error 999) because opening `/dev/nvidia-uvm` returns EIO on
this kernel (7.0.0-43) and driver; reloading the module needs root and was not
done. A 1x32 LSTM would not have kept a GPU busy anyway. Training times below
are CPU.

Width study, same data, same schedule (30 half-epochs of 222 steps, batch 32 x
2048 samples, lr 0.006 to 0.0002), ESR through the C++ kernel:

| Network | Weights in file | Test ESR | Val ESR | Training time |
|---|---|---|---|---|
| LSTM 1x16 | 1 201 | 0.0265 | 0.0763 | 291 s |
| LSTM 2x16 | 3 345 | 0.0275 | 0.0581 | 562 s |
| LSTM 1x32 | 4 449 | 0.0080 | 0.0302 | 595 s |

The shipped model is the 1x32 on the full schedule (40 epochs of 444 steps =
17 760 steps, same lr): **1 838 s of CPU training** (30.6 min; 43 s per epoch;
data render 12.6 s). Best validation epoch 38.

| Gate | Limit | Measured |
|---|---|---|
| Test ESR (kernel, 99.8 s held out) | <= 0.01 | **0.00318** |
| Validation ESR (kernel, 71 s) | reported | 0.0101 |
| Third-octave levels 80 Hz - 8 kHz | <= 1 dB | 0.274 dB worst |
| THD -12 / -6 / 0 dBFS, truth against capture | <= 1 dB | -23.75 vs -24.64 (0.89 dB), -11.56 vs -11.54 (0.02), -5.51 vs -5.16 (0.35) |
| PyTorch against kernel, 1.25 s fixture and 5 s of the test set | <= 1e-5 | 9.5e-7 (both tables), 3.0e-7 |
| Golden, 0.5 s | <= 1e-6 | 0 (this build) |
| Class E, kernel only, q128, 48 kHz, AVX2, loaded host | p99.9 <= 250 us, max <= 500 us | p50 72 us, p99.9 146 us, max 152 us |

The validation ESR (0.0101) is higher than the test's: the validation set has
a -14 dBFS sweep and two fewer plucked strings, which are the harder content.
The gate is on the test set, which was fixed before training; both are
held-out and both are printed. The THD at -12 dBFS is the closest to its
limit (0.89 dB of 1.0): at that level the stage's distortion is a small
residual and the network's error is a larger share of it.

Not measured here: the cost with the 200 ms cabinet IR in the same block
(class E's definition, ADR-0152). The Amp processor that pairs a capture with
an IR is not on main yet; `ampcab-budget` times the same kernel with the IR and
should be run on a quiet machine when it lands. The cost above is the network
alone.

## Rationale

- A self-capture proves the pipeline with a known truth, and gives a
  cheaper-CPU variant of a stage whose physical model costs more. The real
  value comes with owned hardware (G4), which reuses this path.
- The LSTM 1x16 over the WaveNet feather: its export is a direct re-layout of
  `torch.nn.LSTM` weights, so parity with the kernel is one transpose-free
  concatenation, not a convolution layout to get right; its cost is the
  smallest of the trainer's presets in ADR-0111's budget table.
- The ESR is computed on the exported file through the C++ kernel, not on
  PyTorch's output, because the kernel is what runs.

## Consequences

- New: `training/`, `tools/train.sh`, `plugins/native/tools/neural-render`,
  the capture, its card and manifest entry, the tests above.
- `captures/README.md` said "never a plugin's output"; that sentence is about
  capturing a third party's plugin (ADR-0011 §4.6). A network trained on our
  own processor is `source: trained_by_sonora` (ADR-0321) and is allowed.
- Open: the Amp processor that lists captures is not on main yet (`ampcab` is
  a library); until it lands the capture is loadable through the `.nam`
  reader and the kernels, and tested there, not yet pickable in a plugin.

## Alternatives rejected

- **WaveNet feather first.** Larger, a convolution layout to export, no gain
  on a stage this smooth; kept as the fallback if the LSTM missed its ESR.
- **Training on a third-party plugin's output or an unlicensed capture.**
  Forbidden by ADR-0004 and ADR-0011 §5.
- **GPU-only training.** The model is 1 201 weights: the CPU is enough, and
  CUDA on the development host was not usable anyway (see the results).
