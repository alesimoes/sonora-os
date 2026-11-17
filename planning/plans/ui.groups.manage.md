# Plan: ui.groups.manage - Track Groups management in the Edit and Mix windows

Status: approved   (approved only by architect sign-off, below)
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-11-17
Every section is filled or says `N/A - <reason>`.

## 1. Goal and user experience  (architect)
Owner request 2026-11-17: select a group's tracks, hide, show, show only,
colour, rename, edit membership, from Edit and Mix.

Verified on origin/main (grep, 2026-11-17):

| Operation | State on main | Where |
|---|---|---|
| Create from selection, Ctrl+G dialog | done (#914) | `NewGroupDialog.qml`, `SessionModel::createGroup` |
| Dissolve / suspend / relative / attribute toggle | done | `mix_model.h` 231-238, `edit_groups.cpp` |
| Select members | done, Edit Groups list only | `GroupMenu.qml` "Select Members", `SessionModel::selectGroup`; strip tag click selects the track only |
| Hide / Show members | done, Edit Groups list only | `GroupsList.qml` `setHidden`, `GroupMenu.qml` |
| Colour | done, Edit Groups list only | `SessionModel::colourGroup`, "Colour the members" grid in `GroupMenu.qml` |
| Rename | done, Edit Groups list only | `renameGroup`, `groupRenameInput` |
| Show Only the group | MISSING | no code |
| Edit Group (add/remove members) | MISSING | no `EditController` entry, no QML; `SetGroup.members` can already carry it |
| Any group menu in the Mix window | MISSING | `GroupsList` is `visible: window === "edit"` (`Main.qml` ~67); the strip tag (`ChannelStrip.qml` ~299) only selects |

So the work is: Show Only, Edit Group, and the same menu reachable from
the Mix window. Nothing else is redone.

Flows:
1. Group menu (a Groups list row, or right-click on a strip's group tag in
   Mix, or on the group tag in the Edit track header if present) gains:
   - "Show Only" (hide every track not in the group, show the members;
     Mix: same on strips; buses and aux strips keep their own state);
     "Show All" is the existing show-everything command (`track_views.h`).
   - "Edit Group..." opens a small dialog: a checklist of all tracks
     (members ticked, tracks in another group disabled with the group's
     name beside them), the name, OK / Cancel. OK is one undo step.
2. Clicking a strip's group tag selects every member (today: the track).
   A plain click on the tag keeps today's "buttons act on this group"
   behaviour because selecting the members also selects that track.
3. Edit and Mix stay in sync: one `SessionModel` group list feeds both;
   hidden state is one set, written through `TrackViews` and mirrored to
   `mixWindow.setStripHidden` by the existing `membersHidden` signal, now
   raised from a window-neutral place so Mix-origin actions also reach the
   Edit rows.

Out of scope: nested groups, group presets, Mix-only/Edit-only kind change
after creation (can be asked later), clip groups.
Acceptance: each operation works from both windows and gives the same
visible result in the other; undo of membership edit restores the group.

## 2. Design  (visual-designer)
Our own faceplates, no brands in strings or assets (`design-faceplates.md`).
- Edit Group dialog: same frame and tokens as `NewGroupDialog.qml`; track
  list in the order of the session, ticks, locked rows greyed with the owning
  group's name.
- Menu: two new rows, "Show Only" and "Edit Group...", in `GroupMenu.qml`.
- Mix: the strip group tag opens the same menu on right-click.
Deliverables: spec notes in the PR body; no new asset files.
Acceptance: dialog and menu follow Theme tokens; 16 px+ hit rows.

## 3. Contracts and integrations  (architect + owner engineer)
No contract slice needed. Reasons:
- Hide/show is interface state, not session state: `TrackViews` keeps it
  per session id and says so (`track_views.h` header: "Interface state,
  never the session's"); Pro Tools treats hiding the same way (a view, not
  a mix change). Saving hidden tracks into the session would change the
  format for no recording benefit and would make a collaborator's file open
  with tracks missing. Decision: stays UI-only. Show Only is
  `setHiddenHeld` over all tracks, no wire change.
- Membership edit reuses `model::SetGroup` (`operations.h` ~652): it already
  carries `members` and refuses fewer than two, a member in another group,
  and a bad name. Removing down to one member is offered as "Dissolve
  Group" instead (UI explains it). No new operation, no format change.
Reserved numbers (ADR, protocol, format): none required. If the coordinator
wants a record, an ADR number "to be reserved by the coordinator" for a short
"group view state is UI-only" note travelling with the code; no protocol
version, no format version.
Acceptance: `git diff origin/main -- common/ contracts/` empty.

## 4. DAW core  (rt-engineer)
N/A - no engine or model change; nothing on the audio thread.
The `SetGroup` call is on the UI/edit path.

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)
N/A - no processors.

