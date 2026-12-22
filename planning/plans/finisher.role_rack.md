# Plan: finisher.role_rack - Role profiles with parallel paths in the existing AS Track Finisher (no new plug-in)

Status: approved (owner, 2026-12-20: "Pode sim"; defaults taken for the two open questions: sub path may boost below 60 Hz in Modern only, Main Glue stage allowed, off by default)
Written by: architect (2026-12-20)   Dispatched by: lead   Architect sign-off: pending (draft; approve after the coordinator confirms the ADR-0356 amendment; no new ADR number reserved)

Owner order (2026-12-20, pt-BR, paraphrased): every bus split and every
treatment the finished song used (sub, compression, reverb, parallel paths
per guitar, snare, drums, vocals) should be a plug-in, so a new song's raw
snare or base guitar gets the finished sound at once. "That should be the
finisher."

Inputs:
- `brain/research/2026-12-20-uofend-mix-architecture.md` (ground truth: routing,
  every insert and parameter, sends).
- `brain/research/2026-12-20-role-profiles-from-the-mix.md` (researcher, landed
  2026-12-20, used in section 0b: per-role spectral delta, level re mix, crest, width). This plan does
  not depend on its numbers; they fill the `adapt` targets of section 3 and
  the tolerances of section 7. Until it lands, targets are measured by slice
  S2 itself from the same renders.
- `brain/research/2026-12-20-bass-level-in-metal-mixes.md` (context for the
  bass and kick level targets).
- ADR-0356 / `planning/plans/finisher.profiles_pro.md` (AS Finisher, AS Track
  Finisher), ADR-0011 (CPU class, eco mode 3.5, latency on non-RT
  reconfiguration only, naming), ADR-0382 (AS Bass Mono), ADR-0383 (AS Stereo
  Lock), ADR-0007 (module DAG, ctest labels), ADR-0061 (micro build gate).

## 000. Project rule proposed: Classic / Modern modes for native plug-ins (owner, 2026-12-20)

Owner: "classic e modern versão dos plugins". General rule, not only the
Finisher:

- Any native plug-in whose sound changes materially after the owner's
  session of 2026-12-20 (build 0.0.1+20261220112838) ships the change as a
  **Modern** mode and keeps the old behaviour as **Classic**: same plug-in
  id, URIs, UIDs and parameter ids (ADR-0011); new params appended; a
  state-stored `engine` = `classic` | `modern`; states saved before the
  change open as Classic (absent value and port default); new inserts are
  created Modern explicitly (S1; ADR-0356 s.11, the port default is Classic);
  a visible Classic / Modern selector, switching is explicit and one undo
  step; Classic code and data are frozen copies (security/crash fixes
  only; behaviour-neutral seams per ADR-0356 s.18); a golden render test of the official session's settings for that
  plug-in (residual <= 1e-6 / 0.01 dB) and a state-migration test from a
  fixture saved by today's build, both written before the change.
- "Materially": a golden residual above 1e-6 on the plug-in's existing
  suite for any existing parameter set; bug fixes to crashes/non-finite
  output are not material. Default: when in doubt, it is a Modern mode.
- The section 00 merge gate (render the official session, compare with
  `_11`) applies to every PR that touches a plug-in used in that session.
- First users: **AS Track Finisher** (2 inserts in the session) and **AS
  Finisher** (Master; shares the core, not inserted in the session, gets
  the Glue stage).
- At risk in the owner's session if they change (insert counts from
  `brain/research/2026-12-20-uofend-mix-architecture.md`, "Sonora X"
  counted as "AS X"): AS EQ 72, AS Compressor 18, AS Gate 13, AS Reverb
  10, AS Saturator 7, AS Transient 6, AS De-esser 6, AS-1176 3, AS Opto 3,
  AS Neural Tube 3, AS Echo 3, AS Bass Mono 3, AS Utility 2, AS Tube EQ 2,
  AS Tube 2, AS Track Finisher 2, AS Stereo Lock 2, AS Passive EQ 2, AS
  Multiband 2, AS Limiter 2, AS Chorus 2, AS-2A 1, AS Tape 1, AS Clip 1,
  AS Bus Compressor 1. This plan reuses those kernels inside the Finisher
  and must not change them: any kernel change it needs goes through this
  rule for that plug-in.
- Where it should live permanently (recommendation only, not created
  here): a new `.claude/rules/plugin-sound-compat.md` (short imperative
  rule with its reason) plus an addendum to ADR-0011 (plug-in contract:
  ids, state, CPU class) for the state/`engine` mechanics. Default:
  both; the coordinator opens them with PR0.

## 00. NON-NEGOTIABLE: the owner's current mix must not change (owner, 2026-12-20)

Owner (gist): keep a previous version so the mix we have is not lost; it
can be a second version (later: "classic e modern versão dos plugins": modes Classic and Modern, "v2" never user-visible); the current session must not be lost if the
plug-ins change a lot.

- Protected session: `/mnt/dados/gravacoes/uofend-oficial/uofend-oficial.sonora`
  (frozen copy: `Session File Backups/uofend-oficial_CONGELADA_2026-12-20_antes-do-finisher-v2.sonora`).
  It uses AS Track Finisher (2 inserts, Guit RIF L/R), the Main chain and
  many native plug-ins: it must sound the same after every change here.
- **One plug-in id and one state, two modes.** A versioned mode param
  `engine` (`classic` | `modern`) appended to both Finisher descriptors and
  stored in state v3. `classic` = the DSP and profile data exactly as in
  build 0.0.1+20261220112838; `modern` (shown as **Modern**) = role profiles, paths, Learn, Glue.
  A state saved before the change (v1/v2, no `engine` slot) loads as
  `classic` (`absent_value` and port default = classic, because a session
  key it lacks stays at the port default); a new insert is created `modern`
  explicitly by the insert path (S1).
  A visible Classic / Modern selector switches an instance; switching is an
  explicit, undoable act (one undo step), never automatic.
- URIs, UIDs and parameter ids never change (ADR-0011); new params only
  appended.
- **Classic is frozen**: its code moves verbatim into
  `plugins/native/finisher/src/classic/` (and `include/.../finisher/classic/`)
  in a refactor-only commit first (no feature in the same commit), edited
  afterwards only for security/crash fixes (and the behaviour-neutral
  seams of ADR-0356 s.18: setters whose default is the frozen constant,
  Classic proven bit-identical); its profile data is a **copy**
  (`data/classic/profiles_track.json`, `profiles_master.json`), never
  shared with the Modern files. Modern lives in its own files.
- Tests written FIRST (RT-bug style, before any Modern code, in PR1):
  (a) `native_finisher_classic_golden`: the protected session's Track
  Finisher and Finisher settings (extracted into a fixture) rendered on a
  deterministic signal with today's build -> golden; after the change
  residual <= 1e-6 abs (0.01 dB level);
  (b) `native_finisher_state_migration`: state blobs saved by today's build
  (v1 and v2 fixtures committed) load as `classic` with every param equal,
  and save/reload as v3;
  (c) `native_finisher_classic_isolation`: a Modern profile data edit (test
  writes a modified Modern table) leaves Classic output bit-identical.
- **Merge gate for every PR of this plan** (run by the tester, output in
  the PR; the PR does not merge without it): render the official session
  offline (staged copy, via `measure.render`/`bounce.mix` on a copy, never
  the original file) with the new build and compare with
  `Bounced Files/...-03m33s802_11` using `sonora-analyze compare` (or the
  scratch scripts until PR2a lands): 1/6-octave spectrum per band
  <= 0.1 dB (bands > 16 kHz excluded: MP3 codec), LUFS +-0.05 LU, LRA
  +-0.1 LU, TP +-0.1 dB. Stricter, preferred: a WAV bounce of the same
  range by today's build as the baseline, compared at <= 1e-6 / 0.01 dB.
  Outside tolerance = the PR does not merge.

## 0. GOAL and end-to-end acceptance (owner, 2026-12-20; overrides everything below)

Owner (verbatim): "O goal dessa tarefa é pegar o backup cru da gravação do
uofend jogar em uma nova sessão na pasta gravações só com as tracks e com
isso chegar no resultado que chegamos agora só usando os plugins e sem
vários eqs, vários buses..."

The task is done when this test passes, not when the slices merge:

1. **Raw material**: `/home/alexandre/uofend-sonora-os-0547_sessao-original_backup-2026-12-16.zip`,
   read-only, extracted to a scratch dir. The original session folder
   `/home/alexandre/Sessions/uofend-sonora-os -0547/` is never opened for
   writing, never used as output.
