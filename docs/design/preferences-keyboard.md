# Preferences > Keyboard - visual and behaviour spec

Owner question, 2026-11-20: "this should be in the Preferences, where is it?"
about the keyboard shortcuts. Answer today: the profile is chosen only from the
**Keys** button in the footer (`Main.qml`, `profilePanel`). Preferences has tabs
Audio, Session, Display, Editing and Assistant, and no keyboard tab. Nothing lists
the commands, shows a key's current chord, or lets an operator change one.

Sources read: `brain/research/2026-11-20-keymap-audit.md`, `keymaps/README.md`,
`keymaps/{protools,logic,default}.json`, `ui/keymap/` (`keymap.h`, `key_sequence.h`),
`ui/qt/src/keymap_profiles.h`, `ui/qt/src/key_router.h`, `ui/qt/src/qt_keys.cpp`,
`ui/qt/qml/PreferencesWindow.qml`, `ui/qt/qml/Main.qml` (Keys panel),
`contracts/api/include/sonora/command.h`. No keymap plan exists in
`planning/plans/` for this tab; the navigation plan
(`ui.editing.navigation_keys.md`) is the only one that touches keys, and its
sequence work has landed (ADR-0295).

Rules: `.claude/rules/design-faceplates.md`, skill `faceplate-design`. Text only:
no image is committed. Every drawing is original (system UI font through
`Theme.fontFamily`, no icon file), so there is no licence to note beyond that.
No logo, model number or artist name. The unit is "Sonora". Profile names
(see decision D1) are the ones the keymap files carry today.

## 0. Corrections to the audit (main at 09df75051)

The audit (2026-11-20) was written before two changes landed. Its sections 1a,
4 and 5.1 are stale:

| Item | Audit says | Main now |
|---|---|---|
| Delete in Pro Tools | unbound, "in flight" | `delete` -> `edit.clear`, `protools.json:180` (e2fc01451) |
| Backspace | unbound, "undetermined" | `backspace` -> `transport.toggle_play`, origin `sonora`, `protools.json:184` (dfbea334b) |
| Logic Delete | bound | still bound, `logic.json:109` |
| Logic Backspace | unbound | still unbound; `test_keymap.cpp:733` pins it to none |
| Default profile | not audited | neither Delete nor Backspace (`default.json`) |

Stale test rows (audit 1b note), still open: `test_keymap_coverage.cpp` names
`edit.fade_dialog` (should be `edit.fades`) and `transport.toggle_quickpunch`
(should be `transport.toggle_quick_punch`); both are printed as pending and
never checked.

Two facts the audit did not have:

- **Digit keys on Windows.** `qt_keys.cpp` decodes the digit row by the XKB
  keycode, and `qt_scan_codes_are_xkb()` is true only for `xcb` and `wayland*`.
  On any other platform the digit row is not decoded at all (`qt_keys.cpp:160`,
  `:216`). The track-arming keys `shift+1`..`shift+8` and every digit capture in
  this tab depend on it. If the owner's Windows build is used for sessions, the
  Windows key path must be fixed before capture can be trusted (see D12).
- **Sequences are not called `key_router_sequences`.** The names in code are
  `KeyMap::sequences()` (`keymap.h`), `ui/keymap/include/sonora/key_sequence.h`,
  and `KeyRouter`'s `RouteResult::Pending` / `Cancelled` (`key_router.h`). The
  grammar is in `keymaps/README.md`, "Key sequences (ADR-0295)".

## 1. Placement

- **Preferences > Keyboard** is a new sixth tab after Assistant. It holds the
  whole editor described here.
- **Keys** footer button stays as the quick switcher (the profile list only). Its
  panel gets one extra row, "Edit shortcuts...", which opens Preferences on the
  Keyboard tab. Nothing else in the footer changes.
- **Setup menu** gets a "Keyboard..." row beside "Preferences" (the menu source
  is not checked by this spec; the ui-engineer finds it).