## 6. UI  (ui-engineer)
Bound to existing contracts: `SessionModel` and `EditController`.
Deliverables / paths:
- `ui/qt/src/edit_group_list.cpp`: `EditController::set_group_members(group, members, why)` built on `as_set` + `SetGroup`, one undo step; a refusal names the cause.
- `ui/qt/src/session_model.h` + `session_model_track_groups.cpp`: `Q_INVOKABLE bool setGroupMembers(int group, const QList<int>& tracks)` and `showOnlyGroup(int group)` (the latter only via `TrackViews`, kept out of the model).
- `ui/qt/qml/EditGroupDialog.qml` (new), `GroupMenu.qml` (two rows), `ChannelStrip.qml` (tag: click selects group, right-click opens menu), `MixWindow.qml` / `Main.qml` (menu hosted in both windows, `membersHidden` raised from one place).
- Keymap command ids `group.show_only`, `group.edit` in `keymaps/protools.json` and `logic.json` only if the owner wants shortcuts: default no.
- Screenshots (mandatory, on-screen change): regenerate and commit under `docs/images` every scene touched (Edit with Groups list, Mix with strip tags, the new Edit Group dialog; add a scene through `ShotRegistrar` for the dialog), open them yourself and list them in the PR; pictures via `shots.py`, with `XDG_RUNTIME_DIR` isolated (never against a running engine).
Acceptance: `ctest -L ui` entries below pass; the screenshots are in the PR.

## 7. Tests  (tester)
- `ui/qt/tests/test_group_list.cpp` (or a new `test_group_manage.cpp`, one file per behaviour): set members adds, removes, refuses a member from another group and fewer than two; undo restores; Show Only hides the other tracks and shows members, Show All restores; strip-tag select picks all members; Mix-origin hide reaches the Edit rows (same set).
- Labels: `ui` (module label, ADR-0007 section 7); no timing tests, no sleeps.
- Local-ci contexts: ui. `tools/local-ci.sh --dry-run` output to be pasted by the implementer in the PR.
Acceptance: `tools/build-slot.sh tools/micro-build.sh` and `ctest -L ui -R group` pass; the run is quoted in the PR.

## 8. QA  (tester)
1. Make two groups; Show Only A in Edit: B and ungrouped hidden; switch to Mix: same strips hidden; Show All.
2. Right-click the tag in Mix: rename, colour, select members, hide, edit group; Edit shows the same name and colour.
3. Edit Group: add a track, remove one, try a track of the other group (locked), reduce to one (guided to Dissolve); Ctrl+Z each.
4. Save and reopen: membership kept; hidden state follows the per-session UI rule (not in the file).
5. Group with a hidden member: Select Members selects hidden tracks too, and says so (default below).
Screenshots are not committed from QA.

## 9. Quality checks
Sanitizers: not needed (UI thread only); RT audit: N/A, no RT path touched.
Modularity: `edit_group_list.cpp` is 166 lines, `edit_groups.cpp` 200, `mix_groups.cpp` 150; keep new code in new files (`EditGroupDialog.qml`, `session_model_track_groups.cpp`), none past ~500 lines; `GroupMenu.qml` stays small by taking the rows from a list.
Review focus: Edit/Mix sync of the hidden set; no brand names in strings; undo is one step.
Docs: update the Groups section of the user guide if present, and ADR-0041 "Not done here" gets the pointer.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`, `gates-and-checks.md`, `design-faceplates.md`.

## 11. Dependencies and order
No contract PR. One feature, one PR (one context: ui, the Groups list and strips), one sub-branch per role only if two agents work; otherwise one agent does both slices on the feature branch.
| Slice | Agent | Difficulty (S/M/L) | Risk (low/med/high) | Tier (haiku/sonnet/opus) | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| A. members edit + show-only in controller/SessionModel, tests | ui-engineer | M | med | sonnet | feat/ui-groups-manage-core | origin/main | `edit_group_list.cpp`, `session_model_track_groups.cpp`, `session_model.h`, `test_group_list.cpp` |
| B. QML: Edit Group dialog, menu rows, Mix tag menu, shared hide path, screenshots | ui-engineer | M | med | sonnet | feat/ui-groups-manage-qml | slice A | `EditGroupDialog.qml`, `GroupMenu.qml`, `ChannelStrip.qml`, `MixWindow.qml`, `Main.qml`, `docs/images` |
`EditController` and `SessionModel` are shared files but the edit is additive and undoable; risk stays med (one feature), not high.
Integrator: lead names one (the slice A agent) if two agents were used.
Single PR title: ui.groups.manage: Show Only, Edit Group and the group menu in Mix

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Hide/show in the session file or UI-only? | UI-only (per-session-id view state, as today); no contract |
| Show Only: do buses/aux strips hide too? | No, only tracks; they keep their own state |
| Select Members with hidden members | Select them and show a status note "N hidden"; do not unhide |
| Remove down to one member | Refused by the model; the dialog offers Dissolve Group |
| Track already in another group | Locked in the dialog with the other group's name; no silent move |
| Change Edit/Mix kind in Edit Group | Not now; follow-up line if asked |
| Keyboard shortcuts for the new commands | None; menu only |

## 13. Done =
- [ ] contract PR merged (N/A, none)
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] screenshots under `docs/images` regenerated and listed
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
