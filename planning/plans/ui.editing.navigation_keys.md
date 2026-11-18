# Plan: ui.editing.navigation_keys - recall a memory location from the keypad; Tab / Ctrl+Tab to the next / previous clip boundary

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect, 2026-11-18
Every section is filled or says `N/A - <reason>`.

Checked on origin/main (17ce6b0b6) on 2026-11-18, both still missing:
- Recall by number: no command (`marker.add` and `window.memory_locations`
  only, `contracts/api/include/sonora/command.h`), no chord-sequence support in
  `ui/keymap` (`KeyMap::resolve` takes one `KeyChord`), no binding in
  `keymaps/protools.json` or `logic.json`. `window.config_recall` is Window >
  Configuration, a different feature. `EditController::recall_marker(Id, why)`
  exists (ui.editing.markers, done) and the Memory Locations window already
  numbers its rows (`row.modelData.number`), so the recall itself is in place.
- Tab / Ctrl+Tab: no binding for `tab` in either profile, no clip-edge search
  anywhere (the only `next_boundary` is the launch quantiser in
  `common/launch`, unrelated). Qt already decodes `Key_Tab` and `Key_Backtab`
  (`ui/qt/src/qt_keys.cpp`).

Left out: "Tab with Tab to Transients on". It needs a transient-detection spec
(what is detected, sensitivity, where it runs, cost) before any code; it stays
an open BACKLOG part. The BACKLOG line that names both halves is therefore
split by the coordinator when this lands: the clip-boundary half is done, the
transients half stays open. Nothing here edits the BACKLOG.

