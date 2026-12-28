# Plan: tonaltrim.learn_offline - AS Tonal Trim Match: "Learn" offline, then only HOLD a fixed filter

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-12-24 (owner decision of the same day: a button inside the plugin, learns offline from the whole track, stored in the session, the plugin only holds)

## 1. Goal and user experience
Problem: Match learns while playing (flat 8 s, then it keeps adapting, ADR-0385 amendment 2), so the tone moves at the start of the song and again after every reload.
Flow: the owner puts Tonal Trim (mode Match, target loaded) on a guitar track and presses **Aprender** (Learn) in the plugin panel. The engine plays the track's chain up to that insert faster than real time, silently, feeds the plugin's analyser with the whole track, and stores the measurement in the insert's state. A progress bar runs; at the end the panel reads "Learned 3:42 of audio, 2026-12-24 21:10" and the filter is the same from sample 0 and after every reopen. **Clear** drops the measurement (plugin passes audio flat, "Not learned").
Match mode never learns on the audio thread again. Without a learned measurement Match is neutral (flat, declared latency kept) and the panel says "Not learned - press Learn". Adaptive mode is untouched.
Out of scope: the "analisar referencia" button (section 14, follow-up), the mix finisher, learning from a bus/sum of several tracks.
Acceptance: sections 5-7 commands.

## 2. Design
Panel only (existing Tonal Trim panel, `ui/qt/qml/TrimPanel.qml`): one button pair Learn / Clear, a progress bar, one readout line. Faceplate rules: own names, no brand. N/A for the visual-designer (reuses existing button styles).

