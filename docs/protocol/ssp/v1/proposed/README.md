# Proposed ssp/1 tools: measurement and the role rack

Plan `finisher.role_rack`, section 11b, layer 3. These tool schemas
are the contract the agent channel will expose; they live here, outside the
live catalogue directory, until PR4 wires them to the engine (agent/engine
context). Until then only fake handlers answer them
(`plugins/analyze/include/sonora/analyze/measure/measure_tool_fakes.h`,
test `analyze_measure_tools`).

| Tool | Kind | Answer |
|---|---|---|
| `measure.file` | read-only action | `sonora.measure_report` v1, kind `measure` |
| `measure.stem` | read-only action | same, for a strip's stem |
| `measure.compare` | read-only action | same, kind `compare` |
| `role.profile` | read-only action | same, kind `role_profile` |
| `finisher.apply` | write (Full, or Careful with a confirm) | one undo step inside the agent's commit |

The report schema is `plugins/analyze/include/sonora/analyze/measure/measure_report.h`.
Promoting a tool to `../` means adding its `x-ssp-op` / `x-ssp-runs`, a
coverage row and its handler in the same PR, so the checks in
`contracts/api/tests/test_ssp_schemas.cpp` apply to it.

Promoted: `render.subset` and `render.solo` (slice G1) now live in `../`,
both running `mix.render_subset` (`contracts/api/include/sonora/api/subset_render.h`).
Their answer is the render id, the file's name in `Bounced Files`.

`latency.report` (protocol 129, plan `engine.bounce_realtime_lead`, B1 and B2)
is promoted: its schema and the answer's (`resource.latency_report`) live in
`../`, it is served by the engine's `latency.report` command and mapped as an
agent tool (`READS.md`).
