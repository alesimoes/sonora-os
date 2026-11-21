# Plan: ai.vocal_glue - Vocal Glue: seat a vocal in the mix and add a background harmony layer from the vocal's own audio

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-11-20
Research: `brain/research/2026-11-20-vocal-glue-ai.md`.
Reuses: `ai.tone_match_plugin` (PR #1067: analyzer subcommand, features ->
search -> report -> window, Apply as one undo). Binds: ADR-0004, ADR-0011,
ADR-0038/0045/0155 (a proposal is session operations, shown as a diff,
applied as one undo), ADR-0066 (classical path default, models with
manifest), ADR-0072/0046 (analyzer report and exit codes), ADR-0143 (offline
pitch shifter seam), ADR-0165 (stem separator), ADR-0061 (micro-build gate).
Out of scope by owner decision: MIDI, virtual instruments, synthetic voices.

Amended 2026-11-21 by `ai.agent_protocol` (ADR-0337, ADR-0338): exposed as ssp `plan.propose(vocalglue)` / `analyze.run(vocalglue)` (ai.agent_protocol T4); the window flow is unchanged.

## 0. On main today

- Natives usable in a vocal chain: `eq`, `deesser`, `compressor` (+ `opto`,
  `fet`), `saturator`, `vocal_balance`, `reverb`, `delay`, `multiband`,
  `imager`, `mixbus`. All have visible, automatable parameters.
- Offline pitch shifting: `pitch::PitchShifter` seam with a Rubber Band
  implementation (`engine/pitch`), offline only (ADR-0143). Note Pitch panel
  applies per-note edits (`time.pitch*`).
- Key detection: `plugins/analyze/src/key/classical_key_detector.h` (chroma).
- `sonora-analyze` spawned by the UI through `platform::ChildProcess`
  (`ui/beat` pattern); `StemSeparator` HPSS baseline (ADR-0165).
