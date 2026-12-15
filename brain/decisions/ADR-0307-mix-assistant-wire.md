# ADR-0307: Mix Assistant wire, and where the Claude layer runs

- Status: Accepted (contract). Engine slice landed 2026-11-20
  (`engine/control` `mix_assist_service`, `feature_extract`,
  `mix_assist_commands.cpp`; see "Engine slice" below). The TLS slice and
  the interface slices amend the Status when they land. §6 (TLS) amended
  by [ADR-0332](ADR-0332-claude-local-engine.md): no TLS or network code of
  ours; Claude runs as the local `claude -p` child process. The TLS code
  and OpenSSL were removed by R1 (2026-11-21).
- Date: 2026-11-20
- Plan: `planning/plans/claude.assistant.md` (slice C1)
- Builds on: ADR-0155 (Claude assistant contract), ADR-0038 (plans),
  ADR-0045 (native mix planners). Protocol 106.

## Summary

- Three engine commands, announced only beside the capability
  `mix.assist` (`contracts/api/include/sonora/api/mix_assist.h`):
  `mix.plan.propose` (argument `which=gain|buses|parallel|space|all`; Ok
  reply message = the native plan: steps with id, title, reason and member
  bytes, a diff, `base_revision`), `mix.features` (Ok reply message = the
  session's `FeatureBundle` as JSON) and `mix.plan.apply` (argument =
  `base_revision` and the checked members; one Compound, "Mix Assistant";
  a stale revision is refused with "session changed, suggest again").
- Claude is asked by the interface process, on a worker thread, through
  `sonora_assistant_core` and `sonora_assistant_net`. The engine never links
  `assistant/` (ADR-0155 holds). New edges `ui/qt -> assistant` and
  `assistant -> common/json`.
- The bundle's JSON codec is `assistant/feature_bundle_json.h`, pinned by
  the golden file `assistant/tests/data/bundle.json`; engine/control emits
  the same keys without linking `assistant/` and its test reads the same
  file.
- TLS policy (folded here; ADR-0308 stays unused): https only, certificate
  and host-name verification on against the system CA bundle, no opt-out;
  a build without TLS reports `Unavailable` with "this build has no TLS",
  never clear text; the image ships libssl.

## Context

The native planners (ADR-0045) reach only the `sonora-mixplan` CLI, and the
Claude layer (ADR-0155) is linked by nothing outside its tests. The owner
reopened the assistant on 2026-11-20. The interface needs three things it
cannot do alone: a native plan on the engine's document, the session's
features (structure from the snapshot, measurements from the analysis
cache), and an apply that is one undo step and refuses a stale plan.

## Decision

1. **Wire.** Protocol 106. The commands ride `CommandRequest::argument` and
   `CommandReply::message`; no message layout changes, so 105's codec reads
   106's bytes, and the bump only marks the vocabulary (a peer of another
   version is refused at Hello, as always). They are Engine-domain catalog
   commands, capability-gated like `audio.elastic`: an engine without
   `mix.assist` does not announce them and the interface hides Window > Mix
   Assistant's Suggest.
2. **Plan text.** Line-based, each field escaped (`\\ \t \n \r \0`), so
   member bytes (one `model::Operation` as `model/op_codec.h` encodes it)
   cross intact and the contract reads no model type:
   `revision`, then `step` lines each followed by its `member` lines, then
   `diff` lines. Caps: 256 steps, 256 members in all (one Compound),
   1024 diff lines. A step without members, an empty or repeated id, a
   member outside a step, an unknown tag or a bad escape is refused whole.
3. **Apply.** `revision` plus `member` lines, 1 to 256. The engine refuses a
   revision other than its document's with `kMixPlanStale`; otherwise it
   applies the members as ONE Compound through History, labelled "Mix
   Assistant", so one Undo reverts every accepted step. Claude's steps are
   turned into the same member bytes by the interface before Apply, so the
   engine checks one shape whatever proposed it.
4. **Where it runs.** Propose and features run on the control thread's
   offline worker; nothing is reachable from `Session::process()`.
   `mix.features` never measures in the reply path: an unmeasured strip is
   `measured=false` with -200 levels, and the engine schedules its analysis.
   No media path and no plug-in parameter value is in the bundle
   (ADR-0155 §2).
5. **Claude in the interface.** The UI process owns `AssistantCore`,
   `FileKeyStore` (`$XDG_CONFIG_HOME/sonora/assistant.key`, mode 0600) and
   `SocketTransport` on a `QThread` worker; one request per Suggest click,
   64 KiB cap, 30 s timeout, no retry, no background call. Sockets and
   OpenSSL appear only under `assistant/src/net`; `tools/check-deps.sh`
   scans `assistant/` and checks that.