- `window.preferences` stays as it is. The tab is opened from the QML side
  (`session` property, UI only), so **no contract change** is needed for the
  entry point (decision D8 covers the sequence work that does need one).

Width: the window is 440 px and its five tabs are `5 x 80 + 4 x gap`. A sixth tab
does not fit at 80 px. Decision D6: the whole Preferences window goes to **520 px**
wide, so every tab keeps its layout and the key table has room.

File size: `PreferencesWindow.qml` is already 499 lines, over the 500-line
guideline once one tab is added. The keyboard page goes in its own file and is
loaded through the same `Loader` pattern as `AssistantPage` (lines 453-457).

## 2. Layout (520 px wide, content width 496 px at 1x)

```
+------------------------------------------------------------------+
| Preferences                                               [x]    |  title row 22
| [Audio][Session][Display][Editing][Assistant][Keyboard]          |  tabs 80 x 26
|------------------------------------------------------------------|
| KEY MAP                                                          |  Overline
| (Pro Tools)  (Logic)  (Default)  (Pro Tools copy)                |  Flow, 24 px
| refused: protools-x.json:12 "ctrl+x": not in this build's list   |  only if refused
|                                                                  |
| KEY LIST                                                         |
| [ Filter by name or key ...                              ]       |  field 496 x 24
| [All][Unbound][Conflicts][Sequences][Unverified][Sonora]         |  chips 24 px
| TRANSPORT                                                        |  group head 20
|   Play                  space            transport.toggle_play   |  row 24
|   Record               ctrl+space        transport.record        |
| EDIT                                                             |
|   Clear                 delete           edit.clear              |
|   Separate at selection ctrl+e           edit.separate_at_sel... |
|   Trim to selection     (no key)         edit.trim_to_selection  |  unbound state
|   ...                                    (scrolls, 260 px)       |
|------------------------------------------------------------------|
| Clear                                                   Engine   |  detail 496 x 96
| edit.clear - origin: vendor - verified - Focus: always           |
| Key: Delete     [Change key] [Remove key] [Restore default]      |
| Capture: press the new key, Esc cancels.                         |  only while capturing
| Ctrl+B is already Clear.  [Reassign]  [Cancel]                   |  only on conflict
|------------------------------------------------------------------|
| [Export...]  [Import...]  [Reset profile]                        |  24 px
| Keys kept in ~/.config/sonora/keymap; copies in                  |  tertiary text
| ~/.config/sonora/keymaps/                                        |
+------------------------------------------------------------------+
```

## 3. Controls

Parameter id = the QML `objectName`, or the command id for a key row. Range and
taper are "n/a" where the control is not continuous. Px are at 1x.