## 1. Goal and user experience  (architect)
1. Memory location by number. In Transport keypad mode the user presses
   keypad `.`, then the location's number on the keypad, then `.` again
   (Pro Tools' recall). The number is the row in the Memory Locations window's
   "#" column. While the sequence is open the status line shows `Recall: 12_`;
   the second `.` recalls exactly as a click on the row does (insertion point
   or range, view paged, zoom/track toggles applied, playhead located). A
   number that does not exist is refused in the status line ("No memory
   location 12"), never silent. Escape cancels; any other key cancels the
   sequence, says so, and is then handled as an ordinary key.
2. Tab / Ctrl+Tab. Tab moves the edit cursor (insertion point, collapsing a
   range) to the next clip start or end, Ctrl+Tab to the previous one, on the
   selected tracks (all tracks when none is selected), looking at their main
   playlist; the view pages to it. "Next" starts from the end of a selected
   range, "previous" from its start. At the last boundary the key does not
   move and the status line says "No further clip boundary". Both are on the
   Edit menu, so a profile with no key for them still reaches them.
3. Keymaps stay swappable: the commands and the sequence grammar live in the
   schema; `protools.json` binds them, `logic.json` binds none (Logic's keys
   unconfirmed; the commands stay in its menu).

Out of scope: Tab to Transients; stable memory-location numbers independent of
list order (needs a `Marker` field and a format change, already an open part of
ui.editing.markers); Logic bindings; recall by the main-row digits; Shift+Tab
(extends a selection in Pro Tools; separate item).
Acceptance: the section 7 tests pass; the section 8 scenarios work with
`--fake-engine`.

## 2. Design  (visual-designer)
N/A - no new window or faceplate. The only visible change is one status-line
text (`Recall: 12_`) in the existing status area and two Edit menu rows.

## 3. Contracts and integrations  (architect + ui-engineer)
New command ids in `command.h` (Interface domain like `marker.add`):
- `marker.recall` (takes_argument; the argument is the location number as
  decimal text, 1-based)
- `edit.cursor_next_clip_boundary`, `edit.cursor_prev_clip_boundary`

Key map schema (documented in `keymaps/README.md`, decided in ADR-0295):
- A binding key may be a chord sequence: chords separated by one space, e.g.
  `"numpad_period <digits> numpad_period"`. `<digits>` is the one placeholder:
  one or more of `numpad_0`..`numpad_9`, captured as decimal text and handed to
  the command as `argument` (the binding gives no `argument` of its own; a
  command without `takes_argument` is a load error, as today).
- A sequence of two or more fixed chords, with no placeholder, is allowed.
- Load errors, loud as today (file, line, key, reason): a single-chord binding
  that is also the first chord of a sequence; two identical sequences;
  `<digits>` twice, first, or last (it needs a terminator chord).
- Unchanged: single-chord keys and `KeyMap::resolve(KeyChord)`.
- Neutral API in `ui/keymap/include/sonora/key_sequence.h`: a
  `SequenceMatcher` with `feed(chord)` returning `NotStarted | Pending |
  Matched | Cancelled` (plus the matched binding and captured argument),
  `cancel()`, `pending_text()`. No clock, no Qt type; the router owns one and
  feeds it before `resolve`.

No wire or protocol change: Interface-domain commands do not cross the engine
wire. Assumption: confirm in `contracts/api/tests/test_wire.cpp` (the interface
id list is asserted near line 689); add the ids there if it lists them; if a
protocol bump turns out to be implied, stop and report to the architect.
Fake implementation: the router's local dispatcher with a fake edit-controller
callback (existing pattern in `ui/qt/tests`); no engine fake.
Reserved numbers (ADR, protocol, format): ADR-0295 (highest on origin/main is
0294; no open PR file names a higher one; the coordinator confirms at launch).
Protocol: none. Format: none.
Deliverables / paths: `contracts/api/include/sonora/command.h`,
`contracts/api/tests/test_wire.cpp` (only if it lists ids),
`brain/decisions/ADR-0295-key-sequences-and-clip-boundary-navigation.md`,
the `brain/INDEX.md` line, `keymaps/README.md` schema section. The ADR records
the alternatives rejected: a `sequence` member holding an array of chords
(more JSON, same meaning); a modal "recall mode" key (needs a mode indicator
and is not the workflow); a timeout to end a sequence (wall clock in the input
path, flaky tests, Pro Tools has none); stored numbers on `Marker` now (a
format change the workflow does not need).
Acceptance: `git grep marker.recall contracts` finds it; the contract test
passes in the micro build (`tools/micro-build.sh`); the ADR holds the grammar
and the rejected list.

## 4. DAW core  (rt-engineer)
N/A - UI process only. Nothing in `engine/` or the audio thread changes; recall
reuses `transport.locate` through the existing locator.

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)
N/A - no plugin or host change.

## 6. UI  (ui-engineer)
Slice U1, key sequences and router:
- `ui/keymap/src/key_sequence.cpp` and `include/sonora/key_sequence.h` (new;
  `keymap.cpp` is already past 500 lines, so it only calls the parser from its
  load path).
- `ui/qt/src/key_router.cpp`: feed the matcher before `resolve`. Matched
  invokes the command with the captured argument. Pending is a handled key (the
  digits do not fall through to their Transport meaning) and publishes
  `pending_text()`. Cancelled reports and, unless it was Escape, routes the key
  again as an ordinary chord. The TUI (`ui/tui`) uses the same router and gets
  sequences too.
- Status line: the pending text and the refusals go through the router's
  existing message path.

Slice U2, navigation commands:
- `ui/qt/src/clip_edges.h/.cpp` (new): pure functions `clip_edge_after` and
  `clip_edge_before` over the main playlists of given tracks, strict
  inequality, returning `std::optional<Frames>`; no Qt type.
- `ui/qt/src/edit_navigation.h/.cpp` (new, because `edit_controller.h` is
  large): `go_next_clip_boundary()`, `go_prev_clip_boundary()` (selected
  tracks, set the insertion point as `recall_marker` does, page the view, call
  the locator) and `recall_marker_number(int, why)`, which maps a number to the
  Memory Locations "#" order through one shared helper so the window and the key
  never disagree. `EditController` delegates.
- Local dispatcher: the three ids. `ui/qt/qml/Main.qml`: Edit menu rows Next /
  Previous Clip Boundary (list near `editMemoryLocations`). Recall has no menu
  row (it needs a number; the window recalls by click).

Slice U3, bindings and docs:
- `keymaps/protools.json`: `"numpad_period <digits> numpad_period"` ->
  `marker.recall`; `tab` -> `edit.cursor_next_clip_boundary`; `ctrl+tab` ->
  `edit.cursor_prev_clip_boundary`; all `"verified": false` until checked
  against Avid's guide. `logic.json` unchanged. `keymaps/default.json` and the
  compiled-in default follow only if they carry edit keys (test_keymap asserts
  they agree).
- `keymaps/README.md` bindings paragraph: replace "a chord sequence this schema
  cannot spell" for recall; the Period + number + `*` configuration-store keys
  stay unbound and the text says why (a separate item, and `*` is Record Toggle
  in Transport mode). `brain/research/protools-logic-key-bindings.md` section 4
  item 2 marked done; the parity audit row 15 and edit-window line updated.
Acceptance: `ctest -L ui` targets the diff reaches pass in the micro build;
the section 8 scenarios work.

## 7. Tests  (tester)
One new file per behaviour area; `ui/keymap/tests/test_keymap.cpp` is past 1000
lines and gets nothing appended:
- `ui/keymap/tests/test_key_sequences.cpp` (label ui): the grammar loads; every
  load error of section 3 reports file, line, key and reason and applies
  nothing; matcher: `. 1 2 .` gives argument "12"; `.` then `x` cancels and
  returns x; Escape cancels and is swallowed; digits outside a sequence are
  not captured; "007" is captured as written.
- `ui/qt/tests/test_clip_edges.cpp`: edges after/before over several tracks,
  strictness at an edge, range start/end rule, empty playlist, first and last
  boundary give nullopt, overlapping and abutting clips.
- `ui/qt/tests/test_navigation_keys.cpp`: through the real `KeyRouter` with the
  real `protools.json`: Tab moves and pages; the message at the last boundary;
  `. 2 .` recalls the second row like a window click; `. 9 .` with three
  locations is refused with the message; the pending text appears and clears.
  No sleeps or timers: every wait is on router state.
- The keymap test that checks `protools.json` against the research document is
  updated with the three bindings; `contracts/api/tests` as in section 3.
Local-ci contexts: `sonora-ui`, and the contracts context for the contract PR;
`tools/local-ci.sh --dry-run` output goes in each PR body.
Acceptance: `tools/build-slot.sh --detach tools/micro-build.sh --image ui --no-rtsan`,
then `tools/build-wait.sh`; paste the ctest summary.

## 8. QA  (tester)
Run `sonora-ui --fake-engine` with a session of three clips on two tracks and
three markers:
1. Tab walks every clip start and end left to right, then reports "No further
   clip boundary"; Ctrl+Tab walks back. With a range selected, Tab leaves from
   its end.
2. Keypad `. 2 .` recalls the second row of the Memory Locations window;
   `. 7 .` is refused with text; `. 1` then Escape cancels; `. 1` then `x`
   cancels and `x` acts as itself.
3. Load `logic.json`: Next / Previous Clip Boundary still work from the Edit
   menu.
4. Typing in a text field (the marker name dialog) is not captured by Tab or
   the matcher.
Screenshots are not committed.

## 9. Quality checks
- Sanitizers and RT audit: N/A for the RT path (UI process only); the nightly
  runs the sanitizers.
- Performance: one sort of the selected playlists' edges per key press on the
  UI thread; fine at 100+ tracks; no cache.
- Files: `key_sequence.cpp`, `clip_edges.cpp`, `edit_navigation.*` are new;
  `keymap.cpp` and `edit_controller.h` only gain calls; nothing past ~500 lines.
- Code-review focus: the router change (no key lost or doubled when a sequence
  is cancelled), load errors apply nothing, prefix-conflict detection.
- Docs: ADR-0295, `keymaps/README.md`, one line in `.claude/context/ui.md`.
- Unverified, hand to the researcher: (a) that Qt delivers Tab and Ctrl+Tab to
  the window key handler before QML focus traversal takes them (measure: an
  offscreen key event with a focusable item in the chain; if consumed, the
  shell installs the handler as a window event filter); (b) Avid's own guide
  wording for Tab / Ctrl+Tab and for recall, so the three bindings can drop
  `"verified": false`.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`; `.claude/context/ui.md` traps. Faceplate rules: N/A.

## 11. Dependencies and order
Two PRs, one context each: the contract PR (S1) merges first, then one UI
feature PR (U1, U2, U3 on a feature branch).
| Slice | Agent | Difficulty (S/M/L) | Risk (low/med/high) | Tier (haiku/sonnet/opus) | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| S1 contract + ADR-0295 | architect + ui-engineer | S | high (contracts) | opus | its own PR | origin/main | `contracts/api/include/sonora/command.h`, `contracts/api/tests/test_wire.cpp`, ADR, `brain/INDEX.md`, `keymaps/README.md` schema |
| U1 sequences + router | ui-engineer | M | med | sonnet | `sub/navkeys/sequences` | S1 branch | `ui/keymap/**/key_sequence*`, `ui/keymap/src/keymap.cpp` (call only), `ui/qt/src/key_router.cpp`, tests |
| U2 navigation | ui-engineer | M | med | sonnet | `sub/navkeys/navigation` | S1 branch | `ui/qt/src/clip_edges.*`, `edit_navigation.*`, `edit_controller.*` (delegate), `Main.qml` menu rows, tests |
| U3 bindings and docs | ui-engineer | S | low | haiku | `sub/navkeys/bindings` | U1 and U2 | `keymaps/protools.json`, `keymaps/README.md`, research note, audit note |
| T tests and QA | tester (not the slice author) | M | low | sonnet | each slice's branch | the slice | section 7 files |

U1 and U2 touch disjoint files and run in parallel; U3 starts when both are on
the feature branch.
Integrator: ui-engineer (the U1 author) merges U1-U3 into `feature/navkeys`.
Single PR title: `ui.editing: keypad memory-location recall and Tab / Ctrl+Tab clip-boundary navigation (Tab to Transients stays open)`.
The contract PR: `contract: marker.recall and clip-boundary commands, key sequences in the key map (ADR-0295)`.

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| What is "the number" of a location? | Its row in the Memory Locations window (list order). Stable numbers need a `Marker` field and a format change: a separate item. The ADR says adding a location can renumber later ones. |
| Sequence timeout? | None. Escape or any other key ends it; the status line shows it is open. |
| Which tracks does Tab look at? | Selected tracks, all tracks when none is selected; main playlist only. |
| Tab at the last boundary? | Stay, and say "No further clip boundary". |
| Do clip edges include fades or comp lanes? | No; clip start and end of the main playlist. |
| Logic bindings? | None until confirmed against its guide; the commands are on the Edit menu. |
| Pro Tools' Period + number + `*` keys (configuration store)? | Stay unbound; separate item. |
| Leading zeros, or a number over the count? | "007" is 7; a number over the count is refused with the message. |
| Does the contract need a protocol bump? | No (Interface domain); S1 checks `test_wire.cpp` and stops if wrong. |

## 13. Done =
- [ ] contract PR merged
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
