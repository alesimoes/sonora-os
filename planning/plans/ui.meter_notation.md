# Plan: ui.meter_notation - one meter notation across the app, mono vs L/R labelled

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect, 2026-11-19

Origin: owner complaint of 2026-11-19 ("o meter está horroroso, não consegui
nem entender o que é isso aqui nesse plugin"). PR #1040
(`planning/plans/ui.plugin_panel_meters.md`) fixed empty graphs, titles and
axis names and left two parts open, which this plan covers: (1) one meter
notation everywhere, (2) mono vs L/R labelling on every meter.

Starts after #1037, #1038, #1039, #1040 and #1041 merge (#1040 creates
`ui/qt/qml/InsertTelemetry.qml`; #1039 edits `ChannelStrip.qml`; #1041 edits
the scanner). Not done on main: `git log origin/main -S 'MeterChannel'` and
`-S 'channel_layout'` are empty; BACKLOG has no line for it (closest: the N1
"peak hold, K-system scale" follow-up at line ~2866, which this plan does not
take: K-system stays out).

## Findings (what is drawn today)

| Place | Component | Scale / ticks / colour | Channels |
|---|---|---|---|
| Mix track strip (`ChannelStrip.qml` ~613) | `Meter` = C++ `MeterItem` + `meter_model.h` | -60..0 dBFS, piecewise (top 20 dB = half), `kScaleMarksDb[8]`, amber from -18, red from -6, IEC 20 dB/1.7 s release, hold, latched clip | 1 or 2 bars from `strip.channels`; no L/R/M label |
| Mix bus/monitor strip (same file) | `MeterItem` busSide 0/1 | same | 2 bars, unlabelled |
| Aux return (`AuxStrip.qml` ~331) | `MeterItem` side 0/1 | same, width 6 | 2 bars, unlabelled |
| Master | via ChannelStrip bus path / ADR-0244 layout 10 | same | 2 bars, unlabelled |
| Edit track header (`TrackHeader.qml` ~407) | `MeterItem` | same, compact | one bar |
| Plug-in level meters (`MeterBar.qml`, in `InsertTelemetry.qml`) | horizontal well, `fraction` of the plug-in's min..max, engine's dB text, amber >0.88, red >0.97 of the range | **not** the dBFS scale; no ticks | each meter a separate row; no channel info |
| Plug-in gain reduction (`GainReductionMeter.qml`) | vertical, 0..24 dB, ticks 0,3,6,10,15,20,24, hold, 20 dB/s fall | own scale (a different quantity) | one bar |
| Fader scale (`ChannelStrip.qml` ~503: +12..-60) | fader marks, not a meter | — | — |

Wire: track/aux/master meters come from the state block (ADR-0007 §4.1,
ADR-0013, ADR-0244 layout 10) as per-side peaks, and a track's channel count
is already in the model (`channels`), aux and master are stereo by ADR-0244.
So **the only meters with no channel information are the plug-in meters**:
`PluginMeterInfo` (`contracts/api/include/sonora/api/messages.h`,
ADR-0057) carries slot, id, name, unit, kind, min, max, and nothing saying
whether "in" is mono, left or right. The native descriptor hint
(`engine/control/src/plugin_scanner.cpp` `apply_descriptor_hints`, the
`meters` JSON array) has no such field either.

## 1. Goal and user experience  (architect)

- Every level meter in the app (Mix track, bus, aux, master strips; Edit
  track header; plug-in input/output level) reads the same: dBFS scale from
  -60 to 0, the same tick marks with the same numbers, the same colour zones
  (green, amber from -18, red from -6), the same peak hold and latched clip
  indicator, vertical bars.
- Under every multi-bar meter, a label per bar: stereo = "L" "R"; mono = one
  bar labelled "M" (or, on a strip too narrow for text, no label but one
  bar wider, as today). Wider layouts are out of scope (surround is out per
  owner memory); the enum is append-only so they can come later.
- Plug-in gain reduction stays its own quantity (0..24 dB, grows downward)
  but takes the same look: same tick font, colours from Theme, label "GR".
- Plug-in meters of unit other than dB ("%", unitless) keep `MeterBar`.
- Out of scope: K-system scale, loudness (LoudnessPanel unchanged), new
  ballistics, surround layouts, DSP changes.

Acceptance: a Qt offscreen test finds the same tick-label set on a Mix strip
meter, an aux meter, the master meter and a plug-in input meter; a mono track
shows one bar with "M", a stereo track and a stereo plug-in input "L" "R".

## 2. Design  (visual-designer)

N/A as a separate slice - the look is the existing Mix strip meter
(`meter_model.h` colour zones and marks); no new faceplate. The ui-engineer
places the L/R/M labels under the bars in `Theme` caption font, 1 line.

## 3. Contracts and integrations  (architect + plugin-engineer) - FIRST, its own PR

Decision recorded in **ADR-0298 "Meter channel layout in plug-in meter
info"** (reserved), travelling with this contract PR.

