# Keymap audit, 2026-11-20: Pro Tools and Logic profiles against the recorded reference

Owner request: take the whole list of commands Pro Tools and Logic document and
check our key map. Docs only; no keymap or code changed here.

## Sources and what this is

- Reference: `brain/research/protools-logic-key-bindings.md` (vendor guides:
  Avid Pro Tools Shortcuts Guide, Apple Logic Pro 12.3 *Key commands*; its
  sections 1, 2, 5 and 8). That note is "what the specification says"; nothing
  here was measured on Pro Tools or Logic (ADR-0004; neither is available).
- Ours: `keymaps/protools.json` (137 bindings), `keymaps/logic.json` (82),
  `keymaps/default.json` (13), as on `origin/main` at 98d5d2caa.
- Catalog: `contracts/api/include/sonora/command.h` (command ids grepped).
- Enforced today: `ui/keymap/tests/test_keymap_coverage.cpp`. Every row of its
  `kDocumented` table whose command exists must resolve in the profile; a row
  whose command is not in the catalog is printed as `pending`, never failed.
  It does not test conflicts, the `verified` flag, or reference keys absent from
  its own table.
- What the reference list is not: it is a curated subset (about 55 Pro Tools and
  50 Logic keys), not the full vendor shortcut tables. Reference keys outside
  it (for example Pro Tools numeric-keypad Window shortcuts beyond the ones we
  bind, or Logic's many Mixer/Score keys) were not audited. Open question.
- In flight: branch `fix/ui-delete-and-split-keys` (another agent) adds
  `delete -> edit.clear` to `protools.json`, leaves Backspace unbound on
  purpose, and touches Ctrl+E (split) handling in `ui/qt/src/edit_separate.cpp`.
  It is not merged; this audit counts Delete as a gap and marks it "in flight".

Categories: (1) reference key, command exists, no binding; (2) reference key,
command missing in the catalog; (3) disagreement or conflict; (4) `verified:
false`; (5) owner-reported keys.

Counts:

| Profile | (1) unbound, command exists | (2) command missing | (3) conflicts/disagreements | (4) verified:false | (5) owner keys |
|---|---|---|---|---|---|
| Pro Tools | 2 (Delete in flight, Backspace undetermined) | 14 rows | 8 | 28 | 3 |
| Logic | 2 (numpad period Pause, Shift+period) | 11 rows | 8 | 14 | 3 |

## 1. Pro Tools

### 1a. Category (1): documented, command exists, not bound

| Key | Pro Tools meaning | Our command | State |
|---|---|---|---|
| `delete` | Clear (Edit > Clear; Avid lists Cmd/Ctrl+B, and Delete is the habitual key) | `edit.clear` | Unbound on main; in flight on `fix/ui-delete-and-split-keys`. Reference note has no Avid citation for the bare Delete key in Pro Tools (it cites it for Logic only): citation still to find. |
| `backspace` | Same family as Delete on Windows keyboards (not cited in our reference) | `edit.clear` | Unbound; owner wants Backspace left alone (see section 5). |

Every other Pro Tools key in the reference whose command exists is bound and
covered by `test_keymap_coverage.cpp` (transport, edit modes, tools incl.
`ctrl+1..7`, zoom, nudge, edit menu, focus letters, the four `shift+r/s/m/i`
track toggles, `alt+shift+d` Duplicate Tracks).

### 1b. Category (2): documented, command not in the catalog (feature gaps)

Ordered by importance for an editing/mixing engineer.

| Key | Pro Tools meaning | Missing command | Test lists it? |
|---|---|---|---|
| `ctrl+t` | Trim Clip to Selection | `edit.trim_to_selection` | yes (pending) |
| `ctrl+m` | Mute/Unmute Clips | `clip.toggle_mute` | yes (pending) |
| `ctrl+shift+e` | Insert Silence | `edit.insert_silence` | yes (pending) |
| `shift+f4` | Enable Snap to Grid while in another edit mode | `edit.toggle_snap` | not in test table |
| focus `1`..`5` | Recall zoom memories 1-5 (needs an argument command) | `zoom.recall_preset` | no |
| focus `6`..`9` | Play to/from edit start/end | none | no |
| focus `[` / `]` | Play edit / timeline selection | none | no |
| focus `l` / `'` | Move edit insertion to previous / next edit | `edit.insertion_previous_edit`, `_next_edit` | no |
| focus `p` / `;` | Real semantics "move edit insertion to previous/next track"; we bind `track.select_previous/next` (approximation) | `edit.insertion_previous/next` (track) | no |
| focus `y` `u` `i` `h` `j` `k` | Move/snap clip start, sync, end to timecode or play position | none | no |
| focus `q` `w` `o` `0` | Display/convert timeline and edit selection | none | no |
| focus `n` | Insertion follows playback | none | no |
| focus `m` `,` `.` `/` | Nudge play | none (only `,`/`.` bound, as nudge, unverified) | no |
| `ctrl+alt+2`, `ctrl+alt+3` | Focus Clip List / Groups List | `focus.clip_list`, `focus.groups_list` (only `focus.commands` exists) | no |

Note on the test table: its row `ctrl+f -> edit.fade_dialog` is stale. The
command that exists is `edit.fades`, and `protools.json` binds `ctrl+f` to it,
so the test keeps printing it as `pending` and never checks it. The row
`ctrl+shift+p -> transport.toggle_quickpunch` is also stale: the command is
`transport.toggle_quick_punch`, bound and checked by the earlier row. Neither is
a bug in the keymap; both are gaps in the enforcement (rename the rows).

### 1c. Category (3): disagreements and conflicts

| Our key | Our command | Problem | Source |
|---|---|---|---|
| `shift+2` | `track.toggle_arm` 2 | Collides with Pro Tools "Bypass inserts A-E on selected tracks" | reference 1.8 |
| `shift+3` | `track.toggle_arm` 3 | Collides with "Bypass inserts F-J" | reference 1.8 |
| `shift+4` | `track.toggle_arm` 4 | Collides with "Mute sends A-E" | reference 1.8 |
| `shift+5` | `track.toggle_arm` 5 | Collides with "Mute sends F-J" | reference 1.8 |
| `ctrl+q` | `app.quit` | Not in Avid's guide (macOS convention only) | reference 1.6 |
| `grave` | `edit.mode.next` | On Pro Tools 12.5 (PT-C) the same key is "Move edit insertion to next edit" with focus on; later versions moved that to `'` | reference 1.2 |
| `a s d f g b p ; e z x c v r t` (focus letters) | trim, fade, separate, track, zoom, edit ops | Bound unconditionally; in Pro Tools they work only with Commands Keyboard Focus on. Typing letters in a name field or elsewhere is the risk; `focus` is carried in the JSON, enforcement is the UI's | reference 3 |
| `comma`, `period` | `nudge.back/forward` | Avid documents them for nudge in focus mode; marked unverified; also occupy Commands Focus nudge-play keys | reference 1.5 |

Mouse-modifier overlap: none of our Pro Tools keyboard chords uses a bare
modifier alone, so Ctrl+click (solo/record safe), Alt+click (solo all) and the
planned Ctrl+Shift group override (`planning/plans/ui.group_override_modifier.md`,
click only, keyboard form out of scope) do not collide with a binding. The
override has no keyboard equivalent on purpose.

Internal duplicates: none found (the loader refuses duplicate chords).

### 1d. Category (4): `verified: false` in `protools.json` (28)

Transport and record modes: `alt+k` input only, `ctrl+k` pre/post-roll,
`ctrl+shift+p` QuickPunch, `ctrl+shift+t` TrackPunch, `alt+l` loop record,
`numpad_7` click, `numpad_8` count off, `ctrl+alt+0` varispeed reset (ours).
Edit and navigation: `tab`, `ctrl+tab` clip boundary, `ctrl+u` Strip Silence,
`comma`, `period`. File and windows: `ctrl+shift+s` Save As, `ctrl+equal`
Mix/Edit, `ctrl+numpad_1` Transport, `ctrl+numpad_5` Memory Locations,
`numpad_enter` New Memory Location, `numpad_period <digits> numpad_period` recall
(a sequence), `ctrl+q`. Tracks and clips: `ctrl+g` group, `cmd+backslash` and
`cmd+alt+backslash` playlists (these two use the `cmd` modifier in a Pro Tools
profile; the README says `cmd` is the Mac key on Logic, so check how the loader
maps it here: open question), `ctrl+shift+i` import audio, `ctrl+shift+n` new
track, `ctrl+alt+shift+g` ungroup, `ctrl+alt+l` loop clip, `ctrl+shift+r` rename.

## 2. Logic

### 2a. Category (1): documented, command exists, not bound

| Key | Logic meaning | Our command | Note |
|---|---|---|---|
| `numpad_period` | Pause | none exact (`transport.stop` would stop, not pause) | no Pause command: effectively category (2) |
| `shift+period` | Fast Forward (Forward is `period`) | `transport.fast_forward` | We bind `period` to it; the real split needs `transport.rewind_fast` / `transport.forward` (see 2b) |

All other reference keys with an existing command are bound (transport, edit,
zoom, nudge, `m`, `s`, `ctrl+r`, `ctrl+i`, `up`, `down`, `delete`).

### 2b. Category (2): documented, command missing

| Key | Logic meaning | Missing command | Test lists it? |
|---|---|---|---|
| `cmd+g` | Toggle Snap to Grid | `edit.toggle_snap` | yes (pending) |
| `q` | Quantize | `edit.quantize` | yes |
| `alt+pageup` | Set Previous Tool or Edit Mode (partner of our `alt+pagedown`) | `tool.previous` | yes |
| `l` | Loop Regions on/off | `region.toggle_loop` | yes |
| `ctrl+m` | Mute Notes/Regions/Cells/Folders | `clip.toggle_mute` | yes |
| `shift+period`, `shift+comma` | Fast Forward / Fast Rewind (distinct from Forward/Rewind) | `transport.rewind_fast`, `transport.forward` | one row |
| `t` then letter | Tool menu (P pencil, E eraser, I scissors, Y zoom ...) | `tool.show_menu` plus tools Fade, Marquee, Flex, Gain, Quantize, Eraser, Scissors, Join ... | no (needs sequences) |
| `ctrl+alt+cmd+1..3` | Recall Zoom 1-3 | `zoom.recall_preset` | no |
| `ctrl+z` family, `shift+z` | Toggle zoom focused track, Navigation Snapshot | none | no |
| `cmd+alt+t` | Split at locators or marquee | no distinct command (we bind `cmd+t`, split at playhead) | no |
| `ctrl+cmd+i` | Insert silence | `edit.insert_silence` | no |

### 2c. Category (3): disagreements and conflicts

| Our key | Our command | Problem | Source |
|---|---|---|---|
| `ctrl+alt+0` | `transport.varispeed` 1 | Logic "Set Nudge Value to 10 ms" | reference 2.4 (family `ctrl+alt+m/b/d/t/f/h/s/1/0`) |
| `ctrl+alt+m` | `track.step_automation_mode` | Logic "Set Nudge Value to Bar" | reference 2.4 |
| `ctrl+alt+t` | `automation.thin` | Logic "Set Nudge Value to Tick" | reference 2.4 |
| `period` | `transport.fast_forward` | Logic's Period is Forward, not Fast Forward | reference 2.1 |
| `z` | `zoom.fit_selection` | Logic's Z is a toggle (selection / all); `zoom.toggle` is closer | reference 2.3 |
| `escape` | `tool.select` | Ours; Apple's guide has no Esc tool binding (T twice returns to Pointer) | reference 2.5 |
| `alt+shift+d` | `track.disarm_all` | Close to window-local "Deselect All (Option-Shift-D)" in the event editor | reference "Found while applying" |
| `ctrl+alt+2/3/4`, `ctrl+f1..f5` | tools, edit modes | Ours, no Logic counterpart (Logic has no Scrubber, Slip/Spot) | reference 2.5, 2.6 |

The first three are new findings: the reference lists the nudge-value family
but the 2026-10-12 corrections only checked `ctrl+alt+1` of it, and later
bindings (`varispeed`, `step_automation_mode`, `thin`) landed on three more
members. Whether they matter depends on a nudge-value command existing:
`nudge.value.next` is in the catalog but no direct "set nudge to X" command is.
Mouse-modifier overlap: none (see 1c).

### 2d. Category (4): `verified: false` in `logic.json` (14)

`cmd+u` cycle from selection, `ctrl+alt+p` punch selection, `ctrl+alt+0`
varispeed reset (ours), `k` click, `shift+k` count-in, `cmd+shift+s` Save As,
`x` Mixer, `o` Loop Browser, `e` Event List, `cmd+shift+i` import audio,
`alt+cmd+n` new tracks, `cmd+backspace` delete track, `shift+return` name
track, `shift+n` name region.

## 3. Default profile

`keymaps/default.json` (13 bindings) is Sonora's own and has no vendor
reference: Space toggles record, `1`..`8` arm, `a` arm all, `ctrl+g`, `q` quit.
Not audited against a reference; nothing to compare.

## 4. Keys the owner reported

| Key | Expected | State on main | Note |
|---|---|---|---|
| Backspace plays | intended (owner) | no binding in either JSON; `ui/keymap/src/keymap.cpp` knows the name only. Where "Backspace plays" is implemented was not found in the keymap files; it is not a profile binding. Not determined | verify before relying on it |
| Delete deletes (Clear) | `edit.clear` | Pro Tools: unbound (gap); Logic: `delete -> edit.clear` bound | fix in flight on `fix/ui-delete-and-split-keys`; do not duplicate |
| Ctrl+E splits | `edit.separate_at_selection` | Pro Tools: bound (`ctrl+e`, also focus `b`); Logic: `cmd+t` | in flight branch also changes `ui/qt/src/edit_separate.cpp`, not the binding |

## 5. Suggested follow-ups (not done here)

1. Land the Delete binding (in flight).
2. Rename the two stale rows in `test_keymap_coverage.cpp`
   (`edit.fade_dialog` -> `edit.fades`, `transport.toggle_quickpunch` ->
   `transport.toggle_quick_punch`) so they are checked, and add the owner keys
   and the unbound Pro Tools set `shift+f4` once `edit.toggle_snap` exists.
3. Add the catalog commands in priority order: `edit.trim_to_selection`,
   `clip.toggle_mute`, `edit.toggle_snap`, `edit.insert_silence`,
   `zoom.recall_preset`, `tool.previous`.
4. Decide the three Logic nudge-family collisions (move `ctrl+alt+0`, `+m`, `+t`
   or accept) once a nudge-value command exists.
5. Cite Avid for bare Delete and Backspace = Clear, and quote Apple/Avid for the
   28 + 14 unverified bindings.

## 6. Not determined

- Full vendor tables beyond the curated reference list (see Sources).
- Where Backspace-plays lives and whether Pro Tools documents Backspace = Clear.
- Pro Tools shortcuts on Windows versus Mac for the `cmd+` rows in `protools.json`.
- Nothing was measured on Pro Tools or Logic; every statement is "what the
  vendor documentation says" via the reference note, plus our own file contents.
