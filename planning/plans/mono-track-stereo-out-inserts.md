# Plan: mono-track-stereo-out-inserts - a time-based insert on a mono track outputs stereo

Status: approved   (default for every open question taken, section 12)
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-12-11
Owner request 2026-12-11. Amends ADR-0012 section 7.1 (the line "mono-in
stereo-out inserts are a DAW 4/5 item with their own node rule"); this plan is
that node rule.

## 1. Goal and user experience  (architect)

A user puts AS Echo, a delay or a reverb on a MONO track. The sound comes out
in stereo: the effect's left and right differ (ping-pong, reverb width). Today
the engine refuses a 2-in/2-out plugin on a mono track (`ChannelMismatch`), and
the Mix Balance window therefore picks the `-mono` twin for EQ (be038fd51).
Flow:
1. Mono track, Insert slot, the browser lists the plugin as usual. A plugin
   that widens shows a small "M>S" badge in the browser and on the slot.
2. After insert, the track's strip meters show two bars (post-insert,
   post-fader); the pan knob behaves as on a stereo track (balance).
3. A chain is a sequence: inserts before the widening one run mono, the
   widening one takes mono in and gives stereo out, every later insert, the
   sends taken after it, the fader and the output run stereo.
4. Removing or bypassing the widening insert makes the track mono again at
   once (bypass keeps the width: see section 12 question 2).

Rule of the chain (the one decision everything else follows). A chain carries a
running width `w`, starting at the track's channels (1 or 2). For each insert
in order:
- plugin accepts `w` (native `w`/`w`, or mono run as `w` replicas, which exists
  today): the width stays `w`;
- `w == 1` and the plugin widens (`widen`, section 3): the width becomes 2 and
  stays 2 to the end of the chain;
- anything else is refused for that insert: `ChannelMismatch`, as today.
A mono plugin AFTER a widening one is therefore not an error: at `w == 2` it
runs as two replicas, one per side (the host does this today for a stereo
track). A widening plugin met at `w == 2` (second reverb) is refused for v1
(default, question 3): it would need a sum-to-mono rule the owner did not ask
for. A stereo track never widens (width already 2).

Out of scope: mono-in/stereo-out on instrument tracks, surround, widening on
buses and the master (already stereo), `-mono` twins for non-time-based
plugins (the Mix Balance rule stays), changing recorded or clip channel counts
(a mono track still records and plays a mono clip; only the chain widens).
Acceptance:
- a mono track with an `AS Echo` insert renders a stereo signal whose L and R
  differ when the plugin is ping-pong, and a plugin-less mono track is
  unchanged bit for bit (golden);
- insert order test: `[mono EQ, AS Reverb, mono compressor]` on a mono track
  runs 1,1->2,2 and its output equals the same chain built by hand in the test;
- the same session offline-bounced and played live give equal frames.

## 2. Design  (visual-designer)
Small: the "M>S" badge (a 2-glyph tag, our own drawing, no brand) on the
browser row and the insert slot, and the second meter bar on a widened mono
strip. No faceplate change to any plugin.
Deliverables / paths: docs/design note in `docs/design/` only if the ui-engineer
asks; no assets.
Acceptance: badge readable at the mixer's smallest strip width (checked by the
ui test of section 7, no screenshot committed).

## 3. Contracts and integrations  (architect + owner engineer)

Decision 1: where the width changes. At the first insert that widens, inside
the one host process of the chain (ADR-0012 section 2: one host per insert
chain). The engine side sees one `InsertChain` node whose input has
`channels` planes (the track's, 1) and whose output has `out_channels` planes
(2). Reason: splitting the chain into two nodes at the widening insert would
double the host processes, the IPC latency (one extra IPC block per split, PDC
figure grows) and the hosts' restart bookkeeping (make-before-break, section
Amendment 2026-11-29), for no gain; the host already runs inserts in series.

Decision 2: how a plugin declares it. No new probe is needed for a plugin that
really is mono-in/stereo-out: `PluginInfo.inputs == 1 && outputs == 2` (the
scan already fills both from LV2 ports and VST3 buses; `plugin_scanner*.cpp`,
`contracts/api/include/sonora/api/messages.h` `PluginInfo`). That is a widening
plugin. For OUR native 2-in/2-out time-based plugins (delay, echo, reverb
families) the descriptor.json gains one hint, `"widen": true` (parsed in
`engine/control/src/descriptor_hints.cpp` next to the `layout` and meter
hints; absent = false, an unknown value = false, never a refusal); the host
then negotiates the plugin at 2 channels and the engine writes one input
plane, the host duplicates it into both inputs (dual mono). Reason: one DSP
build per plugin; no `-reverb-mono` twin to ship and keep in step; for a
reverb the dual-mono feed is what a true 1-in/2-out build does. Third-party
2/2 plugins are NOT widened by guess: only the declared ones (the scan cannot
know that a 2/2 plugin is safe to feed dual mono and the owner asked only for
time-based ones). `PluginInfo` gains `bool widen` (true for 1/2 ports or the
hint); the scan reports it, the browser shows the badge. The scan "probe" is
the catalogue read plus a host `describe` (already exists): the host verifies
the arrangement at spawn, and a disagreement with the catalogue is a spawn
refusal (`ChannelMismatch`, loud at insert time, chain unbound = track passes
through at width 1), never a silent degrade while recording.

