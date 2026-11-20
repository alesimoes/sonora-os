# Mix balance AI - what the literature says (2026-11-20)

For `planning/plans/ai.mix_balance.md` (ADR-0315/0316 reserved).

## Verified (from the sources below)

- A multitrack masking metric modelled on the MPEG psychoacoustic model,
  used inside an automatic mixer, reduced inter-channel masking and raised
  perceived clarity (Ronan, Ma, Mc Namara, Gunes, Reiss; arXiv 1803.09960).
- Masking can be detected per pair of tracks at fine time/frequency
  resolution, masker and maskee treated symmetrically (Signals 2024).
- Optimising level/EQ/compression against a masking cost with a
  gradient-free search (Harmony search) gave competitive listening results
  (Liu et al., arXiv 2404.17821). Supports the plan's choice: classical
  search over visible parameters, same family as Tone Match CMA-ES (ADR-0309).
- Open mixing data is scarce; work derived from source-separation sets must
  account for effects already on the stems (arXiv 2208.11428; zenodo 7316688).
- No source found that ships a genre target curve learned from an open
  multitrack set: we have to build our own.

## Assumed (not verified; researcher to settle)

- MUSDB18 and MedleyDB carry non-commercial or research-only terms, so
  curves derived from them may not ship in the image. Default: do not use
  them; build genre curves from our own measurements of CC0/CC-BY
  multitracks and our own recordings, provenance and licence in a manifest.
  Measurement: researcher lists 5+ CC0/CC-BY multitrack sources with the
  licence text quoted.
- Per-band long-term spectrum tolerance of +-2 dB (1/3-octave groups into
  8 bands) and a 3 dB masking reduction in contested critical bands are
  safe starting values; tuned from the owner's ABX (FINAL-ACCEPTANCE).
- Offline search for a 40-track, 4-minute mix fits in about 3 minutes on
  the dev box with analysis cached per track: measured by the S4 budget test.

## Sources

- https://arxiv.org/pdf/1803.09960
- https://mdpi.com/2624-6120/5/4/35
- https://arxiv.org/pdf/2404.17821
- https://ar5iv.labs.arxiv.org/html/2208.11428
- https://zenodo.org/record/7316688/files/000049.pdf