- `messages.h`: new append-only enum
  `enum class MeterChannel : uint32_t { Unspecified = 0, Mono = 1, Left = 2, Right = 3 };`
  `kLastMeterChannel`. `PluginMeterInfo` gains `uint32_t channel = 0;`
  (after `max`). Comment: L and R meters of the same `kind` are one stereo
  meter, drawn together, left first.
- `wire.cpp`: PluginInfo encode/decode writes/reads `channel` after `max`;
  decoder refuses `channel > kLastMeterChannel` ("has a channel this version
  does not define"), and a Left without a Right of the same kind (or vice
  versa) is refused ("has a left meter without its right").
- `kProtocolVersion` 102 -> **103** (needs the coordinator's confirmation;
  if 103 is taken, the next free one) with its history comment line.
  Hello refuses other versions, as for every bump.
- Descriptor hint: `apply_descriptor_hints` accepts an optional `"channel"`
  of `"mono" | "left" | "right"`; absent = Unspecified; anything else
  refuses the hints (as an unknown `kind` does).
- Native SDK (`plugins/native/sdk`): no code change needed (the JSON hint is
  the declaration); the stereo native plugins with in/out meters may declare
  channels in a follow-up, not here.
- Fake: the fake engine's plugin catalog (the one the UI tests use) gains a
  plug-in with stereo in (L,R), mono out (M) and a GR meter, so UI slices
  test against it.
- Contract tests: `contracts/api/tests` wire round-trip of every
  `MeterChannel`, refusal of an unknown value and of a lone Left;
  `plugin_scanner` hint tests for `"channel"` present/absent/invalid.

Deliverables / paths: `contracts/api/include/sonora/api/messages.h`,
`contracts/api/src/wire.cpp`, `contracts/api/tests/` (existing wire test
file for PluginInfo), `engine/control/src/plugin_scanner.cpp` and its test,
fake catalog source, `brain/decisions/ADR-0298-meter-channel-layout.md`,
`brain/INDEX.md` line.
Reserved numbers: ADR-0298; protocol 103 (to be confirmed by coordinator).
Acceptance: `tools/micro-build.sh` on the PR: contracts and control tests
pass; `tools/pre-pr.sh` clean.

Migration: Hello refuses a mismatched protocol, so a new UI never decodes an
old PluginInfo. For meters that say Unspecified (every third-party plug-in,
every hint without `channel`), the UI falls back to counting: of a given
level kind, one meter = mono "M"; two = L, R in slot order; more = each its
own row with its name (no guessed labels).

## 4. DAW core  (rt-engineer)

N/A - no engine, model or RT path change. Track channel count, aux/master
stereo already reach the UI. The scanner change is in section 3.

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)

N/A - no processor change; plug-ins keep publishing the same telemetry
values (ADR-0057 region unchanged, `kTelemetryVersion` stays 2).

## 6. UI  (ui-engineer)

One scale definition: `ui/qt/src/meter_model.h` (`kMeterFloorDb`,
`meter_position`, `kScaleMarksDb`, `kAmberFromDb`, `kRedFromDb`,
`MeterBallistics`) is THE scale; nothing in QML repeats its numbers.

- U1 `MeterScale` (C++, new `ui/qt/src/meter_scale_object.{h,cpp}`,
  registered singleton): exposes `marks` (dB list), `position(db)`,
  `zoneColour(db)` from `meter_model.h`, so QML ticks come from C++.
  `MeterItem` gains a `levelDb` feed mode (a property set from telemetry,
  pushed through the same `MeterBallistics`), beside its shell sources.
- U2 `LevelMeter.qml` (new, the ONE shared component): N `MeterItem` bars
  (1 or 2), optional tick column from `MeterScale.marks`, a label row
  ("M" or "L" "R", hidden below a width threshold), clip indicator click to
  clear (existing). Properties: `channels` (1|2), `labels` (derived),
  `showTicks`, plus the source binding passed through to each bar.
- U3 migration of callers: `ChannelStrip.qml` (track, bus), `AuxStrip.qml`,
  master, `TrackHeader.qml` (compact, ticks off, labels off) use
  `LevelMeter`. `ChannelStrip.qml` is 711 lines: split the meter block out
  in the same PR (`StripMeterSection.qml`) - refactor commit separate from
  the feature commit.
- U4 plug-in panel: `InsertTelemetry.qml` groups dB level meters
  (kind input/output, unit "dB") by kind and `channel` (with the section 3
  fallback) and draws each group as a `LevelMeter` fed by `levelDb`; label
  over the group = the meter's name ("Input", "Output"). `ui/qt/src/insert_model.cpp`
  exposes `channel` per meter. `GainReductionMeter.qml` keeps its 0..24
  range and takes Theme colours, the shared tick font and a "GR" label.
  Non-dB meters stay `MeterBar`.

Acceptance: section 7 tests pass; no QML file outside `LevelMeter.qml`
instantiates `Meter {}` directly (grep check in a test or reviewer step).

