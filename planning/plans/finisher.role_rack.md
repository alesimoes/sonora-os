# Plan: finisher.role_rack - AS Role Finisher: the mix's per-role bus know-how as one plug-in per strip

Status: draft
Written by: architect (2026-12-20)   Dispatched by: lead   Architect sign-off: pending (draft; approve after the coordinator confirms ADR-0384)

Owner order (2026-12-20, pt-BR, paraphrased): every bus split and every
treatment the finished song used (sub, compression, reverb, parallel paths
per guitar, snare, drums, vocals) should be a plug-in, so a new song's raw
snare or base guitar gets the finished sound at once. "That should be the
finisher."

Inputs:
- `brain/research/2026-12-20-uofend-mix-architecture.md` (ground truth: routing,
  every insert and parameter, sends).
- `brain/research/2026-12-20-role-profiles-from-the-mix.md` (researcher, lands
  later: per-role spectral delta, level re mix, crest, width). This plan does
  not depend on its numbers; they fill the `adapt` targets of section 3 and
  the tolerances of section 7. Until it lands, targets are measured by slice
  S2 itself from the same renders.
- `brain/research/2026-12-20-bass-level-in-metal-mixes.md` (context for the
  bass and kick level targets).
- ADR-0356 / `planning/plans/finisher.profiles_pro.md` (AS Finisher, AS Track
  Finisher), ADR-0011 (CPU class, eco mode 3.5, latency on non-RT
  reconfiguration only, naming), ADR-0382 (AS Bass Mono), ADR-0383 (AS Stereo
  Lock), ADR-0007 (module DAG, ctest labels), ADR-0061 (micro build gate).

## 1. Goal and user experience  (architect)

The user drops **AS Role Finisher** on a raw strip (track or bus), picks the
role (Snare, Kick, Toms, Hats, Overheads, Drum Bus, Bass, Guitar Base,
Guitar Double, Guitar Lead, Guitar Clean, Vocal Lead, Vocal Texture, Vocal
Backs, Keys, Mix Bus), presses **Learn** while the song plays (or on a
selected region, offline), and hears the finished role: the same parallel
paths the hand mix built with buses (body / presence / sub / punch / grit /
smash / verb), already balanced, with a handful of macros (Amount, Body,
Bite, Smash, Space, Width, Output) and level match on by default.

Flows:
1. Insert -> role chosen -> sound is the recipe as made for this song
   ("as mixed"), level-matched.
2. Learn (8-30 s of material, non-RT) -> the recipe's broad EQ, input gain,
   thresholds and gate are biased toward the role target from the raw
   track's measurement (spectral shape, level, crest, width). The result is
   shown as a short "what I moved" list (like the Mix Assistant's applied
   report).
3. Macros trim the result; every macro is automatable; role is not.
4. Space: each role has an internal short space only where the hand mix had
   one on the strip's own path (snare verb, drum smash verb, solo echo);
   the shared room ("Sala") is a **send**, never internal (see A.4).
5. Session level, optional (second feature, PR3): **Mix Template** builds the
   shared room return, puts one Role Finisher per strip by name/group
   heuristics, sets the sends and the Mix Bus role on Main, as ONE undo
   step through the Mix Assistant apply path.

Out of scope: copying any proprietary preset or any artist's or brand's
settings; reproducing the song's automation (performance, not recipe); the
song's narrow resonance notches (Q 16-18, -10..-21 dB on Voz, Guit, Gtr
Sub...) as fixed values: they belong to those recordings; the Learn stage
finds the new track's own resonances or leaves them alone. Stem separation;
mastering (AS Finisher keeps that job).

Acceptance: section 7/8 measurements; nothing is called "perfect" or "done
as the owner's sound" until the owner has listened (section 8, E3).

### A. Architecture decision (ADR-0384, travels with the contract PR)

Options weighed (cost later, not elegance):

1. **One native plug-in, role-selected, data-defined recipe graph**
   (recommended core). A recipe is data: parallel paths, each a chain of
   existing native processors (EQ, Compressor, FET, Opto, Saturator, Neural
   Tube, Tube, Transient, Gate, Multiband, Bass Mono, Stereo Lock, Utility,
   Reverb, Echo, De-esser, Limiter, Clip, Tape), path levels, macro
   bindings, adaptation targets. The rack instantiates the existing
   `sonora::native::*` processors (each is already a static library behind
   the SDK `Processor` interface) at `prepare()`; nothing is reimplemented.
   + Works on one strip, in any host (VST3/LV2), saves with the strip,
     survives copy/paste between sessions; one PDC number per instance.
   + Reuses tested kernels; the new code is the graph runner and the data.
   - A strip sees only itself: no shared room, no summing of a stereo pair
     before processing unless placed on the bus.
2. **Session-level Mix Template only** (builds the buses, sends and
   inserts in the session). + Exactly reproduces the hand topology.
   - Not a plug-in (owner asked for a plug-in on a raw snare); does not
     travel to other hosts; 20 buses per song is the clutter the owner
     wants to remove; every new song re-tunes 169 inserts by hand.
3. **Hybrid** (recommended): option 1 is the product; option 2 is a thin
   session macro on top that only places Role Finishers, the shared room
   return and its sends, and the Mix Bus role. **Chosen: 3, delivered as
   option 1 first (PR2), template second (PR3).**

Rejected also: ten separate plug-ins (one per role). Ten ids/UIDs/URIs,
ten packaging entries, ten faceplates to keep in step, and a role change
means a plug-in swap that loses state. One plug-in with a non-automatable
role selector and factory presets named per role ("Snare", "Guitar Base")
gives the same browser experience. Rejected: folding the roles into AS
Track Finisher's profiles: Track Finisher is one serial chain with a
spectral target (ADR-0356); parallel paths, saturation and internal spaces
would turn its contract into this one and break its sessions' sound.
Rejected: putting the song's Main chain into AS Finisher (Master) as a
profile: ADR-0356 section 9 fixes the master as "rumble and headroom, never
polish", and this chain is polish (42.5 Hz +8.3 dB, tape, bus compressor,
stereo lock, clip into limiter). It becomes the `mix_bus` role of the rack.

