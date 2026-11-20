# Plan: ui.group_override_modifier - Group override modifier; no Record on groups; readable row icons

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-11-20
Context: owner request 2026-11-20. Builds on `planning/plans/ui.groups.manage.md`
(ADR-0287, overlap and one-hop follow semantics; unchanged here).

## 1. Goal and user experience  (architect)
1. A group (Guitars) moves together. Holding **Ctrl+Shift** while changing a
   control on one track changes ONLY that track: mute, solo, arm, fader,
   pan, send level/mute, insert bypass. Release the keys: the group follows
   again. The group on/off button (`setGroupActive`, suspend) stays and still
   switches the whole group off.
2. [REVERSED by the owner, 2026-11-20: Record stays a group attribute, in the dialogs, default masks and summaries; slice D was reverted] The groups bar, the group chips and the Edit Group / New Group dialogs no
   longer offer Record (arm) as a group attribute.
3. Each group row in `GroupsList.qml` has two readable icons: an eye (open =
   tracks shown, closed/crossed = hidden) and a chain link (linked = group
   on, broken = suspended), with tooltips "Show/Hide tracks" and "Group
   on/off". Today they are the text glyphs and unreadable.

Key choice and conflicts (checked on main, 2026-11-20):
| Place | Today | Effect on the choice |
|---|---|---|
| `MixModel::soloClick` | Ctrl = solo safe, Alt = solo all | Ctrl alone is taken |
| `ShellModel::armClick` | Ctrl = record safe, Shift/Alt = spread to selection | Ctrl alone taken; Shift alone taken |
| `ChannelStrip.qml` fader (`Fader.qml` l.84), pan drag/wheel | Ctrl = fine adjust, Alt = reset | Ctrl alone taken |
| `MixModel::muteClick` | Alt = mute all | Alt taken |
| keymaps `protools.json`, `logic.json`, `default.json` | `ctrl+shift+s`, `ctrl+shift+r` etc. are keyboard chords | Keyboard only; a pointer modifier never reaches the keymap router. No key binding added |
Decision: **Ctrl+Shift** (the Pro Tools group-override chord) is free as a
pointer modifier everywhere. Ordering rule: the Ctrl+Shift test comes BEFORE
the existing Ctrl test in `soloClick`, `armClick`, the fader and the pan, so
it never also toggles solo safe / record safe. With Ctrl+Shift the fader/pan
are NOT fine-adjust (fine stays Ctrl alone). Cost: no fine adjust on a lone
track while overriding; accepted.
Keyboard commands (`track.toggle_mute` on the selection) are unchanged.
Out of scope: a keyboard form of the override, Selection/Edit links (not
honoured yet), changing suspend.
Acceptance: with Ctrl+Shift held, mute/solo/arm/fader/pan/send/insert-bypass on
a grouped track leave every peer untouched in model, engine and UI; without it
behaviour is identical to today; one undo step per gesture as today.

## 2. Design  (visual-designer)
Two original SVGs in `ui/qt/icons/` (currentColor, as `ToolIconButton`'s
`Icon` recolours them per theme, so light and dark both work; licence note
in `ui/qt/icons/README.md`: original, GPL-3.0-or-later):
- `group-eye.svg` (open eye) and `group-eye-off.svg` (eye with a slash).
- `group-link.svg` (two chain links joined) and `group-link-broken.svg`
  (the same, gap between the links).
Distinct silhouettes (eye vs chain) so the two buttons are never confused.
Size 16 px in an 18x18 button. State colour: on = `Theme.textSecondary`,
hover `Theme.text`, hidden/suspended = `Theme.accent`-less dim
(`Theme.textTertiary`) so "off" reads at a glance. Tooltip via `Tip`.
A strip tooltip line "Ctrl+Shift: this track only" (section 6).
Acceptance: four SVGs exist, no font glyph in the two buttons.

## 3. Contracts and integrations  (architect + owner engineer)
No contract change, no protocol bump, no ADR number consumed. How the modifier
reaches each follow path:
- **Mute, solo, fader, pan, sends, insert bypass (model path).** The follow is
  in the UI: `EditController::submit_mix` calls `group_follow(snapshot, m)`.
  Add `submit_mix(const TrackMix&, GroupScope, why)` where
  `GroupScope{Linked, Alone}` (new header `ui/qt/src/group_scope.h`, a plain
  enum; default Linked so every existing caller is unchanged). Alone skips
  `group_follow` and sends one `SetMix`. `toggle_mute/solo/set_gain/set_pan`
  gain a defaulted scope parameter. `group_follow` (common/model) untouched.
