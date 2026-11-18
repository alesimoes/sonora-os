# Agent queue (V1)

V1 is recording, improving the mix, improving vocals, and analysing and
correcting the mix. MIDI, virtual instruments, video and immersive are out
(owner). The coordinator launches the next line the moment an agent reports,
at most 10 working. Each launch is a whole task, one PR; contracts go first.
The coordinator reserves ADR numbers and the protocol version at launch.

## In flight and next

| Order | Item | Agent / tier | Waits on |
|---|---|---|---|
| 1 | ui.editing.navigation_keys U3: bind keypad recall and Tab / Ctrl+Tab, keymaps README | ui-engineer | in flight (PR) |
| 2 | ui.comping slice A: Make Main (`comp.make_main`) | ui-engineer | PR #997 merged |
| 3 | ui.comping slice B: record-path punch (high risk) | rt-engineer, opus | PR #997 merged |
| 4 | plugins.response-graphs D2: amp graph | architect (contract), then dsp-engineer | a contract |
| 5 | refactors, own PRs: `shell_model.cpp`, `InsertPanel.qml`, `NewTracksDialog.qml` | refactor-engineer | none |

## Hardware-gated (owner steps)

UMC1820 (drivers.umc1820.*, multi-interface with two), graph benchmark runs
(laptop 18x4 and UMC1820), tuner listening run, reverb/delay listening run,
soak and 24 h, Windows VST3 tuner check, MTC/LTC on hardware.

## Owner decisions open

- lock notifications
- who runs the comping human exit test (ui.comping.exit_test stays `doing` until the signed run)
