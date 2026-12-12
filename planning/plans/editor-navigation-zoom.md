# Plan: ui.edit_navigation_zoom - Edit window zoom keeps the centre, a click never scrolls

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-12-12
(No BACKLOG id exists yet; the coordinator adds the line. Slug used as item id.)

Owner report (2026-12-12, Portuguese): (1) when zooming, the part in the middle of the screen must stay
centred; (2) clicking sometimes makes the view jump to the centre.

## 1. Goal and user experience  (architect)

Diagnosis from the code (ui/qt/src), confirmed vs suspected:

**Problem 1, zoom does not keep the middle (CONFIRMED by reading).**
- `edit_controller.cpp:249-257` `zoom_by(factor, anchor_x)` is correct: it keeps `anchor_x` fixed.
  The wrong part is WHICH anchor callers pass.
- `edit_controller.cpp:259-266` `zoom_in/zoom_out` (keys `ctrl+]`/`ctrl+[`, `t`/`r`, toolbar) anchor on the
  insertion point whenever it is on screen, else the centre. So with a cursor at x=100 the content in the
  middle slides sideways. `test_edit.cpp:311-315` asserts exactly this ("Zooming keeps the anchor frame
  under the same pixel", anchor = insertion) and must change.
- `session_model_gestures.cpp:104` Ctrl+wheel anchors on the pointer x (standard; kept, but see below).
- `edit_controller.cpp:244-247` `clamp_scroll()` floors `scroll` at 0: zooming out near the start cannot
  keep the centre (the left edge is pinned). Expected; document, do not hide.
- Not in this path and unchanged: `zoom_fit_*`, `zoom_toggle`, `apply_marker_view` set scroll on purpose.
- Vertical zoom `vertical_zoom()` (`edit_controller.cpp:310`) anchors the selected track/lane; the horizontal
  centre is unaffected. Track height (`set_track_height`) does not anchor at all: `scroll_y` is only clamped,
  so rows slide when heights change. SUSPECTED contributor to "the middle moves"; covered in slice N2.

**Problem 2, view jumps on click (NOT reproduced by reading; candidates ranked).**
`EditController::press` (`edit_gestures.cpp:66-`) and `set_insertion` (`edit_controller.cpp:420`) write no
scroll. Every writer of `view_.scroll`/`scroll_y` found by grep: `zoom_*`, `scroll_by/_to_frame/_to_row`,
`follow` (`:355`), `reveal` (`edit_markers.cpp:176`, via `locate_to`, marker recall), `apply_marker_view`,
`view_release` (`view_tool_gestures.cpp:66-68`), `select_next_track`, `clamp_scroll`, `vertical_zoom`.
Candidates:
1. CONFIRMED behaviour, probably the owner's case with the Zoomer tool: `view_release` applies
   `edit_tools::zoom_click`, which ends in `fit_time` (`ui/edit_tools/src/edit_tools.cpp:12-21`). `fit_time`
   clamps `start_frame` to `session_frames - span` and shrinks fpp when the span exceeds the session. Every
   other zoom path (ADR-0300) has no upper clamp, so a Zoomer click near or past the session end jumps the
   anchor off the pointer. A plain click does the same for any view wider than the session (empty session,
   short take).
2. SUSPECTED: viewport resize. `SessionModel::setViewport/viewportResized` (`session_model_gestures.cpp:37-50`)
   call `clamp_scroll()`. If a click changes the timeline height (sample panel under it, `EditWindow.qml:86`,
   appears when a region is selected at sample zoom; hscroll bar visibility), `scroll_y` is re-clamped and
   the lanes shift.
3. SUSPECTED: `follow()` while rolling pages the view to put the playhead 10 % in (`:355-364`), `reveal()`
   the same; a click that locates while rolling can land on this path if the transport snapshot is a tick
   behind (`session_model.cpp:289`). It puts the playhead at 10 %, not the centre, but looks like a jump.
4. SUSPECTED: `select_next_track` (`:402`) scrolls `scroll_y` to reveal the lane; header clicks use
   `select_track` which does not.
Because I could not confirm 2-4 statically, the plan's first step is a table-driven offscreen test that
clicks everywhere and fails on any scroll change (slice N1), so the fix is driven by evidence.

Target behaviour:
- Keyboard, menu and button zoom keep the frame at the centre of the visible timeline fixed (default),
  except where the left edge pins at 0; Ctrl+wheel keeps the frame under the pointer; Zoomer click keeps
  the frame under the pointer, with no end-of-session clamp.
- Preference "Zoom anchors on": Centre (default) | Selection or playhead (the old behaviour made
  deliberate: playhead while rolling, else range midpoint, else insertion, if on screen, else centre).
- No click, in any tool or mode, rolling or stopped, changes `scroll` or `scroll_y`, unless the click is a
  documented view command (Zoomer, ruler/marker recall, scrollbar).
Out of scope: follow-playhead style (page vs continuous centred); kept as page (open question below).
Acceptance: section 7 tests pass; ADR-0374 accepted.

## 2. Design  (visual-designer)
N/A - no visual change except one Preferences row (Editing tab, existing control kind: two-choice segment).

## 3. Contracts and integrations  (architect + owner engineer)
No engine/protocol/session-format change.
- ADR-0374 "Edit view navigation: zoom anchor policy and view-change provenance" (travels in the PR; this
  is interface state only, so no separate contract PR).
- `enum class ViewCause { Zoom, Wheel, Pan, Follow, Reveal, MarkerRecall, ViewTool, Resize, Row, Fit }`
  and one private `EditController::set_scroll(ViewCause, double)` / `set_scroll_y(...)`: the only
  writers of `view_.scroll`/`scroll_y`. A test hook (`EditController::view_log()`, last N causes) exists in
  the header for tests only. Not on any audio path.
- `enum class ZoomAnchor { Centre, SelectionOrPlayhead }`, setting key `edit.zoom_anchor` (settings store
  used by the Editing tab), default Centre.
Reserved numbers: ADR 0374. Protocol/format: none.
Acceptance: `grep -n "view_\.scroll *[-+]\?=" ui/qt/src` shows writes only inside `set_scroll`.

## 4. DAW core  (rt-engineer)
N/A - UI-process interface state only (ADR-0007); no engine, no RT code.

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)
N/A - none.

