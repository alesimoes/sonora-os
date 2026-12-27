# Sonora user guide

Short pages for the engineer at the desk. Each one says what a feature is,
how to use it, what its limits are and what it does not do. Every statement
was checked against the code or the ADR it names; a feature that is only a
contract, or only a command, says so.

| Page | Covers |
|---|---|
| [Insert panel](insert-panel.md) | cells that grow with their content, drop-downs, a panel you can widen (ADR-0304) |
| [Importing audio](import-audio.md) | WAV, BWF and MP3 into tracks and as references; MP3 guides line up with their source (ADR-0378) |
| [Missing audio files](missing-files.md) | a missing file plays silence; Locate and Skip (ADR-0301) |
| [Autosave and Revert to saved](autosave-and-restore.md) | quiet autosave, five copies, coming back to the last session (ADR-0303) |
| [Bounce Mix](bounce.md) | -9 LUFS by default; Selection, Loop and Custom ranges (ADR-0302) |
| [Keys, groups and scrolling](keys-groups-scrolling.md) | Pro Tools keys, fades, Ctrl+Shift on groups, middle-button pan (ADR-0299, ADR-0300) |
| [Mixer strips](console-strips.md) | exclusive solo and the other clicks, peak level in numbers, aux returns: wheel, typed pan, Touch automation (ADR-0024, ADR-0027) |
| [Track filters](track-filters.md) | the top of every audio strip: input trim, phase, a high-pass and a low-pass, above the inserts (ADR-0371, ADR-0387) |
| [Automation Dip](automation-and-range-edits.md) | lower or raise the volume of every track in a range by X dB, relative to its rides, one undo (ADR-0363); the lane scale, 1 dB grid and snap (ADR-0364) |
| [Moving clips between tracks](clip-moves.md) | Drag a clip to another track, Ctrl or Alt to copy, Shift to keep the time; what is refused and why (ADR-0375) |
| [Trim and Grabber sub-modes](tool-sub-modes.md) | Standard / Stretch / Loop and Time / Separate / Object: F6 and F8 again, the button list, what each drag does (ADR-0376) |
| [Mix Assistant and the Claude option](mix-assistant.md) | native suggestions, and the opt-in Claude layer (ADR-0307, ADR-0155) |
| [Tone Match](tone-match.md) ([pt](tone-match.pt.md)) | match a guitar chain to a reference; the neural fit, what it needs and what does not work yet (ADR-0309, ADR-0323) |
| [AS Neural Tube](sonora-tube-drive-neural.md) ([pt](sonora-tube-drive-neural.pt.md)) | the first neural plug-in: where it is, its controls, CPU, limits (ADR-0322) |
| [Shared tone library](tone-library.md) ([pt](tone-library.pt.md)) | import your own `.nam` captures and cabinet `.wav` responses once per machine; licences |
| [Tonal Trim](tonal-trim.md) | adaptive +/-3 dB master EQ, its controls, latency and limits (ADR-0333) |
| [Finisher and Finisher Track](finisher.md) ([português](finisher.pt.md)) | the adaptive last stage of the master and its per-instrument variant: how to use it, stages, ceilings, profiles, what the tips mean, limits |
| [Sync Tracks](sync-tracks.md) | align every track's note heads to a reference: cuts, slides and crossfades as one undo step; tempo and key (ADR-0353) |
| [AS Guitar Layer](guitar-layer.md) | a clean plucked layer that follows the notes of a distorted guitar: analyze, review notes, shape, render to a new track as one undo step; never MIDI (ADR-0381) |
| [Listen on Phone](listen-on-phone.md) | hear the monitor output on a phone on the same network; play and stop, locked during a take; security and firewall (ADR-0361) |
| [Command-line analysis](command-line-analysis.md) | `sonora-analyze vocalglue harmony`, `master`, `mixbalance` |
| [Model licences](model-licences.md) | the "NC model" label, personal use only (ADR-0321) |

No page names a brand, a product or an artist for anything of ours (ADR-0011).
The one exception is the tone library page, which names the outside download
sites the owner asked for (2026-11-29), as places to get your own files.
