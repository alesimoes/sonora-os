# Plan: ai.agent_protocol - a public, versioned protocol through which the local AI agent reads and writes the whole mix

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-11-21
Owner request (2026-11-21): the agent creates buses, inserts plugins, sets
every parameter and balances the mix by itself through a known, public
protocol; the operator touches nothing.

## 0. Decisions in one paragraph

The protocol is the **Sonora Session Protocol** (`ssp`, version `ssp/1`):
a set of MCP tools and resources, each with a JSON Schema checked into
`docs/protocol/ssp/v1/`, served over **MCP stdio** by the one tool server we
already plan, `sonora-agent-tools` (ADR-0331 grows into it; no second
server). The server is a control-socket client of the engine with the new
capability **`agent.control`** (protocol **110**). Every write is a typed
operation mapped 1:1 to a model `Operation` encoded by `model/op_codec.h`
and applied through the same `History`/`apply()` the UI uses: there is no
second write path. Writes go into an **agent session** the engine holds:
a scratch copy of the document on which ops are validated and from which
measurement renders run offline; `commit` applies everything as **one
Compound** ("Mix agent applied N changes"), optimistic on the base
revision. Owner default: **auto-apply** at the end of the job, one undo;
a **"review the diff first"** mode exists. Hard limits are enforced in the
server **and** in the engine, never trusted to the model. The model
orchestrates (intent, style, which tools); fine parameters come from our
planners, searches and presets, and the agent must measure-correct before
it finishes. ADR-0337 (protocol + contract), ADR-0338 (safety policy and
auto-apply default; amends ADR-0155 §5-6, ADR-0307 §6, ADR-0331).

## 1. Goal and user experience  (architect)

