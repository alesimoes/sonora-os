# ADR-0378: MP3 import and reference files through one decoding seam (minimp3, vendored)

Status: Accepted (rt-engineer, 2026-12-14; plan `planning/plans/audio.import.mp3.md`).
Owner request, 2026-12-14: import MP3 into a track (a guide) and into the
comparison tools.

## Summary

- §1: `sonora::AudioFileReader` (common/audiofile) is the one reader for audio
  brought in from outside the session: WAV/BWF/RF64 go to `WavReader`, MP3 to a
  private `Mp3Reader`. The bytes decide, never the file name.
- §2: The decoder is minimp3 (CC0), vendored unmodified under
  `common/audiofile/third_party/minimp3`, built in its own unit with
  `MINIMP3_NO_STDIO`. Not libmpg123.
- §3: The LAME/Xing tag's encoder delay and padding are removed, so an
  imported guide lines up sample for sample with the WAV it was made from. An
  MP3 without the tag keeps the decoder's delay (no data says how much).
- §4: A truncated tagged file, random bytes, an empty file are refused with a
  reason; the destination is never left half-written.
- §5: The session's own files stay BWF. Import converts once, off every
  real-time path; an MP3 is copied as 32-bit float (its decode may pass full
  scale). The audio thread and the playback disk reader are unchanged.

## Context

Import read WAV only (`audio_import.cpp` over `WavReader`). The analysis CLI
(`sonora-analyze`) and the reference probe (`ui/tone_match`) read reference
songs the same way, while `MixBalanceTarget.qml` already advertised FLAC, AIFF,
OGG and MP3, none of which opened. References and guides usually arrive as MP3.

## Decision

### §1 The seam

`AudioFileReader` has WavReader's shape (`open`, `channels`, `sample_rate`,
`frames`, `time_reference`, `read(start, count, float*)`) plus `kind()` and
`floating()`, so a consumer changes a type name, not its loop. A file that
starts `RIFF`/`RF64`/`BW64` is a WAV; anything else is tried as MP3, and its
error is the MP3 one only when the first bytes look like MPEG audio (else "not
a WAV, BWF or MP3 file"). `readable_audio_extension()` is the pickers' hint.

Consumers moved to it: `probe_audio`/`import_audio` (the Import Audio browser,
the agent's `session.import_audio`), `ui_tone_match::probe_reference` (Tone
Match, Mix Balance, Master Assistant, Vocal Glue reference loaders), the Tone
Match DI and neural dry pickers, and every `sonora-analyze` command that reads
an operator file (tone, tonematch, tonematch-neural, master, mixbalance, refx,
vocal, vocalglue, key, beat, timbre). Readers of session audio (Sync
Tracks, the stem and seat renders), impulse responses and captures keep
`WavReader`: Sync Tracks works on session tracks, so an MP3 reaches it by
being imported into a track first.

### §2 Why minimp3, not libmpg123

- Windows and static builds: ADR-0263 had to turn MP3 *export* off for MSVC
  and static links because LAME is LGPL and may only be linked shared.
  libmpg123 is LGPL-2.1 too, so the same hole would open for import. minimp3
  is CC0 (public domain dedication): it links into every build, the MSVC
  portable job included, and no package, DLL or licence notice is required
  (we still credit it).
- Size and surface: two headers, no dependencies, no I/O of its own once
  `MINIMP3_NO_STDIO` is set (so common/audiofile stays a neutral module,
  ADR-0008 §1); Sonora reads the file into memory itself (1 GiB cap).
- Gapless: `mp3dec_ex` parses the Xing/Info and LAME tags and applies delay
  and padding, with sample-accurate seeking.
- Cost accepted: we carry a pinned copy (commit and hashes in
  `third_party/minimp3/SONORA.md`) and update it by hand.

MP3 patents have expired; no proprietary or unlicensed component is added.

### §3 Alignment

minimp3 counts the delay as the tag's encoder delay plus 529 (the decoder
delay) and the padding minus 529, which is what LAME writes for. The test
encodes a chirp with a LAME tag, imports it, and requires the exact source
length and a best cross-correlation lag of zero.

### §4 Failure

- Random bytes: `mp3dec_detect_buf` needs a run of valid frame headers, not one
  sync word.
- Truncated: with a tag, the frames present are counted and compared with the
  tag's promise at open; short is refused ("the MP3 is truncated"). Without a
  tag a cut file is indistinguishable from a short one and imports short.
- A decode error mid-file makes `read` return -1, and import's existing path
  removes the destination ("the file ends before its header says it does").

### §5 What does not change

Session sources, takes, the bounce path and `DiskReader` stay WAV/BWF. FLAC,
AIFF, OGG and AAC import are not part of this decision; their pickers no
longer advertise them.

## Consequences

- Every build reads MP3; no image or packaging dependency is added.
- `tools/check-deps.sh` sees no new module edge.
- Tests: `common/audiofile/tests/test_audio_import_mp3.cpp` (portable part
  always; the LAME round trip when the build has LAME), `ui/qt/tests/test_import.cpp`.
