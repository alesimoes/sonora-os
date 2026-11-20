# Plan: claude.assistant - plug-ins connected to Claude (optional assistant layer, N7)

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-11-20

Reopened by the owner 2026-11-20 (out of scope since 2026-11-15): "fazer os
plugins conectados com IA". Source plan: ADR-0011 §4.4 (mix/master
assistant), §4.5 (optional Claude layer, N7) and the rejected alternative
"Claude inside the plugins": no audio leaves the machine, Claude proposes
over features and never applies. Contract already accepted: ADR-0155.

## 0. What is on main and what is missing

On main (module `assistant/`, label `assistant`, edge `assistant -> common/model`):
- Contract headers `assistant/include/sonora/assistant/`: `FeatureBundle`
  (no audio by type), `build_request` with 64 KiB cap, `parse_reply` with
  `kReplyOps` (track gain/pan, send level, bus gain), `KeyStore` +
  `MemoryKeyStore`, `AssistantSettings` + `Unavailable` + `unavailable_text()`
  + `mask_key()`, `HttpTransport`, `FakeTransport`.
- Core `assistant/src/core/` (`AssistantCore`, `Source {Native, Claude}`,
  request builder, reply parser) and net `assistant/src/net/`
  (`SocketTransport`, https through OpenSSL when found, `FileKeyStore`).
- Tests: `test_contract`, `test_core_assistant`, `test_net_transport`.
- Native planners: `engine/control/src/mix_planner*.cpp` (ADR-0045), plans
  `common/model/plan.h` (ADR-0038), analysis `plugins/analyze` (ADR-0066,
  ADR-0072); CLI only (`sonora-mixplan`).

Missing end to end:
1. No Mix Assistant window in the UI at all; native plans reach no user.
2. No wire to ask the engine for a native plan, for the session's
   features, or to apply a plan as one undo.
3. Nothing builds a `FeatureBundle` from the real session + analysis cache.
4. Nobody links `assistant/` outside its tests; no Settings page, no key UI.
5. HTTPS: OpenSSL is QUIET-optional; an image without it silently has no
   Claude (must fail loudly as `Unavailable::Offline`-class with a reason,
   and the image must ship libssl). Certificate verification not pinned by test.
6. `tools/check-deps.sh` does not scan `assistant/` (ADR-0155 follow-up).

## 1. Goal and user experience  (architect)

1. Window > Mix Assistant (new). Top: a text field "What do you want?"
   (natural-language intent, optional) and Suggest. Below: the plan steps,
   each with a source badge `Native` or `Claude`, its title and reason, a
   checkbox; the diff preview (before -> after per fader/pan/send/bus).
2. Suggest always runs the native planners (engine). If Claude is enabled
   and a key is stored, the same click also sends the intent + features to
   Claude on a worker thread; its steps appear under their own `Claude`
   group when they arrive (spinner meanwhile, Cancel available).
3. If Claude cannot answer, a line under the native steps says why
   (`unavailable_text()`: off, no key, offline, bad key, API error, too
   large, bad reply, no TLS in this build). Native steps are never hidden.
4. Apply applies the checked steps as ONE undo step ("Mix Assistant").
   A plan whose base revision is stale is refused with "session changed,
   suggest again".
5. Settings > Assistant: switch "Use Claude (sends measurements and track
   names, never audio)", off by default; key field shows `mask_key()` only,
   Replace / Remove buttons; a "What is sent" button shows the exact
   request body of the last (or a dry-run) bundle, key excluded.
Out of scope: Claude touching plug-in parameters or inserts (only
`kReplyOps`), audio of any kind, mastering chain changes, chat history,
streaming replies, any provider other than the Anthropic Messages API.
Acceptance: QA scenarios §8 pass with `FakeTransport`; real-key run in
`planning/FINAL-ACCEPTANCE.md`.

## 2. Design  (visual-designer)
One window spec and one Settings section in `docs/design/mix-assistant.md`:
layout above, badge colours (Native neutral, Claude accent, never a logo),
unavailable line style, diff row format shared with existing plan diff
text. No faceplate. Acceptance: spec merged in the UI slice's sub-branch
before U2 starts; no brand assets.

