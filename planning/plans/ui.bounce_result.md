# Plan: ui.bounce_result - a bounce result you can open, and a real-time bounce that tells the truth about dropouts

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-11-20
Owner report (2026-11-20, after a real-time bounce): (1) "it said it saved in
files, there should be an open button, and I do not even know where that Files
is"; (2) "in the middle of the bounce the AUDIO stalled".
The file was ~/Sessions/uofend-sonora-os/Bounced Files/uofend-sonora-os Bounce_01.mp3.

## 1. Goal and user experience  (architect)
Found on main (read from the code, not measured):
- `BounceWindow.qml` `sourceSummary()` says "in the Bounced Files folder" with no
  path; `bounceResult` is a plain `Text` (held notice) with only Dismiss.
- `RealTimeBounce` (engine/control/src/bounce.cpp ~420-560) records the live
  master through a `MasterTap` while the transport plays. At the end it compares
  `session_.playback_misses()` (disk chunk not ready, session.cpp:3391) and
  `tap_->lost_frames()`; if either is non-zero it FAILS and discards ("the disk
  did not keep up ... nothing was kept"). It counts nothing else.
- NOT counted by the bounce: backend xruns (`xruns()` on the audio backends,
  multi_device_backend.h:54, switchable_backend.h:85), the plug-in host's late
  blocks / `work_refused` (plugin_insert_counts.h; ADR-0012 says "any miss
  fails a bounce", not implemented for the bounce), late callbacks. The owner's
  file WAS written, so disk misses were 0: the stall was most likely a backend
  xrun or a late plug-in block the bounce could not see. This is an inference;
  proof is the section 7 test plus a hardware run (section 12).
- Real-time mode exists because offline refuses active inserts (bounce.cpp:277,
  `bounce_check`). Offline-with-plug-ins is a separate question (D).
- Nothing logs it: the engine writes no line when a bounce meets a xrun.

### A) A result you can use
When a bounce ends OK the held notice becomes a result panel in BounceWindow
(the footer notice stays, shorter):
- Line 1: "Saved: <file name>   <length>  <LUFS/peak as today>".
- Line 2: the FULL absolute path, selectable, with a "Copy" button.
- Buttons: "Open folder", "Dismiss". Stems / one file each: "<N> files saved in
  <folder name>", the folder's full path, Copy, "Open folder" (the folder named
  after the file).
- `sourceSummary()` keeps its sentence but names the real folder: "... in
  ~/Sessions/<session>/Bounced Files" (HOME shortened to ~; full path in the
  tooltip). This answers "I do not know where that Files is".

Open folder, mechanism decided: a C++ invokable `revealPath(path)` does
`QDesktopServices::openUrl(QUrl::fromLocalFile(folder))` on the FOLDER, never
the file (opening the file would launch an unknown program). The path comes
from the engine reply (absolute), and is validated in C++ before use: it must
exist, be a directory, and its canonical path (symlinks resolved) must lie
inside the session folder; `..` and symlink escapes are refused. Never
`QProcess`, `xdg-open` through a shell string, or `system()`. Optional, default
OFF, later: `org.freedesktop.FileManager1.ShowItems` over the session bus to
select the file (arguments are data, not a command).
Appliance without a desktop (the image boots straight into the engine UI, there
may be no file manager or `xdg-open`): `openUrl` returns false; the UI keeps the
path visible, copies it, and says "No file manager on this system. Path
copied." The button is never hidden (we cannot probe the handler reliably);
the path and Copy always work.
Play of the result: NOT built (it needs a player launch of the same kind as
Open, with no preview route in the app). Follow-up line for the track.

### B) Real-time bounce integrity
During the capture the engine counts every dropout and its position (frame in
the bounced file) from:
 1. disk misses (`playback_misses`, existing atomic);
 2. backend xruns (`xruns()` delta, existing any-thread atomic read);
 3. plug-in host late blocks / `work_refused` / chain removal
    (plugin_insert_counts, existing counters);
 4. tap ring overrun (`MasterTap::lost_frames`, existing);
 5. a late callback, only where the backend reports it (otherwise N/A, section 12).
