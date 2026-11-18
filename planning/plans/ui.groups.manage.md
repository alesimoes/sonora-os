# Plan: ui.groups.manage - Overlapping track groups, managed from Edit and Mix

Status: approved   (approved only by architect sign-off, below)
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-11-17
Every section is filled or says `N/A - <reason>`.

Supersedes the version merged in #954 (2026-11-17), which assumed a track is
in at most one group and therefore needed no contract. Owner decision
2026-11-17: **a track may belong to more than one group, as in Pro Tools**.
That changes the model rule of ADR-0041 §2-§4, so this plan now has a
contract slice first (section 3), then the UI slice (section 6).

## 1. Goal and user experience  (architect)
Owner request 2026-11-17, from both the Edit and the Mix window: select a
group's tracks, hide group, show group, show only the group, group colour,
group name, edit group (add/remove members). Groups may overlap.

Verified on origin/main (grep, 2026-11-17; findings of #954 kept):

| Operation | State on main | Where |
|---|---|---|
| Create from selection, Ctrl+G dialog | done (#914) | `NewGroupDialog.qml`, `SessionModel::createGroup` |
| Dissolve / suspend / relative / attribute toggle | done | `mix_model.h` 231-238, `edit_groups.cpp` |
| Select members | done, Edit Groups list only | `GroupMenu.qml`, `SessionModel::selectGroup`; strip tag click selects the track only |
| Hide / Show members | done, Edit Groups list only | `GroupsList.qml` `setHidden`, UI state in `TrackViews` (`track_views.h`) |
| Colour, Rename | done, Edit Groups list only | `SessionModel::colourGroup`, `renameGroup` |
| Show Only the group | MISSING | - |
| Edit Group (members dialog) | MISSING | `SetGroup.members` can carry it |
| Group menu in the Mix window | MISSING | `GroupsList` is `visible: window === "edit"` (`Main.qml` ~67) |
| A track in two groups | REFUSED by the model | `operations.h` ~647, `model.h` ~744, `groups.cpp` `linking_group` returns one |

Flows:
1. Create a group from a selection that already holds grouped tracks: it
   succeeds; the tracks are now in both groups.
2. Group menu (Groups list row in Edit; click/right-click on a strip's group
   tag in Mix; the group tag in the Edit track header): Select Members, Hide,
   Show, Show Only, Colour, Rename, Edit Group..., Suspend, Dissolve.
3. Edit Group...: checklist of every track, members ticked; a track already
   in other groups is *not* locked, it shows those groups' names as a hint.
   Name field. OK is one undo step. Fewer than two ticked: OK turns into
   "Dissolve Group" (the model refuses a one-member group).
4. A strip shows one tag per group the track is in (section 6). Clicking a
   tag selects that group's members.
5. Moving a fader, mute, solo or arm on a track in several groups moves the
   members of every active group that links that attribute, once (section 3).

Out of scope: nested/hierarchical groups, group presets, an "All" group,
changing a group's Mix/Edit kind in Edit Group, Selection/Edit linking in the
interface (stored, still not honoured - ADR-0041 §2; the overlap rule for them
is decided now so the follow-up has no contract change).
Acceptance: every operation works from both windows with the same visible
result in the other; a track in two groups links with both per section 3;
undo of a membership edit restores the group; v25 sessions open unchanged.

## 2. Design  (visual-designer)
Own faceplates, no brands (`design-faceplates.md`).
- Strip group tags: a row of small coloured chips, the group's colour and the
  first letters of its name; at most 2 chips fit the strip width, a third and
  later collapse into a "+N" chip whose click opens a list of the remaining
  groups. Tooltip: full names.
- Edit track header: the same chips, in the header's group column.
- Edit Group dialog: frame and tokens of `NewGroupDialog.qml`; session-order
  track list, tick per row, grey hint "also in: Drums, Room" on the right.
- `GroupMenu.qml`: two new rows, "Show Only" and "Edit Group...".
Deliverables: spec notes in the PR body; no new asset files.
Acceptance: Theme tokens only; hit rows 16 px or more; chips readable at the
narrow strip width (screenshot shows it).

## 3. Contracts and integrations  (architect + owner engineer)
Own small first PR: **contract slice C** (section 11). The ADR travels in it.

Reserved numbers: **ADR-0287** (checked: absent on main and in every open
PR's `brain/`), **protocol 99** (main is at 98, `contracts/api/.../messages.h`
line 312; no open PR sets 99), **session format 26** (main
`session_file.h:80` is 25; the slice re-checks against open PRs with
`tools/pre-pr.sh` and takes the next free one if taken, saying so). Window
format stays 20: the encoding of `SetGroup` does not change.

### ADR-0287 - Overlapping groups (amends ADR-0041 §2, §3, §4)
Context: ADR-0041 kept a track in at most one group. The owner wants Pro
Tools' overlap (a "Drums" and a "Kick+Snare" group sharing tracks).

Decision, the overlap semantics. Definitions: for a move of attribute `a` on
track `L` (the leader, the track under the hand), the *linking groups* are
the active groups that contain `L` and carry `a`. The *peers* are the union
of their members minus `L`, deduplicated, in session track order.

1. **One hop, no transitivity.** Only groups that contain the leader apply.
   A peer's own other groups do not chain (Kick in Drums and in Kick+Bass:
   moving Snare (Drums only) moves Kick but not Bass). Why: no feedback loop
   is possible, the reach of a move is visible in the leader's tags, and the
   expansion is O(members of the leader's groups) with no fixpoint loop.
   Pro Tools behaves the same way.
2. **Each track gets exactly one value.** The leader keeps its own value; a
   peer reached through two groups receives one value, computed once:
   - Volume, all linking groups that contain the peer are Relative: the
     leader's dB delta is added **once** (not once per group), clamped.
   - Volume, any linking group that contains the peer is Absolute: the peer
     goes to the leader's new value. Absolute wins because it is the
     stronger statement and the result does not depend on group order.
   - Mute, Solo: the peer copies the leader's new state (union; idempotent).
   - Arm: the engine arms the union of peers with the leader's state,
     skipping a peer that may not record (ADR-0041 §4 unchanged otherwise).
   - Selection, Edit (stored, not yet honoured): the selection/edit extends
     to the union of the linking groups' members, one hop.
3. **Deterministic.** Peers ordered by session position; the per-peer rule
   above is order-free, so two replicas expanding the same move produce
   byte-identical Compounds.
4. **Still one Compound, audio thread untouched.** `group_follow()` returns
   at most one `TrackMix` per peer (dedup inside the model function, never
   in callers); the interface sends leader + followers as one `Compound` of
   `SetMix`, one revision. A fader ride sends one `ParameterChange` per peer
   per step using the same resolved per-peer mode. The audio thread reads
   only its per-track atomics, as before; nothing new allocates or locks
   there.
5. **Model rules.** `SetGroup` no longer refuses a member in another group.
   Still refused: fewer than two members, a non-track member, a duplicate
   member inside one group, no attribute, a bad name, more than `kMaxGroups`
   (64) groups. Deleting a track removes it from **every** group; each group
   left with fewer than two is dropped in the same step; undo restores all.
6. **Versions.** Session format 26: the writer is unchanged (a file without
   overlap is byte-identical apart from the version); the reader accepts
   overlap only from 26 on and opens any v<=25 file unchanged (they cannot
   hold an overlap). An older build refuses a v26 file loudly instead of
   loading groups it would mis-apply. Protocol 99: an older replica would
   reject (or mis-expand) an overlapping `SetGroup`, so the handshake refuses
   the mismatch at connect time rather than mid-session.

Rationale (cost later): a transitive closure would need a cycle guard and
make the reach of a fader unpredictable during a take; "first group wins" or
"lowest id wins" would make volume depend on creation order, invisible to
the user; summing deltas per group would double-move a shared track. The
chosen rules are a pure function of (snapshot, leader move), testable
without the engine.
Alternatives rejected: (a) keep one group per track and fake overlap with
"linked groups" - not what the owner asked, extra UI; (b) transitive closure
- loops, surprise reach; (c) store the group effect per track - violates
ADR-0041 §3 (effect never stored) and grows the session.

### API change (`common/model`)
- `groups.h`: `linking_group()` -> `linking_groups(e, track, attr)` returning
  the groups (ids, session order); `group_peers()` keeps its signature with
  the union semantics; new `peer_volume_mode(e, leader, peer)` (Relative or
  Absolute per rule 2); `group_follow_gain()` takes that mode instead of a
  `Group&`. Callers to update in the same slice (mechanical, they compile
  against the new API): `edit_track_selection.cpp:82`, `edit_groups.cpp:38`,
  `mix_groups.cpp:105/126`, `engine_control_server.cpp:464`.
- `operations.h` ~647 and `model.h` ~744: comments and validation per rule 5.
- `session_file.h`: `kFormatVersion = 26`, reader gate.
- `contracts/api/.../messages.h`: `kProtocolVersion = 99`.
- ADR-0041: a one-line "Amended by ADR-0287" under its Summary; `brain/INDEX.md` line.
Acceptance: `ctest -L model` passes with the new tests (section 7);
`git grep -n "at most one group" -- common engine ui` empty; a v25 fixture
round-trips unchanged except the version field.

## 4. DAW core  (rt-engineer)
Part of slice C: the engine's arm path (`engine_control_server.cpp:464`)
already iterates `group_peers()`; with the union semantics it arms every
peer once. Add an engine test: a track in two arm-linked groups arms both
groups' members once; a recording take refuses as before.
RT-safety: no change on the audio thread; arm is control-thread code.
Acceptance: `ctest -L engine -R arm` passes.

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)
N/A - no processors.

## 6. UI  (ui-engineer)
Slice U, from origin/main after slice C merged.
Deliverables / paths:
- `ui/qt/src/edit_group_list.cpp`: `EditController::set_group_members(group, members, why)` via `SetGroup`, one undo step; refusal names the cause.
- `ui/qt/src/session_model_track_groups.cpp` (new) + `session_model.h`: `setGroupMembers(int, QList<int>)`, `showOnlyGroup(int)` (through `TrackViews`, UI state, no contract), `groupsOfTrack(int) -> QVariantList` (id, name, colour) feeding the tags.
- `NewGroupDialog.qml` / `createGroup`: drop any client-side "already grouped" refusal.
- `mix_groups.cpp`: the ride uses `peer_volume_mode` per peer (the C slice did the compile fix; U checks behaviour with the tags).
- QML: `EditGroupDialog.qml` (new, no locked rows, "also in" hint), `GroupMenu.qml` (Show Only, Edit Group...), `GroupTags.qml` (new chip row, max 2 + "+N"), `ChannelStrip.qml` (tags; click selects that group's members; right-click opens its menu), Edit track header uses `GroupTags.qml`, `Main.qml`/`MixWindow.qml` host the menu in both windows; `membersHidden` raised from one window-neutral place.
- Hide/Show semantics with overlap: the hidden set is per track; "Hide group" hides its members, "Show group" shows its members even if another group of theirs is hidden (last action wins); "Show Only" shows the group's members and hides every other track; buses and aux keep their state.
- **Screenshots (mandatory, on-screen change):** regenerate and commit under `docs/images` every scene touched: Mix with a track in two groups (tags, and a "+N" case), Edit with the Groups list and header tags, the Edit Group dialog (new scene via `ShotRegistrar`), the group menu. Pictures through `shots.py` with `XDG_RUNTIME_DIR` isolated (never against a running engine); the author opens them and lists them in the PR.
Acceptance: `ctest -L ui -R group` passes; screenshots in the PR.

## 7. Tests  (tester)
Slice C (`common/model/tests/test_groups_overlap.cpp`, new, label `model`):
SetGroup accepts a shared member; still refuses one member, duplicates,
non-track; delete track in two groups drops it from both and drops a group
left with one, undo restores; follow: relative+relative adds delta once;
relative+absolute -> absolute; mute/solo union; one hop (no chain);
suspended group ignored; every peer at most once; output order = session
order; same input twice -> identical output. Session: v25 fixture opens and
saves identically (but version); v26 overlap round-trip. Engine (`engine`
label): arm union. Protocol: handshake test rejects 98 against 99.
Slice U (`ui/qt/tests/test_group_manage.cpp`, new, label `ui`): set members
add/remove, overlap accepted, <2 refused, undo; Show Only / Show All; tag
click selects that group's members; Mix-origin hide reaches Edit rows;
fader ride on a shared track sends one change per peer.
No wall-clock waits, no sleeps. Local-ci contexts: model, engine, api (C);
ui (U); the implementer pastes `tools/local-ci.sh --dry-run` in the PR.
Acceptance: `tools/build-slot.sh tools/micro-build.sh` green on each PR, output quoted.

## 8. QA  (tester)
1. Groups Drums (Kick, Snare, OH) relative and Kick+Bass absolute: ride
   Kick -> Snare/OH +delta once, Bass to Kick's value; ride Snare -> Kick
   moves, Bass does not.
2. Mute/solo/arm Kick: members of both groups follow once; arm skips a MIDI track.
3. Suspend Drums: only Kick+Bass links.
4. Mix tag menu: rename, colour, select, hide, show only, edit group; Edit agrees.
5. Edit Group: add a track already in another group (allowed, hint shown); reduce to one (Dissolve offered); Ctrl+Z each.
6. Save/reopen with overlap; open an old (v25) session: groups intact.
7. Delete a track in two groups; undo.
Screenshots are produced by slice U, not QA.

## 9. Quality checks
Slice C: ASan and RTSan on the model/engine targets through the micro build;
rt-safety-auditor confirms nothing new reaches `Session::process()`;
code-reviewer focus: determinism, dedup inside `group_follow`, reader gate,
v25 compatibility. Slice U: no sanitizer beyond the gate; review focus:
Edit/Mix hidden-set sync, no brand strings, one undo step. Files: new code
in new files; `groups.cpp` and `edit_groups.cpp` stay under ~500 lines.
Docs: ADR-0287, ADR-0041 amendment pointer, user guide Groups section.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`, `gates-and-checks.md`, `design-faceplates.md`.

## 11. Dependencies and order
Contract PR C -> merged -> slice U -> one PR. Both are the groups context
(model+ui of one feature); two PRs only because contracts go first.

| Slice | Agent | Difficulty (S/M/L) | Risk (low/med/high) | Tier (haiku/sonnet/opus) | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| C. ADR-0287, overlap rule, groups.h API + callers compile, format 26, protocol 99, tests | rt-engineer | M | high | opus | contract/groups-overlap | origin/main | `common/model/{include/sonora/model/groups.h,operations.h,model.h,session_file.h}`, `common/model/src/groups.cpp`, model validation, `contracts/api/.../messages.h`, `engine/control/src/engine_control_server.cpp`, 4 UI callers (compile only), tests, `brain/decisions/ADR-0287-*.md`, ADR-0041 pointer, `brain/INDEX.md` |
| U. Edit Group, Show Only, Mix menu, tags, screenshots, tests | ui-engineer | L | med | sonnet | feat/ui-groups-manage | origin/main after C | section 6 paths, `docs/images` |

Integrator: none needed (one agent per PR).
PR titles: C `contracts: overlapping groups (ADR-0287, protocol 99, session 26)`;
U `ui.groups.manage: Show Only, Edit Group, group menu and tags in Mix`.

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Transitive reach through a peer's other groups? | No, one hop (rule 1) |
| Relative and Absolute groups both reach a peer | Absolute wins |
| Delta added per group or once? | Once |
| Hide/show stored in the session? | No, UI-only `TrackViews` state |
| Show group when the track is also in a hidden group | Shown (last action wins) |
| Show Only hides buses/aux? | No, tracks only |
| Select Members with hidden members | Select them, status note "N hidden" |
| Limit of groups per track | None beyond `kMaxGroups` (64) |
| Strip too narrow for tags | 2 chips + "+N" |
| Unverified: older build behaviour on a v26 file | Assumed loud refusal by version gate; slice C test opens a v26 file with the v25 reader path and asserts refusal |
| Shortcuts for new commands | None; menu only |

## 13. Done =
- [ ] contract PR C merged (ADR-0287, protocol 99, session 26)
- [ ] slice U PR merged
- [ ] tests of section 7 pass (commands and output in each PR)
- [ ] QA scenarios of section 8 done
- [ ] screenshots under `docs/images` regenerated and listed
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