| control | id | range | unit | taper | px at 1x | colour token |
|---|---|---|---|---|---|---|
| tab "Keyboard" | `prefTab_keyboard` | tab | - | - | 80 x 26 | SButton (active lit) |
| profile button | `prefKeyProfile_<slug>` | the profiles listed by `list_profiles()` | - | - | Flow, min 88 x 24 | `Theme.text`; active: SButton active; refused: disabled |
| refusal line | `prefKeyRefusal` | text, one line per refused profile | - | - | 496 x auto | `Theme.caution` |
| filter field | `prefKeyFilter` | 0-64 characters | text | - | 496 x 24 | `Theme.text`; placeholder `Theme.textTertiary` |
| filter chip | `prefKeyFilter_<all|unbound|conflicts|sequences|unverified|sonora>` | one of six, exactly one lit | - | - | 80 x 24 | SButton active |
| command list | `prefKeyList` | 212 rows max (catalog size) | rows | - | 496 x 260, row 24 | rows `Theme.text`; secondary `Theme.textTertiary` |
| group head | `prefKeyGroup_<name>` | one per group (section 4.2) | - | - | 496 x 20 | Overline, `Theme.textTertiary` |
| key chip | `prefKeyChip` | the chord as written, e.g. `ctrl+shift+s` shown `Ctrl+Shift+S` | - | - | min 96 x 20 | text `Theme.text`, border `Theme.borderStrong` |
| origin mark | `prefKeyOrigin` | vendor / sonora / unverified / not in build | - | - | 12 x 12 | vendor `Theme.textTertiary`; sonora `Theme.textSecondary`; unverified `Theme.caution`; not in build `Theme.textTertiary` (struck) |
| change key | `prefKeyChange` | - | - | - | 96 x 24 | SButton |
| remove key | `prefKeyRemove` | - | - | - | 96 x 24 | SButton |
| restore default | `prefKeyRestore` | - | - | - | 120 x 24 | SButton |
| capture line | `prefKeyCapture` | text | - | - | 496 x 20 | `Theme.caution` |
| conflict line | `prefKeyConflict` | text | - | - | 496 x auto | `Theme.alarm` |
| reassign / cancel | `prefKeyReassign`, `prefKeyCancel` | - | - | - | 96 x 24 | SButton; reassign `Theme.alarm` text |
| export | `prefKeyExport` | - | - | - | 96 x 24 | SButton |
| import | `prefKeyImport` | - | - | - | 96 x 24 | SButton |
| reset profile | `prefKeyReset` | - | - | - | 120 x 24 | SButton |
| footer path | `prefKeyPath` | text | - | - | 496 x auto | `Theme.textTertiary` |

Tokens used exist already in `PreferencesWindow.qml`: `Theme.panel`, `Theme.text`,
`Theme.textSecondary`, `Theme.textTertiary`, `Theme.caution`, `Theme.alarm`,
`Theme.borderStrong`, `Theme.shadow`, `Theme.radius`, `Theme.space1`..`space4`,
`Theme.fontFamily`, and the text sizes `Theme.textOverline`, `textCaption`,
`textSmall`, `textBody`, `textTitle`. One new token is needed for the selected
row: `Theme.rowSelected` (a fill over `Theme.panel`), to be added to the `Theme`
singleton by the ui-engineer. No colour is taken from any other product.

Minimum hit target is 24 px (`faceplate-design` step 4). The existing Preferences
buttons are 22 px high (`PreferencesWindow.qml`, e.g. lines 99, 144, 265); the
new tab uses 24 px. Those older buttons are noted, not changed here.

## 4. Behaviour

### 4.1 Profile choice

- The list is `list_profiles()` (keymap_profiles.h): built-in default, then every
  `*.json` in the keymap folder and in the user folder (section 7.2, `keymap_profiles.cpp`).
- Choosing a profile calls the same path as the Keys panel (`shell.useProfile`):
  the essentials check and repair run, and the chosen file is remembered in
  `$XDG_CONFIG_HOME/sonora/keymap`. A refused file cannot be chosen; its reason is
  on the refusal line.
- The active profile is lit. The Keys menu and this tab show the same list.

### 4.2 Command list

- One row per command in `command_catalog()`, 212 at this commit. Each row shows:
  the human name (the catalog `help` text), the chord as bound (or "no key"), and
  the origin mark. The command id and domain (Engine or Interface) show in the
  detail panel, not the row.
- Grouping is by the id prefix before the first dot. Prefix to group map (first
  draft; counts from the catalog at this commit):

  | Group | prefixes | count |
  |---|---|---|
  | Transport | transport | 27 |
  | Tracks | track | 36 |
  | Edit | edit | 30 |
  | Clips and samples | clip, region, sample | 23 |
  | Tools and modes | tool | 8 |
  | Zoom | zoom | 7 |
  | Nudge | nudge | 3 |
  | Markers and loops | marker, loop | 4 |
  | Groups, comping, automation | group, folder, vca, comp, automation | 15 |
  | Mix and plugins | mix, plugin | 14 |
  | Devices and timing | latency, devices, audio, sync, meters, engine, pitch, tempo | 17 |
  | Windows and focus | window, focus | 16 |
  | Session and app | app, session | 12 |

  (A few ids have a second dot, e.g. `edit.mode.next`; they group by the first
  segment. Counts from the grep of `command.h`; the implementer checks them.)