## 7. Tests  (tester)

- Contract (section 3): wire round-trip and refusals, `ctest -L contracts`;
  scanner hints, `ctest -L control` (labels per ADR-0007 §7).
- UI, Qt offscreen (`QT_QPA_PLATFORM=offscreen`), new target
  `ui_meter_notation` wired in the root `CMakeLists.txt` label function
  (label `ui`):
  - tick label sets equal across track strip, aux, master, plug-in input;
  - mono track: 1 bar + "M"; stereo track: 2 bars "L" "R"; bus/aux/master "L" "R";
  - fake plug-in: stereo input group "L" "R", mono output "M", GR "GR";
  - fallback: Unspecified one meter -> "M", two -> "L" "R", three -> named rows;
  - `MeterScale.position` equals `meter_position` at each mark (unit, no Qt
    window).
- Update existing `ui_inserts`, `ui_plugin_panel_meters` where they assert
  `MeterBar` for dB meters.
- No wall-clock waits: drive `levelDb`/ballistics with explicit dt.

## 8. QA  (tester)

Fake engine: open Mix with a mono and a stereo track, an aux, the master;
open the fake plug-in's panel; check scale, ticks, labels match. Real
engine (owner's session, see memory "owner stereo pairs": Teclado/Over L/R
stereo, mono = 1 bar). Screenshots are not committed.

## 9. Quality checks

No RT path touched (RTSan N/A; `MeterItem` stays on the GUI thread).
code-reviewer focus: one scale source (no duplicated numbers in QML),
fallback rule, wire decoder refusals. Files under ~500 lines
(`ChannelStrip.qml` split, `InsertPanel.qml` 536 not grown). Docs: ADR-0298,
`brain/INDEX.md`, the ADR-0057 Summary gets a "see ADR-0298" pointer line.

## 10. Code standards

`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`, `design-faceplates.md`; `.claude/context/ui.md`.

## 11. Dependencies and order

contract PR (C1, alone, merged first) -> U1..U4 on sub-branches from main
after C1 -> integrator -> one UI PR.

| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| C1 contract: MeterChannel, wire, protocol 103, hints, fake, tests, ADR-0298 | plugin-engineer | M | high | opus | `feat/meter-channel-contract` (own PR) | origin/main after #1037-#1041 | messages.h, wire.cpp, contracts tests, plugin_scanner.cpp + test, fake catalog, ADR-0298, INDEX |
| U1 MeterScale singleton + MeterItem levelDb feed | ui-engineer | M | med | sonnet | `feat/meter-notation-u1` | main after C1 | ui/qt/src/meter_scale_object.*, meter_item.*, register_types.h |
| U2 LevelMeter.qml | ui-engineer | S | med | sonnet | `feat/meter-notation-u2` | U1 | ui/qt/qml/LevelMeter.qml, qml resource list |
| U3 strips/aux/master/header migration (+ChannelStrip split, separate commit) | ui-engineer | L | med | sonnet | `feat/meter-notation-u3` | U2 | ChannelStrip.qml, StripMeterSection.qml, AuxStrip.qml, TrackHeader.qml |
| U4 plug-in panel groups + GR look | ui-engineer | M | med | sonnet | `feat/meter-notation-u4` | U2 | InsertTelemetry.qml, GainReductionMeter.qml, insert_model.cpp |
| T tests of section 7 (UI) | tester | M | med | sonnet | `feat/meter-notation-tests` | U2 | ui/qt/tests/test_meter_notation*.cpp, CMakeLists |

U3 and U4 run in parallel (disjoint files). Delivery grouping: two PRs only
- C1 (contracts context) and the UI feature (ui context, one gate).
Integrator: ui-engineer owning U2 (merges U3, U4, T into `feat/meter-notation`).
Single PR title: "ui: one meter notation everywhere; mono/L-R labels on every meter (ADR-0298)".

## 12. Risks and open questions

| Question | Recommended default |
|---|---|
| Protocol number | 103, unless the coordinator has reserved it; take the next free one |
| Plug-in level meters on the -60..0 dBFS scale even if the plug-in declares another min/max? | Yes for unit "dB" input/output kinds (the owner asked for one scale); the declared range is ignored for drawing, kept on the wire |
| GR on the same dBFS scale? | No: different quantity; same look, own 0..24 range, label "GR" |
| Mono label "M" or the track's name | "M" under the bar; the strip already shows the name |
| Narrow strips (< 56 px) | labels hidden, bars only, as today's widths |
| Native stereo plug-ins declaring `channel` | follow-up BACKLOG line for the plugins track, not in this feature |
| Should Unspecified pairs ever be guessed beyond 2? | No; 3+ are named rows |
| Edit header meter for a stereo track: 1 or 2 bars | 2 thin bars, no labels (header too short) |

Unverified: nothing here rests on PipeWire or disk throughput.

## 13. Done =
- [ ] contract PR merged
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