A.1 Adapting vs reproducing. The values were tuned to these recordings.
The recipe therefore holds two kinds of parameter: **fixed** (topology,
ratios, attack/release, saturation drive, path EQ crossovers, verb
character) and **relative** (EQ broad gains, input gain, compressor and
gate thresholds, path send levels), each relative one written against a
measured reference of the original raw track (e.g. threshold = raw RMS
-6 dB, not -32 dBFS). With Learn off, relative values resolve against the
reference measurement stored in the recipe, so the original stems give the
hand mix ("as mixed" mode, the reproduction test). Learn measures the new
track and resolves them against it, plus a bounded tonal bias (max +-6 dB
per broad band, Q <= 1.5, same analysis as Tonal Trim / Tone Match). The
bias never adds narrow notches.

A.2 Real-time. Graph built and every sub-processor prepared in `prepare()`
(non-RT); fixed path count, fixed scratch buffers sized to `max_frames`;
`process()` runs paths in order, sums with smoothed levels, no alloc, lock,
throw, log, file. Macro and Learn results reach the audio thread as a
precomputed parameter set through a preallocated double buffer with an
atomic index (the SDK's existing param event path for automatable macros).
Learn analysis runs on the host's non-RT side (editor/worker), never in
`process()`. A recipe that fails validation fails `prepare()` (loud: the
host shows the plug-in as failed) - never a silent pass-through while
recording. Recording is pre-insert (ADR-0011), so a failed rack cannot lose
a take.

A.3 Latency / PDC. Each path's latency is the sum of its chain's
`latency()`; the rack delays shorter paths to the longest (delay lines
allocated in `prepare()`) and reports the maximum. Role change and eco
toggle are non-RT reconfigurations (ADR-0011: latency changes only there).
Linear-phase Multiband (`phase: 1` in Baixo Sub / Gtr Presence) and
limiter lookahead are the known contributors; the bench reports per-role
latency (unverified until S1 measures; target <= 10 ms at 48 kHz per role).

A.4 Shared space. The room ("Sala", AS Reverb mix 100, decay 1.2, size 55,
predelay 22, low cut 220, high cut 7500) was fed by 15 strips. Inside each
plug-in it would cost 15 reverbs and lose the common space. It stays a
**shared return**: the recipe carries `shared_send {bus: "room", level_db}`
as metadata; the Mix Template (PR3) creates the return and the send; on
its own the plug-in shows "room send suggested: -16 dB" and does nothing.
Internal spaces stay where the hand mix had a dedicated path: Caixa Verb,
Bateria Smash verb, Gtr Presence verb, echoes on Voz/Solo.

A.5 Stereo and multi-strip roles. A plug-in processes the channels it is
given. Roles whose hand processing ran on a summed bus (Guit bus over the
Rif L/R doubles, Vozes bus over the vocals, Bateria over the kit, Baixo
over BaixoL) are split in two: a **per-strip role** and a **bus role**
(Guitar Double + Guitar Bus, Vocal Lead + Vocal Bus, kit pieces + Drum Bus,
Bass covers both since the bass is one track). Bass Mono and Stereo Lock
work on stereo input; on a mono strip they are skipped (validated per
recipe: `requires_stereo` stages).

A.6 CPU class and eco (ADR-0011 3.5). The heaviest roles (Snare: 9-12
stages incl. reverb and limiter; Guitar Base: 5 paths incl. Neural Tube,
Multiband, Reverb) may exceed one class. Each recipe declares an `eco`
variant (drop oversampling, swap Neural Tube for Saturator, internal verb
-> shared send). A role over its class ships only with eco meeting it, or
is gated off until it does. Unverified: per-role CPU, measured by S1's bench.

A.7 Naming and faceplate. Product name **AS Role Finisher** (Title Case,
`AS <Name>`, `.claude/rules/design-faceplates.md`); role names are ours and
descriptive; no brand, artist, song or band name in ids, strings, recipes
or docs (the song is referred to as "the 2026-12 reference session").
Plugin id/URI/UID fixed at the contract PR and never change.

A.8 State and versioning. Plug-in state v1: role id, recipe id@version,
mode (as-mixed | learned), learned bias vector (fixed size), macro values,
eco flag, level match, output. Shipped recipes are immutable per version;
a change ships a new version and keeps the old one embedded, so an old
session sounds the same. Unknown recipe version on load: the editor shows
the error and the instance falls back to the latest version of the role
**only on user confirmation**; until then it fails `prepare()` (loud).

## 2. Design  (visual-designer)

One faceplate frame (console-module look, our own: rack of path strips
with a level fader each, a role selector, Learn button with progress, the
7 macros as large knobs, level-match and eco toggles, a "what Learn moved"
list, latency readout, room-send suggestion). Role pages differ only in
path names and colour accents. Skill `faceplate-design`.
Deliverables / paths: `docs/plugins/as-role-finisher.md` (spec + help),
faceplate spec section in it; no committed screenshots.
Acceptance: spec lists every control with range and the param id it binds;
reviewed by ui-engineer before S5 starts.

## 3. Contracts and integrations  (architect + plugin-engineer)

Contract PR (PR1, small, merged first): ADR-0384 + headers + recipe
schema + reader/validator + fake + tests. No DSP, no UI.

Deliverables / paths (new module `plugins/native/role_rack/`, depends only
on `common/json`, `plugins/native/sdk`; DAG entry in
`tools/module-deps.allow`):
- `include/sonora/role_rack/recipe.h` - plain data, no platform headers:
  `Recipe {schema, id, version, role, channels (mono|stereo|any),
  paths[<=8] {name, level_db, enabled, chain[<=12] {kind, params[]
  {id, value, rel (none|level|threshold|tonal), ref}, requires_stereo}},
  macros[<=8] {id, name, min, max, default, bindings[] {path, stage,
  param, curve (linear|db|log), amount}}, adapt {spectrum {hz[], db[]},
  level_re_mix_db, crest_db, width, max_bias_db}, shared_send {bus, level_db},
  eco {replacements[]}, reference {rms_db, crest_db, spectrum}, provenance}`.
  Fixed maxima so the runtime never grows a container.
- `include/sonora/role_rack/recipe_reader.h` - `parse_recipe(json) ->
  Result<Recipe, std::vector<RecipeError>>` (non-RT).
- `include/sonora/role_rack/recipe_validator.h` - kind exists, param ids
  exist in that processor's descriptor, values in range, path/stage
  bounds, macro bindings resolve, stereo stages only on stereo roles.
- `include/sonora/role_rack/processor_factory.h` - interface
  `ProcessorFactory::create(kind) -> std::unique_ptr<native::Processor>`
  and `descriptor(kind)` (DI: the real one links the native libs, tests
  use the fake).
- `include/sonora/role_rack/learn.h` - `Measurement {rms_db, crest_db,
  spectrum_third_oct[31], width}`, `Bias resolve(const Recipe&, const
  Measurement&)` - pure function, the contract of the adaptation stage.
- `include/sonora/role_rack/state.h` - state v1 layout (A.8).
- `tests/fake_processor_factory.h` - records the chain built, fixed
  latency per kind.
- `data/recipes/schema.md` - the format, one example recipe (Snare, from
  section C).
Reserved numbers: **ADR-0384** (`brain/decisions/ADR-0384-role-finisher-recipe-rack.md`;
last on main is ADR-0383 - coordinator to confirm against open PRs); plug-in
state version 1 (new plug-in); no engine protocol or session format
change (the plug-in state is opaque to the session).
Acceptance: `native_role_rack_contract` test: the example recipe parses
and validates against the fake factory; 12 malformed recipes (unknown kind,
unknown param, out of range, too many paths, unresolved macro, stereo
stage on mono role, missing reference...) each fail with the named error;
`resolve()` with the reference measurement returns a zero bias (as-mixed
identity); state v1 round-trips. Runs under 2 s.

### B. Recipe format rules (decided)

- JSON under `plugins/native/role_rack/data/recipes/<role>.v<N>.json`,
  embedded at build time like `finisher/data` (`embedded_data.cpp.in`).
- Kind = the stable native plug-in id (never the display name, so renames
  like "Sonora EQ" -> "AS EQ" do not touch recipes).
- Every shipped recipe is validated by a ctest at build time (fail the
  build, not the session).
- Macros map to stage params through bindings with a curve and amount;
  a macro at default resolves to the recipe value exactly.
- Learn bias = recipe value + clamp(target - measured, +-max_bias_db) for
  `tonal` params; `level`/`threshold` params = measured reference offset.
  The bias is stored in state; Learn is never re-run silently.
- `provenance` names the source ("2026-12 reference session, strip X"),
  never an artist/brand.

## 4. DAW core  (rt-engineer)

N/A - no engine, model or session change: the rack is a native plug-in and
its state is an opaque blob. PR3's Mix Template uses existing model
operations (bus, send, insert) through the Mix Assistant apply path; if one
is missing it is an amendment asked of the model owner, not a side edit.

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)