## 3. Contracts and integrations  (architect + rt-engineer) - the contract-first PR
ADR: **ADR-0386** "Plugin learn: an offline whole-track measurement stored in the insert's state" (main's last is 0385, no open PR carries an ADR number; the coordinator must RESERVE 0386 and protocol **130** (main is 129) when it launches the contract task).
Contract (new header `contracts/api/include/sonora/api/plugin_learn.h`, same line-based "key=value" texts as plugin_files.h, first line names the format):
- Capability `plugin.learn`. An engine without it answers UnknownCommand and the panel hides Learn.
- Command `plugin.learn` (no target): "plugin.learn=1": `insert` (model id), optional `start_frame`/`end_frame` (default: the whole track = first clip start to last clip end of the insert's track; frames at the session rate). Ok = job accepted; the reply message holds `job=<id>`. Failed with a reason when: no such insert, plugin has no learn support, a take is recording or closing (fail loudly, a take is never put at risk), another learn runs on this insert, chain cannot be hosted. Asynchronous, one job per insert, at most one running in the engine.
- Events `plugin.learn.progress` (job, insert, done_frames, total_frames) and `plugin.learn.done` (job, insert, ok, seconds_learned, message).
- Command `plugin.learn.cancel` (job id) and `plugin.learn.clear` (insert id; one undo step, empties the stored measurement).
- `insert.info` gains one `learn=` line (empty = not learned; else seconds, frames heard, learned-at UTC, grid id, target hash) so the panel and the agent read the result with the existing `plugin.file.get`/insert info path; a decoder ignores an unknown key, so no format bump of insert.info.
- Command table entries in `contracts/api/include/sonora/command.h` and `contracts/CONTRACTS.lock` regenerated.
- Agent/SSP surface (`contracts/api/tests/ssp_command_tools.h` pattern): tools `plugin_learn` (insert, optional range; returns job id), `plugin_learn_status` (job or insert: progress or the learn= line), `plugin_learn_clear`. The mix agent starts a learn, polls status, then reads the result; no new read path.
- Fake: `contracts/api/testing/src/fake_engine_learn.cpp` (runs a scripted job: progress events, then done; stores a fake measurement in the fake insert info). Conformance: `contracts/api/conformance/src/conformance_plugin_learn.cpp` (accept, progress monotonic, done once, cancel, clear, refuse while recording, refuse unknown insert, capability absent -> UnknownCommand).
Plugin-side contract (SDK, `plugins/native/sdk`, part of the same contract PR): `StateData` gains nothing; `state_data.h` text format moves to `match-learned 3 <grid_id> <points> <frames> <seconds> <target-independent measurement ints...>` (v2 is read, rewritten as v3; a v1/v2 text is "heard by live learning" and is dropped with a status, see section 12). A new processor-side optional interface `LearnControl` (`plugins/native/sdk/include/sonora/native/learn_control.h`): `set_learning(bool)` (control thread; the offline instance only), `learn_status()` (not learned / learned seconds / wrong grid), nothing on the audio thread.
Acceptance: contract PR builds and `ctest -L api` + conformance of the fake pass; `tools/pre-pr.sh` clean.

## 4. DAW core  (rt-engineer)
All on the control side; nothing in `Session::process()`.
- `engine/control/src/plugin_learn_job.{h,cpp}` (new, one domain): runs on a worker thread like `bounce_job.cpp`. It plans the track's chain with `RenderHosting::plan_chain` cut AFTER the target insert (inserts after it are not run; the plugin learns its own input, same as live), starts the plugin hosts through `RenderHosting::start`, drives them with `RenderChainRunner` through `bounce_offline_loop` at the host's maximum speed, discards the output (no sink, silent), and sends the insert a hidden, non-automatable parameter `learn_active=1` (append-only id; set on the offline instance only) so its engine analyses.
- At the end: `GetState` (HostControl, with the no-copy rules) on the OFFLINE instance returns the state with the `"data"` measurement; the job writes it into the live insert's `StateRef` through the same path as `SetInsertState`/`plugin.file.set` (one undo step "Learn tone"), then sends `SetInsertState` to the live host so playback holds immediately without a reload. The offline instance is destroyed; the live instance never ran analysis.
- Engine flush: "the engine flushes the insert's state after the hold" (ADR-0385 amendment 1 OPEN) is this write; after it the session save carries the measurement through the ordinary state file (ADR-0029).
- Mono probe problem: the learn job uses the same width walk as the offline measure (`chain_width_walk.cpp`: `WalkProbe(insert, width)` reports `Missing`, "X is not installed", when the width-1 probe record of a plugin inserted by the agent on a mono track does not exist yet). **This plan fixes it**, because Learn is the first feature that must run on mono guitar tracks inserted by the agent: slice E2 makes the walk probe the missing width on demand (`plugin_hosting_probes.cpp`) before declaring it missing, and fails with the real reason if the probe itself fails. UNVERIFIED: read from the error strings only; the engineer first reproduces it with a test (regression test first). If E2 grows past M, split it into its own item merged first.
- Refused while any take is open or closing; cancel is honoured between blocks; a crash of the offline host fails the job with the host's words and leaves the stored measurement unchanged.
Acceptance: `ctest -L control` for the new job with fake hosts; a job over a 10 min synthetic region reports monotonic progress and finishes without wall-clock waits (driven by frames).

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)
`plugins/native/tonaltrim` and `plugins/native/format`.
Modes of Match (the `mode` parameter and its ids do not change):
- **Hold** (default, all live and bounce instances): `process()` only runs the two partitioned convolutions of ONE fixed FIR, or passes flat when nothing is learned. No analysis, no design on the audio thread. Rest of the existing guards (bypass, silence) unchanged. No allocation, lock, file or log.
- **Learn** (offline instance only, `learn_active=1`): the existing analyser (never-stopping mean, amendment 2) runs; output is irrelevant. NOT used on the audio thread of a live instance: `learn_active` is refused by the processor unless `prepare()` was told it is an offline host render (a param write on a live instance is ignored and counted, never an error on the audio thread).
- Design on load: `load_data` (control thread) designs the FIR from the measurement and the current target/depth/range with the existing sliced designer and installs it through `ConvolutionKernel::begin_set/set_partition` before the first block, so the filter is in place from sample 0 (the instance reports ready only after the install; latency stays the declared 8192-tap value). A change of target, depth or range redesigns on the control thread from the stored measurement (the measurement is the track's spectrum, not the filter, so a new target needs no new Learn).
- State: measurement (598 integers, thousandths of a dB, as now) plus `grid_id`, `frames`, `seconds`, learned-at. Size bound: text under 16 KB, reject over. `grid_id` = hash of (points, f_lo, f_hi, resolution); if it does not match this build's grid the measurement is dropped, the plugin passes flat and `learn_status` = "wrong grid, learn again" (never a silent wrong curve). Target change is not a mismatch.
- DPF format: `plugins/native/format` enables `DISTRHO_PLUGIN_WANT_FULL_STATE` for Tonal Trim only (per-plugin build flag, default off for every other plugin) with a state key `learned` mapped to `save_data`/`load_data` (`getState`/`setState`), so a bundle loaded by a DAW outside Sonora also keeps it. UNVERIFIED: that VST3/CLAP hosts keep a state string of ~4-8 KB (assumption: yes, DPF docs say states are strings); researcher to confirm with the proof harness in `plugins/native/format/tests/linux/proof_file.h`.
CPU class (ADR-0011 3.5): live cost is lower than today (no analysis ever; steady state is two partitioned convolutions per channel, ADR-0385 CPU section); the only new live work is the control-thread design at load, sliced over many 128-sample steps as now. The offline learn instance is not RT-bound. UNVERIFIED: wall time of a learn on a 4 min stereo track (assumption: 20x real time or better, because the analyser is one 16384-point FFT per hop); hand to the researcher: time `plugin.learn` on the owner's guitar track and report seconds and peak RSS.
Acceptance: `ctest -R tonaltrim` passes, `SONORA_DSP_QUICK=1` suite under 60 s, adaptive-mode goldens unchanged bit for bit.

## 6. UI  (ui-engineer)
Bound to the section 3 contract (`plugin.learn`, events, `learn=` line). In `ui/qt`: `TrimPanel.qml` plus a small view-model `ui/qt/src/trim_learn.{h,cpp}` (new file, `trim_view.cpp` is not grown): button **Aprender** (pt-BR; label key "Learn" in English), disabled while a job runs or while recording; **Cancelar** while running; progress bar from `done/total`; readout "Aprendido: 3:42 de audio, 24/12 21:10" or "Nao aprendido - aperte Aprender" or "Grade diferente: aprenda de novo"; **Limpar** (Clear). Hidden when the engine lacks the capability. Strings go through the existing translation path (assumption: one exists in ui/qt; if not, the pt-BR text is the default and the English key is added to the same table).
Acceptance: UI micro build target passes; a QML/view-model test with the fake engine drives progress to done and checks the readout text and the disabled states.

## 7. Tests  (tester)
No wall-clock: all progress is frame-driven.
- `native_tonaltrim_learn_order` (dsp): a synthetic whole track (sections of different spectra, rests) learned from frame 0, from the middle (wrapped), and in reversed block order gives the same measurement within 0.05 dB: independent of where playback starts.
- `native_tonaltrim_learn_state` (dsp): save/load round-trip is bit exact; v2 text is read; wrong grid and over-size texts are rejected with a status and leave the plugin flat; clear empties.
- `native_tonaltrim_learn_hold` (dsp): a Hold instance with a loaded measurement outputs, from sample 0, the same samples as the instance that learned it, run on the same input after a settle of the declared latency; two runs and a reload are bit identical; a process() call with `learn_active` written on a live instance changes nothing.
- `native_tonaltrim_rt` (dsp): no allocation in Hold `process()` (RTSan, as the existing RT tests).
- engine `control_plugin_learn_job` (rt): fake hosts; offline equals live: the stored measurement from the job equals the measurement of the same audio played in blocks of 128 in a live-style loop; state written once, one undo step, cancel leaves it unchanged, refuse while recording.
- Session reload equals playback: save the session after a learn, reload it, render 10 s with the real plugin: the output equals the render before saving (the filter is the same from sample 0).
- width probe regression: an insert added on a mono track with no width-1 probe record walks and learns instead of "not installed".
- contract conformance (section 3).
Labels: native_/dsp_ names reachable from `sonora_portable`; each test carries its module label. Paste `tools/local-ci.sh --dry-run` in the PR.

## 8. QA  (tester)
(1) Owner's guitar track: insert, Match + target, Learn, listen: no change in tone at second zero, none after reopening the session. (2) Bounce equals playback. (3) Clear returns to flat. (4) Learn refused during recording with the reason shown. (5) Mono track with an agent-added insert learns. (6) Old session (live-learned state) opens flat with "Not learned".

## 9. Quality checks
RT audit (rt-safety-auditor) on the new Hold path and on the `learn_active` write; ASan and RTSan on the new tests (micro-build); TSan on the job (worker thread vs control thread state write); files under ~500 lines (processor.cpp is at 500: the Hold/Learn split goes into a new `match_hold.{h,cpp}`, the processor must not grow); code-reviewer focus: no analysis reachable from the audio thread of a live instance, state size caps, undo step. Docs: ADR-0386, ADR-0385 gets "Amendment 3: superseded for live learning by ADR-0386", `.claude/context/plugins-dsp.md` one line.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`, `gates-and-checks.md`, `build-lock-and-machine.md`, `branches-and-prs.md`.

## 11. Dependencies and order
Contract PR (C0) first, merged alone. Then S1, S2, E1, E2, U1 in parallel from C0's branch (E2 may land first as its own PR if it grows), integrator merges them, T1 tests are written alongside by the tester against the fake, one feature PR.
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| C0 contract + ADR-0386 + fake + conformance + protocol 130 + SDK `LearnControl`/state v3 text | rt-engineer | M | high (contracts) | opus | learn/c0-contract | origin/main | contracts/api/*, contracts/CONTRACTS.lock, plugins/native/sdk, brain/decisions |
| S1 Tonal Trim Hold/Learn, design on load, state v3, grid id | dsp-engineer | L | med (one plugin) | sonnet | learn/s1-dsp | C0 | plugins/native/tonaltrim |
| S2 DPF full state, per-plugin opt-in | plugin-engineer | M | high (shared bridge, state) | opus | learn/s2-format | C0 | plugins/native/format |
| E1 learn job, state write, undo, cancel, refuse while recording | rt-engineer | L | high (session state, engine) | opus | learn/e1-engine | C0 | engine/control/src/plugin_learn_job.*, engine_control_server_*.cpp |
| E2 width probe on demand | rt-engineer | M | high (engine host path) | opus | learn/e2-probe | origin/main | engine/control/src/chain_width_walk.cpp, plugin_hosting_probes.cpp |
| U1 panel, view-model | ui-engineer | M | low | sonnet | learn/u1-ui | C0 | ui/qt |
| T1 tests of section 7 | tester | M | low | sonnet | learn/t1-tests | C0 | tests dirs |
Integrator: `integrator` (conflicts only; one named agent merges the sub-branches).
Single PR title: "AS Tonal Trim: Learn offline, then hold a fixed filter (plugin.learn, protocol 130)"

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Does Match keep any live learning? | No. Without a learned measurement it is flat and says so. Reason: the owner wants a fixed filter; a silent fallback to live learning is the bug being removed. |
| What range does Learn use? | The whole track (first clip start to last clip end); optional range for the agent. |
| Old sessions saved with a live-learned measurement (state v1/v2)? | Dropped (it is a prior from a partial pass, not a whole track): opens flat, status "Not learned". Accepting this behaviour change is the default. |
| Target changes after Learn | No relearn: the measurement is the track's spectrum; the FIR is redesigned on the control thread. |
| Grid constant changes later | `grid_id` mismatch drops the measurement and says so; never applied. |
| The track's chain before the insert changes after Learn | The stored curve is stale; the readout shows the learned-at time; automatic staleness detection is NOT in scope (default: manual Learn again; the agent tool is cheap). |
| Sample rate of the offline render differs from the session | Learn at the session rate; store the rate in the state; a mismatch is "wrong grid" (default). Assumption, unverified. |
| Several Tonal Trims in one chain | Each learns its own input; the job runs the chain up to the insert, so earlier learned ones are in Hold (their stored state used). |
| Learn speed | Assumption: 20x real time or better, to be measured by the researcher (section 5). If under 4x, the progress readout is what makes it acceptable; no change of design. |
| Mono probe bug | Fixed here by E2 (section 4). |

## 13. Done =
- [ ] contract PR merged (C0, ADR-0386, protocol 130 reserved by the coordinator)
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines

## 14. Follow-up (not this PR): "analisar referencia"
Same machinery, a second job `plugin.analyze_reference` (a list of reference files, no insert chain: decode, same analyser at the same grid, mean of the references, weights from their spread as `tools/timbre_match.py` does), writing the target into the plugin's file slot (`plugin.file.set` path, ADR-0345) as a file copied into the session by hash. Reuses: the job/progress/cancel events of C0, `LearnControl`, the UI progress widgets. Needs its own contract amendment (protocol 131), ADR-0386 Amendment 1, grade L/med for the dsp part (the analysis of files off the RT path, reusing `tools/timbre_match.py`'s metric) and M/low for the UI button. Starts after this PR merges.