- **Ride (fader) and pan hold (`mix_hold.cpp`, `mix_groups.cpp`).** Scope is
  latched at Touch (press) and kept until Release, so releasing the keys
  mid-drag cannot change who moves: `beginRide/beginPan` take the scope;
  `beginPeers()` is skipped when Alone (empty `ride_peers_`, no
  Touch/Move/Release to peers). Pan is not group-linked today: the hold only
  carries the scope (no-op now, tested). A wheel step uses its own event's
  modifiers.
- **Arm (engine path).** The engine expands arm peers inside
  `track.toggle_arm` (`session_commands.cpp`, `ArmPeers`). The existing
  free-form `CommandContext::argument` carries `"alone"`; the handler skips
  `arm_peers` for it. `contracts/api/.../command.h` (catalog, locked) is NOT
  edited; the argument is documented in the handler. An engine older than the
  UI ignores it and arms the group: UI and engine ship in one image, so no
  handshake. Rejected: a new command `track.toggle_arm_alone` (touches the
  locked catalog, needs a protocol bump and its own contract PR, no gain).
- **Track menu.** A QML menu cannot read modifiers. For a track in an active
  group `TrackMenu.qml` adds "Mute/Solo/Arm This Track Only" entries calling
  the same commands with scope Alone. Plain entries unchanged.
If review finds a contract change unavoidable: its own small PR first, with
ADR-0299 (ADR-0298 and protocol 103 belong to meter notation).
Acceptance: `contracts/CONTRACTS.lock` unchanged.

## 4. DAW core  (rt-engineer)
`session_commands.cpp` `track.toggle_arm` honours `argument == "alone"`
(control thread, not the audio thread; no RT change). Regression test first
(`engine/control/tests/`, beside `test_group_arm_overlap.cpp`).
Acceptance: arm with "alone" arms one track; without it, the group as before.

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)
N/A - no DSP or host change.

## 6. UI  (ui-engineer)
Modifier read: Control and Shift both set, one helper `overrideGroup(modifiers)`
(not repeated in QML).
- `ChannelStrip.qml` (Mix) and `TrackHeader.qml` (Edit): mute, solo, arm,
  fader press/drag/wheel, pan press/drag/wheel; pass modifiers through
  `muteClick/soloClick/armClick/beginRide/beginPan`.
- `SendSlot.qml`/`SendWindow.qml` send level/mute and `InsertSlot.qml` bypass:
  per-track and not group-linked today (grep to confirm); they stay
  single-track, a test proves a grouped track's send and bypass never touch
  peers; scope plumbing only if a follow path is found.
- `TrackMenu.qml`: "This Track Only" entries (section 3).
- [Owner kept Record in groups, 2026-11-20: this bullet is void, slice D reverted.] Groups bar, Record removal. `NewGroupDialog.qml` l.19 and l.27 drop
  `"record"`; `EditGroupDialog.qml` shows Record only when the group already
  carries arm (so it can be cleared, never set); default masks in
  `mix_groups.cpp` l.66, `session_model_track_groups.cpp` l.21 and l.133,
  `scenes/edit_groups_list.cpp` l.29: new groups link Volume, Mute, Solo.
  `groupSummaries` keeps printing "Arm" for a legacy group.
  Decision: **UI only**. `kGroupArm` stays in the model, session format,
  `group_peers` and `group_arm.cpp`: every saved session that links arm loads
  and behaves as saved (no format bump, no migration, no protocol change). The
  UI refuses to set the bit on (`setGroupAttribute("arm", true)` returns a
  reason) and still clears it. Removing the bit from the model would silently
  change the arm behaviour of saved sessions and need a format bump;
  rejected.
- Group row icons (`GroupsList.qml` l.158-192): replace the `SButton` text
  `●/○` (`groupActive`) and `◉/–` (`groupHide`) with a small icon button
  built like `ToolIconButton` (the `Icon` item, `Tip`), keeping the objectNames
  `groupActive<i>` / `groupHide<i>` so existing tests hold. A reusable
  `GroupIconButton.qml` (icon on, icon off, tip) keeps `GroupsList.qml` short.
Acceptance: `grep -n 'record' ui/qt/qml/NewGroupDialog.qml` shows no attribute
entry; a new group's `attrs` has no `kGroupArm`; no `●○◉` in `GroupsList.qml`.

