# ADR-0252 - Mix assistant: bus processors become AddInsert plan steps

- Status: Accepted
- Date: 2026-11-15
- Item: `mixassist.workflow.rest`
- Supersedes: ADR-0215 (the chain "waits on bus inserts"). Delivers ADR-0045 section 5.
- Versions: none (no contract, wire, format or protocol change)

## Context
ADR-0215 held the bus chain back until aux and Master strips could host inserts.
ADR-0244 landed that: `AddInsert{track = bus id}` resolves to an aux strip and
`kMasterOutput` (0) to the Master. The reverb/delay planner already uses it (#849);
the parallel planner still left "put X on the bus; aux buses cannot hold inserts yet"
as a note and kept the processor in `suggestions()`.

## Decision
1. One shared builder (`engine/control/src/mix_planner_inserts.cpp`) makes an aux for
   both planners: AddBus, an AddSend per track, then the processor as an `AddInsert`
   in slot 0 of the bus. The step needs the AddBus step; its insert id comes from the
   id counter the planner carries, which `propose_mix_plan` carries across planners.
2. `add_bus_insert(plan, needs_step, target, proc, next, catalog, subject)` also takes
   `kMasterOutput` (with no needed step). No planner emits a Master chain today; the
   helper exists so one can.
3. A bus that already exists gets no insert (the plan does not own it); the note
   "a bus of that name exists" stays.
4. The planner asks an injected `PluginCatalog` whether the URI loads. When it does
   not, the plan carries a `PlanNote` and no insert, never a step Apply would refuse.
   The default, `NativeSuiteCatalog`, resolves `urn:sonora:native:<bundle>`.
5. `ParallelSuggestion` and `ProcessorSetting` stay: the preview and the `mixplan`
   tool read them.

## Verification of the URIs
`plugins/native/format/CMakeLists.txt` names the LV2 URI `urn:sonora:native:${bundle}`,
and `sonora_native_plugin(compressor|saturator|reverb|delay ...)` declare those four
bundles, so the stereo bundles carry exactly the URIs the planners use. Not run: loading
the built bundle in the host (see Unverified).

## Consequences
- Apply creates bus, sends and insert in one undo step; undo takes all three back.
- Plan previews list "Put Sonora Compressor on Drums Parallel" with its parameters.
- Tests: `engine/control/tests/test_mix_planner_inserts.cpp` (label `control`).

## Unverified
- A host load test of each URI against the built bundles; the check is by grep of the
  build definitions, not by loading.