Decision 3: plan node rule.
- `PlanNode` (InsertChain) gains `out_channels` (uint16_t, 0 = same as
  `channels`; 1..2). `PlanTrack` gains `chain_out_channels` = the width after
  the last insert (the final `w`), which `TrackFader`, sends and output read.
  `plan_builder.cpp` computes `w` per chain over the model's inserts using the
  catalogue `PluginInfo` (control thread only; the audio thread reads the
  figures).
- `TrackFader` for a track with `chain_out_channels == 2` uses the stereo
  fader/balance path (the one a stereo track uses). Sends tapped AFTER the
  chain read stereo; a send tapped before the chain stays mono. `AuxSum` is
  already stereo; no change.
- Runner: `plugin_chain_runner.h` today copies side 0 into side 1 for a mono
  chain; with `out_channels == 2` it writes both sides from the host. Its
  "channels outside 1..2: silence, counted" guard also checks `out_channels`.
  Scratch buffers are already stereo planes; nothing is allocated, nothing new
  is sized at run time.
- PDC (ADR-0012 7.3): unchanged. `L(n)` is per node, independent of width;
  delay lines are already 2 channels x 16 384 frames, so a mono source edge
  into a delayed node stays valid. Test the alignment of a widened track
  against a stereo track with a latency-reporting plugin.