## 7. Tests  (tester)
Labels per module (ADR-0007 s.7); no wall-clock waits.
- `ui/qt/tests/test_group_override.cpp` (new): Alone mute/solo/fader on a
  grouped track changes one track, one `SetMix`, one undo; Linked unchanged;
  overlap (track in two groups) Alone moves only the leader; ride latched at
  Touch (keys released mid-drag keep Alone); pan hold Touch/Move/Release sent
  for the touched track only (`test_mix_hold.cpp` pattern); wheel;
  Ctrl+Shift never toggles solo safe or record safe; Ctrl alone still does
  and still fine-adjusts.
- Mix and Edit: same assertions through `MixModel` and the Edit header path
  (`test_mix_edit_sync.cpp` style).
- Track menu entries exist only for a track in an active group.
- Engine: `test_group_arm_alone.cpp` (section 4).
- Group Record: new group has no arm bit; legacy session with arm bit loads,
  still arms peers, can be cleared, cannot be set from the UI
  (`test_group_manage.cpp` update).
- Row icons: QML test that `groupActive`/`groupHide` show the on/off icon
  names for active/suspended and shown/hidden, carry the tooltip text, and
  load the SVG (no missing-resource warning).
- Run `tools/micro-build.sh` (what the diff reaches); paste
  `tools/local-ci.sh --dry-run` in the PR.

## 8. QA  (tester)
Guitars group of 3: Ctrl+Shift mute one, solo one, arm one, drag fader, drag
pan, in Mix and Edit; plain click still moves all; the chain button still
silences the whole group; release keys mid-drag; legacy session with an
arm-linked group; eye and chain icons readable in light and dark theme.
Screenshots not committed; never against the owner's live engine.

## 9. Quality checks
RT audit of the engine handler (control thread only; call graph of
`Session::process` unchanged). No new threading: micro build is enough.
Files under ~500 lines: `mix_groups.cpp`, `mix_model.cpp`, `ChannelStrip.qml`
are large; split first in a separate commit (code-structure.md) and keep the
scope helper in `group_scope.h`. Docs: `ui/qt/icons/README.md` (licence),
shortcut table, `keymaps/README.md` note (pointer modifier), ADR-0287
follow-up note.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`, `design-faceplates.md`.

## 11. Dependencies and order
No contract PR. One feature, **one PR** (one context: the group controls in
Mix/Edit); slices on sub-branches, integrator merges.
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| A engine arm "alone" + test | rt-engineer | S | high | opus | gov-engine | main | engine/control/src/session_commands.cpp, tests |
| B scope plumbing: submit_mix, ride, pan hold, click helpers | ui-engineer | M | med | sonnet | gov-ui | main | ui/qt/src/{group_scope.h,edit_history_mix,mix_groups,mix_hold,mix_model,shell_model}.cpp |
| C QML: Mix, Edit, track menu, tooltips | ui-engineer | M | low | sonnet | gov-qml | B | ChannelStrip.qml, TrackHeader.qml, TrackMenu.qml |
| D Remove Record from group UI, legacy handling | ui-engineer | S | low | haiku | gov-norec | main | NewGroupDialog.qml, EditGroupDialog.qml, mix_groups.cpp, session_model_track_groups.cpp |
| F Group row icons (4 SVGs, GroupIconButton, GroupsList) | ui-engineer | S | low | haiku | gov-icons | main | ui/qt/icons/*.svg, README.md, GroupIconButton.qml, GroupsList.qml |
| E Tests | tester | M | low | sonnet | gov-tests | A,B | section 7 |
Order: A, B, D, F parallel; C after B; E last. D and F both touch
`GroupsList.qml`/group QML: the integrator merges F then D. Reviews pleno or
above. F is junior: if drawing the SVGs proves harder than S, re-grade to
pleno, do not stretch the slice.
Integrator: lead names one.
Single PR title: ui: Ctrl+Shift overrides the group on one track; groups drop Record; readable group icons

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Ctrl alone is taken (solo safe, record safe, fine) | Ctrl+Shift, tested before Ctrl |
| Fine adjust while overriding | Not available; accepted |
| Scope latched at press or per event for drags | Latched at press |
| Arm override over the wire | `argument="alone"` on `track.toggle_arm`, no contract change |
| Older engine ignores the argument | Same image; no handshake |
| Remove kGroupArm from the model | No, UI only; legacy loads, can be cleared |
| Sends/inserts follow groups? | Not today (confirm by grep in slice C); single-track, test proves it |
| Menu modifiers | Separate "This Track Only" entries |
| Icon colour for off states | `Theme.textTertiary`, no new colour |
| Unverified | Qt reports Ctrl+Shift as both flags on the owner's Linux keyboard layout; confirm in QA |

## 13. Done =
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
