# Neural tone matching: what the literature and NAM give us (ai.tone_match_neural)

Date 2026-11-20. Desk research (web) plus a read of main and the host; no
training or benchmark was run. Feeds `planning/plans/ai.tone_match_neural.md`.

## Verified

- **Unpaired amp modelling works in research.** Wright, Välimäki, Juvela
  (ICASSP 2023) train a feed-forward convolutional amp model adversarially
  from a target-tone recording *without* its matching dry signal. Chen et al.
  (DAFx 2024) improve it with stronger discriminators and extra unaligned
  clean audio, for low- and high-gain amps. Neither reports sample-exact
  error, only perceptual/adversarial quality: unpaired training cannot be
  scored by ESR, because no aligned truth exists.
- **Zero-shot via tone embedding.** "Towards Zero-Shot Amplifier Modeling"
  (ISMIR 2024, arXiv 2407.10646): contrastive tone-embedding encoder from a
  reference clip conditions one generator; handles some unseen amps. Needs a
  large multi-amp training corpus; evaluated on two unseen amps only.
- **Gray-box / differentiable amps.** DDSP Guitar Amp (Yeh et al. 2024,
  arXiv 2408.11405): preamp, tone stack, power amp, transformer as
  differentiable modules, comparable to black-box at < 10 % of the ops.
  Comunità, Steinmetz, Reiss (Frontiers 2025) and NablAFx (arXiv 2502.11668)
  benchmark black- vs gray-box modelling of amps and distortion.
- **NAM file format.** The `.nam` spec (neural-amp-modeler docs) lists
  versions 0.5.2-0.5.4 (`metadata.training` in 0.5.3, `input/output_level_dbu`
  in 0.5.4) and shows `"0.7.0"` in a Sequential (stacked) model example. NAM's
  "standard" since trainer 0.12 stacks two WaveNets of different widths.
  Our reader (`plugins/native/ampcab/src/nam_file.cpp`) accepts 0.5.x and
  0.6.x only, so a stacked 0.7 model would not load today.
- **Inference cost (our tree).** `brain/research/native-ampcab-n3.md`: nano
  842 weights 59/162/247 us, feather 3 026 w 155/353/418 us generic (89 us p50
  AVX2), standard misses class E (<= 250 us p99.9, <= 500 us max).
- **Host.** Owner machine read on 2026-11-20: Intel i7-11800H (16 threads),
  61 GB RAM, NVIDIA RTX 3050 Laptop GPU (4 GB VRAM class, CUDA-capable).

## Assumed (each with the measurement that settles it, for the researcher)

| Assumption | Measurement |
|---|---|
| Fine-tuning a feather WaveNet from a warm start on 20-30 s of audio converges in <= 10 min on the RTX 3050 | `tools/train.sh tonematch --quick` timed on the owner host, 3 references, wall time and final loss |
| CPU-only fine-tune of the same is <= 45 min on the i7-11800H | same run with `CUDA_VISIBLE_DEVICES=` |
| Unpaired fine-tune reaches ESR <= 0.10 against the known truth chain on held-out DI (synthetic suite) | the §7 synthetic suite of the plan, 10 truth chains |
| Paired capture (DI + wet of one recording) reaches ESR <= 0.02 feather | train on 3 paired takes, held-out 20 % |
| htdemucs "other" stem keeps guitar distortion harmonics within 2 dB of the clean stem | separation of 5 synthetic mixes with known guitar stem, ADR-0309 harmonic features compared |
| "A2" named in NAM's docs is a newer NAM architecture (not a file version) | read NAM trainer source/release notes; if it is, open an amendment to read it |
| NAM 0.7 stacked models cost more than class E on this host | `ampcab-budget` with a 0.7 standard file once a reader exists |

## Sources

- [Adversarial guitar amplifier modelling with unpaired data (arXiv 2211.00943)](https://ar5iv.labs.arxiv.org/html/2211.00943)
- [Improving unsupervised clean-to-rendered guitar tone transformation (arXiv 2406.15751)](https://arxiv.org/html/2406.15751v1)
- [Towards zero-shot amplifier modeling (arXiv 2407.10646)](https://arxiv.org/html/2407.10646v1)
- [Zero-shot amp modelling with hyper networks, demo (arXiv 2410.04702)](https://arxiv.org/pdf/2410.04702)
- [DDSP Guitar Amp (arXiv 2408.11405)](https://arxiv.org/html/2408.11405v1)
- [Differentiable black-box and gray-box modeling of nonlinear audio effects (Frontiers 2025)](https://www.frontiersin.org/articles/10.3389/frsip.2025.1580395)
- [NablAFx (arXiv 2502.11668)](https://arxiv.org/pdf/2502.11668)
- [.nam file specification and change log](https://neural-amp-modeler.readthedocs.io/en/latest/model-file.html)
- [End-to-end amp modeling (arXiv 2403.08559)](https://arxiv.org/pdf/2403.08559)