- Tone Match (PR #1067) defines the feature/search/report shape we copy.

## 1. Goal and user experience  (architect)

### Decision (a): what the plugin is
**An assistant window that proposes ordinary native inserts, sends and one
new track, never a hidden processor.** Opened from a vocal track's insert
menu ("Vocal Glue..."). Two panels, usable independently:

**Panel A - Seat** (glue the vocal into the mix):
1. The window reads the session as it is: the vocal track and the sum of
   all other tracks (the "bed"), rendered offline by the analyzer from the
   session files (no RT tap). Optional: drag a reference vocal-in-a-mix file
   and mark a 10-30 s region.
2. "Analyse": `sonora-analyze vocalglue seat` measures the vocal against
   the bed (and the reference, if given) and runs a bounded search.
3. Proposal shown as a diff (ADR-0155): on the vocal strip
   `eq` (HPF + 2 bells + air shelf) -> `deesser` -> `compressor` ->
   `saturator` (low drive) -> optional `vocal_balance`; a short `reverb`
   (plate-class, pre-delay, decay <= 1.2 s) and `delay` (1/8 or 1/4 slap,
   filtered) on **sends to new aux returns**; on the bed's busiest
   instrument tracks (at most 3) a dynamic-free **complementary EQ cut**
   of <= 3 dB at the vocal presence band; optional **light ducking**:
   a `compressor` with sidechain from the vocal on the instrument bus,
   <= 2 dB gain reduction. Every value visible; each block has a
   checkbox; Apply = one undo step; undo restores bit-exactly.
4. A/B (loudness matched): current vs proposed, rendered offline, played
   through the normal preview path.

**Panel B - Harmony layer** (background voices from the vocal itself):
1. Key/scale: detected from the full mix (chroma + vocal pitch histogram),
   shown as "D major (confidence 0.8)"; the operator can override it.
2. Voices: default **2 voices: diatonic third above and sixth below**
   (presets: "third above", "thirds above+below", "octave down + fifth",
   "unison double"); each voice: interval in scale degrees, level
   (default -12 dB rel. lead), pan (default +-40 %), humanise (timing
   +-15 ms, pitch +-8 cents drift, vibrato depth scale 0.6), formant
   preserved on, formant offset 0 (+-2 st optional), low cut 200 Hz.
3. "Render": offline; per note (pYIN segmentation), the shift is chosen so
   the target note lands on the scale degree; notes outside the scale or
   unvoiced segments (consonants, breaths) follow the lead with unity
   shift and are attenuated -6 dB so sibilants never stack.
4. Result: **a new audio track "<vocal> Harmony"** (one stereo file or one
   mono track per voice; default one track per voice, grouped in a folder)
   inserted under the lead, with its own chain proposal (stronger `deesser`,
   HPF, more `reverb` send). It is ordinary audio, editable, comp-able,
   mutable. Apply = one undo step; the rendered files live in the session's
   audio folder like any bounce.

Why this shape: losing or altering a take is the worst outcome; offline
render onto a new track never touches the lead's file, and runs nothing new
on the audio thread. A real-time harmoniser processor would need RT pitch
shifting with formant preservation (expensive, latency, quality below R3
offline) for a layer that does not need to change while playing.

### Honest promise (window help text)
"Seat" brings measured relations (vocal vs bed level, presence band
masking, sibilance, dynamics, space) within tolerances; it does not mix the
song. "Harmony" makes a quiet support layer from the singer's own voice; it
is not a choir and not a new singer. Wrong key detection makes wrong notes:
the operator must confirm the key.

### Metric (Seat), loudness-normalised, 48 kHz, analysed region
| Feature | Measure | Tolerance (green) |
|---|---|---|
| Vocal-to-bed level | short-term loudness diff vocal - bed, median over voiced frames | target +1..+4 LU (genre default +2), +-1 LU |
| Level consistency | IQR of vocal short-term loudness over phrases | <= 3 LU |
| Masking | ERB-band partial loudness of vocal in 1-5 kHz with bed present vs alone | loss <= 4 dB |
| Tonal balance | vocal 1/3-oct long-term spectrum vs target curve (reference or built-in) | RMS <= 2 dB, 100 Hz-12 kHz |
| Sibilance | 5-10 kHz peak-to-median on sibilant frames | <= 6 dB |
| Dynamics | crest factor of vocal | 8-14 dB |
| Space | vocal direct-to-reverb ratio (send return energy) | 8-16 dB; reverb RT60 <= 1.2 s |
| Ducking | bed gain reduction while vocal active | <= 2 dB |
Out of the metric: absolute loudness, mastering, stereo width of the bed,
artistic effects (telephone, heavy delay throws).

### Metric (Harmony), on synthetic and real voice
| Feature | Measure | Tolerance |
|---|---|---|
| Pitch accuracy | median |f0(voice) - target| on voiced frames | <= 15 cents (before humanise) |
| Scale correctness | voiced notes landing in the chosen scale | >= 98 % of notes |
| Formant preservation | spectral envelope (LPC/cepstral) diff vs lead on vowels | <= 1.5 dB RMS for +-5 st |
| Timing | onset offset vs lead (before humanise) | <= 5 ms; humanise inside its set range |
| Sibilant stacking | 5-10 kHz energy sum lead+harmony vs lead | <= +1.5 dB |
| Level | harmony vs lead loudness | set level +-1 LU |

Acceptance: synthetic suites of §7 pass; Apply in both panels is one undo
step whose undo restores the session bit-exactly; the lead's audio file is
never modified (hash before/after).

### Decision (b): harmony method
| Option | Cost | Risk | Verdict |
|---|---|---|---|
| (1) **Offline formant-preserving pitch shift of the singer's own vocal** to scale degrees of a detected key (Rubber Band R3 via existing seam, pYIN note segmentation, humanise) | M | med | **chosen** |
| (2) RT harmoniser insert | L | high (RT CPU, latency, quality) | rejected now; possible follow-up after (1) proves the sound |
| (3) Neural voice synthesis / voice conversion (new voices) | L + models | high: model licences, voice identity and consent, cloning a third party is forbidden, large models in the image | **out**; not recommended |
| (4) MIDI-driven harmony / virtual singer | - | - | out of scope (owner: no MIDI, no virtual instruments) |

### Decision (c): what is AI and what is classic DSP (no inflation)
- Classic DSP: every processor in the chain, pitch shifting (Rubber Band),
  pYIN f0, loudness (BS.1770), partial loudness masking model, de-ess
  detection, reverb measures.
- Estimation/optimisation ("AI" in the honest sense): key/scale estimation
  (chroma + profile matching, classical; optional ML later), the bounded
  parameter search (CMA-ES as Tone Match, <= 300 evaluations, deterministic
  seed) that fits chain parameters to the metric.
- Machine learning proper, optional and later: ML vocal/instrumental
  separation for the reference file (ADR-0165 backend; htdemucs / Open-Unmix
  via ONNX Runtime are real candidates for personal use since 2026-11-20,
  `ai.neural_models` §1.2 and G2; HPSS when no model is installed; the
  result shows the NC label when an NC model was used),
  a parameter predictor warm start (follow-up `ai.vocal_glue_predictor`,
  same pattern as `ai.tone_match_predictor`). The MVP ships with **no
  learned model**.

### Decision (d): where it runs
- Analysis, search, bed render and harmony render: offline, in
  `sonora-analyze vocalglue` (separate process, not RT, cancellable).
- Playback: only existing native processors on the RT chain, already
  RT-safe. Nothing new runs in `Session::process()`.
- No audio leaves the machine; no network call; any later model ships with
  a manifest (sha256, licence, provenance; ADR-0066), never downloaded.
- No artist, song, product or brand name in UI, presets, code or docs
  (ADR-0011/0004). Reference file name is echoed only, never parsed.

Out of scope: lyrics, retiming the lead, tuning the lead (Note Pitch exists),
choirs of more than 4 voices, new synthetic singers, real-time re-matching.

## 2. Design  (visual-designer)

Spec `docs/design/vocal-glue.md`: window with Seat and Harmony tabs; Seat:
reference strip + region, eight feature meters with tolerance bands, proposal
as a diff list with per-block checkboxes, A/B, Apply/Cancel; Harmony: key
display with confidence + override, voice rows (interval, level, pan,
humanise, formant), preset menu, Render, progress. Original drawing, no
brand words, no committed screenshots.
Acceptance: every state covered: empty, analysing, converged, partial
(amber/red), no reference, key low confidence (< 0.5: Render disabled until
the operator confirms a key), rendering, cancelled, error.

## 3. Contracts and integrations  (architect + plugin-engineer)

PR-A (contract, small, first): ADR-0312 + headers in
`plugins/analyze/include/sonora/analyze/`:
- `vocal_seat_features.h`: `VocalSeatFeatures` (fields of the Seat metric,
  per-field validity), strict JSON, `VocalSeatTolerances`.
- `vocal_glue_proposal.h`: `VocalGlueProposal` = list of
  `{target: track_id | new_aux | bus, plugin_id, params[{id,value}], send?}`
  restricted to `eq|deesser|compressor|saturator|vocal_balance|reverb|delay`;
  per-feature residual and verdict. The UI maps it to existing session
  operations (insert, parameter, send, new aux) grouped in one undo; no new
  operation type.
- `harmony_spec.h`: `KeyEstimate {tonic, mode, confidence}`,
  `HarmonyVoice {degree_offset, level_db, pan, humanise{timing_ms,
  cents, vibrato_scale}, formant_st, low_cut_hz}`, `HarmonySpec`; strict JSON.
- `vocal_glue.h`: interfaces `BedRenderer`, `VocalSeatSearcher`,
  `HarmonyRenderer` (uses `pitch::PitchShifter` injected); fakes in
  `vocal_glue_fakes.h`.
- CLI slots + stubs: `sonora-analyze vocalglue seat --session S --track T
  [--ref r.wav --region A:B] [--out r.json]` and
  `sonora-analyze vocalglue harmony --vocal v.wav --mix m.wav
  --spec h.json --out-dir D`; exit codes per ADR-0046.
- Contract test `analyze_vocalglue_contract`.
Reserved numbers: **ADR-0312** (Seat features, metric, search, proposal,
report); **ADR-0313** (Harmony layer: offline own-voice shifting, key
estimate, humanise; neural voices excluded). ADR-0314 held for the predictor
follow-up. **No protocol change** (stays 104; 105 autosave and 106 assistant
are others'): UI spawns the analyzer and applies with existing operations.
No session-format change: harmony tracks are ordinary audio tracks.
Acceptance: contract test passes in the micro build; `tools/pre-pr.sh`
accepts the ADR numbers.

## 4. DAW core  (rt-engineer)

N/A for engine work: no change reachable from `Session::process()`.
Bed render reuses the existing offline bounce/render path (no RT tap).
Grouping into one undo uses the existing transaction API.

## 5. Plugins, DSP, host  (dsp-engineer)

In `plugins/analyze/src/vocalglue/` (all offline, may allocate):
- `seat_features.*`: loudness, masking (ERB partial loudness), sibilance,
  crest, D/R. `seat_search.*`: CMA-ES over the allowed params, renders the
  vocal through the real native processors offline (reuse Tone Match's
  `ChainRenderer`, generalised by plugin id allow-list).
- `key_scale.*`: wrap `classical_key_detector` + vocal pitch histogram vote.
- `harmony_render.*`: pYIN segmentation, per-note degree mapping, Rubber
  Band shift (formant on, R3 when available else R2), humanise from a
  seeded RNG, sibilant/unvoiced attenuation, write WAV per voice.
No new RT processor; CPU class unchanged.
Acceptance: unit tests per file; deterministic output for a fixed seed.

## 6. UI  (ui-engineer)

`ui/vocal_glue/**`: window of §1/§2, bound to the PR-A JSON; spawns the
analyzer like `ui/beat`; maps `VocalGlueProposal` to existing ops in one
undo; creates harmony tracks via existing new-track + import ops.
Acceptance: UI test with the fake analyzer output: Apply -> one undo entry;
undo -> session equal to before.

## 7. Tests  (tester)

Label `analyze` (ADR-0007 §7). Synthetic, no hardware, `SONORA_DSP_QUICK=1`
under 60 s:
- Seat: synthetic vowel-like vocal (glottal pulse train + formant filters)
  over pink-noise bed with a known 3 dB vocal-band bump; search must bring
  masking/level/tonal within tolerance; sibilance test with injected
  6 kHz bursts.
- Key: synthetic triads in known keys (12 major + 12 minor): exact key
  >= 22/24, relative confusion allowed only flagged.
- Harmony: synthetic sung notes at known f0 in C major: voice pitch within
  15 cents of the degree target, envelope diff <= 1.5 dB, onset <= 5 ms,
  sibilant stacking <= +1.5 dB; humanise stays in range; seed determinism.
- Undo: Apply/undo bit-exact; lead file hash unchanged.
Files: `plugins/analyze/tests/test_vocalglue_*.cpp`, `ui/vocal_glue/tests/`.
`tools/local-ci.sh --dry-run`: to paste in PR-B (contexts analyze, ui).

## 8. QA  (tester)

End to end on a demo session: Seat with and without reference; Harmony with
each preset; low-confidence key path; cancel mid-render; undo both.
Owner listening: add to `planning/FINAL-ACCEPTANCE.md` an ABX line
"Vocal Glue: Seat (before/after) and Harmony layer on an owner song,
judged 'vocal inside the mix, not detached' and 'harmony supports, no
artefacts'". Tolerances are retuned from that result.

## 9. Quality checks

ASan/TSan on analyze tests (nightly); RTSan N/A (nothing on the RT path;
rt-safety-auditor confirms no new code reachable from `process`). Render
time measured on a 4-min take (target < 60 s for 2 voices; researcher).
Files < 500 lines; review focus: undo grouping, lead file never written,
determinism, no brand words, no network.

## 10. Code standards

`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`, `design-faceplates.md`; context `.claude/context/`
for analyze and ui.

## 11. Dependencies and order

Grouped by context, 3 PRs (after Tone Match PR-B, whose renderer it reuses):
1. **PR-A contract** (S1): ADR-0312 + ADR-0313 + headers + fakes + stubs +
   contract test.
2. **PR-B analyze = MVP the owner hears** (S2+S3+S4+S5+S7): both CLI
   subcommands end to end. Harmony first inside it (S4 smallest path to
   sound: render WAVs the owner imports by hand the same day), Seat search
   second.
3. **PR-C UI** (D + S6 + docs): starts from PR-A with fakes in parallel,
   lands after PR-B.
Follow-ups (own items): `ai.vocal_glue_predictor` (ADR-0314), RT
harmoniser only if owner asks after hearing (1), ML separation of the reference
vocal when `ai.neural_models` G2 lands (moved up 2026-11-20: it no longer
waits on a licence). The MVP order (harmony first, then Seat) is unchanged:
the lead vocal is the owner's own track, only the reference needs a stem.

| Slice | Agent | Diff | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| S1 contract | plugin-engineer | M | high | opus | feat/vocalglue-contract | main | analyze/include, stubs, test, ADR-0312/0313 |
| S2 seat features | dsp-engineer | M | med | sonnet | feat/vocalglue-b/features | PR-A | analyze/src/vocalglue/seat_features* |
| S3 seat search | dsp-engineer | M | med | sonnet | feat/vocalglue-b/search | PR-A | analyze/src/vocalglue/seat_search*, cmd_vocalglue.cpp |
| S4 key + harmony | dsp-engineer | L | med | sonnet | feat/vocalglue-b/harmony | PR-A | analyze/src/vocalglue/key_scale*, harmony_render* |
| S5 bed render | plugin-engineer | S | med | sonnet | feat/vocalglue-b/bed | PR-A | analyze/src/vocalglue/bed_render* |
| S7 tests | tester | M | med | sonnet | feat/vocalglue-b/tests | PR-A | analyze/tests/test_vocalglue_* |
| D design | visual-designer | S | low | haiku | feat/vocalglue-ui/design | main | docs/design/vocal-glue.md |
| S6 UI | ui-engineer | L | med | sonnet | feat/vocalglue-ui/window | PR-A | ui/vocal_glue/** |

Integrator: plugin-engineer (PR-B), ui-engineer (PR-C).
Single PR titles: "contracts: Vocal Glue features, proposal, harmony spec
(ADR-0312/0313)"; "analyze: vocalglue - seat a vocal and render a harmony
layer (ai.vocal_glue)"; "ui: Vocal Glue window (ai.vocal_glue)".

## 12. Risks and open questions

| Question | Recommended default |
|---|---|
| Key detection wrong | show confidence; < 0.5 requires operator confirmation; override always available |
| Modal/chromatic songs | scale = major/natural minor only in MVP; out-of-scale notes follow the lead (unison, -6 dB) |
| Shift artefacts at large intervals | voice intervals limited to +-9 st; octave-down preset uses formant preserve; ABX decides |
| Rubber Band licence | assumed GPL-compatible (already in tree); researcher confirms COPYING |
| Render time | 2 voices < 60 s on 4 min (assumption, measured by researcher); progress + cancel |
| Bed render cost | analysed region only (default 30 s around the densest vocal section), not the whole song |
| Reference vocal in a mix | HPSS isolation until the G2 ML stem is installed (personal-use NC weights allowed, labelled); region required |
| Touching other tracks | complementary cuts on at most 3 tracks, <= 3 dB, each a separate checkbox, default on |
| Ducking | default off; proposed only if masking loss > 4 dB after EQ |
| Neural voices / cloning | out; recorded in ADR-0313 |
| One stereo track or per-voice tracks | per-voice mono tracks in a folder (editable) |
| Lead file safety | never written; harmony is new files; hash test |

## 13. Done =
- [ ] contract PR merged
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done; owner ABX line in FINAL-ACCEPTANCE
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
