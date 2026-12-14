# Importing audio: WAV, BWF and MP3

Import Audio (File > Import > Audio) brings WAV, BWF and MP3 files into the
session as new tracks. Each file is converted once, off the audio thread, to a
BWF at the session's sample rate inside the session's `Audio Files` folder;
the original is never touched, and the session itself only ever holds BWF
files (ADR-0378).

## MP3 guides line up with their source

An MP3 made by LAME (and most encoders) carries a tag that says how many
samples of silence the encoder added at the start and the end. Sonora removes
them, so an MP3 guide made from a bounce sits on the same samples as the
bounce: drop both at the session start and they null apart from the codec's
loss. An MP3 without that tag keeps the decoder's own delay (about 529
samples), because nothing in the file says how much it is.

An MP3 is copied as 32-bit float: its decode can pass full scale, and a float
copy keeps those peaks instead of clipping them.

## What is refused, and why

The browser lists every audio file in the folder; one it cannot import stays
in the list, dimmed, with the reason:

- not a WAV, BWF or MP3 file (Sonora looks at the bytes, not the name: a WAV
  named `.mp3` still imports);
- "the MP3 is truncated": the file's tag promises more audio than it holds,
  as after an interrupted download;
- more than two channels;
- FLAC, AIFF, OGG, M4A and other formats: "Cannot import yet".

Nothing is left in `Audio Files` when an import fails or is cancelled.

## References in the comparison tools

The same reader opens the reference files of Tone Match (and Tone Match
Drum, and the neural DI/dry files), Mix Balance, the Mix Assistant's "From
reference...", the Master Assistant and Vocal Glue, and every
`sonora-analyze` command that takes a file you choose: an MP3 reference works
wherever a WAV one does. Sync Tracks works on the session's tracks: import
the MP3 into a track first. Captures and impulse responses (`.nam`, cabinet
`.wav`) are not references and still take only their own formats.

The decoder is minimp3 (public domain, CC0), built into Sonora: no extra
package is needed on any system.
