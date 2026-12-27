# Plan: native-finishers-v2 - retire AS Finisher and AS Track Finisher; AS Tonal Trim becomes the tone finisher

Status: draft   (approved only by architect sign-off, below)
Written by: dsp-engineer (study and plan only, asked by the coordinator)   Dispatched by: lead   Architect sign-off: pending
Every section is filled or says `N/A - <reason>`.

Owner, 2026-12-27: "AS Finisher and AS Track Finisher are both bad, they need
to be rethought", then, the same day: "I believe Tonal Trim replaces the
finisher... in my view the finishers are terrible." The coordinator's default
follows the owner: **both finishers leave the lists, old sessions still load
and sound the same, and AS Tonal Trim absorbs what is worth keeping.** This
plan builds no new finisher.

Nothing in this plan was built or measured by its author. Every figure quoted
is from `planning/reviews/2026-12-27-usability-eq-assist.md`,
`planning/reviews/2026-12-27-audit-plugins.md` (rows 6, 7),
`planning/reviews/role-rack-acceptance.md` or ADR-0385, and is named as such.
Every acceptance number below is a target, unmeasured.

Related plans, not redone here:
- `native-mastering-v2.md`: the mix-level finishing role is that console.
- `tonaltrim.learn_offline.md` (approved, on branch `plan/tonaltrim-learn-offline`;
  ADR-0386, protocol 130): Learn from the whole track offline, then hold.
- `native-dynamics-tube-eq-review.md`: de-esser, gate, compressors.
- `finisher.role_rack.md` and `.11h.md`: superseded for the plugin side by
  this plan (section 12); their tools and research stay.

## 0. Why (the evidence, quoted)

| Finding | Source |
|---|---|
| AS Finisher on the real rough mix moves no band by more than 1.5 dB and the level by 0.01 dB; Amount 0 still moves bands 0.8 dB; Modern with Role None is bit-identical to Classic; 43 parameters, about half on the panel; `open`, `ceiling`, `dynamics`, `ceiling_dbtp` measured dead | usability review; audit row 6 |
| AS Track Finisher default is profile "Vocal" on any track: kick +5.5 dB at 0.5-1 kHz and peak to +2.1 dBFS; bass +9.3 and guitar +10.2 dB at 8-16 kHz with Range reading 4 dB | usability review |
| Roles overshoot with Level match on: snare +5.3 dB RMS and peak +7.0 dBFS; kick -2.3 dB at 20-60 Hz and +5.3 dB at 8-16 kHz; toms -8.5 dB at 20-60 Hz; Role is not on the faceplate; `body` dead in every role tried | usability review; audit row 7 |
| The role rack built from them did not reach the hand mix in two rounds: LUFS, crest, correlation, side/mid and 35 of 58 spectrum bands out of tolerance; many Learn values on the +-6 dB rail | `role-rack-acceptance.md` |
| Their tone targets are 8-point curves and a 24-band decider; the owner asked for more than 1000 points on a guitar and 5000 or more on a mix, as a fixed matching filter | memory note 2026-12-24 |
| Tonal Trim Match already does that: 598-point grid, one 8192-tap linear-phase FIR, exact latency 4096; a known EQ of -5.2 / +5.1 dB came back as -4.2 / +6.4 dB after learning; a 5103-point mix grid is declared | ADR-0385; usability review |

## 1. Goal and user experience  (architect)

