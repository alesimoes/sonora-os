# Plan: ui.multiband_design - Multiband with identifiable bands (named by range, colour per band, crossover strip)

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect, 2026-11-20

Origin: owner complaint of 2026-11-20 ("o plug-in multiband parece inspirado
em console de mesa e está confuso: não dá para saber o que é a banda 1, 2,
3. Precisa refazer o design"). Not done on main (`git log origin/main -S
'band_layout'` is empty; BACKLOG has no line for it). Order with other work:
#1040 (graphs, titles, `InsertTelemetry.qml`) and #1041 (scanner) are in main;
`ui.meter_notation` (approved, its UI slice not merged) touches the same
panel later, see section 11.

## Findings (what confuses today, from the code)

- `plugins/native/multiband/src/multiband.cpp`: bands are named "Band 1" ..
  "Band 4" (`SONORA_MB_BAND("b1", "Band 1", ...)`), each param "Band 1
  threshold", "Band 1 ratio", ... Nothing says low or high, and no frequency.
- The crossovers are three plain knobs "Crossover 1/2/3" (`x1` 40..1000 Hz,
  `x2` 150..8000, `x3` 1000..16000) in a section "Crossovers", away from the
  bands they bound. Their ranges overlap, so x2 can be set under x1.
- `kHints` sections are generic: "Crossovers", "Detector", "Output", "Band
  1".."Band 4". `InsertPanel.qml` (~236-300) draws every section as the same
  grid of 84 px knob cells (`Knob.qml`), uppercase overline title, no colour,
  so four identical grids in a column look like a console channel strip.
- The bands choice offers only "3 bands" / "4 bands" (`kBandCounts`, default
  4; `nb_ = 3 or 4`). The hint data has no "active when" rule, so the panel
  most likely still shows all four band sections with 3 bands (assumption:
  verify on screen). The owner's "2/3/4 bands" is not what the descriptor
  offers: a 2-band mode does not exist.
- Gain reduction is `b1_gr`..`b4_gr` "Band 1 reduction" (0..24 dB,
  `MeterKind::Other`) plus a deepest-band meter; `InsertTelemetry.qml` draws
  them as separate rows of `MeterBar` far from the band's controls, with no
  link between a meter, a band and a region of the response graph.
- The graph is one curve "Frequency response" (`kCurves`, 128 points,
  `FrequencyResponseView.qml`): the summed response, no band regions, no
  crossover markers, so it cannot be read per band.
- Solo and bypass are `Widget::Switch` cells in the same knob grid (no
  "S"/"B" buttons).
- No custom faceplate path for native plug-ins exists: every editor is the
  generic `InsertPanel` built from descriptor hints (sections, widgets,
  curve sources, meters) through `engine/control/src/descriptor_hints.cpp`
  and `plugin_scanner.cpp apply_descriptor_hints`.

## 1. Goal and user experience  (architect)

Open the Multiband insert and see, top to bottom:
1. A frequency strip (20 Hz - 20 kHz, log): the active bands as coloured
   regions left to right, low to high, each labelled by range name and its
   Hz span ("LOW 20-150 Hz", "LOW-MID 150-1.0k", "HIGH-MID", "HIGH"; with 3
   bands LOW / MID / HIGH). Crossover handles between regions are dragged
   (log) and show Hz; they cannot cross (x1 < x2 < x3, at least 1/3 octave
   apart, clamped in the UI and in the plugin).
2. The response curve over the strip and, per band, a live gain-reduction
   bar in the band's colour (vertical, 0..24 dB, same GR look as
   `ui.meter_notation`).
3. One column per active band under its region, same order and colour: name,
   range, GR readout in dB, S (solo) and B (bypass) buttons, then threshold,
   ratio, attack, release, make-up knobs. The column header bar and knob
   accent carry the band colour; inactive bands are hidden, not dimmed.
4. A global row: bands (3/4), crossover phase (min/linear), look-ahead,
   knee, side-chain HPF, auto make-up, stereo link, output.
Colours (own palette, colour-blind safe, defined once in `Theme`; no brand):
LOW warm orange, LOW-MID yellow-green, HIGH-MID teal, HIGH violet; the same
hue for strip region, column header, GR bar and curve fill.
Out of scope: 2-band mode (open question), per-band stereo link, new DSP,
mid/side, other plug-ins' faceplates, a new global design language.
Acceptance: a Qt offscreen test finds, for 4 bands, four columns ordered by
frequency named LOW/LOW-MID/HIGH-MID/HIGH with their Hz text, for 3 bands
three; no object exists for a hidden band; dragging handle x2 below x1 clamps.

## 2. Design  (visual-designer)

Slice D1 first: a spec `docs/design/multiband-faceplate.md` (no images
committed): the faceplate of a multiband dynamics unit redrawn from scratch,
own names, no brand, logo or model number, no console product named
(`.claude/rules/design-faceplates.md`, skill `faceplate-design`). It gives
the layout in dp at 640 and 900 px panel width (column width, strip height,
handle size, hit areas >= 24 dp), hex values for the 4 band colours and the
roles, the range names per band count, a state table (solo dims the other
columns' headers, bypass greys its column, GR bar colours), and the narrow
rule (columns scroll horizontally, the strip stays). Crossover Hz text format:
"150 Hz" / "1.0 kHz".
Acceptance: the spec lists every value QML needs (sizes, hex, strings); the
ui-engineer implements without choosing a colour or size.

## 3. Contracts and integrations  (architect + owner engineer)

Data, not code, decides what the panel shows. An additive optional layout hint
in the descriptor hints (append-only; a missing field keeps today's generic
panel):
`"layout": {"kind": "bands", "count_param": "bands", "count_base": 3,
"crossovers": ["x1","x2","x3"], "names": {"3": ["LOW","MID","HIGH"], "4":
["LOW","LOW-MID","HIGH-MID","HIGH"]}, "prefix": ["b1","b2","b3","b4"],
"gr_meters": ["b1_gr","b2_gr","b3_gr","b4_gr"], "curve": "response"}`.
The UI never tests the plug-in id; any plug-in that declares `kind: "bands"`
gets the strip (a later multiband limiter reuses it). Parsed by
`engine/control/src/descriptor_hints.cpp` into a `BandLayout` on `PluginInfo`
(`contracts/api`), declared by native plug-ins in `UiHints` (ui_hints.h).
An unknown kind falls back to `panelSections`.
Plugin side: crossover order enforced where the parameter is read (x2 >=
x1*1.26, x3 >= x2*1.26) so automation cannot cross them; parameter ids and
ranges stay (no session format change).
Reserved numbers: ADR number reserved by the coordinator at launch (title:
"ui: banded-plug-in panel layout hint"), travels with the code. Protocol
version only if `PluginInfo` gains a serialized field; if the hints stay in
the existing JSON blob, none. The coordinator confirms which when it
reserves.
Fake + contract test: a descriptor with a band layout round-trips through
`apply_descriptor_hints`; one without it parses unchanged.
Acceptance: `ctest -L control` green; old descriptors parse identically.

## 4. DAW core  (rt-engineer)
N/A - no engine or RT change. The hint is control-thread data; gain reduction
already reaches the UI through the existing meter slots (`b1_gr`..`b4_gr`).

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)

- `plugins/native/multiband/src/multiband.cpp`: declare the band layout in
  `kUi`; the crossover clamp (section 3). Ids and descriptor names stay
  ("Band 1 ..." remains the fallback text for hosts without the layout); the
  range names come only from the hint.
- No DSP change: `quality.json` and its bars untouched, output bit-exact
  (the clamp only applies to settings that crossed before); the zipper list
  unchanged.
Acceptance: `ctest -R multiband` green plus a test that x2 set below x1 is
read back clamped.

## 6. UI  (ui-engineer)

`InsertPanel.qml` is 404 lines and must not grow past ~500: the banded view
is separate files it loads when the layout kind is "bands".
- `ui/qt/qml/BandPanel.qml` (layout), `BandStrip.qml` (strip, regions,
  draggable handles, Hz text), `BandColumn.qml` (header, GR bar and dB
  readout, S/B buttons, 4 knobs); band colours in `Theme.qml` from D1.
- `InsertTelemetry.qml`: with a bands layout the per-band GR rows are not
  drawn there (they live in strip and columns); input/output meters stay.
- Reuse `Knob.qml`, `GainReductionMeter.qml`, `FrequencyResponseView.qml`
  (gets an optional `bandRegions` property, no new graph type).
- Handles, S/B and knobs write through the existing param path; the active
  count comes from the `bands` param.
Acceptance: section 1 acceptance; the offscreen scene renders at 640 and 900
px with 3 and 4 bands, no QML warnings (`QT_QPA_PLATFORM=offscreen`).

## 7. Tests  (tester)

- `ui/qt/tests/test_multiband_panel.cpp` (label ui): 4 and 3 band layouts,
  order, names and Hz text, same colour on strip/column/GR bar per band,
  hidden inactive band, handle clamp, S/B write the right param, fallback to
  the generic panel with no layout (extend the multiband case of
  `test_response_graph_shapes.cpp`).
- `engine/control` test: band layout parse; old descriptor unchanged.
- `plugins/native/multiband/tests/suite.cpp`: clamp case, run with
  `SONORA_DSP_QUICK=1`, suite stays under 60 s.
- Commands: `tools/micro-build.sh`; `ctest -L ui`, `-L control`,
  `-R multiband`. The implementer pastes `tools/local-ci.sh --dry-run`.

## 8. QA  (tester)
Offscreen scenes with an isolated `XDG_RUNTIME_DIR` (never the owner's
engine): 4 bands, 3 bands, switching 4 -> 3, dragging a handle across its
neighbour, solo on band 2, bypass, GR moving with a loud signal,
linear-phase mode, 640 px width. Owner looks at it locally before merge
(can he say which band is which at a glance). Screenshots not committed.

## 9. Quality checks
No RT change; rt-safety-auditor only confirms the clamp sits in the
parameter read path, not `process()`. Files under ~500 lines. Docs: a
"multiband panel" entry in `.claude/context/ui.md` and the ADR.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`, `design-faceplates.md`.

## 11. Dependencies and order
#1040 and #1041 are in main: nothing to wait for. D1 (spec) and C1
(contract) first and in parallel; P1 and U1 start from them. One feature PR
carries the contract with its only consumer; if the coordinator wants the
contract as its own small PR (CLAUDE.md), C1 lands alone first.
`ui.meter_notation` UI slice edits `GainReductionMeter.qml`, `MeterBar.qml`
and `InsertTelemetry.qml`. Recommendation: land meter_notation's UI first,
then U1 on top, reusing its GR look (label "GR", Theme colours, ticks). If
this lands first, U1 uses `GainReductionMeter` unchanged and meter_notation
restyles it later without conflict (new files are ours; our one edit in
`InsertTelemetry.qml` is a single `visible` condition). Never the same PR.

| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| D1 spec | visual-designer | M | low | sonnet | mb-design | main | docs/design/multiband-faceplate.md |
| C1 layout hint, ADR, fake, test | architect / api owner | M | med | sonnet | mb-contract | main | contracts/api (PluginInfo), engine/control/src/descriptor_hints.cpp, ui_hints.h, ADR |
| P1 plugin declares layout, clamp | plugin-engineer | S | med | sonnet | mb-plugin | C1 | plugins/native/multiband/src/multiband.cpp, tests/suite.cpp |
| U1 Band panel, strip, column, colours | ui-engineer | L | med | sonnet | mb-ui | D1, C1 | ui/qt/qml/Band*.qml, Theme.qml, InsertPanel.qml (loader), InsertTelemetry.qml |
| T1 tests | tester | M | low | sonnet | mb-tests | U1 | ui/qt/tests, engine/control tests |

Integrator: named by the lead. Single PR title: "ui: Multiband panel with
named, coloured bands and a crossover strip".
C1 is additive and optional (a wrong hint falls back to the generic panel),
graded med; the coordinator may raise it to opus because it is in `contracts/`.

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| 2-band mode (owner wrote 2/3/4) | Not now: descriptor offers 3/4; 2 bands needs DSP and quality bars. Backlog line if the owner wants it |
| Range names | 3 bands LOW / MID / HIGH; 4 bands LOW / LOW-MID / HIGH-MID / HIGH |
| Hz on the band name | Yes, live from x1..x3 |
| Inactive bands | Hidden |
| Generic hint vs plug-in-specific QML | Generic `kind: "bands"` hint |
| Overlapping x ranges | Clamp in the plugin, 1/3-octave minimum gap |
| ADR and protocol numbers | Coordinator reserves at launch |
| Does today's panel show band 4 with 3 bands | Unverified; confirm on screen in D1 |

## 13. Done =
- [ ] D1 spec and C1 contract merged or in the feature branch
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done, owner looked
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
