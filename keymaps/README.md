# Key maps

The same engine, driven the way the operator already knows. A profile maps a
key to a command name the engine implements; it does not define new behaviour.

| File | Profile |
|---|---|
| `protools.json` | Pro Tools key bindings |
| `logic.json` | Logic Pro key bindings |
| `default.json` | Our own, used when no profile is selected |

All three exist. `protools.json` and `logic.json` name commands this build
does not implement yet; see "Known but unimplemented" below.

## Why this is a data file

Reproducing key bindings is reproducing a user interface convention, which is
not protected expression — see ADR-0004. Keeping them as data rather than code
also means an operator can edit one without rebuilding the image, which is the
actual reason it is worth doing this way.

## Format

    {
      "name": "Pro Tools",
      "comment": "optional, free text",
      "bindings": {
        "space":        "transport.toggle_play",
        "ctrl+shift+z": "edit.redo",
        "shift+3":      { "command": "track.toggle_arm", "target": 3,
                          "origin": "sonora" },
        "ctrl+q":       { "command": "app.quit", "verified": false,
                          "comment": "why we are unsure" }
      }
    }

A binding's value is either a command name, or an object with:

| Member | Meaning |
|---|---|
| `command` | required; a name from `contracts/api/include/sonora/command.h` |
| `target` | track number as the operator sees it, counting from 1, up to 1024. Only for commands that take a track. Without one, a track command acts on the selection -- and this build has no selection yet, so such a key reports that it failed, is left out of the on-screen key list, and does not count as a way to arm. |
| `argument` | free-form string for a command that needs a value. Only for a command whose `CommandSpec::takes_argument` is set; for any other, supplying it is a load error rather than a field that is quietly ignored. |
| `origin` | `"vendor"` (the default): the application's own key for this command. `"sonora"`: a chord we chose because the application has no key for the command -- arming track 3 by number, say. |
| `verified` | `false` marks a vendor binding we have not confirmed against the application's documentation. Defaults to `true`. Not allowed with `"origin": "sonora"`, which has nothing to be confirmed against. |
| `focus` | `"commands"`: the binding runs only while Pro Tools' Commands Keyboard Focus is on (see "Commands Keyboard Focus" below). The only value; Pro Tools' Clip List and Groups List focuses do not exist here, and naming one is a load error. Not allowed on `focus.commands` itself, which could then never turn focus back on. |
| `comment` | free text, usually why a binding is ours or unverified |

The key is a chord: zero or more modifiers and one key, joined by `+`.
Modifiers are `ctrl`, `shift`, `alt`, `cmd` and are order-independent;
`control`, `opt`/`option`, `command`/`super`/`meta`/`win` are accepted
spellings. Keys are lower-case names — `a`, `4`, `space`, `return`, `escape`,
`f7`, `left`, `bracketleft`, `numpad_3`, `numpad_plus`. Punctuation may be
written literally (`ctrl+[`) or by name (`ctrl+bracketleft`); they are the same
chord, and binding both is an error. An upper-case letter is a spelling of
shift, so `S` and `shift+s` are one chord.

The modifiers are written in the Windows/Linux spelling throughout:
`protools.json` uses `ctrl` where a Mac keyboard has Command. `logic.json`
uses `cmd`, because Logic is a Mac application and that is what its
documentation says.

### Key sequences (ADR-0295)

A key may be a sequence of chords separated by exactly one space:

```json
"numpad_period <digits> numpad_period": { "command": "marker.recall" }
```

`<digits>` is the one placeholder. It takes one or more keypad digits
(`numpad_0`..`numpad_9`, no modifier) and hands them, as typed ("007" stays
"007"), to the command as its argument, so the command must take one and the
binding gives no `argument` of its own. A sequence of fixed chords with no
placeholder is allowed too. A sequence ends on its last chord; Escape cancels
it, and any other chord cancels it and is then handled as an ordinary key.
There is no timeout.

These are load errors, with file, line, key and reason: a single-chord key
that is also the first chord of a sequence; two identical sequences; one
sequence that starts another; `<digits>` first, last, twice, or followed by
a keypad digit; a placeholder on a command without an argument.

