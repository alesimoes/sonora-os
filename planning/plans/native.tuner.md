# Plan: native.tuner - the Sonora Tuner follows the session key in VST3 and on insert

Status: approved   (approved only by architect sign-off, below)
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-11-18
Covers: BACKLOG `native.ai_analysis.key_vst3` and `native.ai_analysis.key_seed` (#845),
and reconciles the stale line "N2 slice 8: the tuner's DSP" and progress item `native.tuner`.

## 0. Remaining work, re-checked 2026-11-18 on origin/main (architect)

Nothing implementable is left. Evidence:
- Slice A landed as #993 (`17ce6b0b6`): `key_follow.h`, `tuner_vst3.h`, ADR-0294
  (indexed), `test_key_follow_vst3.cpp`, and `native_tuner_vst3_key_table`
  (plugins/host) which checks the table against the built bundles. R1 is
  measured: Key/Scale ParamIDs are 2 and 3, not the plan's assumed 1 and 2.
- Slice B landed as #998 (`8e582d69f`): add and replace seed the tuner from the
  session key.
- DSP: #383, #592, #734 (ADR-0077, ADR-0181). The BACKLOG line "N2 slice 8" is stale.
- Only bookkeeping remains, and it is the coordinator's (no implementer edits it):
  tick `native.ai_analysis.key_vst3` and `native.ai_analysis.key_seed` (#993, #998)
  and the stale "N2 slice 8" line.

Gated on the owner or hardware (not engineering):
1. Listening run of the tuner on real voices (progress `native.tuner` stays
   "doing, hardware run left"); owner/host.
2. QA scenario 2 (VST3 tuner in a host on Windows), if not yet run; the
   appliance installs LV2 only.
No follow-up task is planned. `native.ai_analysis.key_suggest` is a separate item.

## 1. Goal and user experience  (architect)

State on origin/main (checked 2026-11-18):
- The tuner's DSP is DONE: `plugins/native/tuner` has YIN detection
  (`tuner_pitch.h`), formant-preserving PSOLA, key/scale/speed/amount/range/
  reference parameters (#383), and the real-voice evaluation (`tuner/eval`,
  #592, #734; ADR-0077, ADR-0181). The BACKLOG line "N2 slice 8: the tuner's
  DSP" is stale. The coordinator ticks it in its chore PR (an implementer
  never edits BACKLOG). No engineering is open under it.
- Progress item `native.tuner`: the only part left is the hardware/owner run
  (listening on real voices). It stays "doing, hardware run left". The two
  follow-ups below are separate BACKLOG items; they do not reopen it and do
  not block closing it.
- ADR-0247 (session key) works for the LV2 tuner: `session_key_operation`
  moves Key/Scale of every LV2 tuner insert. Two follow-ups it names are open.

What the user sees:
1. Key follows in VST3: with a session key set, a Sonora Tuner loaded from the
   VST3 bundle (the Windows path, ADR-0008) moves to the key like the LV2 one.
2. Seed on insert: inserting (or replacing in) a Sonora Tuner into a session
   that has a key starts the tuner at that key and scale, not at C chromatic.
   No key set: unchanged (plugin defaults).

Out of scope: key suggestion (`native.ai_analysis.key_suggest`), following for
non-tuner plugins, clearing the key moving tuners (ADR-0247 section 3 keeps
them), seeding on paste/preset/template (they carry their own values), any DSP
change, any protocol or session-format change.

Acceptance: with `key = "A minor"`, `session_key_operation` yields a
SetInsertParams for an LV2 tuner (unchanged) and for the VST3 tuner with its
ParamIDs and normalised values; `InsertController::add` of a tuner into that
session submits one AddInsert whose `params` hold the key and scale.

## 2. Design  (visual-designer)
N/A - no screen or faceplate change; the tuner's own editor already shows Key
and Scale. No screenshots.

## 3. Contracts and integrations  (architect + owner engineer)

ADR: **ADR-0294** "The tuner follows the session key in VST3 and on insert".
Highest on origin/main is ADR-0293 and no open PR carries a higher number; the
lead re-checks at launch. It AMENDS ADR-0247's Consequences (section 3 stays),
it does not supersede it. It travels with the contract PR.

Decisions:
1. **One source of truth for "the tuner's key values".** New in
   `common/model/include/sonora/model/key_follow.h` (a new function, not
   appended to model.h/operations.h):
   `std::vector<ParamValue> tuner_key_params(const PluginRef&, const SessionKey&)`
   returns {} when the plugin is not a Sonora Tuner or the key is unset;
   otherwise the Key and Scale values in the FORMAT-NATIVE form of that plugin
   (ADR-0012 5.2): LV2 -> keys `"key"`, `"scale"`, plain tonic 0..11 and 1/2
   (today's values); VST3 -> keys = ParamID in decimal, values normalised.
   `follows_session_key` becomes true for the VST3 tuner classes too.
   `session_key_operation` is refactored to call it (its merge-by-key stays).
   LV2 behaviour must not change (the existing test is the guard).
2. **VST3 identity by table, not by guess.** `PluginRef.id` for VST3 is the
   class id as 32 upper-case hex digits (model.h). A constexpr table in a new
   internal `common/model/src/tuner_vst3.h` holds, per class (stereo, mono):
   class id, Key ParamID, Scale ParamID. Normalisation: Key and Scale are
   stepped choices (0..11, 0..5), so normalised = plain / max: key = tonic/11,
   scale = 0.2 (major, plain 1), 0.4 (minor, plain 2). These values are
   ASSUMPTIONS until measured (section 12, R1).
3. **Seeding rides the existing AddInsert.** `AddInsert.params` already exists
   on the wire and in the file; no new operation, no protocol bump, no session
   format bump. `InsertController::add` and `replace` fill `op.params` from
   `tuner_key_params(plugin, doc.settings.key)`. The seed is one-shot; a later
   key change goes through `session.key` as before.
4. No change to the engine, the parameter ring or the audio thread: values
   arrive through `PluginHosting::post_values` like any parameter move.

Fake and contract test: `tuner_key_params` is pure, so the contract test in
`common/model/tests` needs no fake (section 7).
Reserved numbers: ADR-0294; protocol N/A (stays 77); session format N/A (29);
window format N/A (24).
Acceptance: `ctest -L model -R session_key` green; ADR-0294 present and
indexed in `brain/INDEX.md`.

## 4. DAW core  (rt-engineer)
N/A - the real-time path is untouched: no engine, ring or `Session::process()`
change (section 3, item 4). The model change runs on the control thread only.

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)
N/A for DSP: the tuner's DSP is complete (section 1) and its parameter table is
NOT changed (indices are append-only, ADR-0011 2.4; changing them would move
every ParamID and break saved sessions).
The dsp-engineer's one job is measurement R1, which fixes the table of section
3 item 2: from the built bundles with `sonora-plugin-host --list` (plugins/host;
prints title, ParamID, normalised default) read the VST3 class ids (stereo,
mono) and the ParamIDs of Key and Scale, then set Key=9 and Scale=minor and read
the normalised values back. Delivered as a table in the contract PR body and as
the test fixture; no production DSP code.
Acceptance: the table in `tuner_vst3.h` equals the printout; the contract test
loads the real built bundle if `tools/micro-build.sh` reaches it, else that check
is listed unverified and the nightly runs it.

## 6. UI  (ui-engineer)
Bound to section 3 item 3: `ui/qt/src/insert_controller.cpp` `add()` and
`replace()` call `tuner_key_params` and set `op.params`. No QML change, no new
dialog, no new strings.
Acceptance: the insert-controller tests of section 7 pass; no screenshot scene
is touched, so none is regenerated.

## 7. Tests  (tester)
- `common/model/tests/test_session_key.cpp` (or a new `test_key_follow_vst3.cpp`
  if that file nears 500 lines): LV2 unchanged; VST3 stereo and mono tuner get
  ParamIDs and normalised values for major and minor; a VST3 plugin of another
  class is untouched; unset key gives {}; a merge keeps the tuner's other
  values; a session write/read round trip keeps the ParamID keys.
- `ui/qt/tests` insert controller: add a tuner (LV2 and VST3) with key set ->
  one AddInsert with params; key unset -> empty params; non-tuner -> empty;
  replace likewise; undo of the add removes the insert.
- Labels `model` and `ui` (ADR-0007 section 7), targets already wired.
- Local-ci contexts: model, ui (paste `tools/local-ci.sh --dry-run` in the PR).
Acceptance: `tools/build-slot.sh tools/micro-build.sh` prints the model and ui
tests passing.

## 8. QA  (tester)
1. Set key "A minor", insert the LV2 tuner: Key A, Scale minor.
2. Same with the VST3 tuner (host or Windows build; the appliance installs
   only LV2). Report unverified if it cannot be run.
3. Set "none", insert: defaults. Change the key with a tuner present: it follows.
4. Undo the insert, redo: values return.
Screenshots are not committed.

## 9. Quality checks
- Sanitizers: the micro build only (control-thread code); RTSan N/A (no RT
  change); rt-safety-auditor N/A, say why in the PR.
- CPU class (ADR-0011 3.5): N/A, no processor change.
- File size: key_follow.cpp is about 65 lines; nothing near 500.
- code-reviewer focus: LV2 behaviour identical; table constants commented with
  how they were measured; no brand or model names.
- Docs: ADR-0294, the INDEX line, and a one-line pointer in ADR-0247's
  Consequences (in the contract PR).

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`. The model takes no platform header (ADR-0007/0008); the
table is plain constants, not read from a plugin at run time.

## 11. Dependencies and order
Contract PR -> UI slice. Not parallel: slice B calls slice A's function, and
"contract first" outweighs one-PR grouping. Grouping: two PRs for one context.

| Slice | Agent | Difficulty (S/M/L) | Risk (low/med/high) | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| A0 measure VST3 ids (R1), folded into A when the same agent has the build | dsp-engineer | S | low | sonnet (needs the bundles built; junior is for edits, not builds) | `sub/native.tuner/measure` | origin/main | none committed; numbers go into A |
| A contract + VST3 follow: `tuner_key_params`, table, `session_key_operation` refactor, tests, ADR-0294 | dsp-engineer | M | high (a contract in `common/model`, shared by the session writer) | opus | `feat/native.tuner-key-vst3` | origin/main | `common/model/include/sonora/model/key_follow.h`, `common/model/src/key_follow.cpp`, `common/model/src/tuner_vst3.h`, `common/model/tests/*`, `brain/decisions/ADR-0294-*.md`, `brain/INDEX.md`, ADR-0247 Consequences |
| B seed on insert | ui-engineer | S | med (one controller) | sonnet | `feat/native.tuner-key-seed` | A merged | `ui/qt/src/insert_controller.cpp`, `ui/qt/tests/*` |

Integrator: none (no parallel slices).
PR titles: A "contract: tuner_key_params and the VST3 tuner follows the session
key (ADR-0294)"; B "native.tuner: a new Sonora Tuner insert starts at the
session key". Each PR body carries its `[x]` line (`native.ai_analysis.key_vst3`,
`native.ai_analysis.key_seed`); the coordinator ticks the stale N2 slice 8 line.

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| R1 (UNVERIFIED, for the researcher/dsp-engineer): the VST3 ParamIDs of Key and Scale. `plugins/native/format/src/dpf/plugin.cpp` says the ParamID is the index "plus DPF's internal offset"; we assume offset 0 for non-bypass params (Key 1, Scale 2) and plain/max normalisation, but have not measured either, nor the class ids. Measurement: `sonora-plugin-host --list` on the built `sonora-tuner.vst3` and `-mono`, then set Key=9 and read back. | Table filled only from that printout; if it differs from the assumption, the printout wins and ADR-0294 says so. |
| Read the table from the plugin at run time instead of constants? | No: the model is neutral and loads no plugin; constants plus a test against the built bundle fail loudly in CI, not silently while recording. Recorded as the rejected alternative in ADR-0294. |
| Match the VST3 tuner by class id or by name? | Class id; the name is display text. |
| Seed on paste, preset or template? | No; they carry their own values. Only add and replace. |
| Clearing the key resets tuners? | No (ADR-0247 section 3 stands). |
| Bump protocol or format? | No: AddInsert.params exists. |
| Progress `native.tuner`? | Unchanged: hardware run left, no engineering part. |

Waits on the owner: nothing blocking. The owner's listening run of `native.tuner`
on real voices stays owner/host work, independent of this plan.

## 13. Done =
- [x] contract PR (slice A) merged, ADR-0294 indexed
- [x] slice B merged
- [ ] tests of section 7 pass (commands and output in each PR)
- [ ] QA scenarios of section 8 done (VST3 scenario reported unverified if not run)
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
