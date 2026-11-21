# Plan: ai.mix_space - Mix Assistant ambience: guitar/keys/drum space, richer parallel, vocal harmony bus, styles

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect, 2026-11-21
Reserved: ADR-0335 (space plan: sub-roles, new space steps, style presets, hard limits),
ADR-0336 (Claude reply ops widened to a bounded style/parameter choice; amends ADR-0332 §Mix
Assistant / ADR-0155 reply set). Protocol: none needed (see §3); if the wire must change,
the coordinator reserves the next free number after 109 (109 is #1131's).
Inventory (verified, file:line): `brain/research/2026-11-21-mix-space-inventory.md`.

Amended 2026-11-21 by `ai.agent_protocol` (ADR-0337, ADR-0338): Claude no longer only picks a style: the space planner is ssp `plan.propose(space)` and the agent may add returns, auxes and sends itself; operator buses are detected by role and reused, never duplicated.

## 0. Verified inventory: what the mix gets today

Owner question (2026-11-21): "will the mix come out raw?" Answer: not raw, but incomplete.
Today `MixPlanKind::Space` and `Parallel` (`engine/control/src/mix_planner.cpp:505-690`)
add only what the table marks "today".

| Source | Today (bus, plugin, params) | Missing | Impossible today |
|---|---|---|---|
| Kick | in "Drums Parallel" (Sonora Compressor 8:1, 5/80 ms, one send for all drums, needs >= 2 drum tracks and crest >= 10 dB) and "Drum Room" (Sonora Reverb, <= 1.2 s, under one beat) | own parallel send level (more kick in the crush), kept OUT of big reverb | sub-role: "kick" collapses to `Drums` (`mix_planner.cpp:170`) |
| Snare | same two buses as kick, same send | snare plate (pre-delay, 1.2-2.0 s), larger parallel send | per-piece send without sub-roles |
| Toms | same | toms into the big drum reverb | - |
| Overheads | same | lower send to room/parallel (already ambient) | - |
| Room mics | same as a close mic (no "room" role) | room into the parallel crush as the main source, not into the reverb | gate/duck on the big reverb (no sidechain route in the model) |
| Bass | "Bass Saturation" (Sonora Saturator, send -12 dB) | short ambience with low_cut >= 250 Hz or none at all | - |
| Rhythm guitars | nothing in Space | "Guitar Space" bus: plate/hall, pre-delay, low/high cut on the return, width | rhythm vs solo distinction (all `Guitars`) |
| Solo guitar | nothing | longer tail + synced delay | same |
| Keys | nothing | "Keys Space" bus (shared hall, low cut) | - |
| Lead vocal | "Vocal Reverb" (decay/pre-delay from the reference, size 70, low_cut 200, high_cut 9000) and "Vocal Delay" (synced note, hpf 300, lpf 6000); wet power sum <= -10 dB | ducking of the returns while the vocal sings; doubler/harmony layer | ducking (no sidechain); real-time harmonizer (no RT pitch shifter: `common/pitch/.../shifter.h` is offline only) |
| Backing / harmony | same buses as the lead (all `Vocals`) | wider/longer send than the lead; their own group | lead vs backing sub-role |
| Mix bus | nothing in Space | glue compression / saturation | - (owned by `ai.master`, see §1 borders) |
| Claude | `kReplyOps` = gain, pan, send level, bus gain (`reply_parser.h:25`) | choose among validated styles and bounded params | create a bus, insert or plugin (by design, stays impossible) |

## 1. Goal and user experience  (architect)

The owner presses Mix Assistant, scope All or Space, and the proposal now carries, per role
present: Guitar Space, Keys Space, Drum Plate (snare), Drum Big Space (hall/room, kick out),
per-piece parallel sends, Vocal Double (send to a stereo bus fed by the offline Vocal Glue
harmony/double tracks when they exist), Bass kept dry or short, all with a style chosen from
a preset list (our names: "Tight Room", "Warm Plate", "Wide Hall", "Dark Chamber",
"Slap and Echo"). Each step shows in the diff with its reason; nothing applies until the owner
accepts; one accept = one undo; A/B toggles the whole space with matched loudness (bypass of the
new returns plus gain compensation so the A/B is not "louder wins").
How much: the reference song's `SpaceMeasure` (`space_measure.h`) sets decay, pre-delay and wet
as today; without a reference, the style's defaults. Hard limits (in the planner, not the model):
per-return wet <= -10 dB under the dry source, power sum of all returns of a source <= -8 dB,
every return low_cut >= 150 Hz (>= 250 Hz for anything fed by bass or kick), bus gain in
[-12, 0] dB, no reverb on a bass track's sub (kick and bass never send to Big Space/Plate).
Honest failure: a step not planned says why in notes ("no guitar track found", "1 drum track:
no parallel"), never a silent skip.

Borders: `ai.mix_balance` owns EQ/multiband on tracks (not returns); `ai.vocal_glue` owns the
vocal's own seat sends and renders harmony offline (this plan only routes those rendered tracks);
`ai.master` and `dsp.master_adaptive_eq` own the mix bus (glue/saturation stays there - default:
no mix-bus step here); `ai.presets_agent` owns the preset library format, this plan ships its
style presets in that library.

Out of scope: real-time harmonizer plugin (see §12), sidechain ducking (needs a routing contract;
follow-up item), surround.

Acceptance: on the synthetic session (kick, snare, tom, oh L/R, room, bass, 2 rhythm gtr, solo
gtr, keys, lead vox, 2 backing) `MixPlanKind::Space` yields exactly the bus list of §7.

## 2. Design  (visual-designer)
N/A - no new screen. The Mix Assistant window (`docs/design/mix-assistant-window.md`) already
lists steps with reasons; one addition: a "Style" drop-down next to Scope (values from §1, default
"Auto" = reference or role default). ui-engineer adds it following the existing Scope control spec
(row 2 of that doc's table); spec line written by ui-engineer in the same doc.

## 3. Contracts and integrations  (architect + owner engineer)
PR 1 (contract, first, small): ADR-0335 + `engine/control/include/sonora/mix_space.h`:
- `enum class SubRole { None, Kick, Snare, Tom, Overhead, Room, LeadVocal, BackingVocal,
  RhythmGuitar, LeadGuitar }` and `sub_role_of(name)` (Role stays as is; the variant list in
  `operations.h` is untouched - no new model Operation: buses, sends and inserts already exist as
  plan steps, ADR-0252).
- `struct SpaceStyle { id, name, decay_s, predelay_ms, size, low_cut, high_cut, width, wet_db }`
  and `struct SpaceLimits` (the numbers of §1) with `validate(plan, limits)`.
- fake: a table-driven style source; contract test: limits reject an over-wet plan.
PR 1b (with ADR-0336, after PR 1): `kReplyOps` grows by `choose_space_style {bus, style_id}` and
`set_space_param {bus, param in {decay, predelay, wet, width}, value}` - values clamped by
`SpaceLimits`, ids only from the bundle; the model still cannot create a bus, insert or plugin.
Wire: the Mix Assistant `which` stays (`space`); the style goes as an optional argument of the
existing `mix.plan.propose` if ADR-0307's argument map accepts unknown-optional keys - assumption,
checked by the contract engineer; otherwise protocol bump reserved by the coordinator.
Acceptance: `ctest -L control` passes the contract test; `tools/pre-pr.sh` clean.

## 4. DAW core  (rt-engineer)
No audio-thread change: everything is plan steps (bus, send, insert) applied by the existing apply
path. Planner work in `engine/control/src/mix_space_*.cpp` (new files; `mix_planner.cpp` is 791
lines and must not grow: Space and Parallel move out of it first in a refactor-only PR).
- `mix_space_roles.cpp`: sub-roles. `mix_space_plan.cpp`: Guitar/Keys Space, Drum Plate,
  Drum Big Space, Vocal Double bus. `mix_parallel_plan.cpp`: per-piece send levels (kick/snare/room
  high, overheads low), room alone is enough (>= 1 room or >= 2 drum tracks).
- Matched-loudness A/B: reuse the existing A/B gain compensation if the Mix Assistant has one;
  default otherwise: the plan carries the summed return loudness estimate and the A/B applies its
  inverse on the main fader for B.
Acceptance: §7 tests.

## 5. Plugins, DSP, host  (dsp-engineer)
No new plugin in this item. Sonora Reverb already exposes `width`, `low_cut`, `high_cut`
(`plugins/native/reverb/src/reverb.cpp:25-38`). Style presets: JSON files in the
`ai.presets_agent` library format, our names only.
Gate-like big drum reverb: Sonora Gate as a second insert after the reverb on Big Space
(ADR-0252 chains), threshold from the return level - default on for the "Tight Room" style only.

## 6. UI  (ui-engineer)
Style drop-down (§2), notes listed under the steps, A/B button wired to the matched-loudness
compensation. Paths: the Mix Assistant window sources (per `.claude/context/ui.md`).
Acceptance: UI test drives Space with style "Wide Hall" through the fake engine and sees the steps.

## 7. Tests  (tester)
`engine/control/tests/test_mix_space_*.cpp`, label `control`; no hardware, no listening:
- full synthetic session -> exactly: Guitar Space, Keys Space, Drum Plate, Drum Big Space,
  Drums Parallel (kick/snare/room sends higher than oh), Vocal Reverb, Vocal Delay, Vocal Double
  (only when harmony/double tracks exist), Bass Saturation; no bass/kick send to any reverb.
- every return wet <= limits, low_cut >= limits, bus gain in range (property test over styles
  and references incl. absurd reference values).
- apply + undo restores the session byte-for-byte (op codec round trip), one undo entry.
- missing roles: guitar-only session, 1 drum track, no vocal -> notes name each skip; empty
  -> error string.
- Claude ops: reply with out-of-range `set_space_param` or unknown style is rejected; an attempt
  to name a plugin is rejected.
`tools/local-ci.sh --dry-run`: run by the tester when the slice exists and pasted in the PR.

## 8. QA  (tester)
Owner's session "mix crua" re-run with scope Space: diff readable, accept, A/B matched, undo.
Listening by the owner goes in `planning/FINAL-ACCEPTANCE.md` (line: "Space styles on a full band
mix, guitars/drums/vocal ambience sound intended, not washed").

## 9. Quality checks
No RT change (rt-safety-auditor checks only that no plugin process path changed). Files < 500
lines; refactor PR separate from feature. code-reviewer focus: limits enforced in the planner,
not trusted from the model; names have no brands. Docs: user guide section "Space styles".

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`, `gates-and-checks.md`, ADR-0007 DAG.

## 11. Dependencies and order
Delivery grouped by context (control planner area), three PRs:
1. PR A - refactor: Space/Parallel out of `mix_planner.cpp` (no behaviour change).
2. PR B - contract: ADR-0335 + `mix_space.h` + fake + limits test.
3. PR C - feature (single PR, MVP the owner hears): planner slices + presets + UI + ADR-0336 ops.

| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| A refactor split | refactor-engineer | M | med | sonnet | ai.mix_space/refactor | main | mix_planner*.cpp |
| B contract + limits | rt-engineer | M | high | opus | ai.mix_space/contract | A | mix_space.h, ADR-0335 |
| C1 sub-roles + Guitar/Keys Space + Drum Plate/Big Space (MVP) | rt-engineer | L | med | sonnet | ai.mix_space/space | B | mix_space_*.cpp |
| C2 per-piece parallel | rt-engineer | M | med | sonnet | ai.mix_space/parallel | B | mix_parallel_plan.cpp |
| C3 Vocal Double bus from Vocal Glue tracks | rt-engineer | M | med | sonnet | ai.mix_space/double | B | mix_space_plan.cpp |
| C4 style presets (library format) | dsp-engineer | S | low | haiku | ai.mix_space/presets | B | presets JSON |
| C5 Claude ops (ADR-0336) | rt-engineer | M | high | opus | ai.mix_space/claude | B | assistant/reply_parser* |
| C6 UI Style + matched A/B | ui-engineer | M | med | sonnet | ai.mix_space/ui | B | Mix Assistant window |
| C7 tests | tester | M | med | sonnet | ai.mix_space/tests | B | engine/control/tests |

First deliverable slice: C1 (guitar space + big drum reverb, owner hears it with the existing
vocal reverb/delay and the Vocal Glue harmony tracks routed by C3).
Integrator: integrator agent on `ai.mix_space`. Single PR title: "ai.mix_space: ambience for
guitars, keys, drums and vocal harmony in the Mix Assistant (ADR-0335/0336)".

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Real-time "Sonora Harmonizer" vs offline Vocal Glue render | Offline render now. RT formant-preserving shift + key detection is an L/high plugin (latency 20-50 ms, PDC on the vocal bus, CPU class risk, Rubber Band RT mode untested here); separate future item `dsp.harmonizer`, after measurement |
| Ducking of returns by the vocal | Not in this item: needs a sidechain routing contract; follow-up item; meanwhile pre-delay + lower wet |
| Mix-bus glue/saturation | Stays with `ai.master`; not planned here |
| Style argument fits ADR-0307 wire without a bump | Assumed yes; contract engineer verifies; else coordinator reserves the protocol number after 109 |
| Sub-role naming misses | Fall back to the plain Role behaviour of today and add a note |
| Unverified: Sonora Gate after Reverb gives a clean gated tail | dsp-engineer checks by offline render test (envelope falls >= 30 dB within 50 ms after the gate closes) |
| Unverified: CPU of 4-6 reverb instances on 100 tracks session | researcher measures Sonora Reverb CPU per instance at 48 kHz/128 frames; limit returns to 6 by default |

## 13. Done =
- [ ] contract PR merged
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
