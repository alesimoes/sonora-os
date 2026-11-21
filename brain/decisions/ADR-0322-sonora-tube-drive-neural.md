# ADR-0322: "Sonora Tube Drive (neural)" - the first model we trained, a self-capture of our own tube stage

Status: Accepted (dsp-engineer, 2026-11-20, from the approved plan
`planning/plans/ai.neural_models.md`, group G1, PR-B).

Builds on: ADR-0321 (neural model lifecycle: `training/`, the card's
`training` block, gates), ADR-0011 §3.3 and §4.3 (neural captures for the
amp/drive family, fixed kernels), ADR-0111 (the LSTM kernel), ADR-0152 and
ADR-0011 §3.5 (class E), ADR-0069 (capture cards), ADR-0004 (no black-box
cloning: the truth here is our own processor).

## Summary

@@SUMMARY@@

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

1. **The model.** @@MODEL@@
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
   @@GATES@@
6. **Where it lives.** `plugins/native/ampcab/captures/sonora-tube-drive.nam`
   (@@SIZE@@, under the 2 MB rule), its card `brain/models/sonora-tube-drive.md`
   with the `training` block, an entry in `captures/manifest.json`.
   Retraining is deliberate: the card pins the file by sha256.

## Results

@@RESULTS@@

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
