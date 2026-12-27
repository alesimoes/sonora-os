# ADR-0315: Mix Balance proposes visible eq/multiband settings that balance a mix

- Status: Accepted. Contract (slice S1, PR-A) and analysis, search, planner and
  command (PR-B, "Mix Balance: analysis and planner"; see "Implementation
  (PR-B)" below). The window is PR-C.
- Date: 2026-11-20
- Plan: `planning/plans/ai.mix_balance.md`
- Research: `brain/research/2026-11-20-mix-balance-ai.md`
- Composes with: ADR-0011 §3.5/§4.1/§4.6/§5, ADR-0038/0045 (planner, one
  undo), ADR-0046 (exit codes), ADR-0066 (classical default, no silent
  model fallback), ADR-0072 (reference loader), ADR-0309 (proposal shape,
  seams, verdict bands). ADR-0316 is held for a role-classifier model.

## Summary

- `sonora-analyze mixbalance` measures the operator's tracks and their sum
  offline, compares the bus with a target (our own genre curve, or the
  operator's reference file), and proposes **ordinary `eq` and `multiband`
  inserts** appended after each strip's existing chain, per track and on
  the mix bus. The UI shows them as a diff and applies them through the mix
  planner as one undo step. Nothing hidden; every knob is editable.
- Honest label: "analysis + optimisation". Classical DSP measures; a
  gradient-free search (ADR-0309's CMA-ES core) moves visible parameters.
  No model, no network, no download in the MVP; a role classifier is the
  ADR-0316 follow-up and, when missing, the pass says "role model not
  installed, using rules".
- **No protocol change** (stays at main's version) and **no session-format
  change**: the UI spawns the analyzer like `ui/beat`; Apply uses existing
  insert/parameter operations.

## 1. Command (`mix_balance_report.h`)

`sonora-analyze mixbalance --tracks manifest.json [--target GENRE|auto]
[--reference ref.wav] [--region S:E] [--out p.json]`. Exit 0 report written
(amber/red verdicts included), 1 failed, 2 usage, 130 cancelled. Until PR-B
the stub exits 1 with "mixbalance: not implemented".

## 2. Features and metric (`mix_balance_features.h`)

On the region, 48 kHz, bus normalised to -23 LUFS:
- bus long-term spectrum in 8 fixed bands (20-60, 60-150, 150-400, 400-1k,
  1-2.5k, 2.5-6k, 6-12k, 12-20k Hz), distance tilt-free (means removed,
  max |difference|): green each band <= 2 dB, mean abs <= 1 dB;
- masking per (masker, maskee, ERB band): 41 bands of one ERB-number each
  (Glasberg & Moore 1990), a maskee within 6 dB below its masker with both
  active is contested; sparse cells `{masker, maskee, band,
  contested_fraction, contested_db}`, symmetric reading after Ronan et al.
  Green when the worst cell of a non-leader track drops by >= 3 dB, or to
  the cleared floor (0.5 dB) when it started within 3 dB of it;
- band dynamics: P95-P10 of the 400 ms band level, green <= 3 dB from the
  target's range;
- crest: broadband within 2 dB of target, never reduced by more than 4 dB;
- loudness: bus integrated loudness held within +-0.5 LU (output trim).
A value that cannot be measured is invalid, never 0. Verdict bands are
ADR-0309's (green <= tolerance, amber <= 2x, red beyond).

## 3. Targets (`mix_balance_target.h`)

`plugins/analyze/data/mix_targets.json` (PR-B): schema, `provisional`,
`sources[{name, licence}]`, `curves[{genre, spectrum_db[8], dynamics_db[8],
crest_db}]`. Genres: rock, pop, acoustic, electronic, hip-hop, jazz,
speech, flat; `auto` resolves to the nearest curve and is never stored.
The loader refuses a licence other than our own, CC0 or CC-BY (NC sets such
as MUSDB18 and MedleyDB are excluded), measured curves without sources, a
duplicate genre and a table without `flat`. Until measured, the table is
the Flat + pink-tilt family marked provisional, and the report carries
`target_provisional`. A genre the table lacks is refused, never swapped.

## 4. Proposal, limits and seams (`mix_balance_proposal.h`, `mix_balance_search.h`)

`MixBalanceProposal = {leader, tracks[{track_id, steps}], bus steps,
residuals, diff}`; each strip's chain is an ADR-0309 `ChainProposal` whose
steps target that strip, allow-list `eq|multiband`. Hard limits, checked
on the values (a proposal outside them is invalid, not costly): per-track
eq cut <= 6 dB, boost <= 3 dB, at most 3 gain bands plus a high-pass; bus
eq |gain| <= 3 dB, at most 4 bands; at most one eq and one multiband per
strip; multiband ratio <= 2.5:1 and |make-up| <= 4 dB everywhere; the
leader (starred track) is never cut. The 4 dB per-band gain-reduction
ceiling depends on the audio and is the search's constraint.

Seams: `MixRenderer`, `MixFeatureExtractor`, `MixBalanceSearcher`, reusing
ADR-0309's `SearchProgress` and `MonoBuffer`; budget 180 s for 40 tracks x
4 min (20 s quick), fixed seed. Fakes in `mix_balance_fakes.h`.

## 5. Report

Keys: pass, schema, target, target_provisional, reference, region_start_s,
region_end_s, evaluations, stopped_at_budget, message, before, after,
proposal. Strict parsers: unknown or missing key, wrong band count,
non-finite number, unlisted track in a cell, a target that disagrees with
`reference`, a proposal beyond the limits are refused.

## Boundary with the master pass

Mix Balance acts on tracks and the mix bus up to, not including, the master
insert slots; it never targets a LUFS or a ceiling and never inserts a
limiter. The master pass runs after it and re-analyses.

## Amendment asked of ADR-0309 (decided here: none needed)

The plan foresaw generalising `ChainRenderer` to N summed inputs. Instead
`ChainMixRenderer` composes it (one call per strip, sum, one call for the
bus), so ADR-0309's interface and its PR-B renderer serve both passes
unchanged. `ChainProposal` is reused as is.

## Apply (amendment of 2026-12-11)

Apply gives a mono strip the `-mono` twin of the step's native plugin (the
bundle is `urn:sonora:native:<name>` for 2 channels and `<name>-mono` for 1;
the engine refuses 2 in / 2 out on a mono strip). The window says `Applied`
only after the engine's Ok (`TimelineDocument::submit_acked`); a refusal is a
held notice with the engine's words and nothing is applied. A link lost
before the answer is not a refusal (`EditAck::Lost`): the engine may hold the
edit, so the window says so and will not send the same proposal again until
it changes. An answer to a proposal no longer on screen (Analyse run again, a
value or the scope changed meanwhile) is said but never marks the new one
`Applied`. No wire or operation change.

## Implementation (PR-B)

Under `plugins/analyze/src/mix_balance/` (neutral measures, offline only):

- **Measures** (`mb_spectrogram`, `mb_measure`, `mb_extractor`): 4096-point Hann
  frames at hop 2048, summed into the 8 metric bands and the 41 ERB bands;
  "400 ms" windows are 10 frames at hop 5 (427 ms). Spectrum, dynamics and
  crest are ratios, so the -23 LUFS normalisation is exact without touching the
  audio; the loudness is BS.1770 from `common/dsp`. Masking cells: both tracks
  within 30 dB of the bus's loudest frame in the band, `|gap| < 6 dB`, the
  louder on average the masker. Band crest is the loudest frame's band energy
  over the mean (a frame-level approximation of per-band peak/RMS).
- **Targets** (`data/mix_targets.json`, `mb_targets`): the provisional "Flat +
  tilt" family, eight genres as power-law slopes of 2.8 to 4.5 dB/oct, 6 to 11 dB
  band-dynamics ranges and 11 to 16 dB crest, `provisional: true`, no source. They are
  placeholders, not measurements. A per-machine table (`SONORA_MIX_TARGETS`)
  goes through the same strict loader; non-commercial datasets (owner, 2026-11-20,
  `ai.neural_models` §1.2) may be measured for the owner's own use but a table
  derived from them is never committed, and the contract's licence check does
  not accept an NC label yet (an amendment of the contract header, not made
  here).
- **Search** (`mb_model`, `mb_eq_model`, `mb_stage_*`, `mb_searcher`): CMA-ES
  (ADR-0309's core, reused) over the proposal's visible parameters, on a closed-
  form surrogate (analog bell/shelf/high-pass prototypes; the multiband's static
  soft-knee curve per 400 ms window; energies adding) fed by spectrograms cached
  once per track. Order: (1) anti-masking cuts per non-leader track, greedy by
  worst cell, at most three bells plus a 40 Hz high-pass (only for a body above
  150 Hz with a contested cell under 85 Hz), cut depth penalised, total cut at
  any frequency held under the 6 dB limit; (2) bus eq, four bands within 3 dB;
  (3) bus multiband, 4 bands on the metric's edges (150 Hz, 1 kHz, 6 kHz), ratio
  at most 2.5:1, the surrogate's gain reduction 0.4 dB under the 4 dB ceiling.
  The bus stages run after the track cuts so the bus sees them. The candidate is
  then rendered through the real `eq` and `multiband` (`NativeChainRenderer`,
  which gained `multiband`) and measured; what the render measured above the
  surrogate corrects it for up to two more rounds of stages (2) and (3). The
  loudness is held by an output trim on the bus eq (a bus eq holding only that
  trim is added when needed); the multiband's real gain reduction (bus rendered
  with and without it) and the crest drop are held inside their limits by
  scaling the ratios back. The detector offset of the multiband surrogate (a
  peak detector reads above the 400 ms RMS) starts at 6 dB and is fitted to the
  real reduction; a cell the render still shows contested sends the cuts back
  to the masking stage at a smaller share of their depth; and when the
  dynamics are still out the multiband is tried on the real render, ratio and
  threshold on a six-point grid. A candidate that does not lower the summed
  residuals is dropped: the proposal is then empty. `SONORA_MIXBALANCE_TRACE=1`
  prints the search's decisions to stderr.
- **Planner** (`mix_balance_plan.h`): a `model::PlanSource` like the mastering
  planner, in `plugins/analyze` (the module that already links the model), so no
  new dependency edge. Steps are `AddInsert` appended after each strip's last
  insert; the bus chain goes on the Master's insert chain in the lowest free
  slots before a mastering console, or after the last insert when there is none;
  with no room before the console the bus steps are noted, not added. A track
  id is the session track's id as decimal text.
- **Not in this PR**: per-track multiband (the proposal allows at most one per
  track; the search proposes it only on the bus), role classification beyond the
  manifest's roles and the star, masking where a non-leader masks the leader,
  the window (PR-C).

## Consequences

- PR-B fills the seams and ships the provisional table; no header here
  changes for it.
- Nothing here is reachable from a `process`; the applied plugins keep
  their CPU classes, and the limits cap the added CPU at one multiband per
  strip.
- Out of scope: gain/pan/send moves, reverb/delay, automation, stereo
  width, any LUFS target, cloud calls, brand or artist names.

## Amendment (2026-12-08): what a real session sends

A review on a real 34-track session found the manifest did not describe the
mix the operator hears. Now:

- The window lists every audio track heard on the Master, directly or through
  buses (it listed only tracks routed straight to the Master: one of 34 in
  that session). A muted track, a track on a muted bus and a bus that plays
  on a hardware pair are left out.
- `gain_db` carries the track's fader plus every bus fader on its way to the
  Master; the analyser applies it to the pre-fader render. Automation and VCA
  masters are not followed (the static fader value is used).
- A `gain_db` at or below -90 dB is a silent track; the analyser no longer
  refuses a fader at the floor (the mixer writes -140 dB and below).
- A role left out or "other" is read from the track's name (English and
  Portuguese word starts: voz/vox/vocal, baixo/bass, bumbo/kick/bmb,
  caixa/snare/cx, guit/gtr, teclado/keys/piano); the leader rule then finds
  the lead vocal. The report says "roles from track names".
- The window reads the analyser's "Track <id>" lines and shows maskers by name.

## Amendment (2026-12-08): the renders, and which clashes are cut

Analyse was always off in the application: the window had no way to render
each track pre-fader. Decided here, with the owner's defaults for the
masking proposals.

**Pre-fader renders: `mix.bounce ... tap=prefader`.** An additive word of
`mix.bounce` (`api/bounce.h`), like `preroll=` and `file=opus` before it:
**no protocol bump** (stays at main's version), announced by the capability
`mix.bounce.prefader`; an engine without it refuses the word by name and the
window then holds "This engine cannot render a track before its fader". It
is allowed only with `source=tracks:<one id>`, offline, without `each=` or
`normalise=`. The engine renders the track's solo copy (ADR-0263) with its
output on the Master, no fader, pan, mute, volume/trim/mute/send lanes,
sends or VCA membership, every other strip's inserts, the buses' and the
Master's chain removed and the Master fader at 0 dB; the plugin lanes of its
own inserts stay, they are the chain. So the file is the track through its
inserts (ADR-0305 offline hosts), as it enters its fader; the manifest's
`gain_db` then places it in the mix. A mono track is centred with the
session's pan law, the same for every track. It is the existing offline
bounce: a worker, never the audio thread, never the live session, so
playback and the transport are untouched; it is refused while a take is
recording ("stop recording before bouncing") and while another export runs,
and a real-time-only plug-in on the track refuses it with that plug-in's
reason (it never turns real time).

**The window's side** (`ui/mix_balance/mix_balance_bounce.h`,
`ui/qt/src/mix_balance_bounce_host.*`): one bounce per selected track, in
turn, named "Mix Balance <id>" as 32-bit float WAV; progress is "Rendering
track N of M"; Stop sends `mix.bounce_cancel`; a refusal or failure ends the
run with the engine's words as the window's held result. While one of these
renders runs its Bounce events and refusals are the Mix Balance window's,
never the Bounce window's (no progress, no held Done for a scratch file).
The files are scratch: removed when the analyser has read them, the run
fails or is cancelled, or the window goes. Analyse refuses to start while
the operator's own bounce runs. Side-chain keys fed from a bus are silent in
a pre-fader render (the bus receives nothing); not followed.

**Masking proposals: the owner's defaults** (`analyze/mix_balance_mask_rule.h`).
Cutting every overlapping pair carved a real 34-track mix into thin tracks.
Now a track is cut only

- to make room for the lead (the leader: the star, else the loudest vocal),
- or kick against bass, either way;
- never between two tracks on the same sub-bus (the manifest's optional
  `bus`, the bus a track feeds; empty when it goes straight to the Master:
  two guitars on the guitar bus are meant to overlap);
- the leader itself is never cut (as before).

The same rule decides the masking residuals, so a clash the analysis may not
touch is not reported as left uncleared. With no leader only kick against
bass is cut.

**No speech curve for a band.** Auto never resolves to `speech` when the heard
tracks are multi-instrument: two or more heard tracks with at least one
instrument role (bass, kick, snare, guitar, keys), or five or more heard
tracks that are not vocals. Speech asked by name is still given, and a mix of
voices may still be matched to it.

## Amendment (2026-12-27): fader moves, and a target that is chosen

The usability review of 2026-12-27 found that the window proposed EQ for what
was a level fault, and that `auto` guessed a wrong genre.

- **Levels.** The proposal carries an optional `levels` array (`track_id`,
  `gain_db`, `reason`; `mix_balance_level.h`), at most 9 dB per track and 4 dB
  against a provisional curve. `mb_levels` fits one gain per unit (the tracks of
  one role on one bus; the lead and unnamed roles alone) so that the power sum
  of the tracks takes the target's shape: ridge least squares on the ERB bands
  of the reference, or the eight mix bands of a genre curve. Moves are in 0.5 dB,
  none under 1.5 dB, and none at all unless they bring the mix 0.3 dB (RMS)
  closer. The inserts are then searched on the rebalanced mix.
- **What it cannot do.** Two instruments with the same spectrum are not told
  apart, and an arrangement the reference does not have is read as a level.
  The operator accepts or leaves each move.
- **Applying.** An accepted move is a `SetMix` with only the gain changed, in the
  same compound as the inserts. No region, take or clip gain is touched. Faders
  are not Edit > Undo steps (ADR-0009 §3), so the window keeps what it moved and
  offers "Put faders back"; a fader moved by hand since is left. A fader moved
  between the analysis and Apply refuses the whole Apply.
- **Target.** The window asks for a reference or a genre and never guesses.
  `auto` stays on the command line; its report says the target was guessed, and
  it moves no fader.
- **Roles.** `toms` and `cymbals` are roles, read from track names.
- Not measured on a real session: the fit was tuned on synthetic spectra.
