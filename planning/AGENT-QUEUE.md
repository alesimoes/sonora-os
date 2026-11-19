# Agent queue (V1)

V1 is recording, improving the mix, improving vocals, and analysing and
correcting the mix. MIDI, virtual instruments, video and immersive are out
(owner). The coordinator launches the next line the moment an agent reports,
at most 10 working. Each launch is a whole task, one PR; contracts go first.
The coordinator reserves ADR numbers and the protocol version at launch.

## In flight and next

| Order | Item | Agent / tier | Waits on |
|---|---|---|---|
| 1 | ui.editing.navigation_keys: the transients half | ui-engineer | none (U3 merged, #1011) |
| 2 | ui.comping slice A: Make Main (`comp.make_main`) | ui-engineer | built on local branch `ui-comping-make-main` (827736ea3): rebase, resolve `ui/qt/CMakeLists.txt`, open the PR |
| 3 | ui.comping slice B: record-path punch (high risk) | rt-engineer, opus | PR #997 merged |
| 4 | plugins.response-graphs D2: amp graph | architect (contract), then dsp-engineer | a contract |
| 5 | refactors, own PRs: `shell_model.cpp`, `InsertPanel.qml`, `NewTracksDialog.qml` | refactor-engineer | none |

## Deferred to final acceptance (no owner wait)

Owner rule, 2026-11-18: hardware and listening checks (UMC1820 items, graph
benchmark runs, tuner and reverb/delay listening, soak and 24 h, Windows
VST3 tuner check, MTC/LTC on hardware) are done by simulation and listed in
`planning/FINAL-ACCEPTANCE.md`. They never block a task or a PR.

## Owner decisions open

None. The lock-notification question was settled by the quiet lock toast
(#1014); the comping human run is a FINAL-ACCEPTANCE line.
