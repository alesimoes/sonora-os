# Plan: ui.mix_edit_sync - Mix and Edit show the same tracks, groups bar in Mix, group colour on the name, ChannelStrip:68 warning

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect, 2026-11-19
Starts after: fix/ui-mix-group-align (ChannelStrip.qml) and #1029 (TrackMenu.qml, track view model) are merged. Branch from main after both.
Not done on main: `git log origin/main -S setStripHidden` shows only the per-window path (#914, #623, #964); BACKLOG line 3339 (ui.groups.manage) left per-group colour open and has no cross-window sync.

## 1. Goal and user experience  (architect)
Owner requests (2026-11-19, Portuguese, relayed): (1) remove the startup warning
`ChannelStrip.qml:68:5: Unable to assign [undefined] to double` (x10);
(2) a track in a coloured group wears the group colour where its name is shown;
(3) Hide / Show Only / Show All of tracks and groups in Edit hide the same strips in Mix;
(4) both windows always show the same tracks, and the groups bar appears in Mix too.

Flows:
- Edit: track name menu Hide -> track row gone in Edit AND its strip gone in Mix. Same from a Mix strip name menu -> gone in both.
- Show Only (track or group, ADR-0106 / ui.groups.manage) in either window -> both windows show exactly those tracks.
- Show All in either window -> every track visible in both.
- Groups bar (list) Hide/Show of a group in either window -> members hidden/shown in both.
- Multi-selection (from #1029) applies to all selected tracks, in both windows.
- A track in a group with a colour: a 4 px group-colour bar on the leading edge of the name plate (Edit header) and along the top of the name plate (Mix strip). Name text keeps its own colour; contrast rules unchanged. Several groups: the bar shows the first group in list order (the active group if one is selected). No group / no colour: no bar.
Out of scope: per-group colour editing (stays the open part of ui.groups.manage), hiding buses/Master from Edit (they have no Edit row), persisting hidden state in the session file (see 12).
Acceptance: section 7 tests green; no "Unable to assign" line in `sonora-ui` stderr at startup with the owner's session fixture.

## 2. Design  (visual-designer)
N/A as a separate slice - no new faceplate: the bar is an existing token (group colour, 4 px, square ends), the groups bar in Mix reuses `GroupsList.qml` as-is. The ui-engineer applies it; the code-reviewer checks own look, no brand.

## 3. Contracts and integrations  (architect + owner engineer)
No contract / wire / protocol change, so no first contract PR. Why: hidden state is UI view state, already held by `TrackViewModel` (ui/qt/src/track_view_model.*) for Edit; group membership and colour are already on the session model (`session_model_track_groups.cpp`, `edit_group_list.cpp`). The change is who owns hidden state inside the UI process.
Decision (recorded as a short ADR in the same PR; number reserved by the coordinator at launch, next free after ADR-0295):
- ONE source of truth for track visibility: `TrackViewModel` (hidden set + Show Only + Show All, ADR-0106). Mix reads it; `MixWindow.setStripHidden("t"+id, ...)` for tracks is removed, and `Main.qml` `GroupsList.onMembersHidden` relay is deleted (GroupsList calls the view model, which both windows observe).
- Mix keeps for itself only: hidden state of strips that have no Edit row (Master, buses keyed other than "t"), scroll position, window size, strip width/narrow, section visibility (Mix View). Edit keeps scroll, zoom, track heights.
- Selection: already the session's track selection (one set); verify both windows bind to it, no window-local copy. If a local copy is found, it is replaced in the same slice.
- Group colour: read from the session model's group list; a single QML helper `groupColourFor(track)` exposed by the group list model, used by both windows.
Reserved numbers: ADR = coordinator assigns (expected 0296); protocol none; format none.
Acceptance: `grep -n 'setStripHidden("t"' ui/qt/qml` empty; the ADR lists the per-window state above.

## 4. DAW core  (rt-engineer)
N/A - no engine, model or audio-thread change.

## 5. Plugins, DSP, host
N/A - none.

## 6. UI  (ui-engineer)
Slice A - shared visibility: `MixWindow.qml` filters track strips by `trackViews` (visible list from TrackViewModel); track entries of its strip-list hide toggle call the view model; non-track keys stay local. `Main.qml` relay removed. Mix track-name menu Hide / Show Only / Show All call the same view model slots as Edit.
Slice B - groups bar in Mix: `GroupsList` instance in the Mix window's left column, same `open` rule as Edit (width >= 1600, toggle in the existing groups controls row ~MixWindow.qml 172-190), same width as in Edit; one shared `tagMenu`. Instance per window, state from the session (not duplicated). Mix group row (Group/Suspend/Ungroup) stays.
Slice C - group colour bar: `GroupTags.qml`/name plate in Edit track header and `ChannelStrip.qml` name plate draw the bar from `groupColourFor(track)`.
Slice D - warning: line 68 is `readonly property real shownTrim` (ChannelStrip.qml on main; re-check the line after fix/ui-mix-group-align). Cause to confirm: during the first frame `mixer.trims` (QList<qreal>, mix_model.h:106) or `mixer.rideGain` yields undefined for a strip whose `track` is set before the model's lists are filled (or `track` undefined for repeater delegates, making `track < length` false-y but `mixer.rideTrack === track` comparisons odd). Fix: guard with a typed default (`?? 0`) only after reproducing which operand is undefined; also check `channels`/`shownGain` neighbours for the same pattern. Count 10 = strips in the owner's session.
Acceptance: section 7.

## 7. Tests  (tester)
Qt offscreen, pattern of ui/qt/tests/test_groups_polish.cpp, new file `ui/qt/tests/test_mix_edit_sync.cpp` (label as the other ui tests, wired in the label function of root CMakeLists.txt):
- hide in Edit -> Mix strip `visible === false`; hide in Mix -> Edit row gone;
- Show Only group from Edit and from Mix -> same visible set in both;
- Show All from either -> all visible;
- GroupsList hide in Mix -> Edit rows hidden;
- Mix-only key (bus) hidden in Mix -> Edit unaffected;
- group colour bar present with group colour, absent without group;
- warning: install a QtMessageHandler, load the Mix window with a 10-track session, assert no "Unable to assign" message (regression test written first).
Command: `tools/micro-build.sh` (UI targets) via `tools/build-slot.sh --detach`, collected with `tools/build-wait.sh`.

## 8. QA  (tester)
Owner-like session (stereo pairs, 2 groups with colours): hide/show only/show all from each window and each entry point (name menu, groups bar, strip list, multi-selection); resize below 1600 px (bar closes, toggle reopens); restart: no warning on stderr.

## 9. Quality checks
No RT path touched: RTSan N/A, no rt-safety-auditor. MixWindow.qml is large: if the slice pushes it past ~500 lines, move the groups column into `MixGroupsColumn.qml` in the same PR. code-reviewer focus: no remaining window-local track-hidden state; no brand look. Docs: the ADR and user-facing note in docs/ for groups bar in Mix if a groups doc exists.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`, `gates-and-checks.md`, `design-faceplates.md`.

## 11. Dependencies and order
No contract PR. A first (others depend on its data path), then B, C, D in parallel; one ui-engineer can do all sequentially on one branch (preferred: same files).
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| A shared visibility + ADR | ui-engineer | M | med | sonnet | feat/ui.mix_edit_sync | main after both PRs | MixWindow.qml, Main.qml, track_view_model.*, brain/decisions |
| B groups bar in Mix | ui-engineer | M | low | sonnet | same | A | MixWindow.qml, GroupsList.qml |
| C group colour bar | ui-engineer | S | low | haiku | same | A | GroupTags.qml, ChannelStrip.qml, edit_group_list.* |
| D warning fix | ui-engineer | S | low | haiku | same | main | ChannelStrip.qml |
| Tests | tester | M | low | sonnet | same | A-D | ui/qt/tests/test_mix_edit_sync.cpp, CMakeLists.txt |
Integrator: the ui-engineer of slice A (single branch).
Single PR title: `ui.mix_edit_sync: Mix and Edit share track visibility, groups bar in Mix, group colour on track names, ChannelStrip warning`

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Persist hidden tracks in the session file? | No (UI view state, as today); a later item if the owner asks - that would be a format change, high risk, own contract PR. |
| Colour on text vs background vs bar? | Bar (keeps name contrast in every theme). |
| Track in several coloured groups? | First in list order, active group wins. |
| Groups bar open by default in Mix? | Same rule as Edit (>= 1600 px). |
| Warning cause is assumed (trims/rideGain during first frame) | Slice D reproduces it before fixing; if the cause is elsewhere, fix the real operand. |

## 13. Done =
- [ ] both prerequisite PRs merged; branch from main
- [ ] slices A-D on the feature branch
- [ ] section 7 tests pass (commands and output in the PR)
- [ ] QA of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
