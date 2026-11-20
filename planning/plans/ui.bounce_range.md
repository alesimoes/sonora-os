# Plan: ui.bounce_range - bounce only the selected range

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-11-20
Owner request (2026-11-20): "bounce only the selected piece" (the range chosen
with the Selector in the Edit window; Space already plays just it).

## 1. Goal and user experience  (architect)
Found on main: `api::BounceOptions` already carries `start`/`end` ([start,
end) timeline frames, end 0 = end of the last region), and
`bounce_offline` / `RealTimeBounce::start` already honour them (`range_of`,
bounce.cpp:241; the BWF `time_reference` is the start). Stems and sources
(ADR-0263) go through the same options. The gap is the UI (BounceWindow.qml
fixes `rangeLabel: "whole session"`, always sends start=0 end=0) and two
engine behaviours: pre-roll (plug-in warm-up) and tails.
Flow: File > Bounce Mix (with or without a selection) opens the dialog.
RANGE block, one choice:
- "Whole session" (start 0, end of the last region).
- "Selection  <S> - <E>" (the Edit selection, same source as play_range_ in
  main.cpp:804; greyed with "No selection" when empty).
- "Loop range  <S> - <E>" (greyed when no loop range is set).
- "Custom": two time fields, Start and End, in the session's time format
  (Bars|Beats, Min:Secs, Timecode, Samples); invalid text keeps OK disabled.
Default: Selection when a non-empty selection exists, else Whole session.
Title line reads "Bounce Mix - <range label>".
Under the choice: "Let effect tails ring out after the end" (default on) with
a length field (default 3 s), and "Warm-up before the start" (default 2 s,
0 allowed). One sentence explains both: the file holds only the range plus the
tail; the engine plays the warm-up first and discards it.
"File length 0:12.4" shows what will be written.
File name: "<session> Bounce <S>-<E>", S/E file-safe ("00m12s300-00m24s800",
never the colon form), unless the owner typed a name; stems: "<track> <S>-<E>".
Whole session keeps the old name.
Refusals, shown in the dialog before OK and again as the engine reason:
- empty range (end <= start): "There is nothing to bounce: the range is
  empty." (existing engine text, kept).
- a source is missing: REFUSED naming the files, per
  `engine.missing_source_plays_silence` (PR 1049: no silent holes in a
  deliverable). Only clips that overlap the range count, so a missing file
  outside the selection does not block it. This plan consumes that check and
  does not define it; until it lands, S1 leaves the call out.
Out of scope: offline plug-in inserts (ADR-0263 section 12); tail
auto-detection by level (fixed length, default 3 s).
Acceptance: the file of a range equals the same range cut from the
whole-session bounce (section 7); the dialog shows and sends the range.

## 2. Design  (visual-designer)
N/A - the RANGE block keeps the BounceWindow.qml Overline/segment style.

## 3. Contracts and integrations  (architect + owner engineer)
Findings that decide this section:
- start/end are on the wire already: NO change for the range itself.
- Tail: the UI extends `end` by the tail; the engine needs nothing. NO
  contract change for the tail.
- Pre-roll: the real-time mode records the live master, so plug-in state
  before the start exists only if the engine rolls from `start - preroll` and
  records from `start`. Offline runs no inserts today (bounce.cpp:277,291), so
  there is no plug-in state to warm; offline pre-roll only covers automation,
  sends and the disk reader. That needs ONE additive word on `mix.bounce`:
  `preroll=<frames>` (absent = 0 = today's behaviour; frames before `start`,
  clamped at frame 0, never written to the file). An older engine refuses it by
  name (the rule already stated in api/bounce.h for the opus/ogg words); the UI
  gates on the capability "mix.bounce.range" in Hello::capabilities.
- Protocol number: none by the precedent of the additive words (no bump).
  102 and 103 belong to other plans; if the coordinator wants a bump it
  reserves one and the contract PR carries it. Asked at hand-off.