## 3. Contracts and integrations  (architect + owner engineer)
Contract PR FIRST (slice C1), small: headers, ADR, fake, test.
- ADR-0307 "Mix Assistant wire and where the Claude layer runs":
  - Wire, protocol 106, capability `mix.assist`:
    - `mix.plan.propose` arg `which=gain|buses|parallel|space|all` ->
      reply: plan steps (id, title, reason, members as text) + diff +
      `base_revision`. Runs the ADR-0045 planners on the control thread's
      offline worker, never on the audio thread.
    - `mix.features` -> reply: the session's `FeatureBundle` as JSON
      (structure from the snapshot, measurements from the analysis cache;
      unmeasured = -200 / `measured=false`; the engine never measures on
      request in the reply path, it schedules analysis and says so).
    - `mix.plan.apply` arg: `base_revision` + the checked members ->
      one compound History entry; stale revision refused.
  - Headers `contracts/api/include/sonora/api/mix_assist.h` (format/parse
    of the three arguments and replies, pure), command table rows in
    `contracts/api/include/sonora/command.h`.
  - Where Claude runs: in the UI process, on a worker thread, through
    `sonora_assistant_core` + `sonora_assistant_net`. Engine never links
    `assistant/` (ADR-0155 holds). New edge `ui/qt -> assistant` in
    `tools/module-deps.allow`; `assistant/` added to `tools/check-deps.sh`.
  - FeatureBundle JSON codec lives in `assistant/` (`feature_bundle_json.h`)
    so engine and UI share no new type beyond JSON text; the engine side
    emits the same keys from `engine/control` with a contract test pinning
    the keys against the codec (golden file `assistant/tests/data/bundle.json`).
- Fake: `contracts/api` fake replies for the three commands used by the
  UI tests (in `ui/client` test fixtures).
Reserved numbers: ADR-0307 (this wiring), ADR-0308 spare (only if TLS
policy needs its own record; default: folded into 0307); protocol 106.
Acceptance: `ctest -L contracts` and `ctest -L assistant` green with the
new parse/format and golden tests; `tools/pre-pr.sh` clean.

## 4. DAW core  (rt-engineer)
- E1 `engine/control/src/mix_assist_service.{h,cpp}`: handlers for the
  three commands; propose wraps the existing `PlanSource`s; apply builds
  one compound History entry from `plan.h` `accept()`; revision check.
  Runs on the control/offline thread; nothing reachable from
  `Session::process()`.
- E2 `engine/control/src/feature_extract.{h,cpp}`: snapshot + analysis
  cache -> bundle JSON (ids, names, channels, gain, pan, mute, insert
  display names, sends, bus gains, per-strip and mix measurements). No
  media path, no parameter values (privacy, ADR-0155 §2).
Acceptance: `ctest -L control` new tests `test_mix_assist_service`,
`test_feature_extract` (golden keys match the assistant codec); RTSan
micro build clean (no new symbol on the RT path).

## 5. Plugins, DSP, host
N/A - no processor changes; analysis results are read from the existing
`plugins/analyze` cache. Insert names are display names only.

## 6. UI  (ui-engineer)
- U1 `ui/qt/assistant/assistant_runner.{h,cpp}`: owns `AssistantCore`,
  `FileKeyStore` (path `$XDG_CONFIG_HOME/sonora/assistant.key`, mode 0600),
  `SocketTransport`; runs requests on a `QThread` worker, cancel by
  dropping the result (transport has a timeout, default 30 s). Emits
  native/claude results with `Source`. Settings persisted via the existing
  UI settings store (enabled, model name, endpoint fixed default).
- U2 `ui/qt/mix_assistant/` window: intent field, Suggest, step list with
  source badge, diff, unavailable line, Apply (sends `mix.plan.apply`).
  Claude steps converted to the same member text the engine applies.
- U3 `ui/qt/settings/assistant_page.{h,cpp}`: switch, masked key,
  Replace/Remove, "What is sent" (calls `build_request` on the current
  bundle, shows body; key never shown).
Acceptance: `ctest -L ui` tests below; no `#include` of a socket/OpenSSL
header anywhere outside `assistant/src/net` (grep check in §7).

## 7. Tests  (tester)
- assistant: TLS-absent build reports `Unavailable` with reason, not
  clear-text; https requires certificate verification (local test server
  with self-signed cert must be refused) - `test_net_transport`.
- assistant: bundle JSON codec round trip + golden; intent string is data
  (prompt-injection intent cannot yield an op outside `kReplyOps`).
- control: `test_mix_assist_service` (propose, apply one undo, stale refused),
  `test_feature_extract` (no path, no parameters, -200 when unmeasured).
- ui (FakeTransport + fake engine replies): switch off -> zero `post()`
  calls; no key -> "no key" line, native steps shown; scripted Claude
  reply -> steps badged Claude; bad reply -> refused, native kept; key never
  in logs (capture log sink, grep for the key); Apply = one undo.
- static: `tools/check-deps.sh` scans `assistant/`; a test/grep in CI that
  `ssl.h|sys/socket.h|curl` appear only under `assistant/src/net` (added to
  `tools/check-deps.sh`, not a new job).
No test touches the network or needs a key. Labels: `assistant`, `control`,
`ui`, `contracts`. Contexts: assistant, control, ui, contracts.

