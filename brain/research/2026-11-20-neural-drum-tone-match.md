# Neural kick and snare tone matching (ai.tone_match_drums_neural)

Date 2026-11-20. Desk research (two web searches) plus a read of main and of
the notes below; nothing was trained, separated or benchmarked. Feeds
`planning/plans/ai.tone_match_drums_neural.md`. Companions:
`2026-11-20-drum-tone-matching.md`, `2026-11-20-neural-tone-match.md`,
`2026-11-20-open-models-licences.md`.

## Verified

- **Differentiable percussive resynthesis exists and is open.** Shier, Caspe,
  Robertson et al., "Differentiable Modelling of Percussive Audio with
  Transient and Spectral Synthesis" (Forum Acusticum 2023, arXiv 2309.06649):
  non-harmonic sinusoids from modified peak picking + a TCN transient model +
  noise, jointly trained to reconstruct drum one-shots; repo `jorshi/drumblender`
  ships a CLI and checkpoints (repo licence not read in this pass: NV).
- **Analysis-by-synthesis from mixtures.** Torres, Peeters, Richard, "The
  Inverse Drum Machine" (arXiv 2505.03337, 2025): joint drum transcription and
  one-shot synthesis for kick, snare, hi-hat, trained from transcription
  labels only, no isolated stems; code stated open (licence NV).
- **Real-time timbre remapping with DDSP** (Shier et al., arXiv 2407.04547):
  percussive input controls a differentiable synth in real time; precedent for
  "onset + features of the owner's hit drive a fitted drum voice".
- **Drum-piece separators.** LarsNet weights CC BY-NC 4.0 (code no licence,
  read in the licences note). MDX23C "DrumSep" community checkpoints: licence
  not documented by the authors (a downstream package says so). An ONNX 4-stem
  "drumsep" conversion is listed as MIT on its model page (architecture and
  training data provenance NV). Benchmarks on a public separation site rank
  newer RoFormer/SCNet drum separators above MDX23C for kick/snare (NV terms).
- **Our constraints read in tree.** ADR-0011 §4 table: real-time neural DSP is
  for the amp captures only, "nothing else without an amendment"; §3.3: analog
  character from physical models. ADR-0011 Amendment 3: every default reports
  0 samples of latency. Class E: <= 250 us p99.9, <= 500 us max.

## Technical truth used by the plan

- A close-mic kick/snare as heard on a record = drum + head + tuning + mic +
  processing (EQ/comp/transient/saturation) + very often a blended or
  replacing sample. Processing of the owner's track can move spectrum, attack,
  decay, crest and harmonics; it cannot move the body mode's f0, add a mode the
  drum does not have, or lengthen a decay beyond what gating/expansion of the
  real tail allows. That residue is only reachable by blending a voice whose
  modes are the reference's (a fitted one-shot).
- From a mix, the averaged isolated hit keeps body f0, sub, attack shape and
  click/wires spectrum reasonably; overheads, room, reverb and the bass under
  the kick leak into decay and low end; a hit overlapping a cymbal crash or
  bass note is unusable and must be excluded, not averaged.

## Assumed (measurement that settles it, for the researcher)

| Assumption | Measurement |
|---|---|
| htdemucs drums stem + HPSS band split isolates kick/snare hits with feature error <= 1.5x the ADR-0311 tolerance | synthetic multitrack (our drum generator + bass/guitar/cymbals), features of the isolated vs true hits, 10 songs |
| An NC drum-piece separator (LarsNet weights via our own ONNX export, or a 4-stem MIT ONNX) beats the stem+HPSS path on decay and sub error | same suite, both paths |
| A feather WaveNet timbre stage fitted unpaired on hit-synchronous losses beats the CMA-ES chain on spectrum/saturation | §7 suite of the plan, 10 truth chains |
| A differentiable modal+noise+transient synth fits an averaged reference hit to 1/12-oct spectrum <= 1 dB and T-20 <= 10 % in <= 3 min on the RTX 3050 (4 GB) | `tools/train.sh drumtone --quick`, 5 synthetic and 3 owner references |
| A 0-latency onset trigger lands within 1 ms of the true onset for 95 % of clean hits at 128-sample blocks | trigger test on synthetic hits with known onsets |
| Whole drum fit (baseline + shape + timbre + optional voice) <= 10 min GPU, <= 40 min CPU | timed on the owner host |
| The drumblender / Inverse Drum Machine code licences allow reading as reference (we write our own) | researcher reads both LICENSE files |

## Sources

- [Differentiable Modelling of Percussive Audio with Transient and Spectral Synthesis (arXiv 2309.06649)](https://arxiv.org/pdf/2309.06649)
- [drumblender repository](https://github.com/jorshi/drumblender)
- [The Inverse Drum Machine (arXiv 2505.03337)](https://arxiv.org/abs/2505.03337)
- [Real-time Timbre Remapping with Differentiable DSP (arXiv 2407.04547)](https://arxiv.org/pdf/2407.04547)
- [Toward Deep Drum Source Separation (arXiv 2312.09663)](https://arxiv.org/abs/2312.09663v3)
- [mdxnet-infer (states DrumSep weights licence undocumented)](https://pypi.org/project/mdxnet-infer/)
- [DrumSep model listing and benchmarks](https://mvsep.com/algorithms/29)
- [drumsep ONNX model page](https://huggingface.co/splitzo/drumsep/blob/main/README.md)