### Track Height

`track.height` takes the height as its argument and, bound without a
`target`, acts on the selected tracks: one of `mini`, `small`, `medium`,
`large`, `jumbo`, `extreme`; `up` or `down` for one height taller or smaller;
`fit` for the selected tracks sharing the track area. Both shipped profiles
bind the nine (`protools.json`: Start+Up/Down, Start+1..6, Start+0;
`logic.json`: Control+Option+Command+Down/Up, +1..6, +0). The step keys are
the vendors' and unverified; the named heights and fit are ours, since both
applications pick a named height from a menu. A height is how the operator
looks at a session: per machine, never in the session, never an undo step
(ADR-0106).

## Loading fails loudly

A profile that names a command the engine has never heard of, misspells a key,
binds the same chord twice, or carries a member the schema does not define,
fails to load with the file, the line, the key and the reason. Nothing is
partially applied — a key that does nothing is worse than a key map that
refuses to load.

`ui/keymap/tests/test_keymap.cpp` loads all three shipped profiles and checks
every binding, so a typo fails CI rather than a session.

## What a terminal can send

Phase 1 has no graphical interface, so the only input device is a raw-mode
terminal, and a terminal sends bytes rather than key events. That is strictly
less than a keyboard can express, and a binding the device cannot send is a
key that does nothing however correct the file is. `sonora-tui` (which
`sonora-engine --keymap PATH` starts on its terminal, passing the profile on)
therefore
checks, after loading a profile, that the commands an operator *must* have --
arming a track, starting a take, stopping it, and leaving the engine -- are
reachable from this device and implemented in this build. Where one is not, it
says so at start-up, holds the message on screen, and binds the built-in
default's key in its place, naming the key and what that key used to do. It
does not refuse to start: on the appliance there is no shell to fall back to
and systemd would simply restart it, so a loud notice plus a working keyboard
beats a restart loop.

A repair never costs the profile an essential it already had. The default's
key goes on a chord the profile leaves free if there is one; otherwise it may
take over a single chord, preferring one whose binding cannot work in this
build, and only if everything that worked before still works. If neither is
possible the notice says the keyboard cannot do it.

One repair does not come from the default. A profile that starts a take on a
key of its own but stops it with a play/stop key (`transport.toggle_play`)
this build cannot run gets `transport.stop` on that play/stop key. The
default's substitute would be `transport.toggle_record`, and on Space that
starts a take exactly where the operator expects playback; `transport.stop`
stops a take as the application's Space does and never starts one.

With the shipped profiles that means the following. `protools.json` starts
a take with `ctrl+space` or `f12`, and `logic.json` with `r`, all three
`transport.record`. `protools.json`'s keypad 3 is Avid's Transport-mode
Record Enable (`transport.record_ready`): the transport goes record-ready,
as with Pro Tools' Record button, and Play (`space` or keypad 0) starts the
take (ADR-0009 update of 2026-11-01, record-ready). Since record-ready
starts nothing itself, the check counts it as a way to start a take only in
a profile that also has a working `transport.play` or `transport.toggle_play`
key. Both profiles stop with
`space`, which is `transport.toggle_play`. The engine plays
back since ADR-0009's port onto the control server, and `toggle_play` closes
a running take, so `space` needs no repair in either: it plays, and stops a
roll or a take, as the applications' Space does. `logic.json`'s quit is
`cmd+q`, so `q` is bound to `app.quit` from the default.

`ui/keymap/tests/test_keymap.cpp` sweeps all 256 bytes against every shipped
profile and fails if none of them arms a track, and pins the exact repairs
each shipped profile gets.

### The terminal mode

The engine puts the console in a mode where every key reaches it: no echo, no
line buffering, and no line-discipline functions on control keys. Flow control
is off, so Ctrl+S and Ctrl+Q are keys (`app.save` and `app.quit` in
`protools.json`) rather than freezing and thawing the console -- a frozen
console stopped the engine reading keys with a take open. Signals from the
keyboard are off, so Ctrl+C and Ctrl+Z are `edit.copy` and `edit.undo` rather
than killing the engine or stopping it mid-take. Ctrl+V and Ctrl+O are
delivered too. To leave the engine, use the profile's quit key; systemd's
SIGTERM and `kill` still stop it cleanly.

