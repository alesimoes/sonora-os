# AS Guitar Layer

A distorted rhythm guitar loses its attacks: the notes melt into one dense
band. AS Guitar Layer finds the notes the guitar plays and adds a **clean
plucked-string layer** that plays the same notes, mixed low under the
guitar, so every note is heard again. It does not saturate, excite or
generate harmonics from your guitar: the layer is synthesized from the notes
alone.

Nothing here is MIDI. The notes live in the window and in a small file next
to the rendered audio, never on a MIDI track.

## Open it

In the Mix window, open the insert menu of a guitar track or of the guitar
bus and choose **Guitar Layer...**. If that strip already has a layer, the
window opens with its notes and settings as you left them.

## 1. Analyze

Press **Analyze**. The guitar is rendered offline (nothing plays) and its
notes are found: where each starts and ends, its pitch, power chords (root,
fifth, octave), palm mutes, and how sure the analysis is. Press **Stop** (or
Escape) to cancel.

A stereo guitar is analysed on its middle. Chords of three or more notes are
found where possible but shown muted, because their pitches under heavy
distortion are often wrong: unmute them if they are right. If the guitar is
silent or too noisy, the window says no notes were found and Render stays off.

## 2. Review

Each note is a bar on its pitch, over a lane of semitones. A pale bar is a
note the analysis was less sure of; a hatched bar is palm-muted; an outline is
muted (it will not sound). Notes under the **Threshold** knob start muted.

| Do this | How |
|---|---|
| Select | click a note; Shift+click adds; Ctrl+A selects all |
| Mute / unmute | **M** |
| Delete | **Delete** or Backspace |
| Up / down a semitone | **Up** / **Down** |
| Move its start or end | drag the bar's left or right edge |
| Zoom | Ctrl+wheel |

A note you touched keeps your choice when you move the Threshold. The
analysis never invents a note to fill a gap: what it missed you leave out.

## 3. Shape

| Knob | Range | Default | What it does |
|---|---|---|---|
| Level | -40 to 0 dB | -12 dB | how far under the guitar the layer sits |
| Low Cut | 20 to 1000 Hz | 250 Hz | keeps the layer out of the guitar's lows |
| Presence | -12 to +12 dB | 0 | on top of the 2-5 kHz target |
| Air | -12 to +12 dB | 0 | on top of the target above 9 kHz |
| Pluck | 0 to 100 % | 50 % | dark (picked mid-string) to bright (at the bridge) |
| Decay | 0 to 100 % | 50 % | short to long ring |
| Threshold | 0 to 1 | 0.60 | notes less sure than this start muted |
| Fizz Tol | 0.25 to 6 dB | 1.0 dB | how far over the target 5-9 kHz may go |

**Reference**: choose an audio file whose guitar brightness you like (type
its path, or drop it on the panel). The layer's presence and air are fitted
toward it. With no reference the layer sits 2 dB brighter in presence and
1 dB in air than your own guitar.

The **fizz rule** always holds: in every second of the layer, the 5-9 kHz band
ends at most the Fizz Tol over its target. If a target could not be met, the
window says so after the render.

## 4. Render

Press **Render**. The layer is written to the session's `Audio Files/` as
`<guitar> Layer.wav`, with `<guitar> Layer.guitarlayer.json` beside it (the
notes, including muted ones, and the settings), and placed as a new track
**<guitar> Layer** on its own bus, **<guitar> Layer Bus**, which plays where
your guitar plays. It is one undo step: **Undo** in the window (or Edit >
Undo) removes the track, the bus and the region. The file stays on disk.

To change it later, open the window again: edit the notes or the knobs and
render again. A new render never overwrites an earlier file (it is numbered),
so anything already using the old file keeps sounding as it did.

**Audition** is not available yet: render, listen, and undo if you do not
like it.

## Limits

- Notes from C2 to C7; drop tunings below C2 are not followed.
- Three-note and larger chords are shown muted by default.
- The analysis and the render are offline: a three-minute song takes several
  seconds, never the audio thread.

## From the command line

    sonora-analyze guitar-layer analyze guitar.wav --source "Gtr Bus" --out notes.json
    sonora-analyze guitar-layer render guitar.wav --analysis notes.json \
        --session /path/to/session [--reference ref.wav] --out rendered.json

See [command-line-analysis.md](command-line-analysis.md) for exit codes.
