# Native session format

Status: design, written before the code (CLAUDE.md, ROADMAP Phase 2). Nothing
here is implemented. The reader and writer live in `common/model` (ADR-0007
§1, M8). The in-memory model they load into is in
[`timeline-model.md`](timeline-model.md); the architectural decisions behind
both are in [ADR-0009](../decisions/ADR-0009-timeline-snapshots-and-plan-swap.md).

## What a session is on disk

```
<Session Name>/
  <Session Name>.sonora          the session file (this spec)
  Audio Files/                   every source, one BWF per take per track
  Session File Backups/          rotated saves, autosaves, pre-migration copies
  Plugin State/                  plugin state blobs, content-addressed (version 2, ADR-0012)
  Plugin Files/                  files LV2 states name, <sha256>/<basename> (version 17, ADR-0029)
  MIDI Files/                    MIDI takes and imported SMFs (version 5, ADR-0014)
  MIDI Sequences/                each MIDI region's events, content-addressed (version 6, ADR-0015)
  assets/tonematch/              Tone Match assets, <sha256>.nam + .card.json (ADR-0323), .voice.json + .wav (ADR-0325)
```

`assets/tonematch/` holds the fitted models a Tone Match plugin state names
by its session path (`assets/tonematch/<sha256>.nam`): content-addressed,
each model's name the SHA-256 of its bytes, with its card beside it. No
session-file key names them and no format version changed: the plugin's
opaque state does. Save As, Save Copy In (with or without audio) and New
from Template copy the folder, each model hashed as it is copied (one whose
bytes do not match its name is not copied and the Save As caution names
it), through `<name>.tmp`, fdatasync and rename, the folder synced, before
the session file; a model already there with its bytes is never rewritten.
A save and its rotated backups never touch it. At open the engine names, in
held notices, each model a plugin state names that is missing or corrupt
(the plugin passes audio through without it; recording is never refused),
and says once when the session holds a model whose card is not
`distributable` (personal, non-commercial: allowed, not for distribution).

Tone Match Drum (ADR-0325 §2, slice D2b) shares the folder and every rule
above. Its Timbre model is a `.nam` with its card; its Voice, reserved
until the Voice player lands, is `<sha256>.voice.json` plus its one-shot
render `<sha256>.wav`, each named after the SHA-256 of its own bytes. Both
are copied and hash-checked like a model; at open a missing or corrupt
Voice file is named in a held notice (the Voice stage stays off). The NC
mark also reads the drum card's `tonematch_drum.separators`: a separator
whose licence is non-commercial or `unclear` marks the session, whatever
the label says. No format version changed.

The folder is the unit. It is what goes on the persistence partition, what
gets copied to another machine, and what `sonora-convert` reads and writes
(ADR-0007 §4.5). Every path inside the session file is relative to the
folder, so moving the folder moves the session.

A session that has never been saved has a folder of its own from its first
moment (ADR-0018 §3): `<sessions root>/Untitled/`, or the first free of
`Untitled 2`, `Untitled 3` and so on, with no session file in it. Its first
Save renames that folder to the one the file is saved in, when that folder
does not exist and is on the same filesystem, so the takes are already
beside the file; it is refused while a take is being written. An untitled
folder with nothing in it is removed when the engine leaves it; one with
takes and no session file is an unsaved recording, listed by File > Open
and opened by its folder. Save As (protocol 29, ADR-0018 §5) makes a new
folder of this shape, its media hard-linked or copied from the old one and
the session file written last, and the session moves there; the old folder
is left as it was. Save Copy In does the same and stays.