2. **New session** `/mnt/dados/gravacoes/uofend-rack/` (fails if it exists;
   suffix `-2`, `-3`... for reruns): only the raw audio tracks as plain
   tracks, the same regions/edits as the backup (see 6), no inserts, no
   sends, no EQ/compressor chains. Buses: Main, plus **one** shared `Sala`
   return (section A.4 keeps it; one AS Reverb on it, from the `room`
   recipe, is the only non-rack plug-in, and the only send per strip is the
   recipe's room send). Bus-roles (`drum_bus`, `guitar_bus`, `vocal_bus`)
   need a summing bus each: at most 3 group buses + Sala; strict minimum
   recorded in the count below.
3. **Processing**: only AS Track Finisher instances, one per kept strip,
   one per group bus, `mix_bus` on Main; role chosen per strip; Learn run
   once per instance over the whole song (or the region the tool picks);
   then nothing hand-tuned. Any manual touch is listed in the result.
4. **Acceptance** - bounce of `uofend-rack` (same range 00:04.465-03:33.802)
   versus the hand-made bounce
   `/mnt/dados/gravacoes/uofend-oficial/Bounced Files/uofend-sonora-os -0547 Bounce 00m04s465-03m33s802_11.mp3`
   (MP3: comparison done on both decoded to 48 k float; the MP3's codec
   loss above ~16 kHz is excluded: bands > 16 kHz not scored). The
   official session is the structural reference. Measured with layer 1
   (`sonora-analyze compare`), tolerances (defaults; tightened by the
   researcher's role-profile file, never loosened without the owner):
   | Measure | Tolerance |
   |---|---|
   | 1/6-octave spectrum (LUFS-normalised), 40 Hz-16 kHz | mean abs distance <= 1.5 dB; no band > 3 dB |
   | Integrated LUFS | +-0.5 LU |
   | LRA | +-1.0 LU |
   | True peak | <= -1.0 dBTP and within +-0.5 dB of the hand bounce |
   | Per-section loudness (intro, verses, choruses, slow part 100.5-129.5 s, end) | each +-1.0 LU |
   | Mono-sum loss (per band <150, 150-400, 0.4-2k, 2-8k, >8k) | each +-1.0 dB |
   | L/R balance per band | each +-0.5 dB |
   | Crest (whole and per section) | +-1.0 dB |
   **Simplification goal (graded; owner, 2026-12-20: "a ideia é que o
   plugin modern consiga eliminar grande parte dos buses e dos EQs
   empilhados")**: Modern replaces most of the hand-made buses and stacked
   EQs. Graded at acceptance (G4 prints both columns):
   | Count | Hand-made | Rack session target | Gate (>= 70 % fewer) |
   |---|---|---|---|
   | Buses (incl. Main and Out 1) | 22 | **5**: Main, Sala (shared return), Drum Bus, Guitar Bus, Vocal Bus (-77 %) | <= 6 |
   | AS EQ inserts | 72 | **0** (all folded into profiles, section C2) (-100 %) | fails above 20 (21 EQ inserts) |
   | All inserts | 169 | one Track Finisher per kept strip/bus + Finisher on Main + 1 reverb on Sala (about 35) | reported |
   | Sends | as saved | <= 1 per strip (room) | reported |
   | Tracks / regions | 39 / 1,150 | kept raw tracks / same regions | reported |
   No EQ insert after Track Finisher Modern: an EQ the owner adds later
   for taste is the owner's, never part of the acceptance.
   **Final word: the owner's listening.** Passing the numbers is reported
   as "within tolerance", never "same" or "perfect".
5. **Role assignment**: by default the tool assigns from the track name
   and group (`CX*` -> snare/snare layer, `BMB*` -> kick, `T1-3` -> toms,
   `CH` -> hats, `OVERS` -> overheads, `Baixo*` -> bass, `Gtr Base*` ->
   guitar_base, `*RIF*`/`Rif` -> guitar_double, `Solo` -> guitar_lead,
   `Clean` -> guitar_clean, `Voz` -> vocal_lead, `Voz Harm*`, `Voz 2/4/6`
   -> vocal_backs, `Voz3/voz5` -> vocal_texture, `Teclado*` -> keys) from a
   mapping file `roles.json` the tool writes first; analysis (layer 1
   spectral class) only flags a name it does not know or a mismatch; the
   owner may edit `roles.json` and rerun. No silent guess: an unmapped
   track stops the tool with its name.
6. **What the plug-in alone cannot reproduce, and how it is handled**:
   | Part of the hand mix | Handling |
   |---|---|
   | Region edits, comping, fades, clip gain (owner's edit work) | Not a mix job: copied as they are from the backup's edit (the tool keeps the playlists). If the backup predates those edits, the gap is listed and the edited session's regions are copied instead (read-only) - owner decides which, default: the official session's regions |
   | Muted tracks (BaixoM, Caixa Estalo path; the raw base guitar strips Guit L/L2/R/R2 are imported as `guitar_base` since the rack-vs-hand-mix gap note, 2026-12-21, section 5.3 item 1; the `.dup1` guitar copies stay skipped) and reference strips (guia, Mix) | Not imported (muted) / path disabled by default; counted in the metric |
   | Fader and plug-in automation rides (Voz 5 lanes, Gtr Base Match 10 lanes, riffs, drums) | Recipes do not carry rides. The tool copies the **volume** lanes as they are (performance, not processing; they stay manual); EQ-band lanes move onto the Track Finisher's taste-layer bell params (C3); other plug-in-parameter lanes are mapped to the equivalent stage param where one exists, else reported per section. If a section fails by > 1 LU, the first fix is a rack macro lane (Amount/Body) written by the agent, recorded as a manual touch |
   | Static fader balance between strips | Not copied: comes from each recipe's level-re-mix target and Learn. This is the main risk to the LUFS/per-section numbers. Default `--gain zero`. Opt-in `--gain role-level` (tools/rack-role-gain.json): one PROPOSED static trim per role = (the Level re mix column, relative to the lead vocal) minus the rack's current relative level (gap note section 5.1), rounded to 0.5 dB; plain gain-staging, no hand-mix fader value. G4 must be re-run with `--gain role-level` and the Loudness stage (Master `loud`, PR #1354) before any claim about the gap |
   | Pans | Copied (arrangement, not processing) |
   | Track-specific resonance notches (Q 16-18), cancelling moves, automated EQ bands | Reproduced: loaded from this song's extractor output into the profile's **Session taste layer** (C3); 0 EQ inserts. Automated bands become the layer bell's automation lane on the Track Finisher param |
   | Snare layer tracks CX/CXVerb/CX.dup2 | Imported as tracks with `snare` role, Layer paths per A.5 catalogue |
7. **Slice G4 - acceptance session builder** (`tools/build-rack-session`,
   via the agent/apply path of 11b layer 3, never by writing the session
   file by hand): unzip backup to scratch -> create the session -> import
   raw tracks, regions, pans, volume lanes -> write `roles.json` -> insert
   the racks (`finisher.apply` with Learn) -> create Sala + room sends ->
   bounce -> run `sonora-analyze compare` against the hand bounce ->
   print the table of 4 and the simplification counts. Agent: tester with
   plugin-engineer; **L / med / sonnet** (writes only a new session folder;
   a mistake breaks this test, not Sonora). Starts after PR2 and PR4 (needs
   `finisher.apply`, `render.*`); until PR4, a fallback through existing
   `insert.add` / `insert.set_params` / `send.add` / `bounce.mix` tools is
   allowed. Its output goes in PR2's description when available, and the
   owner's listening is requested by the coordinator with the bounce path.

## 0b. Measured role targets, path priority and caveats (from `brain/research/2026-12-20-role-profiles-from-the-mix.md` / `.json`)

Source of every number below: the researcher's file (window 115-170 s
music time, plus verse 30-75 s and toms 5-75 s). The full 1/6-octave
curves live in the `.json`; S2's extractor reads them from there, the plan
only fixes targets and tolerances.

### Per-role targets (role level re full mix in LU, linear chain; tone = finished minus raw at equal power, Main active, dB per band sub/bass/lowmid/mid/pres/air; crest400 and LRA raw -> finished; L/R corr)

| Role | Level re mix | Tone delta (sub, 60-150, 150-400, 0.4-2k, 2-6k, 6-16k) | Dynamics | Width |
|---|---|---|---|---|
| snare | -5.1 | +4.7, +5.2, +3.4, -3.0, +4.1, +4.8 | crest 24.3 -> 17.0, LRA ~ | corr 0.99 -> 0.94 |
| kick | -12.5 | -1.0, +0.5, +6.6, +6.3, +8.2, +10.2 | crest 13.8 -> 14.9 | mono |
| toms | -35..-40 (estimated) | -8.1, +0.5, -0.8, +1.5, -5.3, -7.4 (5-75 s) | LRA 11.5 -> 5.0 (gate) | 0.45 -> 0.34 |
| overheads | -11.4 (section crescendo is performance) | -17.3 (cut), -0.5, +2.5, -4.6, +0.1, -1.6 | untouched | corr 0.27 -> 0.66, S/M -4 dB |
| drum_bus (drums whole) | -5.8 | -2.4, -0.9, +5.0, -1.3, +3.8, +0.2 | crest 15.2 -> 14.0 | S/M 2-8k -6 dB |
| bass | -11.1 | +14.5, -0.7, +2.7, +8.7, -0.1, -7.9 | LRA 5.8 -> 2.5 | mono |
| guitar_base | -6.3 | +6.8, -0.6, +3.4, -0.9, -0.4, -1.0 | LRA 8.3 -> 6.2 | corr 0.00 -> 0.27, S/M <150 -8.9 |
| guitar_double (riffs) | -4.0 | (sub +5.6 = empty band, not a target), +10.6, +9.4, +0.6, -3.5, -8.1 | crest 12.6 -> 11.4 | S/M <150 -10.6 |
| guitar_lead (solo) | -4.7 | (sub unreliable), +1.9, +2.1, -1.1, +1.4, -13.6 | LRA 15.4 -> 13.8 | mono -> corr 0.94 (echo) |
| guitar_clean | -16.1 (finished only) | not measured | - | - |
| vocal_lead | -3.0 (S3; -2.2 window) | -4.0, (60-150 cut by HPF), +1.0, -2.5, +9.8, +4.9 | LRA 15.5 -> 10.0 | mono -> 0.94 |
| vocal_backs | -19.6 | -7.4, -16.6 (HPF), 0.0, -3.1, +7.8, +3.8 | LRA 25.6 -> 20.4 | corr 0.92 -> 0.99 (narrower) |
| keys | -3.2 (sections -2.7 / -7.0 by automation) | HPF ~198, +5.5, +0.6, +3.3, +1.3; 8-13 kHz cut | crest 9.4 -> 11.1 | mono |

Level column rule (2026-12-22, section 11f): every level is `level_re_mix_nomain_lu` (Main bypassed, linear) of the research JSON. Where a row differs from `roles.<key>.all` the cell is a section value: vocal_lead -3.4 is `vlead.verse` (window 20-90 s; `all` -2.2 and `s3` -3.0 are bleed and an onset, see 11f.4), guitar_lead -4.7 is `solo.s1` (`all` -5.1), vocal_backs -21.2 is `vback.verse` (window 20-90 s; `all` -18.8 and `s3` -19.6 are bleed and an onset). The level loop of 11f scores the `all` (115-170 s bounce clock) values, except vocal_lead, which scores `vlead.verse` (-3.4) over its own window 20-90 s (11f.4 amendment 2026-12-22; the earlier s3 window 150-170 was wrong); the `_main_` values differ by up to 1.4 LU and are informational.

Acceptance tolerances per role (G4 renders each role's stem in the rack
session and the hand session, same window, same method as the
researcher): level re mix +-1.0 LU (toms: reported only, estimated
target); broad-band tone delta +-1.5 dB per band, scored only where the
raw band holds energy (a band more than 30 dB under the raw stem's
loudest band is "cut here" and only checked for being cut, never as a
gain); crest400 +-1.0 dB; LRA +-1.0 LU; corr +-0.05 and side/mid +-1.5 dB
per band. Whole-mix tolerances of section 0 unchanged.

### Parallel-path priority (measured; nothing is dropped)

Owner rule stands: every path of the hand mix exists in Modern; priority
only orders the work and sets default amounts.

| Priority | Paths (measured effect) | Default amount in the profile | Built in |
|---|---|---|---|
| Essential | Voz Smash (lead -3.1 LU without it, backs -5.6 LU), Baixo Sub (-1.6..-1.9 LU), Gtr Sub (the guitar base's only low end, +9 dB 20-60 Hz), Gtr Punch (-1.0..-1.1 LU), Baixo Grit (tone: +7.6 dB at 0.4-2k) | as mixed | S1 first stage set, S2 first profiles: vocal_lead, vocal_backs, bass, guitar_base |
| Medium | Caixa Punch (0.3-0.4 LU), Bateria Smash (0.5-0.6 LU), Gtr Presence (0.4-0.5 LU) | as mixed | second: snare, drum_bus, guitar_base presence |
| Cosmetic | Caixa Verb (0.1-0.2 LU), Gtr Body (0.1 LU), Sala sends (0-0.3 LU per role) | as mixed in the acceptance (reproduction), low in a fresh instance on a new song (path level -6 dB under the hand value, macro Space raises it) | third |
| Unmeasured | Guit Corpo / Presenca (Guit bus sends), Caixa Estalo (muted), Baixo bus EQ alone | as mixed (Estalo off, as saved) | with their role |

Order of slices follows: S1 builds the path runner with the essential
stage kinds first (compressor, multiband sub, saturation / Neural Tube,
transient, mono), then medium (reverb inside a path), then cosmetic; S2
writes profiles in the order vocal_lead, vocal_backs, bass, guitar_base,
then snare, drum_bus, kick, guitar_double/guitar_bus, then the rest.

### Generic vs recording split (C2/C3 checked against the file)

- Confirmed **generic** (measured as role-level, large and consistent
  across windows): bass sub +14.5 dB (the 44 Hz bell, A.9) and +8.7 dB
  mid from the grit path; vocal presence +8..+10 dB at 2-6 kHz (both
  windows); riff low-mid lift +9..+11 dB at 60-400 Hz; kick click
  +6..+10 dB above 150 Hz and the sub scoop under 40 Hz; overheads and
  drum highs narrowed 4-6 dB side/mid; snare 64 Hz and 160-200 Hz +8 dB.
- Moved to **recording** (taste layer, Learn re-measures): the riff
  sections' extra 4 dB of low-mid in the full section (automation lanes),
  keys' section level drop (automation), the vocal +15 dB at 3.2 kHz
  peak beyond the +8..+10 generic part (large because the raw vocal is
  quiet there), all Q16-18 notches (as before).
- **Never a boost**: "cut here" bands (riffs +21..+23 dB at 20-32 Hz, solo
  sub, vocal 60-150 Hz under the HPF, overheads sub, keys above 8 kHz):
  the profile stores them as filter corners, not gains; a validator rule
  in S0 rejects a target gain in a band marked `cut`.

### Caveats and BACKLOG-style notes (for the coordinator's chore PR; this plan does not edit BACKLOG.md)

- [ ] Main chain is non-linear (bus comp, clip at -10.2, limiter +7.5 dB in): role stems do not sum to the mix and Main-active stem levels differ 0-2 LU from linear ones; targets above use the linear chain for level and Main-active for tone; G4 compares stems by the same method, never by summing.
- [ ] Toms level re mix is an estimate (-35..-40 LU from faders); a joint toms+full-mix window render is needed before toms are graded (researcher).
- [ ] Measurements cover 115-170 s plus 30-75 s and 5-75 s only; G4 must render the whole song and the five sections before the per-section tolerances are final (researcher).
- [ ] Guitar clean has no raw/finished pair; measure before its profile ships (researcher).
- [ ] Path-level figures are incoherent-subtraction estimates; Baixo Grit's negative loudness effect (phase / Main interaction) is unresolved: S2 checks the grit path's polarity/latency alignment against the hand render (dsp-engineer).
- [ ] Engine bug check: a session whose strip filters are all `on=false` (edited in JSON) loads and bounces silence; with `on=true` and moved corner it plays. Route to rt-engineer with the bisection note in the research file, regression test first.
- [ ] Engine bug check: the first offline bounce after loading a session with plug-ins is nearly silent (peak 0.0019 vs 0.237); G4 and the section 00 gate do a warm-up bounce until fixed; route to rt-engineer, regression test first.
- [ ] `sonora-ui --open <file>` refused on a headless engine that already loaded the folder session: tooling note for G1 (`render.subset`).
- [ ] Nothing was listened to; the large deltas (riff low-mids, bass 40 Hz, vocal 3 kHz) are confirmed only by the owner's listening (E3).

## 1. Goal and user experience  (architect)

Owner correction (2026-12-20, verbatim): "nós já temos o plugin que é o AS
Track Finisher, não crie novos plugins repetidos que fazem quase a mesma
coisa, vamos trabalhar no que temos". **No new plug-in.** The roles become
profiles of the existing **AS Track Finisher** (`plugins/native/finisher`,
track variant, `org.sonora.finisher_track`); the Main chain becomes what
the existing **AS Finisher** (Master) can do within ADR-0356 plus a small
explicit amendment.

The user drops AS Track Finisher on a raw strip, picks the profile (new
role profiles: Snare, Kick, Toms, Hats, Overheads, Drum Bus, Bass, Guitar
Base, Guitar Riff, Guitar Lead, Guitar Clean, Vocal Lead, Vocal Texture,
Vocal Backs, Vocal Bus, Guitar Bus, Keys, next to today's seven), runs
**Learn** once, and hears the finished role: the existing spectral finish
plus the parallel paths the hand mix built with buses (body / presence /
sub / punch / grit / smash / verb) as new stages inside the plug-in, with
level match on. On Main, AS Finisher with a profile and its (amended) glue
stage. A shared Sala return stays the one reverb outside.

Out of scope: copying any proprietary preset or any artist's or brand's
settings; the song's automation (performance); the song's narrow
resonance notches (Q 16-18) as fixed values; stem separation.

### A0. Audit: what AS Track Finisher already does (2026-12-20, main)

| Area | Today |
|---|---|
| Profiles | track: vocal, guitar_electric, guitar_acoustic, bass, drums, keys, strings (`data/profiles_track.json`, schema 1: spectrum target points, band limits, tonal, air_max_db, dynamics {threshold, ratio, attack, release, max_gr}); master: balanced, warm, bright, acoustic, electronic, rock |
| Stages | Tonal Trim's blocks (fixed hop grid, 24 ERB bands, decider, linear-phase FIR) as a feed-forward spectral finish; WidthStage, AirStage, BalanceStage (Master: Mid/Side; Track: one curve); Dynamics (gentle compressor); loudness match (`level_match`, ADR-0356 s.4); true-peak ceiling `ceiling_dbtp` (s.5); Low Cut on by default (s.10); no boost under 60 Hz anywhere (s.9) |
| Params | depth, range, speed, low, high, open, dynamics, match, target (Profile or a loaded File), profile, level_match, low_cut, low_cut_hz, ceiling |
| State | `state_version` 2 (ADR-0356 s.3; `absent_value` carries old sessions) |
| CPU | class C (ADR-0011 3.5), p99.9 53 us/instance stereo (quality.json, 2026-11-29) |
| Tests | finisher suite: contract, determinism, dynamics, level, low cut, nonfinite, open, profile distinction/slopes/validation, rt, spectral, stereo, sub guard, target file; finisher_track golden suite |
| Editor | Finisher faceplate with Profile selector (editor_tests) |

What the hand mix did that it does not (the gap):
1. **Parallel paths** with their own processing and level (sub, body,
   presence, punch, grit, smash, snare verb): none today; the Finisher is
   one serial chain.
2. **Character processing**: saturation (Saturator, Neural Tube, Tube),
   transient shaping, FET/opto/hard compression (ratios 4-12 with makeup
   +8..+17 on the smash/verb paths), gate, de-esser, limiter-as-shaper on
   the snare, multiband sub control, Bass Mono, short room/plate reverbs,
   echo. Today: one gentle compressor (max_gr 3-5 dB).
3. **Per-piece drum roles** (kick, snare, toms, hats, overheads, drum bus):
   today one `drums` profile.
4. **Boosts under 60 Hz**: bass bus 44 Hz +12, Main 42.5 Hz +8.3, kick
   62 Hz +2. ADR-0356 s.9 forbids any boost under 60 Hz. See A.9.
5. **Level re mix** (each role's balance in the mix): today level match
   keeps in = out; a role's target level re mix is new (an optional output
   trim from the profile, off when level match is on).
6. **Main polish** (tape, bus compressor 60 % mix, clip into limiter,
   stacked EQs): AS Finisher Master is "rumble and headroom, never polish"
   (s.9 consequence). See A.9.

### A. Architecture decision (ADR-0356 amendment, travels with the contract PR)

Options (cost later, not elegance):
1. **Extend AS Track Finisher** (chosen, owner order): role profiles in the
   existing profile data, parallel-path stages added to the Finisher core,
   built from the existing native kernels (`sonora_native_compressor`,
   `_saturator`, `_tubeneural`, `_transient`, `_gate`, `_deesser`,
   `_multiband`, `_bass_mono`, `_reverb`, `_delay`, `_eq` libraries) behind
   the SDK `Processor` interface, created at `prepare()`; Tonal Trim's
   blocks stay the tonal stage and Learn's engine. + One plug-in id, one
   editor, sessions and tests carry over. - The Finisher core grows; must
   be split into files and kept within the CPU class.
2. New plug-in "AS Track Finisher": **rejected by the owner** (duplicates
   Track Finisher).
3. Session-level Mix Template only (buses/sends/inserts): rejected as the
   product (it rebuilds the 22-bus clutter the goal removes); kept only as
   the thin acceptance-session builder of section 0 (G4) that places
   Track Finishers, the Sala return and sends.
Also rejected: a parallel recipe mechanism (separate JSON graph format):
the recipe idea survives only as an **extension of `profiles_track.json`
/ `profiles_master.json`** (schema 1 -> 2: a `paths` block per profile).

A.1 Adapting vs reproducing. Path params are **fixed** (topology, ratios,
attack/release, drive, crossovers, verb character) or **relative**
(thresholds, input gains, path levels, broad EQ), each relative value
written against the profile's stored `reference` measurement of the raw
strip it came from. "As mixed" resolves against the reference (the
reproduction test); **Learn** measures the new track (layer 1, 11b) and
resolves against it; the tonal stage keeps doing what Tonal Trim does,
toward the role's spectrum target. Learn never adds narrow notches.

A.2 Real-time. Path processors and buffers created and prepared in
`prepare()` (non-RT), fixed maxima (<= 6 paths, <= 6 stages per path);
`process()` runs them in order and sums with smoothed levels; no alloc,
lock, throw, log, file. Learn results reach the audio thread as a
precomputed parameter set through a preallocated double buffer and an
atomic index. Invalid profile data fails `prepare()` (loud) and is caught
earlier by the build-time profile validation test.

A.3 Latency / PDC. The tonal stage's linear-phase FIR already sets the
Finisher's latency; paths are delayed to the longest (delay lines from
`prepare()`), reported latency = max. Profile change is a non-RT
reconfiguration (ADR-0011). Multiband linear phase and limiter lookahead
in paths are the new contributors; measured in S1 (unverified now).

A.4 Shared space: the Sala room stays a shared return (one AS Reverb on a
bus); the profile carries a suggested `room_send_db`; internal short
spaces only where the hand mix had a dedicated path (snare verb, drum
smash verb, guitar presence verb, vocal/solo echo).

A.5 Stereo and groups: bus-processed groups get bus profiles (Drum Bus,
Guitar Bus, Vocal Bus) on a summing bus; Bass Mono and Width stages only
on stereo input (validated).

A.6 CPU class and eco (ADR-0011 3.5). Track Finisher is class C at 53 us.
Paths add cost; each heavy profile declares an `eco` variant (no
oversampling, Saturator instead of Neural Tube, internal verb off ->
room send). A profile over class C ships only with eco meeting it, or is
gated off. Unverified: measured by S1's bench.

A.7 Naming: no new name; profiles named descriptively in our words
(en/pt like today's `name` blocks); no brand, artist, band or song name
in ids, strings, data, docs. Plug-in ids/URIs/UIDs and param ids
unchanged; new params appended.

A.8 State: `state_version` 2 -> **3**, with the `engine` mode of section 00 (old state or missing key -> `classic`, new insert -> `modern` set explicitly, S1). New params (path macros: Body,
Bite, Smash, Space; `learn_*` bias slots, fixed size; `paths_on`) carry
`absent_value`s that make a v2 state sound exactly as today (paths off,
bias 0). Shipped profiles are immutable per version (`profile.version`);
a change ships a new id version and the old one stays embedded.

A.9 Amendment of ADR-0356 sections 9 and Master role (explicit
decisions):
- s.9 "no boost under 60 Hz" is **amended for Modern only** (owner,
  2026-12-20: "os boosts abaixo de 60hz continuam, nada fica fora");
  Classic keeps it unchanged. Modern reproduces the 44 Hz +12 dB bell
  with HPF 25 Hz (bass), 42.5 Hz +8.3 dB (Main, `dense`), the Gtr Sub
  path lows and the kick lows. Safety rails are measured limits, not a
  ban: (1) any boost under 60 Hz requires an HPF in the same stage at or
  below half its frequency; (2) total low-end gain under 60 Hz is capped
  per profile (data field `low_boost_max_db`, default = the largest
  hand-made value + 1 dB) and counted inside level_match, so the output
  loudness does not move; (3) the true-peak ceiling stays last; (4) a
  test per role asserts (1)-(3). Written in the ADR-0356 amendment of
  slice S0.
- Master stays "rumble and headroom". Default amendment kept small: AS
  Finisher (Master) gains one optional **Glue** stage (the existing bus
  compressor kernel at mix 60 % + the existing tape kernel, off by
  default, on in a new master profile `dense`), and its existing true-peak
  ceiling replaces Clip + Limiter (input drive via the existing `target`
  loudness). The six stacked Main EQs are **folded** into the
  `dense` profile's tonal stage (section C2), sub-60 Hz boosts included
  (amended s.9 for Modern); narrow and taste moves go to its Session
  taste layer (C3). Nothing stays out. Stereo
  Lock on Main is **not** inert: amounts are 0 (no narrowing) but the
  per-band L/R **balance** is on in bands 4-6 (2-8 k, 8-12 k, > 12 k;
  threshold 0.2 dB, attack 40 / release 300 / window 100 ms; measured 1-2
  dB per channel above 2 kHz, peaks 3.5 dB). Decision: reproduced by a
  **Stereo Balance stage** in the Modern Finisher built from the existing
  AS Stereo Lock kernel (`sonora_native_stereo_lock`, ADR-0383; no new
  DSP), configured per band from the profile data, in `dense` (bands
  4-6, as saved) and in `guitar_base` (bands 2-5, max 2/3/3/4 dB, attack
  7.8 / release 259 ms; the riff-entry `bN_max`/`bN_balance` lanes move
  onto the stage's params). Rejected: keeping AS Stereo Lock as an insert
  on Main (one more insert, and the guitar_base one would need a second
  insert, against the 0-extra-insert goal). Acceptance counts unchanged:
  no insert besides Track Finisher / Finisher and the Sala reverb.

## 2. Design  (visual-designer)

The existing Finisher faceplate gains: the new profiles in its Profile
selector (grouped Drums / Bass / Guitars / Vocals / Keys / Bus), a Paths
row (one small level fader + on per path, names from the profile), the
four macros, Learn button with progress and a "what Learn moved" list,
latency readout, room-send hint; Master: Glue on/amount. Skill
`faceplate-design`. Deliverables: `docs/plugins/` Finisher page section;
no committed screenshots.
Acceptance: every new control listed with range and param id; reviewed by
ui-engineer before S5.

## 3. Contracts and integrations  (architect + plugin-engineer)

Contract PR (PR1): **amendment of ADR-0356** (new sections 11 "Role
profiles and parallel paths", 12 "Glue on Master", 13 "Learn", 14
"Measurement report and agent tools"), asked of its owner (plugin-engineer
for the Finisher); no new ADR unless the coordinator rules the agent-tool
part needs its own (then ADR-0384, last on main ADR-0383).
Deliverables / paths (all inside the existing module):
- `plugins/native/finisher/data/profiles_track.json`,
  `profiles_master.json`: **schema 2** = schema 1 + optional `version`,
  `paths[] {id, name, level_db, rel, enabled, stages[] {kind (stable
  native plug-in id), params {id: value | {rel, ref}}, requires_stereo}}`,
  `macros[] {id, bindings[] {path, stage, param, curve, amount}}`,
  `reference {rms_db, crest_db, spectrum}`, `level_re_mix_db`,
  `room_send_db`, `eco`, `provenance`. Schema-1 files stay valid.
- `include/sonora/finisher/profile.h` extended (fixed-size `PathSpec`
  arrays); `json_reader.h` reads schema 2; validator in
  `profile_validation` extended (kind exists, param ids in the kind's
  descriptor, ranges, maxima, macro bindings resolve, stereo stages).
- new `include/sonora/finisher/path_factory.h` - interface
  `PathFactory::create(kind)` (DI; real one links the native libs;
  `tests/fake_path_factory.h` records what was built).
- new `include/sonora/finisher/learn.h` - `Bias resolve(const Profile&,
  const MeasureReport&)` pure function on the layer-1 report (11b).
- params appended + `state_version` 3 with `absent_value`s (A.8);
  descriptor table in `param_tables.cpp`.
- layer-1 and agent-tool contracts (11b S0b) in the same PR.
Reserved numbers: ADR-0356 amendment (no new number by default); Finisher
`state_version` 3 (both descriptors); profile data schema 2; SSP v1 new
tool schemas (coordinator reserves a protocol bump only if SSP needs one).
Acceptance: existing finisher tests unchanged and green (v2 state and
schema-1 data sound identical: golden residual <= 1e-6); new
`native_finisher_role_contract`: one example role profile (snare)
parses and validates against the fake factory; 12 malformed profiles fail
with named errors; `resolve()` on the reference report = zero bias; state
v2 -> v3 round trip. Under 2 s.

## 4. DAW core  (rt-engineer)

N/A for the plug-in (state is an opaque blob). The engine side of
`render.subset` / `render.solo` is slice G1 (11b).

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)

### C. Role catalogue from the reference session

Strip chains in order; key params. "rel" = becomes relative in the recipe.
Narrow notches (Q >= 6 and |gain| >= 6 dB) are **not dropped**: they go to the
profile's Session taste layer (C3), flagged recording-specific.

| Role (recipe id) | From strips | Paths and chains |
|---|---|---|
| `snare` | CX.Tratada (+ sends Caixa Punch -7, Caixa Verb -8, Caixa Estalo -8.6 muted, Sala -4) | **main**: EQ (200 +6 Q1.5, HS 5k -2) -> EQ (400 +3.1, 1.6k +1.7, HS 9k +4) -> Transient (att +5, sus +3) -> EQ (400 +2, 800 -2.2, 1.6k +2.5, 4k +4) -> Comp (thr -20 rel, 4:1, 20/100, +3) -> Limiter (ceiling -11 rel, 1 ms la) -> Comp (0.13/494 ms, +1.8). **punch** (-7): Comp (-32 rel, 5:1, 25/100, +8) -> EQ (HPF 64, 200 +8.9, LS +7.4). **verb** (-8, bus -9.6): EQ (1.06k +13, 7.6k +13, HPF) -> Comp (12.8:1, 0.06/15.6, +16.7) -> Reverb (100 %, decay 1.21, size 0, low cut 248, high cut 12.8k). **crack** (Estalo, muted in final: path disabled by default): EQ (HPF 132, 8.6k +8.3, HS 6k +2, 283 +5.7) -> Comp (0.58/51, 4.45:1) -> Transient (-9/-5.6) -> Reverb 55 %. Room send -4. |
| `snare_layer` | CX / CXVerb / CX.dup2 (extra snare voicings) | **ambience** (CX/CXVerb): Gate -> Tube EQ (HF boost 9.3 / atten 19) -> Saturator 15 -> Reverb (predelay 39, decay 1.7-2.1, 21-22 %) -> Chorus (3 voices) -> EQ (3.7k -2.5) -> Opto. **body** (CX.dup2): Gate -> EQ (317 +11.9 Q3.9, 3.15k +6.7, HPF 74, LPF 10.6k) -> FET (in 11.2, ratio 4, 1.25/100) -> Opto (PR 66, +9.3). Recommended default: ship as a disabled-by-default path pair inside `snare` ("Layer"), one recipe fewer. |
| `kick` | BMB.dup1 (+ Bateria Punch send 0) | **main**: Gate (thr -14 rel, key HPF 83, hold 120) -> Comp (-14 rel, 4:1, 6/80, +3) -> EQ (HPF 30, 62 +2, 578 -2.5, 1.09k -2.5, 3.9k +1.5, HS 5.5k +2, LPF 16k) -> EQ (42 -3.3, 84 -7, 31 -2.5). **punch** (bus -8.5): Comp (-35 rel, 8:1, 20/60, +6) -> EQ (HPF 40, 65 +2). |
| `toms` | T1/T2/T3 (+ Bateria Punch 0) | **main**: Gate (thr -20.6 rel, 4.4:1, att 1.7, rel 1) -> EQ (HPF 50-70, dip 72-105 Hz -3.5 Q1.2 - freq rel to measured fundamental; T3's 283 -6 -> taste layer). **punch** as kick. |
| `hats` | CH | EQ (HPF 339 /24, LPF 14k, LS 92 -2.7, -6.4 bell) -> Reverb (predelay 58, decay 2.26, 54 %). Level re mix very low (-28.8 fader). |
| `overheads` | OVERS | EQ (HPF 69, LS 116 +5.6, bell +7.4, 2.2k +3.5, HS 9.5k +6.5, 6.5k -4) -> Utility width 55 %. |
| `drum_bus` | Bateria bus (+ Bateria Smash 0, Sala -16) | **main**: EQ (HPF 30, LS 99 +4, 1.2k +2, HS 3.27k +6). **smash** (bus -17.6): Comp (-35 rel, 10:1, 15/80, +8) -> Saturator 2.5 -> EQ (HPF 45, 103 +2.1, 3.5k +3.9) -> Reverb (40 %, decay 1.62, size 0). Room send -16. |
| `bass` | BaixoL + Baixo bus (+ Baixo Sub 0, Baixo Grit 0) | **main**: EQ (HPF 21, LPF 4.5k, 80 -1.5, 900 +6, 2.5k -5) -> Comp (-24 rel, 3.5:1, 25/150, +3) -> Transient (-5/+2) -> [bus] EQ (HPF 25, 44 +12 Q2.5, 80 -1.2, 226 +6 Q7 -> broad Q kept, value rel). (223.8 +4 Q18 -> taste layer.) **sub** (-7.5): Utility mono -> Multiband (x 140, band 1 solo, -30 rel, 3:1, 30/300, +4, linear phase) -> Saturator 4. **grit** (+0.5): EQ (HPF 400, LPF 2.5k, 1k +3) -> Neural Tube (in 9, out -6) -> Comp (-28 rel, 6:1, 10/100, +6). Bus +5.8 dB -> level re mix target, not a fixed gain. |
| `guitar_base` | Gtr Base Match (+ Gtr Body -9, Gtr Presence -8, Gtr Sub 0, Gtr Punch 0, Sala -15) | **main**: EQ (200 +1.5, 340 +3, 800 +1, 126 -2.5) -> EQ (1.3k +2.5, 2.5k -2, 4k -2.8) -> EQ (112 -6, 5k +1, LPF 11.7k) -> Bass Mono (110 Hz, low width 15 %) -> EQ (220 +1.5, 3.1k +3.1) -> Stereo Lock (balance on in bands 2-5, max 2/3/3/4 dB, attack 7.8, release 259; automated max/balance lanes) -> Modern Stereo Balance stage (A.9). **body** (-9): EQ (HPF 110, LPF 1k). **presence** (-8): Multiband (x 90/821/6448, band 3 solo, linear phase) -> EQ (HPF 1.6k, LPF 5.2k, 2.55k -3.2; 3.16k -10.7 Q18 -> taste layer) -> Reverb (predelay 33, 37 %, decay 1.36, high cut 5.9k). **sub** (+1.9): Saturator 7 (x1 90) -> EQ (LS 94 +5.6, 125 +8.3, LPF 1k, HS 1k -24; 527 -19 -> taste layer) -> EQ (589 +10.6 Q7.4, 364 +9.3 Q18: kept only if the researcher's role file shows them structural, else -> taste layer) -> Comp (-21 rel, 4.4:1, 0.9/122, +4) -> Bass Mono 110. **punch** (-8): Neural Tube (in 0.13, out -5.6) -> Transient (+9/-6). Stereo role. |
| `guitar_double` | Guit RIF L / Guit Rif R | Passive EQ (HF atten 16, LF atten 10.6, out +3.4) -> EQ (HPF 89 /30, LPF 5.8k, 419 -5.8, 3.15k -7.2, HS -10.4) -> Comp (-14.7 rel, 4:1, 0.26/52) -> AS Track Finisher (profile guitar, low cut 49.5) -> EQ (3.1k +3.1) -> EQ (225 +5, 600 +3.5, 1.65k -7, 400 -6.5, LPF 8.8k) -> Transient (-2). Mono per side; pan is the user's. |
| `guitar_bus` | Guit bus (+ Guit Corpo -10, Guit Presenca -16, Sala -15) | **main**: EQ (HPF 50, LPF 9.35k, 376 +2.3, 959 +4.7, 1.14k -4.8, 2k -2, HS +4) -> EQ (three Q18 notches -> taste layer, LPF 9k) -> EQ (98 +6.5, LS 110 +5, 523 -7.3 Q6, 880 -4 Q6) -> EQ (1.48k +2.9, 2.96k -2.8, 4.7k -2.6, 1.8k +2) -> Bass Mono 110. **body** (-10): EQ (110-950 band) -> Saturator 8. **presence** (-16): EQ (1.6k-4.3k band, 3.3k -3) -> Saturator 5. Stereo role. |
| `guitar_lead` | Guitar Solo | Gate (thr -19 rel, range -38) -> EQ (HPF 109, LPF 5k, 1.98k +5.8 Q5.4) -> Echo (sync, 19.9 %, fb 6.7) -> Comp (makeup -5.5) -> EQ (2.08k -4.6, 283 -5.3, 1.12k -2.8). Level re mix high (+12 fader). |
| `guitar_clean` | Guit Clean (/ Guitar Clean 2 had none) | Gate (-29 rel, fast) -> EQ (HPF 183 /30; 3.37k -8.8 Q5 -> taste layer). Thin recipe; macro Space adds the room send. |
| `vocal_lead` | Voz (+ Sala -9.6) | Gate (-27 rel, 3:1, hold 40) -> EQ (HPF 144 /30, LPF 12.4k, 259 -5.4; three Q18 notches -14..-21 -> taste layer) -> Opto 2A (PR 55) -> FET (4:1, 0.35/110) -> De-esser (4.47k rel, -27.5 rel, 6:1, range 11.5) -> Echo (7 %, hpf 155, lpf 2.2k) -> EQ (2.25k -2.5, 5.8k -2, 9k -2, LPF 10k; 6.75k -15.8 Q17 -> taste layer). |
| `vocal_bus` | Vozes bus (+ Voz Smash 0, Sala -15) | **main**: EQ (HPF 98, 520 -9 Q4, 1.01k -8.5 Q4, 285 -3.5, HS 3k +5, 4.2k +3.5) -> De-esser (7k, -27) -> FET (4:1, in 4.3) -> Neural Tube (in 1) -> EQ (2.54k -3, 6.4k +1.5, 2.31k +2.1, 4.64k +1.7). **smash** (-8): Comp (-34 rel, 8:1, 5/90, +8) -> EQ (HPF 180, 3.2k +2). |
| `vocal_texture` | Voz3 / voz5 (driven, band-limited doubles) | Gate -> EQ (3.2k -4) -> Tube (drive 14-30) -> EQ (HPF 142, LPF 5.75k, 994 +6.9, HS 5k -5.2) -> De-esser (6.9k) -> Comp (-21 rel, 4.2:1, 0.2/940) -> Echo (11.5 %). |
| `vocal_backs` | Voz Harm (terça / sexta), Voz 2, Voz 4, Voz6 | EQ (HPF 180, 3.5k -2.5, HS 7k -2) -> De-esser (7k, -30 rel, 6:1, range 10) -> Comp (-24 rel, 3:1, 25/120). Room send -12 (wetter than lead). |
| `keys` | Teclado bus + its tracks | EQ (HPF 166-198 /30, LPF 6.6-6.9k, 520 -2 Q3) -> Reverb (14 %, decay 0.93) on the main layer. Track bells (Q1-1.4 cuts at 407-3.3k, -2..-6) are recording-specific -> Learn. Room send -14. |
| `mix_bus` | Main | EQ (HPF 20, LPF 17k, LS 35 +0.55, 40 -1.1, 79 -3.9, 252 -2.3, 504 -3.5, HS 2.5k +1.8, out +2) -> Tape (speed 2, bump 40, wow 0.2, flutter 0.1, drive -0.5) -> Bus Comp (thr -11.9 rel, attack 0.3, release 50, SC HPF 120, mix 60 %, colour 34, sag 50) -> EQ (LS 120 -0.7, 42.5 +8.3 Q2.5, 126 -1.8, 1k -3.8, 3k +3, HS 7k +1.2, out +3.5) -> EQ (100 +0.8, 440 +2.6, 6.35k +1.2, 10.2k -4.8, LS 25 +2.9, HS 14k -3.3) -> EQ (63 +2.9, 170 +2.6, 635 -1.2, 2k +2, LPF 18.8k) -> Stereo Lock (attack 40, release 300, window 100, threshold 0.2; amounts 0 = no narrowing, balance ON in bands 4-6 above 2 kHz: acts 1-2 dB, peaks 3.5 dB) -> Modern Stereo Balance stage (A.9) -> EQ (2.31k -2.1, 4.64k -1.7, 6.31k +0.4, 16.3k -0.9) -> Clip (in 0.8, ceiling -10.2, soft 70, link) -> Limiter (in +7.5, ceiling -1 dBTP, la 3, rel 4.5). Learn here folds the six EQs' broad moves into one tonal target; the stacked EQs are not reproduced as six stages. Stays separate from AS Finisher (A). |
| shared return `room` | Sala | Reverb (100 %, decay 1.2, predelay 22, size 55, low cut 220, high cut 7.5k, width 100). Not a role: created by the Mix Template (PR3), sends from recipes' `shared_send`. |
| not recipes | Guit R/L/R2/L2, BaixoM (muted), guia/Mix (reference outputs), automation lanes | Excluded: muted or reference only; automation is performance. |

### C2. Folding the stacked EQs and removing the buses (owner, 2026-12-20)

Tonal stage of a Modern role profile = the Tonal Trim blocks (24 ERB
bands, toward the role's spectrum target, which absorbs the broad moves)
**plus a small fixed set of role bells** (<= 4, Q <= 2, each with a
relative gain resolved by Learn). The profile's target and bells are
computed by S2's extractor from the summed response of every EQ on the
strip and its buses (measured, not typed). Rule per move:
- **Folded into the profile**: broad moves (Q <= 2, or shelves, HPF/LPF)
  that recur on the role or shape its band split; they become the
  spectrum target, a role bell, or a path's band limits.
- **Session taste layer (C3), nothing dropped** (owner, 2026-12-20: "os
  boosts abaixo de 60hz continuam, nada fica fora"): narrow notches
  (Q >= 4 with |gain| >= 4 dB), moves that cancel across stacked EQs
  (kept as the net curve), automated bands (with their lanes). Sub-60 Hz
  boosts are **folded** (Modern amends s.9, A.9).

| Role | Today (EQ inserts on strip + its buses) | Folded into the profile (generic role knowledge) | Session taste layer (recording-specific, flagged; reproduced in the acceptance) |
|---|---|---|---|
| snare | 3 on CX.Tratada + Caixa Punch 1 + Caixa Verb 1 + Estalo 1 + Bateria bus share | 200 Hz body +6, 400 +2..3, 1.6 k +1.7..2.5, 4 k +4, HS 9 k +4, HS 5 k -2 -> target + bells 200/400/4k; punch path HPF 64 + 200 boost -> path band; verb path 1 k / 7.6 k pre-emphasis -> path bells | 800 -2.2 (cancels part of 400), Estalo path (muted) |
| kick | 2 active + 1 bypassed + Bateria Punch 1 | HPF 30, 62 +2 (above 60), 578/1.09 k -2.5, 3.9 k +1.5, HS 5.5 k +2, LPF 16 k; punch path HPF 40 / 65 +2 | 42 -3.3 / 31 -2.5 / 84 -7 stack (kept as cuts in the target only if the role-profile file shows them; default folded as a broad 30-90 Hz dip), bypassed EQ |
| toms | 1 each | HPF 50-70, 72-105 Hz dip -3.5 (relative to measured fundamental) | T3 283 -6 |
| hats / overheads | 1 each | all (broad shelves, HPF/LPF) | none |
| drum_bus | Bateria 1 + Smash 1 | HPF 30, LS 99 +4, 1.2 k +2, HS 3.3 k +6; smash path HPF 45, 103 +2, 3.5 k +4 | none |
| bass | BaixoL 2 + Baixo bus 1 + Grit 1 | HPF 21, LPF 4.5 k, 900 +6, 2.5 k -5, 80 -1.5; grit path 400-2.5 k band, 1 k +3 | 226 +6 Q7 and 223.8 +4 Q18 (`recording`, C3 rule Q >= 4; S2b, ADR-0356 11.5) (44 Hz +12 with HPF 21 now folded: generic bass weight, A.9) |
| guitar_base | Gtr Base Match 4 + Gtr Body 1 + Gtr Presence 1 + Gtr Sub 2 | 200/340/800 lift, 126/112 dip, 1.3 k +2.5, 2.5-4 k -2..-2.8, 3.1 k +3.1, LPF 11.7 k; body path 110-1 k; presence path 1.6-5.2 k, 2.55 k -3; sub path LS 94 +5.6, 125 +8.3, LPF 1 k | 3.16 k -10.7 Q18, 527 -19, 589 +10.6 Q7.4, 364 +9.3 Q18 |
| guitar_double / guitar_bus | Rif 4 each (+ Track Finisher) + Guit bus 4 + Corpo/Presenca 1 each | Passive-EQ tilt, HPF 89, LPF 5.8-9.4 k, 225 +5, 600 +3.5, 1.65 k -7 (Q1.2), 3.1 k +3.1, bus 98/110 low lift, 959 +4.7, 1.14 k -4.8, 1.48 k +2.9; body/presence path bands | three Q18 notches on Guit bus, 523/880 Q6 cuts, automated 200 Hz/low-shelf lanes |
| guitar_lead / guitar_clean | 2 / 1 | HPF/LPF, 1.98 k +5.8 as Q 2 bell, 283 -5.3 / 1.12 k -2.8 | 2.08 k -4.6 Q4.3, 3.37 k -8.8 Q5 |
| vocal_lead + vocal_bus | Voz 2 + Vozes 2 + Voz Smash 1 | HPF 98-144, LPF 10-12 k, 259/285 -3.5..-5.4, HS 3 k +5, 4.2 k +3.5, 2.25 k -2.5, 5.8 k/9 k -2; smash path HPF 180, 3.2 k +2 | Q18 notches (2.2 k -20, 4.4 k -21, 7 k -14, 6.75 k -16), 520 -9 / 1 k -8.5 Q4 on the bus, automated bands |
| vocal_backs / vocal_texture | 1-3 each | HPF 112-216, LPF 2.7-8 k, 3.2-3.5 k -2.5..-4, HS 5-7 k -2..-5, 994 +6.9 (texture) | 2.31 k -21 Q18 (voz5), 5.56 k -10 Q5.9 |
| keys | Teclado bus 1 + 5 tracks 1 each | HPF 166-198, LPF 6.6-6.9 k, 520 -2 | per-track Q1-6 cuts at 231 Hz-3.3 k (recording-specific) |
| mix_bus (`dense`, AS Finisher Main) | 6 on Main | net summed curve of the six (broad part): 170-440 lift, 252/504 dips, 1 k -3.8, 2-3 k +2..+3, 10 k -4.8, HS 14 k -3.3, LPF 17-18.8 k | (42.5 +8.3 and 25-63 Hz boosts now folded, A.9) 2.31 k/4.64 k pair cancelling 2.31 k/4.64 k on Vozes |

### C3. Session taste layer (profile data, Modern only)

Every Modern role profile carries a `taste` block: up to 12 extra bells /
notches / shelves (freq, gain, Q, optional automation lane id), each
flagged `generic` (role knowledge, always applied) or `recording`
(belongs to the source recording). Implemented in the tonal stage's
fixed-size bell bank (no EQ insert, RT-safe, preallocated).
- From this song's extractor output (S2) the layer is filled with every
  move not folded into the generic part: Q16-18 notches, the net curve of
  cancelling stacks, automated bands (their lanes become automation of
  the Track Finisher's taste-bell params). Loading the role "as mixed"
  applies the whole layer, so the acceptance session reproduces the
  hand-made result with **0 EQ inserts**.
- On a different song, `recording` entries are **not inherited
  blindly**: Learn re-measures each one (is there a resonance within
  +-1/6 octave and at least half the depth?) and offers it as a
  suggestion; applied only if found, or if the user accepts. `generic`
  entries apply as usual.
- Classification default: notches Q >= 4 and automated bands =
  `recording`; broad moves recurring in >= 2 strips of the role or in
  the researcher's role-profile file = `generic`.
- Data: profile schema 2 gains `taste[]` and `low_boost_max_db`
  (contract S0); Classic data copy is untouched.

Buses that disappear (their processing lives in the Modern stages of
the strip's Track Finisher): Gtr Body, Gtr Presence, Gtr Sub, Gtr Punch,
Guit Corpo, Guit Presenca, Caixa Punch, Caixa Estalo, Caixa Verb,
Bateria Punch, Bateria Smash, Voz Smash, Baixo Sub, Baixo Grit, Baixo
(bass is one track), Teclado (keys role on each track; summing not
needed), Out 1 (reference outputs only) = 17.
Buses that remain (5): **Main** (AS Finisher `dense`), **Sala** (shared
room return, one AS Reverb), **Drum Bus** (ex Bateria: `drum_bus` role,
smash path inside), **Guitar Bus** (ex Guit: `guitar_bus` role over the
riff doubles), **Vocal Bus** (ex Vozes: `vocal_bus` role, smash path
inside).

Deliverables / paths (existing module `plugins/native/finisher/`, files
split so none passes ~500 lines; `stages.cpp` is not grown):
- `src/paths.cpp` (path runner: build via factory, buffers, latency
  alignment, sum), `src/macros.cpp`, `src/learn.cpp` (bias resolve +
  applying the layer-1 report), `src/glue.cpp` (Master glue stage),
  `src/path_factory_native.cpp` (links the native kernel libs; module
  DAG entry in `tools/module-deps.allow`).
- the role profiles in `data/profiles_track.json` (schema 2), `dense` in
  `profiles_master.json`.
- `tools/session-to-profile.py`: reads a session, emits the draft role
  profile of a strip + its send buses, flags narrow notches, computes the
  `reference` from a render of the raw strip (reproducible, not typed).
- No packaging change (same plug-in ids); `sonora_portable` already
  reaches the finisher; new test targets named `native_finisher_*`.
- `quality.json` per profile CPU, eco variants.
Acceptance: section 7.

## 6. UI  (ui-engineer)

The existing Finisher editor (track and master) gains section 2's
controls bound to the new params; Learn runs layer 1 on the editor's
worker over a chosen region and writes visible params as **one undo step**
(`insert.set_params` group); Role Analysis view in the Mix Assistant
(R1, 11b).
Acceptance: editor test drives every new control and asserts the param;
Learn -> undo restores the previous params exactly.

## 7. Tests  (tester)

`SONORA_DSP_QUICK=1`, each suite < 60 s Release, names `native_finisher_*`,
label of the finisher module (ADR-0007 s.7).
- `native_finisher_role_contract` (PR1, section 3).
- existing finisher suites: unchanged and green (no sound change for
  v2/schema-1).
- `native_finisher_paths_rt`: RTSan + allocation counter over every role
  profile with macro and Learn swaps mid-stream.
- `native_finisher_paths_latency`: reported = measured; two identical
  paths null-test aligned.
- `native_finisher_roles_golden`: per role, deterministic synthetic
  signal, residual <= -90 dB vs golden.
- `native_finisher_roles_level`: level match +-0.5 LU; true peak <= the
  ceiling.
- `native_finisher_learn`: tilted pink noise -> distance to the role
  target down >= 50 %; bias within limits; no notch Q > 1.5; no tonal
  boost under 60 Hz in **Classic** (s.9 test unchanged); Modern: low-end
  rails of A.9 hold (test per role).
- `native_finisher_glue`: Master glue off = identical to today; on: GR
  and mix as set.
- Real material: section 0 acceptance via G4 (not in the gate).
Deliverables: `plugins/native/finisher/tests/`.

## 8. QA  (tester)

- Each role on a strip: play, switch profile, Learn, undo, save, reload
  -> null against a bounce.
- Old sessions with Track Finisher (state v2) open and bounce identical.
- Section 0 acceptance session (G4); E2 on a second song when the owner
  gives one; E3 owner listening is the final word.

## 9. Quality checks

RTSan on the Finisher, rt-safety-auditor on `paths.cpp`, `macros.cpp`,
`learn.cpp` (opus: shared finisher core used by every session today);
CPU per profile in `quality.json`, eco or gate-off; files < 500 lines;
code-review: no duplicate of Tonal Trim or kernel code (link), v2
identity. Docs: Finisher plug-in page, ADR-0356 amendment,
`.claude/context/` finisher entry.

## 10. Code standards

`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`, `design-faceplates.md`; ADR-0008 s.1 (neutral);
ADR-0007 DAG (finisher -> the native kernel libs is a new edge: listed in
`tools/module-deps.allow` in PR1).

## 11. Dependencies and order

### D. Delivery grouped by context

- **PR0 Classic freeze** (S-1, refactor only, merged first; passes the section 00 gate).
- **PR1 contracts**: ADR-0356 amendment + schema 2 + profile/path/learn
  headers + state v3 + fake + tests (S0), measurement report and SSP tool
  schemas (S0b).
- **PR2a analyze** (layer 1: A1-A3).
- **PR2 "AS Track Finisher: role profiles with parallel paths and Learn"**
  (finisher context: S1, S2, S3, S4, S5, S7; S8 Master glue in the same
  PR, same module). First roles: snare, kick, bass, guitar_base,
  vocal_lead + Master `dense`; the rest in the same branch if they pass,
  else one data-only follow-up PR.
- **PR3** Role Analysis view (R1, Mix Assistant context).
- **PR4** agent tools (G1-G3), after PR2a; **G4** acceptance session
  after PR2 (+PR4 or the fallback tools).

| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| S-1 PR0 Classic freeze (refactor only, own PR per code-structure rule): tests (a)(b)(c) first, then move today's code/data verbatim to `classic/`; no behaviour change | refactor-engineer | M | high (shared Finisher, every session) | opus | `refactor/finisher-classic-freeze` | origin/main | `plugins/native/finisher/src/classic`, `data/classic`, tests |
| S0 contract (after PR0): ADR-0356 amendment, `engine` mode param, profile schema 2, profile.h/json_reader/validation, path_factory.h, learn.h, params + state v3, fake, contract test | plugin-engineer | M | high (contract, shared finisher used by all sessions) | opus | `feat/finisher-roles-contract` | origin/main | `plugins/native/finisher/include,data,tests`, ADR-0356 |
| S1 path runner, macros, latency alignment, native path factory, bench | dsp-engineer | L | high (shared Finisher core, RT; v2 sessions must not change) | opus | `feat/finisher-roles/s1-paths` | PR1 | `src/paths.cpp`, `src/macros.cpp`, `src/path_factory_native.cpp` |
| S2 role profiles from the session + extractor tool | dsp-engineer | M | med | sonnet | `feat/finisher-roles/s2-profiles` | PR1 | `data/profiles_*.json`, `tools/session-to-profile.py` |
| S3 Learn as adapter (layer 1 report -> bias, one undo) | dsp-engineer | M | med | sonnet | `feat/finisher-roles/s3-learn` | PR2a | `src/learn.cpp` |
| S4 faceplate spec additions | visual-designer | S | low | haiku | `feat/finisher-roles/s4-spec` | PR1 | `docs/plugins/` |
| S5 editor additions | ui-engineer | M | med | sonnet | `feat/finisher-roles/s5-editor` | S4 + S1 | finisher editor |
| S7 role suites | tester | M | med | sonnet | `feat/finisher-roles/s7-tests` | S1 + S2 | `tests/` |
| S8 Master Glue stage + `dense` profile | dsp-engineer | M | med | sonnet | `feat/finisher-roles/s8-glue` | PR1 | `src/glue.cpp`, `profiles_master.json` |
| G4 acceptance session builder (section 0) | tester + plugin-engineer | L | med | sonnet | `feat/finisher-roles-acceptance` | PR2 (+PR4 or fallback) | `tools/build-rack-session` |

Reviews: code-reviewer opus on S0/S1, sonnet elsewhere; rt-safety-auditor
opus on S1. Order: PR1 -> {PR2a, S1, S2, S4, S8} -> {S3, S5, S7} ->
integrator -> PR2 -> {PR3, G4}; PR4 after PR2a.
Integrator: `integrator` (sonnet), branch `feat/finisher-roles`.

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
- `finisher.apply` - insert/replace an AS Track Finisher with a role, run
  Learn on a region or apply given params; inside the agent's commit.
All read-only tools allowed in Careful; `finisher.apply` needs Full or a
Careful confirm, like other writes.

Delivery (grouped by context): the layer-1 and layer-3 contracts ride in
PR1 with the profile contract (one contract PR, the ADR-0356 amendment with its
sections); layer 1 is PR2a (analyze context) and lands before PR2 (the
rack's Learn links it); layer 3 is PR4 (agent/engine context) after PR2a;
the Role Analysis view joins PR3 (Mix Assistant context) with the Mix
Template.

| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| S0b contract: `measure_report.h` (JSON schema, version 1), `measure.h` API, `role_profile.h`; new SSP v1 tool schemas (`render.subset`, `render.solo`, `measure.file`, `measure.stem`, `measure.compare`, `role.profile`, `finisher.apply`) with fake handlers and a schema test | plugin-engineer | M | high (contract, agent wire) | opus | `feat/role-rack-contract` (same PR as S0) | origin/main | `plugins/analyze/include/sonora/analyze/measure/`, SSP schema dir |
| A1 measurement library + `measure`, `compare`, `role-profile` subcommands | dsp-engineer | L | med | sonnet | `feat/analyze-measure` | PR1 merged | `plugins/analyze/src/measure/`, `app/cmd_measure.cpp`, `cmd_compare.cpp`, `cmd_role_profile.cpp` |
| A2 extensions: `mixbalance --bands/--stems`, `tonematch-drum` hit balance, `guitar-rebuild` layer report, `--section` everywhere, `refx` A/B shared with `compare` | dsp-engineer | M | med | sonnet | `feat/analyze-measure/a2` | A1 | existing cmd files + their src |
| A3 tests: golden reports on synthetic signals (pink noise with known tilt, correlated/anti-correlated stereo, known LUFS/TP per EBU test vectors), `dsp_measure_*`, <60 s quick | tester | M | med | sonnet | `feat/analyze-measure/a3` | A1 | `plugins/analyze/tests/measure/` |
| S3 (replaces the S3 above) Learn as adapter: layer 1 on a region, writes visible params, one undo step | dsp-engineer | M | med | sonnet | `feat/role-rack/s3-learn` | PR2a merged | `plugins/native/role_rack/src/learn.cpp` |
| R1 Role Analysis view in the Mix Assistant (PR3) | ui-engineer | M | med | sonnet | `feat/mix-template/r1` | PR2 merged | `ui/qt/mix_assistant/role_analysis_*` |
| G1 engine/host side of `render.subset` / `render.solo` (staged offline render, no session change) | rt-engineer | M | high (engine render path, session safety) | opus | `feat/agent-measure/g1` | PR1 merged | engine bounce/render + control handler |
| G2 agent tool handlers: measure.*, role.profile, finisher.apply in `sonora-agent-tools`, audit, profile gating, one undo per commit | ui-engineer | M | med | sonnet | `feat/agent-measure/g2` | G1 + PR2a | agent tools dir |
| G3 agent loop e2e test: begin -> finisher.apply -> render.solo -> measure.compare -> commit -> undo restores | tester | M | med | sonnet | `feat/agent-measure/g3` | G2 | agent tests |

PR4 title: "agent tools: offline subset/solo render, measurement and
recipe apply". Acceptance: the e2e loop of G3 passes in the micro build;
read-only tools refused nothing in Careful; `finisher.apply` without Full
asks; every call has an audit line; undo after commit restores the
session byte-equal.

Unverified (handed to the researcher, not guessed): whether 1/6-octave
Welch with N=16384 is stable enough on 8 s Learn regions for kick/bass
(below 60 Hz there are ~5 bins per band at 48 kHz); measurement: spectrum
variance over 10 random 8 s windows of the reference stems vs the whole
song, per band.

## 11c. Remaining slices to the owner's goal (architect amendment, 2026-12-20, after S0-S3, A1, G1)

Landed or in review: S0 contract + state v3 (engine default Classic); S1 path runner + 10 path kinds (#1336); S2 8 role profiles, schema 2, `tools/session-to-profile.py`, `role`/`paths_on` (#1340, review); S3 Learn adapter in `plugins/analyze`, `learn_*` ids, no client command (#1337); A1 measurement library (#1334); G1 subset/solo render (#1339); file association (#1335).
Gap: Modern with the S2 profiles changes only the paths; the tonal stage ignores the profile, nothing triggers Learn from the client, the acceptance roles and the Master are missing. The slices below own it.

| Slice | Agent | Diff. | Risk | Tier | Branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| S2b tonal stage applies the profile (hpf, wide bells, taste layer, sub boost rails) | dsp-engineer | L | high (shared Finisher core, RT) | opus | `feat/finisher-roles/s2b-tonal` | main after #1340 | `plugins/native/finisher/src/modern/tonal_profile.{h,cpp}`, `taste_layer.{h,cpp}`, `tests/modern_tonal_*` |
| C1 status + Learn contract (own small PR) | plugin-engineer | M | high (contract) | opus | `feat/finisher-status-contract` | main | `plugins/native/finisher/include/.../status.h`, protocol command, fake, contract test, ADR-0356 s.15 |
| S2c remaining role profiles (toms, overheads, keys, vocal_harmony, solo, clean, reverb_return) | dsp-engineer | M | med | sonnet | `feat/finisher-roles/s2c-roles` | S2b | `data/profiles_track.json`, `tests/` |
| S8 Master Glue + `mix_bus`/`dense` profile | dsp-engineer | M | med (Master, Modern only; Classic frozen) | sonnet | `feat/finisher-roles/s8-glue` | S2b | `src/modern/glue.cpp`, `data/profiles_master.json` |
| H1 host rule: a NEW insert is Modern explicitly; engine switch snap on load | plugin-engineer + ui-engineer | M | high (every session load; protected mix) | opus | `feat/finisher-new-insert-modern` | main | engine insert creation, `finisher` state load, UI insert menu, tests |
| L1 Learn as a tool step: `sonora-analyze finisher-learn` (offline, files in, JSON params out) | plugin-engineer | M | med (one tool; writes params only through the existing command) | sonnet | `feat/finisher-roles/l1-learn-tool` | main | `plugins/analyze/src/cli/finisher_learn_cmd.{h,cpp}` (reuses `FinisherLearn` + `RoleProfiler`), `plugins/analyze/tests/finisher_learn_cli_*`, G4 wiring |
| S5b editor: Learn button, path meters, ECO/gated flags, latency readout - DEFERRED until after the owner's listening (needs a plugin status channel, S1 option below) | ui-engineer | M | med | sonnet | `feat/finisher-roles/s5b-editor` | status channel decision | finisher editor |
| N1 review follow-ups (one per-track follow-ups PR) | per finding | S | low-med | haiku/sonnet | `chore/finisher-roles-followups` | main | as listed by reviews |
| G4 acceptance session builder + compare | tester + plugin-engineer | L | med (writes only owner-approved folder) | sonnet | `feat/finisher-roles-acceptance` | S2b, S2c, S8, L1, H1 (C1 contract merged #1342, not needed by G4) | `tools/build-rack-session.py`, `tools/rack-acceptance.py` (`--check` = the bus/EQ gate, `--write-report --compare RESULT.json` = the measured report), `common/model/tests/rack_session_open.py` |

### S2b details (ADR-0356 s.11-14; no new ADR)
- Modern tonal stage reads from the active profile: `hpf` (freq, slope), wide bells (<= 6, Q <= 1.5), taste layer (<= 12 entries, `scope` generic|recording; recording entries active only when Learn or loading a session with them enables them, else bypassed), sub boost under 60 Hz capped by `low_boost_max_db` and the A.9 rails (HPF mandatory under any sub-60 boost, level_match + true-peak ceiling).
- Coefficients computed off the audio thread when role/profile changes; handed over by the existing double-buffer swap; per-sample crossfade of 20 ms (no click). Zero allocation/lock in `process()`; RTSan on the new targets.
- Classic: no behaviour change under `src/classic` or `data/classic` (only ADR-0356 s.18 seams, defaults pinned); tests (a)(b)(c) of section 00 rerun bit-identical; Modern with `role` unset = S1 output bit-identical (golden).
- Tests: per role, the measured magnitude response of the tonal stage (pink noise, 1/3 oct) matches the profile's curve within +-0.5 dB 40 Hz-16 kHz, +-1 dB elsewhere; role change under signal: no sample step above -60 dBFS residual vs crossfade reference; taste recording entries off without Learn.
- Bench policy (also re-measures the S2 bass eco gate): `tools/build-slot.sh` Release, machine load < 1.0 (checked with `uptime` before and after, run discarded otherwise), 48 kHz/128 frames (q128, ADR-0011 s.4; a 64-frame run is informative only), 10 000 blocks after 1 000 warm-up, report p50/p99/p99.9 per profile; gate = p99.9 against the class C budget (ADR-0011 3.5). Profiles over it ship an eco variant (fewer bells, paths in eco) or are gated off. The S2 figure (p50 198 us at load 8.6 vs 115 us in S1) is UNVERIFIED until re-run this way; researcher re-measures it first.

### C1 details (contract first, own small PR, merged before S5b and G4)
- Read-only status block, published by the audio thread to a lock-free snapshot (seqlock/triple buffer) read by the control thread: per path {level_db peak/RMS, eco, gated_off, latency_samples}, total latency, active role, learn state.
- Client command `finisher.learn` (insert id, optional range): runs the `plugins/analyze` Learn adapter off the audio thread, applies `learn_*` as one undo step; `finisher.status` query.
- ADR: amendment section 15 of ADR-0356 (no new ADR number). Protocol: needs ONE new protocol minor version reserved by the coordinator at launch. Fake + contract test (round-trip, undo restores, status of a Classic instance = empty paths).

### L1 / status decision (architect, 2026-12-21; coordinator takes this default)
Facts: C1's contract merged (#1342: `finisher_control.h`, `FakeFinisherControl`, ADR-0356 s.15) and the Learn library merged (#1337), but the engine handler cannot call it: `tools/module-deps.allow` forbids `engine/control`/`engine/app` -> `plugins/analyze`/`plugins/native` (ADR-0007), and the Finisher runs out of process (LV2 in `plugins/host`) with no channel in `contracts/plugin` for its status; `processor.cpp` publishes none.
- **Learn = option A, a tool-side step.** `sonora-analyze finisher-learn --stem <role>=<wav>... --session-map <json> [--start-s --end-s] --out learn.json`: reads stems already rendered by the existing `mix.render_subset` command, runs `RoleProfiler` + `FinisherLearn`, writes one JSON object `{insert_id: {learn_*: value}}` with before/after when `--current` is given. G4 (Python) applies it with the existing parameter write (one `SetInsertParams` batch per insert) through `sonora-cli`, keeping the before values in `learn-before.json` for revert. No new DAG edge, no engine change, no protocol version (none reserved). Learn stays outside undo, as s.15 already says.
- Rejected B (new `engine -> plugins/analyze` edge): breaks the ADR-0007 layering for one offline feature and pulls the analysis libraries into the engine binary that boots every session; revisitable later with its own ADR if Learn must be one click in the UI. Rejected C (engine spawns `sonora-analyze`): a subprocess from the engine is a process-lifetime and failure surface on the appliance (hung child mid-session) for something an operator tool does as well.
- **Status = option S2, deferred.** G4 does not read status; the owner's goal (listen to the rack session) does not need it. `finisher.status` and `finisher.learn` stay in the contract answering NotImplemented (the fake keeps the editor testable). S1 (a `contracts/plugin` amendment so the host reads a status block from the plugin, plugin-engineer + rt-engineer, protocol bump then) is planned after the owner's listening, together with S5b's meters and its Learn button.
- Tests (L1): synthetic 2-role fixture (pink noise shaped by known bells) -> learn.json within +-0.5 dB of the known bias; same input twice -> byte-identical JSON; a Classic insert in the map is refused by name. Acceptance: G4 dry run on the synthetic 3-track fixture writes params and reads them back equal.
- Unverified: that `mix.render_subset` stems with Main active give Learn the same picture as the per-role measurements of 0b (researcher compares one role, guitar_base, both ways before the real G4 run).

### H1 details
- Inserting a new AS Track Finisher creates `engine=modern` explicitly in the state; loading a session never changes the engine (absent = Classic, ADR section 00). The engine switch snaps on load (no crossfade from a default) and on user toggle crossfades. Test: protected session loads bit-identical; a new insert's saved state reads `modern`.

### G4 details (who and how)
- Tool written by the agent with tests on a synthetic 3-track fixture; the REAL run touches `/mnt/dados/gravacoes` (owner-approved folder only), done by the `tester` agent named by the lead, never by an implementer. The backup zip is read-only, extracted into the scratch dir.
- Commands:
  `tools/build-rack-session.py --backup /home/alexandre/uofend-sonora-os-0547_sessao-original_backup-2026-12-16.zip --roles /mnt/dados/gravacoes/uofend-rack/roles.json --out /mnt/dados/gravacoes/uofend-rack/`
  (raw tracks only, roles by name, one AS Track Finisher Modern per track, Master Finisher `dense`, <= 5 buses, no EQ insert, Sala as one shared AS Reverb return; refuses to overwrite an existing session)
  then Learn once as the L1 tool step (`mix.render_subset` per role -> `sonora-analyze finisher-learn` -> one `SetInsertParams` batch per insert via `sonora-cli`; not `finisher.learn`, which stays NotImplemented), `sonora-cli mix.bounce --out rack.wav` and `mix.render_subset` per role,
  then `sonora-analyze compare <_11 bounce> rack.wav --check` (A = hand target, B = rack; band deltas hand minus rack, tone deltas rack minus hand) and per-role compares; pass = section 0b tolerances; report written to `planning/reviews/role-rack-acceptance.md`.

### Critical path and parallelism
1. In parallel now: S2b (opus), H1 (opus), L1 (sonnet), N1 (haiku/sonnet), researcher bench re-measure. C1 contract merged (#1342).
2. After S2b: S2c and S8 in parallel.
3. G4 after S2b+S2c+S8+L1+H1 merged; then owner listening (E3). After the listening: status channel (S1 option) + S5b.
Critical path: S2b -> S2c/S8 -> G4 -> owner listening. One PR per feature: S2b+S2c+S8 ship as one finisher-context PR if done together, else S2b first.

## 11d. Master Loudness stage (architect amendment, 2026-12-21, after the G4 run; revised after review of PR #1352)

Evidence: rack -11.52 LUFS / crest400 11.60 vs hand -9.45 / 8.68 (PR #1350 report); the hand Main chain ends in Clip and Limiter (PR #1351, section 4c); offline plausibility (B -5.5 dB, hard clip, +7.5 dB) gives -9.6 LUFS, whole-file crest 9.9 (hand 10.3).

**Decision: (a), recommended default taken.** A Modern-only Loudness stage inside the AS Finisher Master, ADR-0356 section 16. Rejected: (b) Dense (glue, gated off by CPU, density not peak shaping); (c) a separate Clip/Limiter on the master (breaks "only Track + Master Finishers"); (d) loosening `level_match` globally (the Track keeps its no-loudness guarantee); a target-LUFS param (no cheap RT loudness meter; output would depend on history).

- **Param**: `loud` ("Loudness", 0-200 %, default 0.0f, automatable=false, appended after `engine`, Master only, state v3, absent = 0 = stage not built = bit-identical to today). A new macro like `FIN_MACRO_PARAM` but default 0 and not automatable (the existing macros default 100 and are automatable).
- **Chain** (processor.cpp ~205-238): core -> paths -> `apply_level_match` -> `apply_match` -> **Loudness** -> `apply_guard`. `level_match` and `match` both measure before the stage. Guard (Ceiling) off, the default: allowed; the clip bounds peaks and the report notes it.
- **Stage and macro (three numbers)**: native Clip kernel (`org.sonora.clip`, quality off, no oversampling, no latency) plus a separate make-up gain in `loudness.cpp` (clip.h Output spans only -12..+6 dB). At loud 100: input pre-gain 0 dB, clip ceiling -4.7 dB (input-referred), make-up +2.0 dB; all linear in `loud` from 0; softness 70 %; 20 ms smoothing. This is a starting calibration fitted by the dsp-engineer on synthetic and public programme material (pink noise with transients), monotone and continuous at 0; not a spec. Unverified: true peak at 200 % (M2 prints it).
- **CPU gate (ADR-0011 s.4)**: Master is class D: p99.9 <= 400 us, max <= 800 us, with the stage on, q128, 48 kHz stereo, same harness as ADR-0356 section 5 (2026-12-06). Also report the stage delta (loud 100 minus loud 0, Dense off). `gated` = stage not built until the bench shows the class. M2 re-measures the Master baseline first.
- **Builder (G4)**: after Learn, closed loop on the Master only: bounce, integrated LUFS via `sonora-analyze`, secant on `loud` from 100 % to the target LUFS in the targets json (max 4 iterations, clamp 0-200 %, stop within 0.3 LU), one `SetInsertParams`. Meeting the same programme's LUFS target is a fit, so "within tolerance" is claimed only after a second programme (per-role stems) lands too. G4 reports LUFS, crest400 and LRA, not only whole-file crest.
- **Tests**: (1) render: pink-plus-transient fixture, `loud` 100 raises integrated LUFS >= 1.5 LU and lowers crest400 >= 1.5 dB vs 0, with `level_match` = 1 (default) and `match` = 1 still +1.5 LU; (2) LUFS monotone in `loud` 0..200; (3) Classic golden unchanged, Classic with any `loud` bit-identical; (4) Modern `loud` 0 bit-identical to today's golden; (5) state round-trip: v3 without `loud` loads 0, saved v3 with `loud` reloads equal; Track descriptor and state unchanged; descriptor golden for the Master updated; (6) RTSan on process(); (7) gated stage renders the same with `loud` set; (8) A/B match interaction; (9) click bound: a `loud` step under signal shows no sample step above the 20 ms-smoothing reference; (10) guard off and guard on; (11) mono and stereo.
- **Unverified**: crest400 (not only whole-file crest) within 1.0 dB: the plausibility run did not measure crest400 (M2 runs the chain and reports crest400 and LRA); the clip kernel CPU cost; true peak at 200 %.
- Within "only AS Track Finisher / AS Finisher Master": yes.

| Slice | Agent | Diff. | Risk | Tier | Branch | Files |
|---|---|---|---|---|---|---|
| M1 `loud` param, stage, seed curve, gate, tests 1-11, ADR s.16 | dsp-engineer | L | high (shared Finisher core, RT, state) | opus | `feat/finisher-roles/m1-loudness` | `finisher.h` (`kMasterLoud` after `kMasterEngine`, before `kMasterCount`), `processor.cpp`, `path_factory_native.cpp` (add `org.sonora.clip`), `plugins/native/finisher/CMakeLists.txt` (link `sonora_native_clip`), `src/modern/loudness.{h,cpp}`, `profile_schema2.cpp` and `seed.cpp` (`loud_curve`), `data/profiles_master.json`, `param_tables.cpp` (param row and `kMasterHints`), descriptor golden tests, `tests/modern_loudness_*` |
| M2 Master baseline re-measure, bench with stage (loud 0 and 100: p50, p99.9, max; Dense off), max true-peak gain reduction at 200 %, crest400 and LRA of the plausibility chain | researcher | S | low | sonnet | none, notes under `brain/research/` | bench output |
| M3 editor: Loudness knob on the Master faceplate | ui-engineer | S | low | haiku | same PR as M1 | Master editor |
| M4 G4 closed-loop `loud` solve in `tools/rack-acceptance.py`, crest400 and LRA in the report, second-programme check | tester + plugin-engineer | M | med | sonnet | `feat/finisher-roles-acceptance` follow-up | tools, `tests/tools/` |

Delivery: M1 + M3 ship as one finisher-context PR (M2's numbers set the gate before merge, else the stage merges `gated`); M4 is the acceptance PR after it; the G4 re-run follows. No protocol version: the param rides the existing parameter commands.

## 11e. Master Tone and Level trim (architect amendment, 2026-12-22, after G4 round 2; no new ADR number, ADR-0356 section 17)

Evidence (measured from the wavs, `brain/research/2026-12-22-g4-round2-spectral-gap.md`, PR #1360, and `planning/reviews/role-rack-acceptance.md`, PR #1358): the rack bounce is 3.7 LU louder than the hand bounce at `loud` 0 and `loud` can only raise, so the 11d solve stopped at its limit 4.3 LU above target. After both are normalised to the same loudness the rack is 5-9 dB too strong at 5-12.6 kHz (8-13 dB at 16 kHz; 6-16 kHz is 10 % of its power against 1.8 %) and 4-6 dB short at 63-100 Hz. The hand Main chain has no exciter or HF lift (it nets about -2.3 dB at 10 kHz); AS Finisher Master has Dense (four fixed bells and glue), no shelf or tilt control and no level trim; Learn is refused on the Master. The note's linear model (stems, not the engine) puts a -4 dB broad high shelf at 4.5 kHz, after the role levels are fixed, at rms spectrum error 2.7 -> 1.7 dB and -6 dB at 1.5 dB. Nothing in this section is measured on the engine.

What this section does and does not claim. Two Master controls close two mechanical gaps (no way to go down in level, no broad HF control). They do not make the rack "within tolerance": the role-level balance (snare +4.4 LU, bass -7.1, vocal lead -7.3 against the plan 0b targets) is the larger part of the spectral error and is a builder item (lever 1 of the note), and width and correlation (0.81 against 0.66, side/mid -9.8 against -6.96 dB), crest and LRA are untouched by either control. A LUFS fit plus a shelf fit meets its own two numbers, not the acceptance. "Within tolerance" is claimed only when `sonora-analyze compare --check` passes on every measure for the rack bounce, a second programme also passes, and the owner has listened (section 12, item 4).

### Decisions (recommended defaults taken; the owner is not asked)

1. **Tone as one signed macro `tilt`, Modern Master only.** "Tilt", percent -100..+100, step 1, default **0.0f**, **automatable = false**, appended after `trim` (below) in the Master table, state stays 3, `absent_value` 0. 0 = the stage is not run (each of Tone and Trim sleeps at its own settled 0): Classic ignores it, and Modern with `tilt` **and** `trim` both 0 or absent renders bit-identical to today (review note a). Negative = darker, positive = brighter.
   - **Shape (seed `tone_curve`, all numbers data, the dsp-engineer checks them, not a spec):** a high shelf at 4.5 kHz, Q 0.707, gain 0.06 dB per percent (+-6 dB at +-100 %; the note's -6 dB case overshoots 10 kHz to -2 dB, so the range is not wider), plus a low-side bell at 80 Hz, Q 0.8, gain -0.015 dB per percent (+1.5 dB at tilt -100 %: a pivot toward the 63-100 Hz hole, a cut when brightening). Gain is linear in `tilt`; monotone; the zero crossing is exactly 0 dB.
   - **Why a bell and not a low shelf below 120 Hz:** a low shelf lifts everything under it equally, including under 60 Hz, where ADR-0356 s.9/11.1 caps boosts and Dense already carries +7.2 dB at 42 Hz against `low_boost_max_db` 12.73. A bell at 80 Hz, +1.5 dB (Q 0.8), centred above 60 Hz: its skirt below 60 Hz is a bounded spill, not counted in `low_boost_max_db`, measured at tilt -100 % +0.34 dB at 30 Hz, +0.62 at 40 Hz, +0.93 at 50 Hz (44.1, 48 and 96 kHz alike), and a test asserts <= +1.0 dB at 30, 40 and 50 Hz at the three rates (review note d). The low side is deliberately small: the note attributes most of the 63-100 Hz hole to role level (bass -7.1 LU), not to the Master.
   - **Phase: minimum phase, matched cookbook biquads, zero latency.** The premise "the Master's FIR design" does not hold: the Master's tonal stage, taste layer and paths are matched biquads (`dsp/biquad.h`, `taste_layer.h`, ADR-0356 s.11.3 minimum phase). A linear-phase FIR was rejected: a 4.5 kHz shelf needs a long kernel for the 80 Hz bell side, adds latency that every Modern path would have to be aligned to (s.11.1), costs the class D budget for no audible benefit on a 6 dB broad move, and the hand chain it is matched against is minimum-phase EQs. The reported latency does not change.
   - **Where: after `apply_match`, before Trim and Loudness, before the guard.** Chain: core -> tonal -> paths -> glue -> `apply_level_match` -> `apply_match` -> **Tone** -> **Trim** -> Loudness -> `apply_guard`. As s.16 did for `loud`: `level_match` and the A/B `match` measure the signal before Tone, so neither compensates it. A tilt of -4 dB moves integrated loudness by a fraction of a LU (unmeasured) and `level_match` does not give it back; the Trim and the closed loop own the loudness afterwards. Tone is after Dense's own tonal bells so it adds to them (the 10159 Hz -4.8 dB bell stays; the interaction is measured by the solver's bounce, not assumed) and before the clip so the clip sees the final spectrum.
   - **Transitions (review note b):** a wet/dry fade of one filter set only switches on and off, so it cannot carry a tilt-to-tilt change. Instead both sections run as trapezoidal SVFs and their coefficients glide linearly to the new target's over 20 ms (`dsp::SvfRamp`, every intermediate stable, state kept); the 0 dB design is the exact identity, so on, off and tilt-to-tilt are one device and a settled 0 leaves the samples untouched. Test 8 bounds the click for on, off and tilt-to-tilt steps. Not automatable.
   - **Saturation (review note f):** a `tilt` at -100 % with HF excess still left is a residual of the role balance (lever 1), not of the Master; the range is not widened for it.
   - **CPU (ADR-0011 s.4):** class D, p99.9 <= 400 us and max <= 800 us at q128, 48 kHz stereo, `bench_native_finisher_paths`, with the Master baseline from s.16 (role Dense loud 100: p99.9 283 / max 320 us). Two biquads per channel; expected a few us, **unmeasured**. `gated` until T2's bench meets both: the seed's `tone_curve.cpu` carries the figures and `on` is refused unless p99.9 <= 400 and max <= 800 us, exactly the `loud_curve` rule; a gated stage is not built and `tilt` is ignored.
2. **Lowering level: a separate `trim` param, not a signed `loud`.** "Level", Unit::Decibel, -12..+6 dB, step 0.1, default **0.0f**, **automatable = false**, `absent_value` 0, Master only, Modern only, appended after `loud` (so the Master order is `loud`, `trim`, `tilt`). Rejected: a signed `loud` (-100..+200) because the stage is a soft clip: a negative value would mean "clip less" or "attenuate", two things in one knob, `loud`'s id/range/golden/help text and the 11d solve would change (a range change is not append-only), and a value of 0 would no longer be "stage off" for the bit-identical contract.
   - **Where and how:** a plain gain after Tone, before Loudness: the clip then sees the trimmed signal (a negative Trim lowers the drive into a given `loud`; a positive one raises it). 20 ms ramp, `trim` 0 dB = stage not run, bit-identical. Gain is applied identically on every channel (no stereo change), no latency, no allocation.
   - **`level_match` and the guard:** `level_match` and `match` measure before Tone and Trim, so neither undoes it, as with `loud`: Trim is the only place the Master may move level after the matches, down or up. With the guard (Ceiling) on, it is last and holds the true-peak ceiling whatever the Trim (a Trim up to +6 dB can raise peaks into the guard, which is what the guard is for). With the guard off, the default state of s.16: a Trim <= 0 cannot raise a peak; a Trim > 0 **or a `tilt` != 0** (review note c) with `loud` 0 has no clip behind it, so the peak is unbounded and the acceptance report must say "no true-peak ceiling active" (as s.16 already does) and must not claim a true-peak figure as a limit.
   - **Contract with the solve (3):** the builder uses at most one of {Trim, `loud`} at a time (below), so the loudness solution is unique and monotone.
3. **How acceptance sets them (`tools/rack-loud-solve.py` generalised; M4's loop stays the engine of it).** Order, one session, no manual touches:
   1. Roles levelled and Learn applied (G4's job, unchanged), `tilt` 0, `trim` 0, `loud` as built. Bounce, measure.
   2. **Tilt, one shot.** From `sonora-analyze compare RACK TARGETS --targets brain/research/2026-12-20-role-profiles-from-the-mix.json` take the per-band notes of 4.5-14.5 kHz, level-normalised (the overall level offset removed, as the note did), and average them: the excess `e` in dB of the rack's own bounce against the **targets json** spectrum. Never the hand bounce and never a hand-picked number (the targets file is itself measured from the hand session; that is the plan 0b target the acceptance uses, and the report says so). Shelf gain wanted `g = clamp(-e / 0.8, -6, +6)` (0.8 = assumed mean response of the shelf across 4.5-14.5 kHz: an assumption, T3 checks it on the re-bounce), `tilt = round(g / 0.06)`. One `SetInsertParams` through the same agent route as `loud`. Bounce again and print the residual `e`; **no second tilt iteration** (a second iteration is a fit to the same bounce). If `|e|` stays above the band tolerance, the report says so and stops.
   3. **Level/loud loop, on integrated LUFS only,** after tilt (tilt moves loudness): measure at `trim` 0 and the built `loud`. If LUFS is above target by more than the stop width (0.3 LU): secant on `trim` over -12..0 with `loud` held, <= 4 iterations. If below: secant on `loud` over 0..200 (the existing M4 solve) with `trim` held at 0. Stop reasons printed as in M4 (within width, limit, no progress). If the target is still above at `trim` -12 the report says so.
   4. Final bounce, `compare --check`, crest400, LRA, correlation, side/mid and the whole spectrum all reported. The report lists `tilt`, `trim`, `loud` as set values and states that they are fitted to the same programme.
4. **No profile default.** Dense does not ship a tilt: the HF excess is a property of this rack's role balance, not of the Master, and the note itself says lever 1 (role levels) comes first and changes the needed shelf. The numbers in `tone_curve` are a mapping from knob to filter, not a taste.

### Tests (all in `plugins/native/finisher/tests/`, labels `native`/finisher as the others)

Render, Modern Master, pink-plus-transient and sine fixtures, `level_match` and `match` at defaults, guard off unless stated:
1. Tilt response in dB, measured with sines: at tilt -100: 100 Hz within +0.6..+1.6 dB (bell side), 1 kHz within +-0.3 dB, 10 kHz within -5.5..-6.5 dB; at +100 mirrored sign for the shelf, low side -1.5 dB (+-0.5); response at 40 Hz <= +1.0 dB at -100.
2. Monotone: the 10 kHz response is strictly decreasing in `tilt` from +100 to -100 at 21 points; the 100 Hz response is monotone the other way.
3. `tilt` 0 and `trim` 0 (and both absent from state) bit-identical to the Modern baseline, Dense on and off, mono and stereo. Baseline (review note e): a stage-off self-compare as `test_modern_loudness_render.cpp` does (a fresh Modern Master that never had them set; also after a use, back at 0), plus the stage-level check that a settled 0 does not write the buffer; no golden render file.
4. Classic golden unchanged; Classic with any `tilt` and `trim` bit-identical (the golden state files: add `classic_state_master_v3_pre_tone.json` beside `_pre_loud.json`, update `classic_state_master_v3.json`).
5. State round trip: a v3 state without `tilt` and `trim` loads 0 and 0; saved with them reloads equal; Track descriptor and state unchanged; Master descriptor golden updated (`test_contract.cpp`, `test_engine.cpp`).
6. Trim: gain in dB equals the setting within 0.05 dB at -12, -3, +6 on a sine, monotone, level_match and match do not undo it (output LUFS follows Trim 1:1 with `level_match` on and `match` on), guard on holds the ceiling at Trim +6 and at `tilt` +-100, guard off with Trim <= 0 never exceeds the trim-0 peak; guard off with `tilt` != 0 prints the peak and claims no bound (review note c).
7. Interaction with `loud`: LUFS monotone in Trim at `loud` 0 and 100; the s.16 tests (`loud` raise >= 1.5 LU, crest400 drop >= 1.5 dB) still pass with `trim` 0.
8. Click bound: a `tilt` step (0 to +-100, back, and tilt to tilt: -100 to +100, +50 to -50, -100 to -20) and a `trim` step under signal show no sample step of (out - in) above twice the steadier end's (as 11d test 9).
9. Gated stage: with `tone_curve.cpu.on` false the render is identical to tilt 0 for any `tilt`; the validator refuses `on` without p99.9 <= 400 and max <= 800 us.
10. RTSan on `process()` with Tone and Trim active and moving (the existing RT test, `test_rt.cpp`, extended; no allocation, lock or throw).
11. Help and faceplate: `tilt` and `trim` have entries in `docs/plugins/help/finisher.json` (the test that requires an entry for every faceplate param) and are on the Master faceplate.
12. Python: `tests/test_rack_loud_solve.py` extended: tilt from fixed band notes (no hand-mix input), sign and clamp, the Trim-versus-`loud` branch, stop reasons.

### Slices

| Slice | Agent | Diff. | Risk | Tier | Branch | Files |
|---|---|---|---|---|---|---|
| T1 Tone stage, Trim, params, seed gate, state, help, tests 1-11, ADR s.17 "Built" subsection | dsp-engineer | L | high (shared Finisher core, RT, state, descriptor) | opus | `feat/finisher-roles/t1-tone-trim` | `include/sonora/native/finisher.h` (`kMasterTrim`, `kMasterTilt` after `kMasterLoud`, before `kMasterCount`); `src/param_tables.cpp` (`FIN_TRIM_PARAM`, `FIN_TILT_PARAM`, two rows in `kMasterParams`, two `kMasterHints` rows: `trim` group "dynamics", `tilt` group "target" unless the faceplate has a better group); `src/processor.cpp` (stage members, `render()` after `apply_match`: Tone then Trim then Loudness; `modern()` guard so Classic asks 0); new `include/sonora/finisher/modern/tone.h` and `src/modern/tone.cpp` (stage: coefficients from the curve, 20 ms wet/dry); new `modern/trim.h` and `src/modern/trim.cpp` (gain ramp; kept out of `loudness.cpp`); `profile_schema2.h` and `src/modern/profile_schema2.cpp` (`ToneCurve` struct, parse, validate the cpu gate); `seed.h`, `src/modern/seed.cpp`, `role_profiles.cpp` (carry `tone_curve` as `loud_curve` is carried); `data/profiles_master.json` (top-level `tone_curve`); `plugins/native/finisher/CMakeLists.txt` (the new sources and tests); `docs/plugins/help/finisher.json` (`tilt`, `trim`); tests `test_modern_tone_stage.cpp`, `test_modern_tone_render.cpp`, `test_modern_trim.cpp`, `test_contract.cpp`, `test_engine.cpp`, `test_rt.cpp`, `bench_paths.cpp` (`--master-tone`, `--master-trim`), `tests/golden/classic_state_master_v3.json`, `golden/classic_state_master_v3_pre_tone.json`; `brain/decisions/ADR-0356-finisher-profiles-pro.md` s.17 |
| T1b Master faceplate: Tilt knob (signed, centre detent) and Level knob | ui-engineer | S | low | haiku | same PR as T1 | `ui/qt/src/plugin_face_racks_rest.cpp`, `ui/qt/tests/test_faceplates.cpp` (faceplate-design rules: own names, no brand) |
| T2 Bench and measure: Master baseline re-run, Tone and Trim on/off at tilt -100 and +100 (p50, p99.9, max, Dense on and off, load stated), tilt response at 100 Hz, 1 kHz, 10 kHz, 16 kHz and the stage's effect on integrated LUFS at -4 and -6 dB shelf | researcher | S | low | sonnet | none, notes under `brain/research/` | bench output; sets the gate before T1 merges, else it merges `gated` |
| T3 Acceptance tooling: `rack-loud-solve.py` gains the tilt step and the Trim/loud branch, report fields, tests | tester + plugin-engineer | M | med | sonnet | `feat/finisher-roles-acceptance-tone` | `tools/rack-loud-solve.py`, `tools/rack-acceptance.py` (report lines), `plugins/native/finisher/tests/test_rack_loud_solve.py`, `plugins/native/finisher/CMakeLists.txt` if a test is added |

Delivery (grouped by context): **PR-A finisher** = T1 + T1b (one PR; T2's numbers set the gate before merge, else the stages merge `gated`); **PR-B tools** = T3, after PR-A merged (it sets the params, and a tool PR must not wait on an unmerged one); then **G4 round 3** (tester, not a PR) with the roles levelled (lever 1 of the note, separate plan item) and the whole `compare --check` reported. No protocol version, no SSP schema change: the two params ride the existing parameter commands and `agent.begin/commit`. Reviews: code-reviewer opus and rt-safety-auditor opus on T1 (shared core, RT), sonnet on T3.

Unverified (hand to the researcher, T2 and G4 round 3): the CPU of the two stages; whether the shelf/bell numbers give the 4.5-14.5 kHz response claimed (0.8 mean factor); the effect of Tone on integrated LUFS and on the clip's behaviour; the 16 kHz reach (the research is MP3-limited above 16 kHz: bands above are not scored); that Dense's 10159 Hz bell plus the shelf does not overshoot at 10 kHz (the note warns at -6 dB); that `level_match` really leaves a tilt-caused loudness change alone (test 6 proves it for Trim, test 3 for neutrality, a dedicated tilt-under-`level_match` case is part of test 1); whether a second programme exists to test generality.

## 11f. Closed-loop per-role level balance (architect amendment, 2026-12-22, after G4 round 2; revised after review of PR #1363; no new ADR number, no contract change)

Evidence: `brain/research/2026-12-22-g4-round2-spectral-gap.md` (PR #1360) and `planning/reviews/role-rack-acceptance.md`. With the fixed table `tools/rack-role-gain.json` (`--gain role-level`) round 2 left roles 4-7 LU off their 0b targets (vocal_lead -7.3, bass -7.1, guitar_lead -6.2, keys -5.1, kick -4.2, snare +4.4 LU) and the three snare strips (+8 dB each) carried 57 % of 0.2-4 kHz and 85 % of 4.5-14.5 kHz. The table is an open-loop estimate; the hand-fader copy (`keep-hand-fader`) is wrong by 7-20 dB. Level is measurable per role now (G1: `render.subset` / `render.solo` promoted), so the loop is closed on measurement. The table and `--gain role-level` stay as a diagnostic, unchanged.

No contract changes: the tool uses existing agent tools (`agent.begin/commit/rollback`, `insert.get`, `mixer.read`, `strip.set`, `insert.bypass`, `render.subset`); the builder gets a flag and a data file; no protocol version, no SSP schema, no ADR-0356 amendment.

### Facts this section rests on (read from main, 2026-12-22)

- `engine/control/include/sonora/subset_render.h`: a subset is the copy the offline bounce plays; tracks play through their own output path, so Main and the Master Finisher (Dense, `level_match`, nonlinear) are IN a stem render. Sends: `render.subset` = Include, `render.solo` = Private unless `include_room`.
- `docs/protocol/ssp/v1/render.subset.schema.json`: arguments `strips[]` (`trk:<id>` / `bus:<id>`) and `range {start_s, end_s}` only; the render is of the engine's LIVE document, not the job's staged copy (the schema's "staged copy" wording is wrong: `agent_policy.h` maps `render.subset` to `agent.command` -> `mix.render_subset`, which is not in `kAgentStagedCommands`, and `engine_control_server_subset_render.cpp` builds the copy from `document_->current()`); a staged `insert.bypass` or `strip.set` is therefore invisible to it, only committed writes are heard. `render.solo`: `strip`, `range`, `include_room`. The MCP names are `render_subset`, `render_solo` (there is no `mix.render_solo`; `mix.render_subset` is only the engine command both run).
- `tools/agent/ssp/render_provider.cpp`: the engine names the file `render-<ms>-<n>`; the answer carries `render` (the name) and `file` (`Bounced Files/<name>.wav`).
- `strip.set {strip, gain_db, reason}` sets a strip fader in dB absolute. Limits depend on the agent profile (`contracts/api/src/agent_policy.cpp`): in the **Careful** profile `render.subset` (an `agent.command`) is refused outright (line ~151: "needs the full profile"), and `track_fader` -60..+6 dB / `fader_change` +-12 dB apply; in the **Full** profile `check_agent_value` returns true for any finite value (line 87), so neither limit is enforced and only the model range applies (`kMinGainDb` -144, `kMaxGainDb` +24 dB, `model.h:84-85`). The tool needs `render.subset`, hence the Full profile (decision 2).
- `agent.begin` returns busy while a job is open (`engine/control/src/agent_session.cpp` ~160): a job must be closed (`agent.commit` or `agent.rollback`) before the next `agent.begin`. Default mode is Auto; a Review-mode job would hold at AwaitingReview. `agent.commit` applies the staged writes as one undo step. `mixer.read` returns only the first 8 params per insert (`read_views_mix.cpp:15`) and is paged (`offset`, `limit` <= 100); `insert.get` returns every param.
- Finisher params (`plugins/native/finisher/src/param_tables.cpp`): `learn_sub, learn_bass, learn_lowmid, learn_mid, learn_pres, learn_air` (+-6 dB bias, lines 176-181) and the toggle `learn_taste` ("Recording taste", line 140, default 0, written 0.0 by the builder at `build-rack-session.py:211`; it switches the recorded taste layer on and is separate from the bias). Learn (`plugins/analyze/src/finisher_learn`, `learn_tool.cpp`: `learn.<id>` = `bias_db`, one SetInsertParams batch per insert, L1 flow) writes the six `learn_*` biases; whether the G4 Learn step also sets `learn_taste` is the tester's choice and not assumed.
- The 0b level targets are `level_re_mix_nomain_lu` (Main chain bypassed, linear); `level_re_mix_main_lu` differ by up to 1.4 LU. The 0b table header lists a mix of windows; the rule below fixes it.

### Decisions (defaults taken; the owner is not asked)

1. **Measurement domain: no-Main, by a COMMITTED Main bypass on our own throwaway copy.** `render.subset` plays the live document (facts), so a staged bypass would not be heard. Every step below is its own `agent.begin {mode: auto, job: general}` / `agent.commit` pair (every render batch, every `strip.set` batch, the bypass and the restore); the tool never holds a job open across a render, so a failure leaves at most one open job.
   0. **Preconditions (all refuse with exit 1 before any write).** (a) `--endpoint` given, `session.info.session_id` equals the id read from SESSION_DIR. (b) The session is a generated rack session: its name starts with `rack-` (the marker the builder writes, R1 below) and the Main strip's only insert is the Finisher (`urn:sonora:native:finisher`). A session without the marker is refused naming the missing `rack-` prefix (so pointing `--endpoint` at the owner's real session fails; the marker is a guard against accident, not a security boundary: whoever names a session `rack-...` and puts a Finisher alone on Main is asking for this). (c) Full profile: a one-strip, 1 s probe `render.subset` before any write; a refusal containing "full profile" ends the run with exit 1 naming it (`render.subset` is an `agent.command`, refused under Careful). (d) **No Main insert is already bypassed**; otherwise refuse, naming the ids, because a killed earlier run (SIGKILL cannot be caught) would otherwise be recorded as the "prior state" and the bypass would become permanent. `--main-was-bypassed` overrides it explicitly (and the restore then returns to bypassed, which is what the operator said).
   1. Ids from `mixer.read` paged to the end: the Main strip (a bus in this builder, whose inserts are the Master Finisher; not `ins:master/0`; the monitor bus inserts are stripped by the builder), its insert ids, every track and bus strip id with its fader, the Track Finisher insert ids. Record each Main insert's bypass state (all false after 0d, or true under the override).
   2. Job: `insert.bypass {bypass: true}` on every Main insert, commit; read back with `insert.get`.
   3. Baseline render, then the passes (decision 3): each pass's faders in a committed job, then renders. All with Main bypassed.
   4. **Restore** (also the crash path): `agent.rollback` first if a job is open (`begin` is refused while one is open), then a new job with `insert.bypass` back to each insert's recorded state, commit, read back with `insert.get`; only then the report.
   5. **Crash safety:** steps 2-4 run under `try/finally` plus SIGINT/SIGTERM handlers that run step 4. If the restore fails the tool exits 1 and its first line is `MAIN BYPASS LEFT ON: <insert ids>` followed by the faders written so far (strip id, value) when it was interrupted between committed steps. The report always prints the bypass state it left. A SIGKILL cannot be handled: the next run's precondition 0d catches it. Tests: an exception raised with a job open still restores (rollback, then restore job); a signal mid-pass; a refused restore prints the loud line; a rerun after a simulated kill refuses (0d) and the override works.
   This is the domain of the `nomain` targets; in it a stem is linear in its strips' gains up to the track/bus Finishers' dynamics paths (test 9, unverified 1). Fallback `--domain main`: no bypass, scored against the `_main_` targets with the spread floor stated. **Alternative not chosen:** an engine-side staged-aware `render.subset` (render the job's staged copy) needs no committed bypass, but changes the engine's render path and policy: high risk, opus, its own PR; a candidate follow-up, not a prerequisite.
2. **Setting the gains: `strip.set`, no rebuild; Full profile.** The tool reads each strip's fader from paged `mixer.read` (any starting state), computes new absolute faders and writes them with `strip.set` (`reason` = "rack-role-levels pass N") in committed jobs: the gains are the final state, not a trial. **The Full profile is required** (precondition 0c); under Full the Careful limits (`track_fader` -60..+6, `fader_change` +-12) are not enforced, so there is no +6 cap, no common shift for it and no 12 dB stepping: faders are absolute within the model range `-60..+24` dB (the tool's own validator; the engine's is `kMinGainDb`..`kMaxGainDb` = -144..+24), and a value outside it is the only clamp (decision 3). Why not a rebuild: the builder writes `learn_taste` 0.0 and no `learn_*` bias, and Learn is a later live step (G4 order), so a rebuild loses the Learn state the stems must include. `--gain measured --gains-file` stays as the record and the fresh-rebuild path; whoever rebuilds MUST re-run Learn afterwards. **Learn guard:** the tool refuses when EVERY `learn_sub, learn_bass, learn_lowmid, learn_mid, learn_pres, learn_air` of EVERY Track Finisher insert is 0, unless `--no-learn-ok`. `mixer.read` only carries the first 8 params of an insert, so `learn_*` are read with `insert.get` per Track Finisher insert (ids enumerated from the paged `mixer.read`); `learn_taste` is not used by the guard.
3. **Algorithm (stem-linear, two correction passes, absolute faders).** In the no-Main domain, per role r:
   - Render ONE stem of every strip of the role (`render.subset`, `strips` = all of them, `range` = the role's window, default 119.465-174.465 s session time = 115-170 s bounce clock + 4.465 s, 11f.4) and ONE reference of all strips; same `sonora-analyze measure` as `rack-loud-solve.py`. Level re mix `m_r = L_stem_r - L_mix`.
   - Offset `o_r = target_r - m_r` (targets: decision 4); wanted fader `w_r = fader_r + o_r` for every strip of the role (strips of a role move by the same dB).
   - **Common error and spread.** A constant gain moves the gated integrated loudness of a stem by exactly that gain (the relative gate scales with it; a stem under -70 LUFS is refused), so after the writes `L_stem_r' = L_stem_r + o_r` exactly in the no-Main domain. The mix is not a function of one stem: every stem now sits at `target_r + L_mix0`, the new mix is `L_mix0 + D`, and every role's relative error is the same `-D`; `D` belongs to the target set and to how the rack stems add, not to a fader. A pass that chased it would run away by `D` per pass. So the tool splits `res_r = measured_r - target_r` into the common `M = mean(res_r)` (reported, never chased) and the spread `s_r = res_r - M`; pass 2 corrects only `-s_r`.
   - **Level-neutral constant `c`, absolute faders.** Levels are relative; the mix keeps the loudness it started with by `c = c_n = L_mix0 - L_mix_final` (positive = the mix got quieter; added to every strip fader, all roles equal). **How `c_n` is obtained:** from the pass-2 render by the linear model, no extra render: after pass 2's writes the tool renders the mix once (`L_mix_pass2`, needed anyway for the verdict) and computes `c_n = l_mix0 - L_mix_pass2`; the constant is written as a last committed `strip.set` batch (every strip `+c_n`; a pure common gain, so every relative level and the common error `M` are unchanged by exactly `c_n`), and the report states `L_mix_final = L_mix_pass2 + c_n` as the linear PREDICTION, not a measurement. A fourth render of the mix confirms it only when `--confirm-level` is given (cap then 4 render rounds). Test: `L_mix_final = l_mix0 + c` (c = 0 when `c_n` rounds to 0.0) in the linear model within 0.05 dB. A role that would land outside -60..+24 dB after `c` is the only case reported as clamped (held at the limit, residual listed, exit 3); the round-2 snare at +8 dB is simply +8, with no shift. If the final constant made some strip leave the range, `c` is reduced for all strips equally by the excess and the report says so (relative levels preserved).
   - `l_mix0` is the no-Main mix level measured at the START of pass 1, before any write; it is stored in the gains file with `c`, `pass` and the clamps; a re-run takes `--gains-file prev.json` so the constant is referenced to the original `l_mix0`, not to the adjusted session (no drift). Pass 1 writes with `c = 0`; pass 2 writes the spread correction; the constant `c` comes last as above.
   - Sequence inside one run: bypass (decision 1) -> baseline render (stems + mix) -> pass 1 writes + commit + re-render -> pass 2 spread correction + commit + re-render -> `c` batch + commit -> un-bypass and verify -> verdict. Render rounds: baseline, after pass 1, after pass 2 (3, the cap; 4 with `--confirm-level`), and 2 correction passes; if the spread is above 1 dB after pass 2 the report says so and stops. The global level of the finished mix is not this tool's goal: Trim/`loud` (ADR-0356 s.16/17) own it.
   - **Spread meaning with the nonlinear Master.** Scored numbers are in the no-Main domain. (The informational Main-active render that used to follow the un-bypass was dropped on 2026-12-22, see the 11f.4 amendment: a stem alone through the Main is not the stem inside the mix; Dense with `level_match` changes the balance, 0b: up to 1.4 LU.) With `--domain main` the tool reports a spread floor or exits 3, never claims 0.
4. **Targets: one rule, data file with provenance (amended 2026-12-22, G4 round 3: clock and sparse roles).** `tools/rack-role-level-targets.json`: `{schema: 1, window_s: [115, 170], clock_offset_s: 4.465, domain: "nomain", roles: {role: {lu, json_path, tolerance_lu, kind[, window_bounce_s]}}}`.
   - **Clock.** `window_s` and every `window_bounce_s` are on the research BOUNCE clock (0b measured 115-170 s from the bounce start, sample 214320 at 48 kHz). The bounce starts 4.465 s into the session, so session time = bounce time + `clock_offset_s` and `render.subset` gets session time: the default window is **119.465-174.465 s** (round 3 sent 115-170 as session time, 4.465 s early; with the corrected window ten roles fit within +-1 LU). `--window START END` stays an override in SESSION time and replaces the default window only.
   - **Rule.** The value is `roles.<key>.all.level_re_mix_nomain_lu` of `brain/research/2026-12-20-role-profiles-from-the-mix.json` (the whole window, Main bypassed). **Exception, by data: a role may carry `window_bounce_s: [start, end]` and the `json_path` of that window's value.** Why: the song has long vocal gaps (the lead and the backs sing from about 5-6 s to about 100 s of session time and return at about 172.5 s; see the amendment below), so over the default window their stems are bleed and one onset. For such a role the tool renders its stem over its own window (session time, bounce + offset: **24.465-94.465 s** for the verse window 20-90) and the MIX over the same window, and `level re mix` is the difference of those two; the target is the value measured over that window. Everything else (offsets, common error and spread, constant) is unchanged. `vocal_lead` and `vocal_backs` carry one (amendment below; `vback` was first left on `all` because round 3 had it within tolerance, but its default-window stem is bleed, so that was luck): the other roles' `all` values are present and, in round 3, nine roles fit within +-1 LU on the default window; `solo` (present only in s1), `keys` (silent in s3) and `clean` (s1 only) likewise keep `all`. A test cross-checks that every row equals the JSON value at its own `json_path` and that a row's window is the research window named in its path.
   - **Refusal.** A role window whose stem is below -70 LUFS (or not finite) is refused with the role and the window named; it is never chased. The mix render must not be silent either.
   - **Report.** The table has a `window (s, session time)` column per row, and the report states the default window.
   - **Amendment (2026-12-22, vocal_lead window; replaces the s3 window above).** The window 150-170 s bounce clock (154.465-174.465 session) was WRONG: in this song the lead (Voz, Voz3, voz5) sings from about 5 s to about 100 s of session time, is silent from about 136 s to about 172.5 s and returns at about 172.5 s, so that window holds about 2 s of the lead (an onset after silence); `roles.vlead.s3` and `all` of the research JSON (raw I -14.6, LRA 29.3) were built on that onset, and the tool chased +11.59 dB on the three vocal faders, several dB too hot (the research MD's "only S3 has singing" is false; erratum added there). The row now uses the verse: `window_bounce_s` [20, 90] (session 24.465-94.465, 70 s, phrase gaps of 2-4 s only; per-2 s RMS of the raw stem: 25 of the 35 two-second blocks are above -30 dBFS and 30 above -40; the 5 below -50 are the 2-4 s breaths at 38, 50, 68, 84-86 s), `json_path` `roles.vlead.verse.level_re_mix_nomain_lu` (a key ADDED to the research JSON with its `measured_on` note) = **-3.4 LU** (main -3.6). Measured on the frozen reference mix, same method as every `*_nomain_lu` (10 Main inserts bypassed; stem = `render.subset` of the three strips, sends included; mix over the same window; BS.1770 integrated): window -3.41 (stem -24.75, mix -21.34 LUFS), halves 20-55 -3.24 and 55-90 -3.58 (spread 0.34 LU, inside 1 LU). The old -3.0 happened to be close; the harm was the window, not the number.
   - **vocal_backs (same date, review of PR #1373).** The backs (Voz 2, Voz 4, Voz6) sing in the same stretches: per-2 s RMS of their raw stems is above -50 dBFS in 1 of 28 blocks of the default window (rest -120 or -51..-61 dBFS, back at 172.5 s), so their `all` and s3 values are bleed and an onset (research stem -41.4 LUFS). The row now has `window_bounce_s` [20, 90] and `roles.vback.verse`: stem -42.47, mix -21.31 LUFS, **-21.2 LU** (main -21.1), halves 20-55 -20.71 and 55-90 -21.44 (0.73 LU apart); the old -18.8 was 2.4 LU too hot. Other roles (keys, guitar_clean, guitar_lead) are active 14-20 s of the default window and their `all` targets were measured as integrated LUFS over that same window (stem and mix), so they keep it.
   - **Pre-write guard (same date).** After the baseline round and before any fader write the tool refuses a role whose stem over its own window is below -50 LUFS integrated or whose baseline is more than 30 LU from its target, naming the role and window (`check_baseline`; the -70 LUFS silent refusal stays). The Main-bypass restore still runs.
   - **Informational Main-active table dropped (same date).** A role stem alone through the Main measures how the Main reacts to a stem alone (onset artifacts, level_match), not the stem inside the mix, and cost one more render round; `--domain main` and the `main_lu` targets stay. The report no longer prints `with the Master active`.
   - **Known limit.** The vocal stem is also distorted by the Finisher's onset-after-bleed defect (the plugin's own fix, another task); the tool does not compensate for it.
   Rows (builder role <- json key: value): snare <- snare -5.1; kick <- kick -12.5; overheads <- oh -11.4; bass <- bass -11.1; guitar_base <- gbase -6.3; guitar_riff <- riffs -4.0; guitar_lead <- solo -5.1 (the 0b table's -4.7 is the s1 value `solo.s1`; `solo.all` is -5.1 and replaces it); guitar_clean <- clean -16.1 (finished-only measurement, flagged); vocal_lead <- vlead.verse -3.4 on window 20-90 bounce (`vlead.all` -2.2 and `vlead.s3` -3.0 are not used, see the amendment); vocal_backs <- vback.verse -21.2 on window 20-90 bounce (`vback.all` -18.8 is not used); keys <- keys -3.2. The file also carries each row's `level_re_mix_main_lu` (same window as the row) for `--domain main` (the informational render was dropped, see the amendment). `toms` (estimated -35..-40) is reported with no offset; `hats`, `vocal_texture` and rows without a target are skipped (offset 0, listed). `drum_bus` is a bus, not a strip role. Tolerance +-1.0 LU per role. **Targets are read only from this file, never from a hand mix at run time**; the CLI takes no hand-mix or `--reference` argument (a test asserts it). The 0b table header gets a one-line note stating the same rule.
5. **Group = role.** Strips of a role are one stem and one offset; the snare's three strips move by the same dB and their balance inside the role is untouched. The stem is `render.subset` with all of the role's strips (sends Include: strip's own bus and room paths play, as in the mix); `render.solo` (Private sends) is not used for a role stem because it would drop the room send the stem has in the mix.
   **Target group (G4 round 3, 2026-12-22).** A target belongs to the research GROUP, not always to one builder role. `vlead` (-2.2 LU) is the lead plus two texture tracks, but the builder maps only the lead to `vocal_lead` and the other two to `vocal_texture` (no target), so round 3 asked the lead alone to reach the group's level: residual -17.8 LU, fader +23.53 dB. The targets file therefore carries `stem_roles` on `vocal_lead` (`["vocal_lead", "vocal_texture"]`): the stem measured includes the texture strips and every strip of the group moves by the same OFFSET (not the same absolute fader, so unequal starting faders keep their difference, as the snare's three strips do). `vocal_texture` stays unscored (listed as skipped, no row) but its strips move with the lead, and the gains file carries its own value (mean of its strips), which `--gain measured` applies as for any role (`vocal_texture` is a known builder role). `vocal_backs` was checked against the same definition and is not mis-grouped: research `vback` is the harmonies plus Voz 2/4/6, and the rules map `^voz harm.*` and `^voz ?[246]$` to `vocal_backs`; its +11.9 dB fader in round 3 is the plan's own -18.8 target against a quiet raw role, not a grouping error. Other roles are unchanged.
6. **Where it lives.** New `tools/rack_levels.py` (pure core: grouping, offsets, common/spread, clamp, constant, table, verdict; no I/O beyond the targets file), all measurement through injected callables `render_stem(strip_ids, start_s, end_s) -> path`, `measure(path) -> lufs`, `read_faders() -> {strip: db}`, `set_fader(strip, db)`, plus the session/roles listing. New `tools/rack-role-levels.py` (CLI, mode 100755): `SESSION_DIR --endpoint PATH --roles ROLES.json --out gains.json [--gains-file prev.json] [--domain nomain|main] [--window 115 170] [--no-learn-ok]`. It loads `RackError`, `session_id_of`, `measure_file`, `wav_complete`, `bounce_candidates` from `rack-loud-solve.py` by `importlib`, and defines its OWN `AgentClient` subclass overriding `begin()` (the base `__init__` calls `begin()` with the hard-coded intent "rack-loud-solve: loud trials"; the subclass supplies "rack-role-levels: ..."), without editing that file. Driving rules copied from `rack-loud-solve.py`: `agent.begin` before any tool, MCP names with `.` replaced by `_`, 20 calls/s gap, `--endpoint` required with no default, refuses unless `session.info.session_id` equals the id read from SESSION_DIR (and refuses when none), never the owner's running engine, the Main inserts bypassed only on the generated rack session, restored before the report.
7. **Render file.** `wait_for_render` takes the file from the answer of `render_subset` (`file`, relative to SESSION_DIR; the answer's `render` name) and polls it with the same size-stable + `wav_complete` check, bounded by polls, not by the clock. Whether the engine appends `_NN` to `<name>.wav` is unverified: if the named file does not exist the tool resolves `<name>_NN.wav` with `bounce_candidates`, else fails with the named path. No hard-coded `c_<role>_01.wav`.
8. **Acceptance output.** Per-role table: `role | strips | target | measured | residual | spread | offset | fader (final) | clamped?`, then `M`, `L_mix0` and `L_mix_final`, the constant `c`, skipped and clamped roles, the verdict (no Main-active table, 11f.4 amendment). Exit 0 every scored role within +-1.0 LU of target AND `|M|` <= 1.0; 3 not within (table printed, gains file written, strips committed so the owner can look); 1 error or refusal; 2 usage. Printed with it: "level balance within +-1 LU per role is the criterion of THIS step, not the final tolerance table; tone, crest, LRA, width and the whole-mix compare --check are measured elsewhere and may still fail." The report never says "within tolerance" for the rack.
9. **Refusals.** A role with a target whose stem is silent (< -70 LUFS or not finite) or has no strips: refuse, name the role, write no strip fader (the un-bypass still runs). A roles-file strip missing from the session: refuse. A gains file with an unknown role, non-finite value or one outside -60..+24 dB: refuse (one validator in `rack_gain.py`, shared with the builder). A strip fader the engine refuses: stop, run the restore (decision 1), report the refused strip, value and reason; never retry with a clamped value.
10. **Builder (R1).** The builder always writes the top-level session `name` as `rack-<basename of --out>` (it already writes `name`; a top-level free-form field the reader keeps; if the basename already starts with `rack-` it is unchanged): that is the marker precondition 0b requires, and `test_rack_session.py` asserts it and that the session still opens (`common/model/tests/rack_session_open.py`). Gains mode: `--gain measured --gains-file X.json` (required with it, refused with other modes and with `--gain-offset-db`): file `{schema: 1, gains_db: {role: dB}, l_mix0, c, window_s, targets_sha, pass}`; each strip gets `gains_db[role]` (absolute from the zero base, absent role 0.0, rounded 0.1; `c` is already inside the values). Digest records mode and the SHA-256 of the file. The other three modes stay byte-identical. A rebuilt session has `learn_taste` 0 and no `learn_*` bias: re-run Learn before the next measurement.

### Tests (python, fakes; no engine, no sonora-analyze)

`plugins/native/finisher/tests/test_rack_levels.py` (core, fake engine: stem level = base + fader, mix = power sum of stems, `bypass` flag), registered like the other rack tests (`native_finisher_rack_levels`):
1. Convergence: pass 1 puts every role at target plus the common `M` (+-0.05); pass 2 offsets are 0 +-0.05; a model with `M` = +2.5 reports it and does not run away over 5 forced passes.
2. Reachability under the Full profile: a role needing +8 dB gets +8 with no shift and no clamp; a role needing -80 (or a final constant that pushes a strip past +24) is held at the limit, flagged clamped, residual listed, exit 3, and a later pass does not move it; the Careful-profile fake (refuses `render.subset` with "needs the full profile") makes the tool exit 1 at the probe before any write; a fake that refuses a `strip.set` makes the tool restore and exit 1 without a clamped retry.
3. Zero-stem refusal (silent stem; empty strip list) names the role, writes no strip fader, and the un-bypass still runs.
4. Role without target (hats, vocal_texture, toms): skipped, offset 0, listed, not scored.
5. Group offsets: three snare strips get the same dB; the stem request carries all three ids; one value per role in the file.
5b. Target group: the `vocal_lead` stem carries the lead and texture strips (the lead alone is never the stem); every strip of the group moves by the same offset, unequal starts keep their difference; no clamp when the lead alone is far below but the group is on target; texture is skipped, not scored, and the gains file carries its value; the targets file lists `stem_roles` only on `vocal_lead`; `test_rack_session.py` measured case applies `vocal_texture` to a `Voz3` strip.
6. Idempotence: a run on a session already at the solution writes the same faders (+-0.1 dB) and offsets 0.
7. Level-neutral constant referenced to `l_mix0`: final mix within 0.05 dB of `l_mix0` in the linear model; a re-run with `--gains-file prev.json` keeps referencing the original `l_mix0` (no drift over 3 runs); the file carries `l_mix0` and `c`.
8. Domain and bypass: the fake renders the LIVE (committed) state only (staged writes invisible, as the engine); every render follows the committed Main bypass; each step is its own begin/commit pair and the fake refuses `agent.begin` while a job is open; an exception raised with a job open still restores (`agent.rollback`, then begin, bypass, commit, read back); the restore returns each insert to its RECORDED state; a signal mid-pass restores; a refused restore prints `MAIN BYPASS LEFT ON` with ids and the faders written, exit 1; start with a Main insert already bypassed -> refused naming ids (0d), and `--main-was-bypassed` runs and restores to bypassed; session name without `rack-` -> refused; `--domain main` renders without any bypass and uses the `_main_` targets.
9. Nonlinear Master fake (compressive: Main-active stems change by `0.7 x` the gain): in the no-Main domain the loop still converges; with `--domain main` the tool reports a spread floor or exits 3, never claims 0.
10. Learn guard on the real names: the fake `mixer.read` returns only 8 params per insert and hides `learn_*` (as the engine), pages at 100 with more than 100 strips; `learn_*` are read with `insert.get` per Track Finisher insert; refuses when all six are 0 everywhere, runs when one is non-zero or with `--no-learn-ok`; a builder-fresh fake (all 0) is refused; `learn_taste` alone does not satisfy the guard.
11. Render file: taken from the answer's `file`; `_NN` fallback through `bounce_candidates`; progress-bounded wait (fake sleep, no clock).
12. Level constant: `L_mix_final = l_mix0 + c` within 0.05 dB in the linear model, `c` batch is a last committed job, `--confirm-level` adds the fourth render, a re-run with `--gains-file` keeps the original `l_mix0`; `mixer.read` paging (limit 100) is followed to the end.
13. Targets file: each row equals the research JSON value at its own `json_path`; no hand-mix/reference argument; `--endpoint` required; session-id mismatch and missing id refuse; the first tool call is `agent_begin` with the subclass intent; tool names have no dots.

`test_rack_session.py` extended: `--gain measured --gains-file` applies the file to every strip of each role (snare x3), absent role 0.0, refuses unknown role, non-finite, outside -60..+24, missing file, other `--gain` mode, `--gain-offset-db`; the other three modes are byte-identical to today; the digest changes with the file.

### Slices (one feature, one PR; the engine already has what it needs)

| Slice | Agent | Diff. | Risk | Tier | Files |
|---|---|---|---|---|---|
| R1 builder `--gain measured`, shared validator, tests | plugin-engineer | S | med (a tool; the other modes stay byte-identical) | sonnet | `tools/build-rack-session.py`, `tools/rack_gain.py`, `plugins/native/finisher/tests/test_rack_session.py` |
| R2 core, targets, tests 1-7, 9, 12 | tester + plugin-engineer | M | med | sonnet | `tools/rack_levels.py`, `tools/rack-role-level-targets.json`, `plugins/native/finisher/tests/test_rack_levels.py`, `plugins/native/finisher/CMakeLists.txt` |
| R3 CLI and MCP driver, tests 8, 10, 11, `rack-acceptance.py` prints the command and a level-balance report line | plugin-engineer | M | med (drives an engine; writes strip faders only through `strip.set`, bypass only on the generated rack session) | sonnet | `tools/rack-role-levels.py` (100755), `tools/rack-acceptance.py`, `test_rack_levels.py` |

Review: code-reviewer sonnet; no RT path, no contract. Option (i) needs no engine change: the grades stay M / med / sonnet. Risk note: the tool COMMITS a bypass on the Main strip, so the restore, the already-bypassed refusal and the `rack-` marker refusal are the load-bearing parts and are tested (tests 8 and 12 plus the builder marker test). If a live check shows an engine change is needed (a staged-aware `render.subset`, a missing render-file name), that is engine-side work: high risk, opus, its own PR; this tool PR then waits or ships with the stated fallback.

### Delivery order

PR-B (T3: `rack-loud-solve.py`, `rack-acceptance.py`, `test_rack_loud_solve.py`, #1358/#1359) is merged: PR-C = R1+R2+R3 starts from main, base main, one PR (one tools-context gate). PR-A (Tone/Trim, finisher plugin) is independent of these files, either order. G4 round 3 (tester) needs A, B, C: build `--gain zero` -> Learn -> `rack-role-levels.py` (baseline, pass 1, pass 2, commit through `strip.set`: no rebuild, Learn kept) -> tilt step -> Trim/`loud` loop -> `compare --check`. If the session is rebuilt anywhere in that chain, Learn is re-run after the last rebuild and the tool's Learn guard checks it.

### Unverified (answers from the code where possible; the rest to G4 round 3 / the researcher)

1. Answered from code: stems are NOT pre-Master and `render.subset` plays the LIVE document, so staged writes are not heard (decision 1: committed bypass and committed faders). Live check: commit +6 dB on one role's strips, `render_subset`, the stem must move 6.0 +-0.1 LU with Main bypassed (and visibly less with Main active, the `--domain main` case); and that `insert.get` reports the bypass flag after commit.
2. Answered from code: group renders use `render.subset` with Include sends, so strip, bus and room paths play (decision 5). To confirm: three snare strips' stem plus the others add to the mix within about 1 dB (round 2 found that with Main active).
3. Answered from code: the file is the answer's `file`; to confirm whether `_NN` is appended (decision 7 resolves both). The strip-gain tool exists (`strip.set`); Under the Full profile `track_fader` and `fader_change` are not enforced (read from `agent_policy.cpp:87`, not run). To confirm live: that the session runs under Full (the probe in 0c), that a +8 dB `strip.set` is accepted, and that the marker name round-trips through the session reader.
4. That `M` is small (|M| <= 1): the hand targets come from a hand mix whose stems share buses, the rack adds them differently. If large, +-1 per role cannot hold against the mix and the owner chooses a consistent target set.
5. That Learn is level-independent and writes a non-zero `learn_*` bias somewhere on a real recording (`learn_tool.cpp` emits `bias_db` per band within +-6 dB; a run whose Learn is all zero would trip the guard, which is the intended loud failure); that the 115-170 s window transfers to the whole song (keys and the vocal vary by automation, up to 2 LU).
6. `tools/rack-role-gain.json` stays as the `role-level` diagnostic; retiring it is a later cleanup.

## 11g. Mix reference for the rack builder (architect amendment, 2026-12-22)

Subject: `tools/build-rack-session.py` (494 lines in the builder's own branch; it is not on main at the time of writing, so the implementer rebases on whatever has landed). New code goes in a NEW module (suggested `tools/rack_mix_reference.py`, imported by the builder), never into the builder: the file limit is about 500 lines.

### Why
Measured 0b gaps that the Finishers cannot close, because they are session data, not plugin work:
- Pan. The raw backup has Guit L +1, Guit L 2 -1, Guit R -1, Guit R 2 +1. L and L 2 are the same part (correlation 0.93); L vs R is about 0. Each side therefore carries both parts and the rack mix is too narrow: side/mid -12.63 dB vs -6.96 dB, correlation 0.897 vs 0.66, 150-400 Hz correlation 0.88 vs 0.36 in the hand mix. The reference mix has L and L 2 at -1, R and R 2 at +1.
- Volume lanes. The reference lifts CX.Tratada, T1-T3, CH, OVERS, all keys, Voz, Voz 2, Voz 4, Voz 6 by +1.5..+2.2 dB over bounce time 100-160 s; Guitar Solo up to +4.0; the Teclado bus adds +2.0; the Vozes bus has 168 points (-1 dB in the breakdown, +6.5 dB in the outro). The rack has none of it. Rack minus hand short-term loudness is -3.8..-4.6 dB over 100-170 s, which explains LRA 9.4 vs 3.76.

### Option: `--mix-reference SESSION`
Optional. Without it the builder output is byte-identical to today (regression test). The reference is a read-only session file: opened for reading, never written, never copied into the repo, never listed in a report with its path. The owner's paths are never committed; tests use synthetic sessions only.

Matching: tracks that exist in both by name, plus the `Name.dupN` aliases the builder already resolves. A track in only one of them is untouched and listed in the report.

1. Pan (always copied when `--mix-reference` is given). Value and units are the session's own (-1 left .. +1 right); copied as is to the matching rack track. Acceptance: guitar bed width and the 0b stereo metrics (side/mid, correlation, 150-400 Hz correlation) move toward the hand mix; the G4 compare reports them.
2. Volume lanes. Default recommended = copy; `--mix-reference-lanes {copy,none}`, default `copy` when a reference is given.
   - Units dB, points as `(time_s, gain_db)` with time in session seconds, as the reference stores them (convert from samples if the file stores samples, using the reference's own sample rate). Sign preserved (+ = louder).
   - Interpolation: linear in dB between points, held flat before the first and after the last point. A track's lane = its own lane plus the lanes of the buses it feeds, summed point-wise in dB on the UNION of the points' times (each lane evaluated by that interpolation at every union time). The rack has no such buses (<= 5 only, none from the reference), so bus lanes are folded into member tracks this way and the bus itself is not created.
   - The four guitar tracks: their own lanes are replaced by the reference's guitar lane (the Gtr Base Match lane) only if that lane exists in the reference; else the builder's current lanes stay and the report says so.
   - Cap: at most 256 points per track after folding. Over the cap, drop points whose removal changes the curve by less than 0.05 dB (Ramer-style thinning, endpoints kept), then, if still over, report and keep the first 256 by that thinning order. The Vozes bus (168 points) folded into 4 vocal tracks stays under the cap in the normal case.
   - `automation_mode` stays `read`. Nothing is written in touch/latch; no engine change.
3. Mute and solo are NOT copied. The reference mutes the four raw guitars because it plays a processed print that the rack cannot rebuild with plugins; copying the mute would silence the guitar bed. The report lists reference mutes it ignored.
4. Extra tracks. Tracks present and unmuted in the reference but absent in the rack (two Voz Harm tracks panned +-0.4, CX.Tratada): add one only if its audio file exists in the backup zip's session folder (the builder checks the zip listing). Roles: Voz Harm -> `vocal_backs`; the treated snare stays `snare` (owner decision). If the file is not in the zip: skip and report ("not in backup: <name>"). Never copy audio from the reference session's folder. An added track gets pan and lane by the rules above, one AS Track Finisher Modern, no other insert.
5. Gate and reproducibility.
   - The output session carries only tracks + Finishers; reference pans and lanes are session data, not plugins. Buses stay 5 (<= 6), EQ inserts 0 (<= 20). `build-rack-session.py --check` and `rack-acceptance.py --check` keep enforcing these and keep reporting 5 buses / 0 EQ; a reference adds no bus and no insert.
   - Same inputs -> byte-identical output (stable ordering by track name, no timestamps).
   - New test `tools/tests/` (name by the builder's test convention) with a synthetic reference session: pans of L/L 2/R/R 2 copied; a bus lane folded point-wise into two members (check values at a union time and between points); guitar lane replaced when present and kept when absent; mute/solo not copied; an extra track added only when its file is in a synthetic zip and skipped otherwise; point cap; read-only (reference file hash unchanged); no `--mix-reference` -> output byte-identical to the baseline; `--check` still passes with 5 buses / 0 EQ.

### The philosophical cost (stated, not hidden)
Pan and lane copying brings the owner's mix decisions into the rack while the Finishers do the processing. The rack then no longer shows what the plugins alone achieve; part of the 0b gap is closed by session data. This is why the option is explicit and off by default, documented in the builder's `--help` and in the acceptance report header ("mix reference: pan N tracks, lanes M tracks"). The owner can reverse it by rebuilding without the flag; G4 should run once without and once with it so the two results are both on record.

### Delivery, grades, who
One feature, one PR, one context (tools/ + tests), landing after the builder is on main.
| Slice | Difficulty | Risk | Tier | Who |
|---|---|---|---|---|
| M1 `rack_mix_reference.py` (read reference, match names/aliases, pan, lanes fold/interp/cap, extra tracks check) + hook in the builder (flag only) + synthetic test | M | low | pleno | one implementer (tools/python) |
| T1 tester runs the new test and the builder `--check` | S | low | pleno | tester |
| R1 review of the diff | S | low | pleno | code-reviewer |
No contract and no ADR: N/A, because it is an offline tool option that writes the existing session format (pan, volume lane, automation mode `read` already exist) and changes no header, wire, engine or plugin state. The only contract-like fact is the `--check` limits, unchanged.

### G4 re-run after this lands (tester; the real run touches only `/mnt/dados/gravacoes`)
1. Rebuild the session into a new folder (the builder refuses to overwrite): `tools/build-rack-session.py --backup <backup zip> --roles <roles.json> --mix-reference <reference session, read-only> --gain zero --out /mnt/dados/gravacoes/uofend-rack-mixref/`.
2. Learn once as the L1 tool step (render_subset per role -> `sonora-analyze finisher-learn` -> one SetInsertParams batch per insert).
3. `rack-role-levels` (per-role levels), then `rack-loud-solve` (level solve against the targets).
4. `sonora-cli mix.bounce --out rack.wav`; `sonora-analyze compare rack.wav <_11 bounce> --targets brain/research/2026-12-20-role-profiles-from-the-mix.json` and per-role compares.
5. Compare with the no-reference run: side/mid, correlation (full and 150-400 Hz), short-term loudness over 100-170 s, LRA (target near 3.76), per-role tonal tolerance +-0.5 dB. Write both columns to `planning/reviews/role-rack-acceptance.md`.

### Unverified
- That pan copy alone moves side/mid and correlation as far as the hand mix (the hand mix may also use widening that is not pan); measure after step 5.
- That the reference stores lane times in the unit assumed above; the implementer reads the real session format from the builder's existing parser and states the units in the test.
- That the Voz Harm and CX.Tratada files exist in the backup zip (checked by the builder at run time).

### Open questions (defaults)
- Lanes on by default when a reference is given? Default yes (`copy`); `none` keeps pan only.
- Should the guitar lane replace the four raw lanes? Default yes, only if the reference lane exists.
- Mute/solo copy? Default no.

## 11h. Air, high cut, notes and band width (architect amendment, 2026-12-22)

Plan in `planning/plans/finisher.role_rack.11h.md` (approved): Modern-only params appended to state v3 under ADR-0356 section 19 (no new ADR number, protocol stays 128): Master `air`, `air_hz`, `hicut_hz`, `hicut_slope`, four `note*` bells; Track `hicut_hz`, `hicut_slope`, `mono_hz`, `width_hz`, `width_low`, `width_high`. All IIR, latency 0, not automatable, default = not run (Classic and Modern-at-default bit-identical). Three PRs: bass_mono side-crossover refactor, contract, feature + `rack-finish-solve`; then G4 round 4.

## 12. Risks and open questions

| Question | Recommended default |
|---|---|
| Paths change today's Track Finisher sound or CPU for existing sessions | Paths off for v2 state and schema-1 profiles; identity golden test; CPU measured per profile |
| Track Finisher core grows into a god file | New files per domain (paths, macros, learn, glue); `stages.cpp` not grown |
| CPU over class C with paths | Eco variant or profile gated off (ADR-0011 3.5); measured in S1, unverified now |
| Sub-60 Hz boosts (44 Hz +12, 42.5 Hz +8.3) overload or eat headroom | Reproduced in Modern; measured rails (A.9): low-end gain capped by level_match and true-peak ceiling, HPF required under any sub-60 boost |
| Main polish beyond "rumble and headroom" | Small Glue stage, off by default; stacked EQs folded into the `dense` tonal stage (C2) incl. sub-60 Hz boosts; narrow/taste moves in its taste layer (C3) |
| Profiles tuned to one song | Relative params + Learn; E2 on a second song; owner listens |
| A new song inherits this song's notches blindly | Recording-specific layer entries are flagged; on another song Learn re-measures them and offers them as suggestions, applied only if found |
| Static fader balance not reproduced | `level_re_mix_db` per role; first fix a macro, recorded as a manual touch |
| Copying proprietary presets / artist settings | Out of scope; targets only from our own measurements; lossless references the owner uses are measured, never redistributed or named |

Decisions taken by default:
0. Section 00: one plug-in, `engine` = classic | modern in state; old sessions load Classic, bit-identical; Classic code and data frozen copies; merge gate on the official session.
1. No new plug-in: roles are profiles of AS Track Finisher; parallel paths are new stages inside it, built from the existing native kernels; Tonal Trim blocks stay the tonal stage and Learn's engine.
2. The recipe idea is profile data schema 2 in the existing `profiles_*.json`, not a parallel format.
3. Contract = ADR-0356 amendment (sections 11-14), Finisher `state_version` 3 with absent values that keep v2 sessions identical.
4. ADR-0356 s.9 amended for Modern only (boosts under 60 Hz reproduced, with measured rails); Classic keeps the ban (owner, 2026-12-20).
5. Master: small optional Glue stage + `dense` profile; Clip+Limiter replaced by the existing true-peak ceiling; stacked EQs folded into the tonal stage (C2); Stereo Lock's per-band balance reproduced by the Modern Stereo Balance stage (existing kernel) on Main and guitar_base.
6. Sala stays a shared return (one AS Reverb) in the acceptance session.
7. Three layers kept (11b); `finisher.apply` becomes `finisher.apply` (profile + Learn).
8. Acceptance session `/mnt/dados/gravacoes/uofend-rack/`, roles from names via `roles.json`.

Waits on the owner:
1. (answered 2026-12-20: sub-60 Hz boosts stay in Modern; nothing is left out.)
2. Whether Master may get the Glue stage (amendment of the "never polish" rule).
3. A second song's raw multitrack for E2.
4. The listening verdict; nothing is called "perfect" before it.
5. Backup vs official session regions if the backup predates the edits (default: official session's regions, read-only).
6. Approval for the G4 real run to write `/mnt/dados/gravacoes/uofend-rack/` (default: tester runs it, folder already named by the owner).
7. Whether Modern tonal tolerance +-0.5 dB per role is the bar (default yes) and whether profiles over class C may ship eco-only (default yes).
8. Whether Learn must become a one-click engine command (default: no; tool step L1 now, engine edge only with its own ADR later) and when the status channel + S5b meters land (default: after the listening).

## 13. Done =
- [ ] contract PR merged (ADR-0356 amendment, Classic tests (a)(b)(c) green)
- [ ] protected-session merge gate (section 00) passed on every PR
- [ ] every slice merged into `feat/role-rack` by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done (E3 owner listening recorded separately)
- [ ] quality checks of section 9 reported (CPU class per role, latency per role)
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