The one exception: if no key the profile has can run `app.quit`, even after
repair, the keyboard would have no way out at all. Then Ctrl+C is left to the
terminal -- it raises SIGINT and the engine closes the take and exits cleanly
-- and a notice says so. The profile is measured again against what the
keyboard can still send, so a binding on Ctrl+C is not counted, nor listed in
the footer. Ctrl+Z and Ctrl+\ stay keys.

The check above is made against the mode the terminal actually accepted, read
back after setting it: a control byte the line discipline would still eat is
not counted as a way to reach anything.

What the terminal path does handle:

- Ctrl+letter, as bytes 1..26, and Ctrl+Space as NUL. A few letters are the
  same byte as a named key and come out as that key: Ctrl+H is Backspace,
  Ctrl+I is Tab, Ctrl+J and Ctrl+M are Return.
- The shifted digits, read back from the characters a **US** layout prints on
  them, so `!` is `shift+1`. This is what makes the `shift+1`..`shift+8`
  arming keys in `protools.json` and `logic.json` work at a tty.
- `Alt+`*key*, as ESC followed by that key's byte or sequence.
- Arrows, Home/End, Insert/Delete, Page Up/Down and F1..F12, as CSI and SS3
  sequences, with xterm's Shift/Alt/Ctrl parameter -- including old xterm's
  SS3 form, where Ctrl+Up is ESC `O` `5` `A` -- and the Linux console's own
  F1..F5 (ESC `[` `[` A..E).

What it cannot, and no decoding will change:

- **Ctrl+Shift+anything.** Ctrl+Z and Ctrl+Shift+Z are both byte 0x1a. So
  `ctrl+shift+z` is unreachable at a tty, and so is Ctrl with punctuation or a
  digit, because Ctrl+`[` *is* the escape byte. That includes Pro Tools'
  `ctrl+7` Smart Tool.
- **Alt+`[` and Alt+Shift+O.** ESC `[` and ESC `O` are how every arrow and
  function key begins, so both are read as the start of a sequence.
- **The numeric keypad as distinct keys.** Keypad digits send the same bytes
  as the main ones, so every `numpad_*` binding is unreachable here.
- **Cmd/Super.** The protocol has no way to say it, so every `cmd+...`
  binding in `logic.json` is unreachable here by construction.
- **Any layout but US.** The shifted digits are decoded from the characters,
  not the keys; on a German or French layout the same keys send something
  else and the chord will be named wrongly. Fixing that needs the console
  keymap, which is Phase 3 work. The Qt window does not have this problem;
  see below.
- **Two keys held at once**, which is how Pro Tools engages the Smart Tool.

Known gap: the check assumes xterm's modifier encoding. On the Linux console
Alt+Fn and Alt+Left/Right switch virtual terminals, Shift+PgUp/PgDn scroll,
and Ctrl/Shift+arrow arrive without their modifier, yet those chords are still
counted as sendable. No essential in a shipped profile depends on one; see
`planning/BACKLOG.md`.

## What the Qt window can send

`sonora-ui` (`ui/qt`) reads key events, not bytes, so it can say more than a
tty: Ctrl+Shift chords, Cmd/Super, and the keypad as its own keys. The same
profile, the same `ensure_essentials()` repair and the same footer apply; only
the device differs. `ui/qt/src/qt_keys.h` is the decoder.

What a chord names in the window:

- **The digit row, by the key.** The physical key is read from the event's
  XKB keycode (Linux evdev code plus 8), so `shift+3` is Shift held on the key
  with 3 on it, whatever that key types on the layout in use: `#` on US, `3`
  on AZERTY, `#` on ABNT2. On AZERTY the unshifted "1/&" key is `1`, not
  `shift+7`; on ABNT2 Shift+6, a dead key, is still `shift+6`.
- **Letters, by the letter on the key.** `z` is the key with Z on it, on
  AZERTY too, which is what the tty sees and how Windows names letter keys. A
  layout with no Latin letter on the key (Cyrillic, Greek) gets the letter at
  that key's US position, again as Windows does.
