# Plan: audio.import.mp3 - MP3 import into tracks and every reference loader

Status: approved
Written by: rt-engineer (authorised by the coordinator, 2026-12-14)   Dispatched by: coordinator   Architect sign-off: coordinator, 2026-12-14

## 1. Goal and user experience  (architect)
The operator picks an MP3 in Import Audio (or the agent runs
`session.import_audio` on one): it becomes a new track, converted once to a
BWF at the session rate, lined up sample for sample with the WAV the MP3 came
from. Every reference loader (Tone Match, Tone Match Drum, neural DI/dry, Mix
Balance, Mix Assistant "From reference", Master Assistant, Vocal Glue and
the other `sonora-analyze` file inputs) accepts an MP3 as it accepts a
WAV. Sync Tracks reads session tracks, so it takes an MP3 once imported.
A corrupt or truncated MP3 is refused with its reason, nothing written.
Out of scope: FLAC/AIFF/OGG/AAC import; captures and impulse responses (.nam,
IR wav); the session's own files (stay BWF); the audio thread.
Acceptance: `ctest -R 'audio_import'` and `ui_import` pass.

## 2. Design  (visual-designer)
N/A - no new screen; the Import browser line gains an "MP3" prefix and the
pickers' filters list `*.mp3`.

## 3. Contracts and integrations  (architect + owner engineer)
N/A for contracts/: no wire, header or session-format change. ADR-0378.
Reserved numbers: ADR-0378; no protocol or format version.

## 4. DAW core  (rt-engineer)
`common/audiofile`: `AudioFileReader`, private `Mp3Reader`, vendored minimp3;
`probe_audio`/`import_audio` over the seam. Nothing reachable from
`Session::process()` changes.
Acceptance: test_audio_import_mp3 green.

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)
`plugins/analyze` readers of operator files switch type to `AudioFileReader`.
Acceptance: analyze tests still green in the gate.

## 6. UI  (ui-engineer)
`import_model.cpp` lists MP3 as importable; `RefxPanel.qml` and
`MixBalanceTarget.qml` filters list only what opens; `ui/tone_match`
reference probe and the two Tone Match controllers over the seam.
Acceptance: test_import (browser refusal of a fake .mp3).

## 7. Tests  (tester)
`common/audiofile/tests/test_audio_import_mp3.cpp` (label audiofile):
refusals everywhere; with LAME a tagged round trip (length, zero lag, seek,
48 kHz conversion, truncation). `ui/qt/tests/test_import.cpp` extended.

## 8. QA  (tester)
Import an MP3 guide made from a session bounce and null it against the bounce;
load an MP3 reference in Mix Balance and Tone Match.

## 9. Quality checks
No RT path touched. Vendored code compiled with its warnings off in its own
unit. Files stay under 500 lines.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`, `gates-and-checks.md`.

## 11. Dependencies and order
One PR.
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| all | rt-engineer | M | high | opus | feat/mp3-import | main | common/audiofile, plugins/analyze, ui/tone_match, ui/qt (import, refx, mix balance) |
