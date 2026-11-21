# 2026-11-21 Reference FX analysis: state of the art (verified vs assumed)

Input to plan `ai.reference_fx_analysis` (ADR-0339/0340). Short pass: search
snippets and model cards, papers not read in full unless marked. No product,
band or artist names (ADR-0011/0004).

## 1. Separation

| Fact | Status |
|---|---|
| htdemucs 6-stem (drums, bass, vocals, guitar, piano, other) exists and has public ONNX conversions on model hubs | V (cards seen) |
| 6-stem MUSDB18-HQ SDR approx. drums 9.5, bass 9.1, vocals 8.7, other 5.7 dB; the 4-stem fine-tuned model is better on vocals/other (approx. 10.4 / 6.3) | V (third-party benchmark quoted on a model card; not reproduced) |
| No published guitar/piano SDR; the upstream author called guitar "okay" and piano "a lot of bleeding and artifacts" | V (snippet) |
| Newer band-split roformer 6-stem models claim better quality; no numbers seen | Assumed |
| No drum-piece separator with cleared weights; the known one has CC BY-NC weights and unlicensed code (see `2026-11-20-open-models-licences.md`) | V (earlier note) |
| CPU time of htdemucs on a 4-min song: minutes, memory 2-4 GB | Assumed: measure (R1) |

## 2. Effect estimation

| Fact | Status |
|---|---|
| A contrastive "effects encoder" (2022) learns an embedding of a recording's effects, disentangled from content, used for mixing-style transfer from a reference song; code and weights public | V (abstract) |
| Its 2025 successor extracts instrument-wise effect embeddings from a mixture with an audio or text query | V (abstract) |
| 2025-2026 work: generative model of effect embeddings for automatic mixing; FX-chain prediction on separated stems; relative effects representations "beyond dry references" | V (titles/abstracts only) |
| Blind RT60 estimation by CNN/CRNN is mature for speech; joint RT60/C50/DRR from music works but music is a worse probe than speech | V (abstract, EPFL CRNN paper) |
| Embeddings give similarity, not knob values: they need a decoder or a search to become our parameters | Assumed (design reading) |
| Parameter recovery error of an inverse estimator on separated stems (vs on clean stems) | Not found: we measure it (plan §7 T5) |

## 3. Consequences for the plan

- Classical DSP already measures decay, pre-delay, DRR, echo (our
  `space_measure.h`) and correlation, M/S, crest, spectrum. On separated
  stems these are biased by leakage; we report confidence, never pretend.
- Embedding models are used as a **distance** inside analysis-by-synthesis
  (optional, opt-in, NC label if the weights are NC), and our own small
  inverse estimator is trained on synthetic renders of our plugins: known
  truth, no third-party audio.

## 4. Measurements handed to the researcher

R1 htdemucs 4- and 6-stem CPU time and peak RSS on the dev host, 4-min song.
R2 guitar-stem SDR on Slakh/our synthetic mixes (6-stem model).
R3 effects-encoder licence and ONNX export feasibility.
R4 does the encoder distance correlate with our descriptor distance on known
renders (Spearman > 0.6 to adopt).

## Sources

- https://arxiv.org/abs/2211.02247 (mixing style transfer, contrastive effects encoder)
- https://arxiv.org/html/2507.02273v1 (instrument-wise effects representations)
- https://arxiv.org/html/2511.08040v1 (generative model of effect embeddings)
- https://arxiv.org/pdf/2607.15634 (FX chain prediction on separated stems)
- https://arxiv.org/pdf/2608.10573 (relative effects representations)
- https://arxiv.org/abs/2010.11167 (joint blind room acoustics from speech and music)
- https://microsoft.com/en-us/research/uploads/prod/2018/09/Blind_reverberation_time_estimation_Gamper_IWAENC_2018.pdf
- https://arxiv.org/pdf/2202.11790 (blind RT in dynamic conditions)
- https://huggingface.co/StemSplitio/htdemucs-6s-onnx, https://huggingface.co/StemSplitio/htdemucs-ft-pytorch
- https://www.mvsep.com/algorithms