## 8. QA  (tester)
With FakeTransport build flag / fixture: off by default on fresh profile;
enable without key; enter key -> masked; scripted reply -> diff -> Apply ->
Undo restores all; stale session -> refused; offline -> reason line;
"What is sent" shows no audio and no key. Real key run: added as a line to
`planning/FINAL-ACCEPTANCE.md` (owner's key, real API, latency and request
size noted - closes ADR-0155 Unverified).

## 9. Quality checks
RTSan micro build on control; rt-safety-auditor reviews E1/E2 for any call
reachable from the audio thread (expected none). TSan on the UI worker
handoff test. Files under ~500 lines (split service/extract as named).
Code-review focus: key handling (never logged, never in a body, 0600),
TLS verification on, reply parsing refusal paths. Docs: `docs/` user page
"Mix Assistant and Claude" stating exactly what is sent.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`; ADR-0008 §1 (assistant core stays neutral; sockets
and OpenSSL only in `assistant/src/net`); CLAUDE.md RT rules.

## 11. Dependencies and order
C1 contract PR -> (E1, E2, A1, U1, U3 in parallel) -> U2 -> integrator -> one PR.

| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| C1 wire + ADR-0307 + fake + codec golden | architect-owned, rt-engineer | M | high | opus | claude.assistant/contract | origin/main | contracts/api, assistant/include, brain/decisions, tools/module-deps.allow |
| A1 TLS policy, cert verify, check-deps scan, iso libssl | rt-engineer | M | high | opus | claude.assistant/net | C1 | assistant/src/net, assistant/CMakeLists.txt, tools/check-deps.sh, iso package list |
| E1 mix_assist_service | rt-engineer | M | high | opus | claude.assistant/engine | C1 | engine/control/src/mix_assist_service.* |
| E2 feature_extract | rt-engineer | M | med | sonnet | claude.assistant/features | C1 | engine/control/src/feature_extract.* |
| D1 design spec | visual-designer | S | low | haiku | claude.assistant/design | C1 | docs/design/mix-assistant.md |
| U1 assistant_runner | ui-engineer | M | med | sonnet | claude.assistant/runner | C1 | ui/qt/assistant |
| U3 settings page | ui-engineer | S | med | sonnet | claude.assistant/settings | C1 | ui/qt/settings/assistant_page.* |
| U2 Mix Assistant window | ui-engineer | L | med | sonnet | claude.assistant/window | U1 + D1 | ui/qt/mix_assistant |
| T1 tests + QA + docs page + FINAL-ACCEPTANCE line | tester | M | med | sonnet | claude.assistant/tests | all | tests, docs, planning/FINAL-ACCEPTANCE.md |

Delivery grouping (CI budget): two PRs only. PR 1 = C1 (contract, small,
`ctest -L contracts -L assistant`). PR 2 = everything else, one feature
branch `claude.assistant/feature`, paying the control+ui+assistant gate once.
Integrator: integrator agent on `claude.assistant/feature`.
Single PR titles: "contracts: Mix Assistant wire, protocol 106 (ADR-0307)"
then "ui+engine: Mix Assistant window with optional Claude layer (claude.assistant)".

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Where does network code run? | UI process worker thread, code only in `assistant/`; engine never links it (rejected: engine-side - network in the RT appliance process; separate daemon - packaging and IPC for no gain now). |
| Privacy: track names and insert names leave the machine | Sent, disclosed in the switch label and "What is sent"; parameters, paths, audio never. |
| Key storage | `FileKeyStore` 0600 in `$XDG_CONFIG_HOME`; no keyring dependency on the appliance. |
| Live USB has no persistence | Key lost at reboot is acceptable; Settings says "stored on this machine". |
| TLS library missing in build | Fail loudly: `Unavailable` "this build has no TLS", never clear-text; iso ships libssl (A1). |
| Cert verification | On, system CA bundle; no opt-out switch. |
| Model / endpoint | Fixed default endpoint `https://api.anthropic.com/v1/messages`, model name a setting with a current default chosen by U1; no other provider. |
| Cost | One request per Suggest click, 64 KiB cap, no auto-retry, no background calls. |
| Timeout | 30 s, then `Unavailable` API error; native steps already shown. |
| Claude may touch plug-ins? | No: `kReplyOps` only (ADR-0155 §4); widening is a new ADR. |
| Concurrency with edits | Plan carries base_revision; apply refuses stale. |
| Unmeasured tracks | Sent as `measured=false`; engine schedules analysis, UI says "analysing". |
| Unverified: API latency/request size with real key | researcher measures in FINAL-ACCEPTANCE run; not a blocker. |

## 13. Done =
- [ ] contract PR merged (ADR-0307, protocol 106)
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
