# ADR-0312: Vocal Glue Seat - measure a vocal against the bed and propose visible native settings

- Status: Accepted (contract, slice S1 / PR-A). PR-B (bed render, features,
  search, command) amends the Status when it lands.
- Date: 2026-11-20
- Plan: `planning/plans/ai.vocal_glue.md`
- Research: `brain/research/2026-11-20-vocal-glue-ai.md`
- Composes with: ADR-0004, ADR-0011 §4.1/§5, ADR-0038/0045/0155 (a proposal
  is session operations, shown as a diff, one undo), ADR-0046 (exit codes),
  ADR-0066 (classical default), ADR-0309 (the `ChainProposal` shape, the
  verdict bands and the strict JSON helpers, reused not duplicated).
  Sibling: ADR-0313 (Harmony layer). ADR-0314 is held for the predictor.

## Summary

- `sonora-analyze vocalglue seat` renders the vocal track and the sum of
  every other track (the bed) offline over the analysed region, measures
  nine relations (`VocalSeatFeatures`), and searches the values of the
  allowed natives (`eq deesser compressor saturator vocal_balance reverb
  delay`) toward the Seat tolerances. CMA-ES, <= 300 evaluations (40 under
  `SONORA_DSP_QUICK`), fixed seed `0x5eed0312`.
- The result is a `VocalGlueProposal`: one `ChainProposal` (vocal inserts,
  sends to new aux returns, optional ducking compressor on a bus) plus at
  most three bed cuts. The UI applies it with existing operations as one
  undo step. No hidden processing, nothing new on the audio thread.
- **No protocol change** (stays as on main), **no session-format change**.

## 1. Command

```
sonora-analyze vocalglue seat --session S --track T
               [--ref r.wav --region A:B] [--out r.json]
```

Exit 0 report written (red verdicts included), 1 failed, 2 usage, 130
cancelled (ADR-0046). Until PR-B the stub exits 1 `vocalglue: not
implemented`. The reference file name is echoed verbatim, never parsed. No
network; no audio leaves the machine.

## 2. Features and tolerances (`vocal_seat_features.h`)

Each field has its own `valid` flag; an invalid field is never judged.
Residual family `seat`, value = the field name.

| Field | Judged as | Default green |
|---|---|---|
| vocal_to_bed_lu | abs(value - target) | target +2 LU, tol 1 LU |
| level_iqr_lu | ceiling | 3 LU |
| masking_loss_db | ceiling | 4 dB |
| tonal_rms_db | ceiling | 2 dB |
| sibilance_db | ceiling | 6 dB |
| crest_db | band (centre distance vs half width) | 8..14 dB |
| direct_to_reverb_db | band | 8..16 dB |
| reverb_rt60_s | ceiling | 1.2 s |
| ducking_db | ceiling | 2 dB |

A ceiling uses itself as the tolerance, so amber is up to twice the
ceiling, the ADR-0309 §2 convention (`verdict_for`).

## 3. Proposal (`vocal_glue_proposal.h`)

`VocalGlueProposal { ChainProposal chain; BedCut bed_cuts[<=3]; }`. The
chain is checked against `vocal_glue_allowed_plugins()`. A `BedCut` is
`{track_id, freq_hz, gain_db (-3..0), q}`: one `eq` bell on another track,
distinct tracks. Ducking is a `Bus` step with `compressor` on the
instrument bus; its <= 2 dB gain reduction is the search's constraint and
the `ducking_db` row's, not the parser's.

## 4. Seams (`vocal_glue.h`, fakes in `vocal_glue_fakes.h`)

`BedRenderer` (session + track + region -> aligned vocal and bed),
`VocalSeatSearcher` (request with tolerances and bed-cut candidates ->
before/after features, proposal with residuals, counts), progress through
the ADR-0309 `SearchProgress`. All offline, in the analyzer process.

## 5. Report (`vocal_glue_report.h`)

`pass: "vocalglue.seat"`, schema 1: track_id, reference, region, counts,
`before`, `after`, `proposal`. Strict: every key required, unknown keys,
foreign plugins and inconsistent verdicts refused.

## Amendments to the plan's contract (decided in PR-A)

- The plan's "target track_id" per step is not added to `ChainProposal`: a
  Track step means the vocal (ADR-0309 §4). Cuts on other tracks are the
  separate `bed_cuts` list, so a vocal step can never be mis-targeted.
- `NoteSegmenter` and `RenderProgress` are added for the harmony path
  (ADR-0313 §4) so PR-B and the UI code against fakes.

## Consequences

- The UI maps the proposal to existing insert, parameter, send and new-aux
  operations in one transaction; undo restores bit-exactly.
- Owner ABX (FINAL-ACCEPTANCE) retunes the defaults; changing them is a
  data change, not a schema change.