- Groups are collapsible. Empty groups under a filter are hidden.

### 4.3 Filter and search

- The field matches case-insensitively, on the human name, the command id, and
  the chord text (typing `ctrl+e` finds Separate; typing `edit.` lists Edit).
- Chips narrow the list, one at a time (exactly one lit):
  - **All**: every command.
  - **Unbound**: commands with no chord in the active profile.
  - **Conflicts**: chords that cannot be used as they are (section 4.5, the
    sequence-prefix case and any duplicate created while editing).
  - **Sequences**: rows whose key is a sequence (`numpad_period <digits> numpad_period`).
  - **Unverified**: `"verified": false` bindings.
  - **Sonora**: `"origin": "sonora"` bindings (chords we chose).
- Chips and filter combine: a filter and a chip both apply.
- Limit: the audit's semantic collisions (for example `shift+2` arms track 2 but
  is Pro Tools' Bypass for inserts A-E) are not duplicates, so the Conflicts chip
  does not catch them. They show as a note in the detail panel from the binding's
  `comment` text. A structured "collides with" field would be a schema change
  (`keymaps/README.md`), not made here.

### 4.4 Detail panel and remapping

- Selecting a row fills the detail panel: name, id, domain, group, chord, origin,
  verified flag, focus (`always` or `Commands Keyboard Focus`), the binding's
  `comment`, and "in this build" or "not implemented in this build" (from the
  engine's Hello list, `implemented_commands`).
- **Change key**: capture mode.
  - The next chord is decoded by `qt_key_input()` and named by `KeyMap::chord_to_string()`.
  - Esc cancels the capture. Esc is reserved and cannot be bound (it cancels a capture
    and a sequence everywhere).
  - Shown in the capture line: "press the new key, Esc cancels".
  - A key the window cannot place ("that key means nothing here", `qt_keys.h`) is
    refused with the same words; capture stays open.
  - Confirm is immediate for a single chord.
- **Conflict**: the captured chord is already bound in this profile, or it is the
  first chord of a sequence, or it would make a sequence impossible.
  - Message: "Ctrl+B is already Clear." (names the command the chord has now).
  - Buttons: **Reassign** (the other binding loses the chord and shows "no key")
    and **Cancel**. Nothing is written until one is chosen.
- **Essentials guard** (`KeyMap::reaches()`, `essential_commands()`): removing or
  reassigning the last chord that reaches a group that records, stops or quits is
  refused: "This is the only key that records. Bind another first." Decision D7.
- **Remove key**: unbinds the command; the row shows "no key". Same essentials guard.
- **Restore default**: puts back the chord the profile file has for this command
  (its base profile for a copy). For a command with no base chord, the row returns
  to "no key".
- **Where changes go**: a shipped profile is never written. The first change to
  one saves a copy to the user folder as `<name> copy.json` (section 7.2), switches to
  it, and says so on the status line: "Changes kept in a copy of <base>."
  Writes use temp-file plus rename, as `remember_profile()` does; a failed write
  keeps the old file and shows the reason.
- A changed binding written to a copy is `"origin": "sonora"` with a comment
  "Changed by the operator; was <old chord>". `verified` is removed, since
  `sonora` origin cannot carry it (`keymap.h` rules).

### 4.5 Sequences

- Shown in the list like any binding, with a "seq" tag. `<digits>` is shown as
  "one or more keypad digits"; the sequence is never shown with a raw placeholder.
- v1 (this slice): sequences are read-only, with Change key disabled and the
  reason "Sequences are edited in the file for now" (D9).
- v2 (decision D9, default): capture a sequence chord by chord; Return ends it,
  Esc cancels; the pending text shows as it does on the status line ("Recall: 12_").
  A sequence must not start with a single-chord binding and must not prefix another
  sequence (the loader's rules, `keymaps/README.md`). The capture line shows the
  conflict with the loader's words.

### 4.6 Export and import

- **Export**: writes the active profile as JSON (`name`, `comment`, `bindings`)
  to a path the operator picks. Writes only that file. The export is the file the
  loader reads, so it round-trips.
- **Import**: reads a file and validates it with the same loader used at start-up
  (`KeyMap::load_string`, with the file name as origin). Nothing is written before it
  passes.
  - Passes: the name is shown in an editable field, defaulting to the file's `name`;
    a name already in use gets " (imported)". Saved to the user folder, then offered
    in the profile list.
  - Refused: the message names file, line, key and reason, e.g.
    `copy.json:12 "ctrl+x": command "foo.bar" is not in this build's command list`.
    The import is refused whole; nothing is saved.
- **Reset profile**: for a copy, deletes its changes by re-copying its base; for a
  shipped profile it is disabled (there is nothing to reset). Asks once: "Reset
  <name> to its file? N changes are lost." Confirm and Cancel buttons.

### 4.7 Defaults for Delete and Backspace (owner rule)

Owner rule, 2026-11-20: **"Delete is Delete, Backspace plays."** Delete clears the
selection (`edit.clear`). Backspace plays like Space (`transport.toggle_play`).
Applied to every profile:

| profile | `delete` | `backspace` | change |
|---|---|---|---|
| Pro Tools | `edit.clear` (vendor) | `transport.toggle_play`, origin `sonora` | none (on main) |
| Logic | `edit.clear` (vendor) | none | add `backspace` -> `transport.toggle_play`, origin `sonora` (D2) |
| Default | none | none | add `delete` -> `edit.clear` and `backspace` -> `transport.toggle_play`, origin `sonora` (D3) |

Consequences the ui-engineer must test:

- In any text field (rename, filter, Preferences value fields, the loop-folder
  field, the capture line), Backspace and Delete edit the text and do not reach the
  key router. How the global key filter yields to a focused text input was not
  verified in this spec; it is a test to add, not an assumption.
- `test_keymap.cpp:731-733` pins Logic `backspace` to none; it changes with D2.
- `built_in_default()` in `keymap.cpp` must match `default.json` (`test_keymap`
  asserts equality), so both change together.

## 5. States

| state | when | what the operator sees |
|---|---|---|
| profile refused | file does not load (bad JSON, unknown command, bad chord, duplicate chord, sequence error) | the file in the list with "refused: file:line key: reason" in `Theme.caution`; not choosable; at start-up the built-in default runs and the footer keeps the refusal line |
| unknown command | a profile names an id not in `command_catalog()` | refused as above; reason names the id |
| command not in this build | catalog has it, no handler in this build | row struck, origin mark "not in build"; pressing it shows "not implemented in this build" on the status line |
| engine not reporting | no Hello yet, or an engine with no list | "in this build" column reads "unknown until the engine answers"; everything else still works (the keymap is interface side) |
| unbound | no chord in the profile | "no key" in `Theme.textTertiary`; Change key is the primary action |
| unverified | `"verified": false` | origin mark `Theme.caution`; detail says "not confirmed against the application's documentation" |
| sonora key | `"origin": "sonora"` | origin mark `Theme.textSecondary`; detail says "a Sonora key: the application has none for this command" |
| focus-only | `"focus": "commands"` | row tag "focus"; detail says "runs only while Commands Keyboard Focus is on" |
| sequence | key is a sequence | "seq" tag; read-only in v1 (4.5) |
| conflict | editing creates a duplicate or prefix clash | conflict line in `Theme.alarm` with Reassign / Cancel |
| essential guard | the change would leave a record, stop or quit group unreachable | refusal line in `Theme.alarm`; nothing changes |
| capture waiting | Change key pressed | capture line in `Theme.caution`; list dimmed to 50% |
| key cannot be placed | the window cannot decode the key | "that key means nothing here" on the capture line; capture stays open |
| empty search | filter matches nothing | "No command matches "<text>". Clear the filter." with a Clear button |
| write failed | copy or export cannot be written | reason in `Theme.alarm`; the old file stays |
| import refused | file does not validate | file, line, key, reason; nothing written |
| user folder missing | `~/.config/sonora/keymaps/` absent | created on first write; if that fails, "copies cannot be saved here" and the shipped profiles stay read-only |

## 6. Keyboard use of the tab itself

- Tab moves between the profile buttons, the field, the chips, the list, and the
  detail buttons. Up and Down move the selected row; Home and End go to the first
  and last row; Enter starts Change key.
- The tab itself is reachable from the keyboard (Ctrl+Tab cycling across tabs is
  not added here).

## 7. Code changes by file (for `ui-engineer`)

Order matters: the contract PR (section 8.1) first, if any; then the keymap
library; then the window.

### 7.1 `ui/keymap` (domain: keymap, no Qt)

- `ui/keymap/include/sonora/keymap_write.h` (new): `to_json(const KeyMap&)` and the
  writer used for copies and export. One domain per file.
- `ui/keymap/src/keymap_write.cpp` (new).
- `ui/keymap/include/sonora/keymap_edit.h` (new): free functions, not members of
  `KeyMap`, so `keymap.h` (which every interface includes) does not grow:
  `rebind(map, command, chord, origin)`, `unbind(map, command)`,
  `find_conflicts(map, chord)` (duplicate and sequence-prefix), `unbound_commands(map)`.
  Each returns the new map or a reason; none mutates a loaded profile in place.
- `ui/keymap/src/keymap.cpp`: `built_in_default()` gains `delete` and `backspace`
  (D3). Check the file size first; if it passes ~500 lines, the new functions go in
  `keymap_edit.cpp`, not here.
- `keymaps/default.json`: the same two bindings, so the equality test holds.
- `keymaps/logic.json`: add `backspace` -> `transport.toggle_play`, origin `sonora`
  (D2), with a comment saying it is the owner's rule.
- `keymaps/protools.json`: no change for Delete and Backspace (on main).
- `ui/keymap/tests/test_keymap.cpp:731-733`: the Logic `backspace` expectation
  changes with D2.
- `ui/keymap/tests/test_keymap_coverage.cpp`: rename the two stale rows (section 0);
  add `delete` and `backspace` rows for all three profiles.
- New test file `ui/keymap/tests/test_keymap_edit.cpp`: rebind, unbind, conflict,
  prefix clash, essential guard, round trip (`to_json` then `load_string` gives the
  same bindings), refusal of a bad export.

### 7.2 `ui/qt/src/keymap_profiles.{h,cpp}`

- `list_profiles()` reads the user folder `$XDG_CONFIG_HOME/sonora/keymaps/`
  (else `~/.config/sonora/keymaps/`) as well as the shipped folder. A copy with
  the same name as a shipped profile is listed as its own entry.
- `write_profile_copy()`, `import_profile()`: temp file plus rename, returning the
  reason on failure (like `remember_profile()`). Check the size before adding; split
  into `keymap_user_profiles.{h,cpp}` if the file passes 500 lines.

### 7.3 `ui/qt/src/` new model: `keymap_editor_model.{h,cpp}`

- `QAbstractListModel` over `command_catalog()`, one row per command, with roles:
  id, name (help), group, domain, chord text, origin, verified, focus, comment,
  isSequence, inBuild, state (bound / unbound / conflict / sonora / unverified /
  not-in-build), and a `groupHeader` flag for the head rows.
- Filter and chip logic live in the model (C++), so QML only binds. Pure functions,
  testable without a display.
- Reads from `KeyRouter` / the shell's current `KeyMap`; does not own it.

### 7.4 `ui/qt/src/shell_model.{h,cpp}`

- Adds properties and slots: `keymapEditor` (the model above), `rebindCommand(id,
  chordText)`, `unbindCommand(id)`, `restoreCommand(id)`, `resetProfile()`,
  `exportProfile(path)`, `importProfile(path)`, and the capture entry point.
  Each forwards to `ui/keymap` and `keymap_profiles`; the shell does not parse JSON.
- `shell_model.cpp` is large already; if the additions take it past 500 lines, the
  keyboard slots go in `shell_model_keymap.cpp`.

### 7.5 `ui/qt/src/key_router.{h,cpp}`

- Expose the current map's sequences and bindings read-only for the editor. No
  change to routing. The router keeps its single registry.

### 7.6 `ui/qt/qml/`

- `PreferencesWindow.qml`: add `["keyboard", "Keyboard"]` to the tab Repeater
  (line 184); width 440 becomes 520 (line 27); the Loader for the page follows the
  Assistant one (lines 453-457). The file is 499 lines, so the page itself is not
  added here.
- `KeyboardPage.qml` (new): the layout in section 2, bound to the model.
- `KeyCaptureRow.qml` (new, optional): the capture and conflict lines, so
  `KeyboardPage.qml` stays under 500 lines.
- `Main.qml`: the Keys panel gets "Edit shortcuts..." (opens the tab); the Setup menu
  gets "Keyboard...". No other footer change.
- `Theme` singleton: add `rowSelected`.

### 7.7 Windows key path (`ui/qt/src/qt_keys.cpp`)

- The digit row and letter rows are decoded only from XKB keycodes (section 0).
  A Windows path using the platform scan code for the digit and letter rows is
  needed before the owner's Windows build can capture or arm `shift+1`..`shift+8`
  reliably. Owner decision D12 sets its priority; without it the tab's capture
  stays marked "unverified on Windows".

## 8. Contracts and the missing commands

### 8.1 Contract PR (its own small PR, merged first, `CLAUDE.md` "Contracts go first")

Adding commands changes `contracts/api/include/sonora/command.h` and needs an ADR
(the coordinator reserves the number). The list is the audit's sections 1b, 2b and
5.3, checked against `command.h` at 09df75051 (none of these ids exist):

| proposed id | domain | key today (profile) | audit priority |
|---|---|---|---|
| `edit.trim_to_selection` | Engine | `ctrl+t` (Pro Tools) | P1 |
| `clip.toggle_mute` | Engine | `ctrl+m` (Pro Tools); `ctrl+m` (Logic, mute regions) | P1 |
| `edit.toggle_snap` | Interface | `shift+f4` (Pro Tools); `cmd+g` (Logic) | P1 |
| `edit.insert_silence` | Engine | `ctrl+shift+e` (Pro Tools); `ctrl+cmd+i` (Logic) | P1 |
| `zoom.recall_preset` (argument 1-5 or 1-3) | Interface | focus `1`..`5` (Pro Tools); `ctrl+alt+cmd+1..3` (Logic) | P1 |
| `tool.previous` | Interface | `alt+pageup` (Logic) | P1 |
| `edit.quantize` | Engine | `q` (Logic) | P2 |
| `region.toggle_loop` | Engine | `l` (Logic) | P2 |
| `focus.clip_list`, `focus.groups_list` | Interface | `ctrl+alt+2`, `ctrl+alt+3` (Pro Tools) | P2 |
| `edit.insertion_previous_edit`, `edit.insertion_next_edit` | Interface | focus `l`, `'` (Pro Tools) | P2 |
| `edit.insertion_previous_track`, `edit.insertion_next_track` | Interface | focus `p`, `;` (replaces `track.select_previous/next`) | P2 |
| `transport.rewind_fast`, `transport.forward` | Engine | `shift+comma`, `period` (Logic; `period` is bound to `fast_forward` today) | P2 |
| `transport.pause` | Engine | `numpad_period` (Logic) | P2 |
| `tool.show_menu`, `tool.fade`, `tool.marquee`, `tool.flex`, `tool.gain`, `tool.eraser`, `tool.scissors`, `tool.join` | Interface | `t` then a letter (Logic; sequences) | P2 |
| `zoom.toggle_focused_track`, `zoom.navigation_snapshot` | Interface | `ctrl+z` family, `shift+z` (Logic; the reference lists them, the audit did not pin the exact keys) | P3 |
| `edit.split_at_locators` | Engine | `cmd+alt+t` (Logic; unreachable at a tty) | P3 |
| `nudge.set_value` (argument: the value) | Engine | `ctrl+alt+1/0/m/b/d/t/f/h/s` (Logic family) | P2 (resolves the three collisions, 2c) |
| `track.bypass_inserts` (argument `A-E` / `F-J`) | Engine | `shift+2`, `shift+3` (Pro Tools) | P3 |
| `track.mute_sends` (argument `A-E` / `F-J`) | Engine | `shift+4`, `shift+5` (Pro Tools) | P3 |

The P3 rows are the three-way key collisions in audit 1c: `shift+2..5` arm
tracks on our map, and Pro Tools gives those keys to bypass and mute-sends.
Until the commands exist, the audit's note stays.

The argument-taking rows use `takes_argument` (`command.h:55`), so a profile that
gives one without it is refused, as today.

### 8.2 Nothing in this spec needs a contract change for

the tab itself, the Keys-panel row, the Setup row, the copy and import files, the
Delete and Backspace defaults (they use commands that exist), or the Windows key path.

## 9. Owner decisions, each with the default taken

| id | question | default taken |
|---|---|---|
| D1 | Profile names "Pro Tools" and "Logic" are shown in the UI. `design-faceplates.md` says no brand in strings, and this tab is a UI. | Keep the names the files carry today; the owner's request names them. Owner to confirm or rename (e.g. "Workflow A/B"). |
| D2 | Backspace plays in the Logic profile too. | Yes, as the owner's rule is stated without a profile. |
| D3 | Default profile gets Delete and Backspace. | Yes, same rule. |
| D4 | Remapping stores a full copy of the profile, not an overlay. | Full copy; no loader schema change. An overlay (base plus changes) would need an ADR. |
| D5 | Copies and imports live in `~/.config/sonora/keymaps/`. | Yes; the shipped folder may be read-only on the appliance. |
| D6 | Preferences window goes from 440 to 520 px. | Yes, for every tab. |
| D7 | Removing or reassigning the last key that records, stops or quits is refused. | Refused, with the reason. |
| D8 | The Keyboard tab opens from the QML side, not through a new `window.preferences` argument. | UI only; no contract for the entry point. |
| D9 | Sequences: v1 read-only, v2 capture. | As in 4.5. |
| D10 | `nudge.set_value` decides the Logic nudge collisions. | Keep the three bindings until it lands. |
| D11 | Which contract commands are P1 for this owner. | The audit's P1 list (section 8.1). |
| D12 | Is the Windows build used for sessions? It cannot decode digit-row keys (section 0, 7.7). | Treat the Windows key path as a fix before the tab ships on Windows; the owner decides the order. |

## 10. Unverified

- Fonts: none measured. Text sizes are tokens; the 520 px width and the 24 px rows
  are at 1x and not checked on a display.
- DPI and scaling: not measured.
- The Preferences window height: the keyboard list (260 px) plus detail makes the
  window tall; whether it fits the scene is not checked.
- How the global key filter yields to a focused text input (section 4.7): read,
  not run.
- Windows digit-row and letter decoding: read from `qt_keys.cpp`; not run on Windows.
- Whether the Pro Tools and Logic reference keys in the audit match what the vendors
  document: not measured on the applications (ADR-0004); this spec copies the
  audit's list as written.
- GPU or CPU cost of the list: a 212-row `ListView` with 24 px rows is expected to
  be cheap; not measured.
- The Keys menu and Setup menu source, and the existing `test_keymaps.cpp`
  expectations: not read in full for this spec.
