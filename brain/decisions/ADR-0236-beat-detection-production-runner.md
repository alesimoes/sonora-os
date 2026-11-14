# ADR-0236 - Beat detection: the production runner is built inside ui/beat

- Status: Accepted
- Date: 2026-11-14
- Item: `time.beat_detection.r1114`
- Amends: ADR-0114 (closes its "no runner reachable" amendment)

## Summary

`tempo.edit detect` now reaches `sonora-analyze`. The 3-argument
`beat_command(ec, text, why)` in `ui/beat` builds a `ProcessBeatRunner` for
each call through an injectable `RunnerFactory`; the default factory is
`make_process_runner`. A missing analyzer or an unknown audio file refuses
with its reason. The child runs on the UI thread, bounded by the process
wait, never on the audio thread. No file under `ui/qt` or `contracts/`
changes.

## Context

ADR-0114 left `tempo.edit detect` refusing plainly: `edit_tempo.cpp` calls the
3-argument overload, which had no runner to give. `edit_tempo.cpp`,
`edit_controller.h` and `ui/qt/CMakeLists.txt` are held by other work, so the
wiring has to live in `ui/beat` alone.

## Decision

1. `RunnerFactory = std::function<std::unique_ptr<BeatRunner>(EditController&,
   std::string& why)>`; `beat_command(ec, factory, text, why)` builds a runner
   per call and refuses with `why` when none is returned. The 3-argument
   overload passes the default factory.
2. `make_process_runner`: executable = argument, else `SONORA_ANALYZE_EXE`,
   else `sonora-analyze` beside the running binary (`platform::executable_dir`).
   It must exist, else refusal naming the path.
3. File of a source: its pool path when absolute; a relative path is joined to
   a session directory the caller supplies. `EditController` exposes none, so
   the default passes none and a relative path refuses ("not known here"). This
   is reported to the architect: a public session directory accessor (or an
   absolute path in the pool) closes it.
4. The report is a unique file in the platform temp directory, removed when
   the runner is destroyed.

## Rationale

The factory is the seam tests need (a fake runner, no process) and the default
needs no state, so there is no global. Refusing when the exe or file is unknown
follows "a control that lies is worse than a missing one".

## Consequences

- Detection works for sessions whose sources carry absolute paths and where
  `sonora-analyze` ships beside the UI; relative-path sessions refuse until the
  session directory is exposed.
- The UI thread blocks for the length of the analysis (seconds); accepted by
  ADR-0114, the audio thread is untouched.

## Alternatives

- A global runner setter on `ui/beat`: rejected, hidden state and test order
  dependence.
- `QProcess` in `ui/qt`: rejected, ties the Qt-free module to Qt and touches
  held files.
- An engine command: rejected, ADR-0114 keeps detection offline and out of the
  protocol.