- **Other punctuation, by its character**, read as a US layout reads it,
  exactly as at the tty: `+` is `plus`, `{` is `shift+bracketleft`.
- **Nothing, said out loud** ("that key means nothing here"), for a key the
  window cannot place rather than a guess: anything with AltGr held, a dead
  key off the digit row, a shifted-digit character (`!`, `*`, `)`, ...) typed
  on some other key -- AZERTY types `!` and `*` unshifted -- and every digit
  on a platform whose key events do not carry XKB keycodes. Qt's xcb and
  Wayland platforms do; any other platform has no digit row, and
  `ensure_essentials()` says so at start-up.

The difference that remains: the tty can only see characters, so on a layout
other than US the same keyboard arms tracks in the window and does not, or
arms the wrong one, at the tty. On AZERTY, `&` at a tty is still `shift+7`.
AltGr is a modifier no profile can name; if one ever needs it, that is a new
modifier in the chord grammar, not a decoder change.

### What the Qt window implements

The Edit and Mix windows install handlers, in the window's own registry,
for the edit modes, the Smart/Trim/Select/Grab tools, zoom, undo and redo,
separate, heal separation (`ctrl+h` in `protools.json`, `cmd+j` in
`logic.json`: it joins only parts that still play one stretch of one source,
and refuses, naming the pair, a cut that was moved, faded, crossfaded or
given its own gain or mute), trim to the insertion point, clear, nudge, track selection, mute,
solo, `app.save` (the native session file, written by the window until the
engine has session commands) and `window.toggle_mix_edit` (`ctrl+equal` in `protools.json`, `x` in
`logic.json`, both `"verified": false` until checked against the guides),
and `window.transport`, the Transport window (`ctrl+numpad_1` in
`protools.json`, Window > Transport, `"verified": false`; `logic.json` has
no key for it until Logic's own is confirmed, and the bar's Transport
button opens it there), and `window.undo_history`, the Undo History window
(Edit > Undo History; neither Pro Tools nor Logic documents a default key for
it, so no profile binds one), and the markers: `marker.add` (`numpad_enter`
in `protools.json`, Pro Tools' New Memory Location, `"verified": false`;
stopped, it asks for the name in a dialog, rolling, it drops a named marker at
the playhead at once) and `window.memory_locations`, the Memory Locations
window (`ctrl+numpad_5` in `protools.json`, `"verified": false`). Both are on
the Edit menu; `logic.json` binds neither until Logic's own keys are
confirmed. `marker.recall` takes the location's number as its argument, which
a key sequence supplies: `numpad_period <digits> numpad_period` in
`protools.json` (`"verified": false`). The digits are typed on the keypad and
passed as written, "007" stays "007"; the number is the row of the Memory
Locations window's "#" column, so a click and a key recall the same row. It has
no Edit menu row, since the window recalls by click. Sequence grammar is under
"Key sequences" above.
`edit.cursor_next_clip_boundary` (`tab` in `protools.json`) and
`edit.cursor_prev_clip_boundary` (`ctrl+tab`) move the edit cursor to the next or
previous clip start or end on the selected tracks, nothing is edited or undone,
and both are on the Edit menu as Next and Previous Clip Boundary. Both bindings
are `"verified": false`; Tab to Transients is not built.
`edit.extend_next_clip_boundary` and `edit.extend_prev_clip_boundary` (`shift+tab`,
`ctrl+shift+tab`) extend the selection the same way, `edit.extend_to_start` and
`edit.extend_to_end` (`shift+return`, `alt+shift+return`) to the ends of the session.
`edit.toggle_snap` (`shift+f4`, `cmd+g` in Logic) snaps drags to the grid outside Grid mode.
`zoom.preset` takes the preset as `argument`, `1` to `5` (those digits, with Commands Keyboard
Focus), and `"2 store"` keeps the zoom shown as preset 2 (`ctrl+shift+f1` to `f5`, ours) until
the application closes. `clip.warp` opens the Warp panel and has no key in either profile.
`transport.rewind` and `transport.fast_forward` move one bar, `transport.go_to_end` goes to the
end of the last clip and `transport.play_half_speed` plays at varispeed 0.5 until the next stop;
the window runs these four while no engine does.
`window.configurations`, `window.config_store` and `window.config_recall` are
Window > Configuration (Logic: screensets): nine numbered slots of which of
Edit and Mix is in front and which floating windows (Transport, Undo History,
Memory Locations, Latency) are open and where, kept per machine in
`$XDG_CONFIG_HOME/sonora/window-layouts.json`, never in the session. The
list is on the Setup menu; the other two take the slot as `argument`
(`"argument": "2"`). No profile binds them: Pro Tools' keys are the
Period + number + `*` keypad sequence, which Avid's guide gives for storing.
That store sequence stays unbound on purpose: it is a separate item (the
navigation work does not cover configurations), and `*` is Record Toggle in
Transport mode, so binding it first needs a decision about that mode. Logic's
number keys are bound elsewhere here. Recalling an empty slot is refused and the reason is held in the list.
`edit.consolidate` (`alt+shift+3`, `ctrl+b` in Logic) sends the engine the selected
region or range (`session.consolidate`, ADR-0031 §6.1) and the window holds the
progress and any failure under it (ADR-0049 §5). A range over several tracks is
consolidated as one job and one undo step (ADR-0288); Record is refused while it runs. Comping (ADR-0049): `ctrl+alt+l` (`ctrl+alt+shift+t` in `protools.json`, where `ctrl+alt+l` is Loop Clip, ADR-0052)
shows a track's other playlists as take lanes, `ctrl+alt+c` copies the range
selected on a lane to the main playlist, `ctrl+alt+n` makes a new comp,
`ctrl+alt+q` turns Quick Swipe on or off; all four are `"origin": "sonora"` in
both profiles, since neither application documents a key for them.
The `slot.*` commands drive the insert slots A to J of the selected strip
from the keyboard; all are interface commands on a track, `"origin": "sonora"`
in all three profiles (neither application has a key for a slot under a
cursor), on `ctrl+alt+shift` plus: `i` `slot.browse` (choose a plug-in for the
slot, replacing one that is there), `b` `slot.bypass`, `delete` `slot.remove`,
`e` `slot.editor` (the plug-in's own editor), `a` `slot.compare` (A/B),
`pageup` and `pagedown` `slot.move_up` and `slot.move_down` (swap with the
neighbour, one undo step), `left` and `right` `slot.previous` and `slot.next`
(the cursor, wrapping A to J). The cursor is drawn on the slot as a double
outline, and starts unset in each session; the other keys act on the slot
under it, and every action is the mouse's own, so a key and a click cannot
disagree. What the mouse cannot say (an empty slot, no strip selected, a full
chain) is refused and held as the routing notice, not the 2.5 s status line.
Escape closes the insert chooser, else the insert panel, before the profile
sees it (`tool.next` in `protools.json`); the window's key filter takes every
key ahead of a focused item, so this is done there, not by the panel.
A track command bound without a target acts on the selected track there, so
`shift+r`, `shift+s` and `shift+m` work in the window and still report that
they failed at a tty, which has no selection.

Zoom In/Out (`zoom.in`, `zoom.out`) hold the centre of the track area still; Preferences > Editing > "Zoom anchors on" can make them hold the selection or the playhead instead. Ctrl+wheel and the Zoomer hold the pointer (ADR-0374).

### Keys a desktop takes first

On the appliance every chord reaches the window. Under GNOME some do not:
Ctrl+Alt+arrows (with or without Shift), Ctrl+Alt+D, Ctrl+Alt+T and Super with
a digit are the desktop's own. The commands bound there keep those chords and
have a second one, listed first in the file so that the menus show it:

| Command | Also on |
|---|---|
| `clip.gain_up`, `clip.gain_down` | `ctrl+shift+up`, `ctrl+shift+down` |
| `track.move_up`, `track.move_down` | `ctrl+shift+pageup`, `ctrl+shift+pagedown` |
| `slot.previous`, `slot.next` | `ctrl+shift+left`, `ctrl+shift+right` |
| `automation.dip`, `automation.thin` | `ctrl+shift+d`, `ctrl+shift+y` |
| `track.height`, mini to extreme (`protools.json`) | `ctrl+shift+1` to `ctrl+shift+6` |
| `track.height_fit` (`protools.json`) | `ctrl+shift+0` |

### Where a command goes

The window sends a command where its `CommandSpec::domain` says
(`contracts/api/include/sonora/command.h`, ADR-0007 §5). An Interface command
(`tool.*`, `zoom.*`, `edit.mode.*`, `focus.*`, `window.transport`,
`window.undo_history`, `window.memory_locations`, `window.latency`,
`window.preferences` (Setup > Preferences; no profile binds a key),
`window.drum_kits` (File > Drum Kits; no profile binds a key),
`marker.recall`, `edit.cursor_next_clip_boundary`, `edit.cursor_prev_clip_boundary`,
`edit.extend_*`, `edit.toggle_snap`, `clip.warp`,
`window.configurations`, `window.config_store`, `window.config_recall`, `window.event_list`, `window.groups_list` (ours: Ctrl+Alt+Shift+U in both profiles), `automation.lane_zoom_in`, `automation.lane_zoom_out`, `automation.lane_fit` (ours: Ctrl+Alt+Shift+5, 6, 7 in both profiles; ADR-0364), `edit.sync_tracks` (ours: Ctrl+Alt+Shift+Y in every profile), `app.quit`,
`app.save_as_template`, `app.new_from_template`, `session.import_audio`, `pitch.edit`) runs in the window
and never reaches the engine, even if an engine lists it. The two template
commands have no key in either profile: Pro Tools ships no default shortcut
for File > Save As Template or for Create From Template, and none is invented
here; a profile may bind them. An Engine command
goes to the engine over the control API once the engine's Hello lists it;
until then a handler the window installed stands in (the Edit window's edits,
which reach the engine as model requests), and the engine's own takes over
the day it lists the command. Neither: "not implemented in this build", on
the status line.

### Remove unused audio and tracks (ADR-0358)

`session.remove_unused_audio` (File > Remove Unused Audio),
`window.session_trash` (File > Session Trash) and
`edit.remove_unused_tracks` (Edit > Remove Unused Tracks) are interface
commands with no default key in any shipped profile; a profile may bind them.
The first two are in the menu only with an engine that announces
`session.unused_media`.

### Strip filters (ADR-0371)

`track.hpf.toggle` and `track.lpf.toggle` switch the target's (or the
selected track's) built-in high-pass and low-pass in or out. They are
interface commands with no default key in any shipped profile: neither Pro
Tools nor Logic has a key for a channel-strip filter, and none is invented
here; a profile may bind them.

### Console strip, gain line and marked point (ADR-0387)

`track.polarity.toggle` flips the target's (or the selected track's) phase;
`track.trim` sets its input trim from a number of dB, `track.hpf.set` and
`track.lpf.set` a filter's frequency from a number of Hz, putting it in.
`view.clip_gain_line` shows or hides the gain line on every clip. None has a
default key in any shipped profile; a profile may bind them. A clip dragged
near the last clicked point is caught by it; Ctrl and Alt held together place
it freely (either alone copies, Shift holds the time).