Reserved numbers: ADR-0302 (0300 pan/hscroll and 0301 missing source are
reserved in open plans on 2026-11-20; 0302 not named anywhere); protocol: none.
ADR-0302 "Bounce range, tails and warm-up" records: the range is the existing
[start,end); tail = end extended by the UI; `preroll` semantics; file naming
by range; the equality rule of section 7 (a range file is a cut of the whole
bounce within the warm-up rules: state that needs more than the warm-up, such
as a reverb that had rung for longer, differs, and that is documented).
Fake implementation and contract test: the UI's fake engine accepts and
records `preroll`; `contracts/api/tests/test_bounce_wire.cpp` round-trips
`preroll=96000`, refuses a negative or non-numeric value, and keeps the
argument of a default `BounceOptions` byte-identical (the word is left out
at 0).
Deliverables / paths: `contracts/api/include/sonora/api/bounce.h`
(`BounceOptions::preroll`, format/parse, `kCapabilityBounceRange`), ADR-0302,
`brain/INDEX.md` line, wire test, fake.
Acceptance: the wire test target passes (`ctest -L contracts`).

## 4. DAW core  (rt-engineer)
- `bounce.cpp` is 578 lines: split first, in its own commit (refactor and
  feature never share a commit): sink and `range_of` move to
  `bounce_range.cpp` + header, behaviour unchanged.
- `bounce_range.cpp`: `RangePlan{start, end, preroll}` from options and
  snapshot; clamps preroll at frame 0; end at the extent when 0; the
  empty-range reason. Both modes use it.
- Offline: the private Session starts at `start - preroll`; blocks before
  `start` are rendered and dropped; the file's first frame is `start`
  (time_reference = start as today). Progress counts only the kept part.
- Real time: `locate(start - preroll)`, roll; the MasterTap is armed when the
  transport position crosses `start` (the audio thread only compares a
  position against an atomic and flips a flag: no lock, allocation or I/O).
  Lost-frames rule and progress unchanged.
- File name: `stem_of` appends the stamp when `start != 0 || end != 0` and no
  name was given.
- Stems/sources: `each=1` and the source use the same RangePlan; each stem
  file carries the stamp.
- Missing source: after PR 1049, `bounce_check` asks its query for clips
  overlapping [start-preroll, end) and refuses naming the files.
Deliverables / paths: `engine/control/src/bounce.cpp`, `bounce_range.cpp`,
`bounce_job.cpp`, `engine/control/include/sonora/bounce.h`, `bounce_range.h`.
Acceptance: section 7 engine tests; RTSan clean on the armed-flag path.

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)
N/A - no processor changes; the warm-up only changes where rendering starts.
Plug-in tails exist only in the real-time mode today (offline refuses
inserts); the tail length option applies to both.

## 6. UI  (ui-engineer)
- `BounceWindow.qml`: RANGE block of section 1; `rangeLabel` becomes a
  property fed by the model.
