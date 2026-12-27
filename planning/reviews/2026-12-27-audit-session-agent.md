# Audit: session, live agent, audio start (2026-12-27)

Review only: code read, nothing built, run or changed. Read at `de6cad753`
(branch `feat/tonaltrim-mix-grid`, with uncommitted Tonal Trim edits);
`origin/main` was `2c96b9d72`, five interface and plug-in PRs ahead.
**V** = verified by reading the code. **I** = inferred: the code allows it, but
yesterday's failure was not reproduced and the owner's session files were not opened.
Effort: S one place, M one module, L several modules or a decision first.

## Ordered list

| # | Problem | Severity | Effort |
|---|---|---|---|
| 1 | The agent's save writes generation 0, so an older autosave wins at the next open | Critical, loses work | S |
| 2 | Suspend or a lost device ends the engine; the desktop launcher does not restart it | Critical | M |
| 3 | The Mix Agent window forgets a pending approval when opened; the held job then blocks every new agent | Critical | S |
| 4 | Auto still holds region edits; the window's Auto and Full buttons reach nobody | High | M |
| 5 | `--open` hides its reason and does not wait for the engine | High | S |
| 6 | "did not say hello in time": the socket opens long before the engine can answer | High | S |
| 7 | Region ids differ (`reg:` read, `rgn:` written); source ids are never listed | High | S |
| 8 | Agent undo and redo are offered but cannot run; save ignores staged edits | High | M |
| 9 | No output device choice; output never returns to a headset | High | M |
| 10 | One crossfade out of order refuses the whole file | High | S |
| 11 | Hard cuts have no declick | High | M |
| 12 | The desktop launcher does not enable the agent | Medium | S |
| 13 | The app cannot compare a bounce with a reference; phase per band missing from the agent | Medium | M |
| 14 | Installed app is behind main; nothing says so | Medium | S |
| 15 | Bounce numbers are reused | Medium | S |
| 16 | Resources give the first page only | Low | S |

## Findings

### 1. Older autosave over a newer save
- **V** `engine/control/src/agent_commands.cpp:314-317`: `agent_save` fills only
  `written_by`; `save_generation` keeps its default 0
  (`common/model/include/sonora/model/session_file.h:142`). The interface writes
  previous + 1 (`ui/qt/src/session_model_save.cpp:363`).
- **V** `engine/control/src/session_restore.cpp:80-81` restores the autosave when its
  generation is higher and never looks at the time. Any earlier autosave is at least 1,
  so it beats every file the agent saved.
- **I** This is the 2026-12-25 incident (autosave 19:30, file 19:42). It fits; the
  `written_by` and `save_generation` of that file and its autosave would confirm it.
- **Fix**: the engine sets the generation from the file on disk + 1, for `app.save` and
  save-as. At restore, when the autosave is older than the file by time, open the file,
  keep the autosave and say so. Regression test: autosave, agent save, reopen.
- Until fixed: after an agent save, save once from the interface before closing.

### 2. Engine dies on suspend
- **V** `drivers/jack/src/jack_backend.cpp:342-369` raises a fatal state when a followed
  input port or the server goes; `drivers/support/include/sonora/period_guard.h:134-149`
  when periods stop. `engine/app/src/main.cpp:1415` then leaves the main loop, and
  `:1482` exits 1.
- **V** That exit relies on a service restart. `packaging/linux/sonora` starts the engine
  once and only waits for the interface, so on the laptop the window stays without one.
- **V** `SwitchableBackend::try_open` (`switchable_backend.cpp:191`) returns at once when
  a backend object exists, even a fatal one, so the per-second retry cannot recover it.
- **I** Which of the three signals fired on 2026-12-24.
- **Fix**: on a fatal state close the take, retire the backend and keep the process; let
  the existing retry reopen the device. Second step: the launcher restarts a dead engine.
  Needs a plan (amends ADR-0248). Rejected: launcher restart alone, because edits since
  the last autosave are at risk.
- Measurement for the researcher: ten suspend/resume cycles, playing and recording.

### 3. Approve button never appeared
- **V** `ui/qt/src/agent_panel_controller.cpp:91-93`: opening the window calls
  `model_.open()`, which resets the state to Idle and the session to 0
  (`ui/agent/src/agent_panel_model.cpp:41-53`). Approve shows only in AwaitingReview
  (`agent_panel_view.cpp:42`), and the engine does not send the state again. So a job held
  while the window was closed shows no button once it is opened; closing and reopening
  loses it too.
- **V** `agent_commands.cpp:142-145` says the state "stands for a client that attaches
  later", but `remember()` (`engine_control_server_standing.cpp:30-68`) has no AgentState
  case and `greet()` sends none. A restarted interface does not see it either.