### Commands Keyboard Focus

Pro Tools' single-key edit commands -- A trims the clip start, B separates, E
toggles zoom -- run only while Commands Keyboard Focus is on (Avid, *Pro Tools
Shortcuts Guide*, ch. 3: "To enable Commands Keyboard Focus for the Edit
window ... Click the a-z button for the Edit window. Press Command+Option+1
(Mac) or Control+Alt+1 (Windows)"). `protools.json` marks those keys
`"focus": "commands"` and binds `ctrl+alt+1` to `focus.commands`.

In the Qt window the a-z button in the footer, beside "Keys", shows the state, lit while
focus is on, and toggles it, as `ctrl+alt+1` does; it is shown only for a
profile that has focus keys. Focus starts on, which is how the letters
behaved before there was a toggle. With it off a focus key does not run its
command and says so on the status line, naming the key that turns focus on.
A focus key never counts as a way to arm, record, stop or quit, because it
can be off. The focus-free forms Avid documents for A and S are bound too
(`alt+shift+7`, `alt+shift+8`).

A terminal has no a-z indicator, and a mode the operator cannot see is worse
than none, so at the tty focus keys stay live as they always were.

Unverified: which state Pro Tools opens a session in; that Command+Option+1
turns focus off again (Avid describes enabling it); what Pro Tools does with
these letters while focus is off (Avid documents only the enabled case, see
`brain/research/protools-logic-key-bindings.md` §3); and whether focus applies
in the Mix window. Here it applies in both windows.

### Switching profiles

The Keys button at the left of the footer opens the Keys menu: every `*.json` in
the key map folder, each loaded when the list is made, so a file that would
be refused is listed with the reason rather than offered. Choosing one runs
the same essentials check and repair as start-up and replaces the key map's
notices; a file that no longer loads is refused and the keys stay as they
were. The Commands Keyboard Focus state is kept across a switch.

The folder is `--keymap-dir`, else `$SONORA_KEYMAP_DIR`, else the folder of
`--keymap`, else `share/sonora/keymaps` beside the binary (where `cmake
--install` puts these files), else `/usr/share/sonora/keymaps`. The choice is
remembered in `$XDG_CONFIG_HOME/sonora/keymap` (else
`~/.config/sonora/keymap`), as a bare file name when it is in the folder, and
used at the next start unless `--keymap` is given. If it cannot be written
the menu still switches, and a notice says the choice will not survive a
restart.

## The tool cycle

`tool.next` (Escape in `protools.json`, Option+Page Down in `logic.json`)
steps through every Edit tool in the order the toolbar shows them: Smart,
Trim, Selector, Grabber, Pencil, then Smart again. The Pencil is in the
cycle because it is the tool that draws on an automation lane; a cycle that
skipped it would leave F10 as the only way to it, and a key that cycles
"through the tools" but never reaches one is a key that misleads. Pro Tools'
Scrubber (`tool.scrub`) is not in it: this build has no Scrubber, and that
key says so when pressed.

### Trim and Grabber sub-modes (ADR-0376)

`tool.trim` (F6, Ctrl+2) and `tool.grab` (F8, Ctrl+4) pressed again while their
tool is current step its sub-mode: Standard, Stretch, Loop for Trim; Time,
Separate, Object for the Grabber. The profile binds one chord to one command,
as always: the key router hands `tool.trim` and `tool.grab` the argument `key`
when a key sent them, and the handler steps the mode if its tool is already
current. A click on the toolbar button runs the same command without it and
never steps. `tool.trim.standard|tce|loop`, `tool.grab.time|separation|object`
pick a mode (and the tool) directly and `tool.mode.next` steps the current
tool's; none has a default key. `logic.json` binds nothing for them: Logic has
no equivalent.

## Known but unimplemented

A command in the catalog with no handler in this build is a different thing
from a command that does not exist. The first is reported to the operator when
the key is pressed ("not implemented in this build"); the second refuses the
whole file. That split is what lets these profiles carry the real bindings for
edit modes and tools before the editor they drive exists, without any key ever
silently doing nothing.

## Coverage

`ui/keymap/tests/test_keymap_coverage.cpp` lists the shortcuts the vendors
document (chord and command name, from the research note) and fails when one
whose command exists in the catalogue is not bound. Ones whose command does
not exist are printed as pending; adding the command makes the test demand
its key.

## Unverified and Sonora bindings

These are two different things, and the files say which.

`"verified": false` is on a binding that claims to be the application's own
and that nobody has confirmed against its documentation. The value of a
profile is that it matches what the engineer's hands already know, so a wrong
binding is worse than a missing one. Confirming one and removing the flag is a
useful, small contribution.

`"origin": "sonora"` is on a chord we chose because the application has no
key for the command at all -- `protools.json`'s `shift+1`..`shift+8` arming
keys, for instance. There is nothing to confirm; the comment says why that
chord, and what it collides with if anything.

`test_keymap` prints both counts on every run, and fails if a binding whose
comment says it is ours is marked unverified instead.