Position model: the audio thread reads no clock and takes no lock. In the
block where a counter moved, `process()` pushes (roll frame of the block start,
kind byte) into a fixed-size SPSC ring (`kMaxDropouts = 256` entries, allocated
when the session is created) with relaxed/release atomics, the same pattern as
`misses_`. The worker thread (not RT) drains it. A full ring drops the entry
and counts `lost`; the total count is always exact. Nothing allocates in
`process()`.
Reply: the end update (`announce_bounce`) carries the dropout list additively;
old clients ignore it.
Policy (decided):
- DEFAULT: keep the file but never call it OK. New state "Finished with
  dropouts" (additive enum value). Held notice, caution colour: "Bounce
  finished with 3 dropouts at 01:12, 02:40, 03:05: the file has gaps." plus
  the kind ("disk", "audio device", "plug-in"), with buttons "Bounce again"
  (re-submits the same options and name) and "Open folder". Times use the
  session's time format; the UI formats frames.
- Option "Stop and discard on dropout" (default OFF): the worker cancels at the
  first dropout, the file is abandoned: "Bounce stopped at 01:12: the audio
  dropped out. Nothing was kept." with "Bounce again".
- Today's discard on a disk miss or tap loss is unified under this policy:
  with the option off the file is kept and flagged. Deliberate change; reason:
  a flagged file the owner can judge beats an unconditional silent loss of a
  long render, and it is never presented as OK.
- One log line per bounce end, from the worker thread only: count, positions,
  kinds, memlock yes/no, RT scheduling yes/no, 1-minute load average. Never
  from `process()`. This fixes "nothing in the engine logs". No sidecar file.

### C) Priority and starvation
Read from the code, not measured: the bounce worker is an ordinary thread that
only drains a ring; what must keep up is the audio callback, which is the
playback path itself (a real-time bounce is playback plus a master tap). There
is no separate bounce audio thread, so it already runs in the RT class
playback got; a bounce-specific priority is NOT added. What can starve it: CPU
contention (load average ~5 from agent builds, shared with the UI),
`--no-memlock` (the owner's setting; ADR-0012 treats a page fault on the audio
path as an unexplained xrun), and no RT scheduling grant on a desktop. None is
a bounce bug. What we do: log those conditions in the end line and the notice,
and when the roll starts without memlock or without RT scheduling the dialog
shows one quiet line, "Real-time bounce on this machine may drop audio: memory
is not locked." (honest, never blocks).
Measured: nothing yet. Unknown: xruns of a 5-minute roll with 4 plug-ins at
load 5, with and without memlock (researcher, section 12).

### D) Related plans, not duplicated
Offline bounce WITH plug-ins is a separate plan after measurement (c) in
section 12 (plug-in hosts are timer/clock paced, ADR-0012). `planning/plans/
ui.bounce_range.md` (approved) shortens the exposure proportionally: a dropout
needs the roll to be playing, so a 30 s selection exposes 30 s, not the whole
session, and "Bounce again" gets cheap; it does not remove the risk. Dropout
positions are file-relative (range start + offset) so the notice works for a
range bounce. Both plans edit BounceWindow.qml: bounce_range's UI lands first
(default), this plan after.
Out of scope: Play button, offline-with-plug-ins, sidecar/log files, changing
the engine's RT scheduling policy.
Acceptance: with the fake backend a late block mid-capture gives a finished
update listing it; the QML shows full path, Copy, Open folder; a dropout is
never shown as OK.

## 2. Design  (visual-designer)
N/A - a held-notice panel inside the existing dialog with the existing Theme
tokens and `SButton`; no new faceplate. Caution colour for dropouts,
`Theme.alarm` stays for refusals.

## 3. Contracts and integrations  (architect + owner engineer)
Own small PR first (M / high). Contents:
- `engine/control/include/sonora/bounce.h`: `struct BounceDropout { uint64_t
  frame; uint8_t kind; }` (0 disk, 1 audio device, 2 plug-in, 3 tap, 4 late
  callback); `BounceResult` gains `uint32_t dropout_count`,
  `std::vector<BounceDropout> dropouts` (cap 256, worker side only) and
  `std::string absolute_path`; `api::BounceOptions` gains
  `bool stop_on_dropout = false`.