- **V** The block: `agent_session.cpp:200-204` keeps a held job when its agent leaves,
  and `:161-164` refuses every new one with "another agent session is open".
- **Fix**: do not reset on open; keep the last AgentState and send it at greeting; show a
  badge outside the window while something waits; make the busy refusal name the waiting
  job. Tests: hold, then open the window; hold, then attach a client.

### 4. Auto is not unattended
- **V** `agent_session_stage.cpp:232-234` holds when `destructive_staged_`, whatever the
  mode. The list is PlaceRegion, MoveRegion, TrimRegion (`agent_policy.h:155-157`), and
  `stage()` checks the kind of op, not whether it covers anything (`:205`). Moving a clip
  into empty space is held too.
- **V** ADR-0380 §2 (Proposed) says destructive edits commit without a hold; its item 7
  keeps ADR-0348's for PlaceRegion. The texts conflict and the code follows ADR-0348.
- **V** `setReview` and `requestProfile` in the window change local fields only and send
  nothing. The mode comes from the tool server's `--mode`, Auto by default
  (`tools/agent/main.cpp:45`).
- **Fix (recommended)**: amend ADR-0348 §2 and accept ADR-0380. In Auto, region edits
  commit as one undo step and the reply lists what was covered; Review still holds. The
  audio files are not touched by these edits. Purge and overwriting a file stay held. The
  window's choice must reach the engine, or the buttons go.
- Rejected: approve after a timeout (acts without a decision); hold only on real overlap
  (still stops an unattended run). This changes a safety contract: owner's decision.

### 5. File refused with no reason, or only the first time
- **V** `ui/qt/src/main.cpp:977-985` prints only "was refused". The reason goes to the
  status line for a moment (`session_model.cpp:288`, `Main.qml:2269`). A file that does
  not parse returns at `session_model_open.cpp:56` without the held notice that
  `SessionLaunch` gives (`session_restore.cpp:56-61`).
- **V** `--open` fires once, 400 ms after start. Reopening the last session waits for the
  engine's document (`main.cpp:991-996`); `--open` does not.
- **I** That missing wait explains "refused, then accepted". The reason was not printed,
  so the log cannot settle it; the engine being busy or at another rate are also possible.
- **Fix**: send `--open` through `SessionLaunch`; on any refusal show the held notice with
  file, path in the file and reason, and print the same to stderr.

### 6. "did not say hello in time"
- **V** The socket is opened at `engine/app/src/main.cpp:835`; the server that greets
  starts at `:1374`, after folder recovery, the audio device and latency. The launcher
  waits only for the socket to exist. The interface then allows 3 s
  (`socket_engine.h:58`) and exits 1 (`ui/qt/src/main.cpp:224-234`). The kiosk allows 45 s.
- **I** Which step was slow on the first launch; not timed.
- **Fix**: use the kiosk's waiting page and limit on the desktop, and log the time of each
  start step. Rejected: opening the socket later, because it is early to refuse a second
  engine before it touches the device.

### 7. Ids that do not match
- **V** `tools/agent/ssp/read_views_session.cpp:122` issues `reg:N`. The write tools
  (`write_edit_ops.cpp:105-179`) and the engine (`agent_cmd_regions.cpp:32`) accept only
  `rgn:N`. `READS.md:43` documents one, the schemas and `mcp-server.md:149` the other. Each
  side's tests use its own form, so no test failed.
- **V** `region.place` needs `src:N` (`write_edit_ops.cpp:88`), but the reads give only a
  count of sources (`read_views_session.cpp:25`) and raw source numbers inside a region.
- **V** Inserts are addressed by position (`ins:12/2`), so an id changes meaning after a
  move, while adding takes `strip` + `slot`.
- **Fix**: issue `rgn:` and accept `reg:` as an alias; add `sources.list`; one test that
  feeds every id a read returns into the write that takes it. Insert ids by document id
  need a contract amendment.

### 8. Undo and save by the agent
- **V** `edit.undo` and `edit.redo` have tools, but they are interface commands, not staged
  or relayed (`agent_policy.h:187-275`), and the engine answers NotImplemented
  (`engine_control_server_dispatch.cpp:154-158`).
- **V** `agent_save` writes the live document (`agent_commands.cpp:317`), so a save before
  the commit leaves out the job's edits. `agent_handle` answers "started" for a save still
  being written (`:173-176`), so a later failure is not in that reply.
- **V** Copy, paste, comping and clip loop are not staged (ADR-0380 item 8).
- **Fix**: an undo limited to the agent's last commit and refused if the owner edited
  after it; refuse save while edits are staged; answer save when the disk write ends.

### 9. Output falls back to the laptop speakers
- **V** `contracts/backend/include/sonora/playback_device.h` picks the preferred device,
  then the capture card, then a default. Nothing in `engine/` sets the preferred one:
  `BackendConfig` gets only the capture device (`main.cpp:1054-1056`), and the settings
  file has a single `device`. With the laptop microphone as input, output is the laptop.