6. **TLS.** The endpoint is fixed to `https://api.anthropic.com/v1/messages`.
   Certificate chain and host name are verified against the system CA
   bundle; there is no switch to turn that off. A build without OpenSSL
   returns `Unavailable` with the reason "this build has no TLS" for an
   https endpoint and never falls back to clear text. The ISO's package
   list carries libssl so the appliance build has TLS.
7. **Codec.** `encode_bundle_json` / `decode_bundle_json` in `assistant/`,
   keys as `request.h`'s body; the decoder refuses a missing, mistyped or
   unknown key with its path (a new key is a privacy decision, ADR-0155 §2).

## Rationale

Text in the existing reply message keeps the frame codec untouched and the
fake trivial. Opaque member bytes keep `contracts/api` free of a model edge
while the engine still validates each member with the one op codec it
already trusts. Running Claude in the interface keeps network code out of
the real-time appliance process; a separate daemon would add packaging and
IPC for no gain now.

## Consequences

- Contract slice: `mix_assist.h`, `mix_assist_wire.cpp`, the catalog rows,
  `FakeEngine` scripting (`set_mix_plan`, `set_mix_features`,
  `mix_plan_applied`), `feature_bundle_json.h` with its golden file and
  tests, protocol 106 in every version assertion.
- Remaining slices (plan §4-§8): engine `mix_assist_service` and
  `feature_extract` (with the golden-key test), TLS verification test and
  check-deps scan, the runner, Settings > Assistant, Window > Mix Assistant,
  QA and the docs page.

## Alternatives rejected

- **Engine-side Claude:** network and a TLS stack in the RT appliance
  process.
- **A new message type per reply:** a frame codec change for data the
  reply message already carries.
- **Steps applied by id only:** Claude's steps have no engine id; members
  are the one shape both sources share.

## Engine slice (2026-11-20)

- The three commands are answered in `mix_assist_commands.cpp` before the
  registry (whose Ok clears the message); the registry holds stubs only so
  Hello lists them.
- Analysis: `ThreadedMixAnalysis` keeps the last `analyse_session()` pass
  and runs the next on its own thread when the cached one is older than the
  document; a reply never waits for it. A gain plan without a measurement
  is refused with "the session's audio is being measured: suggest again in
  a moment"; the bus planner still answers from names.
- The bundle's track measurements are the engine pass's integrated
  loudness, true peak and crest; loudness range, correlation and band
  levels are written as the codec's defaults, and the mix as
  `measured=false`, until the engine measures them.
- Wire steps carry one member each; a step that needs earlier ones says so
  in its reason ("(needs buses.1)"), since the wire has no dependency field.
- Apply becomes the ModelRequest Apply an interface would send, so it meets
  every check an edit meets. Faders, send levels and aux gains are values
  History never undoes (ADR-0009 §3): the service keeps what the apply
  overwrote, and the engine's next Undo, while the document is still at the
  apply's revision, takes the step back and then restores those values (two
  updates, in revision order). Redo brings the structure back, not the
  values. A session load drops the receipt and the analysis.

## Amendment 2026-12-15: a rendered source in a plan (ADR-0379 §6)

Asked by the Guitar Rebuild engine slice: `prepare_apply` refuses AddSource
because `leaf_is_undoable` (common/model/src/apply.cpp) keeps the source
pool outside undo, and `plan_revertible` (common/model/src/plan.cpp) judges
each member alone. Accepted, with three corrections to the proposal.

1. A `mix.plan.apply` Compound may carry an AddSource only when the same
   Compound also carries, after it, a PlaceRegion whose region names that
   source; the source id is new to the pool. An unpaired AddSource is
   refused with a reason ("step N: a source must be placed by the same
   apply"). `plan_revertible` takes the whole Compound to see the pair.
2. The path is relative, under `Audio Files/`, without `..`, and the file
   exists and opens with the rate, channels and length the Source states,
   checked in `prepare_apply` on the control thread. A missing or wrong
   file fails Apply loudly, never a silent missing-media region.
3. Undo restores the EditState (track and region gone); redo places them
   again. The pool is touched by neither, exactly as the pitch render's
   Compound (ADR-0143 §1). **Correction:** the proposal said "the next save
   drops it"; nothing drops a pool source on save (sources are append-only,
   ADR-0009). The file stays in the pool and on disk; it is a reference of
   the undo/redo history (ADR-0358 §2) while that history holds it, and
   becomes removable only through Remove Unused Audio (to the session
   trash) after that. No take is ever at risk: the guitar bus and its
   tracks are never written.

No wire or protocol change (members are opaque op_codec bytes). Refused
while a take records, as every apply. Test (S3): Apply then Undo gives an
equal EditState and the pool still holds the source; Redo gives the
applied EditState again; an unpaired AddSource and a path outside
`Audio Files/` are refused with their reasons.

## Unverified

- Real API latency and request size with a real key (FINAL-ACCEPTANCE run).