## 6. UI  (ui-engineer)
- N1 provenance: introduce `set_scroll`/`set_scroll_y` and route the 12 writers above through them
  (`edit_controller.cpp`, `edit_markers.cpp`, `view_tool_gestures.cpp`). Behaviour unchanged.
  New small file `edit_view_scroll.cpp` for them (edit_controller.cpp is 494 lines, do not grow it).
- N2 anchor policy: new `edit_zoom_anchor.{h,cpp}` with `double zoom_anchor_x(const ViewState&,
  const Selection&, ZoomAnchor, bool rolling, Frames playhead)`; `zoom_in/zoom_out` call it. The
  controller needs the rolling playhead: inject through the existing `locate_`-style callback set (no
  global). Ctrl+wheel and Zoomer keep the pointer. `PreferencesWindow.qml` Editing tab gets the row.
  Track-height change (`set_track_height`) anchors the selected row like `vertical_zoom` does.
- N3 click-jump fix: remove the upper clamp for click zoom (make `zoom_click`/`zoom_rect` use a
  `fit_time` that only floors at 0 and enforces `min_fpp`, as ADR-0300 says for the wheel); then fix
  whatever the N1 matrix proves (expected: viewport resize must preserve the top visible row, i.e.
  `clamp_scroll` on Resize keeps `scroll_y` unless it exceeds the new maximum; `follow` ignores a playhead
  older than the last locate).
Acceptance: section 7.