### C. Role catalogue from the reference session

Strip chains in order; key params. "rel" = becomes relative in the recipe.
Narrow notches (Q >= 6 and |gain| >= 6 dB) are **dropped** (recording
specific) and listed for Learn.

| Role (recipe id) | From strips | Paths and chains |
|---|---|---|
| `snare` | CX.Tratada (+ sends Caixa Punch -7, Caixa Verb -8, Caixa Estalo -8.6 muted, Sala -4) | **main**: EQ (200 +6 Q1.5, HS 5k -2) -> EQ (400 +3.1, 1.6k +1.7, HS 9k +4) -> Transient (att +5, sus +3) -> EQ (400 +2, 800 -2.2, 1.6k +2.5, 4k +4) -> Comp (thr -20 rel, 4:1, 20/100, +3) -> Limiter (ceiling -11 rel, 1 ms la) -> Comp (0.13/494 ms, +1.8). **punch** (-7): Comp (-32 rel, 5:1, 25/100, +8) -> EQ (HPF 64, 200 +8.9, LS +7.4). **verb** (-8, bus -9.6): EQ (1.06k +13, 7.6k +13, HPF) -> Comp (12.8:1, 0.06/15.6, +16.7) -> Reverb (100 %, decay 1.21, size 0, low cut 248, high cut 12.8k). **crack** (Estalo, muted in final: path disabled by default): EQ (HPF 132, 8.6k +8.3, HS 6k +2, 283 +5.7) -> Comp (0.58/51, 4.45:1) -> Transient (-9/-5.6) -> Reverb 55 %. Room send -4. |
| `snare_layer` | CX / CXVerb / CX.dup2 (extra snare voicings) | **ambience** (CX/CXVerb): Gate -> Tube EQ (HF boost 9.3 / atten 19) -> Saturator 15 -> Reverb (predelay 39, decay 1.7-2.1, 21-22 %) -> Chorus (3 voices) -> EQ (3.7k -2.5) -> Opto. **body** (CX.dup2): Gate -> EQ (317 +11.9 Q3.9, 3.15k +6.7, HPF 74, LPF 10.6k) -> FET (in 11.2, ratio 4, 1.25/100) -> Opto (PR 66, +9.3). Recommended default: ship as a disabled-by-default path pair inside `snare` ("Layer"), one recipe fewer. |
| `kick` | BMB.dup1 (+ Bateria Punch send 0) | **main**: Gate (thr -14 rel, key HPF 83, hold 120) -> Comp (-14 rel, 4:1, 6/80, +3) -> EQ (HPF 30, 62 +2, 578 -2.5, 1.09k -2.5, 3.9k +1.5, HS 5.5k +2, LPF 16k) -> EQ (42 -3.3, 84 -7, 31 -2.5). **punch** (bus -8.5): Comp (-35 rel, 8:1, 20/60, +6) -> EQ (HPF 40, 65 +2). |
| `toms` | T1/T2/T3 (+ Bateria Punch 0) | **main**: Gate (thr -20.6 rel, 4.4:1, att 1.7, rel 1) -> EQ (HPF 50-70, dip 72-105 Hz -3.5 Q1.2 - freq rel to measured fundamental; T3's 283 -6 dropped to Learn). **punch** as kick. |
| `hats` | CH | EQ (HPF 339 /24, LPF 14k, LS 92 -2.7, -6.4 bell) -> Reverb (predelay 58, decay 2.26, 54 %). Level re mix very low (-28.8 fader). |
| `overheads` | OVERS | EQ (HPF 69, LS 116 +5.6, bell +7.4, 2.2k +3.5, HS 9.5k +6.5, 6.5k -4) -> Utility width 55 %. |
| `drum_bus` | Bateria bus (+ Bateria Smash 0, Sala -16) | **main**: EQ (HPF 30, LS 99 +4, 1.2k +2, HS 3.27k +6). **smash** (bus -17.6): Comp (-35 rel, 10:1, 15/80, +8) -> Saturator 2.5 -> EQ (HPF 45, 103 +2.1, 3.5k +3.9) -> Reverb (40 %, decay 1.62, size 0). Room send -16. |
| `bass` | BaixoL + Baixo bus (+ Baixo Sub 0, Baixo Grit 0) | **main**: EQ (HPF 21, LPF 4.5k, 80 -1.5, 900 +6, 2.5k -5) -> Comp (-24 rel, 3.5:1, 25/150, +3) -> Transient (-5/+2) -> [bus] EQ (HPF 25, 44 +12 Q2.5, 80 -1.2, 226 +6 Q7 -> broad Q kept, value rel). (223.8 +4 Q18 dropped.) **sub** (-7.5): Utility mono -> Multiband (x 140, band 1 solo, -30 rel, 3:1, 30/300, +4, linear phase) -> Saturator 4. **grit** (+0.5): EQ (HPF 400, LPF 2.5k, 1k +3) -> Neural Tube (in 9, out -6) -> Comp (-28 rel, 6:1, 10/100, +6). Bus +5.8 dB -> level re mix target, not a fixed gain. |
| `guitar_base` | Gtr Base Match (+ Gtr Body -9, Gtr Presence -8, Gtr Sub 0, Gtr Punch 0, Sala -15) | **main**: EQ (200 +1.5, 340 +3, 800 +1, 126 -2.5) -> EQ (1.3k +2.5, 2.5k -2, 4k -2.8) -> EQ (112 -6, 5k +1, LPF 11.7k) -> Bass Mono (110 Hz, low width 15 %) -> EQ (220 +1.5, 3.1k +3.1) -> Stereo Lock (attack 7.8, release 259, bands 2-5 max 2-4 dB). **body** (-9): EQ (HPF 110, LPF 1k). **presence** (-8): Multiband (x 90/821/6448, band 3 solo, linear phase) -> EQ (HPF 1.6k, LPF 5.2k, 2.55k -3.2; 3.16k -10.7 Q18 dropped) -> Reverb (predelay 33, 37 %, decay 1.36, high cut 5.9k). **sub** (+1.9): Saturator 7 (x1 90) -> EQ (LS 94 +5.6, 125 +8.3, LPF 1k, HS 1k -24; 527 -19 dropped) -> EQ (589 +10.6 Q7.4, 364 +9.3 Q18: kept only if the researcher's role file shows them structural, else dropped) -> Comp (-21 rel, 4.4:1, 0.9/122, +4) -> Bass Mono 110. **punch** (-8): Neural Tube (in 0.13, out -5.6) -> Transient (+9/-6). Stereo role. |
| `guitar_double` | Guit RIF L / Guit Rif R | Passive EQ (HF atten 16, LF atten 10.6, out +3.4) -> EQ (HPF 89 /30, LPF 5.8k, 419 -5.8, 3.15k -7.2, HS -10.4) -> Comp (-14.7 rel, 4:1, 0.26/52) -> AS Track Finisher (profile guitar, low cut 49.5) -> EQ (3.1k +3.1) -> EQ (225 +5, 600 +3.5, 1.65k -7, 400 -6.5, LPF 8.8k) -> Transient (-2). Mono per side; pan is the user's. |
| `guitar_bus` | Guit bus (+ Guit Corpo -10, Guit Presenca -16, Sala -15) | **main**: EQ (HPF 50, LPF 9.35k, 376 +2.3, 959 +4.7, 1.14k -4.8, 2k -2, HS +4) -> EQ (three Q18 notches dropped, LPF 9k) -> EQ (98 +6.5, LS 110 +5, 523 -7.3 Q6, 880 -4 Q6) -> EQ (1.48k +2.9, 2.96k -2.8, 4.7k -2.6, 1.8k +2) -> Bass Mono 110. **body** (-10): EQ (110-950 band) -> Saturator 8. **presence** (-16): EQ (1.6k-4.3k band, 3.3k -3) -> Saturator 5. Stereo role. |
| `guitar_lead` | Guitar Solo | Gate (thr -19 rel, range -38) -> EQ (HPF 109, LPF 5k, 1.98k +5.8 Q5.4) -> Echo (sync, 19.9 %, fb 6.7) -> Comp (makeup -5.5) -> EQ (2.08k -4.6, 283 -5.3, 1.12k -2.8). Level re mix high (+12 fader). |
| `guitar_clean` | Guit Clean (/ Guitar Clean 2 had none) | Gate (-29 rel, fast) -> EQ (HPF 183 /30; 3.37k -8.8 Q5 dropped). Thin recipe; macro Space adds the room send. |
| `vocal_lead` | Voz (+ Sala -9.6) | Gate (-27 rel, 3:1, hold 40) -> EQ (HPF 144 /30, LPF 12.4k, 259 -5.4; three Q18 notches -14..-21 dropped to Learn) -> Opto 2A (PR 55) -> FET (4:1, 0.35/110) -> De-esser (4.47k rel, -27.5 rel, 6:1, range 11.5) -> Echo (7 %, hpf 155, lpf 2.2k) -> EQ (2.25k -2.5, 5.8k -2, 9k -2, LPF 10k; 6.75k -15.8 Q17 dropped). |
| `vocal_bus` | Vozes bus (+ Voz Smash 0, Sala -15) | **main**: EQ (HPF 98, 520 -9 Q4, 1.01k -8.5 Q4, 285 -3.5, HS 3k +5, 4.2k +3.5) -> De-esser (7k, -27) -> FET (4:1, in 4.3) -> Neural Tube (in 1) -> EQ (2.54k -3, 6.4k +1.5, 2.31k +2.1, 4.64k +1.7). **smash** (-8): Comp (-34 rel, 8:1, 5/90, +8) -> EQ (HPF 180, 3.2k +2). |
| `vocal_texture` | Voz3 / voz5 (driven, band-limited doubles) | Gate -> EQ (3.2k -4) -> Tube (drive 14-30) -> EQ (HPF 142, LPF 5.75k, 994 +6.9, HS 5k -5.2) -> De-esser (6.9k) -> Comp (-21 rel, 4.2:1, 0.2/940) -> Echo (11.5 %). |
| `vocal_backs` | Voz Harm (terça / sexta), Voz 2, Voz 4, Voz6 | EQ (HPF 180, 3.5k -2.5, HS 7k -2) -> De-esser (7k, -30 rel, 6:1, range 10) -> Comp (-24 rel, 3:1, 25/120). Room send -12 (wetter than lead). |
| `keys` | Teclado bus + its tracks | EQ (HPF 166-198 /30, LPF 6.6-6.9k, 520 -2 Q3) -> Reverb (14 %, decay 0.93) on the main layer. Track bells (Q1-1.4 cuts at 407-3.3k, -2..-6) are recording-specific -> Learn. Room send -14. |
| `mix_bus` | Main | EQ (HPF 20, LPF 17k, LS 35 +0.55, 40 -1.1, 79 -3.9, 252 -2.3, 504 -3.5, HS 2.5k +1.8, out +2) -> Tape (speed 2, bump 40, wow 0.2, flutter 0.1, drive -0.5) -> Bus Comp (thr -11.9 rel, attack 0.3, release 50, SC HPF 120, mix 60 %, colour 34, sag 50) -> EQ (LS 120 -0.7, 42.5 +8.3 Q2.5, 126 -1.8, 1k -3.8, 3k +3, HS 7k +1.2, out +3.5) -> EQ (100 +0.8, 440 +2.6, 6.35k +1.2, 10.2k -4.8, LS 25 +2.9, HS 14k -3.3) -> EQ (63 +2.9, 170 +2.6, 635 -1.2, 2k +2, LPF 18.8k) -> Stereo Lock (attack 40, release 300; band targets 0.55-0.7, amounts 0 = metering only as saved) -> EQ (2.31k -2.1, 4.64k -1.7, 6.31k +0.4, 16.3k -0.9) -> Clip (in 0.8, ceiling -10.2, soft 70, link) -> Limiter (in +7.5, ceiling -1 dBTP, la 3, rel 4.5). Learn here folds the six EQs' broad moves into one tonal target; the stacked EQs are not reproduced as six stages. Stays separate from AS Finisher (A). |
| shared return `room` | Sala | Reverb (100 %, decay 1.2, predelay 22, size 55, low cut 220, high cut 7.5k, width 100). Not a role: created by the Mix Template (PR3), sends from recipes' `shared_send`. |
| not recipes | Guit R/L/R2/L2, BaixoM (muted), guia/Mix (reference outputs), automation lanes | Excluded: muted or reference only; automation is performance. |

Deliverables / paths:
- `plugins/native/role_rack/src/` - graph runner (`rack.cpp`: build from
  recipe via factory, path buffers, latency alignment, path sum with
  smoothed levels), `macros.cpp`, `level_match.cpp` (reuse
  `finisher/loudness_match` through its header, no copy), `learn.cpp`
  (measurement with `common/dsp` meters/FFT, non-RT), `processor.cpp`
  (SDK `Processor`, params: role, mode, 7 macros, level match, eco,
  output, path enables), `real_factory.cpp` (links the native libs).
- `plugins/native/role_rack/data/recipes/*.json` (section C).
- `tools/session-to-recipe.py` (S2): reads a session, emits the draft
  recipe of a strip + its send buses, marks narrow notches, computes the
  reference measurement from a render of the raw strip. Reproducible, so
  recipes are regenerated, not typed.
- Packaging: VST3 and LV2 entries following `plugins/native/finisher_track`
  exactly; target in `sonora_portable`; add to the Portable job target list.
- CPU class: declared per role in `quality.json` after S1's bench; eco
  variant per heavy role.
Acceptance: section 7.

## 6. UI  (ui-engineer)

Editor for AS Role Finisher bound to the processor params and `UiHints`
(section 2 spec): role selector (non-RT reconfigure, confirmation when it
discards a Learn), Learn button driving `learn.h` on the editor's worker
with progress, "what Learn moved" list, path faders, macros, latency and
CPU-class readout, room-send hint. PR3: Mix Template action in the Mix
Assistant panel: a plan (step list) shown first, applied as one undo step
through `ui/qt/mix_assistant` apply path; undo restores the session
exactly (test).
Deliverables / paths: `plugins/native/role_rack/ui/` (or the editor dir
pattern the other native editors use), `ui/qt/mix_assistant/mix_template_*` (PR3).
Acceptance: editor test drives every control and asserts the param value;
PR3: apply -> undo -> session state byte-equal to before.

## 7. Tests  (tester)

All suites `SONORA_DSP_QUICK=1`, Release under ~60 s each, names `native_role_rack_*`,
reachable from `sonora_portable`, ctest label of the module (ADR-0007 s.7,
wired in the root label function).
- `native_role_rack_contract` (PR1): section 3.
- `native_role_rack_rt`: RTSan + allocation counter around `process()` for
  every shipped role, with macro and Learn-result swaps mid-stream.
- `native_role_rack_latency`: impulse through every role: reported latency
  equals measured; all paths aligned (sum of an impulse is one impulse
  shape, no comb: null test of a recipe with two identical paths).
- `native_role_rack_recipes`: every shipped recipe validates against the
  real factory; macros at default = recipe values exactly; as-mixed
  `resolve()` = zero bias.
- `native_role_rack_golden`: per role, short synthetic signal (noise burst
  + decaying tone, deterministic) -> output matches a golden within -90 dB
  residual (catches accidental sound changes; regenerated only with a
  recipe version bump).
- `native_role_rack_level`: level match on: integrated loudness out within
  +-0.5 LU of in for every role; true peak out <= max(in TP, -1 dBTP) for
  roles ending in a limiter/clip, no new overs otherwise.
- `native_role_rack_learn`: a pink-noise track tilted +-6 dB -> after
  Learn the 1/3-octave distance to the role target falls >= 50 %; bias
  never exceeds `max_bias_db`; no notch with Q > 1.5 produced.
- `native_role_rack_nonfinite`, `native_role_rack_reprepare` (copy the
  finisher suite pattern).
- Measurement on real material (E, offline tool, not in the PR gate:
  stems are the owner's and not in the repo): `tools/role-rack-compare.sh`
  renders the raw stems of the reference session through the rack
  (as-mixed mode) and compares with the hand mix's per-role render (strip
  + its send buses soloed, room excluded). Tolerances (defaults until the
  researcher's file lands): 1/3-octave spectrum within +-2 dB from 60 Hz to
  12 kHz, +-3 dB outside; level within +-0.5 LU; crest within +-1 dB;
  width (side/mid) within +-10 %. Output pasted in the PR.
Deliverables / paths: `plugins/native/role_rack/tests/`, `tools/role-rack-compare.sh`.
Acceptance: all suites green in the micro build; compare script output in PR2.

## 8. QA  (tester)

- Insert on each role in a session, play, switch role, Learn, undo, save,
  reload: sound identical after reload (null against a bounce).
- E1: reference session, raw stems with racks in as-mixed mode + room
  return, compared with the hand mix bounce: per role and summed.
- E2: a second song's raw tracks (one the owner supplies, see waits): Learn
  on each role; report spectral distance to role targets before/after.
- E3: **owner listening session** on E1 and E2. No "perfect", "finished"
  or "owner sound" claim in PR text, release notes or site until the owner
  has listened and said so; the measurement only says "within tolerance".
- Bounce under load: no xrun added at 128 frames with 16 instances (CPU).

## 9. Quality checks

RTSan on the rack (RT path), rt-safety-auditor review of `rack.cpp`,
`macros.cpp`, `processor.cpp` (pleno, at least the author's tier); bench
per role -> CPU class in `quality.json`, eco variants for over-class roles
or the role gated off; every file < 500 lines (graph runner, macros,
learn, level, processor are separate files); code-reviewer focus: no
copy of finisher/tonaltrim code (link, do not duplicate), fixed maxima
respected, failure at `prepare()` is loud. Docs: `docs/plugins/as-role-finisher.md`,
`.claude/context/` entry for the plug-in area, ADR-0384.

## 10. Code standards

`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`, `design-faceplates.md`; ADR-0008 s.1 (neutral
module: no platform header; the factory and recipes are neutral); ADR-0007
DAG (role_rack -> sdk, json, dsp, the native processor libs; nothing
depends on role_rack except packaging and the editor).

## 11. Dependencies and order

### D. Delivery grouped by context (3 PRs, not one per item)

- **PR1 contract** (plugins/native/role_rack headers + ADR-0384): S0.
- **PR2 feature "AS Role Finisher"** (one context: plugins/native/role_rack
  + its editor + docs): S1-S5, S7, S8 merged by the integrator into one
  branch. Ships end to end with the four roles the owner named first
  (snare, guitar_base, bass, vocal_lead) plus mix_bus; the other recipes
  are data on the same branch if they validate and pass the compare, else
  a recipes-only follow-up PR (data + golden only, cheap gate).
- **PR3 feature "Mix Template"** (ui/qt mix assistant + room return): S6,
  after PR2 merges.

| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| S0 contract: ADR-0384, recipe/reader/validator/factory/learn/state headers, fake, contract test, schema doc | plugin-engineer | M | high (contract) | opus | `feat/role-rack-contract` | origin/main | `plugins/native/role_rack/include,tests,data/recipes/schema.md`, `brain/decisions/ADR-0384-*` |
| S1 graph runner: rack, latency alignment, macros, level match, processor, real factory, bench | dsp-engineer | L | med (one plug-in) | sonnet | `feat/role-rack/s1-runner` | PR1 merged | `plugins/native/role_rack/src` |
| S2 recipes from the session: extractor tool, recipes for snare, guitar_base, bass, vocal_lead, mix_bus, then the rest | dsp-engineer | M | med | sonnet | `feat/role-rack/s2-recipes` | PR1 merged | `tools/session-to-recipe.py`, `data/recipes/*.json` |
| S3 Learn: see section 11b (adapter on the analyze library) | dsp-engineer | M | med | sonnet | `feat/role-rack/s3-learn` | PR2a merged | `src/learn.cpp` |
| S4 faceplate spec + help | visual-designer | S | low | haiku | `feat/role-rack/s4-spec` | PR1 merged | `docs/plugins/as-role-finisher.md` |
| S5 editor | ui-engineer | M | med | sonnet | `feat/role-rack/s5-editor` | S4 + S1 | editor dir |
| S7 suites + compare tool + QA E1 | tester | M | med | sonnet | `feat/role-rack/s7-tests` | S1 + S2 | `tests/`, `tools/role-rack-compare.sh` |
| S8 packaging VST3/LV2, sonora_portable, Portable job target list | plugin-engineer | S | high (build/CI) | opus | `feat/role-rack/s8-pack` | S1 | `plugins/native/role_rack/CMakeLists.txt`, packaging, `.github/workflows/ci.yml` target list |
| S6 Mix Template (PR3) | ui-engineer | L | med | sonnet | `feat/mix-template` | PR2 merged | `ui/qt/mix_assistant/mix_template_*` |

Reviews: code-reviewer sonnet (opus for S0 and S8), rt-safety-auditor
sonnet on S1. Order: S0 -> {S1, S2, S3, S4} in parallel -> {S5, S7, S8}
-> integrator -> PR2 -> S6 -> PR3.
Integrator: `integrator` agent (sonnet), branch `feat/role-rack`.
Single PR titles: PR1 "role rack: recipe contract (ADR-0384)"; PR2 "AS
Role Finisher: per-role parallel-path finisher with Learn"; PR3 "Mix
Template: role finishers, room return and sends in one undo step".

## 11b. Analysis layer and agent tooling  (owner amendment, 2026-12-20)

Owner (gist): maybe a plug-in that analyses; the mix scripts Claude wrote
must live somewhere, so there is analysis, what the plug-in needs to work,
and even an agent using ready tools the way Claude did.

The architecture is three layers; each lower layer is usable alone.

**Layer 1 - measurement library** (`plugins/analyze`, neutral C++, no
platform header; CLI `sonora-analyze`). Ported from the hand scripts
(scratchpad `plot/` and `mix/`), not copied: those hold hard-coded session
paths, commercial reference files by name and ffmpeg pipes; the port takes
files/streams as arguments and names no reference. Measures:

| Measure | From script | Where it lands |
|---|---|---|
| 1/6-octave Welch spectrum (Hann 16384, 50 %), normalised by integrated LUFS; distance to a target curve | `plot/spec.py`, `plot/riff.py`, `mix/acc*.py` (1/3 oct) | **new** `sonora-analyze measure --spectrum` and `compare` |
| EBU R128 LUFS / LRA / true peak; crest | `plot/spec.py` (ffmpeg ebur128), `mix/anl.py` | **new** `measure` (reuses `common/dsp/loudness.h`, `true_peak.h`; extends nothing in `master`, which keeps its own report) |
| L/R and mid/side correlation and balance per band (<150, 150-400, 0.4-2k, 2-8k, >8k); mono-sum loss | `mix/bal.py`, `mix/bands.py`, `mix/agtab.py` | **extend** `mixbalance` (new `--bands` report section) |
| stem-vs-mix level; active level and hit peaks per band | `mix/anl.py` (`active`, `hits`), `mix/an*.py` | **extend** `mixbalance` (`--stems DIR --mix FILE`) |
| A/B render difference per band (plan vs neutral, matched gain) | `mix/ab.py`, `mix/an7.py` | **new** `compare A B [--bands]` (shares code with `refx` A/B, extended rather than duplicated) |
| section-wise measurements (time windows, exclude a slow part) | `plot/trecho.py`, `plot/drumcheck.py` | **option** `--section t0:t1[,..]` on every subcommand above |
| drum hit balance (kick/snare/tom vs mix) | `plot/drumcheck.py` | **extend** `tonematch-drum` measurement output |
| per-role profile (spectral delta raw->finished, level re mix, crest, width) | researcher's role-profile file | **new** `sonora-analyze role-profile --raw R --finished F --mix M` -> the recipe's `adapt` and `reference` blocks |
| guitar layer stack measurement | `mix/addsamp.py` (`layers`) | **extend** `guitar-rebuild` (report only) |
| plotting | `plot/draw.py` | not ported; the UI draws curves; `--json` output only |
| offline render, live apply | `mix/render.py`, `mix/live.py`, `mix/apply_*.py`, `mix/ap*.py` | not ported to analyze: become agent tools (layer 3) |

Output: one JSON report schema (`measure_report.h`, versioned) shared by
the CLI, the rack's Learn, the Mix Assistant and the agent tools.

**Layer 2 - adapter.** Recommended: the rack itself adapts (Learn, A.1),
running layer 1 on the editor's worker over a chosen region (live capture
or offline read of the strip's clip), comparing with the role's target
profile and **writing the recipe's visible parameters** (relative params
and bounded tonal bias), shown in "what Learn moved", editable, applied as
**one undo step** through the host's parameter-change path (Sonora: one
`insert.set_params` group, like Tone Match / Guitar Rebuild). Analysis-only
vs processing: a separate "analyse and suggest" plug-in is rejected as a
plug-in (a strip plug-in that passes audio unchanged costs a slot, a PDC
entry and a faceplate to say what a window can); the analyse-and-suggest
role goes to a **Role Analysis view in the Mix Assistant window**
(whole session, every strip's measured role distance, "apply" = Learn on
that strip's rack, one undo step), built on the same library. Out of Sonora
(other hosts) the rack's own Learn is the adapter.

**Layer 3 - agent.** The same measure/apply tools exposed through the
existing live agent channel (`sonora-agent-tools`, SSP v1 schemas,
Careful/Full profile, token, audit line per call, `agent.begin` /
`agent.commit` = one undo step per commit, `agent.rollback`), so an agent
loops measure -> adjust -> render offline -> measure as the coordinator did
by hand. Already there: `measure.render` (staged copy loudness/TP/crest/
balance), `mix.stems`, `bounce.mix`, `mix.plan.ab`, `analyze.run`,
`analysis.get`, `insert.*`, `send.*`, `bus.*`, `meters.read`. Missing:
- `render.subset` - offline render of a chosen set of strips and a time
  range into the scratch area, staged copy, session untouched (today's
  `render.py` starts a headless engine + UI by hand).
- `render.solo` - one strip with its send buses (its role contribution),
  room excluded or included by flag.
- `measure.file` / `measure.stem` - layer 1 on a rendered file or a stem,
  `--section`, returns the JSON report.
- `measure.compare` - A/B per band between two renders.
- `role.profile` - role target and distance for a strip.
- `recipe.apply` - insert/replace an AS Role Finisher with a role, run
  Learn on a region or apply given params; inside the agent's commit.
All read-only tools allowed in Careful; `recipe.apply` needs Full or a
Careful confirm, like other writes.

Delivery (grouped by context): the layer-1 and layer-3 contracts ride in
PR1 with the recipe contract (one contract PR, one ADR-0384 with three
sections); layer 1 is PR2a (analyze context) and lands before PR2 (the
rack's Learn links it); layer 3 is PR4 (agent/engine context) after PR2a;
the Role Analysis view joins PR3 (Mix Assistant context) with the Mix
Template.

| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| S0b contract: `measure_report.h` (JSON schema, version 1), `measure.h` API, `role_profile.h`; new SSP v1 tool schemas (`render.subset`, `render.solo`, `measure.file`, `measure.stem`, `measure.compare`, `role.profile`, `recipe.apply`) with fake handlers and a schema test | plugin-engineer | M | high (contract, agent wire) | opus | `feat/role-rack-contract` (same PR as S0) | origin/main | `plugins/analyze/include/sonora/analyze/measure/`, SSP schema dir |
| A1 measurement library + `measure`, `compare`, `role-profile` subcommands | dsp-engineer | L | med | sonnet | `feat/analyze-measure` | PR1 merged | `plugins/analyze/src/measure/`, `app/cmd_measure.cpp`, `cmd_compare.cpp`, `cmd_role_profile.cpp` |
| A2 extensions: `mixbalance --bands/--stems`, `tonematch-drum` hit balance, `guitar-rebuild` layer report, `--section` everywhere, `refx` A/B shared with `compare` | dsp-engineer | M | med | sonnet | `feat/analyze-measure/a2` | A1 | existing cmd files + their src |
| A3 tests: golden reports on synthetic signals (pink noise with known tilt, correlated/anti-correlated stereo, known LUFS/TP per EBU test vectors), `dsp_measure_*`, <60 s quick | tester | M | med | sonnet | `feat/analyze-measure/a3` | A1 | `plugins/analyze/tests/measure/` |
| S3 (replaces the S3 above) Learn as adapter: layer 1 on a region, writes visible params, one undo step | dsp-engineer | M | med | sonnet | `feat/role-rack/s3-learn` | PR2a merged | `plugins/native/role_rack/src/learn.cpp` |
| R1 Role Analysis view in the Mix Assistant (PR3) | ui-engineer | M | med | sonnet | `feat/mix-template/r1` | PR2 merged | `ui/qt/mix_assistant/role_analysis_*` |
| G1 engine/host side of `render.subset` / `render.solo` (staged offline render, no session change) | rt-engineer | M | high (engine render path, session safety) | opus | `feat/agent-measure/g1` | PR1 merged | engine bounce/render + control handler |
| G2 agent tool handlers: measure.*, role.profile, recipe.apply in `sonora-agent-tools`, audit, profile gating, one undo per commit | ui-engineer | M | med | sonnet | `feat/agent-measure/g2` | G1 + PR2a | agent tools dir |
| G3 agent loop e2e test: begin -> recipe.apply -> render.solo -> measure.compare -> commit -> undo restores | tester | M | med | sonnet | `feat/agent-measure/g3` | G2 | agent tests |

PR4 title: "agent tools: offline subset/solo render, measurement and
recipe apply". Acceptance: the e2e loop of G3 passes in the micro build;
read-only tools refused nothing in Careful; `recipe.apply` without Full
asks; every call has an audit line; undo after commit restores the
session byte-equal.

Unverified (handed to the researcher, not guessed): whether 1/6-octave
Welch with N=16384 is stable enough on 8 s Learn regions for kick/bass
(below 60 Hz there are ~5 bins per band at 48 kHz); measurement: spectrum
variance over 10 random 8 s windows of the reference stems vs the whole
song, per band.

## 12. Risks and open questions

| Question | Recommended default |
|---|---|
| Recipe reproduces the reference song but sounds wrong on other recordings | Relative params + Learn (A.1); E2 on a second song before any claim; owner listens (E3) |
| CPU per role over class (snare, guitar_base) | Measure in S1 bench (unverified now); eco variant; gate role off until it meets class |
| Latency of linear-phase Multiband and limiter lookahead too high for tracking | Report it; tracking-safe "low latency" eco swaps to min-phase; Recording is pre-insert so takes are unaffected |
| The hand mix's narrow notches were structural (e.g. Gtr Sub 589 +10.6 Q7.4) | Dropped by default; kept only where the researcher's role-profile file shows them in the target |
| Hand values depend on the reference gain staging (faders -9..-15 dB) | Level re mix target, not fixed gains; level match on |
| Snare layers CX/CXVerb/CX.dup2 are a production choice, not a role | Disabled-by-default "Layer" paths in `snare` |
| Stacked EQs on Main (6 EQs) | Folded into one tonal target for `mix_bus` |
| ADR number collision | ADR-0384 proposed (last on main ADR-0383); coordinator confirms |
| Disk / PipeWire assumptions | None: offline and in-plug-in only. CPU and latency are the unverified numbers, measured by S1's bench and handed to the researcher if the bench disagrees with the class |
| Copying proprietary presets / artist settings | Out of scope; targets come only from our own measurement of our own session and of lossless references the owner already uses as measured targets, never redistributed, never named |

Decisions taken by default:
1. Hybrid architecture: one plug-in **AS Role Finisher** with role selector (PR2), session Mix Template on top (PR3).
2. Recipe = versioned, immutable, embedded JSON of existing native processors; kind = stable plug-in id; validated at build and at `prepare()`; failure is loud.
3. Room ("Sala") stays a shared return; internal spaces only where the hand mix had a dedicated path.
4. Main chain becomes the `mix_bus` role of the rack, not an AS Finisher profile (ADR-0356 s.9).
5. Narrow notches dropped from recipes; Learn handles the new track's resonances with broad, bounded moves only.
6. Bus-processed groups split into per-strip role + bus role.
7. First roles shipped: snare, guitar_base, bass, vocal_lead, mix_bus.
8. ADR-0384 for the contract (recipe, measurement report, agent tool schemas in one contract PR).
9. Three layers (section 11b): measurement library in `sonora-analyze` (new `measure`, `compare`, `role-profile`; extended `mixbalance`, `tonematch-drum`, `guitar-rebuild`, `refx`), the rack's Learn as the adapter plus a Role Analysis view (no analysis-only plug-in), agent tools on the existing SSP channel.
10. Delivery: PR1 contracts -> PR2a analyze -> PR2 rack -> PR3 Mix Template + Role Analysis view; PR4 agent tools after PR2a.

Waits on the owner:
1. A second song's raw multitrack for E2 (the adaptation test); without it, PR2 ships with "as-mixed verified, adaptation measured on synthetic material only" in its title-free description.
2. The listening verdict (E3) before anything is called finished.
3. Permission to keep the reference session's raw stems as a local, non-committed test fixture path for `tools/role-rack-compare.sh`.

## 13. Done =
- [ ] contract PR merged (ADR-0384)
- [ ] every slice merged into `feat/role-rack` by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done (E3 owner listening recorded separately)
- [ ] quality checks of section 9 reported (CPU class per role, latency per role)
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
