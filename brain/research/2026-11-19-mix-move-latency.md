# Mix moves during playback: where a pan drag's time goes (2026-11-19)

The owner: "I need to edit, add effects and pan while I listen ... when I
change the pan the experience gets slow. Mixing is done with the music
playing." This note measures a pan drag end to end and ranks the causes.
No product code changed; the instrumentation below lived only in a scratch
worktree and is not committed.

## Summary

A pan drag is slow because **every mouse move is a full document edit**:
one `SetMix` model operation per move, which (a) on the UI bumps the
document revision and fires `SessionModel::sync()`'s five "everything
changed" signals, re-evaluating every strip's bindings through whole-list
getters (`session.pans[index]`, ...), and (b) on the engine rebuilds and
republishes the whole playback plan (`PlaybackController::show()` ->
`build_plan()`), whose cost grows faster than linearly with the regions.
The audio path itself is not the problem: the engine already gets a
lightweight `ParameterChange` (Touch/Move/Release) per move, the gain/pan
atomics follow at once, and no xrun was seen on the fake backend. History
is not the problem either: `SetMix` is not undoable, so a drag pushes **no**
history entry (the brief's assumption was wrong).

Top three causes, measured:

1. **UI: a revision bump re-evaluates the whole window.** 26 / 110 / 238 ms
   of main-thread work per move at 8 / 32 / 100 tracks (second run at 32
   tracks under less load: 52 ms), 9 k / 65 k / 475 k allocations per move.
   A drag of 240 moves took 14 s / 63 s / 128 s to process instead of the
   2 s the hand took. Split at 32 tracks: `contentChanged` 21 ms,
   `mixChanged` 19 ms, `rowsChanged` 10 ms, the other two ~0.
2. **Engine: one full plan build and publish per move.** `build_plan()` at
   8 tracks x 200 regions 6.1 ms; 32 x 200: 71 ms (4x the segments, 12x
   the time); 100 x 200: more than 1.1 s per move (the run of 250 moves did
   not finish in 280 s). At 32 x 200 the control thread handles 13 moves/s
   against the 125/s a mouse sends: 250 moves took 18.9 s to drain, during
   which every other request (transport, other edits) waits behind them.
3. **At the fd limit, one notice per move.** With the engine out of file
   descriptors (simulated with `prlimit --nofile`), each move's rebuild
   fails to open a source and posts "playback: the session as edited
   cannot be played" (250 notices for 250 moves). The pan itself still
   reaches the faders (round trip 0.22 ms vs 0.11 ms with fds free); the
   slowness of causes 1 and 2 does not depend on fds. What 250 notices cost
   the UI was not measured.

## Method

Scratch worktree, `RelWithDebInfo`, native host build through
`tools/build-slot.sh`, isolated `XDG_RUNTIME_DIR` (never the owner's engine).
Three build cycles. The host was shared with other agents' builds, so
absolute times carry load noise (see the two 32-track UI runs); the ratios
and the counts are the stable part.

- **Engine bench** (`measure_mix_move`, modelled on
  `engine/control/tests/measure_playback.cpp`): `InProcessEngine` on
  `drivers/fake` in Thread mode at real-time pace, N tracks each with one
  20 s WAV cut into R regions, transport Rolling. 250 `ModelRequest Apply
  SetMix` (pan alternating +-0.25) either paced at 125 Hz (a mouse) or as a
  flood; timed submit -> reply; counted plan epochs, fake-backend xruns,
  replication updates, engine events, and `operator new` calls (process
  wide). `build_plan()` timed alone on the same document.
- **UI bench** (`measure_mix_move_ui`, modelled on
  `ui/qt/tests/test_mix_scroll.cpp`): the real `Main.qml` with the Mix window
  shown, `FakeEngine` + `ControlAdapter` + `ReplicaDocument`, 1920x1080
  offscreen. Press on `panArea0`, 240 one-pixel mouse moves back and forth,
  release. Timed the move handler (synchronous `sendEvent`), then handler +
  engine round trip + bindings (`settle()` + `processEvents()`); counted
  model requests, allocations, the ChannelStrip.qml:68 warning, frames
  (`beforeRendering`/`afterRendering`). Then `EditController::set_pan()`
  alone (no QML) and each of the five `sync()` signals alone.

## Numbers

### UI (offscreen, Qt Quick `software` backend)

| tracks | move handler p50 / p99 | move + round trip + bindings p50 / p99 | 240 moves took | allocations per move | the five signals alone |
|---|---|---|---|---|---|
| 8 | 26 / 64 ms | 60 / 120 ms | 14.4 s | 19 k | 26.5 ms, 9.3 k allocs |
| 32 | 81 / 236 ms | 215 / 530 ms | 62.8 s | 131 k | 110 ms, 65 k allocs |
| 32 (rerun, less load) | 40 / 63 ms | 102 / 150 ms | 24.9 s | n/a | 52 ms, 65 k allocs |
| 100 | 221 / 834 ms | 452 / 1680 ms | 128 s | 950 k | 238 ms, 475 k allocs |

- Model requests: exactly **1.00 per move** (240 for 240), 98 654 bytes of
  encoded ops, about 411 bytes each.
- `EditController::set_pan()` alone (replica: `History` copy + apply +
  encode, no QML): 0.011-0.021 ms and 52 / 100 / 236 allocations per op.
  The model submit path is three orders of magnitude below the bindings.
- History: undo depth 0 and `canUndo` false after the drag. `SetMix` is
  not undoable (`common/model/src/apply.cpp:77`), so no entry, no snapshot
  per move, no growth.
- Frames: 240 frames rendered, 1.0-2.9 ms average, 8-14 ms worst. The
  render itself is not where the time goes; the CPU work before it is.
- Allocation churn scales as about N^1.6 (19 k -> 131 k -> 950 k per move
  for 8 -> 32 -> 100 tracks): each of N strips reads lists such as
  `mix.session.pans[index]` (`ui/qt/qml/MixWindow.qml:416`), whose getter
  builds the whole N-element `QList` per read, for some 29 such properties
  on `SessionModel`, all notified by `contentChanged`/`mixChanged`.
- ChannelStrip.qml:68 (`shownTrim`): **2 warnings per move** (480 in 240
  moves, at every track count), so it is the two non-track strips (bus /
  master), where `track` is not an index into `mixer.trims`. It
  re-evaluates on every `trimsChanged`/`rideChanged`; its own cost is
  small (unmeasured separately), but it writes two log lines per mouse move
  into the journal.

Render backend: offscreen uses `software` here, so these frame times are
not the owner's. The owner's own log says `rendering path: OpenGL on Mesa
Intel(R) UHD Graphics (TGL GT1)`, first frame after 3740 ms. So the GPU
path is in use and audio DSP is on the CPU as always; GPU vs CPU is not
the cause. The binding cost above is CPU on the GUI thread whatever the
backend, so it applies to the owner's machine. `QSG_RENDER_TIMING` on the
real GL window was not run (no display for an agent): unverified.

### Engine (drivers/fake, Thread mode, transport Rolling)

| tracks x regions | segments | build_plan p50 | apply round trip p50 / p99, paced 125 Hz | 250 moves drained in | plans built | xruns | allocations per move |
|---|---|---|---|---|---|---|---|
| 8 x 1 | 8 | 0.006 ms | 0.12 / 0.23 ms | 2.0 s | 250 | 0 | 211 |
| 8 x 200 | 1600 | 6.1 ms | 0.12 / 1.98 ms (flood 6.9 ms) | 2.0 s (flood 1.7 s) | 250 | 0 | 1 978 |
| 32 x 1 | 32 | 0.018 ms | 0.11 / 0.45 ms | 2.0 s | 250 | 0 | 503 |
| 32 x 200 | 6400 | 71 ms | 75 / 80 ms | **18.9 s** | 250 | 0 | 7 585 |
| 100 x 1 | 100 | 0.12 ms | 0.18 / 0.22 ms | 2.0 s | 250 | 0 | 1 326 |
| 100 x 200 | 20000 | > 1.1 s (bound) | not finished in 280 s | > 280 s | - | - | - |

- One plan built and published per move: `plans built` = moves, every time.
- One replication update per move, 405 bytes, to every client.
- The reply goes out before the rebuild (paced p50 0.12 ms at 8 x 200
  while the build takes 6 ms): the cost shows as queueing once the build
  is longer than the 8 ms between moves.
- The build is superlinear in segments (1600 -> 6400 segments: 6.1 -> 71
  ms). Each published plan also asks the disk reader to serve a new window
  generation (`PlaybackController::show` -> `serve()`); its I/O cost was
  not measured separately.
- xruns: 0 in every run. This is the fake backend on a non-RT thread; it
  proves nothing about real-time safety on hardware. The plan swap is the
  existing lock-free exchange (ADR-0009 §4); the bounded retire queue
  (`PlanExchange::kRetireCapacity` = 8) means a fast stream of plans can
  sit pending at the publish gate while the newest replaces the waiting
  one. The pan heard does not wait for it: the `ParameterChange` Move and
  `apply_mix()` write the atomics directly.

### At the file-descriptor limit (owner's report: 1024 of 1024 open)

32 x 1, paced, `prlimit --nofile=N`:

| nofile | engine events during 250 moves | round trip p50 | allocations/move |
|---|---|---|---|
| 1024, 70, 55, 45 (free) | 0 | 0.11 ms | 503 |
| 36, 30, 24 (exhausted) | **250** ("the session as edited cannot be played: ... Audio Files/src...") | 0.22 ms | 337-446 |

So the engine's per-move cost does not get worse at the limit (the failed
build stops early), and the slowness of causes 1 and 2 is the same with fds
free. What changes is one notice per move, and no edit is heard until the fd
fault is fixed (branch `fix/engine-fd-bound`). How the UI shows 250 notices
in 2 s (status line or held notices) was not measured: unverified.

## Ranked causes and the smallest fix for each

| # | Cause | Evidence | Smallest fix | Expected gain | Grade |
|---|---|---|---|---|---|
| 1 | Each move is a document edit; the revision bump fires `contentChanged`, `mixChanged`, `rowsChanged` (+2), and every strip re-reads whole-list getters | 26-238 ms and 9 k-475 k allocations per move; the drag is 7x-60x slower than the hand | During a held pan (or fader) gesture, send only the `ParameterChange` Move (it already exists in `MixModel::panDrag`) and show the hand's value from `MixModel` (as a written ride already does with `pan_value_`); submit **one** `SetMix` at release (and at most every ~100 ms for other clients). | per-move UI cost from 26-238 ms to the strip's own binding (expected well under 1 ms; to be measured); engine plan builds per drag from ~125/s to 1 | M, med (UI only; the contract already carries Touch/Move/Release) |
| 2 | Engine rebuilds the whole plan for a mix-only change | `plans built` = moves; 6 ms at 1600 segments, 71 ms at 6400, > 1.1 s at 20000; 18.9 s drain at 32 x 200 | In `EngineControlServer`'s Apply path, when the document diff touches only `mix` fields the atomics hold (no order, sends layout, inserts), call `apply_mix()` and skip `playback_->show()`. Also coalesce: rebuild at most once per pump for a burst of edits. | removes the rebuild from every mix move; also helps a mute/solo click on a big session | M-L, **high** (engine control, plan publication, ADR-0009 path) |
| 3 | Session-wide signals and O(N) getters per strip | `contentChanged` 21 ms, `mixChanged` 19 ms, `rowsChanged` 10 ms at 32 tracks; allocations ~N^1.6 | Emit per-track mix change (a `mixChangedAt(track)` or a `QAbstractListModel` of strips with `dataChanged` for one row) and stop notifying structure (`trackCount`, `trackRows`, groups, folders) when only mix moved; `sync()` compares the edit pointer before emitting `contentChanged`/`rowsChanged`. | makes any remaining per-move cost independent of track count | L, med (UI refactor; keep separate PR from the feature, code-structure rule) |
| 4 | One "cannot be played" notice per move at the fd limit | 250 events for 250 moves | Once fix #2 lands, mix moves no longer rebuild, so no notice per move; and the notice is posted once per fault, not per edit (as the silent-MIDI notice already is). | ends a notice flood while the session is broken | S, med (engine control text path) |
| 5 | ChannelStrip.qml:68 `shownTrim` evaluates to `undefined` on the two non-track strips | 2 warnings per move, 10 at load | Guard `track >= 0` (bus/master: 0). | journal noise; small CPU | S, low |

Not causes, measured: the replica's model submit (0.01-0.02 ms per op), the
undo history (no entry per drag), the scene-graph render (1-3 ms per frame
on software; GL on the owner's machine), audio-thread xruns on the fake
backend (0). GPU vs CPU: the render runs on the Intel GPU through OpenGL,
DSP on the CPU; neither is the bottleneck.

## Suggested plan outline (for the architect)

One BACKLOG item, "mix moves during playback stay instant", grade L,
split:

1. **UI gesture coalescing** (fix 1, pleno): fader and pan held gestures
   send `ParameterChange` Move only and commit one `SetMix` at release; a
   UI test counts model requests for a 240-move drag (expected 1) and that
   the strip shows the hand's value; the same for sends (`SendModel::panDrag`)
   and bus faders. Undo: unchanged (mix is not undoable).
2. **Engine mix-only fast path** (fix 2 + 4, senior, RT-adjacent): a
   mix-only Apply writes the atomics and skips the plan build; an engine
   test counts plan epochs for 100 `SetMix` (expected 0 new plans) and
   checks the atomics; RTSan on the touched targets.
3. **Per-track notifications** (fix 3, pleno, refactor PR of its own
   first): strip list model with row-level change; bench at 8/32/100
   tracks as the acceptance figure (per-move cost flat in N).
4. **QML warning** (fix 5, junior): folded into 1.

Acceptance, measured with the two benches above: a 240-move pan drag at 100
tracks x 200 regions drains in the time the hand took (2 s at 125 Hz), one
model request and zero extra plan builds per drag, zero xruns on the fake
backend, and `QSG_RENDER_TIMING` on the owner's GL window under 16 ms per
frame (to be measured on the machine).

## Unverified

- Frame timing on the owner's GL window (`QSG_RENDER_TIMING=1`); offscreen
  ran the `software` backend.
- The engine at 100 x 200 beyond the lower bound (> 1.1 s per move).
- Disk reader I/O per republished plan; real-time safety on hardware;
  how the UI handles 250 notices in 2 s.
- The expected gains in the fix table are estimates until the fixes are
  benched.
