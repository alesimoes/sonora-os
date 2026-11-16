# Plan: time.pitch.rest - Note Pitch panel: command id, key binding, pitched-only enable

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-11-15

Already on main (checked 2026-11-15, `git log origin/main --oneline -i --grep=pitch`):
#858 opens the panel from the Edit window playlist menu and sends Apply as
`sample.edit` with a ShellModel reply hook (`ui/qt/src/pitch_panel_controller.cpp`,
`pitch_panel_hookup.cpp`). Not done: a command id in the registry, a key binding,
and the "pitched regions only" enable (`canOpen()` is `available() && hasRegion()`;
the menu item is `command: "pitch"`, not a registry command). Only those remain.

## 1. Goal and user experience  (architect)
The user selects a region and runs Edit > Edit pitch... from the menu or a key.
The item is enabled only when the selected region holds pitched, monophonic
material; on drums, noise or polyphonic audio it is greyed with a tooltip reason.
Out of scope: engine render (ADR-0143, done), the Apply reply path (done), MIDI regions.
Acceptance: `ctest -L ui_qt -R pitch` shows the enable table (pitched on, drums off,
polyphonic off, no region off, engine without pitch edit off) and a keymap test that
`pitch.edit` resolves in both maps.

## 2. Design  (visual-designer)
N/A - no new screen; the menu item exists. Disabled tooltip text only.

## 3. Contracts and integrations  (architect + owner engineer)
- New registry entry `pitch.edit` (`CommandTarget::None`, "Edit the pitch of the
  selected region") in `contracts/api/include/sonora/command.h`. It is a UI-local
  command: no wire message, no session format change, so no protocol bump. Assumption:
  adding a table row is not a wire change; `ctest -L api` must confirm, otherwise the
  lead asks the architect for a version (80 is held for this).
- Key binding in `keymaps/protools.json` and `keymaps/logic.json`, `"verified": false`
  with the comment convention of the neighbours. Default: no key in either map (no
  published binding we can cite); reachable from the menu and the command palette.
  Bind only if the researcher finds a published one.
- ADR-0251 (short): command id, enable rule, no key by default; one line added to
  ADR-0143 Consequences. Reserved: ADR 0251; protocol none (80 held, expected unused);
  format none.
Acceptance: `tools/pre-pr.sh` clean; keymap tests green.

## 4. DAW core  (rt-engineer)
N/A - no engine change; the pitched test uses what the panel already has
(`PitchEditorModel` refuses unpitched and polyphonic material, as `segment_notes` does).
If the capture is too heavy for a menu-open check, the controller caches the verdict
per region id and invalidates on selection or edit.

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)
N/A - no processor change.

## 6. UI  (ui-engineer)
Route the menu item through the registry (`command: "pitch.edit"`), a handler in
`ui/qt/src/pitch_panel_hookup.cpp` registered with the ShellModel, and a
`pitchedRegion()` check replacing `hasRegion()` in `canOpen()`, with a reason string for
the tooltip. Keep each file under ~500 lines.
Deliverables: `ui/qt/src/pitch_panel_controller.{h,cpp}`, `ui/qt/qml/Main.qml`,
`contracts/api/include/sonora/command.h`, keymaps, ADR.
Acceptance: screenshots of the Edit menu scenes (`edit-pitch-off` and the enabled one)
regenerated under `docs/images`, opened and listed in the PR.

## 7. Tests  (tester)
Extend `ui/qt/tests/test_pitch_panel_entry.cpp` (enable table, reason strings) and
`ui/qt/tests/test_keymaps.cpp` (command resolves). Labels: `ui_qt`, `api`.
Acceptance: `tools/micro-build.sh` output pasted in the PR.

## 8. QA  (tester)
Sung-vocal region: item on, panel opens, Apply sends `sample.edit`. Drum region: item
off with reason. Engine without pitch edit: item hidden.

## 9. Quality checks
Not RT path. Reviewer focus: the enable check must not block the UI thread on a long
analysis (cache). Docs: ADR-0143 line.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`, `gates-and-checks.md`,
`design-faceplates.md` (no brand names in key comments).

## 11. Dependencies and order
The registry row is a table row only, so it ships in the same PR (no separate contract
PR).
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| command row + keymaps + ADR-0251 | ui-engineer | S | med | sonnet | pitch-rest/cmd | main | command.h, keymaps/*.json, brain/decisions |
| enable rule + menu routing + tests + screenshots | ui-engineer | M | low | sonnet | pitch-rest/ui | main | ui/qt/src, Main.qml, tests, docs/images |
Integrator: ui-engineer (one agent does both).
Single PR title: time.pitch.rest: pitch.edit command and pitched-region enable

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Does a command.h row need a protocol bump? | No (UI-local); confirm with `ctest -L api` |
| Key binding | none until a published one is cited |
| Verdict cost on menu open | cache per region id |

## 13. Done =
- [ ] contract row merged with the PR
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