A **session template** (ADR-0030) is a folder of this shape in the per-user
templates folder (`$SONORA_TEMPLATES_DIR`, else
`$XDG_DATA_HOME/sonora/Session Templates`): a session file of the current
version, with no key of its own, holding the setup and none of the
material (no region, no source, no `left_takes`, an empty `session_id`),
and the `Plugin State/` and `Plugin Files/` files it names (all of them:
a sampler's template without its samples would restore without them).
Save as Template writes it as a Save
Copy In without audio; New from Template reads it as any session file and
Saves As out of it, so the version rules below apply to it unchanged.

Two rules govern the relationship between the file and the audio:

1. **A closed audio file is never modified.** Not by a save, not by an edit,
   not by undo. Moving a region does not rewrite the file's `bext`. The one
   exception is recovery, which gives a take whose header was never
   finalised the length on disk (its RIFF and data sizes, a trailing part of
   a frame cut, the pad byte added), and only that.
2. **Undo never deletes audio.** Sources are an append-only pool (see
   "Sources"). A take that is undone stays in `Audio Files/` and in the
   session's source list, marked unused. Removing unused audio is an explicit
   operator action with a confirmation, never a side effect.

Losing a take is the worst outcome in the product. These two rules mean that
nothing the session file does, including being corrupted, can destroy one.

## Encoding: canonical JSON

UTF-8, no BOM, LF line endings, a final newline. Two-space indent, one key per
line, keys in the order this spec lists them, arrays of scalars on one line.
The writer is canonical: the same model always produces the same bytes. A
save with no change is a byte-identical file, and `git diff` on two saves
shows exactly the edit.

Numbers, the place JSON usually goes wrong:

- **Every position, length and offset is an integer count of samples at the
  session rate.** Never seconds, never timecode strings, never floats. A
  float position cannot round-trip a sample exactly past about 2^24 samples
  (six minutes at 48 kHz in single precision), and a one-sample error between
  two mics is a comb filter. For MIDI (version 5), the count is of ticks at
  960,000 per quarter note instead, and every such key ends in `_ticks`
  (`midi.md` §4.4), so no reader takes one for frames.
- Integers are in `0 ≤ n ≤ 2^53 − 1`, so `jq`, Python and JavaScript read them
  exactly. At 192 kHz that is over 1,400 years of timeline. The reader rejects
  anything outside, any fraction, and any exponent on an integer field.
- **Floats appear only for gain, pan and tempo.** Gain is in dB, pan in
  −1…+1. They are written with `std::to_chars` (shortest round-trip form for
  `float`) and read with `std::from_chars` **straight into `float`**, never
  through `double`, which would round twice. Both ignore the C locale, so a
  machine set to `de_DE` reads `-2.5` as −2.5, not as −2. A value read and
  written back is bit-identical. Gain at or below −144 dB means silence;
  JSON has no −∞.
- Integers are parsed from their lexeme with `std::from_chars` into
  `int64_t`, never through a floating-point value.

The parser is strict: unknown keys, duplicate keys, missing required keys,
wrong types, trailing commas and comments are all errors, reported with the
line and the key path (`tracks[3].playlists[0].regions[12].length`). A file
is capped at 64 MiB, 64 levels of nesting, 4,000,000 values in the DOM, and
256 MiB of DOM memory as the parser accounts it; past any cap it fails with a
message naming the cap. A corrupt or hostile file therefore cannot exhaust
memory or stack. A real session is far inside: 18 tracks of 2,000 regions is
about 15 MB and under 1,000,000 values.

**Key order on read:** any order is accepted, except that `sonora_session`
must be the first key of the top-level object (it is the magic). The set of
keys is strict; their order is not, so a file that went through `jq` or a
hand edit still loads. The writer always emits the canonical order, so the
next save restores it. The keymap
loader already set this standard for error messages (`keymaps/README.md`);
the session parser shares its code, in `common/json` (ADR-0009 §5), which
is its own module and not part of `common/base`, because `common/base` must
stay RT-safe and a DOM allocates.

Why JSON, briefly (the full comparison is in ADR-0009): it is diffable, a
strict parser is small enough to own (ADR-0002 froze the package set, and
the keymap parser is about two hundred lines), and every tool an engineer
might use to inspect a broken session can read it. XML was rejected for the
same parser cost with no gain. SQLite was rejected because it is not
diffable, it is a new dependency, and its main advantage, incremental
writes, does not matter at this size (see "Size").

## Top level

```json
{
  "sonora_session": 2,
  "written_by": "sonora-engine 0.2.0",
  "save_generation": 42,
  "name": "Vocals Friday",
  "sample_rate": 48000,
  "audio_format": "int24",
  "timecode": { ... },
  "tempo": [ ... ],
  "transport": { ... },
  "monitor_bus": { ... },
  "sources": [ ... ],
  "midi_sources": [ ... ],
  "tracks": [ ... ],
  "buses": [ ... ],
  "markers": [ ... ],
  "session_id": "6f1c2a9e-3b4d-4e5f-8a7b-9c0d1e2f3a4b",
  "left_takes": ["Audio Files/Audio 1_07.wav"]
}
```

`midi_sources` (version 5): MIDI takes and imported SMFs, in the same id
space as `sources` ([`midi.md`](midi.md) §4.2).

| Key | Type | Meaning |
|---|---|---|
| `sonora_session` | integer | Format version, and the magic: a file without this key as the first key is not a session file. See "Versioning". |
| `written_by` | string | Program and version that wrote it. Diagnostic only; no logic reads it. |
| `save_generation` | integer | Incremented by every write (main file or autosave) whose content differs from the last bytes written. It, not the file's mtime, decides whether an autosave is newer than the main file: an appliance without a network may have no correct clock, copying a folder rewrites mtimes, and FAT keeps them to 2 s. A save with no change writes nothing, so canonical bytes still hold. |
| `name` | string | Display name. The file name is the folder's business. |
| `sample_rate` | integer | Session rate. Every source must match it. A backend at another rate is a start-up failure (ADR-0003), not a resample. |
| `audio_format` | `"int24"` \| `"float32"` | Format of new recordings. Existing sources keep their own. |
| `session_id` | string | Version 7. Which session this is: 128 random bits as a lowercase version 4 UUID (`new_session_id()`), made when the document is made (the engine's new document) and kept by every save. Every take's `Description` carries it, so a take is told from another session's of the same name: two unsaved sessions are both "Untitled". A copy saved as a new session (Save As, when it exists) gets a new one. Empty, or up to 64 of `0-9`, `a-f`, `-`. Empty only for a session saved before version 7, until its first save in this version gives it one. |
| `left_takes` | array of strings | Version 7. Take files in `Audio Files/` the operator left unplaced when they were offered for recovery ("Crash recovery"), as session-relative paths: never offered again. Sorted, no repeats, at most 4,096. A setting, so outside edit undo, as the rest of the settings are; saved with the session. |
| `key` | string | Version 29, optional (ADR-0247). The key the music is in: `"A minor"`, `"C# major"`; sharps, mode `major` or `minor`, no other spelling. Absent means none. Setting it moves every Sonora Tuner's Key and Scale. A setting, outside edit undo. |

### `timecode`: where sample 0 of the timeline sits in the day

```json
"timecode": { "origin": 172800000, "fps": "25" }
```

- `origin`: the timeline's sample 0 as samples since midnight, the same
  domain as BWF `TimeReference`. Integer, so it is exact at any frame rate.
- `fps`: `"23.976"`, `"24"`, `"25"`, `"29.97"`, `"29.97df"`, `"30"`. Display
  and interchange only. No position in the file depends on it.
- **Default origin for a new session: 01:00:00:00** (172,800,000 at 48 kHz).
  This is the broadcast convention. It also means a take recorded at the very
  start of the timeline, whose first sample sits before sample 0 once input
  latency is compensated, still has a positive `TimeReference` and never wraps
  past midnight.

Timeline positions everywhere else in the file are relative to `origin`.
Changing the session start time changes one field and moves nothing.

### `tempo`

```json
"tempo": [ { "at": 0, "bpm": 120.0, "meter": [4, 4] } ]
```

At least one entry, the first at 0, sorted, no duplicates. Phase 2 uses it
for the grid and the click only. **Audio regions are anchored in samples and
never move when the tempo changes.** Musical-time anchoring (for MIDI, later)
is a separate field added with a version bump, not a reinterpretation of
this one. `bpm` is the one other float in the file.

Bounds (version 4, ADR-0014 §2, `midi.md` §2.4): `bpm` from 1 to 1000; a
meter of at most 65535 beats, its denominator a power of two from 1 to 64;
`sample_rate` at most 384,000. Inside them the conversion between frames,
ticks and bars|beats (`MusicalMap` in `common/model`, one function for every
reader) is exact in 128-bit integers; outside them it could not be. The
loader and `SetSettings` refuse a value outside by key path; a version 3
file is brought inside them instead ("Versioning").

A tempo ramp is not a field: the interface writes it as a staircase of
ordinary entries, two to a beat, so every reader counts it as any other map
(ADR-0050).

How the map is counted. The interface's counters, ruler and grid read it
this way, and the click must put its downbeats in the same places:

- `bpm` counts quarter notes, whatever the meter. A beat is the meter's
  denominator note, so a 6/8 bar at 120 bpm holds six eighths of 0.25 s.
- An entry's tempo and meter hold from its `at` to the next entry's `at`.
- An entry that changes only `bpm` carries the count on: the bar and beat
  in progress continue at the new tempo, so a bar may straddle the change.
- An entry that changes `meter` starts a new bar at its `at`. If that
  falls inside a bar (more than half a tick, 1/1920 of a beat, past a bar
  line), the bar it cuts short is still counted as a bar, and the new
  meter's first bar is the next number. Within half a tick of a bar line,
  the entry is on that line.
- Each entry counts from its own `at` frame, so rounding does not
  accumulate along the map.

### `transport`

```json
"transport": {
  "loop": [0, 0],
  "punch": [0, 0],
  "pre_roll": 96000,
  "post_roll": 48000,
  "punch_crossfade": 240,
  "count_off_bars": 2,
  "loop_playback": false,
  "loop_record": false,
  "input_only": false,
  "rolls_on": true,
  "quick_punch": false
}
```

`[0, 0]` means unset. `punch_crossfade` is the length of the crossfade placed
at each end of a punched take (default 240, 5 ms at 48 kHz, equal-power,
centred; see `timeline-model.md`, "Punch in"). `count_off_bars` (version 8,
ADR-0020 §3) is how many bars of click a take started with the transport
stopped plays first when count-off is on, at the meter and tempo where it
starts: 1 to 99, default 2. Whether the click and the count-off are on is
engine state, not saved yet. `loop_playback` (version 9, ADR-0016 update
"the loop on switch") is Pro Tools' Loop Playback: with it on, a roll wraps
from the end of `loop` to its start; with it off, `loop` is kept and the roll
plays through it. `loop_record` (version 10, ADR-0016 update "loop record as
a record mode") is Pro Tools' Loop Record, a record mode apart from it: with
it on and `loop` set, a take is a loop take, whatever `loop_playback` is.
Logic's Cycle is both on together (`transport.toggle_cycle`, which takes the
selection as `loop` only when none is set; `transport.cycle_selection`,
Cmd+U, always does). Both default to
`false`, as in both applications. `transport.toggle_loop` and
`transport.toggle_loop_record` flip one each, and turning one on with a
timeline selection makes the selection `loop`. `transport.punch_selection`
(the selection, required) and `transport.clear_punch` set `punch`;
`transport.set_pre_roll` and `transport.set_post_roll` (frames) set the
rolls; each changes its one field at the engine, and `punch` does not change
while a take is open (ADR-0016, update "transport settings at the
authority").
`input_only`, `rolls_on` and `quick_punch` (version 20, ADR-0043) are the
record modes. `input_only` is Pro Tools' Input Only Monitoring against Auto
Input (`false`): on, an armed track is heard from its input whatever the
transport does. `rolls_on` is the Pre/Post-Roll switch: off, a take starts at
the record point and a punch stops at B, `pre_roll` and `post_roll` kept for
the next time it is on. `quick_punch` is Pro Tools' QuickPunch: the record key
punches in and out on the fly and the punch range is not used.
Transport settings are saved but are not undoable.

### `monitor_bus`: Phase 2's fixed stereo bus

Decided by the owner, 2026-10-12: Phase 2 playback starts with a fixed
2-channel monitor bus. Inserts, sends, VCA and groups come later, on top of
the same processing graph.

```json
"monitor_bus": {
  "outputs": [0, 1],
  "gain_db": 0.0,
  "pan_law_db": -3.0
}
```

- `outputs`: playback channel indices, in the natural order of the
  interface's physical playback ports, the same ordering rule as capture
  (`port_order`). **Indices, not port names**: names differ between machines,
  and the image must boot the same way on hardware we have never seen. Out of
  range for the attached interface is reported at session open, and the bus
  falls back to 0 and 1 with the warning shown, not hidden.
- `pan_law_db`: constant-power, −3 dB at centre. It is in the file because it
  changes the mix. A session moved to a machine with a different default must
  sound the same. From −12 to 0; a positive law would be infinite gain at a
  hard pan.
- Every `gain_db` in the file (bus, track, region) is from −144 to +24 dB,
  and a file outside that is refused. The audio thread multiplies by the
  linear gain without checking it, so the range is what keeps infinity, NaN
  and subnormal coefficients off it.

Every track feeds this bus. There is no routing key in Phase 2 on purpose: a
field that can hold only one value is a field the Phase 3 migration has to
reinterpret. Phase 3 replaces `monitor_bus` with a `mixer` object, and the
migration is mechanical: the bus becomes the main output bus, and every track
gets an explicit output to it (see "Versioning", the v1→v2 example).

### `sources`: the append-only pool

```json
"sources": [
  {
    "id": 7,
    "path": "Audio Files/Audio 3_02.wav",
    "channels": 1,
    "length": 2880000,
    "format": "int24",
    "time_reference": 175200000,
    "umid": "060a2b340101010501010d4313000000a1b2c3d4e5f60718293a4b5c6d7e8f90",
    "kind": "recorded",
    "take": 2,
    "recorded_on_track": 3,
    "latency_compensation": 312
  }
]
```

| Key | Meaning |
|---|---|
| `id` | Session-unique integer. Shared id space with tracks, playlists, regions, markers. |
| `path` | Relative to the session folder, `/`-separated, no `..`, no absolute path. Imported audio is copied into `Audio Files/` first; a session never points outside its own folder, because the folder must survive being moved to another stick. |
| `channels`, `length`, `format` | As read from the file's `fmt ` and `data` chunks when the take closed or the file was imported. Checked against the file at open (see "Opening"). |
| `time_reference` | The file's BWF `TimeReference`, copied. Samples since midnight of the file's first frame. |
| `umid` | 32-byte SMPTE 330M basic UMID, hex. Generated when the take is created; also written into the file's `bext` (version 1). This is the source's identity for AAF (Phase 4): it becomes the source mob's MobID. Optional in version 1 of the format, because Phase 2's writer may not yet produce it. |
| `kind` | `"recorded"` or `"imported"`. |
| `take`, `recorded_on_track` | For recorded sources: the take number and the track id it was recorded on. Kept for comping (Phase 3) and for recovery. |
| `latency_compensation` | Samples by which the source was shifted earlier on the timeline to undo the round-trip latency at record time. Recorded so the operator can see it, and so a wrong figure can be corrected later. |

Sources are not undoable (`timeline-model.md`, "What undo covers"). A source
not referenced by any region in any playlist is *unused*. It stays.

### `tracks`

```json
"tracks": [
  {
    "id": 3,
    "name": "Lead Vox",
    "colour": 4,
    "channels": 1,
    "input": [2],
    "monitor": "auto",
    "gain_db": -2.5,
    "pan": 0.0,
    "mute": false,
    "solo": false,
    "solo_safe": false,
    "active_playlist": 11,
    "inserts": [ ... ],
    "playlists": [
      {
        "id": 11,
        "name": "Lead Vox.01",
        "regions": [ ... ],
        "crossfades": [ ... ]
      }
    ]
  }
]
```

- Array order is display order.
- `channels` is 1 or 2 in Phase 2. `input` lists one capture channel index
  per track channel, natural port order, counted on the interface
  `input_unit` names (version 32, ADR-0289; absent: the clock master).
- `monitor`: `"auto"` (input while armed and stopped or punching, playback
  otherwise), `"input"`, `"off"`.
- `gain_db`, `pan`, `mute`, `solo`, `solo_safe` are mix state. They are
  saved, they are not undoable, and at run time they are atomics, not part
  of the plan (`timeline-model.md`, "The monitor bus plan").
- `solo_safe` (version 3): another track's solo never mutes this one, as
  Pro Tools' solo safe; its own `mute` still does.
- A track always has at least one playlist, and `active_playlist` names one
  of them. Only the active playlist plays. The others exist for comping
  (Phase 3); the format carries them from the start so the Phase 3 change is
  behaviour, not format.
- `inserts` (version 2): the track's plugin inserts. See "Inserts".
- `colour` (version 15, every kind, after `name`; ADR-0023, update of
  2026-11-02): an index into the interface's palette, 0 to 15. Stored, so a
  track keeps its colour when it moves; undoable. A new track gets the
  first eight in turn by how many tracks the session already has.
- `automation_mode` and `automation` (version 13, tracks with audio,
  ADR-0027): the mode, `"off"` or `"read"` (`"touch"`, `"latch"`,
  `"write"`, `"trim"` are reserved for the write slice and refused), is mix
  state; the lanes are undoable: `[{"param": "volume" | "pan", "points":
  [[frame, value], ...]}]`, sorted by param, one lane each, never empty,
  points sorted by frame from 0 to 2^53 - 2 (so the whole-lane edit
  `[0, 2^53 - 1)` reaches each one) with at most two at one frame (a
  step), volume in dB from -144 to +24, pan from -1 to +1, at most 65,536
  points a lane.
- A plugin parameter's lane (version 14, ADR-0027 §5, update of
  2026-11-01): `{"param": "plugin", "insert": <id>, "key": "<key>",
  "points": [...]}`. `insert` is an insert on the same track, `key` its
  ParamValue key (an LV2 port symbol, a VST3 ParamID in decimal), values
  format-native as in `params` (finite; a VST3 value from 0 to 1). Lanes
  sort by param (volume, pan, plugin), then insert, then key; at most 8,192
  plugin lanes an insert. A volume or pan lane carries neither key.
- The trim lane and modes (version 16, ADR-0027 §8 slice 5): `{"param":
  "volume_trim", "points": [...]}`, a relative dB from -60 to +12 (range
  unverified against Pro Tools), played summed with the volume in every
  mode but `"off"`; it sorts after the plugin lanes and carries no key.
  `automation_mode` may be `"trim"` (Touch/Trim) or `"write_trim"`; every
  mode from `"touch"` on is accepted since the write slice.
- Mute and send lanes (version 18, ADR-0027 §9): `{"param": "mute",
  "points": [...]}`, values 0 (playing) or 1 (muted), two points in a row
  at different frames holding the same value, so a mute changes only at a
  step; `{"param": "send_level" | "send_pan", "send": <id>, "points":
  [...]}`, `send` a send on the same strip, the level in dB in the gain
  range, the pan from -1 to +1. They sort after the trim lane, in that
  order, send lanes then by `send`. Only a send lane carries `send`. Not
  played yet.
- `kind` (version 5, second key): `"audio"`, `"midi"` or `"instrument"`.
  The example above is an audio track. The key set depends on the kind,
  strictly: a MIDI track has no `channels`, `input`, `gain_db`, `pan` or
  `inserts`, and has `midi_input` and `midi_output`; an instrument track has
  `midi_input` instead of `input`. A MIDI or instrument track's playlists
  hold MIDI regions, in ticks, with no `crossfades` key. All of it, and the
  top-level `midi_sources` after `sources`, is in [`midi.md`](midi.md) §4.

### Inserts

Version 2, [ADR-0012](../decisions/ADR-0012-plugin-hosting-m9.md) §6.
Ordered by `slot`. Empty for a track with none, never absent.

```json
"inserts": [
  {
    "id": 41,
    "slot": 0,
    "plugin": { "format": "lv2", "id": "http://gareus.org/oss/lv2/dpl#mono",
                "name": "x42-dpl Digital Peak Limiter Mono", "version": "0.9.2" },
    "active": true,
    "bypass": false,
    "params": [ { "key": "threshold", "value": -1.0 } ],
    "state": { "file": "Plugin State/3f1c…e9.state", "sha256": "3f1c…e9", "bytes": 812 }
  }
]
```

| Key | Meaning |
|---|---|
| `id` | Session-unique, from the shared id space. |
| `slot` | 0 to 9, Pro Tools' A to J. Unique on the track; gaps are allowed. Signal flows in slot order, **pre-fader**. |
| `plugin.format` | `"lv2"` or `"vst3"`. Anything else is refused. |
| `plugin.id` | The LV2 plugin URI (a scheme, no space or control character), or the VST3 class id as 32 **upper-case** hex digits, so one plugin has one spelling. The plugin's identity. |
| `plugin.name`, `plugin.version` | As scanned when the insert was made. Shown when the plugin is missing; no logic reads them. |
| `active` | `false` is Pro Tools' inactive: not instantiated, not in the chain, no latency. Structure, so undoable (ADR-0012 O1). |
| `bypass` | Instantiated and passing audio through, still delayed by its latency, so a toggle never shifts timing. Mix state: saved, not undoable. |
| `params` | Parameter values by **stable key**: the LV2 port symbol (a C identifier), or the VST3 ParamID in decimal without leading zeros. Never a port index, which changes between plugin versions. Values are **format-native**: the LV2 port value, the VST3 normalised value, which must be from 0 to 1. Finite floats, parsed straight into `float`. Keys unique per insert; at most 8192. Mix state. |
| `state` | Optional, absent when there is none. The plugin's own state, in a file under `Plugin State/` named by its SHA-256: `file` is exactly `"Plugin State/<sha256>.state"`, `sha256` 64 lower-case hex digits, `bytes` its size. Written durably before the session file that names it. Mix state. |
| `state.files` | Optional (version 17), absent when the state names no file; never empty. The files an LV2 state names (ADR-0029 §6): at most 1,024 `{path, sha256, bytes}`, no path twice, each `path` exactly `"Plugin Files/<sha256>/<basename>"` relative to the session folder, `<basename>` one name (not empty, `.`, `..`, no `/`, `\`, NUL or control byte, valid UTF-8, at most 255 bytes, not a host's `.incoming-` copy), `bytes` at most 1 GiB and the state's files 4 GiB in all (the host's `kMaxStateFileBytes` and `kMaxStateCopyBytes`). A received session is untrusted: an absolute path or one that climbs out is refused at load. |

- **State lives beside the file, not in it.** Some plugins' state runs to
  megabytes, and the session file's bytes cross the control socket inside
  every Snapshot and undo window (64 MiB cap). State files are append-only
  like sources: a later save writes a new file, and unused ones are removed
  only by an explicit cleanup.
- **A missing plugin is kept.** An insert whose plugin is not installed
  loads with everything it had, is left out of the chain and is shown as
  missing. Dropping it would delete it at the next save.
- A `state` file that is missing or whose hash does not match is reported
  at open; the insert loads with the plugin's defaults plus its `params`,
  and the operator is told.

### Regions

```json
"regions": [
  {
    "id": 21,
    "name": "Audio 3_02",
    "position": 3600000,
    "length": 480000,
    "source": [ { "id": 7, "channel": 0 } ],
    "source_offset": 24000,
    "gain_db": 0.0,
    "mute": false,
    "fade_in": { "length": 0, "shape": "linear" },
    "fade_out": { "length": 480, "shape": "linear" }
  }
]
```

- `position`: timeline sample of the region's first frame. `length` > 0.
- `source`: one entry per track channel, naming a source and a channel within
  it. A mono track has one entry. A stereo track is either one stereo source
  (`[{7,0},{7,1}]`) or two mono sources (`[{7,0},{8,0}]`). Both shapes are
  common in AAF from other DAWs, and the format must hold either without
  conversion.
- `source_offset`: the source frame that plays at `position`. The *handle*
  is the source material before `source_offset` and after
  `source_offset + length`. Crossfades need it.
- **Invariants, checked at load:** regions in a playlist are sorted by
  `position` and **do not overlap**; `source_offset + length ≤` the shortest
  referenced source's `length`; every `source.id` exists with that channel;
  `fade_in.length + fade_out.length ≤ length`.
- Fade `shape`: `"linear"`, `"equal_power"`, `"s_curve"`. Append-only
  enumeration.
- `colour` (version 15, optional, after `name`, audio and MIDI regions):
  the region's own palette colour, 0 to 15. Absent, the region wears its
  track's, as a Pro Tools clip does until it is coloured; there is no other
  spelling for that.

Non-overlapping is a decision, not a simplification (ADR-0009 §3). Laying a
region over another trims or splits the one beneath it in the edit operation
itself, the way Pro Tools behaves. The renderer never resolves layers. So at
any instant a track plays at most one region, or two inside a crossfade. The
real-time path needs a bound like that, and an AAF `Sequence` has the same
shape.

A playlist that Track Freeze made (version 23, ADR-0051) carries one more
key, `"freeze": {"from": 11, "inserts": [31, 32]}`: the playlist it was made
from and the inserts it made inactive, in slot order. Every other playlist
has no such key. A version 22 file has none; a file that declares 22 and
carries it is refused.

### Crossfades

```json
"crossfades": [
  { "left": 20, "right": 21, "length": 240, "align": "centre", "shape": "equal_power" }
]
```

A crossfade joins two regions that **butt** (`left.position + left.length ==
right.position`) on the same playlist. It extends each region into the
other's handle: with `align: "centre"` the fade runs from
`right.position − ⌊length/2⌋` to `right.position − ⌊length/2⌋ + length`, so an
odd length puts the extra sample after the cut; `"pre"` ends at the cut,
`"post"` starts at it. The same rule places the punch crossfades and the
monitoring ramps at A and B. The required handle (a region's source
material past its edge) must exist, and is checked at load and on every
edit that creates or moves a crossfade. Without the handle the crossfade is
refused, not shortened silently.

At a region's end with a crossfade, the crossfade is what plays; the
region's own fade at that end is kept, unheard, and the next sentence does
not count it. **What plays at one end of a region must not overlap what
plays at its other end**: a crossfade's part inside a region plus the
crossfade or fade at the region's other end is at most the region's
`length`. The renderer multiplies a fade and a crossfade that cover the same
frames, so every edit that would write it on purpose is refused (`SetFade`,
`SetCrossfade`). An edit that moves an edge, clears a crossfade (revealing
the fade kept under it) or adds a take's crossfades instead shortens the
fade to meet the crossfade, as a fade shortens to fit a trimmed region.

v2 files written before this rule can hold the overlap: the interface's trim
and crossfade clear, and any `op_codec` client such as `sonora-ctl`, could
produce it. The loader repairs such a file rather than refuse it: a fade
running into the crossfade at its region's other end is shortened to meet
it, and the load reports each one by key path, old and new length, for the
opener to show. The next save writes the repaired session. Two crossfades
that overlap inside a region were always refused and still are. So the rule
tightens v2 without a version bump and without breaking "Backward
compatibility: always". *Added 2026-10-14.*

This is exactly AAF's `Transition` between two `SourceClip`s in a
`Sequence`, and it is why a crossfade is its own object rather than an
overlap of two regions' fades.

### `markers`

```json
"markers": [ { "id": 40, "position": 9600000, "name": "Chorus 2", "length": 0 } ]
```

`length` > 0 makes it a range (a memory location with a selection). Sorted
by `position`.

## Ids

Every source, track, playlist, region and marker has a session-unique
integer id from one counter. A crossfade has none: it is named by its two
regions. Ids are stable for
the life of the object, across saves and across undo. The counter is **not**
stored. On load it resumes at `max(id) + 1`. Undo history is not saved, so
an id freed by an undone operation cannot be referenced by anything after a
reload, and storing a counter would add a second field that can disagree
with the first. Integers rather than UUIDs, because they make diffs readable
and tests deterministic. Interchange maps them to and from AAF MobIDs and
slot ids at the boundary; `umid` is the only globally unique identity, and
it belongs to the audio, not to the edit.

## BWF metadata, both ways

The [BWF spec](bwf-broadcast-wave.md) is the field layout. This is the
mapping.

**Recording a take writes:**

| `bext` field | Value |
|---|---|
| `TimeReference` | `timecode.origin` + the timeline position of the file's **first frame**, after latency compensation: `origin + P0 − L`, where `P0` is the playhead when capture of this file began and `L` the round-trip latency. The default origin of 01:00:00:00 keeps this positive. |
| `Version` | 1 once `umid` is written; 0 until then, as today. |
| `UMID` | The source's `umid`. |
| `Description` | `sonora take=<n> track=<id> punch=<A>-<B> id=<session_id> session=<name>`. ` id=<session_id>` (version 7) is the document's `session_id`, left out when that is empty; it, not the name, says which session a take is of. ` punch=<A>-<B>` (timeline samples, relative to `origin`) only for a punch take; a loop take says ` loop=<A>-<B>` in its place (ADR-0016 §4), so a take killed mid-loop says it was one, and `loop_of_description()` reads it back from before `session=`. ` track=<id>` is left out when the engine has no document for the track: an engine track's position is not a track id. `session=` is always last and its value is the **rest of the field**: a session name may hold spaces and `=`, so a reader takes the fields before it one word at a time and everything after `session=` as the name; "Demo punch=0-48000" is a name, not a punch. The name is the document's (`settings.name`). Machine-readable, and harmless in another DAW's browser. Written when the file is opened, since the punch range is set before the pass. At most 255 bytes, so the field keeps its NUL: a name that does not fit is cut on a UTF-8 character boundary. Built: `take_description()` in `engine/core`. |
| `Originator` | `Sonora Engine`, as today. |
| `OriginationDate/Time` | Wall clock when the take began. |

**Why that matters beyond interchange:** with `TimeReference` and
`Description`, every take is *self-describing*. The session file is an
index over the audio, not the only record of where it goes. A take that
closed after the last save, or whose save was lost, can be put back on the
right track at the right sample from its own header (see "Crash recovery").

**Opening a session** checks each source against its file's `bext`: a
`time_reference` that disagrees means someone replaced the file. The source
is flagged and the operator told. Nothing is moved.

**Importing a BWF** (copy into `Audio Files/`, then spot): "spot to original
time" places it at `TimeReference − origin`. If that is negative, or the
file's rate is not the session rate, the import is refused with that reason.
No sample-rate conversion in Phase 2.

The current engine writes `TimeReference = playhead` with no origin and no
latency term (`engine/core/src/session.cpp`, `start_recording`). That stays
correct until the Phase 2 writer lands, because there is no session file to
disagree with.

## Saving: atomic, never torn

The model serialises an immutable snapshot (`timeline-model.md`) into bytes,
so a save never blocks editing and never sees a half-applied edit. The
model does no I/O. `engine/control` hands the bytes to its **one saver
thread**, which performs every write (main file, autosave, backups) in
order; a save requested while one runs is coalesced into the newest
snapshot, so two saves never race on the same `.tmp`. The saver writes
like this:

1. Write `<name>.sonora.tmp` in the session folder (same filesystem as the
   target, or rename is not atomic).
2. Flush and `fsync` the file.
3. `rename` it over `<name>.sonora`.
4. `fsync` the folder, so the rename itself survives a power cut.
5. Write the previous saved bytes, which are still in memory, to
   `Session File Backups/<name>.<yyyymmdd-hhmmss>.sonora` by the same steps.
   Keep the newest 20.

A reader therefore sees the old file or the new one, never a mixture. There
is no window in which `<name>.sonora` is missing, which is why the backup is
written from memory rather than by renaming the old file away. A leftover
`.tmp` at open is an interrupted save by definition; it is deleted, after the
main file has parsed.

`fsync` is not standard C++. Under ADR-0008 (portability), `common/model`
is platform-neutral and only produces bytes. The saver in `engine/control`
calls `write_file_durably(path, bytes)` in `common/platform`, whose POSIX
implementation does steps 1–4. `std::filesystem::rename` alone is not
enough, because it does not sync.

**MIDI sequence files first (version 6, ADR-0015 §3).** Before step 1,
each sequence the snapshot names that the saver does not hold as on disk
is written to `MIDI Sequences/<sha256>.msq.tmp`, `fdatasync`ed and renamed
to `<sha256>.msq`; one `fsync` of `MIDI Sequences/` covers them all. The
name is the hash of the bytes, so a file torn by a crash never carries it,
and a session file never names a sequence that is not durable. A sidecar
that cannot be written fails the save by name and leaves the previous
session file in place. What is on disk is the saver's set of hashes: those
that verified at open, plus each it renamed, minus each it deleted; never
object identities. A leftover `.msq.tmp` at open is an interrupted save
and is deleted.

**Cleaning up sequence files (owner decision O4).** Sequence files are
derived state, not recordings: after a save is durable, the saver deletes
each `MIDI Sequences/<sha256>.msq` that **no kept file names** (the main
file, the autosave, each backup, each pre-migration copy). It holds each
kept file's set of names in memory, drops a set when its file rotates out,
and rebuilds them once at open by reading the kept files. While a kept file
cannot be parsed nothing is deleted, and the operator is told. A crash
during cleanup leaves extra files, never a missing one. While a take is
open, cleanup waits for the transport to stop; the engine's saver also
issues its syncs only just after a disk-thread checkpoint (ADR-0015 §6).
*As built (ADR-0015 update of 2026-10-25, protocol 11):* File > Save is
`ModelAction::Save`, the session file's absolute path and the bytes the
interface serialised; the engine's saver thread (`engine/control`
`session_saver.h`, through `common/session_files`) writes the sequence
files those bytes name from the engine's own document, then the session
file by steps 1–4 (tmp, `fdatasync`, rename, folder `fsync`), keeps the
pre-migration copy, and cleans up, and only then answers. Saves run in
order, one at a time; the interface sends no second save while one is
unanswered until its patience runs out (`SessionModel::saveSession()`),
and a save sent then is queued behind the first and written after it. While a take is open the saver waits for the disk thread's
checkpoint counter to move before it touches the disk, at most one save
per checkpoint, and every client is told "Saving after the next
checkpoint". Step 5 is built since protocol 29 (ADR-0018 update of
2026-10-27): stamps in UTC, `--backups N`, pruning only this stem's rotated
names and never a symlink. Files in `MIDI Files/` are never deleted by
this rule.

**Plugin state files (version 2, ADR-0012 §6.1, §8).** File > Save is
preceded by `ModelAction::FlushPluginState`. *As built (BACKLOG Track 4
item 5):* the engine sends `GetState` to each running instance, and once
every one has answered, failed, or passed 5 s (that host is then killed
and restarts), its saver thread writes each state to
`Plugin State/<sha256>.state` by the same tmp, `fdatasync`, rename steps,
one `fsync` of `Plugin State/` for the batch, paced behind a checkpoint as
a save is. Only then does the document name them (`SetInsertState`), and
only then is the flush answered, so the save after it never names a state
the medium does not hold. A state already on disk with its bytes is not
written again. State files are never deleted by cleanup. A flush writes
them to the engine's folder (`--dir`); the save then copies each state the
session file names into the file's own `Plugin State/` by the same steps,
before the file is written, so a session never points outside its own
folder. A state found in neither folder refuses the save, unless the file
being replaced already names it (lost before, and reported at open).

**Plugin files (version 17, ADR-0029 §6).** The plugin host saves the files
an LV2 state names into `<save_dir>/Plugin Files/<sha256>/<basename>` (tmp,
`fdatasync`, rename) and leaves the directory syncs to the engine. The
save then, for each file the session file names, before the file is
written: one already in its own folder with its size is named as it is (not
read again: content-addressed, never rewritten); one only in the engine's
folder (the untitled rename, Save As, Save Copy In, a template) is hashed,
refused if its bytes are not its digest, and hard-linked, or copied and
synced (through `<sha256>/.incoming-sonora.part`, a name no state may hold
and short enough for a 255-byte basename; the bytes to copy are checked
against the target's free space first); then each `<sha256>/` holding a
file not yet known durable, and `Plugin Files/` when one of them is new, is
synced. Durability is tracked per file, so a second name with the same
bytes in a `<sha256>/` synced before is synced again. A flush
(`FlushPluginState`, ADR-0029 slice 2b) does the same for the files the
hosts saved into the session folder, after checking each is there, plain,
with its size, before the document names it. Every component of the path is `lstat`ed in both
folders: a symlink at `Plugin Files`, at `<sha256>` or at the file refuses
the save, so nothing reached through a link in a received folder is ever
copied into a session. A file found in neither folder refuses the save by
name, unless the file being replaced already names it. Cleanup does not
delete plugin files yet (as for states).

**Autosave.** After every committed take (the `RecordTake` operation) and
every 60 s while there are unsaved edits, the same procedure writes
`Session File Backups/<name>.autosave.sonora`. Explicit save writes the main
file. At open, an autosave with a higher `save_generation` than the main
file is offered, never applied silently. *As built (ADR-0018 update of
2026-10-27):* the engine autosaves its own document on the saver thread,
paced behind a checkpoint during a take, only once the session has a file,
named after the folder (`<folder>.autosave.sonora`), with the file's
generation plus one; `--autosave-seconds S`, 0 for never. The interface
offers it at open in a held notice.

*Amended by ADR-0303 (protocol 105, contract; the engine and interface
slices follow):* restore is applied by the engine, at the interface's
request, and is still never silent. A Load whose path carries
`kLoadRestoreAutosavePrefix` (`api/autosave_restore.h`) compares the saved
file with its autosave: not newer (lower or equal `save_generation` and
revision, or none), the file opens and the reply's
`restored_from_autosave_at` is 0; newer, the autosave's document opens, the
saved file stays the session file, the document is dirty against it,
autosaves go on to the autosave file, and Save writes the saved file as
always. The reply's time (Unix ms of the autosave) is what the interface
shows in its status line, "Restored from autosave HH:MM", beside "Revert to
saved", which sends `DiscardAutosave`: the saved file opens again and the
autosave is set aside under a rotated name, never deleted. No autosave or
restore path writes the saved file. `autosave_keep` (engine settings,
default 5, 0 to 100) is how many rotated autosave copies
`<name>.autosave.<yyyymmdd-hhmmss>.sonora` the folder keeps besides the plain
newest one. A Load without the prefix behaves as before.

*As built (ADR-0303 engine slice):* "newer" is the autosave's
`save_generation` above the file's on disk, unless the autosave was written
before the file by modification time (2026-12-27): then the file opens, the
autosave stays where it is and a held notice names it. The mix agent's save
declares a generation above both the file and its autosave on disk; the
interface's, one above the file it opened or last wrote. An autosave that does
not load
(a newer format, a MIDI sequence the bare file names) opens the file
instead, reply 0. The restored bytes are the saver's own from then on, so
the next autosave replaces them rather than keeping them as an earlier
run's. A rotated copy is written after an autosave lands, only for new
bytes, at most one per 5 minutes per file and none while a take is open,
then the copies past `autosave_keep` are pruned (the Save backups'
`<name>.<stamp>.sonora` series is a different stem and never touched).
`DiscardAutosave` reads the saved file from disk and loads it as a Load
does; refused with no saved file or during a take. As the server stops
(clean exit), and when the last interface detaches, edits no autosave holds
yet are autosaved at once, so the next launch restores them.

### Size

About 400 bytes per region in canonical form. 18 tracks with 500 regions
each is under 4 MB, written in well under a second even on a stick. Save
cost does not justify an incremental format. *Unverified: the write time of
a 4 MB file with `fsync` on the persistence partition of a real USB stick.*

## Crash recovery (what Phase 5 builds on)

The power-pull exit criterion of Phase 5 needs three things, and this format
provides them:

- **The session file is never torn** (atomic save above).
- **Takes are self-describing** (BWF mapping above). At open, any file in
  `Audio Files/` that no source references is an orphan. Orphans are listed
  and offered for recovery, using `TimeReference` and `Description` to place
  them. They are never deleted. Built (`engine/control` `orphan_offer.h`):
  at every open, and at engine start, the engine lists the takes in the
  session folder's `Audio Files/` that no source names and `left_takes`
  does not list, written by this engine (`parse_take_description()` reads
  the field back), at its rate, with audio in them. The folder holds one
  session (ADR-0018 §6), so the `Description`'s `session=` and `id=` do
  not choose: a renamed session's takes carry its old name, and are its.
  A take that is recording, or punched out and not yet closed and placed,
  is never one: no session opens while a take is open or closing (the
  Load is refused, ADR-0018 §2), and the scan at engine start runs before
  any take. The offer is one standing
  `RecoveryOffer` event (protocol 13), a line per take saying where it
  would go; the interface shows it until the operator sends
  `session.place_recovered` (each take placed through `add_closed_take()`,
  one undo step labelled "Place Recovered Takes") or
  `session.leave_recovered`, which adds the offered takes to `left_takes`
  so no later open of the session offers them again. Placement
  uses the TimeReference as the timeline position, as a closed take's does,
  until the origin term above lands.
- **A take whose header was never finalised** gets its length from the
  file size, in whole frames. That is the one write to a closed file the
  format allows. Built (`common/audiofile` `recover_take()`): the engine
  runs it over `Audio Files/` at startup, and again whenever it enters a
  session's folder (a Load that names the file, ADR-0018 §1), before
  anything records there, and says
  each recovered take as a Notice; the take is left unplaced. It touches
  only files whose bext Originator is `Sonora Engine` (another program's WAV
  may carry chunks after its data), and of those only files whose RIFF size
  is one an unfinished take has: 0 (`open()`, no checkpoint yet) or a
  checkpoint's, the header and whole frames with no pad, up to the data
  size. Up to, and not only equal: a checkpoint, and `close()`, write the
  data size before the RIFF size, so a `kill -9` between the two leaves the
  previous checkpoint's RIFF size (or 0) under the new data size. No audio
  is lost there, since the audio is flushed before either write and the
  data size counts all of it; only the RIFF size, which a reader that
  trusts it needs, is wrong, and recovery rewrites that alone. A RIFF size `close()`
  wrote, or one a metadata tool wrote when it appended `LIST` or `iXML` to a
  finished take, means the file is closed, and rule 1 leaves it as it is:
  read as audio, an appended chunk is a full-scale burst. It never shortens
  a header (a file shorter than its header is reported), and is
  idempotent. **One engine per session folder:** the engine holds an
  advisory lock on the folder (`common/platform` `FolderLock`, `flock` on
  the folder itself, so nothing is written into it) from before recovery
  until it exits or enters another session's folder, whose lock it takes
  before it lets go of this one; a second engine on the same folder is
  refused with the reason, and so is a Load of a session another engine
  holds. Without it the second engine's recovery would treat the
  first one's open takes as unfinished and cut the frame being written.
- **The header is kept valid during a take.** At every checkpoint (below)
  the disk thread patches the RIFF and data sizes, and the TimeReference
  once known, to the frames written, so a take whose engine dies reads as
  a valid file up to its last checkpoint without any recovery; recovery
  then adds what reached the file after it. The checkpoint's header counts
  no pad byte, which `close()` adds, so it matches the file as it is. Every
  drain pass (10 ms) also flushes the writer's buffer to the OS, without a
  sync, so the **loss window at `kill -9`** (the process dies, the kernel
  lives) is only what the capture rings still held: about one pass. Tested
  against `kill -9` of a recording process (`engine/core`
  `tests/posix/test_take_kill.cpp`, which prints the frames lost).
- **Audio reaches the medium on a schedule.** Written data sits in the page
  cache until the kernel flushes it, so without a sync a power cut can lose
  tens of seconds of a take. The disk thread checkpoints every open take
  file every `SessionConfig::sync_seconds` (2 s, *placeholder*): header
  patch, then `fdatasync` through `common/platform`, the folder `fsync`ed at
  the first one so the file's name survives too; never from the audio
  thread. The **loss window** at a power cut is then at most that interval
  plus the capture ring's depth, per track. A failed `fdatasync` fails the
  take with the reason (Linux clears the error, so a retry would claim data
  that is gone). *Unverified:* the `fdatasync` cost on a stick while 18
  tracks record, which must not cause a capture overrun; it sets the
  interval. A checkpoint pass drains the rings after each file it syncs, so
  the rings wait for the slowest single sync, never for the sum over 18
  tracks. `DiskThread::longest_checkpoint_ns()` is that wait, the figure to
  read: `sonora-engine` prints it at exit ("longest checkpoint") and on the
  `--record` `RESULT` line (`checkpoint_ms=`).
- **Punch takes are recovered by their own header.** A recovered orphan
  whose `Description` carries `punch=<A>-<B>` is offered for placement as
  that punch, over `[A, B)` with the session's punch crossfades. Without
  that field, or if its length cannot cover `[A, B)`, it is recovered as an
  **unused source**, never placed over existing material automatically.
- **Loop takes keep their wraps beside them** (ADR-0016 §2, §5). A loop
  take is one file per track through every pass, and `<take file>.wraps`
  next to it lists the file frame of each wrap: a 32-byte header ("SNWR",
  version 2, A and B as little-endian u64, then L as a little-endian u32
  and four zero bytes) and one 8-byte little-endian
  record per wrap, append-only, `~0` for a wrap whose boundary record a
  full ring lost, `~0 - 1` for a wrap the take made before this track's
  file opened (a late open), so its passes keep the take's numbers
  (`common/audiofile` `WrapSidecar`). Version 1 never wrote `~0 - 1` and
  reads as version 2. An engine from before wrap list version 2 reads
  versions up to 1 only and refuses a version 2 list: it recovers that take
  as if there were no list, its passes placed by loop length. A loop take's
  passes are placed by loop length wherever the list lacks a wrap (an open
  BACKLOG line). A file opened after `loop_pass_cap` keeps only passes
  numbered up to the cap, by the take's number; the wraps past it stay in
  the list (ADR-0141). The disk thread
  appends each wrap as it comes and syncs the list after the take's own
  checkpoint, so the loss window covers the wraps too. A wrap can reach the
  medium before the audio it ends, by writeback; recovery drops a wrap past
  the file's end and cuts short the pass whose end it lacks. Recovery
  (`engine/core` `recover_loop_wraps()`) reads them and derives what the
  list is missing, or all of it when there is no list, from the
  Description's `loop=<A>-<B>`, the TimeReference and the list's L (0
  when there is no list, the only L recorded so far): the first wrap at
  file frame B - TimeReference + L, each later one B - A after the one
  before, and the offer says those passes were placed by loop length. That
  is exact only if the take had no capture overrun. The offer
  (`engine.record.orphan_offer`, built) places a loop take as its passes on
  new playlists, never as one region.

What is lost in a power cut: edits since the last autosave, the undo
history, which is never saved, and at most the loss window of audio at the
end of each take being recorded. No take's placement: every take carries it
in its header.

*Unverified, and the measurement that settles it is the researcher's:*
whether `rename` plus a directory `fsync` is durable through the persistence
overlay (`home/rw` on ext4, `brain/research/usb-stick-layout.md`). Test: in
QEMU, save in a loop and kill the VM at random points 200 times; the file
must always parse and be either the previous or the next save. Repeat on a
physical stick with the power pulled, when hardware time exists.

## Opening

In order, failing loudly at the first problem that would make the session
lie:

0. The interface reads the file and sends its bytes and its path in one
   Load (protocol 16). The engine refuses it while a take is open or
   closing; otherwise it checks the path is a regular file and, once the
   bytes have passed 1 to 3 and 5, enters the file's folder ("Session File
   Backups/" counts as the folder above): its lock, recovery, the medium
   (ADR-0018 §1, §2). A refusal at any step keeps the old session, its
   document and its folder. From then on its takes, wrap lists and plugin
   states are written there, and the `SessionFolder` event says where.
1. Parse and validate (strict, as above). Failure: say where, offer the
   newest backup or autosave.
2. Version check and migration (below).
3. `sample_rate` against the backend. Mismatch: refuse, say both rates.
4. Every source against its file: exists, rate, channels, length,
   `TimeReference`. A missing file makes the source **offline**: its regions
   play silence, the UI marks them, and the session opens with a list of
   every missing file on screen. Refusing to open would be worse, because
   it would also stop the operator recording. A file shorter than `length`
   is reported the same way, and the regions past its end play silence.
   As built (ADR-0301): the plan builder leaves out every region of a
   source whose file does not open, the engine sends the standing
   `MissingMedia` set (path as stored, the reader's reason, clip count),
   and retries each such file at every plan build, so one copied back plays
   at the next edit. The stored `path` is never rewritten except by an
   explicit `RelinkSource`, which copies a file chosen outside the folder
   into `Audio Files/` first. Bounce and stem export refuse while a region
   they render is silent; recording is never refused for it.
5. Every MIDI sequence file (version 6) is read once, however many regions
   share it, and checked against the region's `data`: size, SHA-256, a
   strict decode, counts. One that is missing or damaged does not stop the
   open or drop a region (owner decision O2): its regions keep their
   windows, play nothing, cannot be edited, and the next save names the
   file again; the opener lists each one, and the take file it came from
   when there is one. A session holding more notes and events than the
   engine's `midi_max_entries` (default 2^24) is refused by name with its
   count, never opened half-loaded.
6. Orphan scan of `Audio Files/` (crash recovery above).

### Sends and aux buses

Version 11, [ADR-0022](../decisions/ADR-0022-sends-and-aux-buses.md).
Every track with audio has `"sends"`, ordered by `slot`, empty when there
is none, never absent; a MIDI track has none. The top level's `"buses"`
holds the aux buses in display order: each a stereo bus and its return
strip, returned to `monitor_bus`.

```json
"buses": [
  {
    "id": 60, "name": "Verb", "gain_db": -3.0, "pan": 0.0, "mute": false,
    "sends": []
  }
],
"sends": [
  {
    "id": 61, "slot": 0, "bus": 60, "level_db": -6.0, "pan": 0.0,
    "follow_pan": true, "mute": false, "pre": false
  }
]
```

| Key | Meaning |
|---|---|
| bus `id`, `name` | Session-unique id; any UTF-8 name. At most 256 buses. |
| bus `gain_db`, `pan`, `mute` | The return strip: gain in the model's range, balance from -1 to 1. Mix state. |
| bus `sends` | The bus's own sends, to other buses. The buses' sends never form a loop; a file with one is refused. A bus never sends to itself. |
| send `id` | Session-unique. |
| send `slot` | 0 to 9, Pro Tools' A to J. Unique on the strip; gaps are allowed. Structure, so undoable. |
| send `bus` | An aux bus of this session. A strip sends to a bus at most once. Structure. |
| send `level_db` | In the model's gain range; `-144` is Pro Tools' -INF. Mix state. |
| send `pan`, `follow_pan` | The send's own pan, -1 to 1, used when `follow_pan` is false; with it true (Pro Tools' FMP) the send pans as its strip does. Mix state. |
| send `mute`, `pre` | `pre`: pre-fader, post-insert, before the strip's fader and pan; still silenced by the strip's mute. Mix state. |
| bus `automation` | Version 18 (ADR-0027 §9): the return's lanes, as a track's (`tracks`, `automation`): `volume`, `pan` (its balance), `mute`, and `send_level` and `send_pan` on its own sends; no plugin or trim lane. Undoable. Last key of the bus. |

`monitor_bus` carries `automation` too since version 18, after
`pan_law_db`: the Master's lanes, `volume` only.

Since version 37 (ADR-0027 §10) every bus carries `"automation_mode"` after
`solo`, and `monitor_bus` after `pan_law_db`: `off`, `read`, `touch`,
`latch` or `write`, as a track's; a trim mode is refused (neither strip has
a trim lane). Mix state, not undone.

Since version 38 a bus may carry `"colour"` (0 to 15), written only when the
operator set one, and a group's `"members"` may name an explicit aux bus as
well as a track.

## Versioning

`sonora_session` is one integer that goes up by one for **any** change to
what the file can contain or what a key means. The parser is strict, so a
version cannot carry keys it does not define.

- **Backward compatibility (old file, new program): always.** The reader
  migrates in memory, one version at a time (`v1→v2`, `v2→v3`), each step a
  pure function on the parsed tree. Each step has a frozen fixture file in
  `common/model/tests/` that must load forever.
- **Before the first save over an older version,** the original is copied to
  `Session File Backups/<name>.v<old>.sonora` and is never rotated out. With
  Phase 5's A/B updates, a rollback to the previous image would otherwise
  meet a file it cannot read.
- **Forward compatibility (new file, old program): refused, loudly.** The
  message names the file's version, the program's, and the pre-migration
  backup if one exists. There is no lenient read-only mode. A lenient reader
  that ignores what it does not understand shows the operator a session that
  is not the one on disk, and a lenient writer deletes what it ignored.
- Adding a key with a default is still a version bump. That keeps the rule
  mechanical: the migration fills the default.

**v1→v2 (inserts, ADR-0012):** every track gains `"inserts": []`. Nothing
else changes. The frozen v1 fixture loads through it.

**v2→v3 (solo safe):** every track gains `"solo_safe": false`. Nothing else
changes. The frozen v2 fixture loads through it; v3's is
`v3-solo-safe.sonora`.

**v3→v4 (tempo bounds, ADR-0014 §2, `midi.md` §2.4):** the tempo map is
brought inside the bounds below. A `bpm` outside 1 to 1000 is clamped to the
nearer end; a meter denominator that is not a power of two from 1 to 64 is
rounded to the nearest one (halfway to the larger: x/3 opens as x/4, x/6 as
x/8, anything above 64 as 64). Each change is reported at open with its key
path, the old value and the new, and the version 3 file, kept as the
pre-migration backup at the first save, holds the original (owner question
O7). This is the first migration that changes a value rather than filling a
default, and the reason is stated: no integer arithmetic is exact over an
unbounded binary32 bpm, and a beat of 1/3 is not a whole number of ticks.
Nothing else changes. The frozen v3 fixture loads through it unchanged, and
`v3-tempo-out-of-bounds.sonora` checks the report; v4's is
`v4-tempo-bounds.sonora`. A version 3 session above 384 kHz is refused: a
rate cannot be changed without resampling every source, and no backend this
build drives runs there.

**v4→v5 (MIDI, ADR-0014 §3, `midi.md` §4):** every track gains
`"kind": "audio"` and the top level `"midi_sources": []`. Nothing else
changes. The frozen v4 fixture loads through it; v5's is `v5-midi.sonora`,
with one track of each kind.

**v5→v6 (MIDI sequence files, ADR-0015 §3, owner decision O5):** each MIDI
region's inline `notes`, `events` and `sysex` move under
`"data": {"inline": {...}}`, a shape only this step makes, and the reader
takes the sequence from them as version 5 did, with version 5's key paths
in any error. The first save writes one file per sequence and replaces the
lists with a reference (`midi.md` §4.4); the open says so once, and the
version 5 file is kept as the pre-migration backup. Nothing else changes.
The frozen v5 fixture loads through it and saves as `v6-midi.sonora` and
its three files in `fixtures/MIDI Sequences/`, byte for byte.

**v6→v7 (session identity, PR #132 review):** the top level gains
`"session_id": ""` and `"left_takes": []`. Nothing else changes. A version
6 file cannot carry either key. The session's first save in version 7
gives it an id, which the document takes once the file is written, as it
takes the folder's name; its takes from before carry no id and are matched
by name. The frozen v6 fixture loads through it; v7's is
`v7-session-id.sonora`, with an id and two left takes.

**v7→v8 (count-off, ADR-0020 §3):** `transport` gains
`"count_off_bars": 2`, after `punch_crossfade`. Nothing else changes. A
version 7 file cannot carry the key. The frozen v7 fixture loads through
it and saves as `v8-count-off.sonora`, byte for byte.

**v8→v9 (loop playback, ADR-0016 update "the loop on switch"):**
`transport` gains `"loop_playback"`, after `count_off_bars`: `true` when
`loop` is a range (start ≥ 0, end > start), since a version 8 roll looped
whenever one was set, and `false` otherwise. Nothing else changes. A
version 8 file cannot carry the key. The frozen v8 fixture (no loop range)
loads through it and saves as `v9-loop-playback.sonora`, byte for byte.

**v9→v10 (loop record, ADR-0016 update "loop record as a record mode"):**
`transport` gains `"loop_record"`, after `loop_playback`, with
`loop_playback`'s value, since a version 9 take was a loop take exactly when
loop playback was on. Nothing else changes. A version 9 file cannot carry the
key. The frozen v9 fixture loads through it and saves as
`v10-loop-record.sonora`, byte for byte.

**v10→v11 (sends and aux buses, ADR-0022):** every track with audio gains
`"sends": []`, after `inserts`, and the top level `"buses": []`, after
`tracks`. Nothing else changes. A version 10 file cannot carry either key.
The frozen v10 fixture loads through it and saves as `v11-sends.sonora`,
byte for byte.

**v12→v13 (automation, ADR-0027):** every track with audio gains
`"automation_mode": "read"` and `"automation": []`, after `output`. Nothing
else changes. A version 12 file cannot carry either key. The frozen v12
fixture loads through it and saves as `v13-automation.sonora`, byte for
byte.

**v13→v14 (plugin lanes, ADR-0027 §5):** nothing is filled in; only the
version changes. A version 13 file cannot carry a lane of param
`"plugin"`, nor `insert` or `key` on a lane. The frozen v13 fixture loads
through it and saves as `v14-plugin-lanes.sonora`, byte for byte.

**v14→v15 (names and colours, ADR-0023 update of 2026-11-02):** every
track gains `"colour"`, after `name`: `index % 8`, its position in the
file, which is the colour the window drew it in, so a version 14 session
opens looking as it did. No region gains a key: without one it wears its
track's colour. A version 14 file cannot carry `colour` on a track or a
region. The frozen v14 fixture loads through it and saves as
`v15-colours.sonora`, byte for byte.

**v15→v16 (trim, ADR-0027 §8 slice 5):** nothing is filled in; only the
version changes. A lane's `param` may be `"volume_trim"`, a relative dB
from -60 to +12 summed with the volume, and a track's `automation_mode`
`"write_trim"` (`"trim"` was a name before, refused by the checks). A
version 15 file cannot carry either. The frozen v15 fixture loads through
it and saves as `v16-trim.sonora`, byte for byte.

**v16→v17 (plugin files, ADR-0029 slice 2):** nothing is filled in; only
the version changes. An insert's `state` may carry `files`, written only
when the state names at least one. A version 16 file cannot carry it. The
frozen v16 fixture loads through it and saves as
`v17-plugin-files.sonora`, byte for byte.

**v17→v18 (mute, send and strip lanes, ADR-0027 §9):** every bus gains
`"automation": []` after `sends`, and `monitor_bus` `"automation": []`
after `pan_law_db`. A lane's `param` may be `"mute"`, `"send_level"` or
`"send_pan"`, the last two with `send`. A version 17 file cannot carry any
of them. The frozen v17 fixture loads through it and saves as
`v18-strip-lanes.sonora`, byte for byte.

**v18→v19 (groups, clip gain and record modes; ADR-0041, ADR-0042,
ADR-0043; one version for the three):** the session may hold `"groups"`
(ADR-0041), written only when there is a group. A region may carry
`"gain_line"`, written only when it has points: an array of `{"at", "db"}`
objects, `at` a frame of the region's *source* (so a move, trim or split
never rewrites it), strictly increasing, at most 256, `db` from -144 to +24
on top of the region's `gain_db`. The gain between two points is linear in
amplitude, held before the first and after the last. `transport` gains
`"input_only": false`, `"rolls_on": true` and `"quick_punch": false`, after
`loop_record`, and every audio track `"track_punch": true`, after
`solo_safe`; a MIDI or instrument track has none. A version 18 file cannot
carry any of these. The frozen v18 fixture loads through the migration and
saves as `v25-current.sonora`, byte for byte (the current fixture was
`v19-current.sonora` until version 24; versions 20 to 25 change nothing in it).

**v23→v24 (clip groups and loops, ADR-0052):** a region may carry
`"clip_group"`, the id of a region of the same playlist (the group's name),
and `"loop"`, a repeat number from 1; each is written only when non-zero, after
`fade_out`. A repeat (`loop` above 0) must have a `clip_group`. Nothing is
filled in. A version 23 file cannot carry either key, and a file at 23 or
lower that does is refused by the migration, as a reader of that version
would. Versions 20 to 23 are other work's (reserved when this landed); each
adds its own step to the migration table.

**v24→v25 (hardware output paths, ADR-0060):** an aux bus may carry
`"hardware"`, the first of the pair of device outputs it plays on (even, from
0), written only when it is a path, after `output`. The Master's pair and
another path's are refused. Nothing is filled in; a file at 24 that holds the
key is refused by the migration.

**v27→v28 (Record Safe, ADR-0245; 26→27 is ADR-0244's):** an audio track may
carry `"record_safe": true`, after `track_punch`, written only when the track
is record-safe (`false` is refused); a MIDI or instrument track has none. The
engine will not arm a safe track. Nothing is filled in: an older file opens
with no track safe, and a file at 27 or lower that holds the key is refused by
the migration.

**v28→v29 (session key, ADR-0247):** the session may carry `"key"`, after
`left_takes`: a tonic and a mode as one string, `"A minor"`, `"C# major"`
(sharps, the mode `major` or `minor`), written only when the session has a
key. Any other spelling is refused. Nothing is filled in: an older file opens
with no key, and a file at 28 or lower that holds it is refused by the
migration.

**v29→v30 (direct hardware outputs, ADR-0273):** a path's `"hardware"` may be
any output from 0, and the bus may carry `"hardware_width": 1` (a mono path;
left out when 2, and `2` written is refused) and `"implicit": true` (made by
RouteToHardware; `false` is refused), after `hardware`, only on a path. Paths
may share outputs with each other and with the Master. Nothing is filled in:
a file at 29 or lower that holds either key, or an odd `"hardware"`, is
refused by the migration.

**v30→v31 (overlapping groups, ADR-0287):** a track may be a member of more
than one group; a single group still names a track once. The writer is
unchanged, so a file without overlap differs from its version 30 save only in
`sonora_session`. Nothing is filled in: a file at 30 or lower that names a
track in two groups is refused by the migration, and a build that reads up to
30 refuses a version 31 file whole. `v30-groups.sonora` is a version 30 file
with groups.

**v31→v32 (two or more audio interfaces, ADR-0289):** an audio track may carry
`"input_unit"`, a string: the boot-stable unit key of the interface its
`"input"` channels are counted on (channel indices stay that interface's own).
Written only when it is not the clock master's; an empty string is refused.
Nothing is filled in: a track without it records from the master, the one
device every older session knew, so a version 31 file opens unchanged and
resaves differing only in `sonora_session`. A file at 31 or lower that holds
the key is refused by the migration, and a build that reads up to 31 refuses
a version 32 file whole. The current fixture is `v32-current.sonora`.

**v34→v35 (strip filters, ADR-0371; 33→34 is another change's number and
carries nothing here):** an audio track may carry `"filters"`, after
`record_safe`: `{"hp": {"on", "hz", "slope"}, "lp": {...}}`, the strip's
high-pass (20 Hz to 2 kHz) and low-pass (1 to 20 kHz), slope 12 or 24.
Written only when not the default (both out, 80 Hz and 12 kHz, 12 dB/oct);
the default written is refused, as is a value out of range. Nothing is
filled in: a version 33 or 34 file opens with both filters out and plays as
before. A file at 34 or lower that holds the key is refused by the
migration. The current fixture is `v35-current.sonora`.

**v36→v37 (strip automation modes, ADR-0027 §10):** every bus and
`monitor_bus` gain `"automation_mode": "read"`, which is how a version 36
session played their lanes. A file that already holds the key keeps it and
is checked as a current one.

**v37→v38 (bus colours and bus group members, ADR-0041 §6):** nothing is
filled in. A file at 37 or lower that holds a bus `"colour"` is refused.

**v38→v39 (input trim and phase, ADR-0387):** an audio track may carry
`"input_stage": {"trim_db", "invert"}`, after `filters`: the strip's input
trim (-24 to +24 dB) and phase switch, before the strip filters. Written only
when not the default (0 dB, false); the default written is refused, as is a
trim out of range. Nothing is filled in: a version 38 file opens neutral and
plays as before; one that holds the key is refused by the migration. The
current fixture is `v39-current.sonora`.

**v19→v20 (VCA masters and folders; ADR-0048):** the session may hold
`"vcas"`, written only when there is one: objects with `id`, `name`,
`members` (track ids, none allowed), `gain_db` and `mute`; and `"folders"`,
likewise written only when there is one: `id`, `name`, `members`. A track is
in at most one folder and on any number of VCAs; ids share the one id space
and a member must be a track. Absent means none. A version 19 file cannot
carry either key, so one that does is refused. The frozen v19 fixture loads
through the migration and saves as `v20-current.sonora`, byte for byte.

Worked example, the Phase 3 mixer's migration, at the next free version: `monitor_bus` becomes
`mixer.buses[0]` named "Main" with the same `outputs`, `gain_db` and
`pan_law_db`; each track gains `"output": <id of Main>` and empty `sends`
(inserts already exist from v2), and buses gain empty `inserts`. Nothing about regions changes. If that migration turns out to
need anything other than filling defaults, Phase 2's format was wrong, and
that is the test of this design.

## Interchange constraints (Phase 4, AAF)

Fixed now so the Phase 4 round trip is a mapping, not a redesign. Each line
is what AAF holds and how the format matches it.

| AAF | Native | Note |
|---|---|---|
| Source mob, MobID | `sources[]`, `umid` | Why `umid` exists. A source without one gets one generated at export, and the report says so. |
| Composition mob, one timeline slot per track channel | `tracks[]`, `source[]` per channel | Multi-mono slots map to per-channel `source` entries without conversion. |
| Slot edit rate | `sample_rate` | Edit rate = sample rate, so positions stay integers. AAF from video-rate editors (e.g. 25/1) is converted at import with exact rational arithmetic, and the report states any rounding. |
| `Sequence` of `SourceClip`, `Filler` | non-overlapping `regions` | The non-overlap invariant is the reason the mapping is direct. |
| `Transition` | `crossfades[]` | Same shape: between two clips, overlapping each by its handle. |
| Fade on a lone clip | `fade_in`, `fade_out` | *Assumption:* represented by `SourceClip`'s optional fade properties. Which representation libaaf reads and writes, and what other DAWs emit, is for the researcher before Phase 4. |
| `Timecode` component | `timecode.origin`, `fps` | Export rounds `origin` to a frame boundary and reports it if it was not on one. |
| Markers (`DescriptiveMarker`) | `markers[]` | |
| Region / clip gain | `gain_db` | AAF `OperationGroup` with an audio gain effect. |
| Volume and pan automation | *(not in v1)* | Phase 4's exit criterion needs it. It arrives as a version bump with sample-anchored breakpoints, the same integer rule. |
| — | inactive playlists, unused sources | Not representable as a composition. Export drops them and the `ConversionReport` lists them (ADR-0007 §4.5). |

What would have painted us into a corner, and is therefore excluded from
the format: float or timecode positions; overlapping layered regions;
sources identified only by path; positions in musical time for audio;
sources outside the session folder.

`.ptx` import (libptformat) and AAF import produce a `model::Session` and are
saved by this writer. The engine and the UI only ever open native files
(ADR-0007 §4.5).

## Not in version 1

Inserts arrive in version 2, solo safe in version 3, the tempo bounds in
version 4 and MIDI in version 5 (above; [`midi.md`](midi.md), ADR-0014).
Still not in the format: automation, sends, VCA, groups, an instrument
track's instrument (ADR-0014 M-5), clip-based time stretch, video,
interface state (zoom, scroll, window layout; ADR-0007 §5 puts it outside
the session), and the undo history. Each is a version bump when it arrives.

## Open questions

- Which AAF fade representation to emit (above); researcher, before Phase 4.
- Whether Phase 2's take writer writes `bext` v1 with a UMID or leaves it to
  Phase 4. The format allows either; the recovery story works without it.
- Durability of rename on the persistence overlay (above); researcher.