- **V** `engine/app/src/device_policy.cpp:89-91` connects outputs only when none is
  connected. After the headset drops it takes the speakers, and never moves back.
- **I** That the headset appears as a physical playback port under PipeWire; check with
  `pw-jack jack_lsp -p`.
- **Fix**: an output device setting, saved and chosen in Preferences, with "follow the
  system output" as an option; return to it when it reappears, except during a take. Say
  on screen when a fallback is in use. Needs a protocol change and an ADR-0248 amendment.

### 10. Crossfades out of order
- **V** `session_file_read_regions.cpp:211-243` reads the list as it is;
  `playlist_problem` (`common/model/src/model.cpp:1141`) refuses it. The same reader
  already repairs over-long fades and reports it.
- **V** The engine inserts crossfades in order (`local_edit.cpp:297-309`) and a file it
  serializes is checked. **I** So the bad file came from an offline script.
- **Fix**: call `sort_crossfades()` on read and list it as a repair. Give scripts a
  `sonora-ctl` check command so they stop writing files nobody validated.

### 11. Clicks at hard cuts
- **V** `SplitRegion` (`common/model/src/apply_region.cpp:150-170`) and the agent's range
  clear (`agent_cmd_edit.cpp:38-54`) add no fade. The plan builder copies the region's own
  fades (`plan_builder_regions.cpp:71`), so length 0 is a step. `EdgeRamps` (10 ms) covers
  routing changes, not region edges. No default edge fade was found.
- **Fix (recommended)**: a declick of about 2 ms in the plan builder, at edges with no fade
  and no crossfade, skipped where two regions continue the same source. It reaches playback
  and bounce, changes no session file and allocates nothing on the audio thread.
- Rejected: writing fades into every edit, which fills the document and misses old
  sessions. Risk: softer drum attacks when a cut sits on the transient, so the length needs
  a listening test and a switch. Regression test first; needs an ADR.

### 12. Agent off when started from the package
- **V** The engine enables the agent only with `SONORA_AGENT_TOKEN` (`main.cpp:569`).
  `packaging/linux/sonora` never sets it. It works here because of a hand-made
  `~/.local/bin/sonora`; any other install has no live agent.
- **Fix**: the package launcher creates and passes the token, with a Preferences switch.

### 13. Compare with a reference
- **V** `sonora-analyze compare A B` exists (bands, loudness, stereo;
  `plugins/analyze/app/cmd_compare.cpp`). `measure.compare` is still under
  `docs/protocol/ssp/v1/proposed/`, answered only by fakes. The report already has
  correlation and side/mid in five bands.
- **Fix**: promote `measure.compare`, then a Compare action after a bounce: both curves,
  the difference, correlation by band and the loss in mono.

### 14. Installed app behind
- **V** Installed: `0.0.1+20261224170130.g6482701d4`. Missing from it: the two later Tonal
  Trim commits and PRs #1385 to #1389. Yesterday's fixes are not in the app in use.
- **V** Update address and keys are empty by default (`common/update/CMakeLists.txt:10-12`).
  `~/.local/bin/sonora-update` updates a separate build tree, not the package.
- **I** The handoff of 2026-12-15 says `tools/package.sh` can pick an old `.deb`; not checked.
- **Fix**: one script that builds, installs and compares the installed commit with main,
  plus the commit shown in About.

### 15. Bounce numbers
- **V** `engine/control/src/bounce_sink.cpp:70-77` takes the first free `_NN`, so a deleted
  `_03` is reused and notes about "bounce 03" point to another file.
- **Fix**: highest number present + 1, plus a last-used number kept in the folder so that
  emptying it does not restart the count.

### 16. Paging
- **V** Resources are fixed addresses answering the first page (`READS.md`, table header);
  `server.cpp:99-101` has no resource templates. The tools do page, with `offset`.
- **Fix**: accept `?offset=&limit=` and put the next address in the reply.

## Delivery, grouped by context

1. **Saves and opening** (1, 5, 6, 10): engine save, reader, start of the interface. First,
   because it loses work.
2. **Agent usable live** (3, 4, 7, 8, 12, 16): contract amendment first, then the rest.
   Item 3 can go ahead of the owner's decision on 4.
3. **Audio device** (2, 9): plan and ADR-0248 amendment, then code. Needs the laptop and
   the headset to accept.
4. **Declick** (11): ADR, regression test, listening test.
5. **Bounce and compare** (13, 14, 15).

## Not verified

- Nothing was reproduced; every **I** above needs its check.
- Who wrote the 19:42 file on 2026-12-25 (agent or interface); its header would tell.
- Suspend, Bluetooth and slow start need the real machine.
