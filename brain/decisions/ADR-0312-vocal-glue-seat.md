# ADR-0312: Vocal Glue Seat - measure a vocal against the bed and propose visible native settings

- Status: Accepted (contract, slice S1 / PR-A). Seat implemented in PR-B
  (bed render, features, search, planner, command; see "PR-B" below).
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

## PR-B: Seat end to end (2026-11-21)

What the contract left open, decided where it is implemented
(`plugins/analyze/src/vocalglue/seat_*`, `bed_render.*`, `src/vocal_glue_planner.cpp`).

- **Session input.** `--session` is a session file or a folder holding one;
  `--track` an audio track by id or exact name. The vocal and the bed are
  rendered from the session's files over the analysed region (`--at A:B`, else
  the densest 30 s of the vocal): clip gain, gain line, fades, the track fader,
  mutes. Left out and said on stderr: pans, VCAs, automation, crossfades, the
  inserts a track already holds (heard dry), a source at another rate than the
  session's (refused). The bed is split into the (at most three) tracks with
  the most 1-5 kHz energy, which may take a cut, and the rest.
- **Feature definitions** (`seat_measure.h` states each): level = median over
  voiced frames of the 3 s short-term loudness difference; level consistency
  uses the 400 ms loudness; masking = ERB-band partial loudness in the
  Moore-Glasberg form without its threshold terms (4 dB is met at about
  10 dB of vocal over bed in the band, to be retuned by listening); tonal =
  RMS of the 21 third-octave band differences from a built-in vocal curve (a
  reference replaces it, through the HPSS harmonic stem); sibilance = P98 over
  median of the 5-10 kHz power on the raw vocal's sibilant frames (a frame is
  sibilant when 5-10 kHz holds a tenth of its power: bursts read 0.2, voiced
  frames 0.01-0.03, measured); D/R and
  ducking on voiced frames; RT60 by Schroeder integration of the reverb's own
  impulse response. Voiced and sibilant frames come from the raw vocal, once.
- **Search.** CMA-ES (tonematch's) over 17-21 values: make-up (the level),
  HPF, two bells, an air shelf, de-esser, compressor, saturator drive,
  `vocal_balance` depth, the two sends' levels and shapes, the cut frequency and
  up to three cut gains, the ducking threshold when asked. Two direct seeds
  come first: the presence bell on the band the long-term spectrum is furthest
  from the target in (0.8 of the deviation), then the level calibrated on it,
  and, when sibilance is over its ceiling, an eight-point sweep of the de-esser's
  threshold; a quick budget of 40-70 evaluations is not spent finding what one
  measurement says.
  It runs on the densest 8 s (12 s put 300 evaluations at 180-215 s of CPU, over the time test's 150 s ceiling); `before` and `after` are the
  whole region's. The cost weighs the level 3x, ducking 4x and sibilance 2x. A chain step
  that changes nothing is left out. The renderer is tonematch's
  `NativeChainRenderer`, generalised to `compressor deesser vocal_balance
  reverb delay` and to a side-chain key (ducking).
- **Apply.** `VocalGluePlanner` (`vocal_glue_planner.h`) turns a report into a
  plan: inserts after the track's own, an aux bus + its insert + the vocal's
  send per send, one `eq` per cut, and for ducking a key aux, the vocal's
  unity send, the compressor on the named track and `SetInsertKey`.
  **`--ducking` is refused until ADR-0058 is amended (found in PR-B).** The planner can place a keyed compressor on a track only, but the search measures ducking on the whole bed, so no CLI target is what was measured; the command refuses `--ducking` up front (exit 1, nothing written). The planner keeps its track path for a report that carries one. Details: The merged model keys an
  insert only on a track's chain (`SetInsertKey` locates a track, ADR-0058),
  never on an aux bus's. `--duck-bus BUS` therefore takes the name or id of
  the bed track to duck; naming an aux bus is said in the plan's notes and
  nothing is placed (an unkeyed compressor on the bus would be another
  processor than the one measured). Keying a bus's insert is an amendment to
  ADR-0058, asked of its owner (follow-up in the PR). One plan, one
  undo; each block a step, a send needs its aux. A previous Vocal Glue insert
  (name tag) is replaced.
- **A/B.** `--ab-dir D` writes the current and the proposed mixes (mono, the
  region) with the louder side turned down to match integrated loudness, and
  `seat_ab.json` with both loudnesses and gains.
- **Options added to the CLI:** `--at A:B`, `--ab-dir D`, `--ducking --duck-bus
  BUS`, `--budget N` (4..300; default 300, 40 under `SONORA_DSP_QUICK`).
