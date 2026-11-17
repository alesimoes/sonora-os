# ADR-0282: AAF import - what is left is Avid MXF essence and a libaaf-ON gate

Status: accepted (2026-11-17)

## Context
The AAF import item (ADR-0154) is on main: contract, mapper, libaaf reader,
fixtures, full mix, missing-media scan, stereo fold (#677, #719, #853, #857,
#905, #910, #911). Two parts remain named: Avid MXF essence, and the gain round
trip on export.

## Decision
1. No code change now. The item is closed as far as code can take it.
2. Gain round trip on export is not part of this item: the owner scoped the
   item to import only (2026-11-13), and export lives under ADR-0161/0171.
3. Avid MXF essence stays open. Whether libaaf can extract MXF essence is an
   assumption. The researcher measures it with a real Media Composer AAF
   (`MC_*.aaf` fixtures, GPL) on a `SONORA_WITH_LIBAAF=ON` build: does
   `aafi` resolve the MXF paths, and does libaaf's MXF extraction yield PCM?
   Until then those files import as a document with the audio reported in
   `unmapped`; they never fail silently.
4. The libaaf-ON tests stay out of the PR gate (ADR-0061); they run in the
   nightly image.

## Rationale
Inventing MXF code without the measurement risks a reader that is never
exercised; the importer already fails loudly and reports the loss.

## Consequences
The AAF item stays partial on MXF essence only. The next step after the
researcher's result is a small plugin-engineer slice, or a decision to drop it.

## Alternatives rejected
- Write an MXF parser ourselves now: large, unverifiable without fixtures.
- Tick the item done: MXF media would still import silently as no audio.