- Sidechain (ADR-0058 item 2/4): the key's channel count is the WIDTH AT THE
  KEYED INSERT (not the chain's input width): `key_channels = w at that
  insert`. A stereo key onto a mono-width insert keeps ADR-0058's "each side
  x 0.5" rule; a mono key onto a width-2 insert is duplicated to both sides.
  The host region still carries one `key_channels` per chain (one keyed insert
  per chain, unchanged). Amend ADR-0058 item 4 by reference in the new ADR.
- Bounce / offline render / render-in-place: they run the same plan and
  `Session::process` path (assumption, section 12 unverified), so they widen
  for free; the output stem/clip of a widening mono track has 2 channels.
  Render-in-place creates a STEREO clip and the target track becomes stereo
  (`Track.channels = 2`) in the same Compound, one undo step. If a render path
  turns out to have its own channel logic, the slice fixes it and a parity
  test (live vs offline) is its acceptance.

Decision 4: wire and format.
- Plugin host region (`contracts/plugin/include/sonora/plugin/protocol.h`):
  `ChannelHeader.channels` is today one count for in and out planes
  ("channels in and out of the chain, a key included"). It gains
  `out_channels` (taken from `reserved0` is NOT allowed: layout_version bumps)
  and `Load` gains `out_channels` (0 = same). `plane_bytes`/`region_size`
  size the input planes `channels + key_channels` and the output planes
  `out_channels`; the existing `make_layout` generalises, with the old call a
  special case. `kLayoutVersion` + 1 (the supervisor already refuses a host of
  another layout at start-up: a loud failure, as wanted).
- Engine API (`contracts/api`): `TrackState` gains `out_channels` (so the UI
  shows two meters and the correct fader type without guessing) and
  `PluginInfo` gains `widen`. `kProtocolVersion` + 1; an older UI ignores the
  unknown fields (additive, appended). Proposed: protocol 122 (current main
  is 121); coordinator reserves.
- Session format: NO change. Nothing widening is stored: `Track.channels`
  stays 1, `Insert` stays `PluginRef` + state. The width is derived from the
  catalogue at plan time. A session opened where the plugin is missing leaves
  the chain unbound: the track plays mono through and is flagged "missing", as
  every missing plugin today. A plugin updated from 2/2 to 1/2 changes width on
  the next plan, still one rule. Proposed ADR: ADR-0367 (current last is 0366),
  title "Inserts that widen a mono track"; coordinator reserves.
- Fake implementation: `FakeEngine` (contracts/api/testing) reports
  `out_channels` from the same width rule over a fake catalogue; a contract
  test of the rule (table of chains -> widths) lives in the contract PR so the
  UI and the engine share one truth. The widths table is a pure function
  `chain_width(track_channels, vector<{in,out,widen}>) -> {widths or refusal
  index}` in `contracts/api` (header-only, no allocation beyond its result;
  control-thread use only).
Deliverables / paths: `brain/decisions/ADR-0367-mono-track-widening-inserts.md`
(+ INDEX line; amendment pointers in ADR-0012 7.1 and ADR-0058 item 4),
`contracts/api/include/sonora/api/chain_width.h`, `messages.h` fields,
`contracts/plugin/include/sonora/plugin/protocol.h`, `fake_engine.h`,
`contracts/api/tests` contract test.
Reserved numbers (ADR, protocol, format): ADR 0367 (proposed), api protocol
122 (proposed), plugin layout_version next (proposed, the slice reads the
current value), session format none.
Acceptance: contract PR builds; the width-table test passes; wire round-trip
of `TrackState.out_channels` and `PluginInfo.widen`; layout test for
`region_size` with in != out.

## 4. DAW core  (rt-engineer)
- `engine/control/src/plan_builder.cpp` (+ `plan_builder_convert.cpp` if it
  grows): width pass per chain via `chain_width`, fill `out_channels`,
  `chain_out_channels`, `key_channels` as in section 3. File is a split
  candidate; do not push it past ~500 lines (put the pass in a new
  `plan_builder_width.cpp`).
- `engine/core`: `playback_plan.h` fields; `plugin_chain_runner.h/.cpp`
  writes `out_channels` planes; `TrackFader` stereo path for a widened track;
  post-chain send tap. Callback allocates nothing (fields are plain integers,
  planes already stereo), takes no lock, makes no IO, throws nothing.
- `engine/control` `PluginHosting`: passes `out_channels` and
  `key_channels = w at keyed insert` to the host `Load`; a chain restart
  rule: toggling the widening state of a chain (add/remove the widening
  insert, change which one is first) restarts the chain make-before-break (the
  region layout differs), reorder that keeps the width is a plan swap.
- `engine/plugin_client`: slot Layout with in != out; `shape_faults` counts a
  mismatch; `max_chain_channels` (4 today) already covers 1+2+key.
- Offline render and render-in-place: confirm they use the plan path; fix
  parity if not (section 3).
Deliverables / paths: as listed.
Acceptance: RTSan clean on the process path of a widened chain; a test builds
the plan for the section 1 examples and checks node channels; no allocation in
the audio call graph (existing no-alloc test extended to a widened plan).

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)
- `plugins/host` (`vst3_host.cpp` `negotiate`, `lv2_host.cpp` `init`, `chain.*`):
  per-insert width walk: negotiate the plugin's own in/out; widening at
  `w == 1` = request 2 channels (or its 1/2 ports) and duplicate the input
  plane into both input channels (host side copy into pre-sized buffers made
  at start, as the existing replica path); later inserts negotiate at 2 with
  replicas for mono-only plugins (exists). Refusal ChannelMismatch if the
  widening plugin appears at `w == 2`.
- `plugins/native/{delay,reverb,echo...}`: set `"widen": true` in their
  descriptor.json; no DSP change (the plugin sees stereo in, which it already
  handles). CPU class (ADR-0011) unchanged: dual-mono input costs one copy.
  The list of widening plugins is the time-based family only: delay, echo,
  reverb (and reverb-like, e.g. chorus/phaser/imager are NOT included; default
  question 4).
- Scan: `plugin_scanner*.cpp` reports `widen` from ports; `descriptor_hints.cpp`
  parses the hint (unknown value = false).
Deliverables / paths: as listed.
Acceptance: host test with a 2/2 widen plugin and a real 1/2 test LV2 on a mono
chain; ChannelMismatch at the second widening insert; SONORA_DSP_QUICK suites
of touched native plugins unchanged and under 60 s.

## 6. UI  (ui-engineer)
Bound to `TrackState.out_channels` and `PluginInfo.widen`: second meter bar and
stereo pan/balance control for a widened mono track; "M>S" badge in the plugin
browser and the insert slot; a tooltip "this plugin makes this mono track
stereo". Mix Balance is untouched (it keeps the `-mono` EQ twin; none of its
plugins widen). Repaint only on change (ADR-0365).
Deliverables / paths: `ui/qt` mixer strip and browser, `ui/mix_balance` none.
Acceptance: ui test with the fake engine: a mono strip with a widening insert
shows two meters and the badge; removing it returns to one.

## 7. Tests  (tester)
- contract: width table (mono: [], [eq1/1], [reverb 1/2], [eq, reverb, comp],
  [reverb, reverb] refused at 2nd; stereo track never widens), wire round-trip.
- engine/control: plan builder fields for each chain above; key_channels rule.
- engine/core: process with a fake runner: widened chain feeds the stereo
  fader; mono track without widen is bit-identical to before (golden).
- plugins/host: negotiation/dual-mono feed, replicas after widening.
- live vs offline bounce parity and render-in-place stereo-clip test.
- PDC: widened track aligned with a stereo track with latency.
- ctest labels per module (ADR-0007 section 7); new targets named per CI rules.
Acceptance: all above pass through `tools/micro-build.sh`; `tools/local-ci.sh
--dry-run` output pasted in the PR.

## 8. QA  (tester)
1. Mono vocal, AS Echo ping-pong: hear L/R differ, meters 2 bars.
2. Chain EQ -> reverb -> compressor: hear order, widths 1,1>2,2.
3. Remove reverb: back to one meter, same level (pan law check).
4. Sidechain compressor after a reverb keyed from a bus.
5. Bounce the track and render-in-place: stereo file, same sound as live.
6. Open a session without the plugin: mono pass-through, flagged.
7. Record a take while the widening insert is live: no xruns, take intact.

## 9. Quality checks
- RTSan on `Session::process` path with a widened plan; TSan on the host
  region with in != out layout; ASan on the host.
- rt-safety-auditor: widths are plain integers computed on the control
  thread; no resize on the audio thread.
- code-reviewer: width rule single source (`chain_width`); no second copy in
  UI or host; files under ~500 lines (plan_builder split).
- Docs: ADR-0367, pointers in ADR-0012 7.1 / ADR-0058 item 4,
  `docs/design/mix-balance-window.md` untouched (note only), user manual line.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`; area context files for engine and plugins.

## 11. Dependencies and order
Contract PR first (small, merged alone), then the slices in parallel on
sub-branches, one integrator, ONE feature PR (engine + host + scan + natives +
UI + tests + docs together). Not one PR per slice: the user-visible path must
work end to end.
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| A contract + ADR + fake + width table | rt-engineer | M | high | opus | feat/widen-contract | main | contracts/api, contracts/plugin, brain |
| B plan builder, runner, fader | rt-engineer | L | high | opus | feat/widen-engine | A | engine/control, engine/core, engine/plugin_client |
| C host negotiation, dual-mono feed | plugin-engineer | L | high | opus | feat/widen-host | A | plugins/host |
| D scan + hint + native flags | dsp-engineer | M | med | sonnet | feat/widen-scan | A | engine/control descriptor_hints, plugin_scanner, plugins/native/*/descriptor.json |
| E UI badge, meters, pan | ui-engineer | M | med | sonnet | feat/widen-ui | A | ui/qt |
| F tests: parity, PDC, golden, QA | tester | M | med | sonnet | feat/widen-tests | B,C | tests dirs |
Integrator: `integrator` (merges B..F into feat/widen-mono-stereo).
Single PR title: Mono tracks: a widening insert (echo, delay, reverb) makes the track stereo (ADR-0367)
Reviews at the author's tier, never below sonnet; the author never reviews.

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| 1. Which plugins widen? | Declared only: real 1/2 ports, or descriptor `"widen": true` on our delay, echo, reverb family. No guessing for third parties. |
| 2. Bypassed or empty widening insert: does the track stay stereo? | Bypassed insert keeps the width (the strip does not change shape under the user, the fader and meters stay stable); the dry signal is duplicated to both sides. Removed insert returns to mono. |
| 3. Second widening insert in one chain, at width 2? | Refused (ChannelMismatch) in v1; a mid sum rule is a follow-up if the owner wants it. |
| 4. Chorus, phaser, imager, tape (also stereo-spreading)? | Not in v1; one-line hint change each if the owner adds them. |
| 5. Pan on a widened mono track | Stereo balance of the stereo fader path, no extra control; revisit with a "pan law" ADR if the owner wants dual pan. |
| 6. Render-in-place of a widened mono track | Result clip stereo, track becomes stereo, one undo step. |
| 7. Stem export of a widened mono track | Stereo file (chain output width), documented in the manual. |
| 8. Key bus onto a keyed insert after widening | key width = width at that insert (section 3). |
Unverified (assumptions, with the measurement that settles each):
- offline bounce and render-in-place go through the same plan and
  `Session::process` as playback: the rt-engineer greps the render code; if
  false, parity test and fix in slice B.
- the `TrackFader` stereo path gives acceptable balance for a once-mono track
  (no audible level step vs the mono path at centre): measure the centre gain
  of both paths with a test tone; ask the researcher if it differs.
- the host's dual-mono input costs one copy per block: check the host's block
  time with the widening reverb at 64 frames vs the same plugin on a stereo
  track (no measurable difference expected; researcher to confirm on real
  PipeWire).
- LV2/VST3 plugins whose arrangement is 1/2 negotiate as declared in the real
  hosts: the host test uses one real 1/2 plugin of each format.

## 13. Done =
- [ ] contract PR merged
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