## 7. Tests  (tester)
Offscreen, no wall clock, all `ctest -L ui`:
- `ui/qt/tests/test_edit_zoom_anchor.cpp` (new, label `ui`): for fpp in {sample, 100, 1000, 10000} and
  scroll in {0, mid, near end}: `zoom_in` then `zoom_out` leaves `frame_at(width/2)` within 1 frame of
  before (Centre); the pinned-at-0 case asserts `scroll == 0` and the centre moves only by the pinned
  amount; SelectionOrPlayhead asserts the old anchor; Ctrl+wheel and Zoomer click keep the pointer frame
  even past the session end. Replace the `test_edit.cpp:311-315` assertion accordingly.
- `ui/qt/tests/test_edit_click_scroll.cpp` (new): matrix tools (Smart, Select, Grab, Trim, Pencil) x modes
  (Slip, Shuffle, Spot, Grid) x {stopped, rolling with a stale and a fresh playhead} x zoom levels x press/
  release/double-click on regions, empty lane, ruler, header, marker; asserts `view().scroll` and
  `scroll_y` unchanged; the `view_log()` names the cause when it fails. Also: a resize caused by the
  sample panel appearing keeps the first visible row.
- `test_view_tools.cpp`: Zoomer click near/after session end keeps the anchor.
Local-ci context: `sonora-ui` only (`ui/` touch). `tools/local-ci.sh --dry-run` to be pasted by the implementer.
Acceptance: all above pass; the pre-fix run of the matrix is pasted in the PR as the failing evidence.

## 8. QA  (tester)
Hardware-free scenarios, `sonora-ui --fake-engine` offscreen: zoom with keys at three cursor positions;
Ctrl+wheel; click everywhere with the Zoomer and the Selector; select a region at sample zoom (panel
appears); roll and click. Screenshots not committed.

## 9. Quality checks
No sanitizer beyond the micro build's. No RT code. `edit_controller.h` is 1191 lines: add no members beyond
two small ones; new code goes in new files. Reviewer focus: that no writer of `view_.scroll` remains outside
`set_scroll`. Docs: ADR-0300 gets a one-line "amended by 0374" note, `docs/` user page for zoom keys,
`keymaps/README.md` if it describes zoom anchoring.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`, `gates-and-checks.md`; UI context
`.claude/context/ui.md`.

## 11. Dependencies and order
One PR, slices on one feature branch: N1 -> N2 and N3 (parallel after N1; both touch different files) -> tests.
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| N1 provenance + click matrix test (failing) | ui-engineer | M | med | sonnet | nav/n1 | origin/main | edit_controller.cpp, edit_markers.cpp, view_tool_gestures.cpp, new edit_view_scroll.cpp, test_edit_click_scroll.cpp |
| N2 zoom anchor policy + pref | ui-engineer | M | med | sonnet | nav/n2 | nav/n1 | new edit_zoom_anchor.*, edit_controller.cpp, PreferencesWindow.qml, test_edit_zoom_anchor.cpp, test_edit.cpp |
| N3 click-jump fixes | ui-engineer | M | med | sonnet | nav/n3 | nav/n1 | ui/edit_tools/src/edit_tools.cpp, session_model_gestures.cpp, whatever N1 proves |
| Review | code-reviewer | M | med | sonnet | - | feature branch | - |
Why one PR for problems 1+2: same state (`ViewState.scroll`), same controller code, same tests and the
same ADR; one UI-context gate instead of two; N3 cannot be sized before N1's matrix runs.
Integrator: ui-engineer of N1.
Single PR title: "Edit window: zoom keeps the centre, a click never scrolls (ADR-0374)"

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Zoom anchor for keys/buttons | Centre; preference for selection/playhead |
| Centre impossible at the session start (scroll floors at 0) | Pin at 0, as ADR-0300; no negative scroll |
| Follow-playhead style while rolling | Keep page-follow (10 % in); a continuous mode is a separate item |
| Click jump not reproducible in the matrix | Report to architect with the traced causes; owner supplies steps; do not ship guesses |
| Real-world trigger of candidate 2/3 | UNVERIFIED: needs the owner's steps or a run on the kiosk build; matrix covers the code paths |

## 13. Done =
- [ ] ADR-0374 in the PR and in `brain/INDEX.md`
- [ ] slices merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios done
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