- Wire, additive: `mix.bounce` argument gains the optional word
  `stop_on_dropout=1`; the bounce update gains `dropouts=<count>`,
  `dropout_at=<f1,f2,...>`, `dropout_kind=<k1,...>`, `path=<absolute>`;
  `BounceState` gains `FinishedWithDropouts`; capability word
  `mix.bounce.dropouts`. Parse/format in `api/`, the fake engine, a round trip.
- The fake audio backend gets a hook "inject an xrun / late block at frame N",
  used by section 7.
- Reserved numbers: ADR-0304 (real-time bounce dropout report and result
  panel; the ADR travels with the contract PR and records policy, position
  model and what is unverified). Protocol: ASK THE COORDINATOR; recommended
  default is no bump if the additive words fit the parser (unknown words are
  ignored, as for ADR-0263's `source=`); if the rule is that a capability word
  bumps it, take the number the coordinator reserves. Format: none.
Acceptance: `ctest -L control` round trip passes; an old-style update without
the new fields still parses.

## 4. DAW core  (rt-engineer)
Slice B (high risk, opus):
- core: per-block dropout record in the `Session::process()` path only as
  atomics plus the preallocated SPSC ring (no allocation, lock, log or throw).
- `RealTimeBounce::work()`: drain the ring, merge the counters (disk, backend
  xrun delta, host late/refused, tap lost), build the list, implement the
  policy (`stop_on_dropout`), replace the "discard on any miss" branch
  (bounce.cpp ~540), fill the result, write the end log line.
- plugin_insert_counts: a read-only per-bounce delta reader of the late/refused
  counters (any thread). No change to host audio behaviour.
- Split first: bounce.cpp is 578 lines; move `RealTimeBounce` to
  `bounce_realtime.cpp` in a separate refactor commit, and the collector to
  `bounce_dropouts.{h,cpp}` (counter sources injected so the test can fake them).
Acceptance: section 7 tests pass; the rt-safety-auditor finds nothing in
`process()`; RTSan clean on the touched core tests.

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)
N/A - the host's counters exist; only a read-only accessor is added (section 4).
No host behaviour, DSP or CPU class change.

## 6. UI  (ui-engineer)
Slice A (med, sonnet), after the contract PR:
- `BounceWindow.qml`: result panel, dropout notice, "Stop and discard on
  dropout" checkbox (default off, persisted with the other bounce options),
  machine warning line. If it would pass ~500 lines, put the panel in a new
  `BounceResult.qml`.
- C++ shell: `bounceResultPath`, `bounceDropouts` (seconds, formatted in QML in
  the session time format), `revealPath(path)` and `copyToClipboard(text)` as
  in section 1.
- "Bounce again" re-submits the last options through the existing start route.
Acceptance: QML tests with a fake shell (`ctest -L ui`): result shows path,
Copy, Open folder; `revealPath` refuses a path outside the session, a file,
empty, missing, `..`, a symlink out; dropout state shows the caution notice,
lists the times, never the OK colour; `openUrl` false shows the fallback line.

## 7. Tests  (tester)
- Engine `test_bounce_dropouts` (label `control`): the fake backend injects a
  late block at frame N mid-capture; the reply lists 1 dropout, position within
  one block of N, kind audio device; same for a plug-in late block and a disk
  miss; two dropouts keep order; 300 dropouts keep count 300 and the first 256
  positions; `stop_on_dropout=1` abandons the file and reports the first
  position; no dropout = OK as today (the existing real-time bounce test stays
  green). Event-driven, no sleeps.
- RT: `process()` with the ring full allocates nothing (existing
  allocation-hook pattern); RTSan on the touched core targets.
- Contract round trip; UI as in section 6.
- Labels `control`, `core`, `ui`; the implementer pastes
  `tools/local-ci.sh --dry-run` in the PR (not run for this plan).
Acceptance: `tools/micro-build.sh` reaches and runs them green.

