# RT audit of four merged engine PRs (#1092, #1107, #1109, #1076)

Date: 2026-11-21. Read-only audit against `origin/main` at 12275497d; no
build or test was run. Method: rt-audit skill, from `Session::process()`
outward, plus the storage and recovery paths of #1092.

## Verdict

**No blocking finding.** None of the four PRs adds an allocation, free,
lock, syscall, log or throw to the call graph `Session::process()` reaches.
Two non-blocking items below, one of them pre-existing.

## Real-time call graph: what changed

| Function | PR | Verdict | Note |
|---|---|---|---|
| `Session::mix_node` (session.cpp:2148-2151) | #1109 | safe | passes the segment's timeline `from` to the tap; one acquire load of `master_tap_` as before |
| `MasterTap::push(l, r, n, from)` (master_tap.h:31-36) | #1109 | safe | one acquire load and a compare; `from + n > gate` guarantees `skip < n`, so `n - skip` never underflows; forwards to the existing push |
| `MasterTap::push(l, r, n)` (master_tap.h:38-54) | unchanged | safe | stack buffer of 512 floats; whole-chunk `write_space` check, a short write is counted in `lost_`, never partial, never waits |
| `Session::process` runner load (session.cpp:1335) | #1107 | safe | type rename `InsertChainRunner` -> `ChainRunner`; same acquire load, same virtual calls |
| `Session(SessionConfig, ChainRunner*)` (session.cpp:216) | #1107 | safe (not RT) | delegating constructor then a release store; no backend can call `process()` before the constructor returns |
| `DiskReader` (disk_reader_files.cpp) | #1076 | not RT | pure move out of disk_reader.cpp; disk thread only |
| `playback_controller`, `plan_builder_regions`, `missing_source`, `engine_control_server_missing` | #1076 | not RT | control thread: `stat`, `fopen`, `std::string`, `std::function` all stay off the audio thread; a Missing clip is left out of the plan, so the audio thread sees no new state |
| `session_restore`, `autosave_rotation`, `SessionFolder::adopt_autosave`, `SessionSaver::rotate_autosave` | #1092 | not RT | control and saver threads only; no caller from session.cpp |

## Atomics and handoff

- `MasterTap::start_at_`: written (release) at bounce_realtime.cpp:89 before
  `set_master_tap()` publishes the tap (release, :93); the audio thread
  acquires `master_tap_` before it reads `start_at_`, so the gate is always
  visible. Never written while the tap is installed. Correct.
- `chains_` (`ChainRunner*`): unchanged protocol; the new constructor stores
  before any callback can exist.
- Plan swap (#1076): plans still go through the existing slot and deferred
  release; #1076 only changes what the builder puts in a plan.
- MasterTap ring: SPSC, frame-aligned whole-chunk writes, an overrun is
  counted and turned into a failed bounce (`lost_text`), never silently
  dropped.

## Storage and recovery (#1092)

- Rotated copy (`AutosaveRotation::write_copy`, autosave_rotation.cpp:25-47):
  exclusive tmp, `fwrite`, `sync_data`, `fclose`, `rename`, directory sync.
  A kill at any point leaves the old set or a stray `.tmp` (removed at the
  next write); the live autosave file is only read, never touched.
- The rotated series stem is `<stem>.autosave`; `rotated_backup_name()` needs
  digits right after `<stem>.`, so the Save backups' prune (stem `<stem>`)
  never matches an autosave copy, and `.recovered-*` files match neither.
- Restore (`load_restoring`, session_restore.cpp:142-155): offered only when
  the autosave's save generation is above the file's; an autosave that does
  not load falls back to the plain file. `adopt_autosave` records the
  restored bytes' hash so the next autosave replaces rather than sets aside:
  correct, those bytes are what is now in memory.
- Revert (`finish_restoring_load`): the autosave is renamed into the rotated
  series and pruned after `autosave_keep` more copies. ADR-0303 says so; by
  design.
- Takes: rotation is skipped while a take is open; restore never deletes
  media. No path found that loses a take file.

## Non-blocking findings

1. **Pre-existing, not introduced by these PRs.** `RealTimeBounce::release_tap`
   (bounce_realtime.cpp:176-182) clears the tap, waits at most 100 x 2 ms for
   the block counter to move, then `tap_.reset()` regardless. Scenario: the
   audio thread is preempted inside `MasterTap::push` for more than 200 ms
   (stalled backend, debugger, host without RT priority); the tap is freed,
   the callback resumes and writes into the freed ring: use after free.
   Fix: never free on timeout; park the tap in a deferred-release slot
   reclaimed once the counter moves (as plans are), and test it first with a
   fake backend that holds a callback inside `push` past the wait.
2. **#1076, minor.** `PlaybackController::registered`
   (playback_controller.cpp:58-69) keeps a file's slot for the run and only
   re-checks presence. A file deleted and replaced under the same name by a
   different recording with the same channel count plays with the old slot's
   frame count (`source_frames`): a longer replacement is cut, a shorter one
   reads past its end. A channel mismatch is already refused
   (disk_reader_files.cpp:145). Fix: compare size or mtime in `registered()`
   and register a new slot when it changed.

## Needs proof

- Tap gate versus delay compensation: `from` is the timeline frame of the
  master node's segment. If the master's output at `from` lags the timeline
  by the plan's compensation, the file starts that many frames late. This is
  not new in #1109 (the first rolled frame had the same offset). Experiment:
  bounce a range over a click with a latent insert and compare the file's
  first transient with the timeline (the test_bounce_range rig).
