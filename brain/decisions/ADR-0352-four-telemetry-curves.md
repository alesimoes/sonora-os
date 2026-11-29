# ADR-0352: four published curves per plug-in

- Status: Accepted (contract amendment to ADR-0057 and ADR-0272)
- Date: 2026-11-29
- Protocol: 117 (116 is ADR-0349's). Telemetry region layout: version 3.
- Owner of the contract: `contracts/plugin` and `contracts/api`; asked for by
  the owner through the coordinator for the Finisher.

## Summary

A plug-in could publish two curves through the telemetry region
(`kMaxTelemetryCurves`) and the API (`wire::kMaxPluginCurves`). Sonora
Finisher has four things an editor must draw over its 24 bands: what it
applies to the Mid, what it applies to the Side, what it measured against
the target, and the target itself. Both caps go from 2 to 4. Nothing else
moves: eight meters stay (the Finisher's balance, width, openness and gain
reduction already fit), 128 points per curve stay, no message gains or loses
a field.

## Decision

1. `contracts/plugin/telemetry.h`: `kMaxTelemetryCurves = 4`,
   `kTelemetryVersion = 3`. `TelemetryBlock` and `TelemetrySnapshot` are
   sized by the constant, so the block grows by 2 x 128 floats and two
   length words. A reader of another version refuses the region, as the
   header has always required; the engine and the host are built from one
   tree, so the two sides move together.
2. `contracts/api/wire.h`: `kMaxPluginCurves = 4`. The encoders and decoders
   already carry a count and bound it by the constant, so two curves encode
   to the bytes they did. A 116 peer would refuse a third curve, so the
   protocol is 117 and a peer of another version is refused at Hello.
3. A curve keeps ONE writer (ADR-0272): a processor with a ResponseModel
   still leaves every curve to the host's control thread.

## Rejected

- Packing two 24-point curves into one 48-point curve: an editor would need
  to know the processor to split it, which ADR-0057 forbids (layouts are
  data, the interface never tests a plug-in id).
- A separate "extra curves" region: a fourth mapping per host for 2 kB.
- Raising the meter cap: nothing asked for it.

## Cost

`TelemetryBlock` grows by 1032 bytes per instance; a read copies up to four
curves instead of two (the reader already skips a curve whose length is 0).

## Tests

`contracts/plugin/tests/test_telemetry.cpp` (four curves round-trip in a
block, the fifth index is ignored), `contracts/api/tests/
test_plugin_curves_wire.cpp` (four round-trip on the wire, five refused, the
caps and the version), and every wire test's version pin.