**AS Finisher: retired.** Not listed for a new insert. Its role on the
Master is `native-mastering-v2`. Nothing of its code moves anywhere in this
plan; the two ideas worth keeping (Dense's low-end lift, a ceiling) are
already stages 5 and 13 of that console.

**AS Track Finisher: retired.** Not listed for a new insert. Its tone half
becomes AS Tonal Trim with a visible Role. Its dynamics half is not rebuilt
(section 1.2).

**AS Tonal Trim: the tone finisher**, for a track, a bus or a mix. The
one-minute workflow:

1. Insert it. **Role** is the first control and already shows what was
   detected from the track's name ("Role: Snare (from the track name)"); one
   click changes it. With nothing learned the plugin is flat: the audio is the
   input delayed by the declared latency.
2. **Reference**: one box. Drop a recording, pick a track of the session, or
   pick one of our role targets. The box says what it holds and what band it
   covers.
3. Press **Learn**. The whole track is measured offline in seconds
   (`tonaltrim.learn_offline`); a progress bar, then "Learned 3:42 of audio".
   The filter is then fixed: the same from second zero, after a reload, in a
   bounce.
4. The graph shows three curves: the track, the reference, the correction.
   **Amount** scales the correction, **Range** bounds it. Up to eight nodes can
   be dragged on the correction to edit it by hand.
5. **Before/After** at matched loudness, and **Delta** (only what the plugin
   changes). The level does not move when the plugin is switched in.

### 1.1 Role (appended parameter `role`; `match_band` stays for old states and leaves the panel)

A role is data: a match band, a smoothing, a default range and a tonal guard.
It chooses nothing the user cannot see.

| Role | Band | Smoothing (independent points) | Default range | Why |
|---|---|---|---|---|
| None | 80 Hz - 6 kHz (today's grid) | max(1/48 oct, 20 Hz) | 6 dB | today's behaviour |
| Guitar | 80 Hz - 6 kHz, 598 points | max(1/48 oct, 20 Hz), about 165 | 6 dB | ADR-0385, unchanged |
| Bass | 30 Hz - 5 kHz | 1/3 oct under 250 Hz, 1/24 oct above | 6 dB | under 250 Hz a narrower point reads the notes played, not the timbre |
| Kick | 30 Hz - 12 kHz | 1/6 oct under 200 Hz, 1/24 oct above | 6 dB | a broad curve keeps the linear-phase pre-ring of a hit small; no boost under 35 Hz |
| Snare | 80 Hz - 14 kHz | 1/6 oct under 300 Hz, 1/24 oct above | 6 dB | as kick |
| Toms, Overheads | 60 Hz - 16 kHz | 1/12 oct | 4 dB | bleed dominates the long-term spectrum |
| Vocal | 100 Hz - 12 kHz | 1/6 oct | 4 dB | a narrower match copies the other singer's formants |
| Keys | 40 Hz - 14 kHz | 1/12 oct | 4 dB | |
| Mix / bus | 20 Hz - 20 kHz, 5103 points (`kMixMatchGrid`) | about 1/24 oct | 6 dB | owner: 5000 or more on a mix; in work on `feat/tonaltrim-mix-grid` |

Detection: the role comes from the track's name through the alias table that
already exists (`plugins/native/finisher/data/roles_default.json`, copied into
Tonal Trim's data so the retired plugin shares nothing). No audio
classifier. No match means None. The detected role is written as an ordinary
parameter in the same undo step as the insert and shown with its origin.

### 1.2 What is lost, and where it goes

Tonal Trim is a tone tool. These leave with the finishers and are **not**
rebuilt inside it:

| Lost | Goes to |
|---|---|
| Track dynamics: Classic's gentle compressor; Modern's Glue and the parallel paths (body, bite, smash, space) | The ordinary dynamics plugins after their review: gate, AS Compressor / AS-1176 / AS-2A, AS De-esser, AS Transient. Per role, the role chain of item 7 inserts them, visible, each editable. This is the one real loss for a user who wanted "one insert per track": it becomes a short visible chain. |
| Loudness stage (a hard clipper), true-peak ceiling, Air, high cut, note bells, Tilt, mono-below and band width | `native-mastering-v2` stages 3, 5, 11, 12, 13; on a track, AS EQ, AS Bass Mono, AS Imager |
| Low cut on by default | AS EQ's high-pass in the role chain. Tonal Trim fades to 0 dB outside its band; it never cuts. |
| Six-band `learn_*` and the "recording taste" layer | Replaced by the measured point-by-point match |
| Role level re mix (the rack's balance) | Never was in the plugin's audio; stays in `tools/rack-*` (role_rack 11f) |
| The 13 Track and 6 Master profiles (8-point curves) | Dropped. Hand-written guesses (memory note). Replaced by a reference, or by a role target of section 5.4. |

### 1.3 Old sessions sound the same

- `plugins/native/finisher` and `finisher_track` are not edited: ids, URIs,
  state versions, Classic and Modern DSP, profile data, goldens and tests all
  stay and keep running in CI. They stay installed; only the list of plugins
  offered for a new insert leaves them out. A session that has them opens,
  plays and shows their editor as today.
- The protected session of role_rack section 00 uses AS Track Finisher on two
  riff tracks: covered by the existing `native_finisher_classic_golden` and
  `native_finisher_state_migration`.
- They link Tonal Trim's adaptive core (`sonora_native_tonaltrim_core`).
  Every Tonal Trim slice here keeps the adaptive goldens and the finisher
  goldens bit-identical; that is a gate on each PR.
- Tonal Trim itself: parameters are only appended. A state saved before this
  plan loads with `role` = None, the level-neutral Match off, and its stored
  `match_band` honoured (`absent_value`), so the owner's guitar tracks with
  the dev build keep their sound and their level. New inserts get the new
  defaults.

Out of scope: any new finisher plugin; dynamics inside Tonal Trim; an audio
classifier for the role; fitting to, nulling against or training on another
product's output (ADR-0004, ADR-0011 section 5); shipped targets made from
commercial recordings.

Acceptance: section 7.

## 2. Design  (visual-designer)

One spec, `brain/specs/faceplates/tonaltrim.md` (revision): top row Role,
Reference box, Learn / Clear with progress and the readout; the graph (track,
reference, correction, the eight nodes, the band's edges shaded); bottom row
Amount, Range, Before/After, Delta, in and out level and an over lamp. The
Adaptive mode keeps its own page behind a Mode switch. Must fit 1280x720
(#1390). Own names, no brand. The retired editors are not redrawn.

## 3. Contracts and integrations  (architect + owner engineer)

One ADR (number reserved by the coordinator; 0386 belongs to
`tonaltrim.learn_offline`): "AS Finisher and AS Track Finisher retired; AS
Tonal Trim is the tone finisher; roles as data". It amends ADR-0356 (frozen,
unlisted) and ADR-0385 (role, level-neutral, reference coverage, edit nodes).

1. **Unlisted plugin.** A flag on the native descriptor / manifest, "not
   offered for a new insert", honoured by the insert browser, by the mix
   assistant and by `tools/build-rack-session.py`; resolving by id is
   unchanged. UNVERIFIED: no such flag was found in
   `plugins/native/sdk/include` (grep for hidden / unlisted / deprecated);
   only CMake's `EXPERIMENTAL` (not installed) exists, which must NOT be used:
   it would break old sessions. Owner of the flag: plugin-engineer.
2. **Tonal Trim parameters, appended** (ids never move; protocol unchanged):
   `role` (choice, default None, `absent_value` None), `match_level`
   (toggle: level-neutral Match; default on, `absent_value` off),
   `delta` (toggle, not saved as on), eight nodes `edit1_hz`, `edit1_db`,
   `edit1_q` .. `edit8_*` (default 0 dB). `match` (Level match, Adaptive)
   default becomes on with `absent_value` = its old default. State version
   bumped once.
3. **Learned state**: the `grid_id` of `tonaltrim.learn_offline` already
   refuses a measurement made on another grid; a role change therefore reads
   "learn again", never a silent wrong curve.
4. **Reference from a track of the session**: an amendment asked of the owner
   of `plugin.learn` (rt-engineer): an optional `source` track whose
   measurement is stored as the insert's target. No live sidechain.
   UNVERIFIED whether the native SDK has a sidechain input; this route needs
   none.
5. **Reference from a recording** (WAV, MP3): analysed on a control thread,
   stored in the plugin state (owner decision 2026-12-24). In work on
   `fix/audit-dehum-finisher-limiter-tonaltrim`; this plan takes it as is.

Acceptance: contract PR builds; a test loads a pre-plan Tonal Trim state and
every old parameter and the output are unchanged; `tools/pre-pr.sh` clean.

## 4. DAW core  (rt-engineer)

Only the `source` option of `plugin.learn` (section 3.4), on the control
side, inside the `tonaltrim.learn_offline` job. Nothing in
`Session::process()`. Acceptance: `ctest -L control` for the job with fake
hosts, the stored target equals the measurement of the source track's audio.

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)

`plugins/native/tonaltrim`, neutral C++17; everything sized in `prepare`,
`process` paths `noexcept SONORA_RT`. After `tonaltrim.learn_offline` the
live Match path is two partitioned convolutions of one fixed FIR; nothing
below adds analysis to the audio thread.

### 5.1 Fixes from the audit (all measured there, all open)

| Fault | Fix |
|---|---|
| Adaptive drops the level 2.2 dB on a guitar, 1.7 on a bass, 0.8 on the mix (Level match off by default) | Level match on for a new insert |
| Match raises the level 3.4 to 4.8 dB | `match_level`: the designed curve is offset so that the K-weighted loudness of the learned measurement is the same before and after the curve; computed once at design time from the stored measurement, not a running gain |
| A guitar-band file with Match band = Mix cuts 8 to 12 dB everywhere | The reference carries its covered band. Match acts only where the reference and the role's band overlap, fades to 0 dB outside (the existing half-octave fade), and holds a notice: "Reference covers 80 Hz - 6 kHz; matching only there." Under one octave of overlap: refused, flat, held notice. |
| Target File with no file, file with Target on Neutral: 0.0 dB, silently | Role and Reference replace `target` on the panel; an empty Reference reads "Choose a reference", Match stays flat |
| Nothing says "learning" | The Learn bar and readout of `tonaltrim.learn_offline` |
| Reference must be a JSON made by a script | Section 3.5 and 3.4 |
| Adaptive costs about 10 times AS EQ (one run, loaded machine, relative only) | Bench it (5.5); eco if over class |

A held notice is the editor's held line, not the 2.5 s status line.

### 5.2 Roles
`MatchGridSpec` per role (section 1.1 table) in a new `match_roles.h`; the
smoothing becomes a two-segment spec (octave fraction below and above a
corner). The FIR stays 8192 taps at 44.1/48 kHz for every role, so the
declared latency (4096, scaled with the rate) never depends on the role and a
role change needs no re-activation. UNVERIFIED: 8192 taps resolve 5.9 Hz,
enough for 1/3 octave at 30 Hz (7 Hz wide); the Mix grid's FIR length is
decided on `feat/tonaltrim-mix-grid`, and if it is longer it is a quality the
plugin is prepared with, as today's `mode`.

Kick, snare: the correction under 35 Hz is cut-only (ADR-0356 section 9's
intent, kept). Pre-ring is measured, not assumed (section 7).

### 5.3 Edit nodes, Delta, Before/After
Eight bells added in dB to the designed curve before the FIR is built, on
the control thread, through the existing sliced designer and kernel crossfade
(no click, no allocation). Delta = output minus the input delayed by the
declared latency. Before/After uses the existing `ab_comp`.

### 5.4 Role targets that ship
Default: **none ship in the first release**; the Reference is the user's own
recording or track. A later item adds role targets measured on the grid from
material we own or have licensed, each with a card in `brain/models/` after
the researcher clears provenance (ADR-0011 section 4.6). Candidate source:
the finished role stems of the owner's own hand-made mix
(`brain/research/2026-12-20-role-profiles-from-the-mix.json`), which is one
song and one kit and must be labelled so.

### 5.5 CPU and shipping
Tonal Trim is EXPERIMENTAL (not installed). It ships when
`sonora-dsp-measure` shows each mode inside its ADR-0011 section 3.5 class on
a named machine; a mode over its class ships only with an eco that meets it.
Until then the finishers stay listed (section 11, order).

## 6. UI  (ui-engineer)

`ui/qt/qml/TrimPanel.qml` and small view-models beside `trim_view.cpp` (not
grown): Role selector with its origin text; Reference box (file, track of the
session, role target); the three curves and draggable nodes; Amount, Range,
Before/After, Delta, over lamp. Role detection at insert: the insert path
reads the track name, looks the alias up and sets `role` in the same undo
step. The insert browser honours the unlisted flag. Acceptance: UI micro
build; a view-model test with the fake engine: a track named "Caixa" gets
Role Snare shown with its origin; an empty Reference shows the prompt; a
narrow reference shows the held notice.

## 7. Tests  (tester)

No wall-clock waits. Names `native_tonaltrim_*`, reachable from
`sonora_portable`, `SONORA_DSP_QUICK=1` under 60 s. Each is run once against
the old code and must fail there.

Retirement:
- `native_finisher_*` and `finisher_track` suites and goldens: unchanged and
  green on every PR of this plan.
- The plugin list offered for a new insert has neither finisher; a session
  fixture that holds both opens, and resolves and renders them.

Tonal Trim, generated signals (CI):
- Flat start: nothing learned, any role: output nulls against the input
  delayed by the reported latency to -100 dB or better.
- Latency: measured equals reported, every role, 44.1 / 48 / 96 kHz.
- Level-neutral: after Learn, integrated loudness in to out within 0.5 LU for
  every role, on pink noise and on a harmonic source; Amount 0 nulls to
  -90 dB.
- Range: no 1/3-octave band moves more than Range plus 0.5 dB.
- Match: reference = the source through a known EQ inside the range; the
  smoothed in-band error to the reference after Learn is 1.5 dB RMS or less
  and at most half the error in bypass.
- Coverage: a reference covering 80 Hz - 6 kHz under role Mix changes nothing
  outside it by more than 0.5 dB and overall level by no more than 0.5 LU
  (the audit measured -6.0 dB); under one octave of overlap it is refused and
  flat.
- Notes not copied (exists for Guitar): extended to Bass (a 41 Hz series
  under a flat reference stays within +-1.5 dB under 250 Hz) and Vocal.
- Edit nodes: a +3 dB node reads +3.0 +-0.3 dB at its centre; a node change
  while playing makes no step above the signal's own slew (zipper).
- Old state: a pre-plan state loads with every parameter and the rendered
  output unchanged; adaptive goldens bit-identical.
- Determinism: reload and offline render equal playback, sample for sample.
- Non-finite input, denormals, RTSan on `process`: as the existing suites.

Per role, on copies of the stems in `/mnt/dados/sonora-test-stems/uofend`
(local run by the tester, not CI; the reference per role is the finished stem
of the owner's hand-made mix, render of role_rack section 0b). "Tone" is
Tonal Trim alone; "chain" adds the role chain of item 7.

| Role | Tone (Tonal Trim, Amount 100) | Chain (dynamics plugins) | Baseline it must beat |
|---|---|---|---|
| Kick | six-band tone within 1.5 dB of the reference where the correction is inside Range; 40-100 Hz not lowered by more than 0.5 dB unless the reference is; energy in the 20 ms before a hit at least 40 dB under the hit's peak | gate: bleed between hits down 12 dB or more, the hit's first 5 ms within 0.5 dB; sample peak never over -0.1 dBFS | Track Finisher: -2.3 dB at 20-60 Hz, peak +2.1 dBFS |
| Snare | as kick, 80 Hz - 14 kHz | crest (400 ms) toward 17.0 within 1.5 dB (raw 24.3); peak never over -0.1 dBFS | Track Finisher: peak +7.0 dBFS, +5.3 dB RMS |
| Bass | six-band tone within 1.5 dB; 8-16 kHz raised by no more than 1 dB | LRA toward 2.5 within 1.0 LU (raw 5.8) | Track Finisher: +10.2 dB at 1-2 kHz, +9.3 dB at 8-16 kHz |
| Guitar | ADR-0385's own measure on the owner's session, 150-190 s: error to the reference 1.5 dB or less (bypass 2.39, amendment 1 3.70); 8-16 kHz raised by no more than 1 dB | LRA within 1.0 LU of the reference's | Track Finisher: +10.2 dB at 8-16 kHz |
| Vocal | 2-6 kHz and 6-16 kHz within 1.5 dB of the reference inside Range 4 dB; no correction narrower than 1/6 octave | LRA toward 10.0 within 1.5 LU (raw 15.5); the reviewed de-esser: esses down 4 dB or more, vowels within 0.5 dB | none measured |

Every role: loudness in to out of Tonal Trim within 0.5 LU. The report gives
each figure before and after, the machine and the settings; a figure outside
its bound is reported as outside, never rounded in.

## 8. QA  (tester)

(1) Insert on a track named for each role: Role shown, flat until Learn.
(2) Drop a recording as Reference, Learn, Before/After: no level jump.
(3) Wrong-band reference: the held notice, no broadband cut. (4) Edit a node,
undo, redo. (5) Save, reopen: same tone from second zero; bounce equals
playback. (6) Open the protected session and the rack session: both finishers
load, play and null against a render by the previous build. (7) The insert
browser lists neither finisher. (8) Owner listening on the two riff tracks
with Tonal Trim in place of AS Track Finisher, recorded separately; his word
is final.

## 9. Quality checks

rt-safety-auditor on every diff that changes what Tonal Trim's `process`
reaches (edit nodes install, Delta); code-reviewer on all; ASan and RTSan
through the micro build; CPU class per mode and role reported with machine
and settings; latency per rate reported; files under about 500 lines
(`processor.cpp` is at the limit: new work goes in new files).

## 10. Code standards

`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`, `build-lock-and-machine.md`, `branches-and-prs.md`,
`design-faceplates.md`. No refactor of the retired plugins in any PR here.

## 11. Dependencies and order

Order: `tonaltrim.learn_offline` and the two fix branches land first (they
are not this plan). Then, each item its own PR on base `main`:

1. `native-finishers-v2.contract` - the ADR, the unlisted flag (with a fake
   list and a test), the appended Tonal Trim parameters and state version.
2. `.trim-fixes` - section 5.1.
3. `.trim-role` - roles, detection, panel.
4. `.trim-edit` - nodes, Delta, the three curves.
5. `.trim-ship` - bench, class, eco if needed, EXPERIMENTAL removed, help.
6. `.retire` - both finishers unlisted, help and site pages say "retired, see
   AS Tonal Trim / AS Mastering". **Only after item 5**, so a user is never
   left with neither.
7. `.role-chain` - `tools/build-rack-session.py` and the rack solvers place
   Tonal Trim plus the reviewed dynamics plugins per role instead of AS Track
   Finisher; the per-role acceptance run of section 7. Waits on
   `native-dynamics-tube-eq-review`.
8. `.role-targets` - section 5.4, after the researcher's clearance.

| Slice | Agent | Difficulty (S/M/L) | Risk (low/med/high) | Tier (haiku/sonnet/opus) | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| C1 ADR, Tonal Trim parameters appended, state version, old-state test | dsp-engineer | M | med | sonnet | `feat/fin2-contract` | `origin/main` | `brain/decisions/ADR-*`, `plugins/native/tonaltrim` |
| C2 unlisted flag in the descriptor and manifest, fake list, test | plugin-engineer | S | high | opus | `feat/fin2-contract-sdk` | `origin/main` | `plugins/native/sdk`, `plugins/native/format`, `plugins/host` |
| F1 level-neutral Match, Level match default, coverage fade and refusal, states | dsp-engineer | M | med | sonnet | `feat/fin2-trim-fixes` | contract | `tonaltrim/src/match_*`, tests |
| F2 held notices and reference state on the panel | ui-engineer | S | med | sonnet | `feat/fin2-trim-fixes-ui` | contract | `ui/qt/qml/TrimPanel.qml`, view-model |
| R1 role grids, two-segment smoothing, sub guard, alias data | dsp-engineer | M | med | sonnet | `feat/fin2-role-dsp` | `.trim-fixes` | `tonaltrim/include/.../match_roles.h`, `data/`, tests |
| R2 `source` track for `plugin.learn` | rt-engineer | S | high | opus | `feat/fin2-role-learn` | `tonaltrim.learn_offline` merged | `engine/control`, `contracts/api` |
| R3 faceplate spec | visual-designer | S | low | haiku | `feat/fin2-role-design` | contract | `brain/specs/faceplates/` |
| R4 Role selector, detection at insert, Reference box | ui-engineer | M | med | sonnet | `feat/fin2-role-ui` | contract | `ui/qt` |
| E1 edit nodes into the designer, Delta | dsp-engineer | M | med | sonnet | `feat/fin2-edit-dsp` | `.trim-role` | `tonaltrim/src/match_edit.*`, tests |
| E2 three curves, draggable nodes | ui-engineer | M | med | sonnet | `feat/fin2-edit-ui` | `.trim-role` | `ui/qt` |
| S1 bench per mode and role, eco, EXPERIMENTAL removed, help | dsp-engineer | M | med | sonnet | `feat/fin2-ship` | `.trim-edit` | `tonaltrim/`, `docs/plugins/help` |
| X1 both finishers unlisted, help and site text, session fixture test | plugin-engineer | S | med | sonnet | `feat/fin2-retire` | `.trim-ship` | finisher and finisher_track descriptors (flag only), `docs/`, `site/` |
| K1 rack tools to Tonal Trim plus dynamics plugins | dsp-engineer | L | low | sonnet | `feat/fin2-role-chain` | the dynamics review merged | `tools/build-rack-session.py`, `tools/rack-*`, `plugins/analyze` |
| K2 per-role acceptance run and report | tester | M | low | sonnet | none (not a PR) | K1 | `planning/reviews/` |
| G1 role targets, cards | researcher + dsp-engineer | M | low | sonnet | `feat/fin2-role-targets` | `.trim-ship` | `brain/models/`, `tonaltrim/data` |

No XL slice. Integrator: one per item with more than one slice, named by the lead.
Single PR title (per item): "Finishers v2: <contract | Tonal Trim fixes | roles | edit | ship | retire | role chain | role targets>".

## 12. Risks and open questions

| Question | Recommended default |
|---|---|
| Does AS Finisher survive beside the mastering console? | No. Unlisted; frozen; old sessions load. |
| Does AS Track Finisher survive? | No. Unlisted; frozen. Tonal Trim with a Role is its tone half. |
| Dynamics per role are lost from the single insert | Accepted: a short visible chain of ordinary plugins (item 7), each editable, in line with ADR-0011 section 4.1. If the owner wants one insert again, a "role strip" that hosts those plugins is a new plan after the dynamics review, not this one. |
| The goal "raw backup plus only Role Finisher plugins" (2026-12-20) | Restated as "raw backup plus role chains of ordinary AS plugins"; the hand mix stays the reference; the tools and research of `finisher.role_rack` stay, its plugin sections (Modern roles, paths, 11d-11h stages) get no more work. |
| Unlist before Tonal Trim is installed? | No: item 6 waits for item 5. |
| The rack session and the protected session use the finishers | They keep loading. Item 7 moves only newly built rack sessions. |
| Guitar grid: 598 points, the owner said "more than 1000" | Keep ADR-0385 (the owner delegated the resolution; about 165 independent points). The panel states points and smoothing. Raising the grid to 1/192 octave (1196 points) adds no information; do it only if the owner asks. |
| Linear phase on drums (pre-ring) against minimum phase (changes the phase between two mics of one drum) | Linear phase, broad smoothing in the lows, pre-ring measured (section 7). A minimum-phase option padded to the same latency is a follow-up if the measure fails. |
| Role detection wrong | It is shown with its origin and is one click to change; no match is None. |
| Role targets from the owner's references (commercial records) | Loaded locally by the user as a Reference; never shipped. Shipped targets only from cleared material (5.4). |
| Tonal Trim Adaptive over its CPU class | Unmeasured. Eco, or Adaptive stays out of the installed bundle's default page until it meets the class. |
| Level-neutral Match changes the level of the owner's present Match tracks | No: old states load with it off. |
| Vocal Balance, also judged for merge in the same review | Out of this plan. |
| ADR number | Reserved by the coordinator at launch. |

## 13. Done =
- [ ] contract PR merged (ADR, unlisted flag, appended parameters, old-state test)
- [ ] `tonaltrim.learn_offline` merged (dependency)
- [ ] items 2-5 merged; Tonal Trim installed, inside its CPU class, figures in the PR
- [ ] item 6 merged: neither finisher offered for a new insert; finisher suites and goldens unchanged and green
- [ ] tests of section 7 pass (commands and output in each PR)
- [ ] item 7: per-role acceptance report written (each figure in or out)
- [ ] QA scenarios of section 8 done; owner listening recorded separately
- [ ] `tools/pre-pr.sh` clean; no file past about 500 lines
