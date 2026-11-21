# Model card: htdemucs-4s (vocals / drums / bass / other), per machine

Status: **non_commercial**, per machine (owner decision 2026-11-20: nothing of
the owner's is commercial). Weights are **not** in git, not in the image, not in
`plugins/native/models/manifest.json`. Facts read 2026-11-20 from
`brain/research/2026-11-20-open-models-licences.md`; nothing here was
downloaded or run.

Use: personal / non-commercial use

- Upstream: the Demucs project (`facebookresearch/demucs`, archived 2024-04;
  fork `adefossez/demucs`).
- Code licence: MIT (README, section License).
- Weights licence: **not clear**, per the author's own README: MUSDB contains
  data usable only for research; v4 was trained on MUSDB HQ plus extra songs.
  Treated as non-commercial: personal use on the owner's machine only. Training
  data licence: MUSDB18-HQ is `other-nc` on Zenodo.
- ONNX: none provided by this repository, and **not determined** whether a
  published export fits layout `waveform_stems_v1` (a common export takes a
  waveform and a spectrogram and returns two tensors, which needs a different
  layout, not implemented: ADR-0328 section 3). Until a matching file is
  installed and validated, this card documents the slot and the separation runs
  on HPSS.
- Stems, in order: `vocals`, `drums`, `bass`, `other`. Sample rate 44100 Hz,
  stereo.
- Manifest entry: per machine, in the local manifest; example in
  `TEMPLATE-nc-separation-card.md`.
- Not determined: the export, its sha256, speed and memory on this machine,
  quality against HPSS.

Drum pieces (kick, snare, toms, hi-hat, cymbals): the candidate's code
repository has no licence file, so its code is not read or ported (research
note, rule 2). Its CC BY-NC weights may be used only through an ONNX file
obtained without its code (a published export, or one we make from the paper's
architecture) or as an external tool outside the tree. Neither exists yet; no
card until one does.