Flows (Window > Mix Agent, and the Mix Assistant's "Let the agent do it"):
1. First use: the panel is off. The operator ticks "Allow the mix agent",
   sees "What the agent may do" (create tracks? no; create buses/auxes/
   sends, insert catalogue plugins, set any plugin parameter, gain/pan/
   mute/solo, routing, groups, presets, run analyzers: yes by default;
   delete media/regions/files, transport, recording, system settings:
   never, not offered). Each class is a checkbox; the engine stores it in
   the user config (not the session).
2. The operator types an intent: "mix this session", "guitar and heavy
   drum ambience", "master to -12 LUFS", "make a preset from this
   reference". Mode: Auto (default) or Review first.
3. Progress: a live list of the agent's steps ("reading session",
   "Vocal Glue seat: 2 cuts proposed", "bus 'Drum Verb' staged", "measured
   -13.1 LUFS, correcting"). A red **Stop** button (kill switch) ends the
   process and discards the staged work.
4. End, Auto: one toast "Mix agent applied 47 changes - Undo", one History
   step; the panel shows the summary and the audit (each change, which
   tool, the agent's one-line reason). End, Review: the ADR-0045 diff with
   checkboxes, Apply / Discard.
5. While recording: a job cannot start; a job running when recording
   starts pauses its renders and holds its commit until transport stops.
Out of scope: the agent creating audio tracks, editing regions/audio,
automation writing (ssp/2), MIDI, network, any non-local model.
Acceptance: QA scenarios of section 8 on the fake agent; AP-1..AP-5 in
`planning/FINAL-ACCEPTANCE.md` on the owner's Claude.

## 2. Design  (visual-designer)

Mix Agent panel: intent field, mode toggle, permissions sheet, step list,
Stop, summary and audit list; toast with Undo. No faceplate. Spec in
`docs/design/mix-agent-panel.md` (short; reuses Mix Assistant styles).
Acceptance: spec reviewed by ui-engineer before U1 starts.

## 3. Contracts and integrations  (architect + owner engineer)

### 3.1 The protocol `ssp/1` (ADR-0337)

Name ours, no brand. Versioning: `ssp/<major>`; additive tools/fields keep
the major; removing or changing meaning bumps it. The server announces
`ssp/1` in MCP `initialize` `serverInfo` and in resource `ssp://about`.
Public documentation: `docs/protocol/ssp/README.md` (human), one schema per
tool and resource in `docs/protocol/ssp/v1/*.schema.json` (JSON Schema
2020-12), examples in `docs/protocol/ssp/v1/examples/`. Licence: same as
the repo; other agents and tools may use it.

Ids are opaque strings the engine issues (`trk:12`, `bus:3`, `ins:12/2`,
`plg:<catalogue id>`, `ref:1`); never paths or file names.

**Read** (MCP resources + mirror tools, because some clients only use tools):
- `session.read` / `ssp://session`: revision, sample rate, tracks with role
  (ADR-0045 roles + confidence), name as data, gain/pan/mute/solo, output,
  sends, inserts in order each with plugin id and **every parameter**
  {id, name, value, min, max, default, unit, taper, steps, hints} from the
  catalogue descriptor; buses/auxes/VCAs/groups/folders; the master chain.
- `catalog.list` / `ssp://catalog`: installed plugins only (`PluginInfo`
  with descriptor: params, ranges, units, tapers, band layout, CPU class).
- `meters.read`: per strip peak/RMS/LUFS-short/crest of the last N s of
  playback or of the last measurement render.
- `transport.read`: playing/recording/armed, position (read only).
- `presets.list`, `presets.get` (ADR-0330 library and shipped).
- `analysis.get(report_id)`: a report produced by an action tool.

**Write** (one tool per operation family; each argument validated by schema
then by policy then by the engine's `apply()`; units are engineering units,
the server converts):
`bus.add`, `aux.add`, `send.add`, `send.set`, `send.remove` (only sends the
agent created this session), `insert.add` (catalogue id, slot),
`insert.move`, `insert.bypass`, `insert.set_params` (batch of
{param id, value}), `insert.remove` (only inserts the agent added this
session), `strip.set` (gain, pan, mute, solo, output), `bus.set`,
`route.set_output`, `group.set`, `vca.set`, `folder.set`, `strip.rename`
and `strip.colour` (agent-created strips only), `preset.apply` (preset id
on an insert or chain: expands to `insert.*` ops). Map: model
`AddBus/AddSend/SetSendMix/RemoveSend/AddInsert/MoveInsert/SetInsertBypass/
SetInsertParams/RemoveInsert/SetMix/SetBusMix/SetOutput/SetBusPath/SetGroup/
SetVca/SetVcaMix/SetFolder/SetTrackName/SetTrackColour`. Not mapped in
ssp/1, by policy: AddTrack, RemoveTrack, any region/playlist/source/MIDI/
marker/tempo op, RecordTake, SetSettings, RouteToHardware, SetMonitorBus,
RemoveBus of an operator bus, EditAutomation.

**Action**: `analyze.run(family, target, options)` for tonematch,
tonematch-drum, tonematch-neural, mixbalance, master, vocalglue (seat,
harmony), separate, tonal-trim; `plan.propose(family, scope, intent)` runs
our planners (mix_planner gain/buses/parallel/space, Mix Balance, Master,
Vocal Glue, Tone Match, Tonal Trim, adaptive EQ) **on the agent's staged
copy** and returns their steps as ssp write calls, already validated;
`measure.render(scope)` renders the staged copy offline and returns
loudness/balance/crest; each returns a report id.

**Agent session**: `agent.begin(intent, mode)` -> {session id, base
revision, budget}; `agent.stage` happens implicitly on every write (the
result is the staged diff line or a refusal); `agent.diff`;
`agent.commit(summary)`; `agent.rollback`; `agent.note(text)` (one-line
reason, goes to the audit). One session per engine at a time.

### 3.2 Engine wire, protocol 110 (ADR-0337)

`contracts/api/include/sonora/api/agent_control.h`: capability
`agent.control`; commands `agent.begin`, `agent.read` (snapshot JSON of
the staged copy), `agent.apply` (one op as op_codec bytes, staged),
`agent.diff`, `agent.measure`, `agent.commit`, `agent.rollback`;
`EventKind::AgentAudit` (session id, seq, op text, tool, reason, verdict)
and `EventKind::AgentState` (idle/running/held-recording/stale/done).
Refusal words as constants: `kAgentStale`, `kAgentRecording`,
`kAgentPolicy`, `kAgentBudget`. Hello gate: an engine without the
capability makes the server answer every tool "engine too old".
Optimistic revision: `commit` carries base revision; if the operator
edited since, the engine **rebases once** (re-applies the staged ops on
the current document; if every op still validates, commit), else refuses
`kAgentStale` and the server tells the agent to re-read. The capability is
granted only to a client that presents the per-launch token Sonora puts in
the server's environment (the socket is local; the token stops any other
local process from claiming agent rights).

Fake: `contracts/api/testing` FakeEngine gains a scripted agent session
(staged copy = the fake's document copy). Contract test
`api_agent_control_wire_test`.

### 3.3 Server process (`tools/agent/` -> `sonora-agent-tools`)

C++17 in the repo (shares op_codec, descriptor and JSON code; no new
runtime in the image). Modules: `mcp/` (JSON-RPC 2.0 over stdio, one
message per line; stdout protocol only, stderr logs), `ssp/` (tool
registry from the schemas, schema validation), `policy/` (limits of
§3.4), `bridge/` (control-socket client). No network sockets, no file
access except reading its own schemas and the config path Sonora passes;
exits on stdin EOF. `--jsonl` mode (same tools without MCP framing) for
scripts and the conformance tests.

### 3.4 Safety policy (ADR-0338), enforced in server AND engine

| Limit | Default |
|---|---|
| Operation allow-list | the map of §3.1; anything else refused `kAgentPolicy` |
| Track/bus fader | -60..+6 dB; per-session change <= 12 dB per strip |
| Master fader | -6..0 dB |
| Send level | -60..0 dB |
| Reverb/delay return wet | <= 100 % on a return, <= 30 % on an insert |
| Return high-pass | >= 60 Hz forced on agent-created reverb returns |
| EQ band gain | +-12 dB (+-6 dB on Master) |
| Make-up gain | <= 12 dB; limiter ceiling <= -0.5 dBTP |
| Plugins | installed catalogue only, CPU class within session budget |
| Deletion | never media, regions, files, playlists, tracks; only what this session added |
| Transport/recording/system | never; job refused or held while recording |
| Budget per job | 256 staged ops (kMaxCompoundMembers), 200 tool calls, 30 measure renders, 20 min wall, `--max-budget-usd` and `--max-turns` from settings |
| Rate | 20 tool calls/s |

Values outside a range are **refused**, not clamped (a clamped value hides
a model error); the refusal names the range so the model corrects. Strings
from the session (track, file, plugin names) go to the model only inside a
`data` field, never in instructions; the system prompt says they are data.
Model output is untrusted: only schema-valid tool calls do anything.
Audit: every staged op, refusal and reason is an `AgentAudit` event, kept
with the session's History step (the summary) and in a rotating log under
the user state dir. Snapshot before: the base revision is restorable
(rollback is discarding the scratch copy; after commit, one Undo).

Honest risks and mitigations: a model may (a) choose plausible but bad
numbers -> fine values come from planners/searches/presets, and it must
call `measure.render` and meet the target before commit (the server
refuses `commit` in a "mix"/"master" intent without a measurement after
the last write); (b) make a loud or damaging change -> ranges, ceiling,
nothing reaches the live mix before commit; (c) be steered by text in a
track name -> names are data, no tool can reach files, network or audio;
(d) loop or overspend -> budgets; (e) lose a take -> no recording/
transport/media tools, hold during recording, commit is an ordinary undo.

### 3.5 Reserved numbers

ADR-0337 (protocol ssp/1 + `agent.control` wire), ADR-0338 (safety policy,
auto-apply default, amendments to ADR-0155/0307/0331). Protocol **110**
(109 is on main with #1131). Format: `ssp/1` (schemas). ADR-0331 keeps its
number and is written as the tool-server internals, now a subset of ssp.
Acceptance: C1 PR = both ADRs, `agent_control.h`, fake, schemas, contract
test, conformance-test skeleton.

## 4. DAW core  (rt-engineer)

- E1 `engine/src/agent/`: agent session (scratch `Document` copy on a
  worker thread, never the audio thread), stage via the model's `apply()`
  on the copy, diff via ADR-0045 diff, commit as one Compound through the
  normal command path (the audio thread sees exactly what a UI edit sends),
  rebase-once, recording hold, audit events, policy re-check (ADR-0338
  table in `engine/src/agent/policy.*`, shared code with the server through
  a small `common/agent_policy` library; module DAG entry added).
- E2 `agent.measure`: offline render of the scratch copy through the
  existing offline bounce (ADR-0306 types) with loudness/crest/balance
  report. RT safety: nothing new on the audio thread.
Acceptance: `ctest -L engine -R agent` passes; rt-safety-auditor finds no
new call on the audio path.

## 5. Plugins, DSP, host  (dsp-engineer)

N/A for new DSP. Each planner (mix_planner, Mix Balance, Master, Vocal
Glue, Tone Match, Tonal Trim, adaptive EQ) gets an adapter that runs it on
a given document copy and returns steps: slice T4.

## 6. UI  (ui-engineer)

U1: Mix Agent panel (§1, §2), bound to `AgentState`/`AgentAudit` events
and History; permissions sheet writes the user config the engine reads;
toast with Undo; Review mode shows the ADR-0045 diff. Launch goes through
the existing `ClaudeEngine` (ADR-0332).
Acceptance: QA 8.1-8.5 with the fake engine.

## 7. Tests  (tester)

All without network and without a real Claude:
- `api_agent_control_wire_test` (contract, label `api`).
- `agent_tools_conformance_test`: a scripted JSON-RPC client drives
  `sonora-agent-tools --jsonl` and MCP mode against the FakeEngine; every
  schema in `docs/protocol/ssp/v1/` has a valid and an invalid example
  that must pass/fail.
- `agent_full_mix_test`: `FakeClaudeEngine` script performs a whole mix on
  a synthetic 16-track session (reads, plan.propose space+balance, adds 2
  returns, sends, inserts, sets params, measure, correct, commit): one
  History step, Undo restores the base revision byte for byte.
- `agent_policy_test`: forbidden ops (RemoveTrack, RemoveRegion,
  SetSettings, transport), out-of-range values, unknown plugin, deleting
  an operator bus -> refused with the right word, nothing staged.
- `agent_stale_test`: operator edit during the job -> rebase succeeds; a
  conflicting edit (strip deleted) -> `kAgentStale`.
- `agent_recording_test`: begin refused while recording; recording mid
  job -> held, commit after stop.
- `agent_injection_test`: a track named like an instruction reaches the
  fake model only inside `data`.
Labels: `api`, `engine`, `agent`. Event-bounded waits only.

## 8. QA  (tester)

8.1 Auto mix on the fake: one toast, one Undo. 8.2 Review mode diff,
apply subset. 8.3 Stop mid job: nothing applied. 8.4 Record during job:
commit held. 8.5 Permissions: untick "insert plugins" -> agent refused,
summary says why. 8.6 Existing operator reverb bus is reused, not
duplicated (planner role detection).

## 9. Quality checks

TSan on `agent` tests (worker vs control thread); RTSan unchanged path;
rt-safety-auditor on E1; files under ~500 lines (server split by mcp/ssp/
policy/bridge); code-reviewer focus: policy enforced twice, no path or
name leaks to the model, no tool beyond the allow-list. Docs:
`docs/protocol/ssp/README.md`, user page `docs/user/mix-agent.md`.

## 10. Code standards

`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`; ADR-0008 §1 (spawn in an edge module); ADR-0007 DAG.

## 11. Dependencies and order

Delivery grouped by context into **three PRs**:
1. PR-A contract: C1 (ADR-0337/0338, `agent_control.h`, protocol 110,
   fake, schemas, contract test). First and alone.
2. PR-B MVP "Mix agent: read, buses/sends/inserts/params, one undo (fake
   agent)": E1, T1, T2, T3, U1, D1. The owner can drive it with the fake
   script and with any MCP client.
3. PR-C "Mix agent with local Claude, closed loop": A1, E2, T4, prompt,
   FINAL-ACCEPTANCE lines.

| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| C1 contract | architect + api-engineer | M | high | opus | agent-proto/c1 | main | contracts/api, docs/protocol/ssp, brain/decisions |
| E1 engine agent session + policy | rt-engineer | L | high | opus | agent-proto/e1 | C1 | engine/src/agent, common/agent_policy |
| T1 server core (MCP stdio, schema, policy, bridge) | backend-engineer | L | high | opus | agent-proto/t1 | C1 | tools/agent/{mcp,ssp,policy,bridge} |
| T2 read tools | backend-engineer | M | med | sonnet | agent-proto/t2 | T1 | tools/agent/ssp/read_* |
| T3 write tools | backend-engineer | M | med | sonnet | agent-proto/t3 | T1 | tools/agent/ssp/write_* |
| U1 Mix Agent panel | ui-engineer | M | med | sonnet | agent-proto/u1 | C1 | ui/agent |
| D1 public docs + examples | docs-writer | S | low | haiku | agent-proto/d1 | C1 | docs/protocol/ssp |
| A1 Claude agent job (prompt, init check, budgets) | ai-engineer | M | high | opus | agent-proto/a1 | PR-B | assistant/agent_job |
| E2 measure render of staged copy | rt-engineer | M | med | sonnet | agent-proto/e2 | PR-B | engine/src/agent/measure* |
| T4 action tools (planner adapters) | backend-engineer | L | med | sonnet | agent-proto/t4 | PR-B | tools/agent/ssp/action_*, planner adapters |

Integrator: integrator agent (sonnet) per PR. Single PR titles above.

Amendments to existing plans (minimal, in PR-A as doc edits):
- `claude.assistant.md`: one-shot "Suggest" keeps `kReplyOps` (ADR-0307);
  "never applies" becomes "applies in agent mode, one undo, auto by
  default" (ADR-0338); "Let the agent do it" button opens the Mix Agent.
- `ai.presets_agent.md`: ADR-0331's server *is* `sonora-agent-tools` with
  ssp/1; its tools (`analyze`, `evaluate`, `list_presets`,
  `propose_preset`) become ssp `analyze.run`, `presets.*`; saving to the
  library stays a UI action; "applying without review" leaves the
  out-of-scope list.
- `ai.mix_space.md`: Claude no longer only picks a style; space planner is
  `plan.propose(space)` and the agent can add returns itself; operator
  buses detected by role and reused.
- `ai.mix_balance.md`, `ai.master.md`, `ai.vocal_glue.md`,
  `ai.tone_match_neural.md`, `ai.tone_match_plugin.md`,
  `ai.tone_match_drums*.md`, `dsp.master_adaptive_eq.md`: add one line
  "exposed as ssp `plan.propose(<family>)`/`analyze.run(<family>)`
  (ai.agent_protocol T4); the window flow is unchanged".

## 12. Risks and open questions

| Question | Recommended default |
|---|---|
| Auto vs review | Auto, one undo; Review a per-job toggle (owner 2026-11-21) |
| Live audition while the agent works | No: staged copy only; hear after commit |
| Operator edits during job | rebase once, else `kAgentStale`, agent re-reads |
| Agent creates audio tracks | Not in ssp/1 |
| Automation | ssp/2 |
| Out-of-range value | refuse with the range, never clamp |
| More than 256 ops | refuse further writes, agent must commit or prune |
| Server language | C++ in repo (shared codec/descriptors) |
| Other transports (sonora-ctl CLI, own JSON-lines) | rejected as primary: CLI needs a shell (Claude has none by design) and holds no session; own JSON-lines no client speaks. `--jsonl` kept for scripts/tests |
| Third-party agents | any MCP client may launch the server with Sonora's token; the same policy applies |
| Offline render speed (assumption) | researcher measures, see research note |
| MCP revision Claude negotiates | logged in AP-1 |

FINAL-ACCEPTANCE (to add, real Claude of the owner): AP-1 `system/init`
shows only `mcp__sonora__*`, protocolVersion logged; AP-2 "mix this
session" on a real session: one undo, audit readable, Undo restores;
AP-3 "guitar and heavy drum ambience": existing reverb reused, returns
high-passed, time and cost noted; AP-4 "master to -12 LUFS": measured
within 0.5 LU, ceiling held; AP-5 record during a job: commit held, take
intact.

## 13. Done =
- [ ] contract PR merged
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