## 8. QA  (tester)
Real-time bounce of a short session with a test plug-in under `stress-ng --cpu`
load: the notice lists dropouts with positions, the file is flagged, "Bounce
again" works; stop-on-dropout leaves no file; the OK path is unchanged; Open
folder opens the file manager at Bounced Files on the dev desktop; Copy then
paste matches; no desktop: fallback text and Copy; stems open the folder named
after the file. Screenshots are not committed. Never against the owner's
running engine (isolated XDG_RUNTIME_DIR).

## 9. Quality checks
RT audit mandatory (slice B); RTSan on touched core tests; ASan/TSan nightly.
bounce.cpp split first; BounceWindow.qml under ~500 lines. Reviewer focus: path
validation in `revealPath` (no shell, no traversal), the SPSC ring, no leftover
discard path inconsistent with the policy. Docs: ADR-0304 and its
`brain/INDEX.md` line (with the contract PR), the dialog's help text.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md` (the injected late
block is event-driven), `gates-and-checks.md`, `design-faceplates.md`.

## 11. Dependencies and order
(1) contract PR (ADR-0304, wire words, fake backend hook); (2) slices B and A in
parallel from it; (3) integrator merges both into one feature branch; (4) one
PR. `ui.bounce_range`'s UI lands before this PR's UI (same QML file).
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| Contract + ADR-0304 + fake hook | rt-engineer | M | high | opus | bounce-result-contract | origin/main | bounce.h, api bounce words, fake engine, fake backend, ADR |
| B1 split bounce.cpp (refactor commit) | refactor-engineer | M | high | opus | bounce-result-engine | contract | bounce.cpp -> bounce_realtime.cpp |
| B2 dropout record, collector, policy | rt-engineer | L | high | opus | bounce-result-engine | B1 | session.cpp (process counters), bounce_dropouts.*, plugin_insert_counts |
| B3 engine tests | tester | M | med | sonnet | bounce-result-engine | B2 | engine/control/tests/test_bounce_dropouts.cpp |
| A1 result panel and dropout notice | ui-engineer | M | med | sonnet | bounce-result-ui | contract | BounceWindow.qml, BounceResult.qml |
| A2 `revealPath` and clipboard (C++) | ui-engineer | S | med | sonnet | bounce-result-ui | contract | ui/qt/src shell |
| A3 UI tests | tester | M | med | sonnet | bounce-result-ui | A1, A2 | ui/qt/tests |
Integrator: the rt-engineer of B2.
Single PR title: "ui.bounce_result: a bounce result you can open, and real-time dropouts reported (ADR-0304)". The contract PR is the only separate one.

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Keep or discard a file with dropouts? | Keep, flag "with dropouts", never OK; option "Stop and discard on dropout", default off |
| Protocol bump? | Ask coordinator; default no bump, additive words plus capability `mix.bounce.dropouts` |
| Open folder or select the file? | Open the folder via `QDesktopServices::openUrl(file://)`; `FileManager1.ShowItems` later, optional |
| No desktop on the appliance? | Show path and "No file manager on this system. Path copied."; Copy always works |
| Play button? | Out of scope; follow-up line |
| Own RT priority for the bounce? | No: the callback is playback's; the worker is off the audio path |
| Warn about no memlock / no RT grant? | Yes, one quiet line before OK; never blocks |
| Does the backend report late callbacks, not only xruns? | Unverified: count xruns; kind 4 only where the backend says so |
| Was the owner's stall an xrun or a late plug-in block? | Unverified (inference only) |
| Sidecar log file in Bounced Files? | No |

Measurements handed to the researcher (not guessed): (a) xrun and plug-in late
counts of a 5-minute real-time bounce with 4 plug-ins on the owner's machine at
load ~5, with and without memlock, with and without RT scheduling; (b) whether
the PipeWire/ALSA backends expose an xrun counter that moves on the late
callback (so the position is the right block); (c) whether the host's
late-block counter is per block or per chain removal; (d) whether the owner's
session reproduces the stall on an idle machine (settles load versus bug).

## 13. Done =
- [ ] contract PR merged
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