- `ui/qt/src/bounce_model.*`: new members `rangeKind`, `customStart/End`
  (text parsed in the session time format), `tailEnabled`, `tailSeconds`,
  `prerollSeconds`; builds start/end (tail added to end), preroll frames and
  the file-length text. Selection and loop come in as `std::function`s (like
  setPlayRange, main.cpp:804: `session.controller().selection()`, and the
  transport model's loop); no globals. Time parsing reuses the existing
  TransportModel time-format code. Split to `bounce_range_model.*` if a file
  passes ~500 lines.
- The default is chosen when the dialog opens.
- Warm-up row hidden and preroll not sent when the engine lacks
  "mix.bounce.range"; start/end/tail still work.
Deliverables / paths: `ui/qt/qml/BounceWindow.qml`, `ui/qt/src/bounce_model.*`,
`main.cpp` (one setter).
Acceptance: QML scene test shows the choices, the S-E times and the default;
the argument sent carries the right start/end/preroll.

## 7. Tests  (tester)
- contracts: wire round trip (section 3).
- engine `engine/control/tests/test_bounce_range.cpp` (label control):
  1. Equality, offline: whole-session bounce versus [a,b): the range file is
     frames [a,b) of the whole file, sample-exact, on two tracks with
     volume/pan automation, a send and a bus; preroll 0 and 2 s give the same
     bytes (offline has no inserts).
  2. Real time (stub backend): range file equals the whole real-time file cut
     to [a,b) within the warm-up rules: with an insert present the first
     block after the warm-up is within -90 dBFS; with preroll 0 the test
     asserts the first blocks differ (documents why the default is 2 s).
  3. Tail: end + 3 s holds the ring-out frames; length = range + tail.
  4. Refusals: empty range; end before start; preroll before frame 0 clamps;
     a missing source overlapping the range refuses and names it, one outside
     does not (after PR 1049).
  5. Stems with a range: each file has the range length and the stamp.
  6. File-name stamp, file-safe.
- UI `ui/qt/tests/test_bounce_window.cpp` and `test_bounce_range_model.cpp`:
  default with and without a selection, Loop greyed with none, Custom parsed
  in each time format, invalid text disables OK, argument text.
- Labels: control, ui, contracts (ADR-0007); no wall-clock waits.
- local-ci contexts: engine, ui, contracts (implementer pastes
  `tools/local-ci.sh --dry-run`).
Acceptance: `tools/micro-build.sh` passes these targets.

## 8. QA  (tester)
Select 10 s in Edit, open Bounce: default Selection; bounce; the file has the
right length and starts at the selection. Same with the loop range; Custom in
Samples and Timecode; real-time bounce of a selection with a compressor and a
reverb: no click at the start, the tail rings out; stems of the selection;
empty selection falls back to Whole session; cancel removes the file.
Screenshots are not committed.

## 9. Quality checks
RTSan on the armed-flag path and the real-time bounce; ASan on the engine
tests; no file past ~500 lines (bounce.cpp is split); review focus: nothing
locks or allocates on the audio thread, the [start,end) off-by-one, preroll
clamping, the name stamp. Docs: ADR-0302, `brain/INDEX.md`, the Bounce help.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`; small functions, injected selection/loop providers.

## 11. Dependencies and order
Order: (A) contract PR first, small; (B) one feature PR (engine + UI + tests).
`engine.missing_source_plays_silence` (PR 1049) is independent: B works
without its refusal and adds the call when it lands.
| Slice | Agent | Difficulty (S/M/L) | Risk (low/med/high) | Tier (haiku/sonnet/opus) | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| S0 contract: preroll word, capability, ADR-0302, fake, wire test (own PR) | rt-engineer | S | high | opus | feat/bounce-range-contract | main | api/bounce.h, ADR, INDEX, test_bounce_wire.cpp, fake |
| S1 split bounce.cpp, RangePlan, preroll offline + real time, name stamp | rt-engineer | M | high | opus | feat/bounce-range-engine | S0 branch | engine/control/src/bounce*.cpp, bounce.h |
| S2 RANGE UI, bounce model, time parsing, QML scene test | ui-engineer | M | med | sonnet | feat/bounce-range-ui | S0 branch | BounceWindow.qml, bounce_model.*, main.cpp, ui tests |
| S3 engine tests (equality, tail, refusals, stems) and QA | tester | M | med | sonnet | feat/bounce-range-tests | S1 | engine/control/tests/test_bounce_range.cpp |
Integrator: the lead names one; S1, S2, S3 merge into feat/bounce-range, the
single PR after S0 is on main.
Single PR title: "ui+engine: Bounce Mix of a range - Selection, Loop, Custom, tail and warm-up"

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Default range | Selection when non-empty, else Whole session |
| Tail default and length | on, 3 s |
| Warm-up default | 2 s, 0 allowed, clamped at frame 0 |
| Offline warm-up with no inserts | rendered and discarded (cheap), result unchanged; ready for offline inserts |
| Is the real-time tap exact at `start`? | Assumption, unverified: the tap starts at the first block at or after `start` and the worker trims to the frame; the researcher measures the stub-backend offset (test 2) |
| Is 2 s enough for a long reverb to match the whole bounce? | Assumption: it settles compressors, not a long reverb; measure with a 4 s reverb in test 2; the owner can raise the field |
| Protocol bump for `preroll` | None (additive word + capability); coordinator may reserve one |
| Missing source | Refuse naming files, only clips overlapping the range, after PR 1049 |
| Name stamp | " <S>-<E>" in 00m00s000 form; whole session unchanged |

## 13. Done =
- [ ] contract PR merged
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
